/* FastCi - distributed compilation client.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#if !defined(_WIN32) && !defined(_WIN64)
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#endif

#include "fastci/dist_client.h"
#include "fastci/cas.h"
#include "fastci/dist_http.h"
#include "fastci/dist_worker.h"
#include "fastci/hash.h"
#include "fastci/os.h"
#include "fastci/remote_cas.h"

#include "fastci/ccache.h"
#include "json_pal.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(FCI_OS_WINDOWS)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
static volatile LONG64 g_dc_seq = 1;
static uint64_t dc_next_seq(void) {
    return (uint64_t)InterlockedIncrement64(&g_dc_seq);
}
static unsigned long dc_pid(void) {
    return (unsigned long)GetCurrentProcessId();
}
#else
#  include <unistd.h>
static uint64_t g_dc_seq = 1;
static uint64_t dc_next_seq(void) {
    return __atomic_fetch_add(&g_dc_seq, 1ULL, __ATOMIC_RELAXED);
}
static unsigned long dc_pid(void) {
    return (unsigned long)getpid();
}
#endif

enum {
    DC_MAX_INPUT_BYTES = 64U * 1024U * 1024U,
    DC_MAX_OBJECT_BYTES = 256U * 1024U * 1024U,
    DC_PP_TIMEOUT_MS = 30000U,
    DC_DEFAULT_TOTAL_MS = 30000U,
    DC_DEFAULT_JOB_MS = 120000U,
    DC_DEFAULT_HTTP_MS = 5000U
};

static bool dc_is_hex64(const char *s) {
    if (s == NULL || strlen(s) != 64U) return false;
    for (size_t i = 0U; i < 64U; ++i) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

static bool dc_starts(const char *s, const char *pfx) {
    return strncmp(s, pfx, strlen(pfx)) == 0;
}

static bool dc_is_cpp_driver(const char *path) {
    if (path == NULL) return false;
    const char *base = path;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return strstr(base, "++") != NULL || dc_starts(base, "clang++") ||
           dc_starts(base, "g++") || dc_starts(base, "c++");
}

const char *fci_dist_client_lang(const char *compiler, const char *src_file) {
    if (src_file != NULL) {
        size_t n = strlen(src_file);
        if (n >= 4U && (strcmp(src_file + n - 4U, ".cpp") == 0 ||
                        strcmp(src_file + n - 4U, ".cxx") == 0 ||
                        strcmp(src_file + n - 4U, ".c++") == 0)) {
            return "c++";
        }
        if (n >= 3U && (strcmp(src_file + n - 3U, ".cc") == 0 ||
                        strcmp(src_file + n - 3U, ".CC") == 0 ||
                        strcmp(src_file + n - 3U, ".cp") == 0 ||
                        strcmp(src_file + n - 3U, ".ii") == 0)) {
            return "c++";
        }
        if (n >= 2U && strcmp(src_file + n - 2U, ".C") == 0) return "c++";
        if (n >= 2U && (strcmp(src_file + n - 2U, ".c") == 0 ||
                        strcmp(src_file + n - 2U, ".i") == 0)) {
            return dc_is_cpp_driver(compiler) ? "c++" : "c";
        }
        return NULL; /* Objective-C/C++, CUDA, headers, ... are not phase 1 */
    }
    return dc_is_cpp_driver(compiler) ? "c++" : "c";
}

