/* FastCi - Distributed compilation scheduler HTTP service.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/dist_service.h"
#include "fastci/dist_archive.h"
#include "fastci/dist_sched.h"
#include "fastci/hash.h"
#include "fastci/os.h"

#include "json_pal.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SVC_MAX_BODY_BYTES = 256U * 1024U,
    SVC_MAX_SLOTS      = 64U,
    SVC_MAX_REASON     = 128U,
    SVC_DEFAULT_REAPER = 250U,
    SVC_DEFAULT_SAVE   = 2000U,
    SVC_MAX_WAIT_MS    = 500U,
    SVC_HTTP_WORKERS   = 32U
};

typedef struct {
    const fci_dist_service_opts_t *opts;
    fci_dist_sched_t              *sched;
    char                           token[FCI_DIST_HTTP_AUTH_CAP];
    fci_mutex_t                   *notify_mu;
    fci_cond_t                    *work_cv;
    fci_cond_t                    *done_cv;
    uint64_t                       work_seq;
    uint64_t                       done_seq;
} svc_ctx_t;

static void svc_notify_work(svc_ctx_t *ctx) {
    if (ctx->notify_mu == NULL || ctx->work_cv == NULL) return;
    fci_mutex_lock(ctx->notify_mu);
    ctx->work_seq++;
    fci_cond_broadcast(ctx->work_cv);
    fci_mutex_unlock(ctx->notify_mu);
}

static void svc_notify_done(svc_ctx_t *ctx) {
    if (ctx->notify_mu == NULL || ctx->done_cv == NULL) return;
    fci_mutex_lock(ctx->notify_mu);
    ctx->done_seq++;
    fci_cond_broadcast(ctx->done_cv);
    fci_mutex_unlock(ctx->notify_mu);
}

static int64_t svc_now_ms(void) {
    return (int64_t)(fci_now_ns() / 1000000ULL);
}

static bool svc_auth(const svc_ctx_t *ctx, const fci_dist_http_req_t *req) {
    if (ctx->token[0] == '\0') return false;
    char expected[FCI_DIST_HTTP_AUTH_CAP + 8U];
    int  n = snprintf(expected, sizeof(expected), "Bearer %s", ctx->token);
    if (n <= 0 || (size_t)n >= sizeof(expected)) return false;
    return fci_ct_str_eq(req->authorization, expected);
}

static void svc_json(fci_dist_http_resp_t *resp, int status, JsonArena *ja,
                     JsonValue *root) {
    if (root == NULL) {
        resp->status = 500;
        return;
    }
    char  *out = NULL;
    size_t len = 0U;
    if (json_write_arena(root, ja, &out, &len, NULL) != JSON_OK || out == NULL) {
        resp->status = 500;
        return;
    }
    char *copy = (char *)malloc(len + 1U);
    if (copy == NULL) {
        resp->status = 500;
        return;
    }
    memcpy(copy, out, len);
    copy[len]  = '\0';
    resp->status   = status;
    resp->body     = copy;
    resp->body_len = len;
}

static void svc_error(fci_dist_http_resp_t *resp, int status, const char *msg) {
    JsonArena *ja = json_arena_create(NULL, 1024U);
    if (ja == NULL) {
        resp->status = 500;
        return;
    }
    JsonValue *root = json_make_object(ja);
    if (root != NULL) {
        (void)json_obj_setz(root, ja, "error", json_make_stringz(ja, msg));
    }
    svc_json(resp, status, ja, root);
    json_arena_destroy(ja);
}

static void svc_ok(fci_dist_http_resp_t *resp) {
    JsonArena *ja = json_arena_create(NULL, 1024U);
    if (ja == NULL) {
        resp->status = 500;
        return;
    }
    JsonValue *root = json_make_object(ja);
    if (root != NULL) {
        (void)json_obj_setz(root, ja, "ok", json_make_bool(ja, true));
    }
    svc_json(resp, 200, ja, root);
    json_arena_destroy(ja);
}

static JsonValue *svc_parse_body(JsonArena *ja, const fci_dist_http_req_t *req) {
    if (req->body_len == 0U || req->body_len > (size_t)SVC_MAX_BODY_BYTES ||
        req->body == NULL) {
        return NULL;
    }
    JsonError je = JSON_OK;
    JsonValue *root = json_parse(ja, req->body, req->body_len, &je);
    if (root == NULL || je != JSON_OK || !json_is_object(root)) return NULL;
    return root;
}

static bool svc_get_str(const JsonValue *obj, const char *key, char *out,
                        size_t cap, bool allow_empty) {
    JsonValue *v = NULL;
    if (json_obj_get(obj, key, &v) != JSON_OK || !json_is_string(v)) return false;
    const char *s = NULL;
    uint32_t    n = 0U;
    if (json_get_string(v, &s, &n) != JSON_OK || s == NULL) return false;
    if ((!allow_empty && n == 0U) || (size_t)n >= cap) return false;
    for (uint32_t i = 0U; i < n; ++i) {
        if (s[i] == '\0') return false;
    }
    memcpy(out, s, (size_t)n);
    out[n] = '\0';
    return true;
}

static bool svc_get_i64(const JsonValue *obj, const char *key, int64_t *out) {
    JsonValue *v = NULL;
    if (json_obj_get(obj, key, &v) != JSON_OK || !json_is_integer(v)) return false;
    return json_get_int(v, out) == JSON_OK;
}

static bool svc_get_args(const JsonValue *root, char storage[FCI_DIST_MAX_ARGS][FCI_DIST_ARG_CAP],
                         const char **args, size_t *argc_out) {
    if (storage == NULL || args == NULL || argc_out == NULL) return false;
    *argc_out = 0U;
    JsonValue *v = NULL;
    if (json_obj_get(root, "args", &v) != JSON_OK) return true; /* optional */
    if (!json_is_array(v)) return false;
    uint32_t n = 0U;
    if (json_get_arr_len(v, &n) != JSON_OK || n > (uint32_t)FCI_DIST_MAX_ARGS) {
        return false;
    }
    for (uint32_t i = 0U; i < n; ++i) {
        JsonValue *item = NULL;
        if (json_arr_get(v, i, &item) != JSON_OK || !json_is_string(item)) return false;
        const char *s = NULL;
        uint32_t    len = 0U;
        if (json_get_string(item, &s, &len) != JSON_OK || s == NULL ||
            len == 0U || len >= (uint32_t)FCI_DIST_ARG_CAP) {
            return false;
        }
        for (uint32_t k = 0U; k < len; ++k) {
            if (s[k] == '\0') return false;
        }
        memcpy(storage[i], s, (size_t)len);
        storage[i][len] = '\0';
        args[i] = storage[i];
    }
    *argc_out = (size_t)n;
    return true;
}

static bool svc_worker_id_ok(const char *s) {
    size_t n = strlen(s);
    if (n == 0U || n >= (size_t)FCI_DIST_WORKER_ID_CAP) return false;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!(isalnum(c) || c == '-' || c == '_' || c == '.')) return false;
    }
    return true;
}

static bool svc_platform_ok(const char *s) {
    size_t n = strlen(s);
    if (n == 0U || n >= (size_t)FCI_DIST_PLATFORM_CAP) return false;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!(isalnum(c) || c == '-' || c == '_' || c == '+' || c == '.')) return false;
    }
    return true;
}

static bool svc_triple_ok(const char *s) {
    if (s == NULL) return false;
    if (s[0] == '\0') return true;
    size_t n = strlen(s);
    if (n >= (size_t)FCI_DIST_TRIPLE_CAP) return false;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        if (!ok) return false;
    }
    return true;
}

