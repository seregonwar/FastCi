/* FastCi - Distributed compilation scheduler core.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/dist_sched.h"
#include "fastci/dist_archive.h"
#include "fastci/hash.h"
#include "fastci/os.h"

#include "json_pal.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool dist_triple_ok(const char *s);
static bool dist_caps_valid(const fci_dist_caps_t *c);
static bool dist_lang_ok(const char *lang);
static bool dist_input_mode_ok(const char *lang, const char *mode, const char *entry_path);

static bool dist_caps_has_abi(const fci_dist_caps_t *c) {
    return c != NULL && (c->target_triple[0] != '\0' || c->sysroot_hash[0] != '\0');
}

void fci_dist_request_key(const fci_dist_caps_t *caps, const char *lang,
                          const char *input_key, const char *const *args,
                          size_t argc, char out[FCI_DIST_KEY_CAP]) {
    if (out == NULL) return;
    out[0] = '\0';
    if (caps == NULL || lang == NULL || input_key == NULL ||
        !dist_caps_valid(caps) || !fci_is_hex64(input_key) ||
        !dist_lang_ok(lang) ||
        argc > (size_t)FCI_DIST_MAX_ARGS ||
        (argc > 0U && args == NULL)) {
        return;
    }
    fci_blake3_t h;
    fci_blake3_init(&h);
    bool has_abi = dist_caps_has_abi(caps);
    const char *tag = has_abi ? "fastci-dist-request-v2-abi" : "fastci-dist-request-v2";
    fci_blake3_update(&h, tag, strlen(tag));
    const char *parts[7] = {
        caps->os, caps->arch, caps->compiler_id, lang, input_key,
        caps->target_triple, caps->sysroot_hash
    };
    size_t nparts = has_abi ? 7U : 5U;
    for (size_t i = 0U; i < nparts; ++i) {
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

void fci_dist_request_key_v3(const fci_dist_caps_t *caps, const char *lang,
                             const char *input_mode, const char *entry_path,
                             const char *input_key, const char *const *args,
                             size_t argc, char out[FCI_DIST_KEY_CAP]) {
    if (out == NULL) return;
    out[0] = '\0';
    const char *mode  = (input_mode != NULL && input_mode[0] != '\0') ? input_mode : "preproc";
    const char *entry = (entry_path != NULL) ? entry_path : "";
    if (caps == NULL || lang == NULL || input_key == NULL ||
        !dist_caps_valid(caps) || !fci_is_hex64(input_key) ||
        !dist_lang_ok(lang) || !dist_input_mode_ok(lang, mode, entry) ||
        argc > (size_t)FCI_DIST_MAX_ARGS ||
        (argc > 0U && args == NULL)) {
        return;
    }
    if (strcmp(mode, "preproc") == 0 && entry[0] == '\0') {
        fci_dist_request_key(caps, lang, input_key, args, argc, out);
        return;
    }
    fci_blake3_t h;
    fci_blake3_init(&h);
    bool has_abi = dist_caps_has_abi(caps);
    const char *tag = has_abi ? "fastci-dist-request-v4" : "fastci-dist-request-v3";
    fci_blake3_update(&h, tag, strlen(tag));
    const char *parts[9] = {
        caps->os, caps->arch, caps->compiler_id, lang, mode, entry, input_key,
        caps->target_triple, caps->sysroot_hash
    };
    size_t nparts = has_abi ? 9U : 7U;
    uint8_t le[8];
    for (size_t i = 0U; i < nparts; ++i) {
        uint64_t len = (uint64_t)strlen(parts[i]);
        fci_store_le64(le, len);
        fci_blake3_update(&h, le, 8U);
        fci_blake3_update(&h, parts[i], (size_t)len);
    }
    uint64_t nargs = (uint64_t)argc;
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
    char            id[FCI_DIST_WORKER_ID_CAP];
    fci_dist_caps_t caps;
    uint32_t        slots;
    uint32_t        used;
    int64_t         last_seen_ms;
    bool            active;
    uint64_t        jobs_dispatched;
    uint64_t        jobs_completed;
    uint64_t        jobs_failed;
    uint64_t        jobs_expired;
    uint64_t        total_exec_ms;
} dist_worker_t;

typedef struct {
    bool                 used;
    uint64_t             id;
    fci_dist_caps_t      caps;
    char                 request_key[FCI_DIST_KEY_CAP];
    char                 input_key[FCI_DIST_KEY_CAP];
    char                 object_key[FCI_DIST_KEY_CAP];
    char                 stderr_key[FCI_DIST_KEY_CAP];
    char                 lang[FCI_DIST_LANG_CAP];
    char                 input_mode[FCI_DIST_INPUT_MODE_CAP];
    char                 entry_path[FCI_DIST_ENTRY_CAP];
    char                *args; /* packed NUL-separated argv, owned */
    uint32_t             args_len;
    fci_dist_job_state_t state;
    int                  exit_code;
    char                 error[FCI_DIST_ERROR_CAP];
    uint32_t             timeout_ms;
    uint32_t             worker_idx;
    bool                 has_worker;
    int64_t              submitted_ms;
    int64_t              started_ms;
    bool                 has_started;
    int64_t              deadline_ms;
    int64_t              finished_ms;
    bool                 has_finished;
} dist_job_t;

struct fci_dist_sched {
    fci_mutex_t      *mu;
    uint32_t          max_jobs;
    uint32_t          max_workers;
    uint64_t          job_ttl_ms;
    uint64_t          worker_ttl_ms;
    uint32_t          job_count;
    uint32_t          worker_count;
    uint64_t          next_job_id;
    uint64_t          state_version;
    fci_dist_quotas_t quotas;
    uint64_t          total_submitted;
    uint64_t          total_dedup_hits;
    uint64_t          total_dispatched;
    uint64_t          total_completed;
    uint64_t          total_failed;
    uint64_t          total_expired;
    uint64_t          total_quota_rejected;
    uint64_t          total_queue_wait_ms;
    uint64_t          total_exec_ms;
    dist_worker_t    *workers;
    dist_job_t       *jobs;
};

static bool dist_str_ok(const char *s, size_t cap) {
    if (s == NULL || s[0] == '\0') return false;
    size_t n = strlen(s);
    return n > 0U && n < cap;
}