static bool dc_preproc_skip(const char *a, bool *skip_next) {
    *skip_next = false;
    if (strcmp(a, "-c") == 0 || strcmp(a, "-S") == 0 || strcmp(a, "-E") == 0 ||
        strcmp(a, "-M") == 0 || strcmp(a, "-MM") == 0 ||
        strcmp(a, "-MD") == 0 || strcmp(a, "-MMD") == 0 ||
        strcmp(a, "-MG") == 0 || strcmp(a, "-MP") == 0) {
        return true;
    }
    if (strcmp(a, "-o") == 0 || strcmp(a, "-MF") == 0 || strcmp(a, "-MT") == 0 ||
        strcmp(a, "-MQ") == 0 || strcmp(a, "-MJ") == 0) {
        *skip_next = true;
        return true;
    }
    if ((dc_starts(a, "-o") && a[2] != '\0') ||
        (dc_starts(a, "-MF") && a[3] != '\0') ||
        (dc_starts(a, "-MT") && a[3] != '\0') ||
        (dc_starts(a, "-MQ") && a[3] != '\0') ||
        (dc_starts(a, "-MJ") && a[3] != '\0') ||
        (dc_starts(a, "-Fo") && a[3] != '\0') ||
        dc_starts(a, "/Fo") || strcmp(a, "/c") == 0) {
        return true;
    }
    return false;
}

static bool dc_opt_takes_value(const char *a) {
    static const char *const with_value[] = {
        "-I", "-isystem", "-iquote", "-idirafter", "-include", "-imacros",
        "-D", "-U", "-x", "-MF", "-MT", "-MQ", "-MJ", "-o", "--sysroot",
        "-isysroot", "-F", "-iframework"
    };
    for (size_t i = 0U; i < sizeof(with_value) / sizeof(with_value[0]); ++i) {
        if (strcmp(a, with_value[i]) == 0) return true;
    }
    return false;
}

static bool dc_preproc_argv(const char *compiler, const char *const *argv,
                            size_t argc, const char *src_file,
                            const char ***out, size_t *out_count) {
    const char **pp = (const char **)calloc(argc + 8U, sizeof(const char *));
    if (pp == NULL) return false;
    size_t n = 0U;
    pp[n++] = compiler;
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        bool skip_next = false;
        if (dc_preproc_skip(a, &skip_next)) {
            if (skip_next && i + 1U < argc) i++;
            continue;
        }
        if (dc_opt_takes_value(a)) {
            pp[n++] = a;
            if (i + 1U < argc) pp[n++] = argv[++i];
            continue;
        }
        if (src_file != NULL && strcmp(a, src_file) == 0) continue;
        pp[n++] = a;
    }
    pp[n++] = "-E";
    pp[n++] = "-P";
    pp[n++] = src_file;
    pp[n]   = NULL;
    *out       = pp;
    *out_count = n;
    return true;
}

static bool dc_forward_skip(const char *a, bool *skip_next) {
    *skip_next = false;
    if (dc_opt_takes_value(a)) {
        *skip_next = true;
        return true;
    }
    static const char *const prefixes[] = {
        "-I", "-D", "-U", "-isystem", "-iquote", "-idirafter", "-include",
        "-imacros", "-MF", "-MT", "-MQ", "-MJ", "-o", "--sysroot=", "-isysroot",
        "-Wp,", "-F", "-iframework", "-x"
    };
    for (size_t i = 0U; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
        if (dc_starts(a, prefixes[i]) && a[strlen(prefixes[i])] != '\0') {
            return true;
        }
    }
    if (strcmp(a, "-c") == 0 || strcmp(a, "-S") == 0 || strcmp(a, "-E") == 0 ||
        strcmp(a, "-MD") == 0 || strcmp(a, "-MMD") == 0 || strcmp(a, "-MG") == 0 ||
        strcmp(a, "-MP") == 0) {
        return true;
    }
    if (a[0] == '-' && a[1] == 'M' &&
        (a[2] == '\0' || (a[2] >= 'A' && a[2] <= 'Z'))) {
        return true;
    }
    return false;
}

