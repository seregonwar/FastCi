/* FastCi - Distributed compilation worker.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/dist_worker.h"
#include "fastci/cas.h"
#include "fastci/hash.h"
#include "fastci/os.h"
#include "fastci/remote_cas.h"

#include "json_pal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(FCI_OS_WINDOWS)
#  include <direct.h>
#else
#  include <unistd.h>
#endif

enum {
    DW_MAX_SLOTS          = 32U,
    DW_DEFAULT_SLOTS      = 1U,
    DW_DEFAULT_POLL_MS    = 250U,
    DW_DEFAULT_HTTP_MS    = 10000U,
    DW_HEARTBEAT_MS       = 2000U,
    DW_MAX_INPUT_BYTES    = 64U * 1024U * 1024U,
    DW_MAX_OBJECT_BYTES   = 256U * 1024U * 1024U,
    DW_VERSION_MAX        = 64U * 1024U,
    DW_LOG_MAX            = 256U * 1024U
};

typedef struct {
    uint64_t id;
    char     input_key[FCI_DIST_KEY_CAP];
    char     lang[FCI_DIST_LANG_CAP];
    char   **args;
    size_t   argc;
    uint32_t timeout_ms;
} dw_job_t;

typedef struct {
    const fci_dist_worker_opts_t *opts;
    char                          worker_id[FCI_DIST_WORKER_ID_CAP];
    char                          os[FCI_DIST_PLATFORM_CAP];
    char                          arch[FCI_DIST_PLATFORM_CAP];
    char                          compiler_id[FCI_DIST_COMPILER_ID_CAP];
    char                          work_root[FCI_MAX_PATH];
    fci_dist_http_client_t        sched;
    fci_remote_cas_t             *remote;
    fci_cas_t                     cas;
    fci_mutex_t                  *reg_mu;
    bool                          registered;
    uint32_t                      slots;
    uint64_t                      max_input;
    uint64_t                      max_object;
    uint32_t                      poll_ms;
} dw_ctx_t;

static bool dw_is_hex64(const char *s) {
    if (s == NULL || strlen(s) != 64U) return false;
    for (size_t i = 0U; i < 64U; ++i) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

static bool dw_id_ok(const char *s) {
    if (s == NULL) return false;
    size_t n = strlen(s);
    if (n == 0U || n >= (size_t)FCI_DIST_WORKER_ID_CAP) return false;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!(isalnum(c) || c == '-' || c == '_' || c == '.')) return false;
    }
    return true;
}

static bool dw_platform_ok(const char *s) {
    if (s == NULL) return false;
    size_t n = strlen(s);
    if (n == 0U || n >= (size_t)FCI_DIST_PLATFORM_CAP) return false;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!(isalnum(c) || c == '-' || c == '_' || c == '+' || c == '.')) return false;
    }
    return true;
}

static bool dw_lang_ok(const char *s) {
    return s != NULL && (strcmp(s, "c") == 0 || strcmp(s, "c++") == 0);
}

bool fci_dist_worker_arg_safe(const char *arg) {
    if (arg == NULL) return false;
    size_t n = strlen(arg);
    if (n < 2U || n >= (size_t)FCI_DIST_ARG_CAP || arg[0] != '-') return false;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)arg[i];
        if (c < 0x20U || c == 0x7FU) return false;
    }
    if (arg[1] == '@') return false;
    static const char *const exact[] = {
        "--", "-###", "-o", "-c", "-S", "-E", "-x", "-M", "-MM", "-MD", "-MMD",
        "-MG", "-MP", "-MF", "-MT", "-MQ", "-include", "-imacros", "-I", "-D",
        "-U", "-F", "-L", "-l", "-T", "-u", "-e", "-z", "-G", "-Xclang",
        "-Xlinker", "-Xassembler", "-Xpreprocessor", "-Wa", "-Wl", "-Wp",
        "-mllvm", "-load", "-save-temps", "-save-stats", "-fplugin",
        "-fpass-plugin", "-specs", "-B", "-wrapper", "--wrapper", "--config",
        "-pipe", "-target", "--target", "-arch", "-param", "--param",
        "-fsyntax-only", "-emit-llvm", "-emit-ast", "-emit-pch",
        "-gsplit-dwarf", "-gdwarf-fission"
    };
    for (size_t i = 0U; i < sizeof(exact) / sizeof(exact[0]); ++i) {
        if (strcmp(arg, exact[i]) == 0) return false;
    }
    static const char *const prefixes[] = {
        "-o", "--output", "-MF", "-MT", "-MQ", "-I", "-D", "-U",
        "-include", "--include", "-imacros", "--imacros",
        "--define-macro", "--undefine-macro", "--preprocess", "--assemble",
        "--compile", "-idirafter", "-iquote", "-isystem", "-isysroot",
        "--sysroot", "-F", "-iframework", "-iprefix", "-iwithprefix",
        "-embed-dir", "--embed-dir", "-ivfsoverlay", "-working-directory",
        "-Wp,", "-Wa,", "-Wl,", "-specs=", "--specs", "-fplugin",
        "-fpass-plugin", "-load", "-B", "--prefix", "-wrapper", "--wrapper",
        "-mllvm", "-save-temps", "-save-stats", "-fmodules", "-fmodule",
        "-include-pch", "-Winvalid-pch", "-fprofile-use", "-fprofile-instr-use",
        "-fauto-profile", "-fbranch-probabilities", "-fdump", "-dumpdir",
        "-dumpbase", "-auxbase", "-aux-info", "-fstack-usage",
        "-fcallgraph-info", "-fprofile-generate", "-fcs-profile-generate",
        "-fmemory-profile", "-fprofile-dir", "-fopt-info",
        "-fsave-optimization-record", "-MJ", "-serialize-diagnostics",
        "-Xclang", "-Xpreprocessor", "-Xassembler", "-Xlinker",
        "-Xarch_", "-Xcuda-", "-Xopenmp-", "-x", "-fprofile", "-fcoverage",
        "-ftest-coverage", "--coverage", "-ftime-trace",
        "-fcrash-diagnostics-dir", "--config", "-fsanitize-ignorelist",
        "-fsanitize-blacklist", "-fsanitize-system-ignorelist",
        "-fbuild-session-file", "-fdeps-file", "-fdepfile-entry",
        "-gsplit-dwarf", "-gdwarf-fission", "-gcc-toolchain",
        "--gcc-toolchain", "-resource-dir", "--dyld-prefix", "-fuse-ld",
        "--ld-path", "-fproc-stat-report", "-fthinlto-index", "-flto",
        "-L", "-l", "-T", "-u", "-e", "-z", "-G", "-target", "--target",
        "-arch", "-param", "--param"
    };
    for (size_t i = 0U; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
        size_t plen = strlen(prefixes[i]);
        if (strncmp(arg, prefixes[i], plen) == 0) return false;
    }
    if (arg[1] == 'M') return false; /* -M* dependency/preprocessing family */
    return true;
}

