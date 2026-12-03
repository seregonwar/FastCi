/* FastCi - Distributed compilation scheduler core.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/dist_sched.h"
#include "fastci/hash.h"
#include "fastci/os.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static bool dist_is_hex64(const char *s);
static bool dist_caps_valid(const fci_dist_caps_t *c);

void fci_dist_request_key(const fci_dist_caps_t *caps, const char *lang,
                          const char *input_key, const char *const *args,
                          size_t argc, char out[FCI_DIST_KEY_CAP]) {
    if (out == NULL) return;
    out[0] = '\0';
    if (caps == NULL || lang == NULL || input_key == NULL ||
        !dist_caps_valid(caps) || !dist_is_hex64(input_key) ||
        (strcmp(lang, "c") != 0 && strcmp(lang, "c++") != 0) ||
        argc > (size_t)FCI_DIST_MAX_ARGS ||
        (argc > 0U && args == NULL)) {
        return;
    }
    fci_blake3_t h;
    fci_blake3_init(&h);
    const char *tag = "fastci-dist-request-v2";
    fci_blake3_update(&h, tag, strlen(tag));
    const char *parts[5] = {caps->os, caps->arch, caps->compiler_id, lang, input_key};
    for (size_t i = 0U; i < 5U; ++i) {
        uint64_t len = (uint64_t)strlen(parts[i]);
        uint8_t  le[8];
        fci_store_le64(le, len);
        fci_blake3_update(&h, le, 8U);
        fci_blake3_update(&h, parts[i], (size_t)len);
    }
    uint64_t nargs = (uint64_t)argc;
    uint8_t  le[8];
    fci_store_le64(le, nargs);
    fci_blake3_update(&h, le, 8U);
    for (size_t i = 0U; i < argc; ++i) {
        const char *a = args[i] != NULL ? args[i] : "";
        uint64_t len = (uint64_t)strlen(a);
        fci_store_le64(le, len);
        fci_blake3_update(&h, le, 8U);
        fci_blake3_update(&h, a, (size_t)len);
    }
    fci_digest_t dig;
    fci_blake3_final(&h, &dig);
    fci_digest_to_hex(&dig, out);
}

typedef struct {
    char     id[FCI_DIST_WORKER_ID_CAP];
    fci_dist_caps_t caps;
    uint32_t slots;
    uint32_t used;
    int64_t  last_seen_ms;
    bool     active;
} dist_worker_t;

typedef struct {
    bool                used;
    uint64_t            id;
    fci_dist_caps_t     caps;
    char                request_key[FCI_DIST_KEY_CAP];
    char                input_key[FCI_DIST_KEY_CAP];
    char                object_key[FCI_DIST_KEY_CAP];
    char                lang[FCI_DIST_LANG_CAP];
    char               *args; /* packed NUL-separated argv, owned */
    uint32_t            args_len;
    fci_dist_job_state_t state;
    int                 exit_code;
    char                error[FCI_DIST_ERROR_CAP];
    uint32_t            timeout_ms;
    uint32_t            worker_idx;
    bool                has_worker;
    int64_t             submitted_ms;
    int64_t             deadline_ms;
    int64_t             finished_ms;
    bool                has_finished;
} dist_job_t;

struct fci_dist_sched {
    fci_mutex_t *mu;
    uint32_t     max_jobs;
    uint32_t     max_workers;
    uint64_t     job_ttl_ms;
    uint64_t     worker_ttl_ms;
    uint32_t     job_count;
    uint32_t     worker_count;
    uint64_t     next_job_id;
    dist_worker_t *workers;
    dist_job_t    *jobs;
};