static bool dist_triple_ok(const char *s) {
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

static bool dist_caps_valid(const fci_dist_caps_t *c) {
    return c != NULL && dist_str_ok(c->os, sizeof(c->os)) &&
           dist_str_ok(c->arch, sizeof(c->arch)) &&
           fci_is_hex64(c->compiler_id) &&
           dist_triple_ok(c->target_triple) &&
           (c->sysroot_hash[0] == '\0' || fci_is_hex64(c->sysroot_hash));
}

static bool dist_caps_equal(const fci_dist_caps_t *a, const fci_dist_caps_t *b) {
    return strcmp(a->os, b->os) == 0 && strcmp(a->arch, b->arch) == 0 &&
           strcmp(a->compiler_id, b->compiler_id) == 0 &&
           strcmp(a->target_triple, b->target_triple) == 0 &&
           strcmp(a->sysroot_hash, b->sysroot_hash) == 0;
}

static void dist_copy_caps(fci_dist_caps_t *dst, const fci_dist_caps_t *src) {
    memset(dst, 0, sizeof(*dst));
    (void)snprintf(dst->os, sizeof(dst->os), "%s", src->os);
    (void)snprintf(dst->arch, sizeof(dst->arch), "%s", src->arch);
    (void)snprintf(dst->compiler_id, sizeof(dst->compiler_id), "%s", src->compiler_id);
    if (src->target_triple[0] != '\0') {
        (void)snprintf(dst->target_triple, sizeof(dst->target_triple), "%s",
                       src->target_triple);
    }
    if (src->sysroot_hash[0] != '\0') {
        (void)snprintf(dst->sysroot_hash, sizeof(dst->sysroot_hash), "%s",
                       src->sysroot_hash);
    }
}

static bool dist_lang_ok(const char *lang) {
    return lang != NULL &&
           (strcmp(lang, "c") == 0 || strcmp(lang, "c++") == 0 ||
            strcmp(lang, "msvc-c") == 0 || strcmp(lang, "msvc-c++") == 0 ||
            strcmp(lang, "rust") == 0);
}

static bool dist_input_mode_ok(const char *lang, const char *mode, const char *entry_path) {
    if (lang == NULL || mode == NULL) return false;
    if (strcmp(mode, "preproc") == 0) {
        if (strcmp(lang, "rust") == 0) return false;
        return entry_path == NULL || entry_path[0] == '\0';
    }
    if (strcmp(mode, "archive") == 0) {
        return entry_path != NULL && fci_dist_archive_path_safe(entry_path);
    }
    return false;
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
    (void)snprintf(out->stderr_key, sizeof(out->stderr_key), "%s", j->stderr_key);
    (void)snprintf(out->lang, sizeof(out->lang), "%s", j->lang);
    (void)snprintf(out->input_mode, sizeof(out->input_mode), "%s",
                   j->input_mode[0] != '\0' ? j->input_mode : "preproc");
    (void)snprintf(out->entry_path, sizeof(out->entry_path), "%s", j->entry_path);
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
    uint64_t exec_ms = 0U;
    if (j->has_started && now_ms > j->started_ms) {
        exec_ms = (uint64_t)(now_ms - j->started_ms);
    }
    if (j->has_worker && j->worker_idx < s->max_workers) {
        dist_worker_t *w = &s->workers[j->worker_idx];
        if (w->active && w->used > 0U) w->used--;
        w->total_exec_ms += exec_ms;
        if (state == FCI_DIST_JOB_FAILED) {
            w->jobs_failed++;
        } else if (state == FCI_DIST_JOB_EXPIRED) {
            w->jobs_expired++;
        }
    }
    s->total_exec_ms += exec_ms;
    if (state == FCI_DIST_JOB_FAILED) {
        s->total_failed++;
    } else if (state == FCI_DIST_JOB_EXPIRED) {
        s->total_expired++;
    }
    j->has_worker   = false;
    j->state        = state;
    j->finished_ms  = now_ms;
    j->has_finished = true;
    if (error != NULL) {
        (void)snprintf(j->error, sizeof(j->error), "%s", error);
    }
    s->state_version++;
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

void fci_dist_sched_seed_ids(fci_dist_sched_t *s, uint64_t next_id) {
    if (s == NULL || next_id == 0U) return;
    fci_mutex_lock(s->mu);
    if (next_id > s->next_job_id) s->next_job_id = next_id;
    fci_mutex_unlock(s->mu);
}

fci_dist_rc_t fci_dist_sched_set_quotas(fci_dist_sched_t *s,
                                        const fci_dist_quotas_t *quotas) {
    if (s == NULL || quotas == NULL) return FCI_DIST_INVAL;
    fci_mutex_lock(s->mu);
    s->quotas = *quotas;
    fci_mutex_unlock(s->mu);
    return FCI_DIST_OK;
}

fci_dist_rc_t fci_dist_sched_get_quotas(const fci_dist_sched_t *s,
                                        fci_dist_quotas_t *out) {
    if (s == NULL || out == NULL) return FCI_DIST_INVAL;
    fci_mutex_lock(s->mu);
    *out = s->quotas;
    fci_mutex_unlock(s->mu);
    return FCI_DIST_OK;
}

fci_dist_rc_t fci_dist_sched_submit_v2(fci_dist_sched_t *s,
                                       const fci_dist_caps_t *caps,
                                       const char *lang,
                                       const char *input_mode,
                                       const char *entry_path,
                                       const char *request_key,
                                       const char *input_key,
                                       const char *const *args, size_t argc,
                                       uint32_t timeout_ms, int64_t now_ms,
                                       uint64_t *job_id_out) {
    if (job_id_out != NULL) *job_id_out = 0U;
    const char *mode  = (input_mode != NULL && input_mode[0] != '\0') ? input_mode : "preproc";
    const char *entry = (entry_path != NULL) ? entry_path : "";
    char    *packed     = NULL;
    uint32_t packed_len = 0U;
    if (s == NULL || !dist_caps_valid(caps) || !dist_lang_ok(lang) ||
        !dist_input_mode_ok(lang, mode, entry) ||
        !fci_is_hex64(request_key) || !fci_is_hex64(input_key) ||
        timeout_ms == 0U || timeout_ms > FCI_DIST_MAX_JOB_TTL_MS ||
        now_ms < 0 || now_ms > INT64_MAX - (int64_t)timeout_ms ||
        !dist_pack_args(args, argc, &packed, &packed_len)) {
        free(packed);
        return FCI_DIST_INVAL;
    }
    fci_mutex_lock(s->mu);

    /* Idempotent retry: a pending/running/completed request returns its id.
     * The key must still describe the same capability, language, input_mode,
     * entry_path, input and args; a collision with different fields is rejected
     * instead of returning a foreign job. Skip active jobs whose deadline has
     * elapsed so callers do not coalesce onto an un-reaped expired job. */
    uint32_t live_pending = 0U;
    for (uint32_t i = 0U; i < s->max_jobs; ++i) {
        const dist_job_t *j = &s->jobs[i];
        if (!j->used) continue;
        if (j->state == FCI_DIST_JOB_PENDING && now_ms < j->deadline_ms) {
            live_pending++;
        }
        if (j->state != FCI_DIST_JOB_FAILED &&
            j->state != FCI_DIST_JOB_EXPIRED &&
            !(j->state != FCI_DIST_JOB_DONE && now_ms >= j->deadline_ms) &&
            strcmp(j->request_key, request_key) == 0) {
            const char *jm = j->input_mode[0] != '\0' ? j->input_mode : "preproc";
            if (!dist_caps_equal(&j->caps, caps) ||
                strcmp(j->lang, lang) != 0 ||
                strcmp(jm, mode) != 0 ||
                strcmp(j->entry_path, entry) != 0 ||
                strcmp(j->input_key, input_key) != 0 ||
                !dist_args_equal(j, packed_len, packed)) {
                fci_mutex_unlock(s->mu);
                free(packed);
                return FCI_DIST_INVAL;
            }
            s->total_dedup_hits++;
            if (job_id_out != NULL) *job_id_out = j->id;
            fci_mutex_unlock(s->mu);
            free(packed);
            return FCI_DIST_OK;
        }
    }

    if (s->quotas.max_pending_jobs > 0U && live_pending >= s->quotas.max_pending_jobs) {
        s->total_quota_rejected++;
        fci_mutex_unlock(s->mu);
        free(packed);
        return FCI_DIST_QUOTA_EXCEEDED;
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
    (void)snprintf(j->input_mode, sizeof(j->input_mode), "%s", mode);
    (void)snprintf(j->entry_path, sizeof(j->entry_path), "%s", entry);
    j->args     = packed;
    j->args_len = packed_len;
    if (!was_used) s->job_count++;
    s->total_submitted++;
    s->state_version++;
    if (job_id_out != NULL) *job_id_out = j->id;
    fci_mutex_unlock(s->mu);
    return FCI_DIST_OK;
}

fci_dist_rc_t fci_dist_sched_submit_ex(fci_dist_sched_t *s,
                                       const fci_dist_caps_t *caps,
                                       const char *lang,
                                       const char *request_key,
                                       const char *input_key,
                                       const char *const *args, size_t argc,
                                       uint32_t timeout_ms, int64_t now_ms,
                                       uint64_t *job_id_out) {
    return fci_dist_sched_submit_v2(s, caps, lang, "preproc", "", request_key,
                                    input_key, args, argc, timeout_ms, now_ms,
                                    job_id_out);
}

fci_dist_rc_t fci_dist_sched_submit(fci_dist_sched_t *s, const fci_dist_caps_t *caps,
                                    const char *request_key, const char *input_key,
                                    uint32_t timeout_ms, int64_t now_ms,
                                    uint64_t *job_id_out) {
    return fci_dist_sched_submit_v2(s, caps, "c", "preproc", "", request_key,
                                    input_key, NULL, 0U, timeout_ms, now_ms,
                                    job_id_out);
}

fci_dist_rc_t fci_dist_sched_register_worker(fci_dist_sched_t *s, const char *worker_id,
                                             const fci_dist_caps_t *caps,
                                             uint32_t slots, int64_t now_ms) {
    if (s == NULL || !dist_str_ok(worker_id, FCI_DIST_WORKER_ID_CAP) ||
        !dist_caps_valid(caps) || slots == 0U) {
        return FCI_DIST_INVAL;
    }
    fci_mutex_lock(s->mu);
    if (s->quotas.max_slots_per_worker > 0U && slots > s->quotas.max_slots_per_worker) {
        s->total_quota_rejected++;
        fci_mutex_unlock(s->mu);
        return FCI_DIST_QUOTA_EXCEEDED;
    }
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
    uint32_t eff_slots = w->slots;
    if (s->quotas.max_jobs_per_worker > 0U && s->quotas.max_jobs_per_worker < eff_slots) {
        eff_slots = s->quotas.max_jobs_per_worker;
    }
    if (w->used >= eff_slots) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_NO_JOB;
    }
    if (s->quotas.max_running_jobs > 0U) {
        uint32_t total_running = 0U;
        for (uint32_t i = 0U; i < s->max_jobs; ++i) {
            if (s->jobs[i].used && s->jobs[i].state == FCI_DIST_JOB_RUNNING) {
                total_running++;
            }
        }
        if (total_running >= s->quotas.max_running_jobs) {
            fci_mutex_unlock(s->mu);
            return FCI_DIST_NO_JOB;
        }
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
    j->started_ms  = now_ms;
    j->has_started = true;
    /* timeout_ms is the worker execution budget: queue wait must not consume it.
     * Pending jobs keep their submission deadline for bounded queue retention;
     * once dispatched they receive a fresh full execution budget. */
    if (now_ms > INT64_MAX - (int64_t)j->timeout_ms) {
        j->deadline_ms = INT64_MAX;
    } else {
        j->deadline_ms = now_ms + (int64_t)j->timeout_ms;
    }
    w->used++;
    w->jobs_dispatched++;
    s->total_dispatched++;
    if (now_ms > j->submitted_ms) {
        s->total_queue_wait_ms += (uint64_t)(now_ms - j->submitted_ms);
    }
    s->state_version++;
    dist_fill_view(j, out);
    fci_mutex_unlock(s->mu);
    return FCI_DIST_OK;
}

static fci_dist_rc_t dist_complete_checked(fci_dist_sched_t *s, const char *worker_id,
                                           uint64_t job_id, const char *request_key,
                                           bool require_key, const char *object_key,
                                           const char *stderr_key, int exit_code,
                                           int64_t now_ms) {
    if (s == NULL || worker_id == NULL || worker_id[0] == '\0' ||
        !fci_is_hex64(object_key) ||
        (require_key && (request_key == NULL || !fci_is_hex64(request_key))) ||
        (stderr_key != NULL && stderr_key[0] != '\0' && !fci_is_hex64(stderr_key))) {
        return FCI_DIST_INVAL;
    }
    fci_mutex_lock(s->mu);
    int idx = dist_find_job(s, job_id);
    if (idx < 0) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_NOT_FOUND;
    }
    dist_job_t *j = &s->jobs[idx];
    if (require_key && strcmp(j->request_key, request_key) != 0) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_BAD_STATE;
    }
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
    uint64_t exec_ms = 0U;
    if (j->has_started && now_ms > j->started_ms) {
        exec_ms = (uint64_t)(now_ms - j->started_ms);
    }
    dist_worker_t *w = &s->workers[j->worker_idx];
    if (w->used > 0U) w->used--;
    w->last_seen_ms   = now_ms;
    w->jobs_completed++;
    w->total_exec_ms += exec_ms;
    s->total_completed++;
    s->total_exec_ms += exec_ms;
    s->state_version++;
    j->has_worker    = false;
    j->state         = FCI_DIST_JOB_DONE;
    j->exit_code     = exit_code;
    j->finished_ms   = now_ms;
    j->has_finished  = true;
    (void)snprintf(j->object_key, sizeof(j->object_key), "%s", object_key);
    if (stderr_key != NULL && stderr_key[0] != '\0') {
        (void)snprintf(j->stderr_key, sizeof(j->stderr_key), "%s", stderr_key);
    } else {
        j->stderr_key[0] = '\0';
    }
    fci_mutex_unlock(s->mu);
    return FCI_DIST_OK;
}

fci_dist_rc_t fci_dist_sched_complete_ex(fci_dist_sched_t *s, const char *worker_id,
                                         uint64_t job_id, const char *object_key,
                                         const char *stderr_key, int exit_code,
                                         int64_t now_ms) {
    return dist_complete_checked(s, worker_id, job_id, NULL, false, object_key,
                                 stderr_key, exit_code, now_ms);
}

fci_dist_rc_t fci_dist_sched_complete_key(fci_dist_sched_t *s, const char *worker_id,
                                          uint64_t job_id, const char *request_key,
                                          const char *object_key, const char *stderr_key,
                                          int exit_code, int64_t now_ms) {
    return dist_complete_checked(s, worker_id, job_id, request_key, true, object_key,
                                 stderr_key, exit_code, now_ms);
}

fci_dist_rc_t fci_dist_sched_complete(fci_dist_sched_t *s, const char *worker_id,
                                      uint64_t job_id, const char *object_key,
                                      int exit_code, int64_t now_ms) {
    return fci_dist_sched_complete_ex(s, worker_id, job_id, object_key, NULL,
                                      exit_code, now_ms);
}

static fci_dist_rc_t dist_fail_checked(fci_dist_sched_t *s, const char *worker_id,
                                       uint64_t job_id, const char *request_key,
                                       bool require_key, const char *reason,
                                       int64_t now_ms) {
    if (s == NULL || worker_id == NULL || worker_id[0] == '\0' ||
        (require_key && (request_key == NULL || !fci_is_hex64(request_key)))) {
        return FCI_DIST_INVAL;
    }
    fci_mutex_lock(s->mu);
    int idx = dist_find_job(s, job_id);
    if (idx < 0) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_NOT_FOUND;
    }
    dist_job_t *j = &s->jobs[idx];
    if (require_key && strcmp(j->request_key, request_key) != 0) {
        fci_mutex_unlock(s->mu);
        return FCI_DIST_BAD_STATE;
    }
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

fci_dist_rc_t fci_dist_sched_fail(fci_dist_sched_t *s, const char *worker_id,
                                  uint64_t job_id, const char *reason, int64_t now_ms) {
    return dist_fail_checked(s, worker_id, job_id, NULL, false, reason, now_ms);
}

fci_dist_rc_t fci_dist_sched_fail_key(fci_dist_sched_t *s, const char *worker_id,
                                      uint64_t job_id, const char *request_key,
                                      const char *reason, int64_t now_ms) {
    return dist_fail_checked(s, worker_id, job_id, request_key, true, reason, now_ms);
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
                s->total_expired++;
                s->state_version++;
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
            s->state_version++;
        }
    }

    fci_mutex_unlock(s->mu);
    if (jobs_expired_out != NULL) *jobs_expired_out = jobs_expired;
    if (workers_expired_out != NULL) *workers_expired_out = workers_expired;
    return FCI_DIST_OK;
}

