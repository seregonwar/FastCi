/* FastCi - distributed compilation client (fastci cc miss path).
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 *
 * The client preprocesses a C/C++ translation unit locally, uploads the
 * preprocessed source to Remote CAS, submits a scheduler job, waits for a
 * worker result and installs the object only after BLAKE3 verification. Any
 * failure returns a non-OK status; the caller must then compile locally.
 */
#ifndef FCI_DIST_CLIENT_H
#define FCI_DIST_CLIENT_H

#include "fastci/dist_sched.h"
#include "fastci/hash.h"
#include "fastci/types.h"

typedef struct {
    const char *scheduler_url;   /* http://host:port */
    const char *scheduler_token; /* required */
    const char *cas_url;         /* Remote CAS URL */
    const char *cas_token;       /* optional */
    const char *compiler_path;   /* argv[0] of the compile command */
    const char *compiler_id;     /* optional; computed when NULL */
    const char *os;              /* default fci_os_host_name() */
    const char *arch;            /* default fci_os_arch_name() */
    const char *work_root;       /* local CAS/temp root; required */
    uint32_t    timeout_ms;      /* total distributed budget, default 30000 */
    uint32_t    job_timeout_ms;  /* worker compile budget, default 120000 */
    uint32_t    http_timeout_ms; /* default 5000 */
    bool        verbose;
    /* Phase 2/3 optional settings (zero-initialized defaults preserve Phase 1). */
    const char *toolchain_tag;       /* optional extra capability tag */
    bool        include_binary_hash; /* fold compiler binary BLAKE3 into ID */
    bool        use_archive;         /* pack CAS archive instead of local -E */
    const char *target_triple;       /* optional target triple capability */
    const char *sysroot_hash;        /* optional 64-hex sysroot/SDK hash */
} fci_dist_client_opts_t;

typedef struct {
    const char *const *argv;
    size_t             argc;
    const char *src_file;
    const char *obj_file;
    const char *lang; /* "c", "c++", "msvc-c", "msvc-c++", or "rust" */
    /* Optional ccache action key: the verified object bytes are also stored in
     * the local CAS under this key, without reopening obj_file as a path. */
    const fci_digest_t *cache_key;
    /* Optional project root for archive mode (defaults to current working dir). */
    const char *archive_root;
    /* Optional output buffers to receive remote compiler stderr warnings
     * (caller owns *stderr_out and frees it). */
    uint8_t **stderr_out;
    size_t   *stderr_len_out;
} fci_dist_client_req_t;

/* Returns FCI_OK only when obj_file was installed and verified. */
fci_status_t fci_dist_client_compile(const fci_dist_client_opts_t *opts,
                                     const fci_dist_client_req_t *req,
                                     fci_err_t *err);

/* Parse a compiler command line into forwarded code-generation flags. Returns
 * false (distribution must be skipped) for unsupported/uncacheable arguments.
 * Exposed for tests. */
bool fci_dist_client_forward_args(const char *const *argv, size_t argc,
                                  const char *src_file, const char *obj_file,
                                  const char *args_out[], size_t args_cap,
                                  size_t *argc_out);

/* Multi-language + archive-aware argument normalizer/forwarder. Writes normalized
 * single-token flags into `storage` and stores pointers in `args_out`. */
bool fci_dist_client_forward_args_for_lang(const char *lang, bool archive_mode,
                                           const char *const *argv, size_t argc,
                                           const char *src_file, const char *obj_file,
                                           char storage[][FCI_DIST_ARG_CAP],
                                           const char *args_out[], size_t args_cap,
                                           size_t *argc_out);

/* Conservative language decision for a compiler driver and source file. */
const char *fci_dist_client_lang(const char *compiler, const char *src_file);

#endif /* FCI_DIST_CLIENT_H */
