/* FastCi - Distributed compilation scheduler HTTP service.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/dist_service.h"
#include "fastci/dist_sched.h"
#include "fastci/os.h"

#include "json_pal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SVC_MAX_BODY_BYTES = 256U * 1024U,
    SVC_MAX_SLOTS      = 64U,
    SVC_MAX_REASON     = 128U,
    SVC_DEFAULT_REAPER = 250U
};

typedef struct {
    const fci_dist_service_opts_t *opts;
    fci_dist_sched_t              *sched;
    char                           token[FCI_DIST_HTTP_AUTH_CAP];
} svc_ctx_t;

static int64_t svc_now_ms(void) {
    return (int64_t)(fci_now_ns() / 1000000ULL);
}

static bool svc_is_hex64(const char *s) {
    if (s == NULL || strlen(s) != 64U) return false;
    for (size_t i = 0U; i < 64U; ++i) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

static bool svc_ct_eq(const char *a, const char *b) {
    size_t la = strlen(a);
    size_t lb = strlen(b);
    size_t n  = (la > lb) ? la : lb;
    size_t d  = la ^ lb;
    for (size_t i = 0U; i < n; ++i) {
        unsigned char ca = (i < la) ? (unsigned char)a[i] : 0U;
        unsigned char cb = (i < lb) ? (unsigned char)b[i] : 0U;
        d |= (size_t)(ca ^ cb);
    }
    return d == 0U;
}

static bool svc_auth(const svc_ctx_t *ctx, const fci_dist_http_req_t *req) {
    if (ctx->token[0] == '\0') return false;
    char expected[FCI_DIST_HTTP_AUTH_CAP + 8U];
    int  n = snprintf(expected, sizeof(expected), "Bearer %s", ctx->token);
    if (n <= 0 || (size_t)n >= sizeof(expected)) return false;
    return svc_ct_eq(req->authorization, expected);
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

static bool svc_caps_from_json(const JsonValue *root, fci_dist_caps_t *caps) {
    memset(caps, 0, sizeof(*caps));
    if (!svc_get_str(root, "os", caps->os, sizeof(caps->os), false)) return false;
    if (!svc_get_str(root, "arch", caps->arch, sizeof(caps->arch), false)) return false;
    if (!svc_get_str(root, "compiler_id", caps->compiler_id,
                     sizeof(caps->compiler_id), false)) {
        return false;
    }
    return svc_platform_ok(caps->os) && svc_platform_ok(caps->arch) &&
           svc_is_hex64(caps->compiler_id);
}

static bool svc_query_worker_id(const char *query, char out[FCI_DIST_WORKER_ID_CAP]) {
    static const char prefix[] = "worker_id=";
    if (query == NULL || strncmp(query, prefix, sizeof(prefix) - 1U) != 0) return false;
    const char *value = query + sizeof(prefix) - 1U;
    if (value[0] == '\0' || strchr(value, '&') != NULL || strchr(value, '%') != NULL) {
        return false;
    }
    if (strlen(value) >= (size_t)FCI_DIST_WORKER_ID_CAP) return false;
    (void)snprintf(out, FCI_DIST_WORKER_ID_CAP, "%s", value);
    return svc_worker_id_ok(out);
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
    if (json_obj_setz(root, ja, "id", json_make_int(ja, (int64_t)view->id)) != JSON_OK ||
        json_obj_setz(root, ja, "state",
                      json_make_stringz(ja, svc_state_name(view->state))) != JSON_OK ||
        json_obj_setz(root, ja, "request_key",
                      json_make_stringz(ja, view->request_key)) != JSON_OK ||
        json_obj_setz(root, ja, "input_key",
                      json_make_stringz(ja, view->input_key)) != JSON_OK ||
        json_obj_setz(root, ja, "object_key",
                      json_make_stringz(ja, view->object_key)) != JSON_OK ||
        json_obj_setz(root, ja, "lang",
                      json_make_stringz(ja, view->lang)) != JSON_OK) {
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
    char os[FCI_DIST_PLATFORM_CAP];
    char arch[FCI_DIST_PLATFORM_CAP];
    char compiler_id[FCI_DIST_COMPILER_ID_CAP];
    int64_t slots = 0;
    bool ok = svc_get_str(root, "worker_id", worker_id, sizeof(worker_id), false) &&
              svc_get_str(root, "os", os, sizeof(os), false) &&
              svc_get_str(root, "arch", arch, sizeof(arch), false) &&
              svc_get_str(root, "compiler_id", compiler_id, sizeof(compiler_id), false) &&
              svc_get_i64(root, "slots", &slots);
    if (!ok || !svc_worker_id_ok(worker_id) || !svc_is_hex64(compiler_id) ||
        !svc_platform_ok(os) || !svc_platform_ok(arch) ||
        slots < 1 || slots > (int64_t)SVC_MAX_SLOTS) {
        json_arena_destroy(ja);
        svc_error(resp, 400, "invalid register fields");
        return;
    }
    fci_dist_caps_t caps;
    memset(&caps, 0, sizeof(caps));
    (void)snprintf(caps.os, sizeof(caps.os), "%s", os);
    (void)snprintf(caps.arch, sizeof(caps.arch), "%s", arch);
    (void)snprintf(caps.compiler_id, sizeof(caps.compiler_id), "%s", compiler_id);

    fci_dist_rc_t rc = fci_dist_sched_register_worker(ctx->sched, worker_id, &caps,
                                                      (uint32_t)slots, svc_now_ms());
    json_arena_destroy(ja);
    switch (rc) {
        case FCI_DIST_OK:        svc_ok(resp); break;
        case FCI_DIST_INVAL:     svc_error(resp, 400, "invalid worker capability"); break;
        case FCI_DIST_BAD_STATE: svc_error(resp, 409, "worker state conflict"); break;
        case FCI_DIST_QUEUE_FULL: svc_error(resp, 429, "worker table full"); break;
        default:                 svc_error(resp, 500, "worker registration failed"); break;
    }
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
    const char *args[FCI_DIST_MAX_ARGS];
    size_t argc = 0U;
    int64_t timeout_ms = 0;
    fci_dist_caps_t caps;
    bool ok = svc_get_str(root, "request_key", request_key, sizeof(request_key), false) &&
              svc_get_str(root, "input_key", input_key, sizeof(input_key), false) &&
              svc_get_str(root, "lang", lang, sizeof(lang), false) &&
              svc_get_i64(root, "timeout_ms", &timeout_ms) &&
              svc_caps_from_json(root, &caps) &&
              svc_get_args(root, arg_storage, args, &argc);
    if (!ok || !svc_is_hex64(request_key) || !svc_is_hex64(input_key) ||
        (strcmp(lang, "c") != 0 && strcmp(lang, "c++") != 0) ||
        timeout_ms < 1 || timeout_ms > (int64_t)FCI_DIST_MAX_JOB_TTL_MS) {
        free(arg_storage);
        json_arena_destroy(ja);
        svc_error(resp, 400, "invalid job fields");
        return;
    }

    /* The scheduler never trusts a client-supplied idempotency key: recompute
     * it so args/capability/input cannot disagree with the key. */
    char computed[FCI_DIST_KEY_CAP];
    fci_dist_request_key(&caps, lang, input_key, args, argc, computed);
    if (computed[0] == '\0' || !svc_ct_eq(computed, request_key)) {
        free(arg_storage);
        json_arena_destroy(ja);
        svc_error(resp, 400, "request key mismatch");
        return;
    }

    uint64_t job_id = 0U;
    fci_dist_rc_t rc = fci_dist_sched_submit_ex(ctx->sched, &caps, lang, request_key,
                                                input_key, args, argc,
                                                (uint32_t)timeout_ms,
                                                svc_now_ms(), &job_id);
    free(arg_storage);
    if (rc == FCI_DIST_OK) {
        JsonValue *out = json_make_object(ja);
        if (out != NULL &&
            json_obj_setz(out, ja, "job_id", json_make_int(ja, (int64_t)job_id)) != JSON_OK) {
            out = NULL;
        }
        svc_json(resp, 200, ja, out);
    } else if (rc == FCI_DIST_QUEUE_FULL) {
        svc_error(resp, 429, "job queue full");
    } else {
        svc_error(resp, 400, "job submission rejected");
    }
    json_arena_destroy(ja);
}