bool fci_dist_client_forward_args(const char *const *argv, size_t argc,
                                  const char *src_file, const char *obj_file,
                                  const char *args_out[], size_t args_cap,
                                  size_t *argc_out) {
    if (argv == NULL || argc == 0U || args_out == NULL || argc_out == NULL) {
        return false;
    }
    size_t n = 0U;
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        if ((src_file != NULL && strcmp(a, src_file) == 0) ||
            (obj_file != NULL && strcmp(a, obj_file) == 0)) {
            continue;
        }
        bool skip_next = false;
        if (dc_forward_skip(a, &skip_next)) {
            if (skip_next) {
                if (i + 1U >= argc) return false;
                i++;
            }
            continue;
        }
        if (a[0] != '-') return false;
        if (dc_starts(a, "-g") && !dc_starts(a, "-g0")) return false;
        if (dc_starts(a, "-flto") || dc_starts(a, "-fuse-linker-plugin")) return false;
        if (!fci_dist_worker_arg_safe(a)) return false;
        if (n >= args_cap) return false;
        args_out[n++] = a;
    }
    *argc_out = n;
    return true;
}

static bool dc_parse_submit_id(const char *body, uint64_t *id_out) {
    if (body == NULL || id_out == NULL) return false;
    JsonArena *ja = json_arena_create(NULL, 2048U);
    if (ja == NULL) return false;
    JsonError je = JSON_OK;
    JsonValue *root = json_parse(ja, body, strlen(body), &je);
    JsonValue *v = NULL;
    int64_t id = 0;
    bool ok = root != NULL && json_is_object(root) &&
              json_obj_get(root, "job_id", &v) == JSON_OK && json_is_integer(v) &&
              json_get_int(v, &id) == JSON_OK && id > 0;
    if (ok) *id_out = (uint64_t)id;
    json_arena_destroy(ja);
    return ok;
}

static bool dc_parse_view(const char *body, char *state, size_t state_cap,
                          char *object_key, size_t key_cap) {
    if (body == NULL || state == NULL || object_key == NULL) return false;
    state[0] = '\0';
    object_key[0] = '\0';
    JsonArena *ja = json_arena_create(NULL, 4096U);
    if (ja == NULL) return false;
    JsonError je = JSON_OK;
    JsonValue *root = json_parse(ja, body, strlen(body), &je);
    if (root == NULL || !json_is_object(root)) {
        json_arena_destroy(ja);
        return false;
    }
    JsonValue *v = NULL;
    bool ok = json_obj_get(root, "state", &v) == JSON_OK && json_is_string(v);
    const char *s = NULL;
    uint32_t n = 0U;
    if (ok && json_get_string(v, &s, &n) == JSON_OK && s != NULL && n > 0U &&
        (size_t)n < state_cap && memchr(s, '\0', (size_t)n) == NULL) {
        memcpy(state, s, n);
        state[n] = '\0';
    } else {
        ok = false;
    }
    if (ok && json_obj_get(root, "object_key", &v) == JSON_OK && json_is_string(v) &&
        json_get_string(v, &s, &n) == JSON_OK && s != NULL && n > 0U &&
        (size_t)n < key_cap && memchr(s, '\0', (size_t)n) == NULL) {
        memcpy(object_key, s, n);
        object_key[n] = '\0';
    }
    json_arena_destroy(ja);
    return ok;
}

static bool dc_http_call(const fci_dist_http_client_t *client, const char *method,
                         const char *path, const char *body, int *status_out,
                         char **body_out) {
    fci_err_t err;
    fci_err_clear(&err);
    size_t len = 0U;
    int    status = 0;
    fci_status_t st = fci_dist_http_client_call(client, method, path, body,
                                                body != NULL ? strlen(body) : 0U,
                                                &status, body_out, &len, &err);
    if (st != FCI_OK) return false;
    if (status_out != NULL) *status_out = status;
    return true;
}

