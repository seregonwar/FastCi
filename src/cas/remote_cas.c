/* FastCi - Remote Content-Addressable Store (file://, native HTTP/1.1, HTTPS) + HTTP server.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif

#include "fastci/remote_cas.h"
#include "fastci/remote_backend.h"
#include "fastci/net.h"
#include "fastci/os.h"

#include "json_pal.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(FCI_OS_WINDOWS)
#  include <fcntl.h>
#  include <io.h>
#  include <share.h>
#  include <sys/stat.h>
#else
#  include <fcntl.h>
#  include <sys/stat.h>
#endif

enum {
    RC_MAX_META_BYTES  = 16U * 1024U * 1024U,
    RC_MAX_BODY_BYTES  = 256U * 1024U * 1024U,
    RC_HDR_BUF_MAX     = 16384U,
    RC_IO_CHUNK        = 65536U,
    RC_DEFAULT_TO_MS   = 10000U,
    RC_SRV_DEFAULT_TO_MS = 5000U,
    RC_SRV_QUEUE_CAP   = 128U,
    RC_SRV_MAX_WORKERS = 64U,
    RC_KA_POOL_MAX     = 16U
};

#define RC_DNS_TTL_NS (60ULL * 1000000000ULL)

struct fci_remote_cas {
    fci_remote_scheme_t     scheme;
    fci_remote_backend_t   *backend;
    char                    raw_url[FCI_MAX_PATH];
    char                    file_root[FCI_MAX_PATH];
    char                    host[256];
    char                    port_str[16];
    char                    prefix[512];
    char                    bearer_token[512];
    uint8_t                 sign_key[FCI_BLAKE3_OUT_LEN];
    bool                    has_sign_key;
    uint32_t                timeout_ms;
    bool                    read_only;
    fci_remote_cas_stats_t  stats;
    fci_mutex_t            *mu;
    fci_mutex_t            *net_mu;
    fci_sock_t              ka_pool[RC_KA_POOL_MAX];
    size_t                  ka_count;
    bool                    dns_valid;
    int                     dns_family;
    int                     dns_socktype;
    int                     dns_protocol;
    size_t                  dns_addrlen;
    struct sockaddr_storage dns_addr;
    uint64_t                dns_expires_ns;
};

/* ============================================================================
 * Portable Socket Helpers
 * ============================================================================ */

/* Unique suffix components for staging files. The counter is process-global and
 * atomic: parallel fetches/pushes in one process must never share a temp path.
 * The PID keeps separate processes (parallel CI jobs) apart. */
#if defined(FCI_OS_WINDOWS)
static volatile LONG64 g_rc_seq = 0;
static uint64_t rc_next_seq(void) {
    return (uint64_t)InterlockedIncrement64(&g_rc_seq);
}
static unsigned long rc_pid(void) {
    return (unsigned long)GetCurrentProcessId();
}
#else
static uint64_t g_rc_seq = 0;
static uint64_t rc_next_seq(void) {
    return __atomic_add_fetch(&g_rc_seq, 1ULL, __ATOMIC_RELAXED);
}
static unsigned long rc_pid(void) {
    return (unsigned long)getpid();
}
#endif

static fci_sock_t sock_connect_rc(fci_remote_cas_t *rc) {
    fci_net_init_once();
    struct sockaddr_storage cached;
    size_t cached_len = 0U;
    int    fam = 0, stype = 0, proto = 0;
    bool   have_cached = false;

    uint64_t now = fci_now_ns();
    fci_mutex_lock(rc->net_mu);
    if (rc->dns_valid && now < rc->dns_expires_ns &&
        rc->dns_addrlen > 0U && rc->dns_addrlen <= sizeof(cached)) {
        cached      = rc->dns_addr;
        cached_len  = rc->dns_addrlen;
        fam         = rc->dns_family;
        stype       = rc->dns_socktype;
        proto       = rc->dns_protocol;
        have_cached = true;
    }
    fci_mutex_unlock(rc->net_mu);

    if (have_cached) {
        fci_sock_t s = fci_sock_connect_addr(fam, stype, proto,
                                             (const struct sockaddr *)&cached, cached_len,
                                             rc->timeout_ms);
        if (s != FCI_INVALID_SOCK) {
            return s;
        }
        /* Cached endpoint failed: invalidate and re-resolve via getaddrinfo. */
        fci_mutex_lock(rc->net_mu);
        rc->dns_valid = false;
        fci_mutex_unlock(rc->net_mu);
    }

    struct sockaddr_storage resolved;
    size_t resolved_len = 0U;
    int    rfam = 0, rstype = 0, rproto = 0;
    fci_sock_t s = fci_sock_connect_host_ex(rc->host, rc->port_str, rc->timeout_ms,
                                            &resolved, &resolved_len,
                                            &rfam, &rstype, &rproto);
    if (s != FCI_INVALID_SOCK && resolved_len > 0U) {
        fci_mutex_lock(rc->net_mu);
        rc->dns_addr       = resolved;
        rc->dns_addrlen    = resolved_len;
        rc->dns_family     = rfam;
        rc->dns_socktype   = rstype;
        rc->dns_protocol   = rproto;
        rc->dns_expires_ns = fci_now_ns() + RC_DNS_TTL_NS;
        rc->dns_valid      = true;
        fci_mutex_unlock(rc->net_mu);
    }
    return s;
}

/* ============================================================================
 * Validation & Local CAS Path Helpers
 * ============================================================================ */

static void rc_derive_sign_key(const char *secret, uint8_t key_out[FCI_BLAKE3_OUT_LEN]) {
    static const char k_dom[] = "fastci-remote-mac-key-v1";
    fci_blake3_t h;
    fci_blake3_init(&h);
    fci_blake3_update(&h, k_dom, sizeof(k_dom));
    fci_blake3_update(&h, secret, strlen(secret));
    fci_digest_t d;
    fci_blake3_final(&h, &d);
    memcpy(key_out, d.bytes, FCI_BLAKE3_OUT_LEN);
}

/* Absolute I/O budget: base timeout plus an allowance for large payloads
 * (4 MiB/s throughput floor, capped at +60 s) so legitimate large uploads
 * stay bounded without letting declared Content-Length extend a slowloris. */
static uint32_t rc_io_budget_ms(uint32_t base_ms, uint64_t bytes) {
    if (base_ms == 0U) base_ms = RC_DEFAULT_TO_MS;
    uint64_t extra_ms = (bytes / (4ULL * 1024ULL * 1024ULL)) * 1000ULL;
    if (extra_ms > 60000ULL) extra_ms = 60000ULL;
    uint64_t total = (uint64_t)base_ms + extra_ms;
    if (total > (uint64_t)UINT32_MAX) total = (uint64_t)UINT32_MAX;
    return (uint32_t)total;
}

static uint64_t rc_kind_size_cap(const char *kind) {
    return (kind != NULL && strcmp(kind, "ac") == 0) ? (uint64_t)RC_MAX_META_BYTES
                                                     : (uint64_t)RC_MAX_BODY_BYTES;
}

/* Reject missing/directory/non-regular files (FIFOs, sockets, devices, symlink
 * targets that are not regular) and enforce the remote object size cap before
 * any open/copy/read can block or allocate unbounded memory. */
static bool rc_check_regular_bounded(const char *path, uint64_t max_bytes,
                                     uint64_t *size_out) {
    if (path == NULL || path[0] == '\0') return false;
    fci_stat_t st;
    if (fci_stat(path, &st) != FCI_OK || !st.exists || st.is_dir) return false;
    if (!fci_is_regular_file(path)) return false;
    if (st.size > max_bytes) return false;
    if (size_out != NULL) *size_out = st.size;
    return true;
}

static void rc_compute_action_mac_buf(const uint8_t sign_key[FCI_BLAKE3_OUT_LEN],
                                      const char ac_hex[65],
                                      const uint8_t *data, size_t len,
                                      char mac_hex_out[65]) {
    static const char k_dom[] = "fastci-ac-mac-v1";
    fci_blake3_t h;
    fci_blake3_init_keyed(&h, sign_key);
    fci_blake3_update(&h, k_dom, sizeof(k_dom));
    fci_blake3_update(&h, ac_hex, 64U);
    if (len > 0U && data != NULL) {
        fci_blake3_update(&h, data, len);
    }
    fci_digest_t d;
    fci_blake3_final(&h, &d);
    fci_digest_to_hex(&d, mac_hex_out);
}

static bool ascii_starts_with_ci(const char *line, const char *prefix) {
    while (*prefix != '\0') {
        if (*line == '\0') return false;
        if (tolower((unsigned char)*line) != tolower((unsigned char)*prefix)) {
            return false;
        }
        line++;
        prefix++;
    }
    return true;
}

static fci_status_t local_action_paths(const fci_cas_t *cas, const char *hex,
                                       char *obj_out, size_t obj_cap,
                                       char *meta_out, size_t meta_cap) {
    char pfx[3] = {hex[0], hex[1], '\0'};
    int  n1 = snprintf(obj_out, obj_cap, "%s/objects/%s/%s.slz", cas->root_dir, pfx, hex);
    int  n2 = snprintf(meta_out, meta_cap, "%s/meta/%s/%s.json", cas->root_dir, pfx, hex);
    if (n1 < 0 || (size_t)n1 >= obj_cap || n2 < 0 || (size_t)n2 >= meta_cap) {
        return FCI_ERR_LIMIT;
    }
    return FCI_OK;
}

static fci_status_t local_blob_path(const fci_cas_t *cas, const char *hex,
                                    char *out, size_t cap) {
    char pfx[3] = {hex[0], hex[1], '\0'};
    int  n = snprintf(out, cap, "%s/blobs/%s/%s.blob", cas->root_dir, pfx, hex);
    return (n >= 0 && (size_t)n < cap) ? FCI_OK : FCI_ERR_LIMIT;
}

static fci_status_t ensure_parent_dir(const char *path) {
    const char *sl  = strrchr(path, '/');
    const char *bsl = strrchr(path, '\\');
    const char *sep = (sl > bsl) ? sl : bsl;
    if (sep == NULL || sep == path) return FCI_OK;
    size_t dlen = (size_t)(sep - path);
    if (dlen >= FCI_MAX_PATH) return FCI_ERR_LIMIT;
    char dir[FCI_MAX_PATH];
    memcpy(dir, path, dlen);
    dir[dlen] = '\0';
    return fci_mkdir_p(dir, NULL);
}

static fci_status_t make_tmp_file_path(const fci_cas_t *cas, const char *tag,
                                       char *out, size_t cap) {
    uint64_t seq = rc_next_seq();
    int n = snprintf(out, cap, "%s/tmp/rc_%s_%lu_%llu_%llu.part",
                     cas->root_dir, tag, rc_pid(),
                     (unsigned long long)fci_now_ns(), (unsigned long long)seq);
    if (n < 0 || (size_t)n >= cap) return FCI_ERR_LIMIT;
    if (fci_path_has_parent_ref(out)) return FCI_ERR_INVAL;
    return FCI_OK;
}

/* ============================================================================
 * URL Parsing & Lifecycle
 * ============================================================================ */

static fci_status_t parse_remote_url(fci_remote_cas_t *rc, const char *url, fci_err_t *err) {
    if (url == NULL || url[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "empty remote cache URL");
    }
    size_t ulen = strlen(url);
    if (ulen >= sizeof(rc->raw_url)) {
        return fci_err_set(err, FCI_ERR_LIMIT, "remote cache URL too long");
    }
    for (size_t i = 0U; i < ulen; ++i) {
        unsigned char ch = (unsigned char)url[i];
        if (ch < 0x20U || ch == 0x7FU) {
            return fci_err_set(err, FCI_ERR_INVAL,
                               "remote cache URL contains control character");
        }
    }
    if (fci_path_has_parent_ref(url)) {
        return fci_err_set(err, FCI_ERR_INVAL,
                           "remote cache URL contains parent path segment");
    }
    memcpy(rc->raw_url, url, ulen + 1U);
    while (ulen > 0 && rc->raw_url[ulen - 1U] == '/') {
        rc->raw_url[--ulen] = '\0';
    }

    if (strncmp(rc->raw_url, "file://", 7U) == 0) {
        rc->scheme = FCI_REMOTE_FILE;
        const char *p = rc->raw_url + 7U;
#if defined(FCI_OS_WINDOWS)
        /* Handle file:///C:/path -> C:/path */
        if (p[0] == '/' && isalpha((unsigned char)p[1]) && p[2] == ':') {
            p++;
        }
#endif
        if (p[0] == '\0') {
            return fci_err_set(err, FCI_ERR_INVAL, "file:// remote cache path is empty");
        }
        size_t plen = strlen(p);
        if (plen >= sizeof(rc->file_root)) {
            return fci_err_set(err, FCI_ERR_LIMIT, "file:// remote cache path too long");
        }
        memcpy(rc->file_root, p, plen + 1U);
        return FCI_OK;
    }

    if (strncmp(rc->raw_url, "rediss://", 9U) == 0) {
        return fci_err_set(err, FCI_ERR_UNSUP,
                           "rediss:// is unsupported: Redis TLS is not linked; use redis:// on a trusted network or a TLS tunnel");
    }
    fci_remote_scheme_t adapter_scheme = fci_remote_backend_scheme_from_url(rc->raw_url);
    if (adapter_scheme != FCI_REMOTE_NONE) {
        rc->scheme = adapter_scheme;
        return FCI_OK;
    }

    const char *rest = NULL;
    if (strncmp(rc->raw_url, "http://", 7U) == 0) {
        rc->scheme = FCI_REMOTE_HTTP;
        rest       = rc->raw_url + 7U;
        (void)snprintf(rc->port_str, sizeof(rc->port_str), "80");
    } else if (strncmp(rc->raw_url, "https://", 8U) == 0) {
        rc->scheme = FCI_REMOTE_HTTPS;
        rest       = rc->raw_url + 8U;
        (void)snprintf(rc->port_str, sizeof(rc->port_str), "443");
    } else {
        return fci_err_set(err, FCI_ERR_INVAL,
                           "unsupported remote cache scheme (use file://, http://, https://, redis://, or s3://)");
    }

    for (const char *p = rest; *p != '\0'; ++p) {
        if (*p == ' ' || *p == '\t' || *p == '?' || *p == '#') {
            return fci_err_set(err, FCI_ERR_INVAL,
                               "remote cache HTTP URL contains invalid character");
        }
    }

    const char *slash = strchr(rest, '/');
    size_t      auth_len = (slash != NULL) ? (size_t)(slash - rest) : strlen(rest);
    if (auth_len == 0 || auth_len >= sizeof(rc->host)) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid host in remote cache URL");
    }

    char auth[256];
    memcpy(auth, rest, auth_len);
    auth[auth_len] = '\0';

    char *colon = strrchr(auth, ':');
    if (colon != NULL && strchr(colon + 1, ']') == NULL) {
        *colon = '\0';
        size_t port_len = strlen(colon + 1);
        if (port_len == 0 || port_len >= sizeof(rc->port_str)) {
            return fci_err_set(err, FCI_ERR_INVAL, "invalid port in remote cache URL");
        }
        uint32_t port_val = 0U;
        for (size_t i = 0U; i < port_len; ++i) {
            unsigned char ch = (unsigned char)colon[1U + i];
            if (ch < '0' || ch > '9') {
                return fci_err_set(err, FCI_ERR_INVAL, "non-numeric port in remote cache URL");
            }
            port_val = port_val * 10U + (uint32_t)(ch - '0');
            if (port_val > 65535U) {
                return fci_err_set(err, FCI_ERR_INVAL, "port out of range in remote cache URL");
            }
        }
        if (port_val == 0U) {
            return fci_err_set(err, FCI_ERR_INVAL, "port 0 invalid in remote cache URL");
        }
        memcpy(rc->port_str, colon + 1, port_len + 1U);
    }

    /* Strip optional IPv6 brackets `[::1]` */
    const char *hstart = auth;
    size_t      hlen   = strlen(hstart);
    if (hlen >= 2U && hstart[0] == '[' && hstart[hlen - 1U] == ']') {
        hstart++;
        hlen -= 2U;
    }
    if (hlen == 0 || hlen >= sizeof(rc->host)) {
        return fci_err_set(err, FCI_ERR_INVAL, "empty host in remote cache URL");
    }
    memcpy(rc->host, hstart, hlen);
    rc->host[hlen] = '\0';

    if (slash != NULL) {
        size_t pfx_len = strlen(slash);
        if (pfx_len >= sizeof(rc->prefix)) {
            return fci_err_set(err, FCI_ERR_LIMIT, "remote cache URL prefix too long");
        }
        memcpy(rc->prefix, slash, pfx_len + 1U);
    } else {
        rc->prefix[0] = '\0';
    }
    return FCI_OK;
}

fci_remote_cas_t *fci_remote_cas_open(const fci_remote_cas_opts_t *opts, fci_err_t *err) {
    if (opts == NULL || opts->url == NULL || opts->url[0] == '\0') {
        (void)fci_err_set(err, FCI_ERR_INVAL, "invalid remote_cas_open options");
        return NULL;
    }
    fci_remote_cas_t *rc = (fci_remote_cas_t *)calloc(1U, sizeof(fci_remote_cas_t));
    if (rc == NULL) {
        (void)fci_err_set(err, FCI_ERR_NOMEM, "OOM creating remote CAS handle");
        return NULL;
    }
    rc->mu       = fci_mutex_create();
    rc->net_mu   = fci_mutex_create();
    rc->ka_count = 0U;
    for (size_t i = 0U; i < RC_KA_POOL_MAX; ++i) {
        rc->ka_pool[i] = FCI_INVALID_SOCK;
    }
    if (rc->mu == NULL || rc->net_mu == NULL) {
        fci_mutex_destroy(rc->mu);
        fci_mutex_destroy(rc->net_mu);
        free(rc);
        (void)fci_err_set(err, FCI_ERR_NOMEM, "OOM creating remote CAS mutex");
        return NULL;
    }
    if (parse_remote_url(rc, opts->url, err) != FCI_OK) {
        fci_mutex_destroy(rc->mu);
        fci_mutex_destroy(rc->net_mu);
        free(rc);
        return NULL;
    }

    const char *tok = opts->bearer_token;
    if (tok == NULL || tok[0] == '\0') {
        tok = fci_getenv("FASTCI_REMOTE_TOKEN");
    }
    if (tok != NULL && tok[0] != '\0') {
        size_t tlen = strlen(tok);
        if (tlen >= sizeof(rc->bearer_token)) {
            fci_mutex_destroy(rc->mu);
            fci_mutex_destroy(rc->net_mu);
            free(rc);
            (void)fci_err_set(err, FCI_ERR_INVAL, "remote CAS bearer token too long");
            return NULL;
        }
        for (size_t i = 0U; i < tlen; ++i) {
            unsigned char ch = (unsigned char)tok[i];
            if (ch < 0x20U || ch == 0x7FU) {
                fci_mutex_destroy(rc->mu);
                fci_mutex_destroy(rc->net_mu);
                free(rc);
                (void)fci_err_set(err, FCI_ERR_INVAL,
                                  "remote CAS bearer token contains control character");
                return NULL;
            }
        }
        memcpy(rc->bearer_token, tok, tlen + 1U);
    }
    const char *skey = opts->signing_key;
    if (skey == NULL || skey[0] == '\0') {
        skey = fci_getenv("FASTCI_REMOTE_SIGN_KEY");
    }
    if (skey != NULL && skey[0] != '\0') {
        rc_derive_sign_key(skey, rc->sign_key);
        rc->has_sign_key = true;
    }
    rc->timeout_ms = (opts->timeout_ms > 0U) ? opts->timeout_ms : RC_DEFAULT_TO_MS;
    rc->read_only  = opts->read_only;

    if (rc->scheme == FCI_REMOTE_REDIS || rc->scheme == FCI_REMOTE_S3) {
        if (rc->has_sign_key) {
            const char *bname = (rc->scheme == FCI_REMOTE_REDIS) ? "redis" : "s3";
            fci_mutex_destroy(rc->mu);
            fci_mutex_destroy(rc->net_mu);
            free(rc);
            (void)fci_err_set(err, FCI_ERR_UNSUP,
                              "remote signing key is not supported by %s backend", bname);
            return NULL;
        }
        fci_remote_backend_opts_t bopts;
        memset(&bopts, 0, sizeof(bopts));
        bopts.bearer_token = (rc->bearer_token[0] != '\0') ? rc->bearer_token : NULL;
        bopts.timeout_ms   = rc->timeout_ms;
        bopts.read_only    = rc->read_only;
        fci_status_t bst = fci_remote_backend_open(rc->raw_url, &bopts, &rc->backend, err);
        if (bst != FCI_OK) {
            fci_mutex_destroy(rc->mu);
            fci_mutex_destroy(rc->net_mu);
            free(rc);
            return NULL;
        }
    }

    if (rc->scheme == FCI_REMOTE_FILE && !rc->read_only) {
        (void)fci_mkdir_p(rc->file_root, NULL);
    }
    return rc;
}