static bool dw_str_field(const JsonValue *obj, const char *key, char *out,
                         size_t cap) {
    JsonValue *v = NULL;
    if (json_obj_get(obj, key, &v) != JSON_OK || !json_is_string(v)) return false;
    const char *s = NULL;
    uint32_t    n = 0U;
    if (json_get_string(v, &s, &n) != JSON_OK || s == NULL ||
        n == 0U || (size_t)n >= cap) {
        return false;
    }
    for (uint32_t i = 0U; i < n; ++i) {
        if (s[i] == '\0') return false;
    }
    memcpy(out, s, (size_t)n);
    out[n] = '\0';
    return true;
}

static void dw_job_free(dw_job_t *job) {
    if (job == NULL) return;
    if (job->args != NULL) {
        for (size_t i = 0U; i < job->argc; ++i) free(job->args[i]);
        free(job->args);
    }
    job->args = NULL;
    job->argc = 0U;
}

static bool dw_parse_job(const char *body, size_t len, dw_job_t *job) {
    memset(job, 0, sizeof(*job));
    if (body == NULL || len == 0U || len > (size_t)DW_MAX_INPUT_BYTES) return false;
    JsonArena *ja = json_arena_create(NULL, 8192U);
    if (ja == NULL) return false;
    JsonError je = JSON_OK;
    JsonValue *root = json_parse(ja, body, len, &je);
    if (root == NULL || je != JSON_OK || !json_is_object(root)) {
        json_arena_destroy(ja);
        return false;
    }

    JsonValue *v = NULL;
    int64_t id = 0;
    if (json_obj_get(root, "id", &v) != JSON_OK || !json_is_integer(v) ||
        json_get_int(v, &id) != JSON_OK || id <= 0) {
        json_arena_destroy(ja);
        return false;
    }
    /* Capture job id before validating remaining fields so a malformed job
     * payload can still be reported back to the scheduler immediately. */
    job->id = (uint64_t)id;

    int64_t timeout = 0;
    bool ok = json_obj_get(root, "timeout_ms", &v) == JSON_OK && json_is_integer(v) &&
              json_get_int(v, &timeout) == JSON_OK && timeout > 0 &&
              (uint64_t)timeout <= FCI_DIST_MAX_JOB_TTL_MS &&
              dw_str_field(root, "input_key", job->input_key, sizeof(job->input_key)) &&
              dw_str_field(root, "lang", job->lang, sizeof(job->lang)) &&
              dw_is_hex64(job->input_key) && dw_lang_ok(job->lang);
    if (!ok) {
        json_arena_destroy(ja);
        return false;
    }
    job->timeout_ms = (uint32_t)timeout;

    if (json_obj_get(root, "args", &v) == JSON_OK) {
        if (!json_is_array(v)) {
            json_arena_destroy(ja);
            return false;
        }
        uint32_t n = 0U;
        if (json_get_arr_len(v, &n) != JSON_OK || n > (uint32_t)FCI_DIST_MAX_ARGS) {
            json_arena_destroy(ja);
            return false;
        }
        if (n > 0U) {
            job->args = (char **)calloc(n, sizeof(char *));
            if (job->args == NULL) {
                json_arena_destroy(ja);
                return false;
            }
        }
        for (uint32_t i = 0U; i < n; ++i) {
            JsonValue *item = NULL;
            const char *s = NULL;
            uint32_t    slen = 0U;
            if (json_arr_get(v, i, &item) != JSON_OK || !json_is_string(item) ||
                json_get_string(item, &s, &slen) != JSON_OK || s == NULL ||
                slen == 0U || slen >= (uint32_t)FCI_DIST_ARG_CAP) {
                json_arena_destroy(ja);
                dw_job_free(job);
                return false;
            }
            for (uint32_t k = 0U; k < slen; ++k) {
                if (s[k] == '\0') {
                    json_arena_destroy(ja);
                    dw_job_free(job);
                    return false;
                }
            }
            char *copy = (char *)malloc((size_t)slen + 1U);
            if (copy == NULL) {
                json_arena_destroy(ja);
                dw_job_free(job);
                return false;
            }
            memcpy(copy, s, (size_t)slen);
            copy[slen] = '\0';
            if (!fci_dist_worker_arg_safe(copy)) {
                free(copy);
                json_arena_destroy(ja);
                dw_job_free(job);
                return false;
            }
            job->args[i] = copy;
            job->argc++;
        }
    }
    json_arena_destroy(ja);
    return true;
}

