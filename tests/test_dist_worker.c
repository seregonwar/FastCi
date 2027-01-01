/* FastCi - end-to-end tests for the distributed worker. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif
#include "fastci/cas.h"
#include "fastci/ccache.h"
#include "fastci/dist_archive.h"
#include "fastci/dist_http.h"
#include "fastci/dist_client.h"
#include "fastci/dist_sched.h"
#include "fastci/dist_service.h"
#include "fastci/dist_worker.h"
#include "fastci/hash.h"
#include "fastci/os.h"
#include "fastci/remote_cas.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef FASTCI_FAKE_CC
#  error "FASTCI_FAKE_CC must point at the fake compiler target"
#endif

static int g_failures = 0;

#define EXPECT_TRUE(cond)                                                        \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            g_failures++;                                                        \
        }                                                                        \
    } while (0)

#define EXPECT_EQ_U64(a, b) EXPECT_TRUE((uint64_t)(a) == (uint64_t)(b))
#define EXPECT_STATUS(actual, expected) EXPECT_EQ_U64((actual), (expected))

static char              g_root[FCI_MAX_PATH];
static char              g_cas_root[FCI_MAX_PATH];
static char              g_remote_url[FCI_MAX_PATH];
static char              g_compiler_id[FCI_DIST_COMPILER_ID_CAP];
static fci_cas_t         g_local_cas;
static fci_remote_cas_t *g_remote = NULL;

typedef struct {
    fci_dist_service_opts_t opts;
    fci_dist_http_ctl_t    *ctl;
    fci_thread_t           *thread;
    fci_status_t            status;
} svc_fixture_t;

static void svc_thread_main(void *arg) {
    svc_fixture_t *f = (svc_fixture_t *)arg;
    fci_err_t err;
    fci_err_clear(&err);
    f->status = fci_dist_service_serve(&f->opts, &err);
}

static bool start_service(svc_fixture_t *f) {
    memset(f, 0, sizeof(*f));
    f->ctl = fci_dist_http_ctl_create();
    if (f->ctl == NULL) return false;
    f->opts.bind_host      = "127.0.0.1";
    f->opts.bearer_token   = "worker-test-token";
    f->opts.worker_ttl_ms  = 10000U;
    f->opts.job_ttl_ms     = 60000U;
    f->opts.reaper_interval_ms = 50U;
    f->opts.ctl            = f->ctl;
    f->opts.quiet          = true;
    f->thread = fci_thread_create(svc_thread_main, f);
    if (f->thread == NULL) return false;
    for (uint32_t i = 0U; i < 500U; ++i) {
        if (fci_dist_http_ctl_ready(f->ctl)) return true;
        fci_sleep_ms(10U);
    }
    return false;
}

static void stop_service(svc_fixture_t *f) {
    if (f->ctl != NULL) fci_dist_http_ctl_stop(f->ctl);
    if (f->thread != NULL) fci_thread_join(f->thread);
    if (f->ctl != NULL) fci_dist_http_ctl_destroy(f->ctl);
    f->ctl = NULL;
}

typedef struct {
    fci_dist_worker_opts_t opts;
    char                   work_root[FCI_MAX_PATH];
    fci_dist_http_ctl_t   *ctl;
    fci_thread_t          *thread;
    fci_status_t           status;
} worker_fixture_t;

static void worker_thread_main(void *arg) {
    worker_fixture_t *w = (worker_fixture_t *)arg;
    fci_err_t err;
    fci_err_clear(&err);
    w->status = fci_dist_worker_run(&w->opts, &err);
    if (w->status != FCI_OK) {
        fprintf(stderr, "worker error: %s\n", err.msg);
    }
}

static bool start_worker(worker_fixture_t *w, const char *url, uint32_t slots,
                         uint32_t poll_ms) {
    memset(w, 0, sizeof(*w));
    w->ctl = fci_dist_http_ctl_create();
    if (w->ctl == NULL) return false;
    EXPECT_TRUE(fci_path_join(w->work_root, sizeof(w->work_root), g_root, "work") == FCI_OK);
    w->opts.scheduler_url   = url;
    w->opts.scheduler_token = "worker-test-token";
    w->opts.cas_url         = g_remote_url;
    w->opts.worker_id       = "worker-1";
    w->opts.compiler_path   = FASTCI_FAKE_CC;
    w->opts.compiler_id     = g_compiler_id;
    w->opts.work_root       = w->work_root;
    w->opts.slots           = slots;
    w->opts.poll_interval_ms = poll_ms;
    w->opts.http_timeout_ms = 3000U;
    w->opts.ctl             = w->ctl;
    w->opts.quiet           = true;
    w->thread = fci_thread_create(worker_thread_main, w);
    return w->thread != NULL;
}

static void stop_worker(worker_fixture_t *w) {
    if (w->ctl != NULL) fci_dist_http_ctl_stop(w->ctl);
    if (w->thread != NULL) fci_thread_join(w->thread);
    if (w->ctl != NULL) fci_dist_http_ctl_destroy(w->ctl);
    w->ctl = NULL;
    EXPECT_EQ_U64((uint64_t)w->status, (uint64_t)FCI_OK);
}

static bool setup_environment(void) {
    char cwd[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_getcwd(cwd, sizeof(cwd), &err) != FCI_OK) {
        fprintf(stderr, "setup: getcwd failed\n");
        return false;
    }
    int n = snprintf(g_root, sizeof(g_root), "%s/.fastci-dist-worker-test", cwd);
    if (n <= 0 || (size_t)n >= sizeof(g_root)) {
        fprintf(stderr, "setup: root path too long\n");
        return false;
    }
    (void)fci_remove_tree(g_root, NULL);
    if (fci_mkdir_p(g_root, &err) != FCI_OK) {
        fprintf(stderr, "setup: mkdir %s failed: %s\n", g_root, err.msg);
        return false;
    }
    n = snprintf(g_cas_root, sizeof(g_cas_root), "%s/cas", g_root);
    if (n <= 0 || (size_t)n >= sizeof(g_cas_root)) {
        fprintf(stderr, "setup: cas path too long\n");
        return false;
    }
    if (fci_cas_open(&g_local_cas, g_cas_root, 1U, &err) != FCI_OK) {
        fprintf(stderr, "setup: cas open failed: %s\n", err.msg);
        return false;
    }
    n = snprintf(g_remote_url, sizeof(g_remote_url), "file://%s", g_cas_root);
    if (n <= 0 || (size_t)n >= sizeof(g_remote_url)) {
        fprintf(stderr, "setup: remote url too long\n");
        return false;
    }
    fci_remote_cas_opts_t ropts;
    memset(&ropts, 0, sizeof(ropts));
    ropts.url        = g_remote_url;
    ropts.timeout_ms = 3000U;
    g_remote = fci_remote_cas_open(&ropts, &err);
    if (g_remote == NULL) {
        fprintf(stderr, "setup: remote cas open failed: %s\n", err.msg);
        return false;
    }
    if (fci_dist_compiler_id(FASTCI_FAKE_CC, g_compiler_id, &err) != FCI_OK) {
        fprintf(stderr, "setup: compiler id failed: %s\n", err.msg);
        return false;
    }
    return true;
}

static void teardown_environment(void) {
    if (g_remote != NULL) fci_remote_cas_close(g_remote);
    g_remote = NULL;
    (void)fci_remove_tree(g_root, NULL);
}

static bool upload_input(const char *src, char out_hex[FCI_DIST_KEY_CAP]) {
    fci_digest_t dig;
    fci_blake3_hash(src, strlen(src), &dig);
    fci_digest_to_hex(&dig, out_hex);
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_cas_put_blob_mem(&g_local_cas, &dig, src, strlen(src), &err) != FCI_OK) {
        return false;
    }
    fci_remote_cas_push_blob(g_remote, &g_local_cas, &dig);
    return true;
}

static bool fetch_object(const char *hex, char **data_out, size_t *len_out) {
    fci_digest_t dig;
    if (!fci_digest_from_hex(hex, &dig)) return false;
    fci_err_t err;
    fci_err_clear(&err);
    bool hit = false;
    if (fci_remote_cas_fetch_blob(g_remote, &g_local_cas, &dig, &hit) != FCI_OK ||
        !hit) {
        return false;
    }
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (fci_cas_read_blob(&g_local_cas, &dig, 16U * 1024U * 1024U, &data, &len,
                          &hit, &err) != FCI_OK ||
        !hit) {
        free(data);
        return false;
    }
    *data_out = (char *)data;
    *len_out  = len;
    return true;
}

static bool make_caps(fci_dist_caps_t *caps) {
    memset(caps, 0, sizeof(*caps));
    (void)snprintf(caps->os, sizeof(caps->os), "%s", fci_os_host_name());
    (void)snprintf(caps->arch, sizeof(caps->arch), "%s", fci_os_arch_name());
    (void)snprintf(caps->compiler_id, sizeof(caps->compiler_id), "%s", g_compiler_id);
    return true;
}

static bool make_client(const svc_fixture_t *f, fci_dist_http_client_t *client) {
    char url[64];
    (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u",
                   (unsigned)fci_dist_http_ctl_port(f->ctl));
    fci_err_t err;
    fci_err_clear(&err);
    return fci_dist_http_client_init(client, url, "worker-test-token", 3000U,
                                     &err) == FCI_OK;
}

static int call_http(const fci_dist_http_client_t *client, const char *method,
                     const char *path, const char *body, char **body_out) {
    fci_err_t err;
    fci_err_clear(&err);
    int    status = 0;
    size_t len    = 0U;
    fci_status_t st = fci_dist_http_client_call(client, method, path, body,
                                                body != NULL ? strlen(body) : 0U,
                                                &status, body_out, &len, &err);
    return st == FCI_OK ? status : -1;
}

static uint64_t json_u64_field(const char *body, const char *key) {
    if (body == NULL) return 0U;
    char pattern[32];
    (void)snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *p = strstr(body, pattern);
    if (p == NULL) return 0U;
    p += strlen(pattern);
    return strtoull(p, NULL, 10);
}

static bool json_has(const char *body, const char *needle) {
    return body != NULL && strstr(body, needle) != NULL;
}

static int submit_job(const svc_fixture_t *f, const fci_dist_http_client_t *client,
                      const char *input_hex, const char *lang,
                      const char *const *args, size_t argc, uint32_t timeout_ms,
                      uint64_t *id_out) {
    (void)f;
    char arg_json[512];
    size_t pos = 0U;
    arg_json[0] = '\0';
    for (size_t i = 0U; i < argc; ++i) {
        int n = snprintf(arg_json + pos, sizeof(arg_json) - pos, "%s\"%s\"",
                         (i == 0U) ? "" : ",", args[i]);
        if (n <= 0 || (size_t)n >= sizeof(arg_json) - pos) return 400;
        pos += (size_t)n;
    }
    fci_dist_caps_t caps;
    make_caps(&caps);
    char request_key[FCI_DIST_KEY_CAP];
    fci_dist_request_key(&caps, lang, input_hex, args, argc, request_key);
    if (request_key[0] == '\0') return 400;
    char body[2048];
    (void)snprintf(body, sizeof(body),
                   "{\"request_key\":\"%s\",\"input_key\":\"%s\",\"lang\":\"%s\","
                   "\"os\":\"%s\",\"arch\":\"%s\",\"compiler_id\":\"%s\","
                   "\"args\":[%s],\"timeout_ms\":%u}",
                   request_key, input_hex, lang, caps.os, caps.arch,
                   caps.compiler_id, arg_json, (unsigned)timeout_ms);
    char *resp = NULL;
    int st = call_http(client, "POST", "/dist/jobs", body, &resp);
    if (st == 200 && id_out != NULL) *id_out = json_u64_field(resp, "job_id");
    free(resp);
    return st;
}

static char *wait_state(const fci_dist_http_client_t *client, uint64_t id,
                        const char *state, uint32_t timeout_ms) {
    uint32_t waited = 0U;
    char *last = NULL;
    while (waited <= timeout_ms) {
        char path[64];
        (void)snprintf(path, sizeof(path), "/dist/jobs/%llu",
                       (unsigned long long)id);
        char *resp = NULL;
        if (call_http(client, "GET", path, NULL, &resp) == 200) {
            char needle[64];
            (void)snprintf(needle, sizeof(needle), "\"state\":\"%s\"", state);
            if (json_has(resp, needle)) {
                free(last);
                return resp;
            }
            free(last);
            last = resp;
        } else {
            free(resp);
        }
        fci_sleep_ms(25U);
        waited += 25U;
    }
    if (last != NULL) {
        fprintf(stderr, "wait_state(id=%llu, want=%s) timed out; last=%s\n",
                (unsigned long long)id, state, last);
    }
    free(last);
    return NULL;
}

static char *wait_terminal(const fci_dist_http_client_t *client, uint64_t id,
                           uint32_t timeout_ms) {
    uint32_t waited = 0U;
    while (waited <= timeout_ms) {
        char path[64];
        (void)snprintf(path, sizeof(path), "/dist/jobs/%llu",
                       (unsigned long long)id);
        char *resp = NULL;
        if (call_http(client, "GET", path, NULL, &resp) == 200) {
            if (json_has(resp, "\"state\":\"failed\"") ||
                json_has(resp, "\"state\":\"expired\"")) {
                return resp;
            }
        }
        free(resp);
        fci_sleep_ms(25U);
        waited += 25U;
    }
    return NULL;
}

static void test_arg_safety(void) {
    EXPECT_TRUE(fci_dist_worker_arg_safe("-O2"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-fPIC"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-Wall"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-Wpedantic"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-Wpointer-arith"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-Wlogical-op"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-fsanitize=address,undefined"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-std=c11"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-march=x86-64"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-fdist-fail"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-o"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-output.o"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("--output=evil.o"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-c"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-I."));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-DNDEBUG"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("@args.rsp"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-include header.h"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("--include=evil.h"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-x"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("input.c"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe(""));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("--"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-###"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-fplugin=evil.so"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-fpass-plugin=evil.so"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-load"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-Xclang"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-Wa"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-Wl"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-Wp"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-L/tmp"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-lfoo"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-F/tmp"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-iframework/tmp"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-wrapper"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("--wrapper"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-ivfsoverlay=x"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-fsanitize-ignorelist=x"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-gsplit-dwarf"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-target"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("--target=x86_64-linux-gnu"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-flto"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-fuse-ld=lld"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-embed-dir=."));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-specs=evil.specs"));

    /* Regression (#127): strict allowlist blocks driver-mode, clang-cl outputs,
     * offload/diagnostics/profiling file-I/O flags, and path injection. */
    EXPECT_TRUE(fci_dist_worker_arg_safe("-O0"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-O3"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-Os"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-g0"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-fvisibility=hidden"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-fno-omit-frame-pointer"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-fno-strict-aliasing"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-m64"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-mavx2"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-mno-red-zone"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-std=c++20"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-std=iso9899:1999"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-Werror=return-type"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-Wno-unused-parameter"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("--driver-mode=cl"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-clang:-fplugin=evil.so"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-clang:-o/tmp/pwn"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-Fo/tmp/pwn"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-Fa/tmp/pwn"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-Fi/tmp/pwn"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-Fd/tmp/pwn"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-fembed-offload-object=/etc/passwd"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-fdiagnostics-add-output=text:file=/tmp/pwn"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("--dependency-file=/tmp/pwn"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("--serialize-diagnostics=/tmp/pwn"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-foptimization-record-file=/tmp/pwn"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("--resource-dir=/tmp/evil"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("--gcc-install-dir=/tmp/evil"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-iplugindir=/tmp/evil"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-fprofile-generate=/tmp/evil"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-fdump-tree-all"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-ftime-trace=/tmp/evil"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-save-temps"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-mllvm"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-Wa,-I/tmp"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-Wl,--script=/etc/passwd"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-Wp,-include,/etc/passwd"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-fvisibility=/etc/passwd"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-fsanitize=address,/etc/passwd"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-march=../evil"));
}

static bool input_str_safe(const char *s) {
    return fci_dist_worker_input_safe((const uint8_t *)s, strlen(s));
}

static void test_input_safety(void) {
    /* Benign preprocessed C/C++ with linemarkers, digit separators, normal strings,
     * comments, and harmless inline assembly must be accepted. */
    EXPECT_TRUE(input_str_safe(
        "# 1 \"unit.c\"\n"
        "#pragma once\n"
        "int million = 1'000'000;\n"
        "const char *doc = \".incbin \\\"/etc/passwd\\\"\";\n"
        "/* .incbin \"/etc/passwd\" */\n"
        "void f(void) { __asm__ volatile(\"nop\" : : : \"memory\"); }\n"
        "int g(void) { register int r asm(\"rax\"); return r; }\n"));

    /* Inline assembly file-read & macro obfuscation directives must be rejected. */
    EXPECT_TRUE(!input_str_safe("__asm__(\".incbin \\\"/etc/passwd\\\"\");\n"));
    EXPECT_TRUE(!input_str_safe("asm(\".INCBIN \\\"/proc/self/environ\\\"\");\n"));
    EXPECT_TRUE(!input_str_safe("__asm__(\".inc\" \"bin \\\"/etc/passwd\\\"\");\n"));
    EXPECT_TRUE(!input_str_safe("__asm__(\"\\x2e\\x69\\x6e\\x63\\x62\\x69\\x6e \\\"/etc/passwd\\\"\");\n"));
    EXPECT_TRUE(!input_str_safe("__asm__(\"\\056include \\\"/etc/passwd\\\"\");\n"));
    EXPECT_TRUE(!input_str_safe("__asm__(\"\\u002eincbin \\\"/etc/passwd\\\"\");\n"));
    EXPECT_TRUE(!input_str_safe("asm(R\"(.incbin \"/etc/passwd\")\");\n"));
    EXPECT_TRUE(!input_str_safe("__asm__(\".inc\\\nbin \\\"/etc/passwd\\\"\");\n"));
    EXPECT_TRUE(!input_str_safe("__asm__(\".macro m a,b\\n\\\\a\\\\b \\\"/etc/passwd\\\"\\n.endm\");\n"));
    EXPECT_TRUE(!input_str_safe("__asm__(\".altmacro\\n\");\n"));
    EXPECT_TRUE(!input_str_safe("asm(make_asm_str());\n"));
    EXPECT_TRUE(!input_str_safe("void f(void) { __asm { .incbin \"/etc/passwd\" } }\n"));

    /* Raw preprocessor file-include directives in preprocessed input must be rejected. */
    EXPECT_TRUE(!input_str_safe("#include \"/etc/passwd\"\n"));
    EXPECT_TRUE(!input_str_safe("#include_next <stdio.h>\n"));
    EXPECT_TRUE(!input_str_safe("#import \"/etc/passwd\"\n"));
    EXPECT_TRUE(!input_str_safe("#embed \"/etc/passwd\"\n"));
}

static void test_compiler_id(void) {
    char a[FCI_DIST_COMPILER_ID_CAP];
    char b[FCI_DIST_COMPILER_ID_CAP];
    fci_err_t err;
    fci_err_clear(&err);
    fci_status_t sa = fci_dist_compiler_id(FASTCI_FAKE_CC, a, &err);
    if (sa != FCI_OK) fprintf(stderr, "compiler id a failed: %s\n", err.msg);
    EXPECT_TRUE(sa == FCI_OK);
    fci_status_t sb = fci_dist_compiler_id(FASTCI_FAKE_CC, b, &err);
    if (sb != FCI_OK) fprintf(stderr, "compiler id b failed: %s\n", err.msg);
    EXPECT_TRUE(sb == FCI_OK);
    EXPECT_TRUE(strlen(a) == 64U);
    EXPECT_TRUE(strcmp(a, b) == 0);
}

static void test_client_flow(const char *url) {
    char src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH];
    char work[FCI_MAX_PATH];
    EXPECT_TRUE(fci_path_join(src, sizeof(src), g_root, "client_src.c") == FCI_OK);
    EXPECT_TRUE(fci_path_join(obj, sizeof(obj), g_root, "client_obj.o") == FCI_OK);
    EXPECT_TRUE(fci_path_join(work, sizeof(work), g_root, "client-work") == FCI_OK);
    (void)fci_remove_file(obj);
    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int distributed = 1;\n";
    EXPECT_TRUE(fci_write_file_atomic(src, text, strlen(text), 0644U, &err) == FCI_OK);

    const char *argv[6] = {FASTCI_FAKE_CC, "-O2", "-c", src, "-o", obj};
    fci_dist_client_opts_t o;
    memset(&o, 0, sizeof(o));
    o.scheduler_url   = url;
    o.scheduler_token = "worker-test-token";
    o.cas_url         = g_remote_url;
    o.compiler_path   = FASTCI_FAKE_CC;
    o.compiler_id     = g_compiler_id;
    o.work_root       = work;
    o.timeout_ms      = 5000U;
    o.job_timeout_ms  = 5000U;
    o.http_timeout_ms = 2000U;
    fci_dist_client_req_t r;
    memset(&r, 0, sizeof(r));
    r.argv     = argv;
    r.argc     = 6U;
    r.src_file = src;
    r.obj_file = obj;
    r.lang     = "c";
    fci_err_clear(&err);
    fci_status_t st = fci_dist_client_compile(&o, &r, &err);
    if (st != FCI_OK) fprintf(stderr, "client compile failed: %s\n", err.msg);
    EXPECT_TRUE(st == FCI_OK);
    uint8_t *obj_data = NULL;
    size_t   obj_len = 0U;
    EXPECT_TRUE(fci_read_file(obj, 1024U, &obj_data, &obj_len, &err) == FCI_OK);
    const char *expect = "FAKEOBJ\nint distributed = 1;\n";
    EXPECT_EQ_U64(obj_len, strlen(expect));
    if (obj_data != NULL) EXPECT_TRUE(memcmp(obj_data, expect, obj_len) == 0);
    free(obj_data);

    /* Regression (#127): preprocessor must NOT receive -P so # <line> "<file>"
     * linemarkers survive end-to-end remote compilation. */
    char lm_src[FCI_MAX_PATH], lm_obj[FCI_MAX_PATH];
    EXPECT_TRUE(fci_path_join(lm_src, sizeof(lm_src), g_root, "client_lm.c") == FCI_OK);
    EXPECT_TRUE(fci_path_join(lm_obj, sizeof(lm_obj), g_root, "client_lm.o") == FCI_OK);
    const char *lm_text = "/*FASTCI_CHECK_LINEMARKERS*/\nint line_ok = 1;\n";
    EXPECT_TRUE(fci_write_file_atomic(lm_src, lm_text, strlen(lm_text), 0644U, &err) == FCI_OK);
    (void)fci_remove_file(lm_obj);
    const char *lm_argv[6] = {FASTCI_FAKE_CC, "-O2", "-c", lm_src, "-o", lm_obj};
    r.argv     = lm_argv;
    r.argc     = 6U;
    r.src_file = lm_src;
    r.obj_file = lm_obj;
    fci_err_clear(&err);
    st = fci_dist_client_compile(&o, &r, &err);
    if (st != FCI_OK) fprintf(stderr, "client linemarker compile failed: %s\n", err.msg);
    EXPECT_TRUE(st == FCI_OK);
    obj_data = NULL;
    obj_len  = 0U;
    EXPECT_TRUE(fci_read_file(lm_obj, 1024U, &obj_data, &obj_len, &err) == FCI_OK);
    const char *expect_lm = "FAKEOBJ\n# 1 \"orig.c\"\n/*FASTCI_CHECK_LINEMARKERS*/\nint line_ok = 1;\n";
    EXPECT_EQ_U64(obj_len, strlen(expect_lm));
    if (obj_data != NULL && obj_len == strlen(expect_lm)) {
        EXPECT_TRUE(memcmp(obj_data, expect_lm, obj_len) == 0);
    }
    free(obj_data);
    r.src_file = src;
    r.obj_file = obj;

    /* Unsupported flags make the client decline before touching the network. */
    const char *bad_argv[6] = {FASTCI_FAKE_CC, "-O2", "-fplugin=evil.so", "-c", src, obj};
    r.argv = bad_argv;
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_client_compile(&o, &r, &err) != FCI_OK);
}