void fci_remote_cas_close(fci_remote_cas_t *rc) {
    if (rc == NULL) return;
    if (rc->backend != NULL) {
        fci_remote_backend_close(rc->backend);
        rc->backend = NULL;
    }
    for (size_t i = 0U; i < rc->ka_count; ++i) {
        if (rc->ka_pool[i] != FCI_INVALID_SOCK) {
            fci_sock_close(rc->ka_pool[i]);
            rc->ka_pool[i] = FCI_INVALID_SOCK;
        }
    }
    rc->ka_count = 0U;
    fci_mutex_destroy(rc->net_mu);
    fci_mutex_destroy(rc->mu);
    free(rc);
}

fci_remote_scheme_t fci_remote_cas_scheme(const fci_remote_cas_t *rc) {
    return (rc != NULL) ? rc->scheme : FCI_REMOTE_NONE;
}

bool fci_remote_cas_is_read_only(const fci_remote_cas_t *rc) {
    return (rc != NULL) ? rc->read_only : true;
}

void fci_remote_cas_stats(fci_remote_cas_t *rc, fci_remote_cas_stats_t *out) {
    if (out == NULL) return;
    memset(out, 0, sizeof(*out));
    if (rc == NULL) return;
    fci_mutex_lock(rc->mu);
    *out = rc->stats;
    fci_mutex_unlock(rc->mu);
}

/* Create a fresh temp file with non-world-writable permissions. */
static FILE *rc_open_temp_exclusive(const char *path) {
    return fci_fopen_exclusive(path, "wb", 0644U, false);
}

/* ============================================================================
 * Native HTTP/1.1 Client Transport (Keep-Alive Pool, GET / PUT / Ping)
 * ============================================================================ */

typedef struct {
    int      status_code;
    int64_t  content_length; /* -1 if omitted */
    char     blake3_hex[65]; /* from X-FastCi-Blake3 if present */
    char     action_mac[65]; /* from X-FastCi-Action-Mac if present */
    uint64_t bytes_received;
    bool     keep_alive;
    bool     ok;
} http_resp_info_t;

static fci_sock_t sock_checkout_http(fci_remote_cas_t *rc, bool *reused_out) {
    if (reused_out != NULL) *reused_out = false;
    fci_sock_t s = FCI_INVALID_SOCK;
    fci_mutex_lock(rc->net_mu);
    if (rc->ka_count > 0U) {
        s = rc->ka_pool[--rc->ka_count];
        rc->ka_pool[rc->ka_count] = FCI_INVALID_SOCK;
        if (reused_out != NULL) *reused_out = true;
    }
    fci_mutex_unlock(rc->net_mu);
    if (s != FCI_INVALID_SOCK) {
        return s;
    }
    return sock_connect_rc(rc);
}

static void sock_return_http(fci_remote_cas_t *rc, fci_sock_t s) {
    if (s == FCI_INVALID_SOCK) return;
    fci_mutex_lock(rc->net_mu);
    if (rc->ka_count < RC_KA_POOL_MAX) {
        rc->ka_pool[rc->ka_count++] = s;
        s = FCI_INVALID_SOCK;
    }
    fci_mutex_unlock(rc->net_mu);
    if (s != FCI_INVALID_SOCK) {
        fci_sock_close(s);
    }
}