static bool svc_caps_from_json(const JsonValue *root, fci_dist_caps_t *caps) {
    memset(caps, 0, sizeof(*caps));
    if (!svc_get_str(root, "os", caps->os, sizeof(caps->os), false)) return false;
    if (!svc_get_str(root, "arch", caps->arch, sizeof(caps->arch), false)) return false;
    if (!svc_get_str(root, "compiler_id", caps->compiler_id,
                     sizeof(caps->compiler_id), false)) {
        return false;
    }
    JsonValue *opt = NULL;
    if (json_obj_get(root, "target_triple", &opt) == JSON_OK) {
        if (!svc_get_str(root, "target_triple", caps->target_triple,
                         sizeof(caps->target_triple), true) ||
            !svc_triple_ok(caps->target_triple)) {
            return false;
        }
    }
    if (json_obj_get(root, "sysroot_hash", &opt) == JSON_OK) {
        if (!svc_get_str(root, "sysroot_hash", caps->sysroot_hash,
                         sizeof(caps->sysroot_hash), true) ||
            (caps->sysroot_hash[0] != '\0' && !fci_is_hex64(caps->sysroot_hash))) {
            return false;
        }
    }
    return svc_platform_ok(caps->os) && svc_platform_ok(caps->arch) &&
           fci_is_hex64(caps->compiler_id);
}

static bool svc_parse_wait_ms_val(const char *val, uint32_t *out) {
    if (val == NULL || val[0] == '\0' || out == NULL) return false;
    uint64_t v = 0U;
    for (size_t i = 0U; val[i] != '\0'; ++i) {
        char c = val[i];
        if (c < '0' || c > '9') return false;
        v = v * 10U + (uint64_t)(c - '0');
        if (v > 60000U) return false;
    }
    *out = (v > (uint64_t)SVC_MAX_WAIT_MS) ? (uint32_t)SVC_MAX_WAIT_MS : (uint32_t)v;
    return true;
}

static bool svc_query_next(const char *query, char out[FCI_DIST_WORKER_ID_CAP],
                           uint32_t *wait_ms_out) {
    static const char prefix[]  = "worker_id=";
    static const char wait_pfx[] = "wait_ms=";
    if (wait_ms_out != NULL) *wait_ms_out = 0U;
    if (query == NULL || strncmp(query, prefix, sizeof(prefix) - 1U) != 0) return false;
    const char *value = query + sizeof(prefix) - 1U;
    if (value[0] == '\0' || strchr(value, '%') != NULL) {
        return false;
    }
    const char *amp = strchr(value, '&');
    size_t      vlen = (amp != NULL) ? (size_t)(amp - value) : strlen(value);
    if (vlen == 0U || vlen >= (size_t)FCI_DIST_WORKER_ID_CAP) return false;
    memcpy(out, value, vlen);
    out[vlen] = '\0';
    if (!svc_worker_id_ok(out)) return false;

    if (amp != NULL) {
        const char *rest = amp + 1U;
        if (strncmp(rest, wait_pfx, sizeof(wait_pfx) - 1U) != 0) return false;
        uint32_t w = 0U;
        if (!svc_parse_wait_ms_val(rest + sizeof(wait_pfx) - 1U, &w)) return false;
        if (wait_ms_out != NULL) *wait_ms_out = w;
    }
    return true;
}

static bool svc_query_get(const char *query, uint32_t *wait_ms_out,
                          char request_key[FCI_DIST_KEY_CAP],
                          bool *has_request_key_out) {
    static const char wait_pfx[] = "wait_ms=";
    static const char key_pfx[]  = "request_key=";
    if (wait_ms_out != NULL) *wait_ms_out = 0U;
    if (request_key != NULL) request_key[0] = '\0';
    if (has_request_key_out != NULL) *has_request_key_out = false;
    if (query == NULL || query[0] == '\0') return true;
    bool saw_wait = false;
    bool saw_key  = false;
    const char *p = query;
    while (*p != '\0') {
        const char *amp = strchr(p, '&');
        size_t len = (amp != NULL) ? (size_t)(amp - p) : strlen(p);
        if (len == 0U) return false;
        if (len > sizeof(wait_pfx) - 1U &&
            strncmp(p, wait_pfx, sizeof(wait_pfx) - 1U) == 0) {
            if (saw_wait) return false;
            char val[16];
            size_t vlen = len - (sizeof(wait_pfx) - 1U);
            if (vlen == 0U || vlen >= sizeof(val)) return false;
            memcpy(val, p + sizeof(wait_pfx) - 1U, vlen);
            val[vlen] = '\0';
            uint32_t w = 0U;
            if (!svc_parse_wait_ms_val(val, &w)) return false;
            if (wait_ms_out != NULL) *wait_ms_out = w;
            saw_wait = true;
        } else if (len > sizeof(key_pfx) - 1U &&
                   strncmp(p, key_pfx, sizeof(key_pfx) - 1U) == 0) {
            if (saw_key || request_key == NULL) return false;
            size_t vlen = len - (sizeof(key_pfx) - 1U);
            if (vlen != 64U || vlen >= (size_t)FCI_DIST_KEY_CAP) return false;
            memcpy(request_key, p + sizeof(key_pfx) - 1U, vlen);
            request_key[vlen] = '\0';
            if (!fci_is_hex64(request_key)) return false;
            if (has_request_key_out != NULL) *has_request_key_out = true;
            saw_key = true;
        } else {
            return false;
        }
        if (amp == NULL) break;
        p = amp + 1U;
    }
    return true;
}

static const char *svc_state_name(fci_dist_job_state_t state) {
    switch (state) {
        case FCI_DIST_JOB_PENDING: return "pending";
        case FCI_DIST_JOB_RUNNING: return "running";
        case FCI_DIST_JOB_DONE:    return "done";
        case FCI_DIST_JOB_FAILED:  return "failed";
        case FCI_DIST_JOB_EXPIRED: return "expired";
        default:                   return "unknown";
    }
}

static JsonValue *svc_job_json(JsonArena *ja, const fci_dist_job_view_t *view) {
    JsonValue *root = json_make_object(ja);
    if (root == NULL) return NULL;
    const char *imode = (view->input_mode[0] != '\0') ? view->input_mode : "preproc";
    if (json_obj_setz(root, ja, "id", json_make_int(ja, (int64_t)view->id)) != JSON_OK ||
        json_obj_setz(root, ja, "state",
                      json_make_stringz(ja, svc_state_name(view->state))) != JSON_OK ||
        json_obj_setz(root, ja, "request_key",
                      json_make_stringz(ja, view->request_key)) != JSON_OK ||
        json_obj_setz(root, ja, "input_key",
                      json_make_stringz(ja, view->input_key)) != JSON_OK ||
        json_obj_setz(root, ja, "object_key",
                      json_make_stringz(ja, view->object_key)) != JSON_OK ||
        json_obj_setz(root, ja, "stderr_key",
                      json_make_stringz(ja, view->stderr_key)) != JSON_OK ||
        json_obj_setz(root, ja, "lang",
                      json_make_stringz(ja, view->lang)) != JSON_OK ||
        json_obj_setz(root, ja, "input_mode",
                      json_make_stringz(ja, imode)) != JSON_OK ||
        json_obj_setz(root, ja, "entry_path",
                      json_make_stringz(ja, view->entry_path)) != JSON_OK) {
        return NULL;
    }
    JsonValue *args = json_make_array(ja);
    if (args == NULL) return NULL;
    size_t off = 0U;
    while (off < (size_t)view->args_len) {
        const char *arg = view->args + off;
        size_t n = 0U;
        while (off + n < (size_t)view->args_len && arg[n] != '\0') n++;
        if (n == 0U || off + n >= (size_t)view->args_len) return NULL;
        if (json_arr_push(args, ja, json_make_stringz(ja, arg)) != JSON_OK) {
            return NULL;
        }
        off += n + 1U;
    }
    if (json_obj_setz(root, ja, "args", args) != JSON_OK ||
        json_obj_setz(root, ja, "exit_code",
                      json_make_int(ja, (int64_t)view->exit_code)) != JSON_OK ||
        json_obj_setz(root, ja, "error",
                      json_make_stringz(ja, view->error)) != JSON_OK ||
        json_obj_setz(root, ja, "timeout_ms",
                      json_make_int(ja, (int64_t)view->timeout_ms)) != JSON_OK ||
        json_obj_setz(root, ja, "submitted_ms",
                      json_make_int(ja, (int64_t)view->submitted_ms)) != JSON_OK ||
        json_obj_setz(root, ja, "deadline_ms",
                      json_make_int(ja, (int64_t)view->deadline_ms)) != JSON_OK) {
        return NULL;
    }
    return root;
}

