/* FastCi - Distributed compilation scheduler core.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This module is transport-independent on purpose: the HTTP scheduler will be
 * a thin adapter over these state transitions. Time is injected (now_ms) so
 * timeout/expiry behavior is deterministic in tests. All public functions are
 * thread-safe; next_job returns a copy, never an internal pointer.
 */
#ifndef FCI_DIST_SCHED_H
#define FCI_DIST_SCHED_H

#include "fastci/err.h"
#include "fastci/types.h"

#define FCI_DIST_MAX_WORKERS      256U
#define FCI_DIST_MAX_JOBS         4096U
#define FCI_DIST_MAX_JOB_TTL_MS   (24ULL * 60ULL * 60ULL * 1000ULL)
#define FCI_DIST_WORKER_ID_CAP    64U
#define FCI_DIST_PLATFORM_CAP     16U
#define FCI_DIST_TRIPLE_CAP       64U
#define FCI_DIST_COMPILER_ID_CAP  65U
#define FCI_DIST_KEY_CAP          65U
#define FCI_DIST_ERROR_CAP        160U
#define FCI_DIST_LANG_CAP         16U
#define FCI_DIST_INPUT_MODE_CAP   16U
#define FCI_DIST_ENTRY_CAP        256U
#define FCI_DIST_MAX_ARGS         64U
#define FCI_DIST_ARG_CAP          512U
#define FCI_DIST_ARGS_BYTES       8192U

typedef enum {
    FCI_DIST_OK = 0,
    FCI_DIST_NO_JOB,          /* no matching pending job for this worker */
    FCI_DIST_NOT_FOUND,
    FCI_DIST_BAD_STATE,       /* result for a job not running on this worker */
    FCI_DIST_QUEUE_FULL,
    FCI_DIST_INVAL,           /* bad id/key/capability */
    FCI_DIST_WORKER_UNKNOWN,
    FCI_DIST_DUPLICATE,       /* result already committed */
    FCI_DIST_EXPIRED,         /* job/worker deadline elapsed */
    FCI_DIST_QUOTA_EXCEEDED   /* pending/slot/worker quota exceeded */
} fci_dist_rc_t;

typedef enum {
    FCI_DIST_JOB_PENDING = 0,
    FCI_DIST_JOB_RUNNING,
    FCI_DIST_JOB_DONE,
    FCI_DIST_JOB_FAILED,
    FCI_DIST_JOB_EXPIRED
} fci_dist_job_state_t;

typedef struct {
    char os[FCI_DIST_PLATFORM_CAP];
    char arch[FCI_DIST_PLATFORM_CAP];
    char compiler_id[FCI_DIST_COMPILER_ID_CAP]; /* BLAKE3 hex of toolchain */
    char target_triple[FCI_DIST_TRIPLE_CAP];    /* optional target triple */
    char sysroot_hash[FCI_DIST_KEY_CAP];        /* optional 64-hex sysroot/SDK hash */
} fci_dist_caps_t;

typedef struct {
    uint64_t id;
    fci_dist_job_state_t state;
    char request_key[FCI_DIST_KEY_CAP];
    char input_key[FCI_DIST_KEY_CAP];
    char object_key[FCI_DIST_KEY_CAP];
    char stderr_key[FCI_DIST_KEY_CAP];        /* optional 64-hex remote stderr blob */
    char lang[FCI_DIST_LANG_CAP];
    char input_mode[FCI_DIST_INPUT_MODE_CAP]; /* "preproc" or "archive" */
    char entry_path[FCI_DIST_ENTRY_CAP];      /* safe relative entry for "archive" */
    char args[FCI_DIST_ARGS_BYTES];           /* NUL-separated, args_len bytes */
    uint32_t args_len;
    int  exit_code;
    char error[FCI_DIST_ERROR_CAP];
    uint32_t timeout_ms;
    int64_t submitted_ms;
    int64_t deadline_ms;
} fci_dist_job_view_t;