typedef struct {
    fci_dist_http_opts_t opts;
    fci_dist_http_ctl_t *ctl;
    fci_thread_t        *thread;
    int                  requests;
} bad_health_srv_t;

static void test_bad_health_handler(const fci_dist_http_req_t *req,
                                    fci_dist_http_resp_t *resp, void *user) {
    (void)req;
    int *requests = (int *)user;
    (*requests)++;
    const char *body = "{\"error\":\"down\"}";
    resp->status = 500;
    resp->body = (char *)malloc(strlen(body) + 1U);
    if (resp->body != NULL) {
        memcpy(resp->body, body, strlen(body) + 1U);
        resp->body_len = strlen(body);
    }
}

void test_bad_health_srv_main(void *arg) {
    bad_health_srv_t *s = (bad_health_srv_t *)arg;
    fci_err_t err;
    fci_err_clear(&err);
    (void)fci_dist_http_serve(&s->opts, test_bad_health_handler, &s->requests, &err);
}

static void test_client_fallbacks(const char *url) {
    char src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH];
    char work[FCI_MAX_PATH];
    EXPECT_TRUE(fci_path_join(src, sizeof(src), g_root, "fallback_src.c") == FCI_OK);
    EXPECT_TRUE(fci_path_join(obj, sizeof(obj), g_root, "fallback_obj.o") == FCI_OK);
    EXPECT_TRUE(fci_path_join(work, sizeof(work), g_root, "fallback-work") == FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fallback = 1;\n";
    EXPECT_TRUE(fci_write_file_atomic(src, text, strlen(text), 0644U, &err) == FCI_OK);
    const char *argv[6] = {FASTCI_FAKE_CC, "-O2", "-c", src, "-o", obj};

    fci_dist_client_opts_t o;
    memset(&o, 0, sizeof(o));
    o.scheduler_url   = url;
    o.scheduler_token = "wrong-token";
    o.cas_url         = g_remote_url;
    o.compiler_path   = FASTCI_FAKE_CC;
    o.compiler_id     = g_compiler_id;
    o.work_root       = work;
    o.timeout_ms      = 500U;
    o.job_timeout_ms  = 500U;
    o.http_timeout_ms = 300U;
    fci_dist_client_req_t r;
    memset(&r, 0, sizeof(r));
    r.argv     = argv;
    r.argc     = 6U;
    r.src_file = src;
    r.obj_file = obj;
    r.lang     = "c";
    (void)fci_remove_file(obj);
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_client_compile(&o, &r, &err) != FCI_OK);
    EXPECT_TRUE(!fci_file_exists(obj));

    /* A 5xx /healthz response must also mean "no usable scheduler" and stop the
     * client before it preprocesses/uploads/submits anything. */
    {
        bad_health_srv_t srv;
        memset(&srv, 0, sizeof(srv));
        srv.ctl = fci_dist_http_ctl_create();
        EXPECT_TRUE(srv.ctl != NULL);
        srv.opts.bind_host = "127.0.0.1";
        srv.opts.port      = 0U;
        srv.opts.ctl       = srv.ctl;
        srv.opts.quiet     = true;
        srv.thread = fci_thread_create(test_bad_health_srv_main, &srv);
        EXPECT_TRUE(srv.thread != NULL);
        for (uint32_t i = 0U; i < 500U && !fci_dist_http_ctl_ready(srv.ctl); ++i) {
            fci_sleep_ms(10U);
        }
        char bad_url[64];
        (void)snprintf(bad_url, sizeof(bad_url), "http://127.0.0.1:%u",
                       (unsigned)fci_dist_http_ctl_port(srv.ctl));
        char work_bad[FCI_MAX_PATH];
        EXPECT_TRUE(fci_path_join(work_bad, sizeof(work_bad), g_root, "bad-health-work") ==
                      FCI_OK);
        o.scheduler_url   = bad_url;
        o.scheduler_token = "worker-test-token";
        o.work_root       = work_bad;
        (void)fci_remove_file(obj);
        fci_err_clear(&err);
        EXPECT_TRUE(fci_dist_client_compile(&o, &r, &err) != FCI_OK);
        EXPECT_TRUE(!fci_file_exists(obj));
        EXPECT_EQ_U64(srv.requests, 1);
        fci_dist_http_ctl_stop(srv.ctl);
        fci_thread_join(srv.thread);
        fci_dist_http_ctl_destroy(srv.ctl);
    }

    /* A scheduler without workers must fail quickly and leave the output absent. */
    svc_fixture_t empty;
    if (start_service(&empty)) {
        char empty_url[64];
        (void)snprintf(empty_url, sizeof(empty_url), "http://127.0.0.1:%u",
                       (unsigned)fci_dist_http_ctl_port(empty.ctl));
        o.scheduler_url   = empty_url;
        o.scheduler_token = "worker-test-token";
        o.timeout_ms      = 700U;
        o.job_timeout_ms  = 700U;
        (void)fci_remove_file(obj);
        fci_err_clear(&err);
        EXPECT_TRUE(fci_dist_client_compile(&o, &r, &err) != FCI_OK);
        EXPECT_TRUE(!fci_file_exists(obj));
        stop_service(&empty);

        /* An unreachable scheduler must also fall back immediately. */
        (void)fci_remove_file(obj);
        fci_err_clear(&err);
        EXPECT_TRUE(fci_dist_client_compile(&o, &r, &err) != FCI_OK);
        EXPECT_TRUE(!fci_file_exists(obj));
    }

    /* Dangling -x at end of argv must be rejected. */
    const char *dangling_x[6] = {FASTCI_FAKE_CC, "-c", src, "-o", obj, "-x"};
    r.argv = dangling_x;
    r.argc = 6U;
    o.scheduler_url   = url;
    o.scheduler_token = "worker-test-token";
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_client_compile(&o, &r, &err) != FCI_OK);
}