static bool dw_http_call(dw_ctx_t *ctx, const char *method, const char *path,
                         const char *body, int *status_out) {
    fci_err_t err;
    fci_err_clear(&err);
    char  *resp = NULL;
    size_t rlen = 0U;
    int    status = 0;
    fci_status_t st = fci_dist_http_client_call(&ctx->sched, method, path, body,
                                                body != NULL ? strlen(body) : 0U,
                                                &status, &resp, &rlen, &err);
    free(resp);
    if (st != FCI_OK) return false;
    if (status_out != NULL) *status_out = status;
    return true;
}

static bool dw_register(dw_ctx_t *ctx) {
    char body[512];
    (void)snprintf(body, sizeof(body),
                   "{\"worker_id\":\"%s\",\"os\":\"%s\",\"arch\":\"%s\","
                   "\"compiler_id\":\"%s\",\"slots\":%u}",
                   ctx->worker_id, ctx->os, ctx->arch, ctx->compiler_id,
                   (unsigned)ctx->slots);
    int status = 0;
    bool ok = dw_http_call(ctx, "POST", "/dist/register", body, &status) &&
              status == 200;
    fci_mutex_lock(ctx->reg_mu);
    ctx->registered = ok;
    fci_mutex_unlock(ctx->reg_mu);
    return ok;
}