static bool dist_is_hex64(const char *s) {
    if (s == NULL) return false;
    if (strlen(s) != 64U) return false;
    for (size_t i = 0U; i < 64U; ++i) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

static bool dist_str_ok(const char *s, size_t cap) {
    if (s == NULL || s[0] == '\0') return false;
    size_t n = strlen(s);
    return n > 0U && n < cap;
}

static bool dist_caps_valid(const fci_dist_caps_t *c) {
    return c != NULL && dist_str_ok(c->os, sizeof(c->os)) &&
           dist_str_ok(c->arch, sizeof(c->arch)) &&
           dist_is_hex64(c->compiler_id);
}

static bool dist_caps_equal(const fci_dist_caps_t *a, const fci_dist_caps_t *b) {
    return strcmp(a->os, b->os) == 0 && strcmp(a->arch, b->arch) == 0 &&
           strcmp(a->compiler_id, b->compiler_id) == 0;
}

static void dist_copy_caps(fci_dist_caps_t *dst, const fci_dist_caps_t *src) {
    memset(dst, 0, sizeof(*dst));
    (void)snprintf(dst->os, sizeof(dst->os), "%s", src->os);
    (void)snprintf(dst->arch, sizeof(dst->arch), "%s", src->arch);
    (void)snprintf(dst->compiler_id, sizeof(dst->compiler_id), "%s", src->compiler_id);
}

static bool dist_lang_ok(const char *lang) {
    return lang != NULL && (strcmp(lang, "c") == 0 || strcmp(lang, "c++") == 0);
}

static bool dist_pack_args(const char *const *args, size_t argc, char **out,
                           uint32_t *out_len) {
    if (out == NULL || out_len == NULL) return false;
    *out     = NULL;
    *out_len = 0U;
    if (argc == 0U) return true;
    if (args == NULL || argc > (size_t)FCI_DIST_MAX_ARGS) return false;
    size_t total = 0U;
    for (size_t i = 0U; i < argc; ++i) {
        const char *a = args[i];
        if (a == NULL || a[0] == '\0') return false;
        size_t n = strlen(a);
        if (n >= (size_t)FCI_DIST_ARG_CAP) return false;
        if (total > (size_t)FCI_DIST_ARGS_BYTES - (n + 1U)) return false;
        total += n + 1U;
    }
    char *packed = (char *)malloc(total);
    if (packed == NULL) return false;
    size_t pos = 0U;
    for (size_t i = 0U; i < argc; ++i) {
        size_t n = strlen(args[i]);
        memcpy(packed + pos, args[i], n + 1U);
        pos += n + 1U;
    }
    *out     = packed;
    *out_len = (uint32_t)total;
    return true;
}

static void dist_free_job_args(dist_job_t *j) {
    free(j->args);
    j->args     = NULL;
    j->args_len = 0U;
}

static bool dist_args_equal(const dist_job_t *j, uint32_t packed_len,
                            const char *packed) {
    if (j->args_len != packed_len) return false;
    if (packed_len == 0U) return true;
    if (j->args == NULL || packed == NULL) return false;
    return memcmp(j->args, packed, packed_len) == 0;
}

static int dist_find_worker(const fci_dist_sched_t *s, const char *id) {
    if (id == NULL) return -1;
    for (uint32_t i = 0U; i < s->max_workers; ++i) {
        if (s->workers[i].active && strcmp(s->workers[i].id, id) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static int dist_find_job(const fci_dist_sched_t *s, uint64_t id) {
    for (uint32_t i = 0U; i < s->max_jobs; ++i) {
        if (s->jobs[i].used && s->jobs[i].id == id) return (int)i;
    }
    return -1;
}

static bool dist_job_is_terminal(const dist_job_t *j) {
    return j->state == FCI_DIST_JOB_DONE ||
           j->state == FCI_DIST_JOB_FAILED ||
           j->state == FCI_DIST_JOB_EXPIRED;
}

static int dist_free_job_slot(const fci_dist_sched_t *s) {
    for (uint32_t i = 0U; i < s->max_jobs; ++i) {
        if (!s->jobs[i].used) return (int)i;
    }
    /* All slots are occupied: reclaim the oldest terminal job so the
     * scheduler never permanently stalls with FCI_DIST_QUEUE_FULL once
     * max_jobs jobs have finished within job_ttl_ms. */
    int      evict_idx = -1;
    int64_t  oldest_ts = 0;
    uint64_t oldest_id = 0U;
    for (uint32_t i = 0U; i < s->max_jobs; ++i) {
        const dist_job_t *j = &s->jobs[i];
        if (!j->used || !dist_job_is_terminal(j)) continue;
        int64_t ts = j->has_finished ? j->finished_ms : j->submitted_ms;
        if (evict_idx < 0 || ts < oldest_ts ||
            (ts == oldest_ts && j->id < oldest_id)) {
            evict_idx = (int)i;
            oldest_ts = ts;
            oldest_id = j->id;
        }
    }
    return evict_idx;
}

static void dist_fill_view(const dist_job_t *j, fci_dist_job_view_t *out) {
    memset(out, 0, sizeof(*out));
    out->id           = j->id;
    out->state        = j->state;
    out->exit_code    = j->exit_code;
    out->timeout_ms   = j->timeout_ms;
    out->submitted_ms = j->submitted_ms;
    out->deadline_ms  = j->deadline_ms;
    (void)snprintf(out->request_key, sizeof(out->request_key), "%s", j->request_key);
    (void)snprintf(out->input_key, sizeof(out->input_key), "%s", j->input_key);
    (void)snprintf(out->object_key, sizeof(out->object_key), "%s", j->object_key);
    (void)snprintf(out->lang, sizeof(out->lang), "%s", j->lang);
    out->args_len = j->args_len;
    if (j->args_len > 0U && j->args != NULL &&
        j->args_len <= (uint32_t)sizeof(out->args)) {
        memcpy(out->args, j->args, j->args_len);
    }
    (void)snprintf(out->error, sizeof(out->error), "%s", j->error);
}

static void dist_release_running(fci_dist_sched_t *s, dist_job_t *j,
                                 fci_dist_job_state_t state, const char *error,
                                 int64_t now_ms) {
    if (j->has_worker && j->worker_idx < s->max_workers) {
        dist_worker_t *w = &s->workers[j->worker_idx];
        if (w->active && w->used > 0U) w->used--;
    }
    j->has_worker   = false;
    j->state        = state;
    j->finished_ms  = now_ms;
    j->has_finished = true;
    if (error != NULL) {
        (void)snprintf(j->error, sizeof(j->error), "%s", error);
    }
}

fci_status_t fci_dist_sched_create(uint32_t max_jobs, uint32_t max_workers,
                                   uint64_t job_ttl_ms, uint64_t worker_ttl_ms,
                                   fci_dist_sched_t **out, fci_err_t *err) {
    if (out == NULL) return fci_err_set(err, FCI_ERR_INVAL, "invalid dist_sched output");
    *out = NULL;
    if (max_jobs == 0U) max_jobs = FCI_DIST_MAX_JOBS;
    if (max_workers == 0U) max_workers = FCI_DIST_MAX_WORKERS;
    if (max_jobs > FCI_DIST_MAX_JOBS || max_workers > FCI_DIST_MAX_WORKERS) {
        return fci_err_set(err, FCI_ERR_LIMIT, "dist_sched capacity too large");
    }
    if (job_ttl_ms == 0U) job_ttl_ms = 15ULL * 60ULL * 1000ULL;
    if (worker_ttl_ms == 0U) worker_ttl_ms = 30ULL * 1000ULL;
    if (job_ttl_ms > FCI_DIST_MAX_JOB_TTL_MS || worker_ttl_ms > FCI_DIST_MAX_JOB_TTL_MS) {
        return fci_err_set(err, FCI_ERR_LIMIT, "dist_sched ttl too large");
    }

    fci_dist_sched_t *s = (fci_dist_sched_t *)calloc(1U, sizeof(*s));
    if (s == NULL) return fci_err_set(err, FCI_ERR_NOMEM, "OOM dist_sched");
    s->mu            = fci_mutex_create();
    s->workers       = (dist_worker_t *)calloc(max_workers, sizeof(dist_worker_t));
    s->jobs          = (dist_job_t *)calloc(max_jobs, sizeof(dist_job_t));
    s->max_jobs      = max_jobs;
    s->max_workers   = max_workers;
    s->job_ttl_ms    = job_ttl_ms;
    s->worker_ttl_ms = worker_ttl_ms;
    s->next_job_id   = 1U;
    if (s->mu == NULL || s->workers == NULL || s->jobs == NULL) {
        fci_dist_sched_destroy(s);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM dist_sched tables");
    }
    *out = s;
    return FCI_OK;
}

void fci_dist_sched_destroy(fci_dist_sched_t *s) {
    if (s == NULL) return;
    if (s->jobs != NULL) {
        for (uint32_t i = 0U; i < s->max_jobs; ++i) {
            dist_free_job_args(&s->jobs[i]);
        }
    }
    if (s->mu != NULL) fci_mutex_destroy(s->mu);
    free(s->workers);
    free(s->jobs);
    free(s);
}

fci_dist_rc_t fci_dist_sched_submit_ex(fci_dist_sched_t *s,
                                       const fci_dist_caps_t *caps,
                                       const char *lang,
                                       const char *request_key,
                                       const char *input_key,
                                       const char *const *args, size_t argc,
                                       uint32_t timeout_ms, int64_t now_ms,
                                       uint64_t *job_id_out) {
    if (job_id_out != NULL) *job_id_out = 0U;
    char    *packed     = NULL;
    uint32_t packed_len = 0U;
    if (s == NULL || !dist_caps_valid(caps) || !dist_lang_ok(lang) ||
        !dist_is_hex64(request_key) || !dist_is_hex64(input_key) ||
        timeout_ms == 0U || timeout_ms > FCI_DIST_MAX_JOB_TTL_MS ||
        now_ms < 0 || now_ms > INT64_MAX - (int64_t)timeout_ms ||
        !dist_pack_args(args, argc, &packed, &packed_len)) {
        free(packed);
        return FCI_DIST_INVAL;
    }
    fci_mutex_lock(s->mu);

    /* Idempotent retry: a pending/running/completed request returns its id.
     * The key must still describe the same capability, language, input and
     * args; a collision with different fields is rejected instead of
     * returning a foreign job. Skip active jobs whose deadline has elapsed
     * so callers do not coalesce onto an un-reaped expired job. */
    for (uint32_t i = 0U; i < s->max_jobs; ++i) {
        const dist_job_t *j = &s->jobs[i];
        if (j->used && j->state != FCI_DIST_JOB_FAILED &&
            j->state != FCI_DIST_JOB_EXPIRED &&
            !(j->state != FCI_DIST_JOB_DONE && now_ms >= j->deadline_ms) &&
            strcmp(j->request_key, request_key) == 0) {
            if (!dist_caps_equal(&j->caps, caps) ||
                strcmp(j->lang, lang) != 0 ||
                strcmp(j->input_key, input_key) != 0 ||
                !dist_args_equal(j, packed_len, packed)) {
                fci_mutex_unlock(s->mu);
                free(packed);
                return FCI_DIST_INVAL;
            }
            if (job_id_out != NULL) *job_id_out = j->id;
            fci_mutex_unlock(s->mu);
            free(packed);
            return FCI_DIST_OK;
        }
    }

    int slot = dist_free_job_slot(s);
    if (slot < 0) {
        fci_mutex_unlock(s->mu);
        free(packed);
        return FCI_DIST_QUEUE_FULL;
    }
    dist_job_t *j = &s->jobs[slot];
    bool was_used = j->used;
    dist_free_job_args(j);
    memset(j, 0, sizeof(*j));
    j->used         = true;
    j->id           = s->next_job_id++;
    j->state        = FCI_DIST_JOB_PENDING;
    j->timeout_ms   = timeout_ms;
    j->submitted_ms = now_ms;
    j->deadline_ms  = now_ms + (int64_t)timeout_ms;
    dist_copy_caps(&j->caps, caps);
    (void)snprintf(j->request_key, sizeof(j->request_key), "%s", request_key);
    (void)snprintf(j->input_key, sizeof(j->input_key), "%s", input_key);
    (void)snprintf(j->lang, sizeof(j->lang), "%s", lang);
    j->args     = packed;
    j->args_len = packed_len;
    if (!was_used) s->job_count++;
    if (job_id_out != NULL) *job_id_out = j->id;
    fci_mutex_unlock(s->mu);
    return FCI_DIST_OK;
}

fci_dist_rc_t fci_dist_sched_submit(fci_dist_sched_t *s, const fci_dist_caps_t *caps,
                                    const char *request_key, const char *input_key,
                                    uint32_t timeout_ms, int64_t now_ms,
                                    uint64_t *job_id_out) {
    return fci_dist_sched_submit_ex(s, caps, "c", request_key, input_key, NULL, 0U,
                                    timeout_ms, now_ms, job_id_out);
}

fci_dist_rc_t fci_dist_sched_register_worker(fci_dist_sched_t *s, const char *worker_id,
                                             const fci_dist_caps_t *caps,
                                             uint32_t slots, int64_t now_ms) {
    if (s == NULL || !dist_str_ok(worker_id, FCI_DIST_WORKER_ID_CAP) ||
        !dist_caps_valid(caps) || slots == 0U) {
        return FCI_DIST_INVAL;
    }
    fci_mutex_lock(s->mu);
    int idx = dist_find_worker(s, worker_id);
    if (idx >= 0) {
        dist_worker_t *w = &s->workers[idx];
        if (slots < w->used || (w->used > 0U && !dist_caps_equal(&w->caps, caps))) {
            fci_mutex_unlock(s->mu);
            return FCI_DIST_BAD_STATE;
        }
        w->slots        = slots;
        w->last_seen_ms = now_ms;
        dist_copy_caps(&w->caps, caps);
        fci_mutex_unlock(s->mu);
        return FCI_DIST_OK;
    }
    for (uint32_t i = 0U; i < s->max_workers; ++i) {
        dist_worker_t *w = &s->workers[i];
        if (!w->active) {
            memset(w, 0, sizeof(*w));
            w->active       = true;
            w->slots        = slots;
            w->last_seen_ms = now_ms;
            (void)snprintf(w->id, sizeof(w->id), "%s", worker_id);
            dist_copy_caps(&w->caps, caps);
            s->worker_count++;
            fci_mutex_unlock(s->mu);
            return FCI_DIST_OK;
        }
    }
    fci_mutex_unlock(s->mu);
    return FCI_DIST_QUEUE_FULL;
}

fci_dist_rc_t fci_dist_sched_heartbeat(fci_dist_sched_t *s, const char *worker_id,
                                       int64_t now_ms) {
    if (s == NULL) return FCI_DIST_INVAL;
    fci_mutex_lock(s->mu);
    int idx = dist_find_worker(s, worker_id);
    if (idx < 0) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_WORKER_UNKNOWN;
    }
    s->workers[idx].last_seen_ms = now_ms;
    fci_mutex_unlock(s->mu);
    return FCI_DIST_OK;
}

fci_dist_rc_t fci_dist_sched_next_job(fci_dist_sched_t *s, const char *worker_id,
                                      int64_t now_ms, fci_dist_job_view_t *out) {
    if (s == NULL || out == NULL) return FCI_DIST_INVAL;
    memset(out, 0, sizeof(*out));
    fci_mutex_lock(s->mu);
    int widx = dist_find_worker(s, worker_id);
    if (widx < 0) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_WORKER_UNKNOWN;
    }
    dist_worker_t *w = &s->workers[widx];
    w->last_seen_ms = now_ms;
    if (w->used >= w->slots) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_NO_JOB;
    }

    int best = -1;
    for (uint32_t i = 0U; i < s->max_jobs; ++i) {
        dist_job_t *j = &s->jobs[i];
        if (!j->used || j->state != FCI_DIST_JOB_PENDING) continue;
        if (now_ms >= j->deadline_ms) continue; /* reaper will expire it */
        if (!dist_caps_equal(&j->caps, &w->caps)) continue;
        if (best < 0 || j->id < s->jobs[best].id) best = (int)i;
    }
    if (best < 0) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_NO_JOB;
    }
    dist_job_t *j = &s->jobs[best];
    j->state       = FCI_DIST_JOB_RUNNING;
    j->has_worker  = true;
    j->worker_idx  = (uint32_t)widx;
    w->used++;
    dist_fill_view(j, out);
    fci_mutex_unlock(s->mu);
    return FCI_DIST_OK;
}