static void test_client_args(void) {
    const char *argv[9] = {"cc", "-O2", "-Iinclude", "-DNAME=1", "-g",
                           "-c", "x.c", "-o", "x.o"};
    const char *out[8];
    size_t n = 0U;
    EXPECT_TRUE(!fci_dist_client_forward_args(argv, 9U, "x.c", "x.o", out, 8U, &n));
    const char *ok_argv[6] = {"cc", "-O2", "-Iinclude", "-DNAME=1", "-c", "x.c"};
    EXPECT_TRUE(fci_dist_client_forward_args(ok_argv, 6U, "x.c", "x.o", out, 8U, &n));
    EXPECT_EQ_U64(n, 1U);
    if (n == 1U) EXPECT_TRUE(strcmp(out[0], "-O2") == 0);
    const char *x_argv[7] = {"cc", "-x", "c++", "-O2", "-c", "x.c", "x.o"};
    n = 0U;
    EXPECT_TRUE(fci_dist_client_forward_args(x_argv, 7U, "x.c", "x.o", out, 8U, &n));
    EXPECT_EQ_U64(n, 1U);
    if (n == 1U) EXPECT_TRUE(strcmp(out[0], "-O2") == 0);
    const char *m_argv[8] = {"cc", "-M", "-MM", "-march=x86-64", "-m64", "-c", "x.c", "x.o"};
    n = 0U;
    EXPECT_TRUE(fci_dist_client_forward_args(m_argv, 8U, "x.c", "x.o", out, 8U, &n));
    EXPECT_EQ_U64(n, 2U);
    if (n == 2U) {
        EXPECT_TRUE(strcmp(out[0], "-march=x86-64") == 0);
        EXPECT_TRUE(strcmp(out[1], "-m64") == 0);
    }
    EXPECT_TRUE(strcmp(fci_dist_client_lang(NULL, "x.c"), "c") == 0);
    EXPECT_TRUE(strcmp(fci_dist_client_lang("g++", "x.c"), "c++") == 0);
    EXPECT_TRUE(strcmp(fci_dist_client_lang("gcc", "x.cpp"), "c++") == 0);
    EXPECT_TRUE(strcmp(fci_dist_client_lang("gcc", "x.c++"), "c++") == 0);
    EXPECT_TRUE(strcmp(fci_dist_client_lang("gcc", "x.cp"), "c++") == 0);
    EXPECT_TRUE(strcmp(fci_dist_client_lang("gcc", "x.ii"), "c++") == 0);
    EXPECT_TRUE(fci_dist_client_lang("gcc", "x.m") == NULL);
}