static bool dc_has_workers(const fci_dist_http_client_t *client) {
    int   status = 0;
    char *body = NULL;
    bool  ok = true;
    if (!dc_http_call(client, "GET", "/healthz", NULL, &status, &body)) {
        return false; /* scheduler unreachable: fall back fast without preprocessing */
    }
    if (status == 200 && body != NULL) {
        JsonArena *ja = json_arena_create(NULL, 1024U);
        if (ja != NULL) {
            JsonError je = JSON_OK;
            JsonValue *root = json_parse(ja, body, strlen(body), &je);
            JsonValue *v = NULL;
            int64_t workers = 0;
            if (root != NULL && json_is_object(root) &&
                json_obj_get(root, "workers", &v) == JSON_OK &&
                json_is_integer(v) && json_get_int(v, &workers) == JSON_OK) {
                ok = workers > 0;
            }
            json_arena_destroy(ja);
        }
    }
    free(body);
    return ok;
}

static bool dc_upload(const fci_dist_client_opts_t *opts, const uint8_t *data,
                      size_t len, char hex_out[FCI_DIST_KEY_CAP],
                      fci_cas_t *cas, fci_remote_cas_t **remote_out,
                      fci_err_t *err) {
    fci_digest_t dig;
    fci_blake3_hash(data, len, &dig);
    fci_digest_to_hex(&dig, hex_out);
    if (fci_cas_put_blob_mem(cas, &dig, data, len, err) != FCI_OK) return false;
    fci_remote_cas_opts_t ropts;
    memset(&ropts, 0, sizeof(ropts));
    ropts.url          = opts->cas_url;
    ropts.bearer_token = opts->cas_token;
    ropts.timeout_ms   = (opts->http_timeout_ms > 0U) ? opts->http_timeout_ms
                                                      : DC_DEFAULT_HTTP_MS;
    fci_remote_cas_t *remote = fci_remote_cas_open(&ropts, err);
    if (remote == NULL) return false;
    if (fci_remote_cas_push_blob_checked(remote, cas, &dig) != FCI_OK) {
        fci_remote_cas_close(remote);
        return false;
    }
    *remote_out = remote;
    return true;
}