static bool dw_ensure_registered(dw_ctx_t *ctx) {
    fci_mutex_lock(ctx->reg_mu);
    bool reg = ctx->registered;
    fci_mutex_unlock(ctx->reg_mu);
    return reg || dw_register(ctx);
}

static void dw_report(dw_ctx_t *ctx, uint64_t job_id, bool success,
                      const char *object_key, int exit_code, const char *reason) {
    char path[64];
    char body[512];
    (void)snprintf(path, sizeof(path), "/dist/jobs/%llu/result",
                   (unsigned long long)job_id);
    if (success) {
        (void)snprintf(body, sizeof(body),
                       "{\"worker_id\":\"%s\",\"object_key\":\"%s\",\"exit_code\":%d}",
                       ctx->worker_id, object_key, exit_code);
    } else {
        char clean[FCI_DIST_ERROR_CAP];
        size_t n = 0U;
        while (reason != NULL && reason[n] != '\0' && n + 1U < sizeof(clean)) {
            unsigned char c = (unsigned char)reason[n];
            if (c < 0x20U || c == 0x7FU || c == '"' || c == '\\') c = (unsigned char)' ';
            memcpy(&clean[n], &c, 1U);
            n++;
        }
        clean[n] = '\0';
        (void)snprintf(body, sizeof(body),
                       "{\"worker_id\":\"%s\",\"error\":\"%s\"}",
                       ctx->worker_id, clean);
    }
    int status = 0;
    (void)dw_http_call(ctx, "POST", path, body, &status);
}

static void dw_heartbeat_main(void *arg) {
    dw_ctx_t *ctx = (dw_ctx_t *)arg;
    for (;;) {
        uint32_t rem = (uint32_t)DW_HEARTBEAT_MS;
        while (rem > 0U) {
            if (fci_dist_http_ctl_stopping(ctx->opts->ctl)) return;
            uint32_t step = (rem > 25U) ? 25U : rem;
            fci_sleep_ms(step);
            rem -= step;
        }
        if (fci_dist_http_ctl_stopping(ctx->opts->ctl)) return;
        char body[128];
        (void)snprintf(body, sizeof(body), "{\"worker_id\":\"%s\"}", ctx->worker_id);
        int status = 0;
        if (!dw_http_call(ctx, "POST", "/dist/heartbeat", body, &status) ||
            status == 404) {
            (void)dw_register(ctx);
        }
    }
}

static bool dw_fetch_input(dw_ctx_t *ctx, const dw_job_t *job, const char *path) {
    fci_digest_t digest;
    if (!fci_digest_from_hex(job->input_key, &digest)) return false;
    fci_err_t err;
    fci_err_clear(&err);
    bool hit = false;
    if (fci_remote_cas_fetch_blob(ctx->remote, &ctx->cas, &digest, &hit) != FCI_OK ||
        !hit) {
        return false;
    }
    if (fci_cas_get_blob(&ctx->cas, &digest, path, &hit, &err) != FCI_OK || !hit) {
        return false;
    }
    fci_digest_t got;
    uint64_t    bytes = 0U;
    if (fci_blake3_file(path, &got, &bytes, &err) != FCI_OK ||
        !fci_digest_eq(&got, &digest) || bytes > ctx->max_input) {
        return false;
    }
    return true;
}