static void test_ccache_hook(const char *url) {
    char src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH];
    char cache[FCI_MAX_PATH];
    EXPECT_TRUE(fci_path_join(src, sizeof(src), g_root, "hook_src.c") == FCI_OK);
    EXPECT_TRUE(fci_path_join(obj, sizeof(obj), g_root, "hook_obj.o") == FCI_OK);
    EXPECT_TRUE(fci_path_join(cache, sizeof(cache), g_root, "ccache") == FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int hook_value = 7;\n";
    EXPECT_TRUE(fci_write_file_atomic(src, text, strlen(text), 0644U, &err) == FCI_OK);
    (void)fci_remove_file(obj);

    fci_ccache_opts_t opts;
    memset(&opts, 0, sizeof(opts));
    opts.cache_dir          = cache;
    opts.dist_url           = url;
    opts.dist_token         = "worker-test-token";
    opts.dist_cas_url       = g_remote_url;
    opts.dist_compiler_id   = g_compiler_id;
    opts.dist_timeout_ms    = 5000U;
    fci_ccache_stats_t stats;
    memset(&stats, 0, sizeof(stats));
    const char *argv[6] = {FASTCI_FAKE_CC, "-O2", "-c", src, "-o", obj};
    fci_err_clear(&err);
    fci_status_t st = fci_ccache_exec(&opts, argv, 6U, &stats, &err);
    if (st != FCI_OK) fprintf(stderr, "ccache hook failed: %s\n", err.msg);
    EXPECT_TRUE(st == FCI_OK);
    EXPECT_EQ_U64(stats.exit_code, 0U);
    EXPECT_TRUE(stats.distributed);
    uint8_t *data = NULL;
    size_t   len = 0U;
    EXPECT_TRUE(fci_read_file(obj, 1024U, &data, &len, &err) == FCI_OK);
    const char *expect = "FAKEOBJ\nint hook_value = 7;\n";
    EXPECT_EQ_U64(len, strlen(expect));
    if (data != NULL) EXPECT_TRUE(memcmp(data, expect, len) == 0);
    free(data);

    /* Second invocation must restore the locally stored object, not resubmit. */
    memset(&stats, 0, sizeof(stats));
    (void)fci_remove_file(obj);
    fci_err_clear(&err);
    st = fci_ccache_exec(&opts, argv, 6U, &stats, &err);
    EXPECT_TRUE(st == FCI_OK);
    EXPECT_TRUE(stats.cache_hit);
    EXPECT_TRUE(!stats.distributed);
    EXPECT_TRUE(fci_file_exists(obj));

    /* Regression (#127): distributed result pushed to remote CAS must yield a
     * verified remote_hit on a fresh cold local cache. */
    char src_rem[FCI_MAX_PATH], obj_rem[FCI_MAX_PATH];
    char cache_r1[FCI_MAX_PATH], cache_r2[FCI_MAX_PATH];
    EXPECT_TRUE(fci_path_join(src_rem,  sizeof(src_rem),  g_root, "hook_rem_src.c") == FCI_OK);
    EXPECT_TRUE(fci_path_join(obj_rem,  sizeof(obj_rem),  g_root, "hook_rem_obj.o") == FCI_OK);
    EXPECT_TRUE(fci_path_join(cache_r1, sizeof(cache_r1), g_root, "ccache_r1") == FCI_OK);
    EXPECT_TRUE(fci_path_join(cache_r2, sizeof(cache_r2), g_root, "ccache_r2") == FCI_OK);
    const char *text_rem = "int hook_remote_value = 42;\n";
    EXPECT_TRUE(fci_write_file_atomic(src_rem, text_rem, strlen(text_rem), 0644U, &err) == FCI_OK);
    (void)fci_remove_file(obj_rem);
    const char *argv_rem[6] = {FASTCI_FAKE_CC, "-O2", "-c", src_rem, "-o", obj_rem};

    fci_ccache_opts_t ropts;
    memset(&ropts, 0, sizeof(ropts));
    ropts.cache_dir        = cache_r1;
    ropts.remote_url       = g_remote_url;
    ropts.dist_url         = url;
    ropts.dist_token       = "worker-test-token";
    ropts.dist_cas_url     = g_remote_url;
    ropts.dist_compiler_id = g_compiler_id;
    ropts.dist_timeout_ms  = 5000U;
    memset(&stats, 0, sizeof(stats));
    fci_err_clear(&err);
    st = fci_ccache_exec(&ropts, argv_rem, 6U, &stats, &err);
    EXPECT_TRUE(st == FCI_OK);
    EXPECT_EQ_U64(stats.exit_code, 0U);
    EXPECT_TRUE(stats.distributed);

    /* Cold local cache (cache_r2) must hit the remote CAS entry pushed above! */
    (void)fci_remove_file(obj_rem);
    ropts.cache_dir = cache_r2;
    ropts.dist_url  = NULL;
    memset(&stats, 0, sizeof(stats));
    fci_err_clear(&err);
    st = fci_ccache_exec(&ropts, argv_rem, 6U, &stats, &err);
    EXPECT_TRUE(st == FCI_OK);
    EXPECT_EQ_U64(stats.exit_code, 0U);
    EXPECT_TRUE(stats.cache_hit);
    EXPECT_TRUE(stats.remote_hit);
    EXPECT_TRUE(!stats.distributed);
    data = NULL;
    len  = 0U;
    EXPECT_TRUE(fci_read_file(obj_rem, 1024U, &data, &len, &err) == FCI_OK);
    const char *expect_rem = "FAKEOBJ\nint hook_remote_value = 42;\n";
    EXPECT_EQ_U64(len, strlen(expect_rem));
    if (data != NULL) EXPECT_TRUE(memcmp(data, expect_rem, len) == 0);
    free(data);

    /* Distributed failure (bad token) must still produce the object locally. */
    char src2[FCI_MAX_PATH];
    char obj2[FCI_MAX_PATH];
    EXPECT_TRUE(fci_path_join(src2, sizeof(src2), g_root, "hook_fb_src.c") == FCI_OK);
    EXPECT_TRUE(fci_path_join(obj2, sizeof(obj2), g_root, "hook_fb_obj.o") == FCI_OK);
    const char *text2 = "int hook_fallback = 9;\n";
    EXPECT_TRUE(fci_write_file_atomic(src2, text2, strlen(text2), 0644U, &err) == FCI_OK);
    (void)fci_remove_file(obj2);
    const char *argv2[6] = {FASTCI_FAKE_CC, "-O2", "-c", src2, "-o", obj2};
    opts.dist_token   = "wrong-token";
    opts.dist_timeout_ms = 500U;
    memset(&stats, 0, sizeof(stats));
    fci_err_clear(&err);
    st = fci_ccache_exec(&opts, argv2, 6U, &stats, &err);
    EXPECT_TRUE(st == FCI_OK);
    EXPECT_EQ_U64(stats.exit_code, 0U);
    EXPECT_TRUE(!stats.distributed);
    EXPECT_TRUE(fci_file_exists(obj2));
}