static bool svc_parse_job_id(const char *rest, uint64_t *id_out, size_t *used_out) {
    if (rest == NULL || id_out == NULL || used_out == NULL) return false;
    if (rest[0] < '0' || rest[0] > '9') return false;
    uint64_t v = 0U;
    size_t   i = 0U;
    while (rest[i] >= '0' && rest[i] <= '9') {
        uint64_t digit = (uint64_t)(rest[i] - '0');
        if (v > (UINT64_MAX - digit) / 10ULL) return false;
        v = v * 10ULL + digit;
        i++;
    }
    if (v == 0U) return false;
    *id_out  = v;
    *used_out = i;
    return true;
}

static void svc_handle_register(svc_ctx_t *ctx, const fci_dist_http_req_t *req,
                                fci_dist_http_resp_t *resp) {
    JsonArena *ja = json_arena_create(NULL, 4096U);
    if (ja == NULL) {
        svc_error(resp, 500, "out of memory");
        return;
    }
    JsonValue *root = svc_parse_body(ja, req);
    if (root == NULL) {
        json_arena_destroy(ja);
        svc_error(resp, 400, "invalid JSON body");
        return;
    }
    char worker_id[FCI_DIST_WORKER_ID_CAP];
    fci_dist_caps_t caps;
    int64_t slots = 0;
    bool ok = svc_get_str(root, "worker_id", worker_id, sizeof(worker_id), false) &&
              svc_caps_from_json(root, &caps) &&
              svc_get_i64(root, "slots", &slots);
    if (!ok || !svc_worker_id_ok(worker_id) ||
        slots < 1 || slots > (int64_t)SVC_MAX_SLOTS) {
        json_arena_destroy(ja);
        svc_error(resp, 400, "invalid register fields");
        return;
    }

    fci_dist_rc_t rc = fci_dist_sched_register_worker(ctx->sched, worker_id, &caps,
                                                      (uint32_t)slots, svc_now_ms());
    json_arena_destroy(ja);
    switch (rc) {
        case FCI_DIST_OK:             svc_ok(resp); break;
        case FCI_DIST_INVAL:          svc_error(resp, 400, "invalid worker capability"); break;
        case FCI_DIST_BAD_STATE:      svc_error(resp, 409, "worker state conflict"); break;
        case FCI_DIST_QUOTA_EXCEEDED: svc_error(resp, 429, "worker slot quota exceeded"); break;
        case FCI_DIST_QUEUE_FULL:     svc_error(resp, 429, "worker table full"); break;
        default:                      svc_error(resp, 500, "worker registration failed"); break;
    }
}

static bool svc_lang_ok(const char *lang) {
    return strcmp(lang, "c") == 0 || strcmp(lang, "c++") == 0 ||
           strcmp(lang, "msvc-c") == 0 || strcmp(lang, "msvc-c++") == 0 ||
           strcmp(lang, "rust") == 0;
}

static void svc_handle_submit(svc_ctx_t *ctx, const fci_dist_http_req_t *req,
                              fci_dist_http_resp_t *resp) {
    JsonArena *ja = json_arena_create(NULL, 4096U);
    if (ja == NULL) {
        svc_error(resp, 500, "out of memory");
        return;
    }
    JsonValue *root = svc_parse_body(ja, req);
    if (root == NULL) {
        json_arena_destroy(ja);
        svc_error(resp, 400, "invalid JSON body");
        return;
    }
    char (*arg_storage)[FCI_DIST_ARG_CAP] =
        (char (*)[FCI_DIST_ARG_CAP])calloc(FCI_DIST_MAX_ARGS, FCI_DIST_ARG_CAP);
    if (arg_storage == NULL) {
        json_arena_destroy(ja);
        svc_error(resp, 500, "out of memory");
        return;
    }
    char request_key[FCI_DIST_KEY_CAP];
    char input_key[FCI_DIST_KEY_CAP];
    char lang[FCI_DIST_LANG_CAP];
    char input_mode[FCI_DIST_INPUT_MODE_CAP];
    char entry_path[FCI_DIST_ENTRY_CAP];
    const char *args[FCI_DIST_MAX_ARGS];
    size_t argc = 0U;
    int64_t timeout_ms = 0;
    fci_dist_caps_t caps;
    (void)snprintf(input_mode, sizeof(input_mode), "preproc");
    entry_path[0] = '\0';

    bool ok = svc_get_str(root, "request_key", request_key, sizeof(request_key), false) &&
              svc_get_str(root, "input_key", input_key, sizeof(input_key), false) &&
              svc_get_str(root, "lang", lang, sizeof(lang), false) &&
              svc_get_i64(root, "timeout_ms", &timeout_ms) &&
              svc_caps_from_json(root, &caps) &&
              svc_get_args(root, arg_storage, args, &argc);
    JsonValue *im_v = NULL;
    if (ok && json_obj_get(root, "input_mode", &im_v) == JSON_OK) {
        ok = svc_get_str(root, "input_mode", input_mode, sizeof(input_mode), false);
    }
    JsonValue *ep_v = NULL;
    if (ok && json_obj_get(root, "entry_path", &ep_v) == JSON_OK) {
        ok = svc_get_str(root, "entry_path", entry_path, sizeof(entry_path), true);
    }
    if (ok && strcmp(input_mode, "archive") == 0) {
        ok = fci_dist_archive_path_safe(entry_path);
    } else if (ok && strcmp(input_mode, "preproc") == 0) {
        ok = (entry_path[0] == '\0' && strcmp(lang, "rust") != 0);
    } else {
        ok = false;
    }

    if (!ok || !fci_is_hex64(request_key) || !fci_is_hex64(input_key) ||
        !svc_lang_ok(lang) ||
        timeout_ms < 1 || timeout_ms > (int64_t)FCI_DIST_MAX_JOB_TTL_MS) {
        free(arg_storage);
        json_arena_destroy(ja);
        svc_error(resp, 400, "invalid job fields");
        return;
    }

    /* The scheduler never trusts a client-supplied idempotency key: recompute
     * it so args/capability/input/mode/entry cannot disagree with the key. */
    char computed[FCI_DIST_KEY_CAP];
    fci_dist_request_key_v3(&caps, lang, input_mode, entry_path, input_key,
                            args, argc, computed);
    if (computed[0] == '\0' || !fci_ct_str_eq(computed, request_key)) {
        free(arg_storage);
        json_arena_destroy(ja);
        svc_error(resp, 400, "request key mismatch");
        return;
    }

    uint64_t job_id = 0U;
    fci_dist_rc_t rc = fci_dist_sched_submit_v2(ctx->sched, &caps, lang,
                                                input_mode, entry_path,
                                                request_key, input_key,
                                                args, argc,
                                                (uint32_t)timeout_ms,
                                                svc_now_ms(), &job_id);
    free(arg_storage);
    if (rc == FCI_DIST_OK) {
        svc_notify_work(ctx);
        JsonValue *out = json_make_object(ja);
        if (out != NULL &&
            json_obj_setz(out, ja, "job_id", json_make_int(ja, (int64_t)job_id)) != JSON_OK) {
            out = NULL;
        }
        svc_json(resp, 200, ja, out);
    } else if (rc == FCI_DIST_QUOTA_EXCEEDED) {
        svc_error(resp, 429, "pending job quota exceeded");
    } else if (rc == FCI_DIST_QUEUE_FULL) {
        svc_error(resp, 429, "job queue full");
    } else {
        svc_error(resp, 400, "job submission rejected");
    }
    json_arena_destroy(ja);
}