fci_dist_rc_t fci_dist_sched_stats(const fci_dist_sched_t *s,
                                   fci_dist_sched_stats_t *out) {
    if (s == NULL || out == NULL) return FCI_DIST_INVAL;
    memset(out, 0, sizeof(*out));
    fci_mutex_lock(s->mu);
    for (uint32_t i = 0U; i < s->max_workers; ++i) {
        const dist_worker_t *w = &s->workers[i];
        if (!w->active) continue;
        out->active_workers++;
        out->total_slots += w->slots;
        out->used_slots  += w->used;
    }
    for (uint32_t i = 0U; i < s->max_jobs; ++i) {
        const dist_job_t *j = &s->jobs[i];
        if (!j->used) continue;
        switch (j->state) {
            case FCI_DIST_JOB_PENDING: out->jobs_pending++; break;
            case FCI_DIST_JOB_RUNNING: out->jobs_running++; break;
            case FCI_DIST_JOB_DONE:    out->jobs_done++;    break;
            case FCI_DIST_JOB_FAILED:  out->jobs_failed++;  break;
            case FCI_DIST_JOB_EXPIRED: out->jobs_expired++; break;
            default: break;
        }
    }
    out->total_submitted      = s->total_submitted;
    out->total_dedup_hits     = s->total_dedup_hits;
    out->total_dispatched     = s->total_dispatched;
    out->total_completed      = s->total_completed;
    out->total_failed         = s->total_failed;
    out->total_expired        = s->total_expired;
    out->total_quota_rejected = s->total_quota_rejected;
    out->total_queue_wait_ms  = s->total_queue_wait_ms;
    out->total_exec_ms        = s->total_exec_ms;
    fci_mutex_unlock(s->mu);
    return FCI_DIST_OK;
}

