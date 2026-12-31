/* FastCi - Pluggable Remote CAS backend adapters (Redis RESP2, S3-compatible gateway).
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Built-in file://, http:// and https:// remain implemented by remote_cas.c.
 * Additional schemes are registered here through a small vtable so a new backend
 * only needs an ops entry + URL parser/transport in one module.
 *
 * Supported adapter URLs:
 *
 *   redis://[user[:password]@]host[:port][/prefix]
 *     Minimal RESP2 over plaintext TCP (GET/SET/DEL/EXISTS/PING + optional AUTH).
 *     Values are binary-safe bulk strings; keys are `<prefix>/<kind>/<hex>`
 *     (or `<kind>/<hex>` when the prefix is empty). Userinfo is percent-decoded.
 *     `FASTCI_REDIS_PASSWORD` (and optional `FASTCI_REDIS_USERNAME`) are used when
 *     the URL carries no credentials. TLS is NOT linked for Redis: `rediss://`
 *     is rejected fail-closed; use redis:// only on a trusted network or through
 *     a TLS tunnel (stunnel/SSH/etc.).
 *
 *   s3://bucket[/prefix]?endpoint=http(s)://host[:port][&region=REGION]
 *     Path-style S3-compatible gateway adapter. Objects map to
 *     `/<bucket>/<prefix>/<kind>/<hex>` (no extension); supports GET, PUT, HEAD,
 *     DELETE and HEAD-bucket ping. `endpoint` is required unless
 *     `FASTCI_S3_ENDPOINT` is set; http:// uses the native C17 socket transport
 *     and https:// uses the system `curl` binary (same policy as https:// CAS).
 *     Authentication is optional `Authorization: Bearer <token>` from
 *     fci_remote_backend_opts_t.bearer_token / FASTCI_REMOTE_TOKEN.
 *     AWS SigV4 is intentionally NOT implemented: this repository has no
 *     portable SHA-256/HMAC implementation, so AWS_ACCESS_KEY_ID /
 *     AWS_SECRET_ACCESS_KEY / AWS_SESSION_TOKEN are not used and native AWS S3
 *     endpoints will respond 403. Point `endpoint` at a gateway that accepts the
 *     Bearer token (or an isolated trusted endpoint). `region` is accepted and
 *     validated for URL compatibility but is not used without SigV4.
 *     Unknown query options and non-path-style options are rejected fail-closed.
 *
 * Manifest signing (`FASTCI_REMOTE_SIGN_KEY`) relies on the HTTP server's
 * `.json.mac` sidecar/header persistence and is not supported by these adapters
 * (remote_cas_open rejects that combination); payload BLAKE3 verification still
 * applies to every downloaded archive/manifest/blob in remote_cas.c.
 *
 * Both adapters use a fresh TCP connection per operation (the built-in HTTP
 * keep-alive pool is not used), with absolute monotonic send/recv deadlines via
 * fci_sock_*_deadline, the same throughput-scaled timeout budget and 16 MiB /
 * 256 MiB object caps as the built-in HTTP CAS, and exclusive temp-file staging
 * (failed/oversized downloads are removed before returning; local CAS commit
 * only happens after BLAKE3 verification). Missing objects are clean misses
 * (Redis nil / HTTP 404), not errors.
 */
#ifndef FCI_REMOTE_BACKEND_H
#define FCI_REMOTE_BACKEND_H

#include "fastci/err.h"
#include "fastci/remote_cas.h"
#include "fastci/types.h"

typedef struct fci_remote_backend fci_remote_backend_t;

typedef struct {
    const char *bearer_token; /* optional Bearer token (FASTCI_REMOTE_TOKEN fallback) */
    uint32_t    timeout_ms;   /* base deadline, 0 => default 10000 ms */
    bool        read_only;    /* reject mutations when true */
} fci_remote_backend_opts_t;

typedef struct {
    const char *kind;         /* "ac", "cas" or "blobs" */
    const char *hex;          /* 64 lowercase hex digest */
    const char *ext;          /* optional extension hint (".json", ".slz", ".blob") */
    const char *content_type; /* PUT Content-Type (optional) */
    const char *blake3_hex;   /* PUT X-FastCi-Blake3 digest (optional) */
    const char *action_mac;   /* PUT X-FastCi-Action-Mac (not persisted as a sidecar) */
    const char *src_path;     /* PUT: local regular file to upload */
    const char *dest_path;    /* GET: local staging destination to create exclusively */
    const char *tmp_dir;      /* optional writable temp dir (HTTPS curl config/headers) */
    uint64_t    max_bytes;    /* per-object payload cap; 0 or >256 MiB clamps to 256 MiB */
} fci_remote_object_t;

typedef struct {
    char     blake3_hex[65]; /* optional X-FastCi-Blake3 returned by the server */
    char     action_mac[65]; /* optional X-FastCi-Action-Mac returned by the server */
    uint64_t bytes;
} fci_remote_object_result_t;

typedef struct fci_remote_backend_ops {
    const char *name;       /* "redis", "s3", ... */
    const char *url_scheme; /* "redis://", "s3://" */
    fci_remote_scheme_t scheme;
    fci_status_t (*open)(fci_remote_backend_t **out, const char *url,
                         const fci_remote_backend_opts_t *opts, fci_err_t *err);
    void (*close)(fci_remote_backend_t *b);
    /* GET returns true and fills res on success. Returns false with *was_error=false
     * for a clean miss (Redis nil / HTTP 404) or *was_error=true for any error. */
    bool (*get)(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                fci_remote_object_result_t *res, bool *was_error);
    bool (*put)(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                uint64_t *bytes_out);
    fci_status_t (*exists)(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                           bool *exists_out);
    fci_status_t (*remove)(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                           bool *removed_out);
    fci_status_t (*ping)(fci_remote_backend_t *b, uint64_t *rtt_ns_out,
                         char *detail, size_t detail_cap);
} fci_remote_backend_ops_t;

/* Registry lookup by backend name or scheme prefix (returns static ops or NULL). */
const fci_remote_backend_ops_t *fci_remote_backend_find(const char *name);
const fci_remote_backend_ops_t *fci_remote_backend_find_scheme(fci_remote_scheme_t scheme);
fci_remote_scheme_t fci_remote_backend_scheme_from_url(const char *url);

/* Open/close an adapter handle by URL scheme. Unsupported schemes/options fail closed. */
fci_status_t fci_remote_backend_open(const char *url, const fci_remote_backend_opts_t *opts,
                                     fci_remote_backend_t **out, fci_err_t *err);
void fci_remote_backend_close(fci_remote_backend_t *b);
fci_remote_scheme_t fci_remote_backend_scheme(const fci_remote_backend_t *b);
const char *fci_remote_backend_name(const fci_remote_backend_t *b);

/* Vtable dispatchers (safe on NULL handles). */
bool fci_remote_backend_get(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                            fci_remote_object_result_t *res, bool *was_error);
bool fci_remote_backend_put(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                            uint64_t *bytes_out);
fci_status_t fci_remote_backend_exists(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                                       bool *exists_out);
fci_status_t fci_remote_backend_remove(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                                       bool *removed_out);
fci_status_t fci_remote_backend_ping(fci_remote_backend_t *b, uint64_t *rtt_ns_out,
                                     char *detail, size_t detail_cap);

#endif /* FCI_REMOTE_BACKEND_H */