static void svc_handle_next(svc_ctx_t *ctx, const fci_dist_http_req_t *req,
                            fci_dist_http_resp_t *resp) {
    char     worker_id[FCI_DIST_WORKER_ID_CAP];
    uint32_t wait_ms = 0U;
    if (!svc_query_next(req->query, worker_id, &wait_ms)) {
        svc_error(resp, 400, "invalid worker_id query");
        return;
    }

    uint64_t            deadline_ns = (wait_ms > 0U)
                                      ? (fci_now_ns() + (uint64_t)wait_ms * 1000000ULL)
                                      : 0ULL;
    fci_dist_job_view_t view;
    fci_dist_rc_t       rc = FCI_DIST_NO_JOB;

    for (;;) {
        uint64_t seq = 0ULL;
        if (wait_ms > 0U && ctx->notify_mu != NULL) {
            fci_mutex_lock(ctx->notify_mu);
            seq = ctx->work_seq;
            fci_mutex_unlock(ctx->notify_mu);
        }

        rc = fci_dist_sched_next_job(ctx->sched, worker_id, svc_now_ms(), &view);
        if (rc != FCI_DIST_NO_JOB || wait_ms == 0U || ctx->notify_mu == NULL) {
            break;
        }
        if (ctx->opts->ctl != NULL && fci_dist_http_ctl_stopping(ctx->opts->ctl)) {
            break;
        }
        uint64_t now_ns = fci_now_ns();
        if (now_ns >= deadline_ns) {
            break;
        }
        uint64_t rem_ms = (deadline_ns - now_ns + 999999ULL) / 1000000ULL;
        if (rem_ms == 0ULL) break;
        if (rem_ms > (uint64_t)SVC_MAX_WAIT_MS) rem_ms = (uint64_t)SVC_MAX_WAIT_MS;

        fci_mutex_lock(ctx->notify_mu);
        if (ctx->work_seq == seq &&
            !(ctx->opts->ctl != NULL && fci_dist_http_ctl_stopping(ctx->opts->ctl))) {
            (void)fci_cond_timedwait(ctx->work_cv, ctx->notify_mu, (uint32_t)rem_ms);
        }
        fci_mutex_unlock(ctx->notify_mu);
    }

    if (rc == FCI_DIST_OK) {
        JsonArena *ja = json_arena_create(NULL, 4096U);
        if (ja == NULL) {
            svc_error(resp, 500, "out of memory");
            return;
        }
        svc_json(resp, 200, ja, svc_job_json(ja, &view));
        json_arena_destroy(ja);
    } else if (rc == FCI_DIST_NO_JOB) {
        resp->status = 204;
    } else if (rc == FCI_DIST_WORKER_UNKNOWN) {
        svc_error(resp, 404, "unknown worker");
    } else {
        svc_error(resp, 400, "next job failed");
    }
}

static void svc_handle_heartbeat(svc_ctx_t *ctx, const fci_dist_http_req_t *req,
                                 fci_dist_http_resp_t *resp) {
    JsonArena *ja = json_arena_create(NULL, 2048U);
    if (ja == NULL) {
        svc_error(resp, 500, "out of memory");
        return;
    }
    JsonValue *root = svc_parse_body(ja, req);
    char worker_id[FCI_DIST_WORKER_ID_CAP];
    bool ok = root != NULL &&
              svc_get_str(root, "worker_id", worker_id, sizeof(worker_id), false) &&
              svc_worker_id_ok(worker_id);
    json_arena_destroy(ja);
    if (!ok) {
        svc_error(resp, 400, "invalid heartbeat");
        return;
    }
    fci_dist_rc_t rc = fci_dist_sched_heartbeat(ctx->sched, worker_id,
                                                svc_now_ms());
    if (rc == FCI_DIST_OK) {
        svc_ok(resp);
    } else if (rc == FCI_DIST_WORKER_UNKNOWN) {
        svc_error(resp, 404, "unknown worker");
    } else {
        svc_error(resp, 400, "heartbeat failed");
    }
}

static void svc_handle_result(svc_ctx_t *ctx, const fci_dist_http_req_t *req,
                              uint64_t job_id, fci_dist_http_resp_t *resp) {
    JsonArena *ja = json_arena_create(NULL, 4096U);
    if (ja == NULL) {
        svc_error(resp, 500, "out of memory");
        return;
    }
    JsonValue *root = svc_parse_body(ja, req);
    if (root == NULL) {
        json_arena_destroy(ja);
        svc_error(resp, 400, "invalid JSON body");
        return;
    }
    char worker_id[FCI_DIST_WORKER_ID_CAP];
    if (!svc_get_str(root, "worker_id", worker_id, sizeof(worker_id), false) ||
        !svc_worker_id_ok(worker_id)) {
        json_arena_destroy(ja);
        svc_error(resp, 400, "invalid worker_id");
        return;
    }
    char result_request_key[FCI_DIST_KEY_CAP];
    if (!svc_get_str(root, "request_key", result_request_key,
                     sizeof(result_request_key), false) ||
        !fci_is_hex64(result_request_key)) {
        json_arena_destroy(ja);
        svc_error(resp, 400, "invalid request_key");
        return;
    }

    char reason[SVC_MAX_REASON];
    JsonValue *err_v = NULL;
    JsonValue *obj_v = NULL;
    bool has_error_key = (json_obj_get(root, "error", &err_v) == JSON_OK);
    bool has_obj_key   = (json_obj_get(root, "object_key", &obj_v) == JSON_OK);
    fci_dist_rc_t rc;
    if (has_error_key) {
        if (has_obj_key || !svc_get_str(root, "error", reason, sizeof(reason), false)) {
            json_arena_destroy(ja);
            svc_error(resp, 400, "invalid error field");
            return;
        }
        for (size_t i = 0U; reason[i] != '\0'; ++i) {
            unsigned char ch = (unsigned char)reason[i];
            if (ch < 0x20U || ch == 0x7FU) {
                json_arena_destroy(ja);
                svc_error(resp, 400, "invalid error text");
                return;
            }
        }
        rc = fci_dist_sched_fail_key(ctx->sched, worker_id, job_id,
                                     result_request_key, reason, svc_now_ms());
    } else {
        int64_t exit_code = 0;
        if (!svc_get_i64(root, "exit_code", &exit_code) ||
            exit_code < 0 || exit_code > 255) {
            json_arena_destroy(ja);
            svc_error(resp, 400, "invalid result fields");
            return;
        }
        if (exit_code != 0) {
            char msg[64];
            (void)snprintf(msg, sizeof(msg), "compiler exited %d", (int)exit_code);
            rc = fci_dist_sched_fail_key(ctx->sched, worker_id, job_id,
                                         result_request_key, msg, svc_now_ms());
        } else {
            char object_key[FCI_DIST_KEY_CAP];
            char stderr_key[FCI_DIST_KEY_CAP];
            stderr_key[0] = '\0';
            if (!svc_get_str(root, "object_key", object_key, sizeof(object_key), false) ||
                !fci_is_hex64(object_key)) {
                json_arena_destroy(ja);
                svc_error(resp, 400, "invalid result fields");
                return;
            }
            JsonValue *errk_v = NULL;
            if (json_obj_get(root, "stderr_key", &errk_v) == JSON_OK) {
                if (!svc_get_str(root, "stderr_key", stderr_key, sizeof(stderr_key), true) ||
                    (stderr_key[0] != '\0' && !fci_is_hex64(stderr_key))) {
                    json_arena_destroy(ja);
                    svc_error(resp, 400, "invalid stderr_key field");
                    return;
                }
            }
            rc = fci_dist_sched_complete_key(ctx->sched, worker_id, job_id,
                                             result_request_key, object_key,
                                             stderr_key[0] != '\0' ? stderr_key : NULL,
                                             0, svc_now_ms());
        }
    }
    json_arena_destroy(ja);

    if (rc == FCI_DIST_OK) {
        svc_notify_done(ctx);
        svc_ok(resp);
    } else if (rc == FCI_DIST_NOT_FOUND) {
        svc_error(resp, 404, "job not found");
    } else if (rc == FCI_DIST_EXPIRED) {
        svc_error(resp, 409, "job expired");
    } else if (rc == FCI_DIST_DUPLICATE) {
        svc_error(resp, 409, "result already committed");
    } else if (rc == FCI_DIST_BAD_STATE) {
        svc_error(resp, 409, "job not running on this worker");
    } else {
        svc_error(resp, 400, "result rejected");
    }
}

