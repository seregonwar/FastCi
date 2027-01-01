/* FastCi - Remote Content-Addressable Store (file://, native HTTP/1.1, HTTPS) + built-in server.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Pluggable adapter schemes (see fastci/remote_backend.h for full usage/auth/TLS notes):
 *   redis://[user[:password]@]host[:port][/prefix]
 *       RESP2 over plaintext TCP (GET/SET/DEL/EXISTS/PING, optional AUTH).
 *       Keys are `<prefix>/<kind>/<hex>`; `FASTCI_REDIS_PASSWORD` is an optional
 *       fallback when credentials are not in the URL. `rediss://` is rejected
 *       fail-closed because Redis TLS is not linked.
 *   s3://bucket[/prefix]?endpoint=http(s)://host[:port][&region=REGION]
 *       Path-style S3-compatible gateway (Bearer token via FASTCI_REMOTE_TOKEN /
 *       bearer_token). Objects map to `/<bucket>/<prefix>/<kind>/<hex>`.
 *       AWS SigV4 is not implemented (no portable SHA-256/HMAC in this repo), so
 *       AWS_ACCESS_KEY_ID/AWS_SECRET_ACCESS_KEY/AWS_SESSION_TOKEN are unused.
 *       http endpoints use the native socket transport; https endpoints use curl.
 *       `FASTCI_REMOTE_URL` is accepted by the CLI as an alias for FASTCI_REMOTE_CACHE.
 *
 * `signing_key` (FASTCI_REMOTE_SIGN_KEY) requires the HTTP/file sidecar MAC storage
 * and is rejected fail-closed for redis:// and s3:// adapters.
 */
#ifndef FCI_REMOTE_CAS_H
#define FCI_REMOTE_CAS_H

#include "fastci/cas.h"
#include "fastci/err.h"
#include "fastci/hash.h"
#include "fastci/types.h"

typedef struct fci_remote_cas fci_remote_cas_t;

typedef enum {
    FCI_REMOTE_NONE  = 0,
    FCI_REMOTE_FILE  = 1, /* file:///path (NFS / SMB / shared CI volume) */
    FCI_REMOTE_HTTP  = 2, /* http://host[:port][/prefix] (native C17 HTTP/1.1 sockets) */
    FCI_REMOTE_HTTPS = 3, /* https://host[:port][/prefix] (TLS via curl direct-exec) */
    FCI_REMOTE_REDIS = 4, /* redis://[user[:pass]@]host[:port][/prefix] (RESP2, plaintext) */
    FCI_REMOTE_S3    = 5  /* s3://bucket[/prefix]?endpoint=http(s)://host[:port] (gateway adapter) */
} fci_remote_scheme_t;

typedef struct {
    const char *url;          /* file://, http://, https://, redis://, or s3:// */
    const char *bearer_token; /* optional Authorization: Bearer token (or FASTCI_REMOTE_TOKEN) */
    const char *signing_key;  /* optional keyed-BLAKE3 action manifest MAC secret (or FASTCI_REMOTE_SIGN_KEY) */
    uint32_t    timeout_ms;   /* default 10000 ms */
    bool        read_only;    /* pull-only mode (ideal for untrusted PR builds) */
} fci_remote_cas_opts_t;

typedef struct {
    uint64_t hits;
    uint64_t misses;
    uint64_t uploads;
    uint64_t errors;
    uint64_t verified_downloads;
    uint64_t bytes_rx;
    uint64_t bytes_tx;
} fci_remote_cas_stats_t;

/* Open a Remote CAS handle. Returns NULL on invalid URL or OOM (sets err). */
fci_remote_cas_t *fci_remote_cas_open(const fci_remote_cas_opts_t *opts, fci_err_t *err);

/* Close handle and release resources. Safe on NULL. */
void fci_remote_cas_close(fci_remote_cas_t *rc);

/* Scheme and read-only inspection. */
fci_remote_scheme_t fci_remote_cas_scheme(const fci_remote_cas_t *rc);
bool                fci_remote_cas_is_read_only(const fci_remote_cas_t *rc);

/* Pull an action (meta JSON + BLAKE3-verified .slz archive) from remote into local `cas`.
 * Sets *hit_out = true when fetched and verified cleanly. Remote failures degrade gracefully
 * (returns FCI_OK with *hit_out = false and increments stats.errors). */
fci_status_t fci_remote_cas_fetch_action(fci_remote_cas_t *rc,
                                         const fci_cas_t *local_cas,
                                         const fci_digest_t *action_key,
                                         bool *hit_out);

/* Push a locally-committed action (.slz archive first, then meta JSON) to remote.
 * No-op when read_only is set. Degrades gracefully on transient network failure. */