fci_dist_rc_t fci_dist_sched_complete(fci_dist_sched_t *s, const char *worker_id,
                                      uint64_t job_id, const char *object_key,
                                      int exit_code, int64_t now_ms) {
    if (s == NULL || worker_id == NULL || worker_id[0] == '\0' ||
        !dist_is_hex64(object_key)) {
        return FCI_DIST_INVAL;
    }
    fci_mutex_lock(s->mu);
    int idx = dist_find_job(s, job_id);
    if (idx < 0) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_NOT_FOUND;
    }
    dist_job_t *j = &s->jobs[idx];
    if (j->state == FCI_DIST_JOB_DONE) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_DUPLICATE;
    }
    if (j->state == FCI_DIST_JOB_EXPIRED) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_EXPIRED;
    }
    if (j->state == FCI_DIST_JOB_FAILED) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_BAD_STATE;
    }
    if (!j->has_worker || j->worker_idx >= s->max_workers ||
        !s->workers[j->worker_idx].active ||
        strcmp(s->workers[j->worker_idx].id, worker_id) != 0) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_BAD_STATE;
    }
    if (now_ms >= j->deadline_ms) {
        dist_release_running(s, j, FCI_DIST_JOB_EXPIRED, "job deadline elapsed", now_ms);
        fci_mutex_unlock(s->mu);
        return FCI_DIST_EXPIRED;
    }
    dist_worker_t *w = &s->workers[j->worker_idx];
    if (w->used > 0U) w->used--;
    w->last_seen_ms  = now_ms;
    j->has_worker    = false;
    j->state         = FCI_DIST_JOB_DONE;
    j->exit_code     = exit_code;
    j->finished_ms   = now_ms;
    j->has_finished  = true;
    (void)snprintf(j->object_key, sizeof(j->object_key), "%s", object_key);
    fci_mutex_unlock(s->mu);
    return FCI_DIST_OK;
}