fci_dist_rc_t fci_dist_sched_worker_stats(const fci_dist_sched_t *s,
                                          fci_dist_worker_stats_t *out,
                                          size_t cap, size_t *count_out) {
    if (s == NULL || count_out == NULL || (cap > 0U && out == NULL)) {
        return FCI_DIST_INVAL;
    }
    *count_out = 0U;
    fci_mutex_lock(s->mu);
    size_t n = 0U;
    for (uint32_t i = 0U; i < s->max_workers && n < cap; ++i) {
        const dist_worker_t *w = &s->workers[i];
        if (!w->active) continue;
        fci_dist_worker_stats_t *dst = &out[n++];
        memset(dst, 0, sizeof(*dst));
        (void)snprintf(dst->worker_id, sizeof(dst->worker_id), "%s", w->id);
        dist_copy_caps(&dst->caps, &w->caps);
        dst->slots           = w->slots;
        dst->used            = w->used;
        dst->last_seen_ms    = w->last_seen_ms;
        dst->jobs_dispatched = w->jobs_dispatched;
        dst->jobs_completed  = w->jobs_completed;
        dst->jobs_failed     = w->jobs_failed;
        dst->jobs_expired    = w->jobs_expired;
        dst->total_exec_ms   = w->total_exec_ms;
    }
    fci_mutex_unlock(s->mu);
    *count_out = n;
    return FCI_DIST_OK;
}

