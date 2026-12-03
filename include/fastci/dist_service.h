/* FastCi - Distributed compilation scheduler HTTP service.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 *
 * Thin authenticated adapter over fci_dist_sched_*. The service never compiles
 * and never touches artifacts: clients/workers exchange CAS keys only.
 */
#ifndef FCI_DIST_SERVICE_H
#define FCI_DIST_SERVICE_H

#include "fastci/dist_http.h"
#include "fastci/types.h"

typedef struct {
    const char *bind_host;          /* default "127.0.0.1" */
    uint16_t    port;               /* 0 = ephemeral */
    const char *bearer_token;       /* required, non-empty */
    uint32_t    max_jobs;           /* 0 = default */
    uint32_t    max_workers;        /* 0 = default */
    uint64_t    job_ttl_ms;         /* 0 = default */
    uint64_t    worker_ttl_ms;      /* 0 = default */
    uint32_t    reaper_interval_ms; /* 0 = 250 */
    const char *state_file;         /* optional path for atomic scheduler persistence */
    uint32_t    save_interval_ms;   /* 0 = 2000 when state_file is set */
    uint32_t    max_pending_jobs;   /* 0 = unlimited */
    uint32_t    max_running_jobs;   /* 0 = unlimited */
    uint32_t    max_slots_per_worker; /* 0 = service cap (64) */
    uint32_t    max_jobs_per_worker;  /* 0 = unlimited */
    fci_dist_http_ctl_t *ctl;       /* optional stop/readiness block */
    bool        quiet;
} fci_dist_service_opts_t;

/* Blocking scheduler service. Returns when ctl is stopped or the listener
 * fails. All routes except GET /healthz require a bearer token. */
fci_status_t fci_dist_service_serve(const fci_dist_service_opts_t *opts,
                                    fci_err_t *err);

#endif /* FCI_DIST_SERVICE_H */
