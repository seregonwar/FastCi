/* FastCi - Critical-path parallel DAG scheduler with CPU/RAM budgets and CAS.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_SCHED_H
#define FCI_SCHED_H

#include "fastci/cas.h"
#include "fastci/err.h"
#include "fastci/hash.h"
#include "fastci/manifest.h"
#include "fastci/statcache.h"
#include "fastci/types.h"

typedef enum {
    FCI_JOB_PENDING = 0,
    FCI_JOB_RUNNING,
    FCI_JOB_OK,
    FCI_JOB_CACHED,
    FCI_JOB_FAILED,
    FCI_JOB_SKIPPED
} fci_job_state_t;

typedef struct {
    const char     *job_id;
    const char     *job_name;
    fci_job_state_t state;
    fci_digest_t    action_key;
    bool            has_action_key;
    int             exit_code;
    bool            timed_out;
    uint32_t        attempts;
    uint32_t        worker_id;
    uint64_t        start_offset_ns;
    uint64_t        duration_ns;
    uint64_t        saved_duration_ns;
    uint64_t        user_us;
    uint64_t        sys_us;
    uint64_t        peak_rss_kb;
    uint64_t        cache_archive_bytes;
    bool            remote_cached;
    char           *stdout_buf;
    size_t          stdout_len;
    char           *stderr_buf;
    size_t          stderr_len;
    char            error_msg[256];
    char            opaque_reason[256]; /* why the step was marked uncacheable/opaque */
} fci_job_run_t;

typedef struct {
    uint32_t    max_workers;   /* 0 = auto (logical CPU count) */
    uint64_t    max_ram_mb;    /* 0 = auto (80% of system RAM) */
    bool                   use_cache;        /* default true */
    bool                   no_stat_cache;    /* disable persistent statcache */
    bool                   has_verify_inputs;/* override pipeline verify_inputs */
    fci_statcache_verify_t verify_inputs;    /* fast | sample | strict */
    const char            *remote_cache_url; /* override pipeline/env remote CAS URL */
    const char            *remote_token;     /* optional bearer token */
    const char            *remote_sign_key;  /* optional action manifest MAC secret */
    bool                   remote_read_only; /* disable remote pushes */
    bool                   fail_fast;        /* default true */
    bool        verbose;
    bool        dry_run;
    const char *only_target;   /* optional: run only this job and its transitive deps */
    const char *cache_dir;     /* override pipeline cache_dir */
} fci_sched_opts_t;

typedef struct {
    fci_job_run_t *runs;
    size_t         count;
    uint64_t       total_wall_ns;
    uint64_t       total_cpu_ns;
    uint64_t       saved_wall_ns;
    uint64_t       self_peak_rss_kb;
    uint64_t       max_job_rss_kb;
    uint64_t       statcache_hits;
    uint64_t       statcache_misses;
    uint64_t       statcache_verified_hits;
    uint64_t       statcache_tamper_detected;
    uint64_t       remote_hits;
    uint64_t       remote_misses;
    uint64_t       remote_uploads;
    uint64_t       remote_errors;
    uint64_t       remote_bytes_rx;
    uint64_t       remote_bytes_tx;
    uint32_t       direct_spawns;
    uint32_t       jobs_passed;
    uint32_t       jobs_cached;
    uint32_t       jobs_failed;
    uint32_t       jobs_skipped;
    uint32_t       workers_used;
    bool           success;
} fci_run_summary_t;

fci_status_t fci_sched_run(const fci_pipeline_t *pipeline,
                           const fci_sched_opts_t *opts,
                           fci_run_summary_t *summary,
                           fci_err_t *err);

void fci_run_summary_free(fci_run_summary_t *summary);

const char *fci_job_state_str(fci_job_state_t st);

#endif /* FCI_SCHED_H */