static void test_worker_flow(svc_fixture_t *svc, worker_fixture_t *worker) {
    fci_dist_http_client_t c;
    EXPECT_TRUE(make_client(svc, &c));

    char input1[FCI_DIST_KEY_CAP];
    EXPECT_TRUE(upload_input("int value = 1;\n", input1));
    uint64_t id1 = 0U;
    EXPECT_STATUS(submit_job(svc, &c, input1, "c", NULL, 0U, 10000U, &id1), 200);
    char *done = wait_state(&c, id1, "done", 30000U);
    EXPECT_TRUE(done != NULL);
    if (done != NULL) {
        uint64_t oid = json_u64_field(done, "id");
        EXPECT_EQ_U64(oid, id1);
        const char *p = strstr(done, "\"object_key\":\"");
        EXPECT_TRUE(p != NULL);
        if (p != NULL) {
            p += 14;
            char obj[FCI_DIST_KEY_CAP];
            size_t n = 0U;
            while (n + 1U < sizeof(obj) && p[n] != '\0' && p[n] != '"') n++;
            memcpy(obj, p, n);
            obj[n] = '\0';
            char  *data = NULL;
            size_t len  = 0U;
            EXPECT_TRUE(fetch_object(obj, &data, &len));
            const char *expect = "FAKEOBJ\nint value = 1;\n";
            EXPECT_EQ_U64(len, strlen(expect));
            if (data != NULL) {
                EXPECT_TRUE(memcmp(data, expect, len) == 0);
            }
            free(data);
        }
    }
    free(done);

    /* Compiler failure is reported, not treated as a distributed success. */
    char input2[FCI_DIST_KEY_CAP];
    EXPECT_TRUE(upload_input("int value = 2;\n", input2));
    const char *fail_args[1] = {"-fdist-fail"};
    uint64_t id2 = 0U;
    EXPECT_STATUS(submit_job(svc, &c, input2, "c", fail_args, 1U, 10000U, &id2), 200);
    done = wait_state(&c, id2, "failed", 30000U);
    EXPECT_TRUE(done != NULL);
    EXPECT_TRUE(json_has(done, "compiler exited 3"));
    free(done);

    /* A hung compiler is killed at the job deadline. */
    char input3[FCI_DIST_KEY_CAP];
    EXPECT_TRUE(upload_input("int value = 3;\n", input3));
    const char *hang_args[1] = {"-fdist-hang"};
    uint64_t id3 = 0U;
    EXPECT_STATUS(submit_job(svc, &c, input3, "c", hang_args, 1U, 300U, &id3), 200);
    done = wait_terminal(&c, id3, 30000U);
    EXPECT_TRUE(done != NULL);
    if (done != NULL && json_has(done, "\"state\":\"failed\"")) {
        EXPECT_TRUE(json_has(done, "timed out"));
    }
    free(done);

    /* Missing input blob fails the job; the client can fall back locally. */
    char missing[FCI_DIST_KEY_CAP];
    memset(missing, 'f', 64U);
    missing[64] = '\0';
    uint64_t id4 = 0U;
    EXPECT_STATUS(submit_job(svc, &c, missing, "c", NULL, 0U, 5000U, &id4), 200);
    done = wait_state(&c, id4, "failed", 30000U);
    EXPECT_TRUE(done != NULL);
    EXPECT_TRUE(json_has(done, "input blob unavailable"));
    free(done);

    /* Unsafe forwarded flags are rejected by the worker. */
    char input5[FCI_DIST_KEY_CAP];
    EXPECT_TRUE(upload_input("int value = 5;\n", input5));
    const char *unsafe_args[1] = {"-o"};
    uint64_t id5 = 0U;
    EXPECT_STATUS(submit_job(svc, &c, input5, "c", unsafe_args, 1U, 5000U, &id5), 200);
    done = wait_state(&c, id5, "failed", 30000U);
    EXPECT_TRUE(done != NULL);
    EXPECT_TRUE(json_has(done, "invalid job payload"));
    free(done);

    /* Regression (#127): driver-mode & clang-cl escape flags are rejected end-to-end. */
    char input5b[FCI_DIST_KEY_CAP];
    EXPECT_TRUE(upload_input("int value = 55;\n", input5b));
    const char *escape_args[1] = {"--driver-mode=cl"};
    uint64_t id5b = 0U;
    EXPECT_STATUS(submit_job(svc, &c, input5b, "c", escape_args, 1U, 5000U, &id5b), 200);
    done = wait_state(&c, id5b, "failed", 30000U);
    EXPECT_TRUE(done != NULL);
    EXPECT_TRUE(json_has(done, "invalid job payload"));
    free(done);

    /* Regression (#127): .incbin inline assembly file-read is rejected before spawn. */
    char input6[FCI_DIST_KEY_CAP];
    EXPECT_TRUE(upload_input("__asm__(\".incbin \\\"/etc/passwd\\\"\");\n", input6));
    uint64_t id6 = 0U;
    EXPECT_STATUS(submit_job(svc, &c, input6, "c", NULL, 0U, 5000U, &id6), 200);
    done = wait_state(&c, id6, "failed", 30000U);
    EXPECT_TRUE(done != NULL);
    EXPECT_TRUE(json_has(done, "disallowed directive"));
    free(done);

    /* Regression (#127): worker secrets in parent env must NOT leak to compiler child. */
    char input7[FCI_DIST_KEY_CAP];
    EXPECT_TRUE(upload_input("/*FASTCI_CHECK_NO_SECRET_ENV*/\nint clean_env = 1;\n", input7));
    uint64_t id7 = 0U;
    EXPECT_STATUS(submit_job(svc, &c, input7, "c", NULL, 0U, 10000U, &id7), 200);
    done = wait_state(&c, id7, "done", 30000U);
    EXPECT_TRUE(done != NULL);
    free(done);

    /* Both worker slots can execute concurrently; objects stay distinct. */
    uint64_t conc_ids[4];
    char     conc_inputs[4][FCI_DIST_KEY_CAP];
    for (uint32_t i = 0U; i < 4U; ++i) {
        char src[64];
        (void)snprintf(src, sizeof(src), "int conc_%u;\n", (unsigned)i);
        EXPECT_TRUE(upload_input(src, conc_inputs[i]));
        EXPECT_STATUS(submit_job(svc, &c, conc_inputs[i], "c", NULL, 0U,
                                 10000U, &conc_ids[i]), 200);
    }
    for (uint32_t i = 0U; i < 4U; ++i) {
        char *body = wait_state(&c, conc_ids[i], "done", 30000U);
        EXPECT_TRUE(body != NULL);
        free(body);
    }

    (void)worker;
}

static bool upload_bytes(const uint8_t *buf, size_t len,
                         char out_hex[FCI_DIST_KEY_CAP]);

static void test_oversized_input_not_committed_to_worker_cas(void) {
    svc_fixture_t svc;
    if (!start_service(&svc)) {
        EXPECT_TRUE(false);
        return;
    }
    char url[64];
    (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u",
                   (unsigned)fci_dist_http_ctl_port(svc.ctl));

    worker_fixture_t w;
    memset(&w, 0, sizeof(w));
    w.ctl = fci_dist_http_ctl_create();
    EXPECT_TRUE(w.ctl != NULL);
    if (w.ctl == NULL) {
        stop_service(&svc);
        return;
    }
    EXPECT_TRUE(fci_path_join(w.work_root, sizeof(w.work_root), g_root,
                              "oversize_worker") == FCI_OK);
    w.opts.scheduler_url    = url;
    w.opts.scheduler_token  = "worker-test-token";
    w.opts.cas_url          = g_remote_url;
    w.opts.worker_id        = "worker-oversize";
    w.opts.compiler_path    = FASTCI_FAKE_CC;
    w.opts.compiler_id      = g_compiler_id;
    w.opts.work_root        = w.work_root;
    w.opts.slots            = 1U;
    w.opts.poll_interval_ms = 20U;
    w.opts.http_timeout_ms  = 3000U;
    w.opts.max_input_bytes  = 16U;
    w.opts.ctl              = w.ctl;
    w.opts.quiet            = true;
    w.thread = fci_thread_create(worker_thread_main, &w);
    EXPECT_TRUE(w.thread != NULL);
    if (w.thread == NULL) {
        fci_dist_http_ctl_destroy(w.ctl);
        stop_service(&svc);
        return;
    }

    fci_dist_http_client_t c;
    EXPECT_TRUE(make_client(&svc, &c));
    char big[33];
    memset(big, 'B', 32U);
    big[32] = '\0';
    char input_hex[FCI_DIST_KEY_CAP];
    EXPECT_TRUE(upload_bytes((const uint8_t *)big, 32U, input_hex));
    uint64_t id = 0U;
    EXPECT_STATUS(submit_job(&svc, &c, input_hex, "c", NULL, 0U, 10000U, &id), 200);
    char *body = wait_state(&c, id, "failed", 30000U);
    EXPECT_TRUE(body != NULL);
    if (body != NULL) {
        EXPECT_TRUE(json_has(body, "input blob unavailable"));
        free(body);
    }
    char blob_path[FCI_MAX_PATH + 128U];
    char shard[3] = { input_hex[0], input_hex[1], '\0' };
    (void)snprintf(blob_path, sizeof(blob_path), "%s/cas/blobs/%s/%s.blob",
                   w.work_root, shard, input_hex);
    EXPECT_TRUE(!fci_file_exists(blob_path));

    stop_worker(&w);
    stop_service(&svc);
}

static void test_set_env_var(const char *k, const char *v) {
#if defined(_WIN32)
    (void)_putenv_s(k, v != NULL ? v : "");
#else
    if (v != NULL) {
        (void)setenv(k, v, 1);
    } else {
        (void)unsetenv(k);
    }
#endif
}

static bool upload_bytes(const uint8_t *buf, size_t len,
                         char out_hex[FCI_DIST_KEY_CAP]) {
    fci_digest_t dig;
    fci_blake3_hash(buf, len, &dig);
    fci_digest_to_hex(&dig, out_hex);
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_cas_put_blob_mem(&g_local_cas, &dig, buf, len, &err) != FCI_OK) {
        return false;
    }
    fci_remote_cas_push_blob(g_remote, &g_local_cas, &dig);
    return true;
}

static int submit_archive_job(const svc_fixture_t *f,
                              const fci_dist_http_client_t *client,
                              const char *input_hex, const char *lang,
                              const char *entry_path, uint32_t timeout_ms,
                              uint64_t *id_out) {
    (void)f;
    fci_dist_caps_t caps;
    make_caps(&caps);
    char req_key[FCI_DIST_KEY_CAP];
    fci_dist_request_key_v3(&caps, lang, "archive", entry_path, input_hex,
                            NULL, 0U, req_key);
    char body[1024];
    (void)snprintf(body, sizeof(body),
                   "{\"request_key\":\"%s\",\"input_key\":\"%s\","
                   "\"input_mode\":\"archive\",\"entry_path\":\"%s\","
                   "\"os\":\"%s\",\"arch\":\"%s\",\"compiler_id\":\"%s\","
                   "\"lang\":\"%s\",\"timeout_ms\":%u}",
                   req_key, input_hex, entry_path, caps.os, caps.arch,
                   caps.compiler_id, lang, (unsigned)timeout_ms);
    char *resp = NULL;
    int st = call_http(client, "POST", "/dist/jobs", body, &resp);
    if (st == 200 && id_out != NULL) {
        *id_out = json_u64_field(resp, "job_id");
    }
    free(resp);
    return st;
}