typedef struct {
    uint32_t max_pending_jobs;     /* 0 = unlimited (up to max_jobs) */
    uint32_t max_running_jobs;     /* 0 = unlimited */
    uint32_t max_slots_per_worker; /* 0 = unlimited */
    uint32_t max_jobs_per_worker;  /* 0 = unlimited (effective cap min(slots, max)) */
} fci_dist_quotas_t;

typedef struct {
    char            worker_id[FCI_DIST_WORKER_ID_CAP];
    fci_dist_caps_t caps;
    uint32_t        slots;
    uint32_t        used;
    int64_t         last_seen_ms;
    uint64_t        jobs_dispatched;
    uint64_t        jobs_completed;
    uint64_t        jobs_failed;
    uint64_t        jobs_expired;
    uint64_t        total_exec_ms;
} fci_dist_worker_stats_t;

typedef struct {
    uint32_t active_workers;
    uint32_t total_slots;
    uint32_t used_slots;
    uint32_t jobs_pending;
    uint32_t jobs_running;
    uint32_t jobs_done;
    uint32_t jobs_failed;
    uint32_t jobs_expired;
    uint64_t total_submitted;
    uint64_t total_dedup_hits;
    uint64_t total_dispatched;
    uint64_t total_completed;
    uint64_t total_failed;
    uint64_t total_expired;
    uint64_t total_quota_rejected;
    uint64_t total_queue_wait_ms;
    uint64_t total_exec_ms;
} fci_dist_sched_stats_t;

typedef struct fci_dist_sched fci_dist_sched_t;

/* Compute the idempotency key for a compile request. It binds capabilities,
 * language, preprocessed input and every forwarded argument so a retry cannot
 * collide with a different job. Lowercase hex BLAKE3-256. */
void fci_dist_request_key(const fci_dist_caps_t *caps, const char *lang,
                          const char *input_key, const char *const *args,
                          size_t argc, char out[FCI_DIST_KEY_CAP]);

/* Extended idempotency key supporting input_mode ("preproc" or "archive") and
 * entry_path. When input_mode is NULL/"preproc" and entry_path is empty, this
 * produces the exact same v2 digest as fci_dist_request_key. */
void fci_dist_request_key_v3(const fci_dist_caps_t *caps, const char *lang,
                             const char *input_mode, const char *entry_path,
                             const char *input_key, const char *const *args,
                             size_t argc, char out[FCI_DIST_KEY_CAP]);

/* max_jobs/max_workers 0 = defaults; job_ttl_ms/worker_ttl_ms 0 = defaults. */
fci_status_t fci_dist_sched_create(uint32_t max_jobs, uint32_t max_workers,
                                   uint64_t job_ttl_ms, uint64_t worker_ttl_ms,
                                   fci_dist_sched_t **out, fci_err_t *err);
void fci_dist_sched_destroy(fci_dist_sched_t *s);

/* Raise the next job id high-water mark (for example to a time/random-based
 * epoch) so a restarted service does not reuse ids from a previous run. */
void fci_dist_sched_seed_ids(fci_dist_sched_t *s, uint64_t next_id);

fci_dist_rc_t fci_dist_sched_set_quotas(fci_dist_sched_t *s,
                                        const fci_dist_quotas_t *quotas);
fci_dist_rc_t fci_dist_sched_get_quotas(const fci_dist_sched_t *s,
                                        fci_dist_quotas_t *out);

/* Idempotent by request_key: submitting the same key while it is pending or
 * running returns the existing job id with FCI_DIST_OK. The full request
 * (capability, language, input, args) must match; a key collision with
 * different fields returns FCI_DIST_INVAL. */
fci_dist_rc_t fci_dist_sched_submit(fci_dist_sched_t *s, const fci_dist_caps_t *caps,
                                    const char *request_key, const char *input_key,
                                    uint32_t timeout_ms, int64_t now_ms,
                                    uint64_t *job_id_out);

/* Full submit used by the HTTP service and worker path (input_mode="preproc"). */
fci_dist_rc_t fci_dist_sched_submit_ex(fci_dist_sched_t *s,
                                       const fci_dist_caps_t *caps,
                                       const char *lang,
                                       const char *request_key,
                                       const char *input_key,
                                       const char *const *args, size_t argc,
                                       uint32_t timeout_ms, int64_t now_ms,
                                       uint64_t *job_id_out);