uint64_t fci_dist_sched_state_version(const fci_dist_sched_t *s) {
    if (s == NULL) return 0U;
    fci_mutex_lock(s->mu);
    uint64_t v = s->state_version;
    fci_mutex_unlock(s->mu);
    return v;
}

static const char *dist_state_str(fci_dist_job_state_t st) {
    switch (st) {
        case FCI_DIST_JOB_PENDING: return "pending";
        case FCI_DIST_JOB_RUNNING: return "running";
        case FCI_DIST_JOB_DONE:    return "done";
        case FCI_DIST_JOB_FAILED:  return "failed";
        case FCI_DIST_JOB_EXPIRED: return "expired";
        default:                   return "unknown";
    }
}

static bool dist_parse_state(const char *s, fci_dist_job_state_t *out) {
    if (s == NULL || out == NULL) return false;
    if (strcmp(s, "pending") == 0) { *out = FCI_DIST_JOB_PENDING; return true; }
    if (strcmp(s, "running") == 0) { *out = FCI_DIST_JOB_RUNNING; return true; }
    if (strcmp(s, "done") == 0)    { *out = FCI_DIST_JOB_DONE;    return true; }
    if (strcmp(s, "failed") == 0)  { *out = FCI_DIST_JOB_FAILED;  return true; }
    if (strcmp(s, "expired") == 0) { *out = FCI_DIST_JOB_EXPIRED; return true; }
    return false;
}

static bool dist_jget_str(const JsonValue *obj, const char *key, char *out,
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

static bool dist_jget_i64(const JsonValue *obj, const char *key, int64_t *out) {
    JsonValue *v = NULL;
    if (json_obj_get(obj, key, &v) != JSON_OK || !json_is_integer(v)) return false;
    return json_get_int(v, out) == JSON_OK;
}

fci_status_t fci_dist_sched_save(const fci_dist_sched_t *s, const char *path,
                                 int64_t now_ms, fci_err_t *err) {
    if (s == NULL || path == NULL || path[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "dist_sched_save: invalid arguments");
    }

    fci_mutex_lock(s->mu);
    size_t arena_cap = (size_t)s->job_count * 1024U + 16384U;
    JsonArena *ja = json_arena_create(NULL, arena_cap);
    if (ja == NULL) {
        fci_mutex_unlock(s->mu);
        return fci_err_set(err, FCI_ERR_NOMEM, "dist_sched_save: OOM arena");
    }
    JsonValue *root = json_make_object(ja);
    JsonValue *jobs = json_make_array(ja);
    JsonValue *tot  = json_make_object(ja);
    bool ok = (root != NULL && jobs != NULL && tot != NULL) &&
              json_obj_setz(root, ja, "version", json_make_int(ja, 1)) == JSON_OK &&
              json_obj_setz(root, ja, "saved_wall_ms",
                            json_make_int(ja, fci_wall_time_ms())) == JSON_OK &&
              json_obj_setz(root, ja, "next_job_id",
                            json_make_int(ja, (int64_t)s->next_job_id)) == JSON_OK &&
              json_obj_setz(tot, ja, "submitted",
                            json_make_int(ja, (int64_t)s->total_submitted)) == JSON_OK &&
              json_obj_setz(tot, ja, "dedup_hits",
                            json_make_int(ja, (int64_t)s->total_dedup_hits)) == JSON_OK &&
              json_obj_setz(tot, ja, "dispatched",
                            json_make_int(ja, (int64_t)s->total_dispatched)) == JSON_OK &&
              json_obj_setz(tot, ja, "completed",
                            json_make_int(ja, (int64_t)s->total_completed)) == JSON_OK &&
              json_obj_setz(tot, ja, "failed",
                            json_make_int(ja, (int64_t)s->total_failed)) == JSON_OK &&
              json_obj_setz(tot, ja, "expired",
                            json_make_int(ja, (int64_t)s->total_expired)) == JSON_OK &&
              json_obj_setz(tot, ja, "quota_rejected",
                            json_make_int(ja, (int64_t)s->total_quota_rejected)) == JSON_OK &&
              json_obj_setz(tot, ja, "queue_wait_ms",
                            json_make_int(ja, (int64_t)s->total_queue_wait_ms)) == JSON_OK &&
              json_obj_setz(tot, ja, "exec_ms",
                            json_make_int(ja, (int64_t)s->total_exec_ms)) == JSON_OK &&
              json_obj_setz(root, ja, "totals", tot) == JSON_OK;

    for (uint32_t i = 0U; ok && i < s->max_jobs; ++i) {
        const dist_job_t *j = &s->jobs[i];
        if (!j->used) continue;
        int64_t rem_ms = 0;
        int64_t age_ms = 0;
        if (j->state == FCI_DIST_JOB_PENDING || j->state == FCI_DIST_JOB_RUNNING) {
            rem_ms = (j->deadline_ms > now_ms) ? (j->deadline_ms - now_ms) : 0;
        } else if (j->has_finished) {
            age_ms = (now_ms > j->finished_ms) ? (now_ms - j->finished_ms) : 0;
        }
        JsonValue *jo = json_make_object(ja);
        JsonValue *ja_args = json_make_array(ja);
        if (jo == NULL || ja_args == NULL) {
            ok = false;
            break;
        }
        size_t off = 0U;
        while (off < (size_t)j->args_len) {
            const char *arg = j->args + off;
            size_t n = 0U;
            while (off + n < (size_t)j->args_len && arg[n] != '\0') n++;
            if (n == 0U || off + n >= (size_t)j->args_len ||
                json_arr_push(ja_args, ja, json_make_stringz(ja, arg)) != JSON_OK) {
                ok = false;
                break;
            }
            off += n + 1U;
        }
        if (!ok) break;
        const char *imode = j->input_mode[0] != '\0' ? j->input_mode : "preproc";
        ok = json_obj_setz(jo, ja, "id", json_make_int(ja, (int64_t)j->id)) == JSON_OK &&
             json_obj_setz(jo, ja, "state", json_make_stringz(ja, dist_state_str(j->state))) == JSON_OK &&
             json_obj_setz(jo, ja, "os", json_make_stringz(ja, j->caps.os)) == JSON_OK &&
             json_obj_setz(jo, ja, "arch", json_make_stringz(ja, j->caps.arch)) == JSON_OK &&
             json_obj_setz(jo, ja, "compiler_id", json_make_stringz(ja, j->caps.compiler_id)) == JSON_OK &&
             json_obj_setz(jo, ja, "target_triple", json_make_stringz(ja, j->caps.target_triple)) == JSON_OK &&
             json_obj_setz(jo, ja, "sysroot_hash", json_make_stringz(ja, j->caps.sysroot_hash)) == JSON_OK &&
             json_obj_setz(jo, ja, "request_key", json_make_stringz(ja, j->request_key)) == JSON_OK &&
             json_obj_setz(jo, ja, "input_key", json_make_stringz(ja, j->input_key)) == JSON_OK &&
             json_obj_setz(jo, ja, "object_key", json_make_stringz(ja, j->object_key)) == JSON_OK &&
             json_obj_setz(jo, ja, "stderr_key", json_make_stringz(ja, j->stderr_key)) == JSON_OK &&
             json_obj_setz(jo, ja, "lang", json_make_stringz(ja, j->lang)) == JSON_OK &&
             json_obj_setz(jo, ja, "input_mode", json_make_stringz(ja, imode)) == JSON_OK &&
             json_obj_setz(jo, ja, "entry_path", json_make_stringz(ja, j->entry_path)) == JSON_OK &&
             json_obj_setz(jo, ja, "args", ja_args) == JSON_OK &&
             json_obj_setz(jo, ja, "exit_code", json_make_int(ja, (int64_t)j->exit_code)) == JSON_OK &&
             json_obj_setz(jo, ja, "error", json_make_stringz(ja, j->error)) == JSON_OK &&
             json_obj_setz(jo, ja, "timeout_ms", json_make_int(ja, (int64_t)j->timeout_ms)) == JSON_OK &&
             json_obj_setz(jo, ja, "remaining_ms", json_make_int(ja, rem_ms)) == JSON_OK &&
             json_obj_setz(jo, ja, "age_ms", json_make_int(ja, age_ms)) == JSON_OK &&
             json_arr_push(jobs, ja, jo) == JSON_OK;
    }
    if (ok) {
        ok = (json_obj_setz(root, ja, "jobs", jobs) == JSON_OK);
    }

    char  *out_str = NULL;
    size_t out_len = 0U;
    char  *copy    = NULL;
    if (ok && json_write_arena(root, ja, &out_str, &out_len, NULL) == JSON_OK &&
        out_str != NULL) {
        copy = (char *)malloc(out_len + 1U);
        if (copy != NULL) {
            memcpy(copy, out_str, out_len);
            copy[out_len] = '\0';
        }
    }
    json_arena_destroy(ja);
    fci_mutex_unlock(s->mu);

    if (copy == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "dist_sched_save: serialize failed");
    }
    /* Never replace a loadable snapshot with one the loader would reject. */
    if (out_len > 16U * 1024U * 1024U) {
        free(copy);
        return fci_err_set(err, FCI_ERR_LIMIT,
                           "dist_sched_save: state exceeds maximum size");
    }
    fci_status_t wst = fci_write_file_atomic(path, copy, out_len, 0600U, err);
    free(copy);
    return wst;
}