fci_dist_rc_t fci_dist_sched_fail(fci_dist_sched_t *s, const char *worker_id,
                                  uint64_t job_id, const char *reason, int64_t now_ms) {
    if (s == NULL || worker_id == NULL || worker_id[0] == '\0') {
        return FCI_DIST_INVAL;
    }
    fci_mutex_lock(s->mu);
    int idx = dist_find_job(s, job_id);
    if (idx < 0) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_NOT_FOUND;
    }
    dist_job_t *j = &s->jobs[idx];
    if (j->state != FCI_DIST_JOB_RUNNING || !j->has_worker ||
        j->worker_idx >= s->max_workers ||
        !s->workers[j->worker_idx].active ||
        strcmp(s->workers[j->worker_idx].id, worker_id) != 0) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_BAD_STATE;
    }
    if (now_ms >= j->deadline_ms) {
        dist_release_running(s, j, FCI_DIST_JOB_EXPIRED, "job deadline elapsed", now_ms);
        fci_mutex_unlock(s->mu);
        return FCI_DIST_EXPIRED;
    }
    s->workers[j->worker_idx].last_seen_ms = now_ms;
    dist_release_running(s, j, FCI_DIST_JOB_FAILED,
                         reason != NULL ? reason : "worker failure", now_ms);
    fci_mutex_unlock(s->mu);
    return FCI_DIST_OK;
}