static bool dw_build_argv(const dw_ctx_t *ctx, const dw_job_t *job,
                          const char *in_path, const char *out_path,
                          char ***argv_out) {
    size_t count = job->argc + 8U;
    char **argv = (char **)calloc(count, sizeof(char *));
    if (argv == NULL) return false;
    size_t k = 0U;
    argv[k++] = (char *)ctx->opts->compiler_path;
    for (size_t i = 0U; i < job->argc; ++i) argv[k++] = job->args[i];
    argv[k++] = (char *)"-x";
    argv[k++] = (char *)(strcmp(job->lang, "c++") == 0 ? "c++-cpp-output"
                                                       : "cpp-output");
    argv[k++] = (char *)"-c";
    argv[k++] = (char *)in_path;
    argv[k++] = (char *)"-o";
    argv[k++] = (char *)out_path;
    argv[k]   = NULL;
    *argv_out = argv;
    return true;
}

static void dw_execute(dw_ctx_t *ctx, dw_job_t *job) {
    char job_dir[FCI_MAX_PATH];
    char in_path[FCI_MAX_PATH];
    char out_path[FCI_MAX_PATH];
    int  n = snprintf(job_dir, sizeof(job_dir), "%s/jobs/%llu", ctx->work_root,
                      (unsigned long long)job->id);
    if (n <= 0 || (size_t)n >= sizeof(job_dir)) {
        dw_report(ctx, job->id, false, NULL, 0, "job path too long");
        return;
    }
    (void)fci_remove_tree(job_dir, NULL);
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_mkdir_p(job_dir, &err) != FCI_OK) {
        dw_report(ctx, job->id, false, NULL, 0, "job directory failed");
        return;
    }
    if (fci_path_join(in_path, sizeof(in_path), job_dir, "input.i") != FCI_OK ||
        fci_path_join(out_path, sizeof(out_path), job_dir, "output.o") != FCI_OK) {
        dw_report(ctx, job->id, false, NULL, 0, "job path too long");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }

    if (!dw_fetch_input(ctx, job, in_path)) {
        dw_report(ctx, job->id, false, NULL, 0, "input blob unavailable");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }

    char **argv = NULL;
    if (!dw_build_argv(ctx, job, in_path, out_path, &argv)) {
        dw_report(ctx, job->id, false, NULL, 0, "cannot build compiler argv");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }

    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = (const char *const *)argv;
    spec.argc             = 0U;
    while (argv[spec.argc] != NULL) spec.argc++;
    spec.cwd              = job_dir;
    /* Leave headroom so a killed compiler can still report before the
     * scheduler's end-to-end deadline expires. */
    spec.timeout_ms       = job->timeout_ms > 1000U ? job->timeout_ms - 500U
                                                    : job->timeout_ms;
    spec.max_output_bytes = DW_LOG_MAX;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_status_t st = fci_proc_run(&spec, &res, &err);
    free(argv);

    if (st != FCI_OK) {
        dw_report(ctx, job->id, false, NULL, 0, "compiler spawn failed");
        fci_proc_result_free(&res);
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    if (res.timed_out) {
        dw_report(ctx, job->id, false, NULL, 0, "compiler timed out");
        fci_proc_result_free(&res);
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    if (res.exit_code != 0) {
        char reason[64];
        (void)snprintf(reason, sizeof(reason), "compiler exited %d", res.exit_code);
        if (!ctx->opts->quiet && res.stderr_buf != NULL) {
            (void)fprintf(stderr, "fastci dist-worker: job %llu: %s\n%s",
                          (unsigned long long)job->id, reason, res.stderr_buf);
        }
        dw_report(ctx, job->id, false, NULL, res.exit_code, reason);
        fci_proc_result_free(&res);
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    fci_proc_result_free(&res);

    fci_stat_t fst;
    if (!fci_is_regular_file(out_path) ||
        fci_stat(out_path, &fst) != FCI_OK || !fst.exists || fst.is_dir ||
        fst.size == 0U || fst.size > ctx->max_object) {
        dw_report(ctx, job->id, false, NULL, 0, "invalid compiler output");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    fci_digest_t obj_dig;
    uint64_t     obj_bytes = 0U;
    if (fci_blake3_file(out_path, &obj_dig, &obj_bytes, &err) != FCI_OK ||
        obj_bytes == 0U || obj_bytes > ctx->max_object) {
        dw_report(ctx, job->id, false, NULL, 0, "cannot hash compiler output");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    char obj_hex[FCI_DIST_KEY_CAP];
    fci_digest_to_hex(&obj_dig, obj_hex);
    if (fci_cas_put_blob(&ctx->cas, &obj_dig, out_path, &err) != FCI_OK) {
        dw_report(ctx, job->id, false, NULL, 0, "cannot store object in CAS");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    if (fci_remote_cas_push_blob_checked(ctx->remote, &ctx->cas, &obj_dig) != FCI_OK) {
        dw_report(ctx, job->id, false, NULL, 0, "object upload failed");
        (void)fci_remove_tree(job_dir, NULL);
        return;
    }
    dw_report(ctx, job->id, true, obj_hex, 0, NULL);
    (void)fci_remove_tree(job_dir, NULL);
}

static void dw_worker_main(void *arg) {
    dw_ctx_t *ctx = (dw_ctx_t *)arg;
    for (;;) {
        if (fci_dist_http_ctl_stopping(ctx->opts->ctl)) return;
        if (!dw_ensure_registered(ctx)) {
            fci_sleep_ms(ctx->poll_ms);
            continue;
        }
        char path[128];
        (void)snprintf(path, sizeof(path), "/dist/jobs/next?worker_id=%s",
                       ctx->worker_id);
        fci_err_t err;
        fci_err_clear(&err);
        char  *body = NULL;
        size_t blen = 0U;
        int    status = 0;
        fci_status_t st = fci_dist_http_client_call(&ctx->sched, "GET", path, NULL,
                                                    0U, &status, &body, &blen, &err);
        if (st != FCI_OK) {
            free(body);
            fci_sleep_ms(ctx->poll_ms);
            continue;
        }
        if (status == 204) {
            free(body);
            fci_sleep_ms(ctx->poll_ms);
            continue;
        }
        if (status == 404) {
            free(body);
            fci_mutex_lock(ctx->reg_mu);
            ctx->registered = false;
            fci_mutex_unlock(ctx->reg_mu);
            (void)dw_register(ctx);
            continue;
        }
        if (status != 200 || body == NULL) {
            free(body);
            fci_sleep_ms(ctx->poll_ms);
            continue;
        }
        dw_job_t job;
        bool parsed = dw_parse_job(body, blen, &job);
        free(body);
        if (!parsed) {
            if (job.id != 0U) {
                dw_report(ctx, job.id, false, NULL, 0, "invalid job payload");
            }
            dw_job_free(&job);
            continue;
        }
        dw_execute(ctx, &job);
        dw_job_free(&job);
    }
}

fci_status_t fci_dist_compiler_id(const char *compiler_path,
                                  char out[FCI_DIST_COMPILER_ID_CAP],
                                  fci_err_t *err) {
    if (out == NULL) return fci_err_set(err, FCI_ERR_INVAL, "invalid compiler id output");
    out[0] = '\0';
    if (compiler_path == NULL || compiler_path[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "compiler path required");
    }
    const char *base = compiler_path;
    for (const char *p = compiler_path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    const char *argv[2] = {compiler_path, "--version"};
    const fci_env_kv_t env[2] = {{"LC_ALL", "C"}, {"LANG", "C"}};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 2U;
    spec.env              = env;
    spec.env_count        = 2U;
    spec.timeout_ms       = 10000U;
    spec.max_output_bytes = DW_VERSION_MAX;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_status_t st = fci_proc_run(&spec, &res, err);
    if (st != FCI_OK) {
        fci_proc_result_free(&res);
        return st;
    }
    if (res.timed_out || res.exit_code != 0) {
        char msg[128];
        (void)snprintf(msg, sizeof(msg),
                       "compiler --version failed (exit=%d timeout=%d out=%zu)",
                       res.exit_code, res.timed_out ? 1 : 0, res.stdout_len);
        fci_proc_result_free(&res);
        return fci_err_set(err, FCI_ERR_SPAWN, "%s", msg);
    }
    const char *version = (res.stdout_buf != NULL && res.stdout_len > 0U)
                              ? res.stdout_buf
                              : res.stderr_buf;
    size_t version_len = (res.stdout_buf != NULL && res.stdout_len > 0U)
                             ? res.stdout_len
                             : res.stderr_len;
    if (version == NULL || version_len == 0U) {
        fci_proc_result_free(&res);
        return fci_err_set(err, FCI_ERR_SPAWN, "compiler produced no version output");
    }
    fci_blake3_t h;
    fci_blake3_init(&h);
    const char *tag = "fastci-dist-compiler-v1";
    fci_blake3_update(&h, tag, strlen(tag));
    uint8_t le[8];
    fci_store_le64(le, (uint64_t)strlen(base));
    fci_blake3_update(&h, le, 8U);
    fci_blake3_update(&h, base, strlen(base));
    size_t norm_len = 0U;
    for (size_t i = 0U; i < version_len; ++i) {
        if (version[i] != '\r') norm_len++;
    }
    fci_store_le64(le, (uint64_t)norm_len);
    fci_blake3_update(&h, le, 8U);
    for (size_t i = 0U; i < version_len; ++i) {
        char c = version[i];
        if (c == '\r') continue;
        fci_blake3_update(&h, &c, 1U);
    }
    fci_digest_t dig;
    fci_blake3_final(&h, &dig);
    fci_digest_to_hex(&dig, out);
    fci_proc_result_free(&res);
    return FCI_OK;
}

fci_status_t fci_dist_worker_run(const fci_dist_worker_opts_t *opts, fci_err_t *err) {
    if (opts == NULL || opts->scheduler_url == NULL || opts->scheduler_token == NULL ||
        opts->cas_url == NULL || opts->compiler_path == NULL ||
        opts->compiler_id == NULL || opts->work_root == NULL || opts->ctl == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist worker: missing required option");
    }
    if (!dw_id_ok(opts->worker_id) || !dw_is_hex64(opts->compiler_id)) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist worker: invalid id/compiler_id");
    }
    size_t work_len = strlen(opts->work_root);
    if (work_len == 0U || work_len >= (size_t)FCI_MAX_PATH) {
        return fci_err_set(err, FCI_ERR_LIMIT, "dist worker: invalid work_root");
    }
    if ((strchr(opts->compiler_path, '/') != NULL ||
         strchr(opts->compiler_path, '\\') != NULL) &&
        !fci_is_regular_file(opts->compiler_path)) {
        return fci_err_set(err, FCI_ERR_NOTFOUND, "dist worker: compiler not found");
    }
    const char *os   = opts->os != NULL ? opts->os : fci_os_host_name();
    const char *arch = opts->arch != NULL ? opts->arch : fci_os_arch_name();
    if (!dw_platform_ok(os) || !dw_platform_ok(arch)) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist worker: invalid platform");
    }
    uint32_t slots = (opts->slots == 0U) ? DW_DEFAULT_SLOTS : opts->slots;
    if (slots > DW_MAX_SLOTS) {
        return fci_err_set(err, FCI_ERR_LIMIT, "dist worker: too many slots");
    }

    dw_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.opts      = opts;
    ctx.slots     = slots;
    ctx.poll_ms   = (opts->poll_interval_ms > 0U) ? opts->poll_interval_ms
                                                   : DW_DEFAULT_POLL_MS;
    ctx.max_input = (opts->max_input_bytes > 0U) ? opts->max_input_bytes
                                                  : (uint64_t)DW_MAX_INPUT_BYTES;
    ctx.max_object = (opts->max_object_bytes > 0U) ? opts->max_object_bytes
                                                    : (uint64_t)DW_MAX_OBJECT_BYTES;
    (void)snprintf(ctx.worker_id, sizeof(ctx.worker_id), "%s", opts->worker_id);
    (void)snprintf(ctx.os, sizeof(ctx.os), "%s", os);
    (void)snprintf(ctx.arch, sizeof(ctx.arch), "%s", arch);
    (void)snprintf(ctx.compiler_id, sizeof(ctx.compiler_id), "%s", opts->compiler_id);
    (void)snprintf(ctx.work_root, sizeof(ctx.work_root), "%s", opts->work_root);
    ctx.reg_mu = fci_mutex_create();
    if (ctx.reg_mu == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "dist worker: OOM registration mutex");
    }
    if (fci_mkdir_p(ctx.work_root, err) != FCI_OK) {
        fci_mutex_destroy(ctx.reg_mu);
        return err != NULL && err->code != FCI_OK
                   ? err->code
                   : fci_err_set(err, FCI_ERR_IO, "dist worker: work root failed");
    }

    uint32_t http_ms = (opts->http_timeout_ms > 0U) ? opts->http_timeout_ms
                                                     : DW_DEFAULT_HTTP_MS;
    fci_dist_http_client_t sched;
    fci_err_clear(err);
    if (fci_dist_http_client_init(&sched, opts->scheduler_url, opts->scheduler_token,
                                  http_ms, err) != FCI_OK) {
        fci_mutex_destroy(ctx.reg_mu);
        return err != NULL && err->code != FCI_OK
                   ? err->code
                   : fci_err_set(err, FCI_ERR_INVAL, "dist worker: scheduler URL");
    }
    ctx.sched = sched;

    char cas_root[FCI_MAX_PATH];
    if (fci_path_join(cas_root, sizeof(cas_root), ctx.work_root, "cas") != FCI_OK ||
        fci_cas_open(&ctx.cas, cas_root, 1U, err) != FCI_OK) {
        fci_mutex_destroy(ctx.reg_mu);
        return err != NULL && err->code != FCI_OK
                   ? err->code
                   : fci_err_set(err, FCI_ERR_IO, "dist worker: CAS open failed");
    }
    fci_remote_cas_opts_t ropts;
    memset(&ropts, 0, sizeof(ropts));
    ropts.url          = opts->cas_url;
    ropts.bearer_token = opts->cas_token;
    ropts.timeout_ms   = http_ms;
    ctx.remote = fci_remote_cas_open(&ropts, err);
    if (ctx.remote == NULL) {
        fci_mutex_destroy(ctx.reg_mu);
        return err != NULL && err->code != FCI_OK
                   ? err->code
                   : fci_err_set(err, FCI_ERR_IO, "dist worker: remote CAS open failed");
    }
    if (!dw_register(&ctx)) {
        fci_remote_cas_close(ctx.remote);
        fci_mutex_destroy(ctx.reg_mu);
        return fci_err_set(err, FCI_ERR_IO, "dist worker: registration failed");
    }

    fci_thread_t *heartbeat = fci_thread_create(dw_heartbeat_main, &ctx);
    if (heartbeat == NULL) {
        fci_remote_cas_close(ctx.remote);
        fci_mutex_destroy(ctx.reg_mu);
        return fci_err_set(err, FCI_ERR_SPAWN, "dist worker: cannot start heartbeat");
    }
    fci_thread_t *threads[DW_MAX_SLOTS];
    memset(threads, 0, sizeof(threads));
    uint32_t started = 0U;
    for (uint32_t i = 0U; i < slots; ++i) {
        threads[i] = fci_thread_create(dw_worker_main, &ctx);
        if (threads[i] == NULL) break;
        started++;
    }
    if (started == 0U) {
        fci_dist_http_ctl_stop(opts->ctl);
        fci_thread_join(heartbeat);
        fci_remote_cas_close(ctx.remote);
        fci_mutex_destroy(ctx.reg_mu);
        return fci_err_set(err, FCI_ERR_SPAWN, "dist worker: cannot start slots");
    }
    if (!opts->quiet) {
        (void)fprintf(stderr,
                      "FastCi dist-worker '%s' registered: %s/%s compiler=%s slots=%u\n",
                      ctx.worker_id, ctx.os, ctx.arch, ctx.compiler_id,
                      (unsigned)started);
    }
    for (uint32_t i = 0U; i < started; ++i) {
        fci_thread_join(threads[i]);
    }
    fci_thread_join(heartbeat);
    fci_remote_cas_close(ctx.remote);
    fci_mutex_destroy(ctx.reg_mu);
    return FCI_OK;
}