/* Submit with explicit input_mode ("preproc" or "archive") and archive entry_path. */
fci_dist_rc_t fci_dist_sched_submit_v2(fci_dist_sched_t *s,
                                       const fci_dist_caps_t *caps,
                                       const char *lang,
                                       const char *input_mode,
                                       const char *entry_path,
                                       const char *request_key,
                                       const char *input_key,
                                       const char *const *args, size_t argc,
                                       uint32_t timeout_ms, int64_t now_ms,
                                       uint64_t *job_id_out);
fci_dist_rc_t fci_dist_sched_register_worker(fci_dist_sched_t *s, const char *worker_id,
                                             const fci_dist_caps_t *caps,
                                             uint32_t slots, int64_t now_ms);
fci_dist_rc_t fci_dist_sched_heartbeat(fci_dist_sched_t *s, const char *worker_id,
                                       int64_t now_ms);
fci_dist_rc_t fci_dist_sched_next_job(fci_dist_sched_t *s, const char *worker_id,
                                      int64_t now_ms, fci_dist_job_view_t *out);
fci_dist_rc_t fci_dist_sched_complete(fci_dist_sched_t *s, const char *worker_id,
                                      uint64_t job_id, const char *object_key,
                                      int exit_code, int64_t now_ms);
fci_dist_rc_t fci_dist_sched_complete_ex(fci_dist_sched_t *s, const char *worker_id,
                                         uint64_t job_id, const char *object_key,
                                         const char *stderr_key,
                                         int exit_code, int64_t now_ms);
/* Same as complete_ex/fail, but also require the result to carry the job's
 * request_key so a stale result from an earlier run cannot complete a newer
 * job that happens to reuse the same numeric id. */
fci_dist_rc_t fci_dist_sched_complete_key(fci_dist_sched_t *s, const char *worker_id,
                                          uint64_t job_id, const char *request_key,
                                          const char *object_key, const char *stderr_key,
                                          int exit_code, int64_t now_ms);
fci_dist_rc_t fci_dist_sched_fail_key(fci_dist_sched_t *s, const char *worker_id,
                                      uint64_t job_id, const char *request_key,
                                      const char *reason, int64_t now_ms);
fci_dist_rc_t fci_dist_sched_fail(fci_dist_sched_t *s, const char *worker_id,
                                  uint64_t job_id, const char *reason, int64_t now_ms);
fci_dist_rc_t fci_dist_sched_get(const fci_dist_sched_t *s, uint64_t job_id,
                                 int64_t now_ms, fci_dist_job_view_t *out);

/* Expire pending/running jobs and stale workers. Safe to call from a timer. */
fci_dist_rc_t fci_dist_sched_reap(fci_dist_sched_t *s, int64_t now_ms,
                                  uint32_t *jobs_expired_out,
                                  uint32_t *workers_expired_out);

/* Observability: scheduler totals and per-worker metrics snapshots. */
fci_dist_rc_t fci_dist_sched_stats(const fci_dist_sched_t *s,
                                   fci_dist_sched_stats_t *out);
fci_dist_rc_t fci_dist_sched_worker_stats(const fci_dist_sched_t *s,
                                          fci_dist_worker_stats_t *out,
                                          size_t cap, size_t *count_out);

/* State persistence across restarts. RUNNING jobs are re-queued as PENDING on
 * reload with their remaining deadline budget; terminal jobs keep their
 * remaining TTL for idempotent lookups. Monotonic version tracks mutations. */
uint64_t     fci_dist_sched_state_version(const fci_dist_sched_t *s);
fci_status_t fci_dist_sched_save(const fci_dist_sched_t *s, const char *path,
                                 int64_t now_ms, fci_err_t *err);
fci_status_t fci_dist_sched_load(fci_dist_sched_t *s, const char *path,
                                 int64_t now_ms, fci_err_t *err);

uint32_t fci_dist_sched_worker_count(const fci_dist_sched_t *s);
uint32_t fci_dist_sched_job_count(const fci_dist_sched_t *s);

#endif /* FCI_DIST_SCHED_H */