static void test_phase2_args_and_archive_safety(void) {
    /* Multi-language arg allowlist (preproc vs archive). */
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("c", "archive", "-Iinc"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("c", "archive", "-I."));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("c", "archive", "-DFOO=1"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("c", "archive", "-UBAR"));
    /* Macro aliases must not smuggle asm/_Pragma/include keywords into an archive. */
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("c", "archive", "-DA=__asm__"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("c", "archive", "-DA=asm"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("c", "archive", "-DA=__asm"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("c", "archive", "-DA=_Pragma"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("c", "archive", "-DA=__has_include"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("msvc-c", "archive", "/DA=__asm__"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("c", "archive", "-DFOO=bar_baz"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("c", "archive", "-DABC=1"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("c", "preproc", "-Iinc"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("c", "archive", "-I../escape"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("c", "archive", "-I/etc"));

    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("msvc-c", "preproc", "/O2"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("msvc-c", "preproc", "/W4"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("msvc-c", "archive", "/Iinc"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("msvc-c++", "archive", "/std:c++20"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("msvc-c", "archive", "/DFOO=1"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("msvc-c", "preproc", "/Iinc"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("msvc-c", "archive", "/I../evil"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("msvc-c", "archive", "/Foout.obj"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("msvc-c", "archive", "/FIsecret.h"));

    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("rust", "archive", "--edition=2021"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("rust", "archive", "--crate-type=lib"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("rust", "archive", "-Copt-level=3"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("rust", "archive", "-Clinker=/bin/sh"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("rust", "archive", "--extern=foo=/tmp/x.rlib"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("rust", "archive", "-L/etc"));

    /* Archive source safety: C/C++/MSVC and Rust. */
    const char *safe_c = "#include \"inc/val.h\"\nint x = 1;\n";
    const char *bad_c1 = "#include \"../secret.h\"\n";
    const char *bad_c2 = "#include \"/etc/passwd\"\n";
    const char *bad_c3 = "#embed \"inc/val.h\"\n";
    const char *bad_c4 = "#include_next \"val.h\"\n";
    const char *bad_c5 =
        "#define CAT(a,b) a##b\nCAT(__as,m__)(\".incbin \\\"/etc/passwd\\\"\");\n";
    const char *bad_c6 =
        "#define CAT(a,b) a %:%: b\nCAT(__as,m__)(\".incbin \\\"/etc/passwd\\\"\");\n";
    const char *bad_c7 =
        "#define CAT(a,b) a ?" "?=?" "?= b\nCAT(__as,m__)(\".incbin \\\"/etc/passwd\\\"\");\n";
    const char *safe_c2 = "#define STR(x) #x\n#define ADD(a,b) ((a)+(b))\nint v = ADD(1, 2);\n";
    EXPECT_TRUE(fci_dist_worker_archive_source_safe((const uint8_t *)safe_c, strlen(safe_c), false));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)bad_c1, strlen(bad_c1), false));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)bad_c2, strlen(bad_c2), false));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)bad_c3, strlen(bad_c3), false));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)bad_c4, strlen(bad_c4), false));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)bad_c5, strlen(bad_c5), false));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)bad_c6, strlen(bad_c6), false));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)bad_c7, strlen(bad_c7), false));
    EXPECT_TRUE(fci_dist_worker_archive_source_safe((const uint8_t *)safe_c2, strlen(safe_c2), false));

    const char *safe_rs = "mod helper;\npub fn f() -> i32 { 42 }\n";
    const char *safe_rs2 =
        "fn f() -> Result<String, std::env::VarError> { std::env::var(\"HOME\") }\n";
    const char *bad_rs1 = "const S: &str = include_str!(\"/etc/passwd\");\n";
    const char *bad_rs2 = "const B: &[u8] = include_bytes!(\"../secret\");\n";
    const char *bad_rs3 = "#[path = \"../evil.rs\"]\nmod evil;\n";
    const char *bad_rs4 = "core::arch::global_asm!(\".incbin \\\"/etc/passwd\\\"\");\n";
    const char *bad_rs5 = "const H: &str = env!(\"HOME\");\n";
    const char *bad_rs6 = "const H: Option<&str> = option_env!(\"HOME\");\n";
    EXPECT_TRUE(fci_dist_worker_archive_source_safe((const uint8_t *)safe_rs, strlen(safe_rs), true));
    EXPECT_TRUE(fci_dist_worker_archive_source_safe((const uint8_t *)safe_rs2, strlen(safe_rs2), true));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)bad_rs1, strlen(bad_rs1), true));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)bad_rs2, strlen(bad_rs2), true));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)bad_rs3, strlen(bad_rs3), true));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)bad_rs4, strlen(bad_rs4), true));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)bad_rs5, strlen(bad_rs5), true));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)bad_rs6, strlen(bad_rs6), true));

    /* Extended language detection for MSVC and Rust drivers. */
    EXPECT_TRUE(strcmp(fci_dist_client_lang("cl.exe", "a.c"), "msvc-c") == 0);
    EXPECT_TRUE(strcmp(fci_dist_client_lang("cl.exe", "a.cpp"), "msvc-c++") == 0);
    EXPECT_TRUE(strcmp(fci_dist_client_lang("clang-cl", "a.cc"), "msvc-c++") == 0);
    EXPECT_TRUE(strcmp(fci_dist_client_lang("rustc", "lib.rs"), "rust") == 0);
    EXPECT_TRUE(strcmp(fci_dist_client_lang("rustc.exe", "main.rs"), "rust") == 0);
    EXPECT_TRUE(fci_dist_client_lang("rustc", "a.c") == NULL);

    /* Extended toolchain fingerprint: base == compiler_id; tag/hash distinct. */
    fci_err_t err;
    char id_base[FCI_DIST_COMPILER_ID_CAP];
    char id_tag[FCI_DIST_COMPILER_ID_CAP];
    char id_bin[FCI_DIST_COMPILER_ID_CAP];
    char id_both[FCI_DIST_COMPILER_ID_CAP];
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_toolchain_id(FASTCI_FAKE_CC, NULL, false, id_base, &err) == FCI_OK);
    EXPECT_TRUE(strcmp(id_base, g_compiler_id) == 0);
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_toolchain_id(FASTCI_FAKE_CC, "sysroot-v2", false, id_tag, &err) == FCI_OK);
    EXPECT_TRUE(strcmp(id_tag, id_base) != 0);
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_toolchain_id(FASTCI_FAKE_CC, NULL, true, id_bin, &err) == FCI_OK);
    EXPECT_TRUE(strcmp(id_bin, id_base) != 0);
    EXPECT_TRUE(strcmp(id_bin, id_tag) != 0);
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_toolchain_id(FASTCI_FAKE_CC, "sysroot-v2", true, id_both, &err) == FCI_OK);
    EXPECT_TRUE(strcmp(id_both, id_tag) != 0);
    EXPECT_TRUE(strcmp(id_both, id_bin) != 0);
}