static void svc_handle_next(svc_ctx_t *ctx, const fci_dist_http_req_t *req,
                            fci_dist_http_resp_t *resp) {
    char worker_id[FCI_DIST_WORKER_ID_CAP];
    if (!svc_query_worker_id(req->query, worker_id)) {
        svc_error(resp, 400, "invalid worker_id query");
        return;
    }
    fci_dist_job_view_t view;
    fci_dist_rc_t rc = fci_dist_sched_next_job(ctx->sched, worker_id,
                                               svc_now_ms(), &view);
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
        rc = fci_dist_sched_fail(ctx->sched, worker_id, job_id, reason,
                                 svc_now_ms());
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
            rc = fci_dist_sched_fail(ctx->sched, worker_id, job_id, msg,
                                     svc_now_ms());
        } else {
            char object_key[FCI_DIST_KEY_CAP];
            if (!svc_get_str(root, "object_key", object_key, sizeof(object_key), false) ||
                !svc_is_hex64(object_key)) {
                json_arena_destroy(ja);
                svc_error(resp, 400, "invalid result fields");
                return;
            }
            rc = fci_dist_sched_complete(ctx->sched, worker_id, job_id, object_key,
                                         0, svc_now_ms());
        }
    }
    json_arena_destroy(ja);

    if (rc == FCI_DIST_OK) {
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

static void svc_handle_get(svc_ctx_t *ctx, uint64_t job_id,
                           fci_dist_http_resp_t *resp) {
    fci_dist_job_view_t view;
    fci_dist_rc_t rc = fci_dist_sched_get(ctx->sched, job_id, svc_now_ms(), &view);
    if (rc != FCI_DIST_OK) {
        svc_error(resp, 404, "job not found");
        return;
    }
    JsonArena *ja = json_arena_create(NULL, 4096U);
    if (ja == NULL) {
        svc_error(resp, 500, "out of memory");
        return;
    }
    svc_json(resp, 200, ja, svc_job_json(ja, &view));
    json_arena_destroy(ja);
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
            svc_handle_get(ctx, id, resp);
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
    for (;;) {
        if (ctx->opts->ctl != NULL && fci_dist_http_ctl_stopping(ctx->opts->ctl)) break;
        uint32_t rem = interval;
        while (rem > 0U) {
            if (ctx->opts->ctl != NULL && fci_dist_http_ctl_stopping(ctx->opts->ctl)) {
                return;
            }
            uint32_t step = (rem > 25U) ? 25U : rem;
            fci_sleep_ms(step);
            rem -= step;
        }
        if (ctx->opts->ctl != NULL && fci_dist_http_ctl_stopping(ctx->opts->ctl)) break;
        (void)fci_dist_sched_reap(ctx->sched, svc_now_ms(), NULL, NULL);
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

    fci_thread_t *reaper = fci_thread_create(svc_reaper_main, &ctx);
    if (reaper == NULL) {
        fci_dist_sched_destroy(ctx.sched);
        if (owned_ctl != NULL) fci_dist_http_ctl_destroy(owned_ctl);
        return fci_err_set(err, FCI_ERR_SPAWN, "dist service: cannot start reaper");
    }

    fci_dist_http_opts_t hopts;
    memset(&hopts, 0, sizeof(hopts));
    hopts.bind_host      = opts->bind_host;
    hopts.port           = opts->port;
    hopts.max_body_bytes = (size_t)SVC_MAX_BODY_BYTES;
    hopts.workers        = 8U;
    hopts.ctl            = ctl;
    hopts.quiet          = opts->quiet;

    st = fci_dist_http_serve(&hopts, svc_handler, &ctx, err);

    fci_dist_http_ctl_stop(ctl);
    fci_thread_join(reaper);
    fci_dist_sched_destroy(ctx.sched);
    if (owned_ctl != NULL) fci_dist_http_ctl_destroy(owned_ctl);
    return st;
}