fci_dist_rc_t fci_dist_sched_get(const fci_dist_sched_t *s, uint64_t job_id,
                                 int64_t now_ms, fci_dist_job_view_t *out) {
    (void)now_ms;
    if (s == NULL || out == NULL) return FCI_DIST_INVAL;
    fci_mutex_lock(s->mu);
    int idx = dist_find_job(s, job_id);
    if (idx < 0) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_NOT_FOUND;
    }
    dist_fill_view(&s->jobs[idx], out);
    fci_mutex_unlock(s->mu);
    return FCI_DIST_OK;
}

fci_dist_rc_t fci_dist_sched_reap(fci_dist_sched_t *s, int64_t now_ms,
                                  uint32_t *jobs_expired_out,
                                  uint32_t *workers_expired_out) {
    if (s == NULL) return FCI_DIST_INVAL;
    if (jobs_expired_out != NULL) *jobs_expired_out = 0U;
    if (workers_expired_out != NULL) *workers_expired_out = 0U;
    uint32_t jobs_expired = 0U;
    uint32_t workers_expired = 0U;
    fci_mutex_lock(s->mu);

    /* Stale workers: fail their in-flight jobs; never assign to them again. */
    for (uint32_t i = 0U; i < s->max_workers; ++i) {
        dist_worker_t *w = &s->workers[i];
        if (!w->active) continue;
        if (now_ms <= w->last_seen_ms ||
            (uint64_t)(now_ms - w->last_seen_ms) <= s->worker_ttl_ms) {
            continue;
        }
        for (uint32_t k = 0U; k < s->max_jobs; ++k) {
            dist_job_t *j = &s->jobs[k];
            if (j->used && j->state == FCI_DIST_JOB_RUNNING && j->has_worker &&
                j->worker_idx == i) {
                dist_release_running(s, j, FCI_DIST_JOB_FAILED, "worker heartbeat lost", now_ms);
                jobs_expired++;
            }
        }
        w->active = false;
        w->used   = 0U;
        s->worker_count--;
        workers_expired++;
    }

    for (uint32_t i = 0U; i < s->max_jobs; ++i) {
        dist_job_t *j = &s->jobs[i];
        if (!j->used) continue;
        if (j->state == FCI_DIST_JOB_PENDING) {
            if (now_ms >= j->deadline_ms) {
                j->state        = FCI_DIST_JOB_EXPIRED;
                j->finished_ms  = now_ms;
                j->has_finished = true;
                (void)snprintf(j->error, sizeof(j->error), "queue deadline elapsed");
                jobs_expired++;
            }
        } else if (j->state == FCI_DIST_JOB_RUNNING) {
            if (now_ms >= j->deadline_ms) {
                dist_release_running(s, j, FCI_DIST_JOB_EXPIRED, "job deadline elapsed", now_ms);
                jobs_expired++;
            }
        } else if (j->has_finished &&
                   now_ms > j->finished_ms &&
                   (uint64_t)(now_ms - j->finished_ms) > s->job_ttl_ms) {
            j->used = false;
            dist_free_job_args(j);
            s->job_count--;
        }
    }

    fci_mutex_unlock(s->mu);
    if (jobs_expired_out != NULL) *jobs_expired_out = jobs_expired;
    if (workers_expired_out != NULL) *workers_expired_out = workers_expired;
    return FCI_DIST_OK;
}

uint32_t fci_dist_sched_worker_count(const fci_dist_sched_t *s) {
    if (s == NULL) return 0U;
    fci_mutex_lock(s->mu);
    uint32_t n = s->worker_count;
    fci_mutex_unlock(s->mu);
    return n;
}

uint32_t fci_dist_sched_job_count(const fci_dist_sched_t *s) {
    if (s == NULL) return 0U;
    fci_mutex_lock(s->mu);
    uint32_t n = s->job_count;
    fci_mutex_unlock(s->mu);
    return n;
}