fci_status_t fci_dist_sched_load(fci_dist_sched_t *s, const char *path,
                                 int64_t now_ms, fci_err_t *err) {
    if (s == NULL || path == NULL || path[0] == '\0' || now_ms < 0) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist_sched_load: invalid arguments");
    }
    uint8_t *raw = NULL;
    size_t   len = 0U;
    fci_status_t rst = fci_read_file(path, 16U * 1024U * 1024U, &raw, &len, err);
    if (rst != FCI_OK) return rst;

    JsonArena *ja = json_arena_create(NULL, len * 4U + 16384U);
    if (ja == NULL) {
        free(raw);
        return fci_err_set(err, FCI_ERR_NOMEM, "dist_sched_load: OOM arena");
    }
    JsonError je = JSON_OK;
    JsonValue *root = json_parse(ja, (const char *)raw, len, &je);
    free(raw);
    if (root == NULL || je != JSON_OK || !json_is_object(root)) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_PARSE, "dist_sched_load: malformed JSON");
    }

    int64_t version = 0;
    int64_t next_id = 0;
    JsonValue *jobs = NULL;
    if (!dist_jget_i64(root, "version", &version) || version != 1 ||
        !dist_jget_i64(root, "next_job_id", &next_id) || next_id < 1 ||
        json_obj_get(root, "jobs", &jobs) != JSON_OK || !json_is_array(jobs)) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_PARSE, "dist_sched_load: invalid state header");
    }

    uint32_t n_jobs = 0U;
    if (json_get_arr_len(jobs, &n_jobs) != JSON_OK || n_jobs > s->max_jobs) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_LIMIT, "dist_sched_load: too many persisted jobs");
    }

    dist_job_t *loaded = (dist_job_t *)calloc(s->max_jobs, sizeof(dist_job_t));
    char (*arg_buf)[FCI_DIST_ARG_CAP] =
        (char (*)[FCI_DIST_ARG_CAP])calloc(FCI_DIST_MAX_ARGS, FCI_DIST_ARG_CAP);
    if (loaded == NULL || arg_buf == NULL) {
        free(loaded);
        free(arg_buf);
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_NOMEM, "dist_sched_load: OOM");
    }

    int64_t saved_wall_ms = 0;
    int64_t downtime_ms   = 0;
    if (dist_jget_i64(root, "saved_wall_ms", &saved_wall_ms) && saved_wall_ms > 0) {
        int64_t cur_wall_ms = fci_wall_time_ms();
        if (cur_wall_ms > saved_wall_ms) {
            downtime_ms = cur_wall_ms - saved_wall_ms;
        }
    }

    uint32_t loaded_count = 0U;
    uint64_t max_seen_id  = (uint64_t)next_id - 1U;
    bool parse_ok = true;

    for (uint32_t i = 0U; i < n_jobs; ++i) {
        JsonValue *jo = NULL;
        if (json_arr_get(jobs, i, &jo) != JSON_OK || !json_is_object(jo)) {
            parse_ok = false;
            break;
        }
        int64_t id = 0, exit_code = 0, timeout_ms = 0, rem_ms = 0, age_ms = 0;
        char st_str[16];
        fci_dist_job_state_t jst = FCI_DIST_JOB_PENDING;
        dist_job_t tmp;
        memset(&tmp, 0, sizeof(tmp));

        bool opt_ok = true;
        JsonValue *opt_v = NULL;
        if (json_obj_get(jo, "target_triple", &opt_v) == JSON_OK) {
            opt_ok = dist_jget_str(jo, "target_triple", tmp.caps.target_triple,
                                   sizeof(tmp.caps.target_triple), true);
        }
        if (opt_ok && json_obj_get(jo, "sysroot_hash", &opt_v) == JSON_OK) {
            opt_ok = dist_jget_str(jo, "sysroot_hash", tmp.caps.sysroot_hash,
                                   sizeof(tmp.caps.sysroot_hash), true);
        }
        if (opt_ok && json_obj_get(jo, "stderr_key", &opt_v) == JSON_OK) {
            opt_ok = dist_jget_str(jo, "stderr_key", tmp.stderr_key,
                                   sizeof(tmp.stderr_key), true) &&
                     (tmp.stderr_key[0] == '\0' || fci_is_hex64(tmp.stderr_key));
        }

        bool ok = opt_ok &&
                  dist_jget_i64(jo, "id", &id) && id >= 1 &&
                  dist_jget_str(jo, "state", st_str, sizeof(st_str), false) &&
                  dist_parse_state(st_str, &jst) &&
                  dist_jget_str(jo, "os", tmp.caps.os, sizeof(tmp.caps.os), false) &&
                  dist_jget_str(jo, "arch", tmp.caps.arch, sizeof(tmp.caps.arch), false) &&
                  dist_jget_str(jo, "compiler_id", tmp.caps.compiler_id,
                                sizeof(tmp.caps.compiler_id), false) &&
                  dist_caps_valid(&tmp.caps) &&
                  dist_jget_str(jo, "request_key", tmp.request_key,
                                sizeof(tmp.request_key), false) &&
                  fci_is_hex64(tmp.request_key) &&
                  dist_jget_str(jo, "input_key", tmp.input_key,
                                sizeof(tmp.input_key), false) &&
                  fci_is_hex64(tmp.input_key) &&
                  dist_jget_str(jo, "object_key", tmp.object_key,
                                sizeof(tmp.object_key), true) &&
                  (tmp.object_key[0] == '\0' || fci_is_hex64(tmp.object_key)) &&
                  (jst != FCI_DIST_JOB_DONE || tmp.object_key[0] != '\0') &&
                  dist_jget_str(jo, "lang", tmp.lang, sizeof(tmp.lang), false) &&
                  dist_lang_ok(tmp.lang) &&
                  dist_jget_str(jo, "input_mode", tmp.input_mode,
                                sizeof(tmp.input_mode), false) &&
                  dist_jget_str(jo, "entry_path", tmp.entry_path,
                                sizeof(tmp.entry_path), true) &&
                  dist_input_mode_ok(tmp.lang, tmp.input_mode, tmp.entry_path) &&
                  dist_jget_i64(jo, "exit_code", &exit_code) &&
                  dist_jget_str(jo, "error", tmp.error, sizeof(tmp.error), true) &&
                  dist_jget_i64(jo, "timeout_ms", &timeout_ms) &&
                  timeout_ms >= 1 && timeout_ms <= (int64_t)FCI_DIST_MAX_JOB_TTL_MS &&
                  dist_jget_i64(jo, "remaining_ms", &rem_ms) &&
                  rem_ms >= 0 && rem_ms <= timeout_ms &&
                  dist_jget_i64(jo, "age_ms", &age_ms) && age_ms >= 0;

        if (!ok) {
            parse_ok = false;
            break;
        }
        /* Account for wall-clock downtime between save and load so stale jobs
         * expire rather than getting fresh deadlines after long outages. */
        if (downtime_ms > 0) {
            if (rem_ms > downtime_ms) {
                rem_ms -= downtime_ms;
            } else {
                rem_ms = 0;
            }
            if (age_ms <= INT64_MAX - downtime_ms) {
                age_ms += downtime_ms;
            } else {
                age_ms = INT64_MAX;
            }
        }
        if (tmp.entry_path[0] != '\0') {
            char canon[FCI_DIST_ENTRY_CAP];
            if (!fci_dist_archive_canonical_path(tmp.entry_path, canon, sizeof(canon))) {
                parse_ok = false;
                break;
            }
            (void)snprintf(tmp.entry_path, sizeof(tmp.entry_path), "%s", canon);
        }

        const char *arg_ptrs[FCI_DIST_MAX_ARGS];
        size_t argc = 0U;
        JsonValue *jargs = NULL;
        if (json_obj_get(jo, "args", &jargs) == JSON_OK) {
            uint32_t alen = 0U;
            if (!json_is_array(jargs) || json_get_arr_len(jargs, &alen) != JSON_OK ||
                alen > FCI_DIST_MAX_ARGS) {
                parse_ok = false;
                break;
            }
            for (uint32_t k = 0U; k < alen; ++k) {
                JsonValue *it = NULL;
                const char *as = NULL;
                uint32_t    an = 0U;
                if (json_arr_get(jargs, k, &it) != JSON_OK || !json_is_string(it) ||
                    json_get_string(it, &as, &an) != JSON_OK || as == NULL ||
                    an == 0U || an >= FCI_DIST_ARG_CAP) {
                    parse_ok = false;
                    break;
                }
                for (uint32_t c = 0U; c < an; ++c) {
                    if (as[c] == '\0') {
                        parse_ok = false;
                        break;
                    }
                }
                if (!parse_ok) break;
                memcpy(arg_buf[k], as, an);
                arg_buf[k][an] = '\0';
                arg_ptrs[k]    = arg_buf[k];
            }
            if (!parse_ok) break;
            argc = (size_t)alen;
        }
        if (!dist_pack_args(arg_ptrs, argc, &tmp.args, &tmp.args_len)) {
            parse_ok = false;
            break;
        }

        /* Compute the post-restart state before duplicate-key validation so an
         * already-expired job does not conflict with a fresh job for the same
         * request_key. */
        fci_dist_job_state_t eff_state = jst;
        if (jst == FCI_DIST_JOB_PENDING || jst == FCI_DIST_JOB_RUNNING) {
            if (rem_ms <= 0 || rem_ms > (int64_t)FCI_DIST_MAX_JOB_TTL_MS ||
                now_ms > INT64_MAX - rem_ms) {
                eff_state = FCI_DIST_JOB_EXPIRED;
            } else {
                eff_state = FCI_DIST_JOB_PENDING;
            }
        }

        /* Persisted terminal jobs past TTL are pruned during reload; jobs that
         * just expired because of restart downtime are retained for their
         * normal error reporting/lookup path. */
        if ((jst == FCI_DIST_JOB_DONE || jst == FCI_DIST_JOB_FAILED ||
             jst == FCI_DIST_JOB_EXPIRED) &&
            (uint64_t)age_ms > s->job_ttl_ms) {
            dist_free_job_args(&tmp);
            continue;
        }

        bool tmp_active_key = (eff_state == FCI_DIST_JOB_PENDING ||
                               eff_state == FCI_DIST_JOB_RUNNING ||
                               eff_state == FCI_DIST_JOB_DONE);
        for (uint32_t prev = 0U; prev < loaded_count; ++prev) {
            if (loaded[prev].id == (uint64_t)id) {
                dist_free_job_args(&tmp);
                parse_ok = false;
                break;
            }
            bool prev_active_key = (loaded[prev].state == FCI_DIST_JOB_PENDING ||
                                    loaded[prev].state == FCI_DIST_JOB_RUNNING ||
                                    loaded[prev].state == FCI_DIST_JOB_DONE);
            if (tmp_active_key && prev_active_key &&
                strcmp(loaded[prev].request_key, tmp.request_key) == 0) {
                dist_free_job_args(&tmp);
                parse_ok = false;
                break;
            }
        }
        if (!parse_ok) break;

        tmp.used       = true;
        tmp.id         = (uint64_t)id;
        tmp.exit_code  = (int)exit_code;
        tmp.timeout_ms = (uint32_t)timeout_ms;
        if (tmp.id > max_seen_id) max_seen_id = tmp.id;

        if (jst == FCI_DIST_JOB_PENDING || jst == FCI_DIST_JOB_RUNNING) {
            /* Re-queue interrupted RUNNING jobs as PENDING with remaining budget. */
            if (eff_state == FCI_DIST_JOB_EXPIRED) {
                tmp.state        = FCI_DIST_JOB_EXPIRED;
                tmp.submitted_ms = now_ms;
                tmp.deadline_ms  = now_ms;
                tmp.finished_ms  = now_ms;
                tmp.has_finished = true;
                (void)snprintf(tmp.error, sizeof(tmp.error), "expired during restart");
            } else {
                tmp.state        = FCI_DIST_JOB_PENDING;
                tmp.submitted_ms = now_ms;
                tmp.deadline_ms  = now_ms + rem_ms;
            }
        } else {
            tmp.state        = jst;
            tmp.submitted_ms = (now_ms > age_ms) ? (now_ms - age_ms) : 0;
            tmp.finished_ms  = (now_ms > age_ms) ? (now_ms - age_ms) : 0;
            tmp.deadline_ms  = tmp.finished_ms;
            tmp.has_finished = true;
        }
        loaded[loaded_count++] = tmp;
    }

    if (!parse_ok) {
        for (uint32_t i = 0U; i < loaded_count; ++i) {
            dist_free_job_args(&loaded[i]);
        }
        free(loaded);
        free(arg_buf);
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_PARSE, "dist_sched_load: invalid job record");
    }

    /* Optional cumulative metrics snapshot */
    uint64_t t_sub = 0U, t_dedup = 0U, t_disp = 0U, t_comp = 0U, t_fail = 0U;
    uint64_t t_exp = 0U, t_qrej = 0U, t_qwait = 0U, t_exec = 0U;
    JsonValue *tot = NULL;
    if (json_obj_get(root, "totals", &tot) == JSON_OK && json_is_object(tot)) {
        int64_t v = 0;
        if (dist_jget_i64(tot, "submitted", &v) && v >= 0)      t_sub   = (uint64_t)v;
        if (dist_jget_i64(tot, "dedup_hits", &v) && v >= 0)     t_dedup = (uint64_t)v;
        if (dist_jget_i64(tot, "dispatched", &v) && v >= 0)     t_disp  = (uint64_t)v;
        if (dist_jget_i64(tot, "completed", &v) && v >= 0)      t_comp  = (uint64_t)v;
        if (dist_jget_i64(tot, "failed", &v) && v >= 0)         t_fail  = (uint64_t)v;
        if (dist_jget_i64(tot, "expired", &v) && v >= 0)        t_exp   = (uint64_t)v;
        if (dist_jget_i64(tot, "quota_rejected", &v) && v >= 0) t_qrej  = (uint64_t)v;
        if (dist_jget_i64(tot, "queue_wait_ms", &v) && v >= 0)  t_qwait = (uint64_t)v;
        if (dist_jget_i64(tot, "exec_ms", &v) && v >= 0)        t_exec  = (uint64_t)v;
    }

    free(arg_buf);
    json_arena_destroy(ja);

    fci_mutex_lock(s->mu);
    for (uint32_t i = 0U; i < s->max_workers; ++i) {
        s->workers[i].used = 0U;
    }
    for (uint32_t i = 0U; i < s->max_jobs; ++i) {
        dist_free_job_args(&s->jobs[i]);
    }
    free(s->jobs);
    s->jobs                 = loaded;
    s->job_count            = loaded_count;
    s->next_job_id          = max_seen_id + 1U;
    s->total_submitted      = t_sub;
    s->total_dedup_hits     = t_dedup;
    s->total_dispatched     = t_disp;
    s->total_completed      = t_comp;
    s->total_failed         = t_fail;
    s->total_expired        = t_exp;
    s->total_quota_rejected = t_qrej;
    s->total_queue_wait_ms  = t_qwait;
    s->total_exec_ms        = t_exec;
    s->state_version++;
    fci_mutex_unlock(s->mu);
    return FCI_OK;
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