static void svc_handle_get(svc_ctx_t *ctx, const fci_dist_http_req_t *req,
                           uint64_t job_id, fci_dist_http_resp_t *resp) {
    uint32_t wait_ms = 0U;
    char     query_request_key[FCI_DIST_KEY_CAP];
    bool     has_query_request_key = false;
    if (!svc_query_get(req->query, &wait_ms, query_request_key,
                       &has_query_request_key)) {
        svc_error(resp, 400, "invalid query");
        return;
    }

    uint64_t            deadline_ns = (wait_ms > 0U)
                                      ? (fci_now_ns() + (uint64_t)wait_ms * 1000000ULL)
                                      : 0ULL;
    fci_dist_job_view_t view;
    fci_dist_rc_t       rc = FCI_DIST_NOT_FOUND;

    for (;;) {
        uint64_t seq = 0ULL;
        if (wait_ms > 0U && ctx->notify_mu != NULL) {
            fci_mutex_lock(ctx->notify_mu);
            seq = ctx->done_seq;
            fci_mutex_unlock(ctx->notify_mu);
        }

        rc = fci_dist_sched_get(ctx->sched, job_id, svc_now_ms(), &view);
        if (rc != FCI_DIST_OK) {
            svc_error(resp, 404, "job not found");
            return;
        }
        if (has_query_request_key &&
            strcmp(view.request_key, query_request_key) != 0) {
            svc_error(resp, 409, "job request key mismatch");
            return;
        }
        bool terminal = (view.state == FCI_DIST_JOB_DONE ||
                         view.state == FCI_DIST_JOB_FAILED ||
                         view.state == FCI_DIST_JOB_EXPIRED);
        if (terminal || wait_ms == 0U || ctx->notify_mu == NULL) {
            break;
        }
        if (ctx->opts->ctl != NULL && fci_dist_http_ctl_stopping(ctx->opts->ctl)) {
            break;
        }
        uint64_t now_ns = fci_now_ns();
        if (now_ns >= deadline_ns) {
            break;
        }
        uint64_t rem_ms = (deadline_ns - now_ns + 999999ULL) / 1000000ULL;
        if (rem_ms == 0ULL) break;
        if (rem_ms > (uint64_t)SVC_MAX_WAIT_MS) rem_ms = (uint64_t)SVC_MAX_WAIT_MS;

        fci_mutex_lock(ctx->notify_mu);
        if (ctx->done_seq == seq &&
            !(ctx->opts->ctl != NULL && fci_dist_http_ctl_stopping(ctx->opts->ctl))) {
            (void)fci_cond_timedwait(ctx->done_cv, ctx->notify_mu, (uint32_t)rem_ms);
        }
        fci_mutex_unlock(ctx->notify_mu);
    }

    JsonArena *ja = json_arena_create(NULL, 4096U);
    if (ja == NULL) {
        svc_error(resp, 500, "out of memory");
        return;
    }
    svc_json(resp, 200, ja, svc_job_json(ja, &view));
    json_arena_destroy(ja);
}

typedef struct {
    char  *data;
    size_t len;
    size_t cap;
    bool   oom;
} svc_strbuf_t;