fci_status_t fci_dist_client_compile(const fci_dist_client_opts_t *opts,
                                     const fci_dist_client_req_t *req,
                                     fci_err_t *err) {
    if (opts == NULL || req == NULL || opts->scheduler_url == NULL ||
        opts->scheduler_token == NULL || opts->cas_url == NULL ||
        opts->work_root == NULL || req->argv == NULL || req->argc == 0U ||
        req->src_file == NULL || req->obj_file == NULL || req->lang == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist client: invalid request");
    }
    if (strcmp(req->lang, "c") != 0 && strcmp(req->lang, "c++") != 0) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist client: unsupported language");
    }
    uint32_t total_ms = (opts->timeout_ms > 0U) ? opts->timeout_ms
                                                : DC_DEFAULT_TOTAL_MS;
    uint32_t http_ms = (opts->http_timeout_ms > 0U) ? opts->http_timeout_ms
                                                     : DC_DEFAULT_HTTP_MS;
    if (opts->timeout_ms > 0U && http_ms > total_ms) http_ms = total_ms;
    fci_dist_http_client_t sched;
    fci_err_clear(err);
    if (fci_dist_http_client_init(&sched, opts->scheduler_url,
                                  opts->scheduler_token, http_ms, err) != FCI_OK) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist client: scheduler URL");
    }
    if (!dc_has_workers(&sched)) {
        return fci_err_set(err, FCI_ERR_NOTFOUND, "dist client: no workers registered");
    }
    const char *lang = req->lang;
    for (size_t i = 1U; i < req->argc; ++i) {
        const char *a = req->argv[i];
        if (strcmp(a, "-x") == 0) {
            if (i + 1U >= req->argc) {
                return fci_err_set(err, FCI_ERR_UNSUP,
                                   "dist client: missing -x language");
            }
            const char *v = req->argv[++i];
            if (strcmp(v, "c") == 0 || strcmp(v, "c++") == 0) {
                lang = (strcmp(v, "c++") == 0) ? "c++" : "c";
            } else {
                return fci_err_set(err, FCI_ERR_UNSUP,
                                   "dist client: unsupported -x language");
            }
            continue;
        }
        if (dc_starts(a, "-x") && a[2] != '\0') {
            const char *v = a + 2;
            if (strcmp(v, "c") == 0 || strcmp(v, "c++") == 0) {
                lang = (strcmp(v, "c++") == 0) ? "c++" : "c";
            } else {
                return fci_err_set(err, FCI_ERR_UNSUP,
                                   "dist client: unsupported -x language");
            }
            continue;
        }
        if (dc_opt_takes_value(a) && i + 1U < req->argc) {
            i++;
        }
    }
    const char *compiler = req->argv[0];
    const char *forward[FCI_DIST_MAX_ARGS];
    size_t      forward_count = 0U;
    if (!fci_dist_client_forward_args(req->argv, req->argc, req->src_file,
                                      req->obj_file, forward,
                                      FCI_DIST_MAX_ARGS, &forward_count)) {
        return fci_err_set(err, FCI_ERR_UNSUP, "dist client: unsupported flags");
    }

    const char **pp = NULL;
    size_t       pp_count = 0U;
    if (!dc_preproc_argv(compiler, req->argv, req->argc, req->src_file,
                         &pp, &pp_count)) {
        return fci_err_set(err, FCI_ERR_NOMEM, "dist client: OOM preprocess argv");
    }
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv             = pp;
    pspec.argc             = pp_count;
    pspec.timeout_ms       = DC_PP_TIMEOUT_MS;
    pspec.max_output_bytes = DC_MAX_INPUT_BYTES;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    fci_status_t pst = fci_proc_run(&pspec, &pres, NULL);
    free(pp);
    if (pst != FCI_OK || pres.timed_out || pres.exit_code != 0 ||
        pres.stdout_buf == NULL || pres.stdout_len == 0U ||
        pres.output_truncated || pres.stdout_len > DC_MAX_INPUT_BYTES) {
        fci_proc_result_free(&pres);
        return fci_err_set(err, FCI_ERR_IO, "dist client: preprocessing failed");
    }

    char cas_root[FCI_MAX_PATH];
    size_t work_len = strlen(opts->work_root);
    if (work_len == 0U || work_len >= sizeof(cas_root)) {
        fci_proc_result_free(&pres);
        return fci_err_set(err, FCI_ERR_LIMIT, "dist client: work path too long");
    }
    memcpy(cas_root, opts->work_root, work_len + 1U);
    fci_err_t lerr;
    fci_err_clear(&lerr);
    if (fci_mkdir_p(opts->work_root, &lerr) != FCI_OK) {
        fci_proc_result_free(&pres);
        return fci_err_set(err, FCI_ERR_IO, "dist client: work root");
    }
    fci_cas_t cas;
    if (fci_cas_open(&cas, cas_root, 1U, &lerr) != FCI_OK) {
        fci_proc_result_free(&pres);
        return fci_err_set(err, FCI_ERR_IO, "dist client: local CAS");
    }
    char input_hex[FCI_DIST_KEY_CAP];
    fci_remote_cas_t *remote = NULL;
    if (!dc_upload(opts, (const uint8_t *)pres.stdout_buf, pres.stdout_len,
                   input_hex, &cas, &remote, err)) {
        fci_proc_result_free(&pres);
        if (remote != NULL) fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: CAS upload failed");
    }
    size_t pp_len = pres.stdout_len;
    uint8_t *pp_data = (uint8_t *)pres.stdout_buf;
    pres.stdout_buf = NULL;
    pres.stdout_len = 0U;
    fci_proc_result_free(&pres);

    fci_dist_caps_t caps;
    memset(&caps, 0, sizeof(caps));
    (void)snprintf(caps.os, sizeof(caps.os), "%s",
                   opts->os != NULL ? opts->os : fci_os_host_name());
    (void)snprintf(caps.arch, sizeof(caps.arch), "%s",
                   opts->arch != NULL ? opts->arch : fci_os_arch_name());
    if (opts->compiler_id != NULL) {
        (void)snprintf(caps.compiler_id, sizeof(caps.compiler_id), "%s",
                       opts->compiler_id);
    } else if (fci_dist_compiler_id(compiler, caps.compiler_id, err) != FCI_OK) {
        free(pp_data);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: compiler identity failed");
    }
    if (!dc_is_hex64(caps.compiler_id)) {
        free(pp_data);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_INVAL, "dist client: invalid compiler_id");
    }

    char request_key[FCI_DIST_KEY_CAP];
    fci_dist_request_key(&caps, lang, input_hex, forward, forward_count,
                         request_key);
    if (request_key[0] == '\0') {
        free(pp_data);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_INVAL, "dist client: request key failed");
    }
    (void)pp_len; /* preprocessed bytes were uploaded; no temp copy remains */
    free(pp_data);

    uint32_t job_ms = (opts->job_timeout_ms > 0U) ? opts->job_timeout_ms
                                                   : DC_DEFAULT_JOB_MS;
    if (job_ms > total_ms) job_ms = total_ms;
    if ((uint64_t)job_ms > (uint64_t)FCI_DIST_MAX_JOB_TTL_MS) {
        job_ms = (uint32_t)FCI_DIST_MAX_JOB_TTL_MS;
    }

    JsonArena *ja = json_arena_create(NULL, 8192U);
    if (ja == NULL) {
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_NOMEM, "dist client: OOM request");
    }
    JsonValue *root = json_make_object(ja);
    JsonValue *args = json_make_array(ja);
    bool built = root != NULL && args != NULL;
    if (built) {
        built = json_obj_setz(root, ja, "request_key",
                              json_make_stringz(ja, request_key)) == JSON_OK &&
                json_obj_setz(root, ja, "input_key",
                              json_make_stringz(ja, input_hex)) == JSON_OK &&
                json_obj_setz(root, ja, "lang",
                              json_make_stringz(ja, lang)) == JSON_OK &&
                json_obj_setz(root, ja, "os", json_make_stringz(ja, caps.os)) == JSON_OK &&
                json_obj_setz(root, ja, "arch",
                              json_make_stringz(ja, caps.arch)) == JSON_OK &&
                json_obj_setz(root, ja, "compiler_id",
                              json_make_stringz(ja, caps.compiler_id)) == JSON_OK &&
                json_obj_setz(root, ja, "timeout_ms",
                              json_make_int(ja, (int64_t)job_ms)) == JSON_OK;
    }
    for (size_t i = 0U; built && i < forward_count; ++i) {
        built = json_arr_push(args, ja, json_make_stringz(ja, forward[i])) == JSON_OK;
    }
    if (built) built = json_obj_setz(root, ja, "args", args) == JSON_OK;
    char  *json_body = NULL;
    size_t json_len = 0U;
    if (!built || json_write_arena(root, ja, &json_body, &json_len, NULL) != JSON_OK ||
        json_body == NULL) {
        json_arena_destroy(ja);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_NOMEM, "dist client: serialize request");
    }
    char *submit_body = (char *)malloc(json_len + 1U);
    if (submit_body == NULL) {
        json_arena_destroy(ja);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_NOMEM, "dist client: OOM submit");
    }
    memcpy(submit_body, json_body, json_len);
    submit_body[json_len] = '\0';
    json_arena_destroy(ja);

    int    status = 0;
    char  *resp = NULL;
    uint64_t job_id = 0U;
    bool submitted = dc_http_call(&sched, "POST", "/dist/jobs", submit_body,
                                  &status, &resp) && status == 200 &&
                     dc_parse_submit_id(resp, &job_id);
    free(resp);
    free(submit_body);
    if (!submitted) {
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: submit failed");
    }

    uint64_t start_ns = fci_now_ns();
    uint64_t budget_ns = (uint64_t)total_ms * 1000000ULL;
    char     object_key[FCI_DIST_KEY_CAP];
    bool     done = false;
    for (;;) {
        if (fci_now_ns() - start_ns >= budget_ns) {
            fci_remote_cas_close(remote);
            return fci_err_set(err, FCI_ERR_TIMEOUT, "dist client: result timeout");
        }
        char path[64];
        (void)snprintf(path, sizeof(path), "/dist/jobs/%llu",
                       (unsigned long long)job_id);
        resp = NULL;
        if (dc_http_call(&sched, "GET", path, NULL, &status, &resp)) {
            if (status == 404 || status == 401 || status == 403) {
                free(resp);
                fci_remote_cas_close(remote);
                return fci_err_set(err, FCI_ERR_IO,
                                   "dist client: job lost or unauthorized");
            }
            char state[16];
            if (status == 200 && dc_parse_view(resp, state, sizeof(state),
                                               object_key, sizeof(object_key))) {
                if (strcmp(state, "done") == 0) {
                    free(resp);
                    done = true;
                    break;
                }
                if (strcmp(state, "failed") == 0 || strcmp(state, "expired") == 0) {
                    free(resp);
                    fci_remote_cas_close(remote);
                    return fci_err_set(err, FCI_ERR_JOB_FAILED,
                                       "dist client: worker job failed");
                }
            }
        }
        free(resp);
        fci_sleep_ms(25U);
    }
    if (!done || !dc_is_hex64(object_key)) {
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: invalid result");
    }

    fci_digest_t obj_dig;
    if (!fci_digest_from_hex(object_key, &obj_dig)) {
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: invalid object key");
    }
    bool hit = false;
    fci_err_clear(err);
    if (fci_remote_cas_fetch_blob(remote, &cas, &obj_dig, &hit) != FCI_OK || !hit) {
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: object fetch failed");
    }
    char tmp_path[FCI_MAX_PATH];
    int  tn = snprintf(tmp_path, sizeof(tmp_path), "%s/tmp/out-%s-%lu-%llu-%llu",
                       opts->work_root, object_key,
                       dc_pid(), (unsigned long long)fci_now_ns(),
                       (unsigned long long)dc_next_seq());
    if (tn <= 0 || (size_t)tn >= sizeof(tmp_path)) {
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_LIMIT, "dist client: temp path too long");
    }
    (void)fci_remove_file(tmp_path);
    if (fci_cas_get_blob(&cas, &obj_dig, tmp_path, &hit, err) != FCI_OK || !hit) {
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: object restore failed");
    }
    fci_digest_t got;
    uint64_t     obj_bytes = 0U;
    fci_stat_t   ost;
    if (!fci_is_regular_file(tmp_path) ||
        fci_blake3_file(tmp_path, &got, &obj_bytes, err) != FCI_OK ||
        !fci_digest_eq(&got, &obj_dig) || obj_bytes == 0U ||
        obj_bytes > DC_MAX_OBJECT_BYTES || fci_stat(tmp_path, &ost) != FCI_OK ||
        !ost.exists || ost.is_dir) {
        (void)fci_remove_file(tmp_path);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_CORRUPT, "dist client: object verification failed");
    }
    uint8_t *obj_data = NULL;
    size_t   obj_len = 0U;
    if (fci_read_file(tmp_path, DC_MAX_OBJECT_BYTES, &obj_data, &obj_len, err) != FCI_OK ||
        fci_write_file_atomic(req->obj_file, obj_data, obj_len, 0644U, err) != FCI_OK) {
        free(obj_data);
        (void)fci_remove_file(tmp_path);
        fci_remote_cas_close(remote);
        return fci_err_set(err, FCI_ERR_IO, "dist client: object install failed");
    }
    free(obj_data);
    (void)fci_remove_file(tmp_path);
    fci_remote_cas_close(remote);
    if (opts->verbose) {
        fprintf(stderr, "[fastci dist] installed %s (%llu bytes)\n", req->obj_file,
                (unsigned long long)obj_bytes);
    }
    return FCI_OK;
}