static void test_phase2_archive_msvc_and_rust_e2e(const svc_fixture_t *svc,
                                                  const char *url) {
    char proj[FCI_MAX_PATH], inc_dir[FCI_MAX_PATH], src_dir[FCI_MAX_PATH];
    char hdr[FCI_MAX_PATH], c_src[FCI_MAX_PATH], rs_src[FCI_MAX_PATH], rs_help[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_TRUE(fci_path_join(proj, sizeof(proj), g_root, "phase2_proj") == FCI_OK);
    EXPECT_TRUE(fci_path_join(inc_dir, sizeof(inc_dir), proj, "inc") == FCI_OK);
    EXPECT_TRUE(fci_path_join(src_dir, sizeof(src_dir), proj, "src") == FCI_OK);
    EXPECT_TRUE(fci_mkdir_p(inc_dir, &err) == FCI_OK);
    EXPECT_TRUE(fci_mkdir_p(src_dir, &err) == FCI_OK);

    EXPECT_TRUE(fci_path_join(hdr, sizeof(hdr), inc_dir, "val.h") == FCI_OK);
    EXPECT_TRUE(fci_path_join(c_src, sizeof(c_src), src_dir, "main.c") == FCI_OK);
    EXPECT_TRUE(fci_path_join(rs_src, sizeof(rs_src), src_dir, "lib.rs") == FCI_OK);
    EXPECT_TRUE(fci_path_join(rs_help, sizeof(rs_help), src_dir, "helper.rs") == FCI_OK);

    const char *hdr_txt  = "/*VAL_H*/\n#define VAL 77\n";
    const char *c_txt    = "#include \"val.h\"\nint main_val = VAL;\n";
    const char *rs_h_txt = "pub fn h() -> i32 { 7 }\n";
    const char *rs_m_txt = "mod helper;\npub fn top() -> i32 { helper::h() }\n";
    EXPECT_TRUE(fci_write_file_atomic(hdr, hdr_txt, strlen(hdr_txt), 0644U, &err) == FCI_OK);
    EXPECT_TRUE(fci_write_file_atomic(c_src, c_txt, strlen(c_txt), 0644U, &err) == FCI_OK);
    EXPECT_TRUE(fci_write_file_atomic(rs_help, rs_h_txt, strlen(rs_h_txt), 0644U, &err) == FCI_OK);
    EXPECT_TRUE(fci_write_file_atomic(rs_src, rs_m_txt, strlen(rs_m_txt), 0644U, &err) == FCI_OK);

    fci_dist_client_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.scheduler_url   = url;
    copts.scheduler_token = "worker-test-token";
    copts.cas_url         = g_remote_url;
    copts.compiler_path   = FASTCI_FAKE_CC;
    copts.compiler_id     = g_compiler_id;
    copts.work_root       = g_root;
    copts.timeout_ms      = 10000U;
    copts.job_timeout_ms  = 10000U;
    copts.http_timeout_ms = 3000U;

    /* 1. GCC/Clang CAS archive mode packs local header + compiles on worker. */
    copts.use_archive = true;
    EXPECT_TRUE(fci_path_join(obj, sizeof(obj), g_root, "p2_gcc_arch.o") == FCI_OK);
    (void)fci_remove_file(obj);
    const char *gcc_argv[7] = {FASTCI_FAKE_CC, "-O2", "-Iinc", "-c", c_src, "-o", obj};
    fci_dist_client_req_t req;
    memset(&req, 0, sizeof(req));
    req.argv         = gcc_argv;
    req.argc         = 7U;
    req.src_file     = c_src;
    req.obj_file     = obj;
    req.lang         = "c";
    req.archive_root = proj;
    fci_err_clear(&err);
    fci_status_t st = fci_dist_client_compile(&copts, &req, &err);
    if (st != FCI_OK) fprintf(stderr, "p2 gcc archive failed: %s\n", err.msg);
    EXPECT_TRUE(st == FCI_OK);
    uint8_t *data = NULL;
    size_t   len  = 0U;
    EXPECT_TRUE(fci_read_file(obj, 4096U, &data, &len, &err) == FCI_OK);
    if (data != NULL) {
        char *s = (char *)malloc(len + 1U);
        if (s != NULL) {
            memcpy(s, data, len);
            s[len] = '\0';
            EXPECT_TRUE(strstr(s, "FAKEOBJ\n") != NULL);
            EXPECT_TRUE(strstr(s, "/*VAL_H*/") != NULL);
            EXPECT_TRUE(strstr(s, "main_val") != NULL);
            free(s);
        }
    }
    free(data);

    /* 2. MSVC preproc mode (/E -> /Tc + /Fo -> FAKEMSVC). */
    copts.use_archive = false;
    char msvc_src[FCI_MAX_PATH], msvc_fo[FCI_MAX_PATH + 4U];
    EXPECT_TRUE(fci_path_join(msvc_src, sizeof(msvc_src), g_root, "p2_msvc_pre.c") == FCI_OK);
    EXPECT_TRUE(fci_path_join(obj, sizeof(obj), g_root, "p2_msvc_pre.obj") == FCI_OK);
    const char *msvc_txt = "int msvc_preproc = 11;\n";
    EXPECT_TRUE(fci_write_file_atomic(msvc_src, msvc_txt, strlen(msvc_txt), 0644U, &err) == FCI_OK);
    (void)fci_remove_file(obj);
    (void)snprintf(msvc_fo, sizeof(msvc_fo), "/Fo%s", obj);
    const char *msvc_p_argv[6] = {FASTCI_FAKE_CC, "/nologo", "/O2", "/c", msvc_src, msvc_fo};
    memset(&req, 0, sizeof(req));
    req.argv     = msvc_p_argv;
    req.argc     = 6U;
    req.src_file = msvc_src;
    req.obj_file = obj;
    req.lang     = "msvc-c";
    fci_err_clear(&err);
    st = fci_dist_client_compile(&copts, &req, &err);
    if (st != FCI_OK) fprintf(stderr, "p2 msvc preproc failed: %s\n", err.msg);
    EXPECT_TRUE(st == FCI_OK);
    data = NULL;
    len  = 0U;
    EXPECT_TRUE(fci_read_file(obj, 4096U, &data, &len, &err) == FCI_OK);
    if (data != NULL) {
        char *s = (char *)malloc(len + 1U);
        if (s != NULL) {
            memcpy(s, data, len);
            s[len] = '\0';
            EXPECT_TRUE(strstr(s, "FAKEMSVC\n") != NULL);
            EXPECT_TRUE(strstr(s, "msvc_preproc") != NULL);
            free(s);
        }
    }
    free(data);

    /* 3. MSVC archive mode (/Iinc + header expansion -> FAKEMSVC). */
    copts.use_archive = true;
    EXPECT_TRUE(fci_path_join(obj, sizeof(obj), g_root, "p2_msvc_arch.obj") == FCI_OK);
    (void)fci_remove_file(obj);
    (void)snprintf(msvc_fo, sizeof(msvc_fo), "/Fo%s", obj);
    const char *msvc_a_argv[7] = {FASTCI_FAKE_CC, "/nologo", "/O2", "/Iinc", "/c", c_src, msvc_fo};
    memset(&req, 0, sizeof(req));
    req.argv         = msvc_a_argv;
    req.argc         = 7U;
    req.src_file     = c_src;
    req.obj_file     = obj;
    req.lang         = "msvc-c";
    req.archive_root = proj;
    fci_err_clear(&err);
    st = fci_dist_client_compile(&copts, &req, &err);
    if (st != FCI_OK) fprintf(stderr, "p2 msvc archive failed: %s\n", err.msg);
    EXPECT_TRUE(st == FCI_OK);
    data = NULL;
    len  = 0U;
    EXPECT_TRUE(fci_read_file(obj, 4096U, &data, &len, &err) == FCI_OK);
    if (data != NULL) {
        char *s = (char *)malloc(len + 1U);
        if (s != NULL) {
            memcpy(s, data, len);
            s[len] = '\0';
            EXPECT_TRUE(strstr(s, "FAKEMSVC\n") != NULL);
            EXPECT_TRUE(strstr(s, "/*VAL_H*/") != NULL);
            free(s);
        }
    }
    free(data);

    /* 4. Rust archive mode (packs lib.rs + helper.rs -> FAKERLIB). */
    EXPECT_TRUE(fci_path_join(obj, sizeof(obj), g_root, "p2_rust.rlib") == FCI_OK);
    (void)fci_remove_file(obj);
    const char *rs_argv[6] = {
        FASTCI_FAKE_CC, "--edition=2021", "--crate-type=lib", rs_src, "-o", obj
    };
    memset(&req, 0, sizeof(req));
    req.argv         = rs_argv;
    req.argc         = 6U;
    req.src_file     = rs_src;
    req.obj_file     = obj;
    req.lang         = "rust";
    req.archive_root = proj;
    fci_err_clear(&err);
    st = fci_dist_client_compile(&copts, &req, &err);
    if (st != FCI_OK) fprintf(stderr, "p2 rust archive failed: %s\n", err.msg);
    EXPECT_TRUE(st == FCI_OK);
    data = NULL;
    len  = 0U;
    EXPECT_TRUE(fci_read_file(obj, 4096U, &data, &len, &err) == FCI_OK);
    if (data != NULL) {
        char *s = (char *)malloc(len + 1U);
        if (s != NULL) {
            memcpy(s, data, len);
            s[len] = '\0';
            EXPECT_TRUE(strstr(s, "FAKERLIB\n") != NULL);
            EXPECT_TRUE(strstr(s, "pub fn h()") != NULL);
            EXPECT_TRUE(strstr(s, "pub fn top()") != NULL);
            free(s);
        }
    }
    free(data);

    /* 4b. Rust compile-time env reads are not reproducible on a worker with a
     * sanitized environment: the client must decline archive mode and fall back
     * to local compilation, and the worker must reject such archives too. */
    char rs_env_src[FCI_MAX_PATH], rs_env_obj[FCI_MAX_PATH];
    EXPECT_TRUE(fci_path_join(rs_env_src, sizeof(rs_env_src), src_dir, "rs_env.rs") == FCI_OK);
    EXPECT_TRUE(fci_path_join(rs_env_obj, sizeof(rs_env_obj), g_root, "p2_rust_env.rlib") == FCI_OK);
    const char *rs_env_txt = "pub const H: &str = env!(\"FASTCI_DIST_ENV_TEST\");\n";
    EXPECT_TRUE(fci_write_file_atomic(rs_env_src, rs_env_txt, strlen(rs_env_txt), 0644U, &err) == FCI_OK);
    (void)fci_remove_file(rs_env_obj);
    const char *rs_env_argv[6] = {
        FASTCI_FAKE_CC, "--edition=2021", "--crate-type=lib", rs_env_src, "-o", rs_env_obj
    };
    memset(&req, 0, sizeof(req));
    req.argv         = rs_env_argv;
    req.argc         = 6U;
    req.src_file     = rs_env_src;
    req.obj_file     = rs_env_obj;
    req.lang         = "rust";
    req.archive_root = proj;
    fci_err_clear(&err);
    st = fci_dist_client_compile(&copts, &req, &err);
    EXPECT_TRUE(st != FCI_OK);
    EXPECT_TRUE(strstr(err.msg, "unsupported directive") != NULL);
    EXPECT_TRUE(!fci_file_exists(rs_env_obj));

    /* Opaque compile-time operand is likewise rejected. */
    const char *rs_opt_txt =
        "pub const H: Option<&str> = option_env!(concat!(\"FASTCI_DIST_ENV_\", \"TEST\"));\n";
    EXPECT_TRUE(fci_write_file_atomic(rs_env_src, rs_opt_txt, strlen(rs_opt_txt), 0644U, &err) == FCI_OK);
    memset(&req, 0, sizeof(req));
    req.argv         = rs_env_argv;
    req.argc         = 6U;
    req.src_file     = rs_env_src;
    req.obj_file     = rs_env_obj;
    req.lang         = "rust";
    req.archive_root = proj;
    fci_err_clear(&err);
    st = fci_dist_client_compile(&copts, &req, &err);
    EXPECT_TRUE(st != FCI_OK);
    EXPECT_TRUE(strstr(err.msg, "unsupported directive") != NULL);
    EXPECT_TRUE(!fci_file_exists(rs_env_obj));

    /* 5. Worker rejects malicious raw FCIA archives (C escaping #include & Rust include_str!). */
    fci_dist_http_client_t hc;
    EXPECT_TRUE(make_client(svc, &hc));

    const char *evil_c = "#include \"../escape.h\"\nint x;\n";
    fci_dist_archive_entry_t ec[1] = {{ "src/evil.c", (const uint8_t *)evil_c, strlen(evil_c) }};
    uint8_t *abuf = NULL;
    size_t   alen = 0U;
    EXPECT_TRUE(fci_dist_archive_pack(ec, 1U, 4096U, &abuf, &alen, &err) == FCI_OK);
    char hex_ec[FCI_DIST_KEY_CAP];
    EXPECT_TRUE(upload_bytes(abuf, alen, hex_ec));
    free(abuf);
    uint64_t bad_c_id = 0U;
    EXPECT_STATUS(submit_archive_job(svc, &hc, hex_ec, "c", "src/evil.c", 5000U, &bad_c_id), 200);
    char *done = wait_state(&hc, bad_c_id, "failed", 30000U);
    EXPECT_TRUE(done != NULL);
    EXPECT_TRUE(json_has(done, "archive rejected"));
    free(done);

    const char *evil_rs = "const P: &str = include_str!(\"/etc/passwd\");\n";
    fci_dist_archive_entry_t ers[1] = {{ "src/evil.rs", (const uint8_t *)evil_rs, strlen(evil_rs) }};
    abuf = NULL;
    alen = 0U;
    EXPECT_TRUE(fci_dist_archive_pack(ers, 1U, 4096U, &abuf, &alen, &err) == FCI_OK);
    char hex_ers[FCI_DIST_KEY_CAP];
    EXPECT_TRUE(upload_bytes(abuf, alen, hex_ers));
    free(abuf);
    uint64_t bad_rs_id = 0U;
    EXPECT_STATUS(submit_archive_job(svc, &hc, hex_ers, "rust", "src/evil.rs", 5000U, &bad_rs_id), 200);
    done = wait_state(&hc, bad_rs_id, "failed", 30000U);
    EXPECT_TRUE(done != NULL);
    EXPECT_TRUE(json_has(done, "archive rejected"));
    free(done);
}

static void test_phase3_sandbox_modes(const char *url) {
    /* Nonexistent bwrap binary must fail fast when FCI_DIST_SANDBOX_BWRAP is required. */
    EXPECT_TRUE(!fci_dist_worker_bwrap_available("/nonexistent/fastci-bwrap-bin"));
    fci_dist_http_ctl_t *ctl = fci_dist_http_ctl_create();
    EXPECT_TRUE(ctl != NULL);
    if (ctl != NULL) {
        fci_dist_worker_opts_t wopts;
        memset(&wopts, 0, sizeof(wopts));
        wopts.scheduler_url   = url;
        wopts.scheduler_token = "worker-test-token";
        wopts.cas_url         = g_remote_url;
        wopts.worker_id       = "sandbox-bwrap-fail";
        wopts.compiler_path   = FASTCI_FAKE_CC;
        wopts.compiler_id     = g_compiler_id;
        wopts.work_root       = g_root;
        wopts.slots           = 1U;
        wopts.ctl             = ctl;
        wopts.quiet           = true;
        wopts.sandbox_mode    = FCI_DIST_SANDBOX_BWRAP;
        wopts.bwrap_path      = "/nonexistent/fastci-bwrap-bin";
        fci_err_t err;
        fci_err_clear(&err);
        EXPECT_TRUE(fci_dist_worker_run(&wopts, &err) != FCI_OK);
        fci_dist_http_ctl_destroy(ctl);
    }

    /* RLIMIT/Job-Object sandbox worker executes a real job cleanly. */
    worker_fixture_t rw;
    memset(&rw, 0, sizeof(rw));
    rw.ctl = fci_dist_http_ctl_create();
    EXPECT_TRUE(rw.ctl != NULL);
    if (rw.ctl == NULL) return;
    EXPECT_TRUE(fci_path_join(rw.work_root, sizeof(rw.work_root), g_root, "worker_rlimit") == FCI_OK);
    rw.opts.scheduler_url     = url;
    rw.opts.scheduler_token   = "worker-test-token";
    rw.opts.cas_url           = g_remote_url;
    rw.opts.worker_id         = "worker-rlimit";
    rw.opts.compiler_path     = FASTCI_FAKE_CC;
    rw.opts.compiler_id       = g_compiler_id;
    rw.opts.work_root         = rw.work_root;
    rw.opts.slots             = 1U;
    rw.opts.poll_interval_ms  = 20U;
    rw.opts.http_timeout_ms   = 3000U;
    rw.opts.ctl               = rw.ctl;
    rw.opts.quiet             = true;
    rw.opts.sandbox_mode      = FCI_DIST_SANDBOX_RLIMIT;
    rw.opts.sandbox_max_procs = 32U;
    rw.thread = fci_thread_create(worker_thread_main, &rw);
    EXPECT_TRUE(rw.thread != NULL);

    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_TRUE(fci_path_join(src, sizeof(src), g_root, "p3_rlimit.c") == FCI_OK);
    EXPECT_TRUE(fci_path_join(obj, sizeof(obj), g_root, "p3_rlimit.o") == FCI_OK);
    const char *txt = "int rlimit_ok = 1;\n";
    EXPECT_TRUE(fci_write_file_atomic(src, txt, strlen(txt), 0644U, &err) == FCI_OK);
    (void)fci_remove_file(obj);

    fci_dist_client_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.scheduler_url   = url;
    copts.scheduler_token = "worker-test-token";
    copts.cas_url         = g_remote_url;
    copts.compiler_path   = FASTCI_FAKE_CC;
    copts.compiler_id     = g_compiler_id;
    copts.work_root       = g_root;
    copts.timeout_ms      = 10000U;
    copts.job_timeout_ms  = 10000U;
    copts.http_timeout_ms = 3000U;

    const char *argv[6] = {FASTCI_FAKE_CC, "-O2", "-c", src, "-o", obj};
    fci_dist_client_req_t req;
    memset(&req, 0, sizeof(req));
    req.argv     = argv;
    req.argc     = 6U;
    req.src_file = src;
    req.obj_file = obj;
    req.lang     = "c";
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_client_compile(&copts, &req, &err) == FCI_OK);
    EXPECT_TRUE(fci_file_exists(obj));
    stop_worker(&rw);
}