#if defined(__GNUC__) || defined(__clang__)
static void svc_sb_printf(svc_strbuf_t *sb, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
#endif

static void svc_sb_printf(svc_strbuf_t *sb, const char *fmt, ...) {
    if (sb->oom) return;
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int need = vsnprintf(NULL, 0U, fmt, ap);
    va_end(ap);
    if (need < 0) {
        va_end(ap2);
        sb->oom = true;
        return;
    }
    size_t add = (size_t)need;
    if (sb->len + add + 1U > sb->cap) {
        size_t ncap = (sb->cap == 0U) ? 4096U : sb->cap;
        while (ncap < sb->len + add + 1U) {
            if (ncap > ((size_t)FCI_DIST_HTTP_RESP_CAP) / 2U) {
                ncap = sb->len + add + 1U;
                break;
            }
            ncap *= 2U;
        }
        if (ncap > (size_t)FCI_DIST_HTTP_RESP_CAP) {
            va_end(ap2);
            sb->oom = true;
            return;
        }
        char *nb = (char *)realloc(sb->data, ncap);
        if (nb == NULL) {
            va_end(ap2);
            sb->oom = true;
            return;
        }
        sb->data = nb;
        sb->cap  = ncap;
    }
    (void)vsnprintf(sb->data + sb->len, sb->cap - sb->len, fmt, ap2);
    va_end(ap2);
    sb->len += add;
}

static void svc_handle_stats(svc_ctx_t *ctx, fci_dist_http_resp_t *resp) {
    fci_dist_sched_stats_t st;
    fci_dist_quotas_t      qt;
    if (fci_dist_sched_stats(ctx->sched, &st) != FCI_DIST_OK ||
        fci_dist_sched_get_quotas(ctx->sched, &qt) != FCI_DIST_OK) {
        svc_error(resp, 500, "stats unavailable");
        return;
    }
    fci_dist_worker_stats_t *ws =
        (fci_dist_worker_stats_t *)calloc(FCI_DIST_MAX_WORKERS, sizeof(*ws));
    if (ws == NULL) {
        svc_error(resp, 500, "out of memory");
        return;
    }
    size_t wcount = 0U;
    (void)fci_dist_sched_worker_stats(ctx->sched, ws, FCI_DIST_MAX_WORKERS, &wcount);

    JsonArena *ja = json_arena_create(NULL, wcount * 512U + 8192U);
    if (ja == NULL) {
        free(ws);
        svc_error(resp, 500, "out of memory");
        return;
    }
    JsonValue *root = json_make_object(ja);
    JsonValue *jobs = json_make_object(ja);
    JsonValue *tot  = json_make_object(ja);
    JsonValue *qobj = json_make_object(ja);
    JsonValue *warr = json_make_array(ja);
    bool ok = (root != NULL && jobs != NULL && tot != NULL && qobj != NULL && warr != NULL) &&
              json_obj_setz(root, ja, "workers_active", json_make_int(ja, (int64_t)st.active_workers)) == JSON_OK &&
              json_obj_setz(root, ja, "slots_total", json_make_int(ja, (int64_t)st.total_slots)) == JSON_OK &&
              json_obj_setz(root, ja, "slots_used", json_make_int(ja, (int64_t)st.used_slots)) == JSON_OK &&
              json_obj_setz(jobs, ja, "pending", json_make_int(ja, (int64_t)st.jobs_pending)) == JSON_OK &&
              json_obj_setz(jobs, ja, "running", json_make_int(ja, (int64_t)st.jobs_running)) == JSON_OK &&
              json_obj_setz(jobs, ja, "done", json_make_int(ja, (int64_t)st.jobs_done)) == JSON_OK &&
              json_obj_setz(jobs, ja, "failed", json_make_int(ja, (int64_t)st.jobs_failed)) == JSON_OK &&
              json_obj_setz(jobs, ja, "expired", json_make_int(ja, (int64_t)st.jobs_expired)) == JSON_OK &&
              json_obj_setz(tot, ja, "submitted", json_make_int(ja, (int64_t)st.total_submitted)) == JSON_OK &&
              json_obj_setz(tot, ja, "dedup_hits", json_make_int(ja, (int64_t)st.total_dedup_hits)) == JSON_OK &&
              json_obj_setz(tot, ja, "dispatched", json_make_int(ja, (int64_t)st.total_dispatched)) == JSON_OK &&
              json_obj_setz(tot, ja, "completed", json_make_int(ja, (int64_t)st.total_completed)) == JSON_OK &&
              json_obj_setz(tot, ja, "failed", json_make_int(ja, (int64_t)st.total_failed)) == JSON_OK &&
              json_obj_setz(tot, ja, "expired", json_make_int(ja, (int64_t)st.total_expired)) == JSON_OK &&
              json_obj_setz(tot, ja, "quota_rejected", json_make_int(ja, (int64_t)st.total_quota_rejected)) == JSON_OK &&
              json_obj_setz(tot, ja, "queue_wait_ms", json_make_int(ja, (int64_t)st.total_queue_wait_ms)) == JSON_OK &&
              json_obj_setz(tot, ja, "exec_ms", json_make_int(ja, (int64_t)st.total_exec_ms)) == JSON_OK &&
              json_obj_setz(qobj, ja, "max_pending_jobs", json_make_int(ja, (int64_t)qt.max_pending_jobs)) == JSON_OK &&
              json_obj_setz(qobj, ja, "max_running_jobs", json_make_int(ja, (int64_t)qt.max_running_jobs)) == JSON_OK &&
              json_obj_setz(qobj, ja, "max_slots_per_worker", json_make_int(ja, (int64_t)qt.max_slots_per_worker)) == JSON_OK &&
              json_obj_setz(qobj, ja, "max_jobs_per_worker", json_make_int(ja, (int64_t)qt.max_jobs_per_worker)) == JSON_OK;

    for (size_t i = 0U; ok && i < wcount; ++i) {
        JsonValue *wo = json_make_object(ja);
        ok = (wo != NULL) &&
             json_obj_setz(wo, ja, "worker_id", json_make_stringz(ja, ws[i].worker_id)) == JSON_OK &&
             json_obj_setz(wo, ja, "os", json_make_stringz(ja, ws[i].caps.os)) == JSON_OK &&
             json_obj_setz(wo, ja, "arch", json_make_stringz(ja, ws[i].caps.arch)) == JSON_OK &&
             json_obj_setz(wo, ja, "compiler_id", json_make_stringz(ja, ws[i].caps.compiler_id)) == JSON_OK &&
             json_obj_setz(wo, ja, "slots", json_make_int(ja, (int64_t)ws[i].slots)) == JSON_OK &&
             json_obj_setz(wo, ja, "used", json_make_int(ja, (int64_t)ws[i].used)) == JSON_OK &&
             json_obj_setz(wo, ja, "jobs_dispatched", json_make_int(ja, (int64_t)ws[i].jobs_dispatched)) == JSON_OK &&
             json_obj_setz(wo, ja, "jobs_completed", json_make_int(ja, (int64_t)ws[i].jobs_completed)) == JSON_OK &&
             json_obj_setz(wo, ja, "jobs_failed", json_make_int(ja, (int64_t)ws[i].jobs_failed)) == JSON_OK &&
             json_obj_setz(wo, ja, "jobs_expired", json_make_int(ja, (int64_t)ws[i].jobs_expired)) == JSON_OK &&
             json_obj_setz(wo, ja, "total_exec_ms", json_make_int(ja, (int64_t)ws[i].total_exec_ms)) == JSON_OK &&
             json_arr_push(warr, ja, wo) == JSON_OK;
    }
    if (ok) {
        ok = json_obj_setz(root, ja, "jobs", jobs) == JSON_OK &&
             json_obj_setz(root, ja, "totals", tot) == JSON_OK &&
             json_obj_setz(root, ja, "quotas", qobj) == JSON_OK &&
             json_obj_setz(root, ja, "workers", warr) == JSON_OK;
    }
    free(ws);
    svc_json(resp, ok ? 200 : 500, ja, ok ? root : NULL);
    json_arena_destroy(ja);
}

static void svc_handle_metrics(svc_ctx_t *ctx, fci_dist_http_resp_t *resp) {
    fci_dist_sched_stats_t st;
    if (fci_dist_sched_stats(ctx->sched, &st) != FCI_DIST_OK) {
        svc_error(resp, 500, "metrics unavailable");
        return;
    }
    fci_dist_worker_stats_t *ws =
        (fci_dist_worker_stats_t *)calloc(FCI_DIST_MAX_WORKERS, sizeof(*ws));
    if (ws == NULL) {
        svc_error(resp, 500, "out of memory");
        return;
    }
    size_t wcount = 0U;
    (void)fci_dist_sched_worker_stats(ctx->sched, ws, FCI_DIST_MAX_WORKERS, &wcount);

    svc_strbuf_t sb;
    memset(&sb, 0, sizeof(sb));
    svc_sb_printf(&sb,
                  "# HELP fastci_dist_workers_active Active registered workers.\n"
                  "# TYPE fastci_dist_workers_active gauge\n"
                  "fastci_dist_workers_active %u\n"
                  "# HELP fastci_dist_slots_total Total advertised worker slots.\n"
                  "# TYPE fastci_dist_slots_total gauge\n"
                  "fastci_dist_slots_total %u\n"
                  "# HELP fastci_dist_slots_used Busy worker slots.\n"
                  "# TYPE fastci_dist_slots_used gauge\n"
                  "fastci_dist_slots_used %u\n"
                  "# HELP fastci_dist_jobs Current jobs by state.\n"
                  "# TYPE fastci_dist_jobs gauge\n"
                  "fastci_dist_jobs{state=\"pending\"} %u\n"
                  "fastci_dist_jobs{state=\"running\"} %u\n"
                  "fastci_dist_jobs{state=\"done\"} %u\n"
                  "fastci_dist_jobs{state=\"failed\"} %u\n"
                  "fastci_dist_jobs{state=\"expired\"} %u\n"
                  "# TYPE fastci_dist_jobs_submitted_total counter\n"
                  "fastci_dist_jobs_submitted_total %llu\n"
                  "# TYPE fastci_dist_jobs_dedup_hits_total counter\n"
                  "fastci_dist_jobs_dedup_hits_total %llu\n"
                  "# TYPE fastci_dist_jobs_dispatched_total counter\n"
                  "fastci_dist_jobs_dispatched_total %llu\n"
                  "# TYPE fastci_dist_jobs_completed_total counter\n"
                  "fastci_dist_jobs_completed_total %llu\n"
                  "# TYPE fastci_dist_jobs_failed_total counter\n"
                  "fastci_dist_jobs_failed_total %llu\n"
                  "# TYPE fastci_dist_jobs_expired_total counter\n"
                  "fastci_dist_jobs_expired_total %llu\n"
                  "# TYPE fastci_dist_jobs_quota_rejected_total counter\n"
                  "fastci_dist_jobs_quota_rejected_total %llu\n"
                  "# TYPE fastci_dist_queue_wait_ms_total counter\n"
                  "fastci_dist_queue_wait_ms_total %llu\n"
                  "# TYPE fastci_dist_exec_ms_total counter\n"
                  "fastci_dist_exec_ms_total %llu\n",
                  st.active_workers, st.total_slots, st.used_slots,
                  st.jobs_pending, st.jobs_running, st.jobs_done,
                  st.jobs_failed, st.jobs_expired,
                  (unsigned long long)st.total_submitted,
                  (unsigned long long)st.total_dedup_hits,
                  (unsigned long long)st.total_dispatched,
                  (unsigned long long)st.total_completed,
                  (unsigned long long)st.total_failed,
                  (unsigned long long)st.total_expired,
                  (unsigned long long)st.total_quota_rejected,
                  (unsigned long long)st.total_queue_wait_ms,
                  (unsigned long long)st.total_exec_ms);

    if (wcount > 0U) {
        svc_sb_printf(&sb, "# TYPE fastci_dist_worker_slots gauge\n");
        for (size_t i = 0U; i < wcount; ++i) {
            svc_sb_printf(&sb,
                          "fastci_dist_worker_slots{worker_id=\"%s\",os=\"%s\",arch=\"%s\"} %u\n",
                          ws[i].worker_id, ws[i].caps.os, ws[i].caps.arch, ws[i].slots);
        }
        svc_sb_printf(&sb, "# TYPE fastci_dist_worker_used_slots gauge\n");
        for (size_t i = 0U; i < wcount; ++i) {
            svc_sb_printf(&sb,
                          "fastci_dist_worker_used_slots{worker_id=\"%s\"} %u\n",
                          ws[i].worker_id, ws[i].used);
        }
        svc_sb_printf(&sb, "# TYPE fastci_dist_worker_jobs_completed_total counter\n");
        for (size_t i = 0U; i < wcount; ++i) {
            svc_sb_printf(&sb,
                          "fastci_dist_worker_jobs_completed_total{worker_id=\"%s\"} %llu\n",
                          ws[i].worker_id, (unsigned long long)ws[i].jobs_completed);
        }
        svc_sb_printf(&sb, "# TYPE fastci_dist_worker_jobs_failed_total counter\n");
        for (size_t i = 0U; i < wcount; ++i) {
            svc_sb_printf(&sb,
                          "fastci_dist_worker_jobs_failed_total{worker_id=\"%s\"} %llu\n",
                          ws[i].worker_id, (unsigned long long)ws[i].jobs_failed);
        }
    }
    free(ws);

    if (sb.oom || sb.data == NULL) {
        free(sb.data);
        svc_error(resp, 500, "out of memory");
        return;
    }
    resp->status       = 200;
    resp->content_type = "text/plain; version=0.0.4; charset=utf-8";
    resp->body         = sb.data;
    resp->body_len     = sb.len;
}

static void svc_method_not_allowed(fci_dist_http_resp_t *resp, const char *allow) {
    resp->status = 405;
    resp->allow  = allow;
}

static void svc_handler(const fci_dist_http_req_t *req, fci_dist_http_resp_t *resp,
                        void *user) {
    svc_ctx_t *ctx = (svc_ctx_t *)user;
    if (req == NULL || ctx == NULL) {
        resp->status = 500;
        return;
    }

    if (strcmp(req->path, "/healthz") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            svc_method_not_allowed(resp, "GET");
            return;
        }
        JsonArena *ja = json_arena_create(NULL, 1024U);
        if (ja == NULL) {
            resp->status = 500;
            return;
        }
        JsonValue *root = json_make_object(ja);
        if (root != NULL) {
            (void)json_obj_setz(root, ja, "ok", json_make_bool(ja, true));
            (void)json_obj_setz(root, ja, "service",
                                json_make_stringz(ja, "fastci-dist"));
            (void)json_obj_setz(root, ja, "workers",
                                json_make_int(ja, (int64_t)fci_dist_sched_worker_count(
                                                       ctx->sched)));
        }
        svc_json(resp, 200, ja, root);
        json_arena_destroy(ja);
        return;
    }

    if (!svc_auth(ctx, req)) {
        svc_error(resp, 401, "unauthorized");
        return;
    }

    if (strcmp(req->path, "/dist/register") == 0) {
        if (strcmp(req->method, "POST") != 0) {
            svc_method_not_allowed(resp, "POST");
            return;
        }
        svc_handle_register(ctx, req, resp);
        return;
    }
    if (strcmp(req->path, "/dist/jobs") == 0) {
        if (strcmp(req->method, "POST") != 0) {
            svc_method_not_allowed(resp, "POST");
            return;
        }
        svc_handle_submit(ctx, req, resp);
        return;
    }
    if (strcmp(req->path, "/dist/jobs/next") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            svc_method_not_allowed(resp, "GET");
            return;
        }
        svc_handle_next(ctx, req, resp);
        return;
    }
    if (strcmp(req->path, "/dist/heartbeat") == 0) {
        if (strcmp(req->method, "POST") != 0) {
            svc_method_not_allowed(resp, "POST");
            return;
        }
        svc_handle_heartbeat(ctx, req, resp);
        return;
    }
    if (strcmp(req->path, "/dist/stats") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            svc_method_not_allowed(resp, "GET");
            return;
        }
        svc_handle_stats(ctx, resp);
        return;
    }
    if (strcmp(req->path, "/dist/metrics") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            svc_method_not_allowed(resp, "GET");
            return;
        }
        svc_handle_metrics(ctx, resp);
        return;
    }
    if (strncmp(req->path, "/dist/jobs/", 11U) == 0) {
        const char *rest = req->path + 11U;
        uint64_t id = 0U;
        size_t used = 0U;
        if (!svc_parse_job_id(rest, &id, &used)) {
            svc_error(resp, 404, "job not found");
            return;
        }
        const char *tail = rest + used;
        if (tail[0] == '\0') {
            if (strcmp(req->method, "GET") != 0) {
                svc_method_not_allowed(resp, "GET");
                return;
            }
            svc_handle_get(ctx, req, id, resp);
            return;
        }
        if (strcmp(tail, "/result") == 0) {
            if (strcmp(req->method, "POST") != 0) {
                svc_method_not_allowed(resp, "POST");
                return;
            }
            svc_handle_result(ctx, req, id, resp);
            return;
        }
        svc_error(resp, 404, "not found");
        return;
    }
    svc_error(resp, 404, "not found");
}