static bool ascii_contains_ci(const char *hay, const char *needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0) return true;
    for (const char *p = hay; *p != '\0'; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

/* Format HTTP/1.1 Host header value, bracketing IPv6 literals per RFC 9110. */
static bool http_format_host_header(const fci_remote_cas_t *rc, char *out, size_t cap) {
    int n;
    if (strchr(rc->host, ':') != NULL) {
        n = snprintf(out, cap, "[%s]:%s", rc->host, rc->port_str);
    } else {
        n = snprintf(out, cap, "%s:%s", rc->host, rc->port_str);
    }
    return n > 0 && (size_t)n < cap;
}

static bool http_parse_headers(const char *hdr, size_t hdr_len, http_resp_info_t *info) {
    memset(info, 0, sizeof(*info));
    info->content_length = -1;
    info->keep_alive     = (hdr_len >= 8U && memcmp(hdr, "HTTP/1.1", 8U) == 0);

    /* Status line: HTTP/1.x <code> ... */
    const char *sp = (const char *)memchr(hdr, ' ', hdr_len);
    if (sp == NULL || (size_t)(sp - hdr) + 4U > hdr_len) {
        return false;
    }
    info->status_code = atoi(sp + 1);

    bool saw_cl = false;
    size_t pos = 0;
    while (pos < hdr_len) {
        const char *nl = (const char *)memchr(hdr + pos, '\n', hdr_len - pos);
        size_t      lend = (nl != NULL) ? (size_t)(nl - hdr) : hdr_len;
        size_t      llen = lend - pos;
        if (llen > 0 && hdr[pos + llen - 1U] == '\r') llen--;

        char line[512];
        size_t copy = (llen < sizeof(line) - 1U) ? llen : (sizeof(line) - 1U);
        memcpy(line, hdr + pos, copy);
        line[copy] = '\0';

        if (ascii_starts_with_ci(line, "transfer-encoding:")) {
            /* Chunked or other transfer encodings are not decoded by the raw HTTP/1.1
             * client; reject explicitly instead of silently corrupting the payload. */
            return false;
        } else if (ascii_starts_with_ci(line, "content-length:")) {
            const char *v = line + 15U;
            while (*v == ' ' || *v == '\t') v++;
            const char *end = v + strlen(v);
            while (end > v && (end[-1] == ' ' || end[-1] == '\t')) end--;
            if (v == end) {
                return false;
            }
            uint64_t cl = 0ULL;
            for (const char *p = v; p < end; ++p) {
                if (*p < '0' || *p > '9') {
                    return false;
                }
                uint64_t digit = (uint64_t)(*p - '0');
                if (cl > ((uint64_t)INT64_MAX - digit) / 10ULL) {
                    return false;
                }
                cl = cl * 10ULL + digit;
            }
            if (saw_cl && info->content_length != (int64_t)cl) {
                return false;
            }
            saw_cl               = true;
            info->content_length = (int64_t)cl;
        } else if (ascii_starts_with_ci(line, "connection:")) {
            const char *v = line + 11U;
            if (ascii_contains_ci(v, "close")) {
                info->keep_alive = false;
            } else if (ascii_contains_ci(v, "keep-alive")) {
                info->keep_alive = true;
            }
        } else if (ascii_starts_with_ci(line, "x-fastci-blake3:")) {
            const char *v = line + 16U;
            while (*v == ' ' || *v == '\t') v++;
            if (strlen(v) >= 64U) {
                memcpy(info->blake3_hex, v, 64U);
                info->blake3_hex[64] = '\0';
            }
        } else if (ascii_starts_with_ci(line, "x-fastci-action-mac:")) {
            const char *v = line + 20U;
            while (*v == ' ' || *v == '\t') v++;
            if (strlen(v) >= 64U) {
                memcpy(info->action_mac, v, 64U);
                info->action_mac[64] = '\0';
            }
        }
        pos = (nl != NULL) ? (lend + 1U) : hdr_len;
    }
    return true;
}

static bool sock_drain_exact(fci_sock_t s, size_t already_have, int64_t content_len,
                             uint64_t deadline_ns) {
    if (content_len < 0 || content_len > 65536) return false;
    if ((uint64_t)already_have > (uint64_t)content_len) return false;
    uint64_t rem = (uint64_t)content_len - (uint64_t)already_have;
    uint8_t  sink[1024];
    while (rem > 0) {
        size_t  want = (rem < sizeof(sink)) ? (size_t)rem : sizeof(sink);
        int64_t n    = 0;
        if (fci_sock_recv_some_deadline(s, sink, want, deadline_ns, &n) != FCI_NET_IO_OK ||
            n <= 0) {
            return false;
        }
        rem -= (uint64_t)n;
    }
    return true;
}

static bool http_get_to_file(fci_remote_cas_t *rc, const char *rel_uri,
                             const char *dest_tmp, uint64_t max_bytes,
                             http_resp_info_t *info_out) {
    memset(info_out, 0, sizeof(*info_out));

    char host_hdr[320];
    if (!http_format_host_header(rc, host_hdr, sizeof(host_hdr))) {
        return false;
    }

    char req[3072];
    int  rlen = 0;
    if (rc->bearer_token[0] != '\0') {
        rlen = snprintf(req, sizeof(req),
                        "GET %s/%s HTTP/1.1\r\n"
                        "Host: %s\r\n"
                        "User-Agent: FastCi/%s\r\n"
                        "Authorization: Bearer %s\r\n"
                        "Connection: keep-alive\r\n\r\n",
                        rc->prefix, rel_uri, host_hdr,
                        FCI_VERSION_STR, rc->bearer_token);
    } else {
        rlen = snprintf(req, sizeof(req),
                        "GET %s/%s HTTP/1.1\r\n"
                        "Host: %s\r\n"
                        "User-Agent: FastCi/%s\r\n"
                        "Connection: keep-alive\r\n\r\n",
                        rc->prefix, rel_uri, host_hdr, FCI_VERSION_STR);
    }
    if (rlen <= 0 || (size_t)rlen >= sizeof(req)) {
        return false;
    }

    for (int attempt = 0; attempt < 2; ++attempt) {
        bool       reused = false;
        fci_sock_t s      = (attempt == 0)
                            ? sock_checkout_http(rc, &reused)
                            : sock_connect_rc(rc);
        if (s == FCI_INVALID_SOCK) {
            return false;
        }

        uint64_t req_deadline_ns = fci_now_ns() + (uint64_t)rc->timeout_ms * 1000000ULL;
        if (fci_sock_send_all_deadline(s, (const uint8_t *)req, (size_t)rlen,
                                       req_deadline_ns) != FCI_NET_IO_OK) {
            fci_sock_close(s);
            if (reused) continue;
            return false;
        }

        /* Read until \r\n\r\n under one absolute request deadline. */
        uint8_t hbuf[RC_HDR_BUF_MAX];
        size_t  hlen    = 0;
        size_t  hdr_end = 0;
        while (hlen < sizeof(hbuf)) {
            int64_t n = 0;
            if (fci_sock_recv_some_deadline(s, hbuf + hlen, sizeof(hbuf) - hlen,
                                            req_deadline_ns, &n) != FCI_NET_IO_OK ||
                n <= 0) {
                break;
            }
            hlen += (size_t)n;
            for (size_t i = 0; i + 4U <= hlen; ++i) {
                if (hbuf[i] == '\r' && hbuf[i + 1U] == '\n' &&
                    hbuf[i + 2U] == '\r' && hbuf[i + 3U] == '\n') {
                    hdr_end = i + 4U;
                    break;
                }
            }
            if (hdr_end > 0) break;
        }
        if (hdr_end == 0 || !http_parse_headers((const char *)hbuf, hdr_end - 4U, info_out)) {
            fci_sock_close(s);
            if (reused && hlen == 0) continue;
            return false;
        }

        if (info_out->status_code != 200) {
            uint64_t drain_deadline_ns =
                fci_now_ns() + (uint64_t)rc_io_budget_ms(rc->timeout_ms, 0U) * 1000000ULL;
            bool can_reuse = info_out->keep_alive &&
                             sock_drain_exact(s, hlen - hdr_end, info_out->content_length,
                                              drain_deadline_ns);
            if (can_reuse) {
                sock_return_http(rc, s);
            } else {
                fci_sock_close(s);
            }
            info_out->ok = (info_out->status_code == 404);
            return true; /* cleanly received HTTP status */
        }

        if (info_out->content_length > (int64_t)max_bytes) {
            fci_sock_close(s);
            return false;
        }

        FILE *fp = rc_open_temp_exclusive(dest_tmp);
        if (fp == NULL) {
            fci_sock_close(s);
            return false;
        }

        uint64_t total        = 0;
        size_t   rem_in_hbuf  = hlen - hdr_end;
        bool     exact_len    = (info_out->content_length >= 0);
        bool     has_trailing = false;
        if (rem_in_hbuf > 0) {
            if (exact_len && (uint64_t)rem_in_hbuf > (uint64_t)info_out->content_length) {
                /* Excess bytes beyond Content-Length are already consumed from
                 * the TCP stream into hbuf; never return this socket to ka_sock
                 * or the next keep-alive request will see a desynced stream. */
                has_trailing = true;
                rem_in_hbuf  = (size_t)info_out->content_length;
            }
            if (fwrite(hbuf + hdr_end, 1U, rem_in_hbuf, fp) != rem_in_hbuf) {
                (void)fclose(fp);
                fci_sock_close(s);
                return false;
            }
            total += (uint64_t)rem_in_hbuf;
        }

        uint8_t *chunk = (uint8_t *)malloc(RC_IO_CHUNK);
        if (chunk == NULL) {
            (void)fclose(fp);
            fci_sock_close(s);
            return false;
        }

        uint64_t body_allow = (exact_len) ? (uint64_t)info_out->content_length : 0ULL;
        uint64_t body_deadline_ns =
            fci_now_ns() + (uint64_t)rc_io_budget_ms(rc->timeout_ms, body_allow) * 1000000ULL;
        bool io_ok = true;
        while (!exact_len || total < (uint64_t)info_out->content_length) {
            size_t want = RC_IO_CHUNK;
            if (exact_len) {
                uint64_t left = (uint64_t)info_out->content_length - total;
                if (left < (uint64_t)want) want = (size_t)left;
            }
            int64_t n = 0;
            fci_net_io_result_t rr = fci_sock_recv_some_deadline(s, chunk, want,
                                                                body_deadline_ns, &n);
            if (rr != FCI_NET_IO_OK) {
                io_ok = false;
                break;
            }
            if (n == 0) break;
            if (total + (uint64_t)n > max_bytes) {
                io_ok = false;
                break;
            }
            if (fwrite(chunk, 1U, (size_t)n, fp) != (size_t)n) {
                io_ok = false;
                break;
            }
            total += (uint64_t)n;
        }
        free(chunk);
        if (fclose(fp) != 0) io_ok = false;

        bool complete = io_ok && (!exact_len || total == (uint64_t)info_out->content_length);
        if (complete && exact_len && info_out->keep_alive && !has_trailing) {
            sock_return_http(rc, s);
        } else {
            fci_sock_close(s);
        }

        if (!complete) {
            (void)fci_remove_file(dest_tmp);
            return false;
        }

        info_out->bytes_received = total;
        info_out->ok             = true;
        return true;
    }
    return false;
}

static bool http_put_from_file(fci_remote_cas_t *rc, const char *rel_uri,
                               const char *src_path, const char *content_type,
                               const char *blake3_hex, const char *action_mac,
                               uint64_t max_bytes, uint64_t *bytes_sent_out) {
    fci_stat_t fst;
    if (fci_stat(src_path, &fst) != FCI_OK || !fst.exists || fst.is_dir ||
        !fci_is_regular_file(src_path) || fst.size > max_bytes) {
        return false;
    }

    char host_hdr[320];
    if (!http_format_host_header(rc, host_hdr, sizeof(host_hdr))) {
        return false;
    }

    bool has_b3  = (blake3_hex != NULL && blake3_hex[0] != '\0');
    bool has_mac = (action_mac != NULL && action_mac[0] != '\0');
    char req[3072];
    int  rlen = snprintf(req, sizeof(req),
                         "PUT %s/%s HTTP/1.1\r\n"
                         "Host: %s\r\n"
                         "User-Agent: FastCi/%s\r\n"
                         "Content-Type: %s\r\n"
                         "Content-Length: %llu\r\n"
                         "%s%s%s"
                         "%s%s%s"
                         "%s%s%s"
                         "Connection: keep-alive\r\n\r\n",
                         rc->prefix, rel_uri, host_hdr, FCI_VERSION_STR,
                         content_type, (unsigned long long)fst.size,
                         has_b3 ? "X-FastCi-Blake3: " : "",
                         has_b3 ? blake3_hex : "",
                         has_b3 ? "\r\n" : "",
                         has_mac ? "X-FastCi-Action-Mac: " : "",
                         has_mac ? action_mac : "",
                         has_mac ? "\r\n" : "",
                         (rc->bearer_token[0] != '\0') ? "Authorization: Bearer " : "",
                         (rc->bearer_token[0] != '\0') ? rc->bearer_token : "",
                         (rc->bearer_token[0] != '\0') ? "\r\n" : "");
    if (rlen <= 0 || (size_t)rlen >= sizeof(req)) {
        return false;
    }

    for (int attempt = 0; attempt < 2; ++attempt) {
        FILE *fp = fci_fopen_utf8(src_path, "rb");
        if (fp == NULL) {
            return false;
        }

        bool       reused = false;
        fci_sock_t s      = (attempt == 0)
                            ? sock_checkout_http(rc, &reused)
                            : sock_connect_rc(rc);
        if (s == FCI_INVALID_SOCK) {
            (void)fclose(fp);
            return false;
        }

        uint64_t req_deadline_ns = fci_now_ns() + (uint64_t)rc->timeout_ms * 1000000ULL;
        if (fci_sock_send_all_deadline(s, (const uint8_t *)req, (size_t)rlen,
                                       req_deadline_ns) != FCI_NET_IO_OK) {
            (void)fclose(fp);
            fci_sock_close(s);
            if (reused) continue;
            return false;
        }

        uint8_t *chunk = (uint8_t *)malloc(RC_IO_CHUNK);
        if (chunk == NULL) {
            (void)fclose(fp);
            fci_sock_close(s);
            return false;
        }

        uint64_t upload_deadline_ns =
            fci_now_ns() + (uint64_t)rc_io_budget_ms(rc->timeout_ms, fst.size) * 1000000ULL;
        bool     send_ok = true;
        uint64_t sent    = 0;
        while (sent < fst.size) {
            uint64_t rem  = fst.size - sent;
            size_t   want = (rem < (uint64_t)RC_IO_CHUNK) ? (size_t)rem : (size_t)RC_IO_CHUNK;
            size_t   n    = fread(chunk, 1U, want, fp);
            if (n == 0) {
                send_ok = false;
                break;
            }
            if (fci_sock_send_all_deadline(s, chunk, n, upload_deadline_ns) != FCI_NET_IO_OK) {
                send_ok = false;
                break;
            }
            sent += (uint64_t)n;
        }
        free(chunk);
        (void)fclose(fp);
        if (!send_ok) {
            fci_sock_close(s);
            if (reused) continue;
            return false;
        }

        /* Read response headers under one absolute deadline. */
        uint8_t rbuf[4096];
        size_t  rpos    = 0;
        size_t  hdr_end = 0;
        uint64_t resp_deadline_ns = fci_now_ns() + (uint64_t)rc->timeout_ms * 1000000ULL;
        while (rpos < sizeof(rbuf)) {
            int64_t rn = 0;
            if (fci_sock_recv_some_deadline(s, rbuf + rpos, sizeof(rbuf) - rpos,
                                            resp_deadline_ns, &rn) != FCI_NET_IO_OK ||
                rn <= 0) {
                break;
            }
            rpos += (size_t)rn;
            for (size_t i = 0; i + 4U <= rpos; ++i) {
                if (rbuf[i] == '\r' && rbuf[i + 1U] == '\n' &&
                    rbuf[i + 2U] == '\r' && rbuf[i + 3U] == '\n') {
                    hdr_end = i + 4U;
                    break;
                }
            }
            if (hdr_end > 0) break;
        }
        if (hdr_end == 0) {
            fci_sock_close(s);
            if (reused && rpos == 0) continue;
            return false;
        }

        http_resp_info_t info;
        if (!http_parse_headers((const char *)rbuf, hdr_end - 4U, &info)) {
            fci_sock_close(s);
            return false;
        }
        uint64_t drain_deadline_ns =
            fci_now_ns() + (uint64_t)rc_io_budget_ms(rc->timeout_ms, 0U) * 1000000ULL;
        if (info.keep_alive &&
            sock_drain_exact(s, rpos - hdr_end, info.content_length, drain_deadline_ns)) {
            sock_return_http(rc, s);
        } else {
            fci_sock_close(s);
        }
        if (info.status_code >= 200 && info.status_code < 300) {
            if (bytes_sent_out != NULL) *bytes_sent_out = sent;
            return true;
        }
        return false;
    }
    return false;
}

/* ============================================================================
 * HTTPS Transport via system curl (direct argv spawn, zero shell)
 * ============================================================================ */

static bool https_curl_transfer(fci_remote_cas_t *rc, bool is_put,
                                const char *rel_uri, const char *local_file,
                                const char *blake3_hex, const char *action_mac,
                                char action_mac_out[65], const char *tmp_dir,
                                uint64_t max_bytes, uint64_t *bytes_out) {
    if (action_mac_out != NULL) action_mac_out[0] = '\0';
    if (is_put && !rc_check_regular_bounded(local_file, max_bytes, NULL)) {
        return false;
    }
    char full_url[FCI_MAX_PATH + 256U];
    int  un = snprintf(full_url, sizeof(full_url), "%s/%s", rc->raw_url, rel_uri);
    if (un < 0 || (size_t)un >= sizeof(full_url)) return false;

    char max_time[24];
    uint32_t secs = (rc->timeout_ms + 999U) / 1000U;
    if (secs < 1U) secs = 1U;
    (void)snprintf(max_time, sizeof(max_time), "%u", secs);
    char max_filesize[32];
    (void)snprintf(max_filesize, sizeof(max_filesize), "%llu",
                   (unsigned long long)max_bytes);

    char cfg_path[FCI_MAX_PATH + 128U];
    cfg_path[0] = '\0';
    if (rc->bearer_token[0] != '\0') {
        char   cfg_body[1152];
        size_t pos = 0U;
        const char *pfx = "header = \"Authorization: Bearer ";
        size_t pfx_len  = strlen(pfx);
        memcpy(cfg_body, pfx, pfx_len);
        pos = pfx_len;
        for (const char *p = rc->bearer_token; *p != '\0'; ++p) {
            unsigned char ch = (unsigned char)*p;
            if (ch < 0x20U || ch == 0x7FU) {
                return false;
            }
            if (ch == '\\' || ch == '"') {
                if (pos + 2U >= sizeof(cfg_body) - 3U) {
                    return false;
                }
                cfg_body[pos++] = '\\';
            } else if (pos + 1U >= sizeof(cfg_body) - 3U) {
                return false;
            }
            cfg_body[pos++] = (char)ch;
        }
        cfg_body[pos++] = '"';
        cfg_body[pos++] = '\n';
        cfg_body[pos]   = '\0';

        uint64_t cseq = rc_next_seq();
        int pn = snprintf(cfg_path, sizeof(cfg_path), "%s/rc_cfg_%lu_%llu_%llu.txt",
                          tmp_dir, rc_pid(), (unsigned long long)fci_now_ns(),
                          (unsigned long long)cseq);
        if (pn <= 0 || (size_t)pn >= sizeof(cfg_path) || fci_path_has_parent_ref(cfg_path)) {
            return false;
        }
        if (fci_write_file_atomic(cfg_path, cfg_body, pos, 0600U, NULL) != FCI_OK) {
            (void)fci_remove_file(cfg_path);
            return false;
        }
    }

    char hdr_path[FCI_MAX_PATH + 128U];
    hdr_path[0] = '\0';
    if (!is_put && action_mac_out != NULL) {
        uint64_t hseq = rc_next_seq();
        int hn = snprintf(hdr_path, sizeof(hdr_path), "%s/rc_hdr_%lu_%llu_%llu.txt",
                          tmp_dir, rc_pid(), (unsigned long long)fci_now_ns(),
                          (unsigned long long)hseq);
        if (hn <= 0 || (size_t)hn >= sizeof(hdr_path) || fci_path_has_parent_ref(hdr_path)) {
            if (cfg_path[0] != '\0') (void)fci_remove_file(cfg_path);
            return false;
        }
    }

    char b3_hdr[96];
    b3_hdr[0] = '\0';
    if (is_put && blake3_hex != NULL && blake3_hex[0] != '\0') {
        (void)snprintf(b3_hdr, sizeof(b3_hdr), "X-FastCi-Blake3: %s", blake3_hex);
    }
    char mac_hdr[104];
    mac_hdr[0] = '\0';
    if (is_put && action_mac != NULL && action_mac[0] != '\0') {
        (void)snprintf(mac_hdr, sizeof(mac_hdr), "X-FastCi-Action-Mac: %s", action_mac);
    }

    const char *argv[24];
    size_t      argc = 0;
    argv[argc++] = "curl";
    argv[argc++] = "--silent";
    argv[argc++] = "--fail";
    argv[argc++] = "--max-time";
    argv[argc++] = max_time;
    argv[argc++] = "--max-filesize";
    argv[argc++] = max_filesize;
    if (cfg_path[0] != '\0') {
        argv[argc++] = "-K";
        argv[argc++] = cfg_path;
    }
    if (is_put) {
        argv[argc++] = "-X";
        argv[argc++] = "PUT";
        argv[argc++] = "--upload-file";
        argv[argc++] = local_file;
        if (b3_hdr[0] != '\0') {
            argv[argc++] = "-H";
            argv[argc++] = b3_hdr;
        }
        if (mac_hdr[0] != '\0') {
            argv[argc++] = "-H";
            argv[argc++] = mac_hdr;
        }
    } else {
        if (hdr_path[0] != '\0') {
            argv[argc++] = "-D";
            argv[argc++] = hdr_path;
        }
        argv[argc++] = "-o";
        argv[argc++] = local_file;
    }
    argv[argc++] = full_url;
    argv[argc]   = NULL;

    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = argc;
    spec.timeout_ms       = rc->timeout_ms + 2000U;
    spec.max_output_bytes = 4096U;

    fci_proc_result_t pres;
    fci_status_t st = fci_proc_run(&spec, &pres, NULL);
    if (cfg_path[0] != '\0') {
        (void)fci_remove_file(cfg_path);
    }
    bool ok = (st == FCI_OK && !pres.timed_out && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    if (hdr_path[0] != '\0') {
        if (ok && action_mac_out != NULL && !fci_path_has_parent_ref(hdr_path)) {
            uint8_t *hdata = NULL;
            size_t   hlen  = 0U;
            if (fci_read_file(hdr_path, RC_HDR_BUF_MAX, &hdata, &hlen, NULL) == FCI_OK &&
                hdata != NULL) {
                http_resp_info_t hinfo;
                if (http_parse_headers((const char *)hdata, hlen, &hinfo) &&
                    hinfo.action_mac[0] != '\0') {
                    memcpy(action_mac_out, hinfo.action_mac, 65U);
                }
            }
            free(hdata);
        }
        (void)fci_remove_file(hdr_path);
    }
    if (ok) {
        uint64_t fsz = 0U;
        if (!rc_check_regular_bounded(local_file, max_bytes, &fsz)) {
            if (!is_put) (void)fci_remove_file(local_file);
            ok = false;
        } else if (bytes_out != NULL) {
            *bytes_out = fsz;
        }
    }
    return ok;
}

/* ============================================================================
 * Unified Fetch / Push Primitives (file://, http://, https://)
 * ============================================================================ */

static fci_status_t file_remote_path(const fci_remote_cas_t *rc, const char *kind,
                                     const char *hex, const char *ext,
                                     char *out, size_t cap) {
    char pfx[3] = {hex[0], hex[1], '\0'};
    int  n = snprintf(out, cap, "%s/%s/%s/%s%s", rc->file_root, kind, pfx, hex, ext);
    if (n < 0 || (size_t)n >= cap) return FCI_ERR_LIMIT;
    if (fci_path_has_parent_ref(out)) return FCI_ERR_INVAL;
    return FCI_OK;
}

static bool remote_get_file(fci_remote_cas_t *rc, const fci_cas_t *local_cas,
                            const char *kind, const char *hex, const char *ext,
                            const char *dest_tmp, char exp_blake3_out[65],
                            char action_mac_out[65], uint64_t max_bytes,
                            uint64_t *bytes_out, bool *was_error) {
    if (exp_blake3_out != NULL) exp_blake3_out[0] = '\0';
    if (action_mac_out != NULL) action_mac_out[0] = '\0';
    if (bytes_out != NULL)      *bytes_out = 0;
    if (was_error != NULL)      *was_error = false;
    uint64_t kind_cap = rc_kind_size_cap(kind);
    uint64_t read_cap = (max_bytes > 0U && max_bytes < kind_cap) ? max_bytes : kind_cap;

    if (rc->scheme == FCI_REMOTE_FILE) {
        char rpath[FCI_MAX_PATH + 128U];
        if (file_remote_path(rc, kind, hex, ext, rpath, sizeof(rpath)) != FCI_OK) {
            if (was_error != NULL) *was_error = true;
            return false;
        }
        if (!fci_file_exists(rpath)) {
            return false; /* clean miss */
        }
        uint64_t cap = read_cap;
        if (!rc_check_regular_bounded(rpath, cap, NULL)) {
            if (was_error != NULL) *was_error = true;
            return false;
        }
        if (fci_copy_file(rpath, dest_tmp, NULL) != FCI_OK) {
            (void)fci_remove_file(dest_tmp);
            if (was_error != NULL) *was_error = true;
            return false;
        }
        uint64_t dsize = 0U;
        if (!rc_check_regular_bounded(dest_tmp, cap, &dsize)) {
            (void)fci_remove_file(dest_tmp);
            if (was_error != NULL) *was_error = true;
            return false;
        }
        if (bytes_out != NULL) {
            *bytes_out = dsize;
        }
        /* Optional sidecar .b3 check for blobs */
        if (exp_blake3_out != NULL) {
            char b3path[FCI_MAX_PATH + 128U];
            if (file_remote_path(rc, kind, hex, ".b3", b3path, sizeof(b3path)) == FCI_OK &&
                fci_file_exists(b3path)) {
                uint8_t *b3d = NULL;
                size_t   b3l = 0;
                if (fci_read_file(b3path, 128U, &b3d, &b3l, NULL) == FCI_OK && b3l >= 64U) {
                    memcpy(exp_blake3_out, b3d, 64U);
                    exp_blake3_out[64] = '\0';
                }
                free(b3d);
            }
        }
        /* Optional sidecar .mac check for signed action manifests */
        if (action_mac_out != NULL) {
            char mpath[FCI_MAX_PATH + 128U];
            if (file_remote_path(rc, kind, hex, ".mac", mpath, sizeof(mpath)) == FCI_OK &&
                fci_file_exists(mpath)) {
                uint8_t *md = NULL;
                size_t   ml = 0;
                if (fci_read_file(mpath, 128U, &md, &ml, NULL) == FCI_OK && ml >= 64U) {
                    memcpy(action_mac_out, md, 64U);
                    action_mac_out[64] = '\0';
                }
                free(md);
            }
        }
        return true;
    }

    if (rc->backend != NULL) {
        fci_remote_object_t obj;
        memset(&obj, 0, sizeof(obj));
        obj.kind      = kind;
        obj.hex       = hex;
        obj.ext       = ext;
        obj.dest_path = dest_tmp;
        obj.max_bytes = read_cap;
        char tdir[FCI_MAX_PATH + 32U];
        if (local_cas != NULL) {
            (void)snprintf(tdir, sizeof(tdir), "%s/tmp", local_cas->root_dir);
            obj.tmp_dir = tdir;
        }
        fci_remote_object_result_t ores;
        memset(&ores, 0, sizeof(ores));
        bool berr = false;
        if (!fci_remote_backend_get(rc->backend, &obj, &ores, &berr)) {
            if (was_error != NULL) *was_error = berr;
            return false;
        }
        if (exp_blake3_out != NULL) memcpy(exp_blake3_out, ores.blake3_hex, 65U);
        if (action_mac_out != NULL) memcpy(action_mac_out, ores.action_mac, 65U);
        if (bytes_out != NULL) *bytes_out = ores.bytes;
        return true;
    }

    char uri[128];
    (void)snprintf(uri, sizeof(uri), "%s/%s", kind, hex);

    if (rc->scheme == FCI_REMOTE_HTTP) {
        http_resp_info_t info;
        if (!http_get_to_file(rc, uri, dest_tmp, read_cap, &info)) {
            if (was_error != NULL) *was_error = true;
            return false;
        }
        if (info.status_code == 200 && info.ok) {
            if (exp_blake3_out != NULL && info.blake3_hex[0] != '\0') {
                memcpy(exp_blake3_out, info.blake3_hex, 65U);
            }
            if (action_mac_out != NULL && info.action_mac[0] != '\0') {
                memcpy(action_mac_out, info.action_mac, 65U);
            }
            if (bytes_out != NULL) *bytes_out = info.bytes_received;
            return true;
        }
        if (info.status_code != 404 && was_error != NULL) {
            *was_error = true;
        }
        return false;
    }

    if (rc->scheme == FCI_REMOTE_HTTPS) {
        char tdir[FCI_MAX_PATH + 32U];
        (void)snprintf(tdir, sizeof(tdir), "%s/tmp", local_cas->root_dir);
        return https_curl_transfer(rc, false, uri, dest_tmp, NULL, NULL,
                                   rc->has_sign_key ? action_mac_out : NULL,
                                   tdir, read_cap, bytes_out);
    }

    return false;
}

static bool remote_put_file(fci_remote_cas_t *rc, const fci_cas_t *local_cas,
                            const char *kind, const char *hex, const char *ext,
                            const char *src_path, const char *content_type,
                            const char *blake3_hex, const char *action_mac,
                            uint64_t *bytes_out) {
    if (bytes_out != NULL) *bytes_out = 0;
    if (rc->read_only) return false;
    if (src_path == NULL || src_path[0] == '\0' || fci_path_has_parent_ref(src_path)) return false;

    if (rc->scheme == FCI_REMOTE_FILE) {
        char rpath[FCI_MAX_PATH + 128U];
        if (file_remote_path(rc, kind, hex, ext, rpath, sizeof(rpath)) != FCI_OK) return false;
        if (!rc_check_regular_bounded(src_path, rc_kind_size_cap(kind), NULL)) return false;
        if (ensure_parent_dir(rpath) != FCI_OK) return false;

        char rtmp[FCI_MAX_PATH + 192U];
        int  n = snprintf(rtmp, sizeof(rtmp), "%s.part_%lu_%llu_%llu",
                          rpath, rc_pid(), (unsigned long long)fci_now_ns(),
                          (unsigned long long)rc_next_seq());
        if (n < 0 || (size_t)n >= sizeof(rtmp)) return false;
        if (fci_copy_file(src_path, rtmp, NULL) != FCI_OK ||
            !rc_check_regular_bounded(rtmp, rc_kind_size_cap(kind), NULL)) {
            (void)fci_remove_file(rtmp);
            return false;
        }
        if (fci_move_file(rtmp, rpath, NULL) != FCI_OK) {
            (void)fci_remove_file(rtmp);
            return false;
        }
        if (blake3_hex != NULL && blake3_hex[0] != '\0') {
            char b3path[FCI_MAX_PATH + 128U];
            if (file_remote_path(rc, kind, hex, ".b3", b3path, sizeof(b3path)) == FCI_OK) {
                (void)fci_write_file_atomic(b3path, blake3_hex, 64U, 0644U, NULL);
            }
        }
        if (action_mac != NULL && action_mac[0] != '\0') {
            char mpath[FCI_MAX_PATH + 128U];
            if (file_remote_path(rc, kind, hex, ".mac", mpath, sizeof(mpath)) == FCI_OK) {
                (void)fci_write_file_atomic(mpath, action_mac, 64U, 0644U, NULL);
            }
        } else if (strcmp(kind, "ac") == 0) {
            char mpath[FCI_MAX_PATH + 128U];
            if (file_remote_path(rc, kind, hex, ".mac", mpath, sizeof(mpath)) == FCI_OK &&
                fci_file_exists(mpath)) {
                (void)fci_remove_file(mpath);
            }
        }
        fci_stat_t fst;
        if (bytes_out != NULL && fci_stat(rpath, &fst) == FCI_OK && fst.exists) {
            *bytes_out = fst.size;
        }
        return true;
    }

    if (rc->backend != NULL) {
        fci_remote_object_t obj;
        memset(&obj, 0, sizeof(obj));
        obj.kind         = kind;
        obj.hex          = hex;
        obj.ext          = ext;
        obj.content_type = content_type;
        obj.blake3_hex   = blake3_hex;
        obj.action_mac   = action_mac;
        obj.src_path     = src_path;
        obj.max_bytes    = rc_kind_size_cap(kind);
        char tdir[FCI_MAX_PATH + 32U];
        if (local_cas != NULL) {
            (void)snprintf(tdir, sizeof(tdir), "%s/tmp", local_cas->root_dir);
            obj.tmp_dir = tdir;
        }
        uint64_t sent = 0U;
        bool     ok   = fci_remote_backend_put(rc->backend, &obj, &sent);
        if (ok && bytes_out != NULL) *bytes_out = sent;
        return ok;
    }

    char uri[128];
    (void)snprintf(uri, sizeof(uri), "%s/%s", kind, hex);

    if (rc->scheme == FCI_REMOTE_HTTP) {
        return http_put_from_file(rc, uri, src_path, content_type, blake3_hex, action_mac,
                                  rc_kind_size_cap(kind), bytes_out);
    }
    if (rc->scheme == FCI_REMOTE_HTTPS) {
        char tdir[FCI_MAX_PATH + 32U];
        (void)snprintf(tdir, sizeof(tdir), "%s/tmp", local_cas->root_dir);
        uint64_t cap = rc_kind_size_cap(kind);
        return https_curl_transfer(rc, true, uri, src_path, blake3_hex, action_mac,
                                   NULL, tdir, cap, bytes_out);
    }
    return false;
}

/* ============================================================================
 * Public Action & Blob Remote CAS Operations (with BLAKE3 Verification)
 * ============================================================================ */

fci_status_t fci_remote_cas_fetch_action(fci_remote_cas_t *rc,
                                         const fci_cas_t *local_cas,
                                         const fci_digest_t *action_key,
                                         bool *hit_out) {
    if (hit_out != NULL) *hit_out = false;
    if (rc == NULL || local_cas == NULL || action_key == NULL) {
        return FCI_OK;
    }

    char hex[65];
    fci_digest_to_hex(action_key, hex);

    char local_obj[FCI_MAX_PATH + 128U];
    char local_meta[FCI_MAX_PATH + 128U];
    if (local_action_paths(local_cas, hex, local_obj, sizeof(local_obj),
                           local_meta, sizeof(local_meta)) != FCI_OK) {
        return FCI_OK;
    }

    char tmp_meta[FCI_MAX_PATH + 128U];
    if (make_tmp_file_path(local_cas, "ac", tmp_meta, sizeof(tmp_meta)) != FCI_OK) {
        return FCI_OK;
    }

    uint64_t meta_rx = 0;
    bool     had_err = false;
    char     got_mac[65];
    got_mac[0] = '\0';
    if (!remote_get_file(rc, local_cas, "ac", hex, ".json", tmp_meta, NULL,
                         rc->has_sign_key ? got_mac : NULL, 0U, &meta_rx, &had_err)) {
        (void)fci_remove_file(tmp_meta);
        fci_mutex_lock(rc->mu);
        rc->stats.misses++;
        if (had_err) rc->stats.errors++;
        fci_mutex_unlock(rc->mu);
        return FCI_OK;
    }

    /* Parse metadata with sJson to verify schema and extract expected archive BLAKE3 */
    uint8_t *mdata = NULL;
    size_t   mlen  = 0;
    if (fci_read_file(tmp_meta, RC_MAX_META_BYTES, &mdata, &mlen, NULL) != FCI_OK) {
        (void)fci_remove_file(tmp_meta);
        return FCI_OK;
    }

    /* When action manifest signing is enabled, authenticate the manifest bytes
     * and action key before trusting or parsing the manifest. */
    if (rc->has_sign_key) {
        char exp_mac[65];
        rc_compute_action_mac_buf(rc->sign_key, hex, mdata, mlen, exp_mac);
        if (!fci_is_hex64(got_mac) || !fci_ct_str_eq(got_mac, exp_mac)) {
            free(mdata);
            (void)fci_remove_file(tmp_meta);
            fci_mutex_lock(rc->mu);
            rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return FCI_OK;
        }
    }

    JsonArena *ja   = json_arena_create(NULL, mlen * 2U + 4096U);
    JsonError  jerr = JSON_OK;
    JsonValue *root = (ja != NULL) ? json_parse(ja, (const char *)mdata, mlen, &jerr) : NULL;
    if (ja == NULL || root == NULL || !json_is_object(root)) {
        free(mdata);
        if (ja != NULL) json_arena_destroy(ja);
        (void)fci_remove_file(tmp_meta);
        fci_mutex_lock(rc->mu);
        rc->stats.errors++;
        fci_mutex_unlock(rc->mu);
        return FCI_OK;
    }

    bool       has_archive = false;
    JsonValue *v           = NULL;
    if (json_obj_get(root, "has_archive", &v) == JSON_OK) {
        (void)json_get_bool(v, &has_archive);
    }

    char exp_arch_sha[65];
    exp_arch_sha[0] = '\0';
    if (has_archive && json_obj_get(root, "archive_blake3", &v) == JSON_OK && json_is_string(v)) {
        const char *s  = NULL;
        uint32_t    sl = 0;
        (void)json_get_string(v, &s, &sl);
        if (sl == 64U) {
            memcpy(exp_arch_sha, s, 64U);
            exp_arch_sha[64] = '\0';
        }
    }
    free(mdata);
    json_arena_destroy(ja);

    uint64_t obj_rx = 0;
    if (has_archive) {
        if (!fci_is_hex64(exp_arch_sha)) {
            (void)fci_remove_file(tmp_meta);
            fci_mutex_lock(rc->mu);
            rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return FCI_OK;
        }
        char tmp_obj[FCI_MAX_PATH + 128U];
        if (make_tmp_file_path(local_cas, "cas", tmp_obj, sizeof(tmp_obj)) != FCI_OK) {
            (void)fci_remove_file(tmp_meta);
            return FCI_OK;
        }
        bool oerr = false;
        if (!remote_get_file(rc, local_cas, "cas", hex, ".slz", tmp_obj, NULL, NULL,
                             0U, &obj_rx, &oerr)) {
            (void)fci_remove_file(tmp_obj);
            (void)fci_remove_file(tmp_meta);
            fci_mutex_lock(rc->mu);
            rc->stats.misses++;
            if (oerr) rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return FCI_OK;
        }

        /* Mandatory cryptographic BLAKE3-256 verification before committing to local CAS */
        fci_digest_t got_dig;
        char         got_hex[65];
        if (fci_blake3_file(tmp_obj, &got_dig, NULL, NULL) != FCI_OK) {
            (void)fci_remove_file(tmp_obj);
            (void)fci_remove_file(tmp_meta);
            return FCI_OK;
        }
        fci_digest_to_hex(&got_dig, got_hex);
        if (strcmp(got_hex, exp_arch_sha) != 0) {
            (void)fci_remove_file(tmp_obj);
            (void)fci_remove_file(tmp_meta);
            fci_mutex_lock(rc->mu);
            rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return FCI_OK;
        }

        if (ensure_parent_dir(local_obj) != FCI_OK ||
            fci_move_file(tmp_obj, local_obj, NULL) != FCI_OK) {
            (void)fci_remove_file(tmp_obj);
            (void)fci_remove_file(tmp_meta);
            return FCI_OK;
        }
    }

    if (ensure_parent_dir(local_meta) != FCI_OK ||
        fci_move_file(tmp_meta, local_meta, NULL) != FCI_OK) {
        (void)fci_remove_file(tmp_meta);
        return FCI_OK;
    }

    fci_mutex_lock(rc->mu);
    rc->stats.hits++;
    rc->stats.verified_downloads++;
    rc->stats.bytes_rx += meta_rx + obj_rx;
    fci_mutex_unlock(rc->mu);
    if (hit_out != NULL) *hit_out = true;
    return FCI_OK;
}

void fci_remote_cas_push_action(fci_remote_cas_t *rc,
                                const fci_cas_t *local_cas,
                                const fci_digest_t *action_key) {
    if (rc == NULL || rc->read_only || local_cas == NULL || action_key == NULL) {
        return;
    }
    char hex[65];
    fci_digest_to_hex(action_key, hex);

    char local_obj[FCI_MAX_PATH + 128U];
    char local_meta[FCI_MAX_PATH + 128U];
    if (local_action_paths(local_cas, hex, local_obj, sizeof(local_obj),
                           local_meta, sizeof(local_meta)) != FCI_OK) {
        return;
    }
    if (!fci_file_exists(local_meta)) {
        return;
    }

    uint64_t tx_total = 0;
    /* Upload .slz archive first so metadata never points to an absent remote archive */
    if (fci_file_exists(local_obj)) {
        fci_digest_t odig;
        char         ohex[65];
        ohex[0] = '\0';
        if (fci_blake3_file(local_obj, &odig, NULL, NULL) == FCI_OK) {
            fci_digest_to_hex(&odig, ohex);
        }
        uint64_t otx = 0;
        if (!remote_put_file(rc, local_cas, "cas", hex, ".slz", local_obj,
                             "application/octet-stream", ohex, NULL, &otx)) {
            fci_mutex_lock(rc->mu);
            rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return;
        }
        tx_total += otx;
    }

    char meta_mac[65];
    meta_mac[0] = '\0';
    if (rc->has_sign_key) {
        uint8_t *mdata = NULL;
        size_t   mlen  = 0U;
        if (fci_read_file(local_meta, RC_MAX_META_BYTES, &mdata, &mlen, NULL) != FCI_OK ||
            mdata == NULL) {
            free(mdata);
            fci_mutex_lock(rc->mu);
            rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return;
        }
        rc_compute_action_mac_buf(rc->sign_key, hex, mdata, mlen, meta_mac);
        free(mdata);
    }

    uint64_t mtx = 0;
    if (remote_put_file(rc, local_cas, "ac", hex, ".json", local_meta,
                        "application/json", NULL,
                        (meta_mac[0] != '\0') ? meta_mac : NULL, &mtx)) {
        tx_total += mtx;
        fci_mutex_lock(rc->mu);
        rc->stats.uploads++;
        rc->stats.bytes_tx += tx_total;
        fci_mutex_unlock(rc->mu);
    } else {
        fci_mutex_lock(rc->mu);
        rc->stats.errors++;
        fci_mutex_unlock(rc->mu);
    }
}

static fci_status_t fetch_blob_bounded(fci_remote_cas_t *rc,
                                       const fci_cas_t *local_cas,
                                       const fci_digest_t *key,
                                       uint64_t max_bytes,
                                       bool *hit_out) {
    if (hit_out != NULL) *hit_out = false;
    if (rc == NULL || local_cas == NULL || key == NULL) {
        return FCI_OK;
    }

    char hex[65];
    fci_digest_to_hex(key, hex);

    char lpath[FCI_MAX_PATH + 128U];
    char tpath[FCI_MAX_PATH + 128U];
    if (local_blob_path(local_cas, hex, lpath, sizeof(lpath)) != FCI_OK ||
        make_tmp_file_path(local_cas, "blob", tpath, sizeof(tpath)) != FCI_OK) {
        return FCI_OK;
    }

    uint64_t rx      = 0;
    bool     had_err = false;
    if (!remote_get_file(rc, local_cas, "blobs", hex, ".blob", tpath, NULL, NULL,
                         max_bytes, &rx, &had_err)) {
        (void)fci_remove_file(tpath);
        fci_mutex_lock(rc->mu);
        rc->stats.misses++;
        if (had_err) rc->stats.errors++;
        fci_mutex_unlock(rc->mu);
        return FCI_OK;
    }
    fci_stat_t tst;
    uint64_t effective_cap = (max_bytes > 0U) ? max_bytes : rc_kind_size_cap("blobs");
    if (fci_stat(tpath, &tst) != FCI_OK || !tst.exists || tst.is_dir ||
        tst.size > effective_cap || (max_bytes > 0U && rx > max_bytes)) {
        (void)fci_remove_file(tpath);
        fci_mutex_lock(rc->mu);
        rc->stats.misses++;
        fci_mutex_unlock(rc->mu);
        return FCI_OK;
    }

    /* The blob key is its BLAKE3 digest. Always verify the downloaded bytes
     * against the key itself: the sidecar/header is optional, may be missing
     * after a crash, and is not trustworthy on its own. */
    fci_digest_t got_dig;
    char         got_hex[65];
    if (fci_blake3_file(tpath, &got_dig, NULL, NULL) != FCI_OK) {
        (void)fci_remove_file(tpath);
        return FCI_OK;
    }
    fci_digest_to_hex(&got_dig, got_hex);
    if (strcmp(got_hex, hex) != 0) {
        (void)fci_remove_file(tpath);
        fci_mutex_lock(rc->mu);
        rc->stats.errors++;
        fci_mutex_unlock(rc->mu);
        return FCI_OK;
    }

    if (ensure_parent_dir(lpath) != FCI_OK || fci_move_file(tpath, lpath, NULL) != FCI_OK) {
        (void)fci_remove_file(tpath);
        return FCI_OK;
    }

    fci_mutex_lock(rc->mu);
    rc->stats.hits++;
    rc->stats.verified_downloads++;
    rc->stats.bytes_rx += rx;
    fci_mutex_unlock(rc->mu);
    if (hit_out != NULL) *hit_out = true;
    return FCI_OK;
}

fci_status_t fci_remote_cas_fetch_blob(fci_remote_cas_t *rc,
                                       const fci_cas_t *local_cas,
                                       const fci_digest_t *key,
                                       bool *hit_out) {
    return fetch_blob_bounded(rc, local_cas, key, 0U, hit_out);
}

fci_status_t fci_remote_cas_fetch_blob_bounded(fci_remote_cas_t *rc,
                                               const fci_cas_t *local_cas,
                                               const fci_digest_t *key,
                                               uint64_t max_bytes,
                                               bool *hit_out) {
    return fetch_blob_bounded(rc, local_cas, key, max_bytes, hit_out);
}

static bool push_blob_internal(fci_remote_cas_t *rc,
                               const fci_cas_t *local_cas,
                               const fci_digest_t *key) {
    if (rc == NULL || rc->read_only || local_cas == NULL || key == NULL) {
        return true; /* read-only/invalid inputs are a deliberate no-op */
    }
    char hex[65];
    fci_digest_to_hex(key, hex);

    char lpath[FCI_MAX_PATH + 128U];
    if (local_blob_path(local_cas, hex, lpath, sizeof(lpath)) != FCI_OK ||
        !fci_file_exists(lpath)) {
        return false;
    }

    fci_digest_t bdig;
    char         bhex[65];
    bhex[0] = '\0';
    if (fci_blake3_file(lpath, &bdig, NULL, NULL) == FCI_OK) {
        fci_digest_to_hex(&bdig, bhex);
    }

    uint64_t tx = 0;
    bool ok = remote_put_file(rc, local_cas, "blobs", hex, ".blob", lpath,
                              "application/octet-stream", bhex, NULL, &tx);
    fci_mutex_lock(rc->mu);
    if (ok) {
        rc->stats.uploads++;
        rc->stats.bytes_tx += tx;
    } else {
        rc->stats.errors++;
    }
    fci_mutex_unlock(rc->mu);
    return ok;
}

void fci_remote_cas_push_blob(fci_remote_cas_t *rc,
                              const fci_cas_t *local_cas,
                              const fci_digest_t *key) {
    (void)push_blob_internal(rc, local_cas, key);
}

fci_status_t fci_remote_cas_push_blob_checked(fci_remote_cas_t *rc,
                                              const fci_cas_t *local_cas,
                                              const fci_digest_t *key) {
    if (rc == NULL || local_cas == NULL || key == NULL) return FCI_ERR_INVAL;
    if (rc->read_only) return FCI_OK;
    return push_blob_internal(rc, local_cas, key) ? FCI_OK : FCI_ERR_IO;
}

static void cc_action_remote_key(const fci_digest_t *action_key, fci_digest_t *out) {
    static const char k_dom[] = "fastci-cc-ac-v1";
    fci_blake3_t h;
    fci_blake3_init(&h);
    fci_blake3_update(&h, k_dom, sizeof(k_dom));
    fci_blake3_update(&h, action_key->bytes, 32U);
    fci_blake3_final(&h, out);
}

static bool cc_fetch_content_blob_staged(fci_remote_cas_t *rc,
                                         const fci_cas_t *local_cas,
                                         const char content_hex[65],
                                         const fci_digest_t *dest_key,
                                         char tmp_out[FCI_MAX_PATH + 128U],
                                         char dst_out[FCI_MAX_PATH + 128U],
                                         bool *needs_move_out,
                                         uint64_t *rx_out,
                                         bool *was_error) {
    tmp_out[0]      = '\0';
    dst_out[0]      = '\0';
    *needs_move_out = false;
    *rx_out         = 0;
    *was_error      = false;

    char dest_hex[65];
    fci_digest_to_hex(dest_key, dest_hex);
    if (local_blob_path(local_cas, dest_hex, dst_out, FCI_MAX_PATH + 128U) != FCI_OK) {
        *was_error = true;
        return false;
    }
    if (fci_file_exists(dst_out)) {
        fci_digest_t ldig;
        if (fci_blake3_file(dst_out, &ldig, NULL, NULL) == FCI_OK) {
            char lhex[65];
            fci_digest_to_hex(&ldig, lhex);
            if (strcmp(lhex, content_hex) == 0) {
                return true;
            }
        }
    }

    if (make_tmp_file_path(local_cas, "ccblob", tmp_out, FCI_MAX_PATH + 128U) != FCI_OK) {
        *was_error = true;
        return false;
    }

    char exp_b3[65];
    bool had_err = false;
    if (!remote_get_file(rc, local_cas, "blobs", content_hex, ".blob", tmp_out,
                         exp_b3, NULL, 0U, rx_out, &had_err)) {
        (void)fci_remove_file(tmp_out);
        tmp_out[0] = '\0';
        *was_error = had_err;
        return false;
    }

    fci_digest_t got;
    if (fci_blake3_file(tmp_out, &got, NULL, NULL) != FCI_OK) {
        (void)fci_remove_file(tmp_out);
        tmp_out[0] = '\0';
        *was_error = true;
        return false;
    }
    char got_hex[65];
    fci_digest_to_hex(&got, got_hex);
    if (strcmp(got_hex, content_hex) != 0 ||
        (exp_b3[0] != '\0' && strcmp(got_hex, exp_b3) != 0)) {
        (void)fci_remove_file(tmp_out);
        tmp_out[0] = '\0';
        *was_error = true;
        return false;
    }

    *needs_move_out = true;
    return true;
}

fci_status_t fci_remote_cas_fetch_cc_action(fci_remote_cas_t *rc,
                                            const fci_cas_t *local_cas,
                                            const fci_digest_t *action_key,
                                            const fci_digest_t *out_keys,
                                            size_t out_count,
                                            const bool *optional_outputs,
                                            const fci_digest_t *stdout_key,
                                            const fci_digest_t *stderr_key,
                                            bool *out_present,
                                            bool *hit_out) {
    if (hit_out != NULL) *hit_out = false;
    if (rc == NULL || local_cas == NULL || action_key == NULL ||
        out_keys == NULL || out_count == 0U || out_count > 4U) {
        return FCI_OK;
    }

    fci_digest_t ac_key;
    cc_action_remote_key(action_key, &ac_key);
    char ac_hex[65];
    fci_digest_to_hex(&ac_key, ac_hex);

    char tmp_meta[FCI_MAX_PATH + 128U];
    if (make_tmp_file_path(local_cas, "ccac", tmp_meta, sizeof(tmp_meta)) != FCI_OK) {
        return FCI_OK;
    }

    uint64_t meta_rx = 0;
    bool     had_err = false;
    char     exp_meta_b3[65];
    char     got_mac[65];
    got_mac[0] = '\0';
    if (!remote_get_file(rc, local_cas, "ac", ac_hex, ".json", tmp_meta,
                         exp_meta_b3, rc->has_sign_key ? got_mac : NULL,
                         0U, &meta_rx, &had_err)) {
        (void)fci_remove_file(tmp_meta);
        fci_mutex_lock(rc->mu);
        rc->stats.misses++;
        if (had_err) rc->stats.errors++;
        fci_mutex_unlock(rc->mu);
        return FCI_OK;
    }

    uint8_t *mdata = NULL;
    size_t   mlen  = 0;
    if (fci_read_file(tmp_meta, 64U * 1024U, &mdata, &mlen, NULL) != FCI_OK) {
        (void)fci_remove_file(tmp_meta);
        fci_mutex_lock(rc->mu);
        rc->stats.errors++;
        fci_mutex_unlock(rc->mu);
        return FCI_OK;
    }
    (void)fci_remove_file(tmp_meta);

    if (rc->has_sign_key) {
        char exp_mac[65];
        rc_compute_action_mac_buf(rc->sign_key, ac_hex, mdata, mlen, exp_mac);
        if (!fci_is_hex64(got_mac) || !fci_ct_str_eq(got_mac, exp_mac)) {
            free(mdata);
            fci_mutex_lock(rc->mu);
            rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return FCI_OK;
        }
    }

    if (exp_meta_b3[0] != '\0') {
        fci_digest_t mdig;
        char         mhex[65];
        fci_blake3(mdata, mlen, &mdig);
        fci_digest_to_hex(&mdig, mhex);
        if (strcmp(mhex, exp_meta_b3) != 0) {
            free(mdata);
            fci_mutex_lock(rc->mu);
            rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return FCI_OK;
        }
    }

    JsonArena *ja   = json_arena_create(NULL, mlen * 2U + 4096U);
    JsonError  jerr = JSON_OK;
    JsonValue *root = (ja != NULL) ? json_parse(ja, (const char *)mdata, mlen, &jerr) : NULL;
    if (ja == NULL || root == NULL || !json_is_object(root)) {
        free(mdata);
        if (ja != NULL) json_arena_destroy(ja);
        fci_mutex_lock(rc->mu);
        rc->stats.errors++;
        fci_mutex_unlock(rc->mu);
        return FCI_OK;
    }

    bool     parse_ok        = false;
    bool     clean_miss      = false;
    bool     rem_present[4]  = { false, false, false, false };
    char     rem_out_hex[4][65];
    bool     rem_has_stdout  = false;
    char     rem_stdout_hex[65];
    bool     rem_has_stderr  = false;
    char     rem_stderr_hex[65];
    memset(rem_out_hex, 0, sizeof(rem_out_hex));
    rem_stdout_hex[0] = '\0';
    rem_stderr_hex[0] = '\0';

    JsonValue  *v        = NULL;
    int64_t     schema   = 0;
    int64_t     rem_cnt  = 0;
    const char *kind_str = NULL;
    uint32_t    kind_len = 0;

    if (json_obj_get(root, "schema", &v) == JSON_OK && json_get_int(v, &schema) == JSON_OK &&
        schema == 1 &&
        json_obj_get(root, "kind", &v) == JSON_OK && json_is_string(v) &&
        json_get_string(v, &kind_str, &kind_len) == JSON_OK &&
        kind_len == 12U && memcmp(kind_str, "cc-action-v1", 12U) == 0 &&
        json_obj_get(root, "out_count", &v) == JSON_OK && json_get_int(v, &rem_cnt) == JSON_OK &&
        rem_cnt == (int64_t)out_count &&
        json_obj_get(root, "outputs", &v) == JSON_OK && json_is_array(v)) {
        uint32_t arr_n = 0;
        if (json_get_arr_len(v, &arr_n) == JSON_OK && arr_n == (uint32_t)out_count) {
            parse_ok = true;
            for (size_t i = 0; i < out_count; ++i) {
                JsonValue *elem = NULL;
                JsonValue *pv   = NULL;
                JsonValue *bv   = NULL;
                bool       pres = false;
                if (json_arr_get(v, (uint32_t)i, &elem) != JSON_OK || !json_is_object(elem) ||
                    json_obj_get(elem, "present", &pv) != JSON_OK ||
                    json_get_bool(pv, &pres) != JSON_OK) {
                    parse_ok = false;
                    break;
                }
                rem_present[i] = pres;
                if (pres) {
                    const char *bs = NULL;
                    uint32_t    bl = 0;
                    fci_digest_t parsed_dig;
                    char         raw_hex[65];
                    if (json_obj_get(elem, "blake3", &bv) != JSON_OK || !json_is_string(bv) ||
                        json_get_string(bv, &bs, &bl) != JSON_OK || bl != 64U) {
                        parse_ok = false;
                        break;
                    }
                    memcpy(raw_hex, bs, 64U);
                    raw_hex[64] = '\0';
                    if (!fci_is_hex64(raw_hex) || !fci_digest_from_hex(raw_hex, &parsed_dig)) {
                        parse_ok = false;
                        break;
                    }
                    fci_digest_to_hex(&parsed_dig, rem_out_hex[i]);
                } else if (optional_outputs == NULL || !optional_outputs[i]) {
                    parse_ok = false;
                    break;
                }
            }
            if (parse_ok && json_obj_get(root, "has_stdout", &v) == JSON_OK) {
                (void)json_get_bool(v, &rem_has_stdout);
            }
            if (parse_ok && rem_has_stdout) {
                const char *ss = NULL;
                uint32_t    sl = 0;
                fci_digest_t parsed_dig;
                char         raw_hex[65];
                if (json_obj_get(root, "stdout_blake3", &v) != JSON_OK || !json_is_string(v) ||
                    json_get_string(v, &ss, &sl) != JSON_OK || sl != 64U) {
                    parse_ok = false;
                } else {
                    memcpy(raw_hex, ss, 64U);
                    raw_hex[64] = '\0';
                    if (!fci_is_hex64(raw_hex) || !fci_digest_from_hex(raw_hex, &parsed_dig)) {
                        parse_ok = false;
                    } else {
                        fci_digest_to_hex(&parsed_dig, rem_stdout_hex);
                    }
                }
            }
            if (parse_ok && json_obj_get(root, "has_stderr", &v) == JSON_OK) {
                (void)json_get_bool(v, &rem_has_stderr);
            }
            if (parse_ok && rem_has_stderr) {
                const char *es = NULL;
                uint32_t    el = 0;
                fci_digest_t parsed_dig;
                char         raw_hex[65];
                if (json_obj_get(root, "stderr_blake3", &v) != JSON_OK || !json_is_string(v) ||
                    json_get_string(v, &es, &el) != JSON_OK || el != 64U) {
                    parse_ok = false;
                } else {
                    memcpy(raw_hex, es, 64U);
                    raw_hex[64] = '\0';
                    if (!fci_is_hex64(raw_hex) || !fci_digest_from_hex(raw_hex, &parsed_dig)) {
                        parse_ok = false;
                    } else {
                        fci_digest_to_hex(&parsed_dig, rem_stderr_hex);
                    }
                }
            }
            if (parse_ok &&
                ((stdout_key != NULL && !rem_has_stdout) ||
                 (stderr_key != NULL && !rem_has_stderr))) {
                clean_miss = true;
            }
        }
    }

    free(mdata);
    json_arena_destroy(ja);

    if (!parse_ok || clean_miss) {
        fci_mutex_lock(rc->mu);
        if (clean_miss) {
            rc->stats.misses++;
        } else {
            rc->stats.errors++;
        }
        fci_mutex_unlock(rc->mu);
        return FCI_OK;
    }

    /* Stage and cryptographically verify every required content blob before
     * committing any entry into local CAS. */
    struct {
        const char         *content_hex;
        const fci_digest_t *dest_key;
    } fetch_items[6];
    size_t fetch_n = 0;

    for (size_t i = 0; i < out_count; ++i) {
        if (!rem_present[i]) continue;
        fetch_items[fetch_n].content_hex = rem_out_hex[i];
        fetch_items[fetch_n].dest_key    = &out_keys[i];
        fetch_n++;
    }
    if (stdout_key != NULL) {
        fetch_items[fetch_n].content_hex = rem_stdout_hex;
        fetch_items[fetch_n].dest_key    = stdout_key;
        fetch_n++;
    }
    if (stderr_key != NULL) {
        fetch_items[fetch_n].content_hex = rem_stderr_hex;
        fetch_items[fetch_n].dest_key    = stderr_key;
        fetch_n++;
    }

    char     staged_tmp[6][FCI_MAX_PATH + 128U];
    char     staged_dst[6][FCI_MAX_PATH + 128U];
    bool     staged_move[6];
    size_t   staged_n     = 0;
    uint64_t total_rx     = meta_rx;
    uint64_t verified_cnt = 0;
    bool     blob_ok      = true;
    bool     blob_err     = false;

    for (size_t i = 0; i < fetch_n; ++i) {
        uint64_t rx  = 0;
        bool     err = false;
        if (!cc_fetch_content_blob_staged(rc, local_cas,
                                          fetch_items[i].content_hex,
                                          fetch_items[i].dest_key,
                                          staged_tmp[staged_n], staged_dst[staged_n],
                                          &staged_move[staged_n], &rx, &err)) {
            blob_ok  = false;
            blob_err = err;
            break;
        }
        total_rx += rx;
        if (staged_move[staged_n]) verified_cnt++;
        staged_n++;
    }

    if (!blob_ok) {
        for (size_t i = 0; i < staged_n; ++i) {
            if (staged_move[i] && staged_tmp[i][0] != '\0') {
                (void)fci_remove_file(staged_tmp[i]);
            }
        }
        fci_mutex_lock(rc->mu);
        if (blob_err) {
            rc->stats.errors++;
        } else {
            rc->stats.misses++;
        }
        fci_mutex_unlock(rc->mu);
        return FCI_OK;
    }

    for (size_t i = 0; i < staged_n; ++i) {
        if (!staged_move[i]) continue;
        if (ensure_parent_dir(staged_dst[i]) != FCI_OK ||
            fci_move_file(staged_tmp[i], staged_dst[i], NULL) != FCI_OK) {
            for (size_t j = i; j < staged_n; ++j) {
                if (staged_move[j] && staged_tmp[j][0] != '\0') {
                    (void)fci_remove_file(staged_tmp[j]);
                }
            }
            fci_mutex_lock(rc->mu);
            rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return FCI_OK;
        }
    }

    if (out_present != NULL) {
        for (size_t i = 0; i < out_count; ++i) {
            out_present[i] = rem_present[i];
        }
    }

    fci_mutex_lock(rc->mu);
    rc->stats.hits++;
    rc->stats.verified_downloads += verified_cnt;
    rc->stats.bytes_rx += total_rx;
    fci_mutex_unlock(rc->mu);

    if (hit_out != NULL) *hit_out = true;
    return FCI_OK;
}

static bool cc_push_local_blob_as_content(fci_remote_cas_t *rc,
                                          const fci_cas_t *local_cas,
                                          const fci_digest_t *local_key,
                                          const char *skip_if_hex,
                                          char content_hex_out[65],
                                          uint64_t *tx_out) {
    content_hex_out[0] = '\0';
    *tx_out            = 0;

    char lhex[65];
    fci_digest_to_hex(local_key, lhex);
    char lpath[FCI_MAX_PATH + 128U];
    if (local_blob_path(local_cas, lhex, lpath, sizeof(lpath)) != FCI_OK ||
        !fci_file_exists(lpath)) {
        return false;
    }

    fci_digest_t cdig;
    if (fci_blake3_file(lpath, &cdig, NULL, NULL) != FCI_OK) {
        return false;
    }
    fci_digest_to_hex(&cdig, content_hex_out);
    if (skip_if_hex != NULL && skip_if_hex[0] != '\0' &&
        strcmp(content_hex_out, skip_if_hex) == 0) {
        return true;
    }

    return remote_put_file(rc, local_cas, "blobs", content_hex_out, ".blob", lpath,
                           "application/octet-stream", content_hex_out, NULL, tx_out);
}

void fci_remote_cas_push_cc_action(fci_remote_cas_t *rc,
                                   const fci_cas_t *local_cas,
                                   const fci_digest_t *action_key,
                                   const fci_digest_t *out_keys,
                                   const bool *out_present,
                                   size_t out_count,
                                   const fci_digest_t *stdout_key,
                                   const fci_digest_t *stderr_key) {
    if (rc == NULL || rc->read_only || local_cas == NULL || action_key == NULL ||
        out_keys == NULL || out_count == 0U || out_count > 4U) {
        return;
    }

    bool     present[4] = { false, false, false, false };
    char     out_hex[4][65];
    char     stdout_hex[65];
    char     stderr_hex[65];
    memset(out_hex, 0, sizeof(out_hex));
    stdout_hex[0] = '\0';
    stderr_hex[0] = '\0';

    uint64_t total_tx = 0;

    /* Upload all content-addressed blobs FIRST so no reader ever observes a
     * dangling action manifest. */
    for (size_t i = 0; i < out_count; ++i) {
        present[i] = (out_present == NULL) ? true : out_present[i];
        if (!present[i]) continue;
        uint64_t tx = 0;
        if (!cc_push_local_blob_as_content(rc, local_cas, &out_keys[i], NULL,
                                           out_hex[i], &tx)) {
            fci_mutex_lock(rc->mu);
            rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return;
        }
        total_tx += tx;
    }
    if (stdout_key != NULL) {
        uint64_t tx = 0;
        if (!cc_push_local_blob_as_content(rc, local_cas, stdout_key, NULL,
                                           stdout_hex, &tx)) {
            fci_mutex_lock(rc->mu);
            rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return;
        }
        total_tx += tx;
    }
    if (stderr_key != NULL) {
        uint64_t tx = 0;
        if (!cc_push_local_blob_as_content(rc, local_cas, stderr_key, stdout_hex,
                                           stderr_hex, &tx)) {
            fci_mutex_lock(rc->mu);
            rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return;
        }
        total_tx += tx;
    }

    char   json_buf[1536];
    size_t pos = 0;
    int    w   = snprintf(json_buf, sizeof(json_buf),
                          "{\"schema\":1,\"kind\":\"cc-action-v1\",\"out_count\":%zu,\"outputs\":[",
                          out_count);
    if (w < 0 || (size_t)w >= sizeof(json_buf)) return;
    pos = (size_t)w;

    for (size_t i = 0; i < out_count; ++i) {
        w = snprintf(json_buf + pos, sizeof(json_buf) - pos,
                     "%s{\"present\":%s,\"blake3\":\"%s\"}",
                     i == 0 ? "" : ",",
                     present[i] ? "true" : "false",
                     present[i] ? out_hex[i] : "");
        if (w < 0 || pos + (size_t)w >= sizeof(json_buf)) return;
        pos += (size_t)w;
    }
    w = snprintf(json_buf + pos, sizeof(json_buf) - pos,
                 "],\"has_stdout\":%s,\"stdout_blake3\":\"%s\","
                 "\"has_stderr\":%s,\"stderr_blake3\":\"%s\"}\n",
                 stdout_key != NULL ? "true" : "false", stdout_hex,
                 stderr_key != NULL ? "true" : "false", stderr_hex);
    if (w < 0 || pos + (size_t)w >= sizeof(json_buf)) return;
    pos += (size_t)w;

    char tmp_meta[FCI_MAX_PATH + 128U];
    if (make_tmp_file_path(local_cas, "ccacput", tmp_meta, sizeof(tmp_meta)) != FCI_OK) {
        return;
    }
    if (fci_write_file_atomic(tmp_meta, json_buf, pos, 0644U, NULL) != FCI_OK) {
        (void)fci_remove_file(tmp_meta);
        return;
    }

    fci_digest_t mdig;
    fci_blake3(json_buf, pos, &mdig);
    char mhex[65];
    fci_digest_to_hex(&mdig, mhex);

    fci_digest_t ac_key;
    cc_action_remote_key(action_key, &ac_key);
    char ac_hex[65];
    fci_digest_to_hex(&ac_key, ac_hex);

    char ac_mac[65];
    ac_mac[0] = '\0';
    if (rc->has_sign_key) {
        rc_compute_action_mac_buf(rc->sign_key, ac_hex,
                                  (const uint8_t *)json_buf, pos, ac_mac);
    }

    uint64_t mtx = 0;
    bool     ok  = false;
    if (!fci_path_has_parent_ref(tmp_meta)) {
        ok = remote_put_file(rc, local_cas, "ac", ac_hex, ".json", tmp_meta,
                             "application/json", mhex,
                             (ac_mac[0] != '\0') ? ac_mac : NULL, &mtx);
    }
    (void)fci_remove_file(tmp_meta);

    fci_mutex_lock(rc->mu);
    if (ok) {
        rc->stats.uploads++;
        rc->stats.bytes_tx += total_tx + mtx;
    } else {
        rc->stats.errors++;
    }
    fci_mutex_unlock(rc->mu);
}

/* ============================================================================
 * Public Reachability Check & Pure Route Validator
 * ============================================================================ */

fci_status_t fci_remote_cas_ping(fci_remote_cas_t *rc, uint64_t *rtt_ns_out,
                                 char *detail, size_t detail_cap) {
    if (rtt_ns_out != NULL) *rtt_ns_out = 0;
    if (detail != NULL && detail_cap > 0) detail[0] = '\0';
    if (rc == NULL) return FCI_ERR_INVAL;

    uint64_t t0 = fci_now_ns();
    if (rc->scheme == FCI_REMOTE_FILE) {
        fci_stat_t st;
        if (fci_stat(rc->file_root, &st) == FCI_OK && st.exists && st.is_dir) {
            if (rtt_ns_out != NULL) *rtt_ns_out = fci_now_ns() - t0;
            if (detail != NULL && detail_cap > 0) {
                (void)snprintf(detail, detail_cap, "file:// directory ready (%s)", rc->file_root);
            }
            return FCI_OK;
        }
        if (detail != NULL && detail_cap > 0) {
            (void)snprintf(detail, detail_cap, "file:// directory missing (%s)", rc->file_root);
        }
        return FCI_ERR_NOTFOUND;
    }

    if (rc->backend != NULL) {
        return fci_remote_backend_ping(rc->backend, rtt_ns_out, detail, detail_cap);
    }

    if (rc->scheme == FCI_REMOTE_HTTP) {
        fci_sock_t s = sock_connect_rc(rc);
        if (s == FCI_INVALID_SOCK) {
            if (detail != NULL && detail_cap > 0) {
                (void)snprintf(detail, detail_cap, "connect failed (%s:%s)", rc->host, rc->port_str);
            }
            return FCI_ERR_IO;
        }
        char host_hdr[320];
        if (!http_format_host_header(rc, host_hdr, sizeof(host_hdr))) {
            fci_sock_close(s);
            return FCI_ERR_INVAL;
        }
        char req[1024];
        int  rlen = snprintf(req, sizeof(req),
                             "GET %s/healthz HTTP/1.1\r\n"
                             "Host: %s\r\n"
                             "User-Agent: FastCi/%s\r\n"
                             "Connection: close\r\n\r\n",
                             rc->prefix, host_hdr, FCI_VERSION_STR);
        uint64_t ping_deadline_ns = fci_now_ns() + (uint64_t)rc->timeout_ms * 1000000ULL;
        if (rlen <= 0 || (size_t)rlen >= sizeof(req) ||
            fci_sock_send_all_deadline(s, (const uint8_t *)req, (size_t)rlen,
                                       ping_deadline_ns) != FCI_NET_IO_OK) {
            fci_sock_close(s);
            return FCI_ERR_IO;
        }
        uint8_t rbuf[2048];
        size_t  rpos    = 0U;
        size_t  hdr_end = 0U;
        while (rpos < sizeof(rbuf) - 1U) {
            int64_t rn = 0;
            if (fci_sock_recv_some_deadline(s, rbuf + rpos, sizeof(rbuf) - 1U - rpos,
                                            ping_deadline_ns, &rn) != FCI_NET_IO_OK ||
                rn <= 0) {
                break;
            }
            rpos += (size_t)rn;
            for (size_t i = 0U; i + 4U <= rpos; ++i) {
                if (rbuf[i] == '\r' && rbuf[i + 1U] == '\n' &&
                    rbuf[i + 2U] == '\r' && rbuf[i + 3U] == '\n') {
                    hdr_end = i + 4U;
                    break;
                }
            }
            if (hdr_end > 0U) {
                break;
            }
        }
        fci_sock_close(s);
        if (rpos == 0U) return FCI_ERR_IO;
        rbuf[rpos] = '\0';
        size_t hdr_len = (hdr_end >= 4U) ? (hdr_end - 4U) : rpos;
        http_resp_info_t info;
        if (!http_parse_headers((const char *)rbuf, hdr_len, &info)) {
            return FCI_ERR_IO;
        }
        if (rtt_ns_out != NULL) *rtt_ns_out = fci_now_ns() - t0;
        if (detail != NULL && detail_cap > 0) {
            (void)snprintf(detail, detail_cap, "HTTP %d (%s:%s)",
                           info.status_code, rc->host, rc->port_str);
        }
        return (info.status_code >= 200 && info.status_code < 400) ? FCI_OK : FCI_ERR_IO;
    }

    if (rc->scheme == FCI_REMOTE_HTTPS) {
        char full_url[FCI_MAX_PATH + 64U];
        int  un = snprintf(full_url, sizeof(full_url), "%s/healthz", rc->raw_url);
        if (un <= 0 || (size_t)un >= sizeof(full_url)) return FCI_ERR_LIMIT;
        const char *argv[8] = {"curl", "--silent", "--fail", "--max-time", "5", full_url, NULL};
        fci_proc_spec_t spec;
        memset(&spec, 0, sizeof(spec));
        spec.argv             = argv;
        spec.argc             = 6U;
        spec.timeout_ms       = 6000U;
        spec.max_output_bytes = 4096U;
        fci_proc_result_t pres;
        fci_status_t st = fci_proc_run(&spec, &pres, NULL);
        bool ok = (st == FCI_OK && !pres.timed_out && pres.exit_code == 0);
        fci_proc_result_free(&pres);
        if (rtt_ns_out != NULL) *rtt_ns_out = fci_now_ns() - t0;
        if (detail != NULL && detail_cap > 0) {
            (void)snprintf(detail, detail_cap, ok ? "HTTPS /healthz OK" : "HTTPS /healthz unreachable");
        }
        return ok ? FCI_OK : FCI_ERR_IO;
    }
    return FCI_ERR_INVAL;
}

bool fci_remote_cas_validate_route(const char *uri,
                                   char *kind_out, size_t kind_cap,
                                   char *hex_out, size_t hex_cap) {
    if (uri == NULL) return false;
    const char *kind = NULL;
    const char *hex  = NULL;
    if (strncmp(uri, "/ac/", 4U) == 0) {
        kind = "ac";
        hex  = uri + 4U;
    } else if (strncmp(uri, "/cas/", 5U) == 0) {
        kind = "cas";
        hex  = uri + 5U;
    } else if (strncmp(uri, "/blobs/", 7U) == 0) {
        kind = "blobs";
        hex  = uri + 7U;
    } else {
        return false;
    }
    if (!fci_is_hex64(hex)) {
        return false;
    }
    if (kind_out != NULL && kind_cap > 0) {
        size_t klen = strlen(kind);
        if (klen >= kind_cap) klen = kind_cap - 1U;
        memcpy(kind_out, kind, klen);
        kind_out[klen] = '\0';
    }
    if (hex_out != NULL && hex_cap > 0) {
        size_t hlen = 64U; /* guaranteed by fci_is_hex64(hex) */
        if (hlen >= hex_cap) hlen = hex_cap - 1U;
        memcpy(hex_out, hex, hlen);
        hex_out[hlen] = '\0';
    }
    return true;
}

/* ============================================================================
 * Built-in Multi-Threaded HTTP/1.1 Remote CAS Server (`fastci remote-serve`)
 * ============================================================================ */

typedef struct {
    const fci_remote_serve_opts_t *opts;
    uint8_t                        sign_key[FCI_BLAKE3_OUT_LEN];
    bool                           has_sign_key;
    fci_mutex_t                   *mu;
    fci_cond_t                    *cv;
    fci_mutex_t                   *prune_mu;
    fci_sock_t                     queue[RC_SRV_QUEUE_CAP];
    size_t                         q_head;
    size_t                         q_tail;
    size_t                         q_count;
    bool                           stopping;
    uint32_t                       workers;
    uint64_t                       req_total;
    uint64_t                       hits;
    uint64_t                       misses;
    uint64_t                       puts;
    uint64_t                       errors;
    uint64_t                       bytes_rx;
    uint64_t                       bytes_tx;
    uint64_t                       storage_bytes;
} srv_ctx_t;

typedef struct {
    char     path[FCI_MAX_PATH];
    char     hex[65];
    int64_t  mtime_ns;
    uint64_t size;
    bool     is_action;
    bool     is_mac;
    bool     is_blob;
    bool     referenced;
    bool     removed;
} srv_file_ent_t;

static bool srv_is_hex_ch(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

static bool srv_extract_blob_hex(const char *path, char hex_out[65]) {
    const char *base = path;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    size_t n = strlen(base);
    if (n != 69U || strcmp(base + 64U, ".blob") != 0) return false;
    for (size_t i = 0U; i < 64U; ++i) {
        if (!srv_is_hex_ch((unsigned char)base[i])) return false;
    }
    memcpy(hex_out, base, 64U);
    hex_out[64] = '\0';
    return true;
}

static bool srv_is_action_json(const char *path) {
    size_t n = strlen(path);
    return n > 5U && strcmp(path + n - 5U, ".json") == 0;
}

static bool srv_is_action_mac(const char *path) {
    size_t n = strlen(path);
    return n > 9U && strcmp(path + n - 9U, ".json.mac") == 0;
}

typedef struct {
    char (*items)[65];
    size_t count;
    size_t cap;
} srv_hex_set_t;

static int cmp_hex65(const void *a, const void *b) {
    return memcmp(a, b, 64U);
}

static void srv_hex_set_collect_json(const char *path, srv_hex_set_t *set) {
    if (path == NULL || path[0] == '\0' || fci_path_has_parent_ref(path)) {
        return;
    }
    fci_stat_t st;
    if (fci_stat(path, &st) != FCI_OK || !st.exists || st.is_dir || st.is_symlink) {
        return;
    }
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (fci_read_file(path, 256U * 1024U, &data, &len, NULL) != FCI_OK || data == NULL) {
        free(data);
        return;
    }
    for (size_t i = 0U; i + 66U <= len; ++i) {
        if (data[i] != '"') continue;
        bool ok = true;
        for (size_t j = 0U; j < 64U; ++j) {
            if (!srv_is_hex_ch(data[i + 1U + j])) {
                ok = false;
                break;
            }
        }
        if (ok && data[i + 65U] == '"') {
            if (set->count == set->cap) {
                size_t ncap = (set->cap == 0U) ? 64U : (set->cap * 2U);
                char (*ni)[65] = (char (*)[65])realloc(set->items, ncap * sizeof(*ni));
                if (ni == NULL) break;
                set->items = ni;
                set->cap   = ncap;
            }
            memcpy(set->items[set->count], data + i + 1U, 64U);
            set->items[set->count][64] = '\0';
            set->count++;
            i += 65U;
        }
    }
    free(data);
}

static bool srv_hex_set_contains(const srv_hex_set_t *set, const char hex[65]) {
    if (set->count == 0U || set->items == NULL) return false;
    return bsearch(hex, set->items, set->count, sizeof(set->items[0]), cmp_hex65) != NULL;
}

static void srv_mark_referenced_blobs(srv_file_ent_t *ents, size_t ecnt) {
    for (size_t i = 0U; i < ecnt; ++i) {
        ents[i].referenced = false;
    }
    srv_hex_set_t refs;
    memset(&refs, 0, sizeof(refs));
    for (size_t i = 0U; i < ecnt; ++i) {
        if (!ents[i].removed && ents[i].is_action) {
            srv_hex_set_collect_json(ents[i].path, &refs);
        }
    }
    if (refs.count > 1U) {
        qsort(refs.items, refs.count, sizeof(refs.items[0]), cmp_hex65);
    }
    for (size_t i = 0U; i < ecnt; ++i) {
        if (!ents[i].removed && ents[i].is_blob && srv_hex_set_contains(&refs, ents[i].hex)) {
            ents[i].referenced = true;
        }
    }
    free(refs.items);
}

static int cmp_srv_file_ent(const void *a, const void *b) {
    const srv_file_ent_t *x = (const srv_file_ent_t *)a;
    const srv_file_ent_t *y = (const srv_file_ent_t *)b;
    if (x->mtime_ns < y->mtime_ns) return -1;
    if (x->mtime_ns > y->mtime_ns) return 1;
    return 0;
}

/* In-flight PUTs stage as *.part / *.tmp.* and are renamed on commit. Pruning
 * one of those would make a concurrent upload fail its rename. */
static bool srv_is_staging_name(const char *rel_path) {
    const char *base = rel_path;
    for (const char *p = rel_path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    if (strstr(base, ".tmp.") != NULL) {
        return true;
    }
    size_t n = strlen(base);
    return n >= 5U && strcmp(base + n - 5U, ".part") == 0;
}

static uint64_t srv_scan_storage_bytes(const char *storage_dir) {
    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    if (fci_walk_files(storage_dir, true, &files, NULL) != FCI_OK) {
        return 0;
    }
    uint64_t total = 0;
    for (size_t i = 0; i < files.count; ++i) {
        if (srv_is_staging_name(files.paths[i])) {
            continue;
        }
        char fp[FCI_MAX_PATH];
        if (fci_path_join(fp, sizeof(fp), storage_dir, files.paths[i]) == FCI_OK) {
            fci_stat_t fst;
            if (fci_stat(fp, &fst) == FCI_OK && fst.exists && !fst.is_dir) {
                total += fst.size;
            }
        }
    }
    fci_str_list_free(&files);
    return total;
}

/* Hash a file through the already-open stream and report the exact number of
 * bytes hashed. The body is later sent from the same descriptor, so a
 * concurrent PUT (atomic rename) cannot make X-FastCi-Blake3/Content-Length
 * describe a different version than the bytes on the wire. */
static bool http_stream_hash(FILE *fp, uint64_t *size_out, char hex_out[65]) {
    if (fp == NULL || size_out == NULL || hex_out == NULL) {
        return false;
    }
    fci_blake3_t h;
    fci_blake3_init(&h);
    uint8_t *chunk = (uint8_t *)malloc(RC_IO_CHUNK);
    if (chunk == NULL) {
        return false;
    }
    uint64_t total = 0U;
    bool     ok    = true;
    for (;;) {
        size_t n = fread(chunk, 1U, RC_IO_CHUNK, fp);
        if (n == 0) {
            if (ferror(fp) != 0) {
                ok = false;
            }
            break;
        }
        fci_blake3_update(&h, chunk, n);
        total += (uint64_t)n;
    }
    free(chunk);
    if (!ok || fseek(fp, 0L, SEEK_SET) != 0) {
        return false;
    }
    fci_digest_t dig;
    fci_blake3_final(&h, &dig);
    fci_digest_to_hex(&dig, hex_out);
    *size_out = total;
    return true;
}

static void srv_maybe_prune(srv_ctx_t *ctx, const char *keep_path) {
    if (ctx->opts->max_mb == 0U) return;
    if (ctx->opts->max_mb > UINT64_MAX / (1024ULL * 1024ULL)) return;
    uint64_t limit_bytes = ctx->opts->max_mb * 1024ULL * 1024ULL;
    fci_mutex_lock(ctx->mu);
    uint64_t cur = ctx->storage_bytes;
    fci_mutex_unlock(ctx->mu);
    if (cur <= limit_bytes) return;

    fci_mutex_lock(ctx->prune_mu);
    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    if (fci_walk_files(ctx->opts->storage_dir, true, &files, NULL) == FCI_OK && files.count > 0) {
        srv_file_ent_t *ents = (srv_file_ent_t *)calloc(files.count, sizeof(srv_file_ent_t));
        size_t          ecnt = 0;
        uint64_t        sum  = 0;
        if (ents != NULL) {
            for (size_t i = 0; i < files.count; ++i) {
                if (srv_is_staging_name(files.paths[i])) {
                    continue;
                }
                char fp[FCI_MAX_PATH];
                if (fci_path_join(fp, sizeof(fp), ctx->opts->storage_dir, files.paths[i]) == FCI_OK) {
                    fci_stat_t fst;
                    if (fci_stat(fp, &fst) == FCI_OK && fst.exists && !fst.is_dir) {
                        (void)snprintf(ents[ecnt].path, sizeof(ents[ecnt].path), "%s", fp);
                        ents[ecnt].mtime_ns  = fst.mtime_ns;
                        ents[ecnt].size      = fst.size;
                        ents[ecnt].is_action = srv_is_action_json(fp);
                        ents[ecnt].is_mac    = srv_is_action_mac(fp);
                        ents[ecnt].is_blob   = srv_extract_blob_hex(fp, ents[ecnt].hex);
                        sum += fst.size;
                        ecnt++;
                    }
                }
            }
            if (sum > limit_bytes && ecnt > 1U) {
                qsort(ents, ecnt, sizeof(srv_file_ent_t), cmp_srv_file_ent);
                uint64_t target = (limit_bytes * 85ULL) / 100ULL;

                /* Pass 1: evict oldest unreferenced blobs and misc files while
                 * preserving every blob referenced by a live action manifest,
                 * action MAC sidecars, and the just-committed keep_path. */
                srv_mark_referenced_blobs(ents, ecnt);
                for (size_t i = 0; i < ecnt && sum > target; ++i) {
                    if (ents[i].removed || ents[i].is_action || ents[i].is_mac || ents[i].referenced) continue;
                    if (keep_path != NULL && strcmp(ents[i].path, keep_path) == 0) continue;
                    if (fci_remove_file(ents[i].path) == FCI_OK) {
                        ents[i].removed = true;
                        sum = (sum >= ents[i].size) ? (sum - ents[i].size) : 0ULL;
                    }
                }

                /* Pass 2: if still over target, evict oldest action manifests first
                 * (along with their optional .mac sidecars) and then any blobs they
                 * no longer reference so live manifests never point to missing blobs. */
                if (sum > target) {
                    for (size_t i = 0; i < ecnt && sum > target; ++i) {
                        if (ents[i].removed || !ents[i].is_action) continue;
                        if (keep_path != NULL && strcmp(ents[i].path, keep_path) == 0) continue;
                        if (fci_remove_file(ents[i].path) == FCI_OK) {
                            ents[i].removed = true;
                            sum = (sum >= ents[i].size) ? (sum - ents[i].size) : 0ULL;
                            char mpath[FCI_MAX_PATH + 16U];
                            int  mn = snprintf(mpath, sizeof(mpath), "%s.mac", ents[i].path);
                            if (mn > 0 && (size_t)mn < sizeof(mpath) && fci_file_exists(mpath)) {
                                fci_stat_t mst;
                                uint64_t   msz = 0ULL;
                                if (fci_stat(mpath, &mst) == FCI_OK && mst.exists) msz = mst.size;
                                if (fci_remove_file(mpath) == FCI_OK) {
                                    sum = (sum >= msz) ? (sum - msz) : 0ULL;
                                }
                            }
                            srv_mark_referenced_blobs(ents, ecnt);
                            for (size_t j = 0; j < ecnt && sum > target; ++j) {
                                if (ents[j].removed || !ents[j].is_blob || ents[j].referenced) {
                                    continue;
                                }
                                if (keep_path != NULL && strcmp(ents[j].path, keep_path) == 0) {
                                    continue;
                                }
                                if (fci_remove_file(ents[j].path) == FCI_OK) {
                                    ents[j].removed = true;
                                    sum = (sum >= ents[j].size) ? (sum - ents[j].size) : 0ULL;
                                }
                            }
                        }
                    }
                }
            }
            fci_mutex_lock(ctx->mu);
            ctx->storage_bytes = sum;
            fci_mutex_unlock(ctx->mu);
            free(ents);
        }
        fci_str_list_free(&files);
    }
    fci_mutex_unlock(ctx->prune_mu);
}

static bool srv_claim_request(srv_ctx_t *ctx, bool *is_last_out) {
    bool allowed = true;
    bool is_last = false;
    fci_mutex_lock(ctx->mu);
    if (ctx->opts->max_requests > 0U) {
        if (ctx->req_total >= (uint64_t)ctx->opts->max_requests) {
            allowed       = false;
            ctx->stopping = true;
            fci_cond_broadcast(ctx->cv);
        } else {
            ctx->req_total++;
            if (ctx->req_total >= (uint64_t)ctx->opts->max_requests) {
                is_last       = true;
                ctx->stopping = true;
                fci_cond_broadcast(ctx->cv);
            }
        }
    } else {
        ctx->req_total++;
    }
    fci_mutex_unlock(ctx->mu);
    if (is_last_out != NULL) *is_last_out = is_last;
    return allowed;
}

static void srv_send_simple(fci_sock_t c, int code, const char *reason,
                            const char *body, bool keep_alive) {
    size_t blen = (body != NULL) ? strlen(body) : 0U;
    char   resp[1024];
    int    n = snprintf(resp, sizeof(resp),
                        "HTTP/1.1 %d %s\r\n"
                        "Server: FastCi/%s\r\n"
                        "Content-Type: application/json\r\n"
                        "Content-Length: %zu\r\n"
                        "Connection: %s\r\n\r\n%s",
                        code, reason, FCI_VERSION_STR, blen,
                        keep_alive ? "keep-alive" : "close",
                        body ? body : "");
    if (n > 0 && (size_t)n < sizeof(resp)) {
        (void)fci_sock_send_all(c, (const uint8_t *)resp, (size_t)n);
    }
}

static bool srv_route_path(const char *uri, const char *storage_dir,
                           char *fs_path, size_t fs_cap,
                           char *kind_out, size_t kind_cap,
                           char *hex_out, size_t hex_cap) {
    char kind[16];
    char hex[65];
    if (!fci_remote_cas_validate_route(uri, kind, sizeof(kind), hex, sizeof(hex))) {
        return false;
    }
    const char *kind_lit = NULL;
    const char *ext      = NULL;
    if (strcmp(kind, "ac") == 0) {
        kind_lit = "ac";
        ext      = ".json";
    } else if (strcmp(kind, "cas") == 0) {
        kind_lit = "cas";
        ext      = ".slz";
    } else if (strcmp(kind, "blobs") == 0) {
        kind_lit = "blobs";
        ext      = ".blob";
    } else {
        return false;
    }
    /* Re-encode the validated 64-hex digest through binary decoding + fixed
     * lookup formatting so no raw network bytes flow into filesystem paths. */
    fci_digest_t dig;
    if (!fci_digest_from_hex(hex, &dig)) {
        return false;
    }
    char clean_hex[65];
    fci_digest_to_hex(&dig, clean_hex);
    char pfx[3] = {clean_hex[0], clean_hex[1], '\0'};
    int  n = snprintf(fs_path, fs_cap, "%s/%s/%s/%s%s", storage_dir, kind_lit, pfx, clean_hex, ext);
    if (n <= 0 || (size_t)n >= fs_cap) return false;
    if (kind_out != NULL && kind_cap > 0U) {
        size_t klen = strlen(kind_lit);
        if (klen >= kind_cap) klen = kind_cap - 1U;
        memcpy(kind_out, kind_lit, klen);
        kind_out[klen] = '\0';
    }
    if (hex_out != NULL && hex_cap > 0U) {
        size_t hlen = 64U;
        if (hlen >= hex_cap) hlen = hex_cap - 1U;
        memcpy(hex_out, clean_hex, hlen);
        hex_out[hlen] = '\0';
    }
    return true;
}

/* Strict RFC 9110/9112 HTTP/1.1 framing helpers for Remote CAS server */
static bool http_is_tchar(uint8_t ch) {
    if ((ch >= '0' && ch <= '9') ||
        (ch >= 'A' && ch <= 'Z') ||
        (ch >= 'a' && ch <= 'z')) {
        return true;
    }
    switch (ch) {
        case '!': case '#': case '$': case '%': case '&': case '\'':
        case '*': case '+': case '-': case '.': case '^': case '_':
        case '`': case '|': case '~':
            return true;
        default:
            return false;
    }
}

static bool http_name_ieq(const uint8_t *name, size_t nlen, const char *lit) {
    size_t llen = strlen(lit);
    if (nlen != llen) return false;
    for (size_t i = 0; i < nlen; ++i) {
        uint8_t a = name[i];
        uint8_t b = (uint8_t)lit[i];
        if (a >= 'A' && a <= 'Z') a = (uint8_t)(a + 32U);
        if (b >= 'A' && b <= 'Z') b = (uint8_t)(b + 32U);
        if (a != b) return false;
    }
    return true;
}

static bool http_parse_content_length(const uint8_t *val, size_t vlen, uint64_t *out) {
    if (val == NULL || vlen == 0U || out == NULL) {
        return false;
    }
    uint64_t acc = 0U;
    for (size_t i = 0; i < vlen; ++i) {
        uint8_t ch = val[i];
        if (ch < '0' || ch > '9') {
            return false;
        }
        uint64_t digit = (uint64_t)(ch - '0');
        if (acc > ((uint64_t)INT64_MAX - digit) / 10ULL) {
            return false;
        }
        acc = acc * 10ULL + digit;
    }
    *out = acc;
    return true;
}

static bool http_parse_request_line(const uint8_t *line, size_t len,
                                    char *method, size_t mcap,
                                    char *uri, size_t ucap,
                                    char *proto, size_t pcap) {
    if (line == NULL || len == 0U) return false;
    size_t i = 0;

    size_t m_start = i;
    while (i < len && line[i] != ' ') {
        if (!http_is_tchar(line[i])) return false;
        i++;
    }
    size_t m_len = i - m_start;
    if (m_len == 0U || m_len >= mcap || i >= len || line[i] != ' ') return false;
    i++; /* exact single SP */

    size_t u_start = i;
    while (i < len && line[i] != ' ') {
        if (line[i] <= 0x20U || line[i] >= 0x7FU) return false;
        i++;
    }
    size_t u_len = i - u_start;
    if (u_len == 0U || u_len >= ucap || i >= len || line[i] != ' ') return false;
    i++; /* exact single SP */

    size_t p_start = i;
    size_t p_len   = len - p_start;
    if (p_len != 8U || p_len >= pcap) return false;
    if (memcmp(line + p_start, "HTTP/1.1", 8U) != 0 &&
        memcmp(line + p_start, "HTTP/1.0", 8U) != 0) {
        return false;
    }

    memcpy(method, line + m_start, m_len);
    method[m_len] = '\0';
    memcpy(uri, line + u_start, u_len);
    uri[u_len] = '\0';
    memcpy(proto, line + p_start, p_len);
    proto[p_len] = '\0';
    return true;
}

static bool http_value_has_token_ci(const uint8_t *val, size_t vlen, const char *tok) {
    size_t tlen = strlen(tok);
    size_t i    = 0;
    while (i < vlen) {
        while (i < vlen && (val[i] == ' ' || val[i] == '\t' || val[i] == ',')) i++;
        size_t start = i;
        while (i < vlen && val[i] != ',') i++;
        size_t end = i;
        while (end > start && (val[end - 1U] == ' ' || val[end - 1U] == '\t')) end--;
        if (end - start == tlen && http_name_ieq(val + start, tlen, tok)) {
            return true;
        }
    }
    return false;
}

static void srv_count_error(srv_ctx_t *ctx) {
    fci_mutex_lock(ctx->mu);
    ctx->errors++;
    fci_mutex_unlock(ctx->mu);
}

static void srv_handle_connection(fci_sock_t c, srv_ctx_t *ctx) {
    const fci_remote_serve_opts_t *opts = ctx->opts;
    fci_sock_set_nodelay(c);
    uint32_t io_timeout_ms = (opts->timeout_ms > 0U) ? opts->timeout_ms
                                                     : (uint32_t)RC_SRV_DEFAULT_TO_MS;
    fci_sock_set_timeouts(c, io_timeout_ms);

    uint8_t hbuf[RC_HDR_BUF_MAX];
    size_t  hlen     = 0;
    uint32_t req_idx = 0;

    for (;;) {
        uint64_t req_start_ns = fci_now_ns();
        uint64_t req_deadline_ns =
            req_start_ns + (uint64_t)io_timeout_ms * 1000000ULL;
        uint32_t wait_budget_ms = (req_idx == 0U) ? 15000U
                                                  : ((opts->max_requests > 0U) ? 1500U : 2500U);
        if (wait_budget_ms > io_timeout_ms) wait_budget_ms = io_timeout_ms;
        uint64_t idle_deadline_ns =
            req_start_ns + (uint64_t)wait_budget_ms * 1000000ULL;

        /* Poll before blocking on an idle keep-alive socket so shutdown is immediate.
         * Every request also has an absolute header deadline so a trickled byte
         * stream cannot hold a worker forever (slowloris). */
        if (hlen == 0) {
            for (;;) {
                fci_mutex_lock(ctx->mu);
                bool stop = ctx->stopping;
                fci_mutex_unlock(ctx->mu);
                if (stop) return;
                uint64_t now = fci_now_ns();
                if (now >= idle_deadline_ns) return;
                uint64_t slice = now + 50ULL * 1000000ULL;
                if (slice > idle_deadline_ns) slice = idle_deadline_ns;
                int sr = fci_sock_wait_ready(c, false, slice);
                if (sr > 0) break;
                if (sr < 0) return;
            }
        }

        size_t hdr_end = 0;
        bool   hdr_timed_out = false;
        for (size_t i = 0; i + 4U <= hlen; ++i) {
            if (hbuf[i] == '\r' && hbuf[i + 1U] == '\n' &&
                hbuf[i + 2U] == '\r' && hbuf[i + 3U] == '\n') {
                hdr_end = i + 4U;
                break;
            }
        }
        while (hdr_end == 0 && hlen < sizeof(hbuf)) {
            int64_t n = 0;
            fci_net_io_result_t rr = fci_sock_recv_some_deadline(c, hbuf + hlen,
                                                                sizeof(hbuf) - hlen,
                                                                req_deadline_ns, &n);
            if (rr == FCI_NET_IO_TIMEOUT) {
                hdr_timed_out = true;
                break;
            }
            if (rr != FCI_NET_IO_OK || n <= 0) break;
            hlen += (size_t)n;
            for (size_t i = 0; i + 4U <= hlen; ++i) {
                if (hbuf[i] == '\r' && hbuf[i + 1U] == '\n' &&
                    hbuf[i + 2U] == '\r' && hbuf[i + 3U] == '\n') {
                    hdr_end = i + 4U;
                    break;
                }
            }
        }
        if (hdr_end == 0) {
            if (hdr_timed_out) {
                if (hlen > 0) {
                    srv_count_error(ctx);
                    srv_send_simple(c, 408, "Request Timeout",
                                    "{\"error\":\"header timeout\"}", false);
                }
                return;
            }
            if (hlen > 0) {
                srv_send_simple(c, 400, "Bad Request", "{\"error\":\"malformed headers\"}", false);
            }
            return;
        }

        bool is_last = false;
        if (!srv_claim_request(ctx, &is_last)) {
            srv_send_simple(c, 503, "Service Unavailable", "{\"error\":\"shutting down\"}", false);
            return;
        }
        req_idx++;

        /* Reject embedded NUL bytes inside the header block */
        for (size_t i = 0; i < hdr_end; ++i) {
            if (hbuf[i] == 0x00U) {
                srv_count_error(ctx);
                srv_send_simple(c, 400, "Bad Request", "{\"error\":\"malformed headers\"}", false);
                return;
            }
        }

        /* Parse request line strictly delimited by CRLF (reject bare CR/LF) */
        char   method[16];
        char   uri[256];
        char   proto[16];
        size_t first_crlf = 0;
        while (first_crlf + 1U < hdr_end &&
               !(hbuf[first_crlf] == '\r' && hbuf[first_crlf + 1U] == '\n')) {
            if (hbuf[first_crlf] == '\r' || hbuf[first_crlf] == '\n') {
                srv_count_error(ctx);
                srv_send_simple(c, 400, "Bad Request", "{\"error\":\"bare CR/LF in request line\"}", false);
                return;
            }
            first_crlf++;
        }
        if (first_crlf + 1U >= hdr_end ||
            !http_parse_request_line(hbuf, first_crlf,
                                     method, sizeof(method),
                                     uri, sizeof(uri),
                                     proto, sizeof(proto))) {
            srv_count_error(ctx);
            srv_send_simple(c, 400, "Bad Request", "{\"error\":\"bad request line\"}", false);
            return;
        }

        bool     keep_alive            = (strcmp(proto, "HTTP/1.1") == 0) && !is_last;
        bool     has_transfer_encoding = false;
        bool     has_content_length    = false;
        bool     dup_content_length    = false;
        bool     bad_content_length    = false;
        bool     bad_blake3_hdr        = false;
        bool     bad_mac_hdr           = false;
        uint64_t content_len           = 0;
        char     auth_tok[512];
        char     req_b3[65];
        char     req_mac[65];
        auth_tok[0] = '\0';
        req_b3[0]   = '\0';
        req_mac[0]  = '\0';

        /* Parse header fields directly from hbuf (no truncation blind spots) */
        size_t pos       = first_crlf + 2U;
        size_t hdr_limit = hdr_end - 2U; /* points to final terminating CRLF */
        while (pos < hdr_limit) {
            size_t start = pos;
            while (pos + 1U < hdr_end && !(hbuf[pos] == '\r' && hbuf[pos + 1U] == '\n')) {
                if (hbuf[pos] == '\r' || hbuf[pos] == '\n') {
                    srv_count_error(ctx);
                    srv_send_simple(c, 400, "Bad Request", "{\"error\":\"bare CR/LF in header\"}", false);
                    return;
                }
                pos++;
            }
            if (pos + 1U >= hdr_end) {
                srv_count_error(ctx);
                srv_send_simple(c, 400, "Bad Request", "{\"error\":\"malformed header line\"}", false);
                return;
            }
            size_t         llen = pos - start;
            const uint8_t *line = hbuf + start;
            pos += 2U; /* skip CRLF */
            if (llen == 0U) {
                break;
            }
            /* Reject obs-fold (RFC 9112 section 5.2) */
            if (line[0] == ' ' || line[0] == '\t') {
                srv_count_error(ctx);
                srv_send_simple(c, 400, "Bad Request", "{\"error\":\"obs-fold not permitted\"}", false);
                return;
            }

            /* Find ':' and validate every field-name byte as RFC 9110 tchar (no whitespace before ':') */
            size_t colon = 0;
            while (colon < llen && line[colon] != ':') {
                if (!http_is_tchar(line[colon])) {
                    srv_count_error(ctx);
                    srv_send_simple(c, 400, "Bad Request", "{\"error\":\"invalid header field name\"}", false);
                    return;
                }
                colon++;
            }
            if (colon == 0U || colon >= llen) {
                srv_count_error(ctx);
                srv_send_simple(c, 400, "Bad Request", "{\"error\":\"malformed header field\"}", false);
                return;
            }

            const uint8_t *name = line;
            size_t         nlen = colon;

            size_t v_start = colon + 1U;
            size_t v_end   = llen;
            while (v_start < v_end && (line[v_start] == ' ' || line[v_start] == '\t')) v_start++;
            while (v_end > v_start && (line[v_end - 1U] == ' ' || line[v_end - 1U] == '\t')) v_end--;
            const uint8_t *val  = line + v_start;
            size_t         vlen = v_end - v_start;

            /* Reject control characters in header field values */
            for (size_t vi = 0; vi < vlen; ++vi) {
                if ((val[vi] < 0x20U && val[vi] != '\t') || val[vi] == 0x7FU) {
                    srv_count_error(ctx);
                    srv_send_simple(c, 400, "Bad Request", "{\"error\":\"control char in header value\"}", false);
                    return;
                }
            }

            if (http_name_ieq(name, nlen, "transfer-encoding")) {
                has_transfer_encoding = true;
            } else if (http_name_ieq(name, nlen, "content-length")) {
                if (has_content_length) {
                    dup_content_length = true;
                } else {
                    has_content_length = true;
                    if (!http_parse_content_length(val, vlen, &content_len)) {
                        bad_content_length = true;
                    }
                }
            } else if (http_name_ieq(name, nlen, "connection")) {
                if (http_value_has_token_ci(val, vlen, "close")) {
                    keep_alive = false;
                } else if (http_value_has_token_ci(val, vlen, "keep-alive") && !is_last) {
                    keep_alive = true;
                }
            } else if (http_name_ieq(name, nlen, "authorization")) {
                if (vlen >= 7U && http_name_ieq(val, 7U, "bearer ")) {
                    size_t ti = 7U;
                    while (ti < vlen && (val[ti] == ' ' || val[ti] == '\t')) ti++;
                    size_t tl = vlen - ti;
                    if (tl < sizeof(auth_tok)) {
                        memcpy(auth_tok, val + ti, tl);
                        auth_tok[tl] = '\0';
                    }
                }
            } else if (http_name_ieq(name, nlen, "x-fastci-blake3")) {
                if (vlen == 64U) {
                    memcpy(req_b3, val, 64U);
                    req_b3[64] = '\0';
                } else {
                    bad_blake3_hdr = true;
                }
            } else if (http_name_ieq(name, nlen, "x-fastci-action-mac")) {
                if (vlen == 64U) {
                    memcpy(req_mac, val, 64U);
                    req_mac[64] = '\0';
                } else {
                    bad_mac_hdr = true;
                }
            }
        }

        /* Enforce strict RFC 9112 framing BEFORE any route dispatch; close connection on any ambiguity */
        if (has_transfer_encoding && has_content_length) {
            srv_count_error(ctx);
            srv_send_simple(c, 400, "Bad Request",
                            "{\"error\":\"conflicting transfer-encoding and content-length\"}", false);
            return;
        }
        if (has_transfer_encoding) {
            srv_count_error(ctx);
            srv_send_simple(c, 501, "Not Implemented",
                            "{\"error\":\"transfer-encoding not supported\"}", false);
            return;
        }
        if (dup_content_length) {
            srv_count_error(ctx);
            srv_send_simple(c, 400, "Bad Request",
                            "{\"error\":\"duplicate content-length\"}", false);
            return;
        }
        if (bad_content_length) {
            srv_count_error(ctx);
            srv_send_simple(c, 400, "Bad Request",
                            "{\"error\":\"invalid content-length\"}", false);
            return;
        }
        if ((strcmp(method, "GET") == 0 || strcmp(method, "HEAD") == 0) &&
            has_content_length && content_len > 0U) {
            srv_count_error(ctx);
            srv_send_simple(c, 400, "Bad Request",
                            "{\"error\":\"unexpected request body on GET/HEAD\"}", false);
            return;
        }
        if (strcmp(method, "PUT") == 0) {
            if (!has_content_length) {
                srv_count_error(ctx);
                srv_send_simple(c, 411, "Length Required",
                                "{\"error\":\"content-length required for PUT\"}", false);
                return;
            }
            if (content_len > (uint64_t)RC_MAX_BODY_BYTES) {
                srv_count_error(ctx);
                srv_send_simple(c, 413, "Payload Too Large",
                                "{\"error\":\"body exceeds limit\"}", false);
                return;
            }
        }

        if (strcmp(method, "GET") == 0 && strcmp(uri, "/healthz") == 0) {
            char hb[160];
            (void)snprintf(hb, sizeof(hb),
                           "{\"status\":\"ok\",\"service\":\"fastci-remote-cas\",\"version\":\"%s\"}",
                           FCI_VERSION_STR);
            srv_send_simple(c, 200, "OK", hb, keep_alive);
            size_t rem = hlen - hdr_end;
            if (!keep_alive) return;
            if (rem > 0) memmove(hbuf, hbuf + hdr_end, rem);
            hlen = rem;
            continue;
        }

        /* Enforce optional Bearer tokens in constant time.
         * Supports split RBAC: bearer_token grants read+write, read_token
         * grants GET/HEAD/metrics only and returns 403 Forbidden on PUT. */
        bool has_rw_tok  = (opts->bearer_token != NULL && opts->bearer_token[0] != '\0');
        bool has_ro_tok  = (opts->read_token != NULL && opts->read_token[0] != '\0');
        bool token_is_ro = false;
        if (has_rw_tok || has_ro_tok) {
            bool rw_match = has_rw_tok && fci_ct_str_eq(auth_tok, opts->bearer_token);
            bool ro_match = has_ro_tok && fci_ct_str_eq(auth_tok, opts->read_token);
            if (!rw_match && !ro_match) {
                fci_mutex_lock(ctx->mu);
                ctx->errors++;
                fci_mutex_unlock(ctx->mu);
                srv_send_simple(c, 401, "Unauthorized", "{\"error\":\"invalid bearer token\"}", false);
                return;
            }
            if (!rw_match && ro_match) {
                token_is_ro = true;
            }
        }

        if (strcmp(method, "GET") == 0 && strcmp(uri, "/metrics") == 0) {
            uint64_t m_req, m_hits, m_miss, m_puts, m_err, m_rx, m_tx, m_sb;
            uint32_t m_w;
            fci_mutex_lock(ctx->mu);
            m_req  = ctx->req_total;
            m_hits = ctx->hits;
            m_miss = ctx->misses;
            m_puts = ctx->puts;
            m_err  = ctx->errors;
            m_rx   = ctx->bytes_rx;
            m_tx   = ctx->bytes_tx;
            m_sb   = ctx->storage_bytes;
            m_w    = ctx->workers;
            fci_mutex_unlock(ctx->mu);
            char mb[512];
            (void)snprintf(mb, sizeof(mb),
                           "{\"requests\":%llu,\"hits\":%llu,\"misses\":%llu,\"puts\":%llu,"
                           "\"errors\":%llu,\"bytes_rx\":%llu,\"bytes_tx\":%llu,"
                           "\"storage_bytes\":%llu,\"workers\":%u}",
                           (unsigned long long)m_req, (unsigned long long)m_hits,
                           (unsigned long long)m_miss, (unsigned long long)m_puts,
                           (unsigned long long)m_err, (unsigned long long)m_rx,
                           (unsigned long long)m_tx, (unsigned long long)m_sb, (unsigned)m_w);
            srv_send_simple(c, 200, "OK", mb, keep_alive);
            size_t rem = hlen - hdr_end;
            if (!keep_alive) return;
            if (rem > 0) memmove(hbuf, hbuf + hdr_end, rem);
            hlen = rem;
            continue;
        }

        char fs_path[FCI_MAX_PATH];
        char route_kind[16];
        char route_hex[65];
        if (!srv_route_path(uri, opts->storage_dir, fs_path, sizeof(fs_path),
                            route_kind, sizeof(route_kind),
                            route_hex, sizeof(route_hex))) {
            srv_count_error(ctx);
            bool route_ka = keep_alive && (content_len == 0U) && (strcmp(method, "PUT") != 0);
            srv_send_simple(c, 404, "Not Found", "{\"error\":\"invalid CAS route\"}", route_ka);
            if (!route_ka) return;
            size_t rem = hlen - hdr_end;
            if (rem > 0) memmove(hbuf, hbuf + hdr_end, rem);
            hlen = rem;
            continue;
        }

        if (strcmp(method, "GET") == 0 || strcmp(method, "HEAD") == 0) {
            fci_stat_t fst;
            if (fci_stat(fs_path, &fst) != FCI_OK || !fst.exists || fst.is_dir) {
                fci_mutex_lock(ctx->mu);
                ctx->misses++;
                fci_mutex_unlock(ctx->mu);
                srv_send_simple(c, 404, "Not Found", "{\"error\":\"not found\"}", keep_alive);
                size_t rem = hlen - hdr_end;
                if (!keep_alive) return;
                if (rem > 0) memmove(hbuf, hbuf + hdr_end, rem);
                hlen = rem;
                continue;
            }
            FILE *fp = fci_fopen_utf8(fs_path, "rb");
            if (fp == NULL) {
                fci_mutex_lock(ctx->mu);
                ctx->misses++;
                fci_mutex_unlock(ctx->mu);
                srv_send_simple(c, 404, "Not Found", "{\"error\":\"not found\"}", keep_alive);
                size_t rem = hlen - hdr_end;
                if (!keep_alive) return;
                if (rem > 0) memmove(hbuf, hbuf + hdr_end, rem);
                hlen = rem;
                continue;
            }

            /* Immutable content-addressed /blobs/<hex> objects were verified
             * against BLAKE3(body) == route_hex on PUT and are re-verified by
             * the client on download: read file size from the open descriptor
             * without hashing the entire file a second time on disk. */
            uint64_t fsize   = 0U;
            char     fhex[65];
            fhex[0]          = '\0';
            bool     got_meta = false;
            if (strcmp(route_kind, "blobs") == 0) {
#if defined(FCI_OS_WINDOWS)
                __int64 flen = _filelengthi64(_fileno(fp));
                if (flen >= 0) {
                    fsize = (uint64_t)flen;
                    memcpy(fhex, route_hex, 65U);
                    got_meta = true;
                }
#else
                struct stat fd_st;
                if (fstat(fileno(fp), &fd_st) == 0 && fd_st.st_size >= 0) {
                    fsize = (uint64_t)fd_st.st_size;
                    memcpy(fhex, route_hex, 65U);
                    got_meta = true;
                }
#endif
            }
            if (!got_meta && !http_stream_hash(fp, &fsize, fhex)) {
                (void)fclose(fp);
                srv_count_error(ctx);
                srv_send_simple(c, 500, "Internal Server Error", "{\"error\":\"read failed\"}",
                                false);
                return;
            }

            char fmac[65];
            fmac[0] = '\0';
            if (strcmp(route_kind, "ac") == 0) {
                char mpath[FCI_MAX_PATH + 16U];
                int  mn = snprintf(mpath, sizeof(mpath), "%s.mac", fs_path);
                if (mn > 0 && (size_t)mn < sizeof(mpath) &&
                    !fci_path_has_parent_ref(mpath) && fci_file_exists(mpath)) {
                    uint8_t *md = NULL;
                    size_t   ml = 0U;
                    if (fci_read_file(mpath, 128U, &md, &ml, NULL) == FCI_OK &&
                        md != NULL && ml >= 64U) {
                        char cand[65];
                        memcpy(cand, md, 64U);
                        cand[64] = '\0';
                        if (fci_is_hex64(cand)) {
                            memcpy(fmac, cand, 65U);
                        }
                    }
                    free(md);
                }
            }

            char hdr[640];
            int  hn = snprintf(hdr, sizeof(hdr),
                               "HTTP/1.1 200 OK\r\n"
                               "Server: FastCi/%s\r\n"
                               "Content-Type: application/octet-stream\r\n"
                               "Content-Length: %llu\r\n"
                               "X-FastCi-Blake3: %s\r\n"
                               "%s%s%s"
                               "Connection: %s\r\n\r\n",
                               FCI_VERSION_STR, (unsigned long long)fsize, fhex,
                               (fmac[0] != '\0') ? "X-FastCi-Action-Mac: " : "",
                               (fmac[0] != '\0') ? fmac : "",
                               (fmac[0] != '\0') ? "\r\n" : "",
                               keep_alive ? "keep-alive" : "close");
            uint64_t tx_deadline_ns =
                fci_now_ns() + (uint64_t)rc_io_budget_ms(io_timeout_ms, fsize) * 1000000ULL;
            if (hn <= 0 || (size_t)hn >= sizeof(hdr) ||
                fci_sock_send_all_deadline(c, (const uint8_t *)hdr, (size_t)hn,
                                           tx_deadline_ns) != FCI_NET_IO_OK) {
                (void)fclose(fp);
                return;
            }

            uint64_t tx_bytes = 0;
            bool     tx_ok    = true;
            if (strcmp(method, "HEAD") != 0) {
                uint8_t *chunk = (uint8_t *)malloc(RC_IO_CHUNK);
                if (chunk == NULL) {
                    (void)fclose(fp);
                    return;
                }
                uint64_t remaining = fsize;
                while (remaining > 0U) {
                    size_t want = (remaining < (uint64_t)RC_IO_CHUNK)
                                  ? (size_t)remaining : (size_t)RC_IO_CHUNK;
                    size_t n = fread(chunk, 1U, want, fp);
                    if (n == 0) {
                        tx_ok = false;
                        break;
                    }
                    if (fci_sock_send_all_deadline(c, chunk, n, tx_deadline_ns) != FCI_NET_IO_OK) {
                        tx_ok = false;
                        break;
                    }
                    tx_bytes += (uint64_t)n;
                    remaining -= (uint64_t)n;
                }
                free(chunk);
            }
            (void)fclose(fp);
            if (!tx_ok) return;

            fci_mutex_lock(ctx->mu);
            ctx->hits++;
            ctx->bytes_tx += tx_bytes;
            fci_mutex_unlock(ctx->mu);

            size_t rem = hlen - hdr_end;
            if (!keep_alive) return;
            if (rem > 0) memmove(hbuf, hbuf + hdr_end, rem);
            hlen = rem;
            continue;
        }

        if (strcmp(method, "PUT") == 0) {
            if (opts->read_only || token_is_ro) {
                srv_count_error(ctx);
                srv_send_simple(c, 403, "Forbidden",
                                token_is_ro ? "{\"error\":\"token is read-only\"}"
                                            : "{\"error\":\"server is read-only\"}",
                                false);
                return;
            }
            if (bad_blake3_hdr) {
                srv_count_error(ctx);
                srv_send_simple(c, 400, "Bad Request", "{\"error\":\"invalid blake3 header\"}", false);
                return;
            }
            if (bad_mac_hdr || (req_mac[0] != '\0' && !fci_is_hex64(req_mac))) {
                srv_count_error(ctx);
                srv_send_simple(c, 400, "Bad Request", "{\"error\":\"invalid action-mac header\"}", false);
                return;
            }
            bool is_ac = (strcmp(route_kind, "ac") == 0);
            if (ctx->has_sign_key && is_ac && req_mac[0] == '\0') {
                srv_count_error(ctx);
                srv_send_simple(c, 403, "Forbidden",
                                "{\"error\":\"missing action manifest signature\"}", false);
                return;
            }
            uint64_t push_cap = (strcmp(route_kind, "ac") == 0)
                                    ? (uint64_t)RC_MAX_META_BYTES
                                    : (uint64_t)RC_MAX_BODY_BYTES;
            if (content_len > push_cap) {
                srv_count_error(ctx);
                srv_send_simple(c, 413, "Payload Too Large", "{\"error\":\"body exceeds limit\"}", false);
                return;
            }
            if (ensure_parent_dir(fs_path) != FCI_OK) {
                srv_send_simple(c, 500, "Internal Server Error", "{\"error\":\"mkdir failed\"}", false);
                return;
            }

            uint64_t seq = rc_next_seq();

            char tmp_path[FCI_MAX_PATH + 128U];
            int  tn = snprintf(tmp_path, sizeof(tmp_path), "%s.srv_%llu_%llu.part",
                               fs_path, (unsigned long long)fci_now_ns(),
                               (unsigned long long)seq);
            if (tn < 0 || (size_t)tn >= sizeof(tmp_path)) {
                srv_send_simple(c, 500, "Internal Server Error", "{\"error\":\"path too long\"}", false);
                return;
            }

            FILE *fp = rc_open_temp_exclusive(tmp_path);
            if (fp == NULL) {
                srv_send_simple(c, 500, "Internal Server Error", "{\"error\":\"open failed\"}", false);
                return;
            }

            bool is_blob = (strcmp(route_kind, "blobs") == 0);
            if (req_b3[0] != '\0' && !fci_is_hex64(req_b3)) {
                (void)fclose(fp);
                (void)fci_remove_file(tmp_path);
                srv_count_error(ctx);
                srv_send_simple(c, 400, "Bad Request", "{\"error\":\"invalid blake3 header\"}", false);
                return;
            }

            fci_blake3_t up_hash;
            fci_blake3_init(&up_hash);

            fci_blake3_t up_mac;
            bool verify_mac = (ctx->has_sign_key && is_ac);
            if (verify_mac) {
                static const char k_ac_mac_dom[] = "fastci-ac-mac-v1";
                fci_blake3_init_keyed(&up_mac, ctx->sign_key);
                fci_blake3_update(&up_mac, k_ac_mac_dom, sizeof(k_ac_mac_dom));
                fci_blake3_update(&up_mac, route_hex, 64U);
            }

            uint64_t got          = 0;
            size_t   avail        = hlen - hdr_end;
            size_t   buffered     = avail;
            if ((uint64_t)buffered > (uint64_t)content_len) {
                buffered = (size_t)content_len;
            }
            size_t   extra_after  = avail - buffered;
            if (buffered > 0) {
                if (fwrite(hbuf + hdr_end, 1U, buffered, fp) != buffered) {
                    (void)fclose(fp);
                    (void)fci_remove_file(tmp_path);
                    srv_send_simple(c, 500, "Internal Server Error", "{\"error\":\"write failed\"}", false);
                    return;
                }
                fci_blake3_update(&up_hash, hbuf + hdr_end, buffered);
                if (verify_mac) {
                    fci_blake3_update(&up_mac, hbuf + hdr_end, buffered);
                }
                got += (uint64_t)buffered;
            }

            uint8_t *chunk = (uint8_t *)malloc(RC_IO_CHUNK);
            if (chunk == NULL) {
                (void)fclose(fp);
                (void)fci_remove_file(tmp_path);
                srv_send_simple(c, 500, "Internal Server Error", "{\"error\":\"oom\"}", false);
                return;
            }

            uint64_t body_deadline_ns =
                fci_now_ns() +
                (uint64_t)rc_io_budget_ms(io_timeout_ms, content_len) * 1000000ULL;
            bool ok             = true;
            bool body_timed_out = false;
            while (got < (uint64_t)content_len) {
                uint64_t rem  = (uint64_t)content_len - got;
                size_t   want = (rem < (uint64_t)RC_IO_CHUNK) ? (size_t)rem : (size_t)RC_IO_CHUNK;
                int64_t  n    = 0;
                fci_net_io_result_t rr = fci_sock_recv_some_deadline(c, chunk, want,
                                                                    body_deadline_ns, &n);
                if (rr == FCI_NET_IO_TIMEOUT) {
                    ok             = false;
                    body_timed_out = true;
                    break;
                }
                if (rr != FCI_NET_IO_OK || n <= 0) {
                    ok = false;
                    break;
                }
                if (fwrite(chunk, 1U, (size_t)n, fp) != (size_t)n) {
                    ok = false;
                    break;
                }
                fci_blake3_update(&up_hash, chunk, (size_t)n);
                if (verify_mac) {
                    fci_blake3_update(&up_mac, chunk, (size_t)n);
                }
                got += (uint64_t)n;
            }
            free(chunk);
            if (fclose(fp) != 0) ok = false;

            if (!ok || got != (uint64_t)content_len) {
                (void)fci_remove_file(tmp_path);
                if (body_timed_out) {
                    srv_count_error(ctx);
                    srv_send_simple(c, 408, "Request Timeout",
                                    "{\"error\":\"upload timeout\"}", false);
                } else {
                    srv_send_simple(c, 400, "Bad Request",
                                    "{\"error\":\"truncated upload\"}", false);
                }
                return;
            }

            /* Verify optional X-FastCi-Blake3 digest and enforce content-addressed
             * BLAKE3(body) == URI key on /blobs/<hex> using the in-flight hash
             * (no second disk read / TOCTOU window). */
            if (req_b3[0] != '\0' || is_blob) {
                fci_digest_t udig;
                char         uhex[65];
                fci_blake3_final(&up_hash, &udig);
                fci_digest_to_hex(&udig, uhex);
                if (req_b3[0] != '\0' && strcmp(uhex, req_b3) != 0) {
                    (void)fci_remove_file(tmp_path);
                    srv_count_error(ctx);
                    srv_send_simple(c, 400, "Bad Request", "{\"error\":\"blake3 mismatch\"}", false);
                    return;
                }
                if (is_blob && strcmp(uhex, route_hex) != 0) {
                    (void)fci_remove_file(tmp_path);
                    srv_count_error(ctx);
                    srv_send_simple(c, 400, "Bad Request",
                                    "{\"error\":\"blob digest does not match URI key\"}", false);
                    return;
                }
            }

            /* Verify keyed-BLAKE3 action manifest MAC before committing */
            if (verify_mac) {
                fci_digest_t mdig;
                char         mhex[65];
                fci_blake3_final(&up_mac, &mdig);
                fci_digest_to_hex(&mdig, mhex);
                if (!fci_ct_str_eq(req_mac, mhex)) {
                    (void)fci_remove_file(tmp_path);
                    srv_count_error(ctx);
                    srv_send_simple(c, 403, "Forbidden",
                                    "{\"error\":\"invalid action manifest signature\"}", false);
                    return;
                }
            }

            /* Content-addressed /blobs/<hex> objects are immutable once stored:
             * an already-present blob with matching key succeeds idempotently
             * without overwriting or double-counting storage_bytes. For mutable
             * /actions/<hex> manifests, subtract any previous size on overwrite. */
            bool     already_stored = false;
            uint64_t prev_size      = 0ULL;
            {
                fci_stat_t existing;
                if (fci_stat(fs_path, &existing) == FCI_OK &&
                    existing.exists && !existing.is_dir) {
                    if (is_blob) {
                        already_stored = true;
                        (void)fci_remove_file(tmp_path);
                    } else {
                        prev_size = existing.size;
                    }
                }
            }

            if (!already_stored && fci_move_file(tmp_path, fs_path, NULL) != FCI_OK) {
                (void)fci_remove_file(tmp_path);
                srv_send_simple(c, 500, "Internal Server Error", "{\"error\":\"commit failed\"}", false);
                return;
            }

            if (is_ac) {
                char mpath[FCI_MAX_PATH + 16U];
                int  mn = snprintf(mpath, sizeof(mpath), "%s.mac", fs_path);
                if (mn > 0 && (size_t)mn < sizeof(mpath)) {
                    if (req_mac[0] != '\0') {
                        (void)fci_write_file_atomic(mpath, req_mac, 64U, 0644U, NULL);
                    } else if (fci_file_exists(mpath)) {
                        (void)fci_remove_file(mpath);
                    }
                }
            }

            fci_mutex_lock(ctx->mu);
            ctx->puts++;
            ctx->bytes_rx += got;
            if (!already_stored) {
                if (ctx->storage_bytes >= prev_size) {
                    ctx->storage_bytes -= prev_size;
                } else {
                    ctx->storage_bytes = 0ULL;
                }
                ctx->storage_bytes += got;
            }
            fci_mutex_unlock(ctx->mu);

            if (!already_stored) {
                srv_maybe_prune(ctx, fs_path);
            }
            srv_send_simple(c, 201, "Created", "{\"status\":\"stored\"}", keep_alive);
            if (!keep_alive) return;
            if (extra_after > 0) {
                memmove(hbuf, hbuf + hdr_end + buffered, extra_after);
            }
            hlen = extra_after;
            continue;
        }

        srv_send_simple(c, 405, "Method Not Allowed", "{\"error\":\"method not allowed\"}", false);
        return;
    }
}

static void srv_worker_main(void *arg) {
    srv_ctx_t *ctx = (srv_ctx_t *)arg;
    for (;;) {
        fci_mutex_lock(ctx->mu);
        while (ctx->q_count == 0 && !ctx->stopping) {
            fci_cond_wait(ctx->cv, ctx->mu);
        }
        if (ctx->q_count == 0 && ctx->stopping) {
            fci_mutex_unlock(ctx->mu);
            break;
        }
        fci_sock_t c = ctx->queue[ctx->q_head];
        ctx->q_head  = (ctx->q_head + 1U) % RC_SRV_QUEUE_CAP;
        ctx->q_count--;
        fci_cond_signal(ctx->cv);
        fci_mutex_unlock(ctx->mu);

        srv_handle_connection(c, ctx);
        fci_sock_close(c);
    }
}

fci_status_t fci_remote_cas_serve(const fci_remote_serve_opts_t *opts, fci_err_t *err) {
    if (opts == NULL || opts->storage_dir == NULL || opts->storage_dir[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "remote-serve requires storage_dir");
    }
    fci_status_t st = fci_mkdir_p(opts->storage_dir, err);
    if (st != FCI_OK) {
        return st;
    }

    fci_net_init_once();
    const char *host = (opts->bind_host != NULL && opts->bind_host[0] != '\0')
                       ? opts->bind_host
                       : "127.0.0.1";
    char port_buf[16];
    (void)snprintf(port_buf, sizeof(port_buf), "%u", (unsigned)opts->port);

    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags    = AI_PASSIVE;

    struct addrinfo *res = NULL;
    if (getaddrinfo(host, port_buf, &hints, &res) != 0 || res == NULL) {
        return fci_err_set(err, FCI_ERR_IO, "remote-serve getaddrinfo failed for %s:%s",
                           host, port_buf);
    }

    fci_sock_t lsock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (lsock == FCI_INVALID_SOCK) {
        freeaddrinfo(res);
        return fci_err_set(err, FCI_ERR_IO, "remote-serve socket() failed");
    }

    int opt_val = 1;
    (void)setsockopt(lsock, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt_val,
                     FCI_SOCKLEN_CAST(sizeof(opt_val)));

    if (bind(lsock, res->ai_addr, FCI_SOCKLEN_CAST(res->ai_addrlen)) != 0) {
        freeaddrinfo(res);
        fci_sock_close(lsock);
        return fci_err_set(err, FCI_ERR_IO, "remote-serve bind(%s:%s) failed", host, port_buf);
    }
    freeaddrinfo(res);

    if (listen(lsock, 128) != 0) {
        fci_sock_close(lsock);
        return fci_err_set(err, FCI_ERR_IO, "remote-serve listen() failed");
    }

    uint32_t workers = opts->workers;
    if (workers == 0U) {
        uint32_t cpus = fci_os_cpu_count();
        workers = (cpus * 2U > 16U) ? 16U : (cpus * 2U);
        if (workers < 4U) workers = 4U;
    }
    if (workers > RC_SRV_MAX_WORKERS) workers = RC_SRV_MAX_WORKERS;

    srv_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.opts          = opts;
    if (opts->signing_key != NULL && opts->signing_key[0] != '\0') {
        rc_derive_sign_key(opts->signing_key, ctx.sign_key);
        ctx.has_sign_key = true;
    }
    ctx.workers       = workers;
    ctx.mu            = fci_mutex_create();
    ctx.cv            = fci_cond_create();
    ctx.prune_mu      = fci_mutex_create();
    ctx.storage_bytes = (opts->max_mb > 0U) ? srv_scan_storage_bytes(opts->storage_dir) : 0ULL;

    fci_thread_t *threads[RC_SRV_MAX_WORKERS];
    memset(threads, 0, sizeof(threads));
    if (ctx.mu == NULL || ctx.cv == NULL || ctx.prune_mu == NULL) {
        fci_mutex_destroy(ctx.mu);
        fci_cond_destroy(ctx.cv);
        fci_mutex_destroy(ctx.prune_mu);
        fci_sock_close(lsock);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM initializing remote-serve worker pool");
    }

    uint32_t spawned = 0;
    fci_mutex_lock(ctx.mu);
    for (uint32_t i = 0; i < workers; ++i) {
        threads[i] = fci_thread_create(srv_worker_main, &ctx);
        if (threads[i] == NULL) break;
        spawned++;
    }
    ctx.workers = spawned;
    fci_mutex_unlock(ctx.mu);

    uint16_t bound_port = opts->port;
    struct sockaddr_in bound_addr;
    socklen_t blen = (socklen_t)sizeof(bound_addr);
    if (getsockname(lsock, (struct sockaddr *)&bound_addr, &blen) == 0) {
        bound_port = ntohs(bound_addr.sin_port);
    }
    if (opts->bound_port_out != NULL) {
        *opts->bound_port_out = bound_port;
    }
    if (opts->ready_flag != NULL) {
        *opts->ready_flag = 1;
    }
    if (!opts->quiet) {
        bool has_auth = (opts->bearer_token != NULL && opts->bearer_token[0] != '\0') ||
                        (opts->read_token != NULL && opts->read_token[0] != '\0');
        printf("FastCi Remote CAS listening on http://%s:%u (dir=%s, workers=%u%s%s%s",
               host, (unsigned)bound_port, opts->storage_dir, (unsigned)spawned,
               opts->read_only ? ", read-only" : "",
               has_auth ? ", bearer-auth" : "",
               ctx.has_sign_key ? ", action-mac" : "");
        if (opts->max_mb > 0U) {
            printf(", max=%llu MiB", (unsigned long long)opts->max_mb);
        }
        printf(")\n");
        (void)fflush(stdout);
    }

    for (;;) {
        fci_mutex_lock(ctx.mu);
        bool stop = ctx.stopping;
        fci_mutex_unlock(ctx.mu);
        if (stop) break;

#if !defined(FCI_OS_WINDOWS)
        struct pollfd pfd;
        pfd.fd      = lsock;
        pfd.events  = POLLIN;
        pfd.revents = 0;
        int sr = poll(&pfd, 1, 25); /* 25 ms poll for clean max_requests shutdown */
        if (sr == 0) continue;
        if (sr < 0) {
            if (errno == EINTR) continue;
            break;
        }
#else
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(lsock, &rfds);
        struct timeval tv;
        tv.tv_sec  = 0;
        tv.tv_usec = 25000;
        int sr = select(0, &rfds, NULL, NULL, &tv);
        if (sr == 0) continue;
        if (sr < 0) break;
#endif

        fci_sock_t client = accept(lsock, NULL, NULL);
        if (client == FCI_INVALID_SOCK) {
#if !defined(FCI_OS_WINDOWS)
            if (errno == EINTR) continue;
#endif
            break;
        }

        if (spawned == 0U) {
            srv_handle_connection(client, &ctx);
            fci_sock_close(client);
            continue;
        }

        fci_mutex_lock(ctx.mu);
        while (ctx.q_count >= RC_SRV_QUEUE_CAP && !ctx.stopping) {
            fci_cond_wait(ctx.cv, ctx.mu);
        }
        if (ctx.stopping) {
            fci_mutex_unlock(ctx.mu);
            fci_sock_close(client);
            break;
        }
        ctx.queue[ctx.q_tail] = client;
        ctx.q_tail            = (ctx.q_tail + 1U) % RC_SRV_QUEUE_CAP;
        ctx.q_count++;
        fci_cond_signal(ctx.cv);
        fci_mutex_unlock(ctx.mu);
    }

    fci_mutex_lock(ctx.mu);
    ctx.stopping = true;
    fci_cond_broadcast(ctx.cv);
    fci_mutex_unlock(ctx.mu);

    for (uint32_t i = 0; i < spawned; ++i) {
        fci_thread_join(threads[i]);
    }

    /* Close any queued unserviced sockets if stopped early */
    while (ctx.q_count > 0) {
        fci_sock_close(ctx.queue[ctx.q_head]);
        ctx.q_head = (ctx.q_head + 1U) % RC_SRV_QUEUE_CAP;
        ctx.q_count--;
    }

    fci_mutex_destroy(ctx.mu);
    fci_cond_destroy(ctx.cv);
    fci_mutex_destroy(ctx.prune_mu);
    fci_sock_close(lsock);
    return FCI_OK;
}