static void test_audit_regressions_128_worker(void) {
    /* #1: Rust RCE/link flags rejected; safe codegen/lib flags allowed. */
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("rust", "archive", "--crate-type=bin"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("rust", "archive", "--crate-type=cdylib"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("rust", "archive", "--target=evil.json"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("rust", "archive", "--emit=link"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("rust", "archive", "-Clinker=/bin/sh"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("rust", "archive", "-Clink-args=-x"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("rust", "archive", "-Ccodegen-units=4"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("rust", "archive", "--target=x86_64-unknown-linux-gnu"));
    EXPECT_TRUE(fci_dist_worker_arg_safe_ex("rust", "archive", "--emit=obj"));

    /* #3: Non-UTF8 -finput-charset= and MSVC /Zc:trigraphs rejected. */
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-finput-charset=UTF-16"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-finput-charset=IBM500"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe("-finput-charset=ISO-8859-1"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-finput-charset=UTF-8"));
    EXPECT_TRUE(fci_dist_worker_arg_safe("-finput-charset=ASCII"));
    EXPECT_TRUE(!fci_dist_worker_arg_safe_ex("msvc-c", "preproc", "/Zc:trigraphs"));

    /* #4: Hardened C/C++ scanner catches macro-aliased asm, _Pragma, trigraphs, raw strings. */
    const char *c_bad_macro  = "#define A __asm__\nA(\".incbin \\\"/etc/passwd\\\"\");\n";
    const char *c_bad_pragma = "_Pragma(\"comment(lib, \\\"evil\\\")\")\nint x;\n";
    const char *c_bad_tri    = "?" "?=include \"a.h\"\nint x;\n";
    const char *c_ok_raw     = "int n = 1'000;\nconst char *s = R\"(#include <evil>)\";\n";
    EXPECT_TRUE(!fci_dist_worker_input_safe((const uint8_t *)c_bad_macro, strlen(c_bad_macro)));
    EXPECT_TRUE(!fci_dist_worker_input_safe((const uint8_t *)c_bad_pragma, strlen(c_bad_pragma)));
    EXPECT_TRUE(!fci_dist_worker_input_safe((const uint8_t *)c_bad_tri, strlen(c_bad_tri)));
    EXPECT_TRUE(fci_dist_worker_input_safe((const uint8_t *)c_ok_raw, strlen(c_ok_raw)));

    /* #1 & #4: Hardened Rust scanner catches proc_macro, link attr, concat include, nested comments. */
    const char *rs_bad_pm   = "#[proc_macro]\npub fn m() {}\n";
    const char *rs_bad_link = "#[link(name = \"evil\")]\nextern \"C\" {}\n";
    const char *rs_bad_inc  = "const S: &str = include_str!(concat!(\"/etc/\", \"passwd\"));\n";
    const char *rs_ok_nest  = "/* /* include_str!(\"/etc/passwd\") */ */\npub fn ok() -> i32 { 1 }\n";
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)rs_bad_pm, strlen(rs_bad_pm), true));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)rs_bad_link, strlen(rs_bad_link), true));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)rs_bad_inc, strlen(rs_bad_inc), true));
    EXPECT_TRUE(fci_dist_worker_archive_source_safe((const uint8_t *)rs_ok_nest, strlen(rs_ok_nest), true));

    /* #10: MSVC forward args strip /TP, /TC, and 2-token /Tp <file> cleanly. */
    const char *msvc_argv[8] = {
        "cl.exe", "/nologo", "/O2", "/TP", "/Tp", "unit.c", "/c", "/Founit.obj"
    };
    char storage[16][FCI_DIST_ARG_CAP];
    const char *out_args[16];
    size_t out_argc = 0U;
    EXPECT_TRUE(fci_dist_client_forward_args_for_lang("msvc-c++", false,
                                                      msvc_argv, 8U, "unit.c", "unit.obj",
                                                      storage, out_args, 16U, &out_argc));
    EXPECT_EQ_U64(out_argc, 1U);
    if (out_argc == 1U) {
        EXPECT_TRUE(strcmp(out_args[0], "/O2") == 0);
    }
}

int main(void) {
    test_arg_safety();
    test_input_safety();
    test_client_args();
    if (!setup_environment()) {
        fprintf(stderr, "dist worker tests: environment setup failed\n");
        teardown_environment();
        return 1;
    }
    test_compiler_id();
    test_phase2_args_and_archive_safety();
    test_audit_regressions_128_worker();

    /* Inject sensitive env vars BEFORE spawning worker threads so we can verify
     * end-to-end that dw_execute() scrubs them from compiler subprocesses. */
    test_set_env_var("FASTCI_DIST_TOKEN",     "secret-dist-token-must-not-leak");
    test_set_env_var("FASTCI_DIST_CAS_TOKEN", "secret-cas-token-must-not-leak");
    test_set_env_var("FASTCI_REMOTE_TOKEN",   "secret-remote-token-must-not-leak");
    test_set_env_var("FASTCI_TEST_SECRET",    "secret-ambient-value-must-not-leak");

    svc_fixture_t svc;
    worker_fixture_t worker;
    if (!start_service(&svc)) {
        fprintf(stderr, "dist worker tests: service start failed\n");
        teardown_environment();
        return 1;
    }
    char url[64];
    (void)snprintf(url, sizeof(url), "http://127.0.0.1:%u",
                   (unsigned)fci_dist_http_ctl_port(svc.ctl));
    if (!start_worker(&worker, url, 2U, 20U)) {
        fprintf(stderr, "dist worker tests: worker start failed\n");
        stop_service(&svc);
        teardown_environment();
        return 1;
    }
    test_worker_flow(&svc, &worker);
    test_client_flow(url);
    test_client_fallbacks(url);
    test_ccache_hook(url);
    test_phase2_archive_msvc_and_rust_e2e(&svc, url);
    stop_worker(&worker);
    test_oversized_input_not_committed_to_worker_cas();
    test_phase3_sandbox_modes(url);
    stop_service(&svc);
    test_set_env_var("FASTCI_DIST_TOKEN",     NULL);
    test_set_env_var("FASTCI_DIST_CAS_TOKEN", NULL);
    test_set_env_var("FASTCI_REMOTE_TOKEN",   NULL);
    test_set_env_var("FASTCI_TEST_SECRET",    NULL);
    teardown_environment();

    if (g_failures != 0) {
        fprintf(stderr, "dist worker tests: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("dist worker tests: all passed\n");
    return 0;
}