static void svc_reaper_main(void *arg) {
    svc_ctx_t *ctx = (svc_ctx_t *)arg;
    uint32_t interval = (ctx->opts->reaper_interval_ms == 0U)
                            ? SVC_DEFAULT_REAPER
                            : ctx->opts->reaper_interval_ms;
    uint32_t save_iv  = (ctx->opts->save_interval_ms == 0U)
                            ? SVC_DEFAULT_SAVE
                            : ctx->opts->save_interval_ms;
    bool has_state = (ctx->opts->state_file != NULL && ctx->opts->state_file[0] != '\0');
    uint64_t last_saved_ver = fci_dist_sched_state_version(ctx->sched);
    int64_t  last_save_ms   = svc_now_ms();

    for (;;) {
        if (ctx->opts->ctl != NULL && fci_dist_http_ctl_stopping(ctx->opts->ctl)) {
            svc_notify_work(ctx);
            svc_notify_done(ctx);
            break;
        }
        uint32_t rem = interval;
        while (rem > 0U) {
            if (ctx->opts->ctl != NULL && fci_dist_http_ctl_stopping(ctx->opts->ctl)) {
                svc_notify_work(ctx);
                svc_notify_done(ctx);
                return;
            }
            uint32_t step = (rem > 25U) ? 25U : rem;
            fci_sleep_ms(step);
            rem -= step;
        }
        if (ctx->opts->ctl != NULL && fci_dist_http_ctl_stopping(ctx->opts->ctl)) {
            svc_notify_work(ctx);
            svc_notify_done(ctx);
            break;
        }
        int64_t  now         = svc_now_ms();
        uint32_t jobs_exp    = 0U;
        uint32_t workers_exp = 0U;
        (void)fci_dist_sched_reap(ctx->sched, now, &jobs_exp, &workers_exp);
        if (jobs_exp > 0U || workers_exp > 0U) {
            svc_notify_work(ctx);
            svc_notify_done(ctx);
        }
        if (has_state && now >= last_save_ms &&
            (uint64_t)(now - last_save_ms) >= (uint64_t)save_iv) {
            uint64_t cur_ver = fci_dist_sched_state_version(ctx->sched);
            if (cur_ver != last_saved_ver) {
                if (fci_dist_sched_save(ctx->sched, ctx->opts->state_file, now, NULL) == FCI_OK) {
                    last_saved_ver = cur_ver;
                }
                last_save_ms = now;
            }
        }
    }
}