void fci_remote_cas_push_action(fci_remote_cas_t *rc,
                                const fci_cas_t *local_cas,
                                const fci_digest_t *action_key);

/* Pull/push single content-addressed blobs (where key == BLAKE3(payload)). */
fci_status_t fci_remote_cas_fetch_blob(fci_remote_cas_t *rc,
                                       const fci_cas_t *local_cas,
                                       const fci_digest_t *key,
                                       bool *hit_out);

/* Like fetch_blob, but refuses blobs larger than max_bytes before committing
 * them to local CAS (max_bytes==0 uses the default per-kind cap). */
fci_status_t fci_remote_cas_fetch_blob_bounded(fci_remote_cas_t *rc,
                                               const fci_cas_t *local_cas,
                                               const fci_digest_t *key,
                                               uint64_t max_bytes,
                                               bool *hit_out);

void fci_remote_cas_push_blob(fci_remote_cas_t *rc,
                              const fci_cas_t *local_cas,
                              const fci_digest_t *key);

/* Same as push_blob but reports whether the remote accepted the blob.
 * read_only handles return FCI_OK (intentional no-op). */
fci_status_t fci_remote_cas_push_blob_checked(fci_remote_cas_t *rc,
                                              const fci_cas_t *local_cas,
                                              const fci_digest_t *key);

/* Pull/push compiler-cache action entries (`fastci cc` / `wrap` / `RUSTC_WRAPPER`).
 * Stores a small JSON manifest under `/ac/<cc_ac_key>` referencing content-addressed
 * payloads under `/blobs/<content_blake3>`, preserving strict BLAKE3-vs-key integrity
 * on every downloaded blob while keying actions by their compiler action digest. */
fci_status_t fci_remote_cas_fetch_cc_action(fci_remote_cas_t *rc,
                                            const fci_cas_t *local_cas,
                                            const fci_digest_t *action_key,
                                            const fci_digest_t *out_keys,
                                            size_t out_count,
                                            const bool *optional_outputs,
                                            const fci_digest_t *stdout_key,
                                            const fci_digest_t *stderr_key,
                                            bool *out_present,
                                            bool *hit_out);

void fci_remote_cas_push_cc_action(fci_remote_cas_t *rc,
                                   const fci_cas_t *local_cas,
                                   const fci_digest_t *action_key,
                                   const fci_digest_t *out_keys,
                                   const bool *out_present,
                                   size_t out_count,
                                   const fci_digest_t *stdout_key,
                                   const fci_digest_t *stderr_key);

/* Thread-safe telemetry snapshot. */
void fci_remote_cas_stats(fci_remote_cas_t *rc, fci_remote_cas_stats_t *out);

/* Lightweight reachability check (`GET /healthz` for HTTP/HTTPS, dir stat for file://).
 * Returns FCI_OK when reachable; populates optional RTT and detail string. */
fci_status_t fci_remote_cas_ping(fci_remote_cas_t *rc, uint64_t *rtt_ns_out,
                                 char *detail, size_t detail_cap);

/* Pure route parser/validator for Remote CAS URIs (`/ac/<hex64>`, `/cas/<hex64>`, `/blobs/<hex64>`). */
bool fci_remote_cas_validate_route(const char *uri,
                                   char *kind_out, size_t kind_cap,
                                   char *hex_out, size_t hex_cap);

/* Built-in lightweight multi-threaded HTTP/1.1 Remote CAS server (`fastci remote-serve`). */
typedef struct {
    const char *storage_dir;  /* local root storing ac/, cas/, blobs/ */
    const char *bind_host;    /* default "127.0.0.1" */
    uint16_t    port;         /* 0 = ephemeral OS-assigned port */
    const char *bearer_token; /* optional required read+write Bearer token */
    const char *read_token;   /* optional read-only Bearer token (GET/HEAD only; PUT -> 403) */
    const char *signing_key;  /* optional keyed-BLAKE3 secret enforcing X-FastCi-Action-Mac on PUT /ac */
    bool        read_only;    /* reject all PUT requests with 403 */
    uint32_t    workers;      /* worker pool threads (0 = auto, capped 1..64) */
    uint64_t    max_mb;       /* optional soft storage quota in MiB (0 = unlimited) */
    uint32_t    max_requests; /* 0 = serve indefinitely */
    uint32_t    timeout_ms;   /* per-request I/O deadline base (0 = default 5000 ms) */
    uint16_t   *bound_port_out; /* optional: receives actual bound port before accept loop */
    volatile int *ready_flag;   /* optional: set to 1 once listening */
    bool        quiet;        /* suppress startup stdout banner */
} fci_remote_serve_opts_t;

fci_status_t fci_remote_cas_serve(const fci_remote_serve_opts_t *opts, fci_err_t *err);

#endif /* FCI_REMOTE_CAS_H */
