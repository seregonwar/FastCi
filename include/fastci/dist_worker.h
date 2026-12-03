/* FastCi - Distributed compilation worker.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 *
 * The worker is deliberately small: register capabilities, poll the scheduler,
 * fetch the preprocessed source from Remote CAS, run the configured compiler
 * in a fresh job directory, push the object back and report the result. Any
 * failure is reported to the scheduler; the client always falls back locally.
 */
#ifndef FCI_DIST_WORKER_H
#define FCI_DIST_WORKER_H

#include "fastci/dist_http.h"
#include "fastci/dist_sched.h"
#include "fastci/types.h"

typedef struct {
    /* All string pointers must remain valid for the whole worker_run call. */
    const char *scheduler_url;   /* http://host:port */
    const char *scheduler_token; /* required */
    const char *cas_url;         /* file://, http:// or https:// Remote CAS */
    const char *cas_token;       /* optional */
    const char *worker_id;       /* stable, [A-Za-z0-9._-], < 64 bytes */
    const char *compiler_path;   /* trusted absolute path; never client-chosen */
    const char *compiler_id;     /* BLAKE3 hex from fci_dist_compiler_id */
    const char *os;              /* default fci_os_host_name() */
    const char *arch;            /* default fci_os_arch_name() */
    const char *work_root;       /* scratch root; default .fastci-dist */
    uint32_t    slots;           /* parallel jobs, 1..32 */
    uint32_t    poll_interval_ms;/* idle poll, default 250 */
    uint64_t    max_input_bytes; /* default 64 MiB */
    uint64_t    max_object_bytes;/* default 256 MiB */
    uint32_t    http_timeout_ms; /* default 10000 */
    fci_dist_http_ctl_t *ctl;    /* required to stop the worker */
    bool        quiet;
} fci_dist_worker_opts_t;

/* Blocking worker loop. Registers, starts `slots` job threads and a heartbeat
 * thread, and returns when ctl is stopped. */
fci_status_t fci_dist_worker_run(const fci_dist_worker_opts_t *opts, fci_err_t *err);

/* BLAKE3 of compiler basename and normalized `--version` output. The client
 * and worker must produce the same value for a distributed job to match. */
fci_status_t fci_dist_compiler_id(const char *compiler_path,
                                  char out[FCI_DIST_COMPILER_ID_CAP],
                                  fci_err_t *err);

/* Defense-in-depth strict allowlist for forwarded code-generation flags.
 * Returns false for any flag not explicitly permitted (blocking response files,
 * driver-mode switches, plugins, sidecar outputs, and preprocessor/linker flags).
 * Exposed for tests. */
bool fci_dist_worker_arg_safe(const char *arg);

/* Defense-in-depth scanner for preprocessed source (`input.i`). Rejects raw
 * `#include`/`#embed`/`#import` directives and inline assembly templates that
 * invoke `.incbin`, `.include`, `.macro`, `.altmacro`, or non-literal `asm(...)`
 * expressions. Exposed for tests. */
bool fci_dist_worker_input_safe(const uint8_t *buf, size_t len);

#endif /* FCI_DIST_WORKER_H */