fci_status_t fci_dist_service_serve(const fci_dist_service_opts_t *opts,
                                    fci_err_t *err) {
    if (opts == NULL || opts->bearer_token == NULL || opts->bearer_token[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "dist service: bearer token required");
    }
    size_t token_len = strlen(opts->bearer_token);
    if (token_len + 7U >= (size_t)FCI_DIST_HTTP_AUTH_CAP) {
        return fci_err_set(err, FCI_ERR_LIMIT, "dist service: token too long");
    }
    for (const char *p = opts->bearer_token; *p != '\0'; ++p) {
        unsigned char ch = (unsigned char)*p;
        if (ch < 0x21U || ch > 0x7EU) {
            return fci_err_set(err, FCI_ERR_INVAL, "dist service: invalid token byte");
        }
    }

    svc_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.opts = opts;
    (void)snprintf(ctx.token, sizeof(ctx.token), "%s", opts->bearer_token);

    fci_status_t st = fci_dist_sched_create(opts->max_jobs, opts->max_workers,
                                            opts->job_ttl_ms, opts->worker_ttl_ms,
                                            &ctx.sched, err);
    if (st != FCI_OK) return st;

    fci_dist_quotas_t quotas;
    memset(&quotas, 0, sizeof(quotas));
    quotas.max_pending_jobs     = opts->max_pending_jobs;
    quotas.max_running_jobs     = opts->max_running_jobs;
    quotas.max_slots_per_worker = opts->max_slots_per_worker;
    quotas.max_jobs_per_worker  = opts->max_jobs_per_worker;
    (void)fci_dist_sched_set_quotas(ctx.sched, &quotas);

    if (opts->state_file != NULL && opts->state_file[0] != '\0' &&
        fci_file_exists(opts->state_file)) {
        st = fci_dist_sched_load(ctx.sched, opts->state_file, svc_now_ms(), err);
        if (st != FCI_OK) {
            fci_dist_sched_destroy(ctx.sched);
            return st;
        }
    }

    /* Seed the id high-water mark from wall-clock time + randomness so a
     * restarted service never immediately hands out ids from a previous run
     * (even when no state file survived). IDs stay positive int64 values. */
    uint8_t rnd[8];
    fci_random_bytes(rnd, sizeof(rnd));
    uint64_t r = 0U;
    for (size_t ri = 0U; ri < sizeof(rnd); ++ri) {
        r = (r << 8) | (uint64_t)rnd[ri];
    }
    uint64_t id_seed = ((uint64_t)fci_wall_time_ms() << 19) ^ (r & ((1ULL << 19) - 1ULL));
    id_seed &= 0x7FFFFFFFFFFFFFFFULL;
    if (id_seed < 1024U) id_seed = 1024U;
    fci_dist_sched_seed_ids(ctx.sched, id_seed);

    fci_dist_http_ctl_t *owned_ctl = NULL;
    fci_dist_http_ctl_t *ctl = opts->ctl;
    if (ctl == NULL) {
        owned_ctl = fci_dist_http_ctl_create();
        if (owned_ctl == NULL) {
            fci_dist_sched_destroy(ctx.sched);
            return fci_err_set(err, FCI_ERR_NOMEM, "dist service: OOM control block");
        }
        ctl = owned_ctl;
    }

    fci_dist_service_opts_t effective = *opts;
    effective.ctl = ctl;
    ctx.opts      = &effective;

    ctx.notify_mu = fci_mutex_create();
    ctx.work_cv   = fci_cond_create();
    ctx.done_cv   = fci_cond_create();
    if (ctx.notify_mu == NULL || ctx.work_cv == NULL || ctx.done_cv == NULL) {
        fci_cond_destroy(ctx.done_cv);
        fci_cond_destroy(ctx.work_cv);
        fci_mutex_destroy(ctx.notify_mu);
        fci_dist_sched_destroy(ctx.sched);
        if (owned_ctl != NULL) fci_dist_http_ctl_destroy(owned_ctl);
        return fci_err_set(err, FCI_ERR_NOMEM, "dist service: OOM notifier");
    }

    fci_thread_t *reaper = fci_thread_create(svc_reaper_main, &ctx);
    if (reaper == NULL) {
        fci_cond_destroy(ctx.done_cv);
        fci_cond_destroy(ctx.work_cv);
        fci_mutex_destroy(ctx.notify_mu);
        fci_dist_sched_destroy(ctx.sched);
        if (owned_ctl != NULL) fci_dist_http_ctl_destroy(owned_ctl);
        return fci_err_set(err, FCI_ERR_SPAWN, "dist service: cannot start reaper");
    }

    fci_dist_http_opts_t hopts;
    memset(&hopts, 0, sizeof(hopts));
    hopts.bind_host      = opts->bind_host;
    hopts.port           = opts->port;
    hopts.max_body_bytes = (size_t)SVC_MAX_BODY_BYTES;
    hopts.workers        = SVC_HTTP_WORKERS;
    hopts.ctl            = ctl;
    hopts.quiet          = opts->quiet;

    st = fci_dist_http_serve(&hopts, svc_handler, &ctx, err);

    fci_dist_http_ctl_stop(ctl);
    svc_notify_work(&ctx);
    svc_notify_done(&ctx);
    fci_thread_join(reaper);
    fci_cond_destroy(ctx.done_cv);
    fci_cond_destroy(ctx.work_cv);
    fci_mutex_destroy(ctx.notify_mu);
    if (opts->state_file != NULL && opts->state_file[0] != '\0') {
        (void)fci_dist_sched_save(ctx.sched, opts->state_file, svc_now_ms(), NULL);
    }
    fci_dist_sched_destroy(ctx.sched);
    if (owned_ctl != NULL) fci_dist_http_ctl_destroy(owned_ctl);
    return st;
}
