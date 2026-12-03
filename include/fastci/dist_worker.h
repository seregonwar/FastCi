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

typedef enum {
    FCI_DIST_SANDBOX_AUTO   = 0, /* bwrap+rlimits on Linux if available, else rlimits/Job Object */
    FCI_DIST_SANDBOX_OFF    = 1, /* clean env + scratch dir only */
    FCI_DIST_SANDBOX_RLIMIT = 2, /* OS rlimits/no_new_privs or Windows Job Object only */
    FCI_DIST_SANDBOX_BWRAP  = 3  /* require Linux bubblewrap + rlimits (fail if absent) */
} fci_dist_sandbox_mode_t;

typedef struct {
    /* All string pointers must remain valid for the whole worker_run call. */
    const char *scheduler_url;   /* http://host:port */
    const char *scheduler_token; /* required */
    const char *cas_url;         /* file://, http:// or https:// Remote CAS */
    const char *cas_token;       /* optional */
    const char *worker_id;       /* stable, [A-Za-z0-9._-], < 64 bytes */
    const char *compiler_path;   /* trusted absolute path; never client-chosen */
    const char *compiler_id;     /* BLAKE3 hex from fci_dist_compiler_id / toolchain_id */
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

    /* Phase 3: OS sandboxing and extended toolchain identity (all optional). */
    fci_dist_sandbox_mode_t sandbox_mode;      /* default FCI_DIST_SANDBOX_AUTO */
    const char             *bwrap_path;        /* default "bwrap" */
    uint64_t                sandbox_mem_bytes; /* 0 = uncapped (opt-in AS/Job limit) */
    uint32_t                sandbox_max_procs; /* 0 = default (64 on Windows Job) */
    const char             *toolchain_tag;     /* optional extra capability tag */
    bool                    include_binary_hash; /* include compiler binary BLAKE3 */
    const char             *target_triple;     /* optional target triple (e.g. x86_64-linux-gnu) */
    const char             *sysroot_hash;      /* optional 64-hex sysroot/SDK hash */
} fci_dist_worker_opts_t;

/* Blocking worker loop. Registers, starts `slots` job threads and a heartbeat
 * thread, and returns when ctl is stopped. */
fci_status_t fci_dist_worker_run(const fci_dist_worker_opts_t *opts, fci_err_t *err);

/* BLAKE3 of compiler basename and normalized version output (`--version`,
 * `rustc -vV`, or MSVC `cl` banner). Client and worker must match. */
fci_status_t fci_dist_compiler_id(const char *compiler_path,
                                  char out[FCI_DIST_COMPILER_ID_CAP],
                                  fci_err_t *err);

/* Extended toolchain capability fingerprint. Delegates to fci_dist_compiler_id
 * when toolchain_tag is empty and include_binary_hash is false; otherwise folds
 * in toolchain_tag and/or the BLAKE3 digest of compiler_path. */
fci_status_t fci_dist_toolchain_id(const char *compiler_path,
                                   const char *toolchain_tag,
                                   bool include_binary_hash,
                                   char out[FCI_DIST_COMPILER_ID_CAP],
                                   fci_err_t *err);

/* Probe whether Linux bubblewrap (bwrap) works in the current environment.
 * Always returns false on non-Linux platforms. */
bool fci_dist_worker_bwrap_available(const char *bwrap_path);

/* Defense-in-depth strict allowlist for forwarded code-generation flags.
 * `fci_dist_worker_arg_safe` validates C/C++ flags in preproc mode.
 * `fci_dist_worker_arg_safe_for_lang` validates flags for "c", "c++",
 * "msvc-c", "msvc-c++", or "rust" in preproc mode.
 * `fci_dist_worker_arg_safe_ex` additionally validates archive-only relative
 * include/define flags when `input_mode` is "archive". Exposed for tests. */
bool fci_dist_worker_arg_safe(const char *arg);
bool fci_dist_worker_arg_safe_for_lang(const char *lang, const char *arg);
bool fci_dist_worker_arg_safe_ex(const char *lang, const char *input_mode,
                                 const char *arg);

/* Defense-in-depth scanner for preprocessed source (`input.i`). Rejects raw
 * `#include`/`#embed`/`#import` directives and inline assembly templates that
 * invoke `.incbin`, `.include`, `.macro`, `.altmacro`, or non-literal `asm(...)`
 * expressions. Exposed for tests. */
bool fci_dist_worker_input_safe(const uint8_t *buf, size_t len);

/* Defense-in-depth scanner for archive-mode source files (C/C++/MSVC or Rust).
 * Rejects escaping include paths (`..`, leading `/`/`\`, drive letters),
 * `#embed`/`#include_next`, forbidden inline-asm directives, and unsafe Rust
 * compile-time file inclusion (`include!`/`include_str!`/`include_bytes!`,
 * `#[path = ...]`, `global_asm!`/`naked_asm!`). Exposed for tests. */
bool fci_dist_worker_archive_source_safe(const uint8_t *buf, size_t len,
                                         bool is_rust);

#endif /* FCI_DIST_WORKER_H */
