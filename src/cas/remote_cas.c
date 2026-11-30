/* FastCi - Remote Content-Addressable Store (file://, native HTTP/1.1, HTTPS) + HTTP server.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif

#include "fastci/remote_cas.h"
#include "fastci/os.h"

#include "json_pal.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(FCI_OS_WINDOWS)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
typedef SOCKET fci_sock_t;
#  define FCI_INVALID_SOCK INVALID_SOCKET
#  define FCI_SOCKLEN_CAST(x) ((int)(x))
#else
#  include <arpa/inet.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <sys/socket.h>
#  include <sys/time.h>
#  include <sys/types.h>
#  include <unistd.h>
typedef int fci_sock_t;
#  define FCI_INVALID_SOCK (-1)
#  define FCI_SOCKLEN_CAST(x) ((socklen_t)(x))
#endif

enum {
    RC_MAX_META_BYTES = 16U * 1024U * 1024U,
    RC_MAX_BODY_BYTES = 256U * 1024U * 1024U,
    RC_HDR_BUF_MAX    = 16384U,
    RC_IO_CHUNK       = 65536U,
    RC_DEFAULT_TO_MS  = 10000U
};

struct fci_remote_cas {
    fci_remote_scheme_t scheme;
    char                raw_url[FCI_MAX_PATH];
    char                file_root[FCI_MAX_PATH];
    char                host[256];
    char                port_str[16];
    char                prefix[512];
    char                bearer_token[512];
    uint32_t            timeout_ms;
    bool                read_only;
    fci_remote_cas_stats_t stats;
    fci_mutex_t        *mu;
};

/* ============================================================================
 * Portable Socket Helpers
 * ============================================================================ */

static void net_init_once(void) {
#if defined(FCI_OS_WINDOWS)
    static bool s_wsa_init = false;
    if (!s_wsa_init) {
        WSADATA wd;
        if (WSAStartup(MAKEWORD(2, 2), &wd) == 0) {
            s_wsa_init = true;
        }
    }
#endif
}

static void sock_close(fci_sock_t s) {
    if (s == FCI_INVALID_SOCK) return;
#if defined(FCI_OS_WINDOWS)
    (void)closesocket(s);
#else
    (void)close(s);
#endif
}

static void sock_set_timeouts(fci_sock_t s, uint32_t timeout_ms) {
    if (timeout_ms == 0U) {
        timeout_ms = RC_DEFAULT_TO_MS;
    }
#if defined(FCI_OS_WINDOWS)
    DWORD tv = (DWORD)timeout_ms;
    (void)setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, (int)sizeof(tv));
    (void)setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv, (int)sizeof(tv));
#else
    struct timeval tv;
    tv.tv_sec  = (time_t)(timeout_ms / 1000U);
    tv.tv_usec = (suseconds_t)((timeout_ms % 1000U) * 1000U);
    (void)setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, (socklen_t)sizeof(tv));
    (void)setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, (socklen_t)sizeof(tv));
#endif
}

static bool sock_send_all(fci_sock_t s, const uint8_t *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        size_t rem = len - sent;
        if (rem > 1048576U) rem = 1048576U;
#if defined(FCI_OS_WINDOWS)
        int n = send(s, (const char *)(buf + sent), (int)rem, 0);
        if (n <= 0) return false;
        sent += (size_t)n;
#else
        ssize_t n = send(s, buf + sent, rem, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        sent += (size_t)n;
#endif
    }
    return true;
}

static int64_t sock_recv_some(fci_sock_t s, uint8_t *buf, size_t cap) {
    if (cap > 1048576U) cap = 1048576U;
#if defined(FCI_OS_WINDOWS)
    int n = recv(s, (char *)buf, (int)cap, 0);
    return (n < 0) ? -1 : (int64_t)n;
#else
    for (;;) {
        ssize_t n = recv(s, buf, cap, 0);
        if (n < 0 && errno == EINTR) continue;
        return (n < 0) ? -1 : (int64_t)n;
    }
#endif
}

static fci_sock_t sock_connect_host(const char *host, const char *port, uint32_t timeout_ms) {
    net_init_once();
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res = NULL;
    if (getaddrinfo(host, port, &hints, &res) != 0 || res == NULL) {
        return FCI_INVALID_SOCK;
    }

    fci_sock_t s = FCI_INVALID_SOCK;
    for (struct addrinfo *ai = res; ai != NULL; ai = ai->ai_next) {
        fci_sock_t cand = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (cand == FCI_INVALID_SOCK) continue;
        sock_set_timeouts(cand, timeout_ms);
        if (connect(cand, ai->ai_addr, FCI_SOCKLEN_CAST(ai->ai_addrlen)) == 0) {
            s = cand;
            break;
        }
        sock_close(cand);
    }
    freeaddrinfo(res);
    return s;
}

/* ============================================================================
 * Validation & Local CAS Path Helpers
 * ============================================================================ */

static bool is_valid_hex64(const char *s) {
    if (s == NULL) return false;
    for (size_t i = 0; i < 64U; ++i) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return s[64] == '\0';
}

static bool ct_str_eq(const char *a, const char *b) {
    size_t la = strlen(a);
    size_t lb = strlen(b);
    size_t n  = (la > lb) ? la : lb;
    uint8_t diff = (uint8_t)(la != lb);
    for (size_t i = 0; i < n; ++i) {
        uint8_t ca = (i < la) ? (uint8_t)a[i] : 0U;
        uint8_t cb = (i < lb) ? (uint8_t)b[i] : 0U;
        diff |= (uint8_t)(ca ^ cb);
    }
    return diff == 0U;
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
    static uint64_t s_seq = 0;
    uint64_t seq = ++s_seq;
    int n = snprintf(out, cap, "%s/tmp/rc_%s_%llu_%llu.part",
                     cas->root_dir, tag, (unsigned long long)fci_now_ns(),
                     (unsigned long long)seq);
    return (n >= 0 && (size_t)n < cap) ? FCI_OK : FCI_ERR_LIMIT;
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
                           "unsupported remote cache scheme (use file://, http://, or https://)");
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
    rc->mu = fci_mutex_create();
    if (rc->mu == NULL) {
        free(rc);
        (void)fci_err_set(err, FCI_ERR_NOMEM, "OOM creating remote CAS mutex");
        return NULL;
    }
    if (parse_remote_url(rc, opts->url, err) != FCI_OK) {
        fci_mutex_destroy(rc->mu);
        free(rc);
        return NULL;
    }

    const char *tok = opts->bearer_token;
    if (tok == NULL || tok[0] == '\0') {
        tok = fci_getenv("FASTCI_REMOTE_TOKEN");
    }
    if (tok != NULL && tok[0] != '\0') {
        size_t tlen = strlen(tok);
        if (tlen < sizeof(rc->bearer_token)) {
            memcpy(rc->bearer_token, tok, tlen + 1U);
        }
    }
    rc->timeout_ms = (opts->timeout_ms > 0U) ? opts->timeout_ms : RC_DEFAULT_TO_MS;
    rc->read_only  = opts->read_only;

    if (rc->scheme == FCI_REMOTE_FILE && !rc->read_only) {
        (void)fci_mkdir_p(rc->file_root, NULL);
    }
    return rc;
}

void fci_remote_cas_close(fci_remote_cas_t *rc) {
    if (rc == NULL) return;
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

/* ============================================================================
 * Native HTTP/1.1 Client Transport (GET / PUT to file)
 * ============================================================================ */

typedef struct {
    int      status_code;
    int64_t  content_length; /* -1 if omitted */
    char     blake3_hex[65]; /* from X-FastCi-Blake3 if present */
    uint64_t bytes_received;
    bool     ok;
} http_resp_info_t;

static bool http_parse_headers(const char *hdr, size_t hdr_len, http_resp_info_t *info) {
    memset(info, 0, sizeof(*info));
    info->content_length = -1;

    /* Status line: HTTP/1.x <code> ... */
    const char *sp = (const char *)memchr(hdr, ' ', hdr_len);
    if (sp == NULL || (size_t)(sp - hdr) + 4U > hdr_len) {
        return false;
    }
    info->status_code = atoi(sp + 1);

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

        if (ascii_starts_with_ci(line, "content-length:")) {
            const char *v = line + 15U;
            while (*v == ' ' || *v == '\t') v++;
            info->content_length = (int64_t)strtoll(v, NULL, 10);
        } else if (ascii_starts_with_ci(line, "x-fastci-blake3:")) {
            const char *v = line + 16U;
            while (*v == ' ' || *v == '\t') v++;
            if (strlen(v) >= 64U) {
                memcpy(info->blake3_hex, v, 64U);
                info->blake3_hex[64] = '\0';
            }
        }
        pos = (nl != NULL) ? (lend + 1U) : hdr_len;
    }
    return true;
}

static bool http_get_to_file(fci_remote_cas_t *rc, const char *rel_uri,
                             const char *dest_tmp, http_resp_info_t *info_out) {
    memset(info_out, 0, sizeof(*info_out));
    fci_sock_t s = sock_connect_host(rc->host, rc->port_str, rc->timeout_ms);
    if (s == FCI_INVALID_SOCK) {
        return false;
    }

    char req[3072];
    int  rlen = 0;
    if (rc->bearer_token[0] != '\0') {
        rlen = snprintf(req, sizeof(req),
                        "GET %s/%s HTTP/1.1\r\n"
                        "Host: %s:%s\r\n"
                        "User-Agent: FastCi/%s\r\n"
                        "Authorization: Bearer %s\r\n"
                        "Connection: close\r\n\r\n",
                        rc->prefix, rel_uri, rc->host, rc->port_str,
                        FCI_VERSION_STR, rc->bearer_token);
    } else {
        rlen = snprintf(req, sizeof(req),
                        "GET %s/%s HTTP/1.1\r\n"
                        "Host: %s:%s\r\n"
                        "User-Agent: FastCi/%s\r\n"
                        "Connection: close\r\n\r\n",
                        rc->prefix, rel_uri, rc->host, rc->port_str, FCI_VERSION_STR);
    }
    if (rlen <= 0 || (size_t)rlen >= sizeof(req) ||
        !sock_send_all(s, (const uint8_t *)req, (size_t)rlen)) {
        sock_close(s);
        return false;
    }

    /* Read until \r\n\r\n */
    uint8_t hbuf[RC_HDR_BUF_MAX];
    size_t  hlen    = 0;
    size_t  hdr_end = 0;
    while (hlen < sizeof(hbuf)) {
        int64_t n = sock_recv_some(s, hbuf + hlen, sizeof(hbuf) - hlen);
        if (n <= 0) break;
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
        sock_close(s);
        return false;
    }

    if (info_out->status_code != 200) {
        sock_close(s);
        info_out->ok = (info_out->status_code == 404);
        return true; /* cleanly received HTTP status */
    }

    if (info_out->content_length > (int64_t)RC_MAX_BODY_BYTES) {
        sock_close(s);
        return false;
    }

    FILE *fp = fopen(dest_tmp, "wb");
    if (fp == NULL) {
        sock_close(s);
        return false;
    }

    uint64_t total = 0;
    size_t   rem_in_hbuf = hlen - hdr_end;
    if (rem_in_hbuf > 0) {
        if (info_out->content_length >= 0 &&
            (uint64_t)rem_in_hbuf > (uint64_t)info_out->content_length) {
            rem_in_hbuf = (size_t)info_out->content_length;
        }
        if (fwrite(hbuf + hdr_end, 1U, rem_in_hbuf, fp) != rem_in_hbuf) {
            (void)fclose(fp);
            sock_close(s);
            return false;
        }
        total += (uint64_t)rem_in_hbuf;
    }

    uint8_t *chunk = (uint8_t *)malloc(RC_IO_CHUNK);
    if (chunk == NULL) {
        (void)fclose(fp);
        sock_close(s);
        return false;
    }

    bool io_ok = true;
    while (info_out->content_length < 0 || total < (uint64_t)info_out->content_length) {
        size_t want = RC_IO_CHUNK;
        if (info_out->content_length >= 0) {
            uint64_t left = (uint64_t)info_out->content_length - total;
            if (left < (uint64_t)want) want = (size_t)left;
        }
        int64_t n = sock_recv_some(s, chunk, want);
        if (n < 0) {
            io_ok = false;
            break;
        }
        if (n == 0) break;
        if (total + (uint64_t)n > (uint64_t)RC_MAX_BODY_BYTES) {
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
    sock_close(s);

    if (!io_ok || (info_out->content_length >= 0 && total != (uint64_t)info_out->content_length)) {
        (void)fci_remove_file(dest_tmp);
        return false;
    }

    info_out->bytes_received = total;
    info_out->ok             = true;
    return true;
}

static bool http_put_from_file(fci_remote_cas_t *rc, const char *rel_uri,
                               const char *src_path, const char *content_type,
                               const char *blake3_hex, uint64_t *bytes_sent_out) {
    fci_stat_t fst;
    if (fci_stat(src_path, &fst) != FCI_OK || !fst.exists || fst.is_dir ||
        fst.size > (uint64_t)RC_MAX_BODY_BYTES) {
        return false;
    }

    FILE *fp = fopen(src_path, "rb");
    if (fp == NULL) {
        return false;
    }

    fci_sock_t s = sock_connect_host(rc->host, rc->port_str, rc->timeout_ms);
    if (s == FCI_INVALID_SOCK) {
        (void)fclose(fp);
        return false;
    }

    char req[3072];
    int  rlen = snprintf(req, sizeof(req),
                         "PUT %s/%s HTTP/1.1\r\n"
                         "Host: %s:%s\r\n"
                         "User-Agent: FastCi/%s\r\n"
                         "Content-Type: %s\r\n"
                         "Content-Length: %llu\r\n"
                         "%s%s%s"
                         "%s%s%s"
                         "Connection: close\r\n\r\n",
                         rc->prefix, rel_uri, rc->host, rc->port_str, FCI_VERSION_STR,
                         content_type, (unsigned long long)fst.size,
                         (blake3_hex != NULL && blake3_hex[0] != '\0') ? "X-FastCi-Blake3: " : "",
                         (blake3_hex != NULL && blake3_hex[0] != '\0') ? blake3_hex : "",
                         (blake3_hex != NULL && blake3_hex[0] != '\0') ? "\r\n" : "",
                         (rc->bearer_token[0] != '\0') ? "Authorization: Bearer " : "",
                         (rc->bearer_token[0] != '\0') ? rc->bearer_token : "",
                         (rc->bearer_token[0] != '\0') ? "\r\n" : "");
    if (rlen <= 0 || (size_t)rlen >= sizeof(req) ||
        !sock_send_all(s, (const uint8_t *)req, (size_t)rlen)) {
        (void)fclose(fp);
        sock_close(s);
        return false;
    }

    uint8_t *chunk = (uint8_t *)malloc(RC_IO_CHUNK);
    if (chunk == NULL) {
        (void)fclose(fp);
        sock_close(s);
        return false;
    }

    bool     send_ok = true;
    uint64_t sent    = 0;
    while (sent < fst.size) {
        size_t n = fread(chunk, 1U, RC_IO_CHUNK, fp);
        if (n == 0) {
            send_ok = false;
            break;
        }
        if (!sock_send_all(s, chunk, n)) {
            send_ok = false;
            break;
        }
        sent += (uint64_t)n;
    }
    free(chunk);
    (void)fclose(fp);
    if (!send_ok) {
        sock_close(s);
        return false;
    }

    /* Read status line */
    uint8_t rbuf[2048];
    int64_t rn = sock_recv_some(s, rbuf, sizeof(rbuf) - 1U);
    sock_close(s);
    if (rn <= 0) return false;
    rbuf[rn] = '\0';

    http_resp_info_t info;
    if (!http_parse_headers((const char *)rbuf, (size_t)rn, &info)) {
        return false;
    }
    if (info.status_code >= 200 && info.status_code < 300) {
        if (bytes_sent_out != NULL) *bytes_sent_out = sent;
        return true;
    }
    return false;
}

/* ============================================================================
 * HTTPS Transport via system curl (direct argv spawn, zero shell)
 * ============================================================================ */

static bool https_curl_transfer(fci_remote_cas_t *rc, bool is_put,
                                const char *rel_uri, const char *local_file,
                                const char *blake3_hex, const char *tmp_dir,
                                uint64_t *bytes_out) {
    char full_url[FCI_MAX_PATH + 256U];
    int  un = snprintf(full_url, sizeof(full_url), "%s/%s", rc->raw_url, rel_uri);
    if (un < 0 || (size_t)un >= sizeof(full_url)) return false;

    char max_time[24];
    uint32_t secs = (rc->timeout_ms + 999U) / 1000U;
    if (secs < 1U) secs = 1U;
    (void)snprintf(max_time, sizeof(max_time), "%u", secs);

    char cfg_path[FCI_MAX_PATH + 128U];
    cfg_path[0] = '\0';
    if (rc->bearer_token[0] != '\0') {
        static uint64_t s_cseq = 0;
        (void)snprintf(cfg_path, sizeof(cfg_path), "%s/rc_cfg_%llu_%llu.txt",
                       tmp_dir, (unsigned long long)fci_now_ns(),
                       (unsigned long long)(++s_cseq));
        char cfg_body[640];
        int  clen = snprintf(cfg_body, sizeof(cfg_body), "header = \"Authorization: Bearer %s\"\n",
                             rc->bearer_token);
        if (clen <= 0 || (size_t)clen >= sizeof(cfg_body) ||
            fci_write_file_atomic(cfg_path, cfg_body, (size_t)clen, 0600U, NULL) != FCI_OK) {
            return false;
        }
    }

    char b3_hdr[96];
    b3_hdr[0] = '\0';
    if (is_put && blake3_hex != NULL && blake3_hex[0] != '\0') {
        (void)snprintf(b3_hdr, sizeof(b3_hdr), "X-FastCi-Blake3: %s", blake3_hex);
    }

    const char *argv[20];
    size_t      argc = 0;
    argv[argc++] = "curl";
    argv[argc++] = "--silent";
    argv[argc++] = "--fail";
    argv[argc++] = "--max-time";
    argv[argc++] = max_time;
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
    } else {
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
    if (ok && bytes_out != NULL) {
        fci_stat_t fst;
        if (fci_stat(local_file, &fst) == FCI_OK && fst.exists) {
            *bytes_out = fst.size;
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
    return (n >= 0 && (size_t)n < cap) ? FCI_OK : FCI_ERR_LIMIT;
}

static bool remote_get_file(fci_remote_cas_t *rc, const fci_cas_t *local_cas,
                            const char *kind, const char *hex, const char *ext,
                            const char *dest_tmp, char exp_blake3_out[65],
                            uint64_t *bytes_out, bool *was_error) {
    if (exp_blake3_out != NULL) exp_blake3_out[0] = '\0';
    if (bytes_out != NULL)      *bytes_out = 0;
    if (was_error != NULL)      *was_error = false;

    if (rc->scheme == FCI_REMOTE_FILE) {
        char rpath[FCI_MAX_PATH + 128U];
        if (file_remote_path(rc, kind, hex, ext, rpath, sizeof(rpath)) != FCI_OK) {
            return false;
        }
        if (!fci_file_exists(rpath)) {
            return false; /* clean miss */
        }
        if (fci_copy_file(rpath, dest_tmp, NULL) != FCI_OK) {
            if (was_error != NULL) *was_error = true;
            return false;
        }
        fci_stat_t fst;
        if (bytes_out != NULL && fci_stat(dest_tmp, &fst) == FCI_OK && fst.exists) {
            *bytes_out = fst.size;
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
        return true;
    }

    char uri[128];
    (void)snprintf(uri, sizeof(uri), "%s/%s", kind, hex);

    if (rc->scheme == FCI_REMOTE_HTTP) {
        http_resp_info_t info;
        if (!http_get_to_file(rc, uri, dest_tmp, &info)) {
            if (was_error != NULL) *was_error = true;
            return false;
        }
        if (info.status_code == 200 && info.ok) {
            if (exp_blake3_out != NULL && info.blake3_hex[0] != '\0') {
                memcpy(exp_blake3_out, info.blake3_hex, 65U);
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
        return https_curl_transfer(rc, false, uri, dest_tmp, NULL, tdir, bytes_out);
    }

    return false;
}

static bool remote_put_file(fci_remote_cas_t *rc, const fci_cas_t *local_cas,
                            const char *kind, const char *hex, const char *ext,
                            const char *src_path, const char *content_type,
                            const char *blake3_hex, uint64_t *bytes_out) {
    if (bytes_out != NULL) *bytes_out = 0;
    if (rc->read_only) return false;

    if (rc->scheme == FCI_REMOTE_FILE) {
        char rpath[FCI_MAX_PATH + 128U];
        if (file_remote_path(rc, kind, hex, ext, rpath, sizeof(rpath)) != FCI_OK) return false;
        if (ensure_parent_dir(rpath) != FCI_OK) return false;

        char rtmp[FCI_MAX_PATH + 192U];
        int  n = snprintf(rtmp, sizeof(rtmp), "%s.part_%llu",
                          rpath, (unsigned long long)fci_now_ns());
        if (n < 0 || (size_t)n >= sizeof(rtmp)) return false;
        if (fci_copy_file(src_path, rtmp, NULL) != FCI_OK) {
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
        fci_stat_t fst;
        if (bytes_out != NULL && fci_stat(rpath, &fst) == FCI_OK && fst.exists) {
            *bytes_out = fst.size;
        }
        return true;
    }

    char uri[128];
    (void)snprintf(uri, sizeof(uri), "%s/%s", kind, hex);

    if (rc->scheme == FCI_REMOTE_HTTP) {
        return http_put_from_file(rc, uri, src_path, content_type, blake3_hex, bytes_out);
    }
    if (rc->scheme == FCI_REMOTE_HTTPS) {
        char tdir[FCI_MAX_PATH + 32U];
        (void)snprintf(tdir, sizeof(tdir), "%s/tmp", local_cas->root_dir);
        return https_curl_transfer(rc, true, uri, src_path, blake3_hex, tdir, bytes_out);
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
    if (!remote_get_file(rc, local_cas, "ac", hex, ".json", tmp_meta, NULL, &meta_rx, &had_err)) {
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
        if (!is_valid_hex64(exp_arch_sha)) {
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
        if (!remote_get_file(rc, local_cas, "cas", hex, ".slz", tmp_obj, NULL, &obj_rx, &oerr)) {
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
                             "application/octet-stream", ohex, &otx)) {
            fci_mutex_lock(rc->mu);
            rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return;
        }
        tx_total += otx;
    }

    uint64_t mtx = 0;
    if (remote_put_file(rc, local_cas, "ac", hex, ".json", local_meta,
                        "application/json", NULL, &mtx)) {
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

fci_status_t fci_remote_cas_fetch_blob(fci_remote_cas_t *rc,
                                       const fci_cas_t *local_cas,
                                       const fci_digest_t *key,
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

    char     exp_b3[65];
    uint64_t rx      = 0;
    bool     had_err = false;
    if (!remote_get_file(rc, local_cas, "blobs", hex, ".blob", tpath, exp_b3, &rx, &had_err)) {
        (void)fci_remove_file(tpath);
        fci_mutex_lock(rc->mu);
        rc->stats.misses++;
        if (had_err) rc->stats.errors++;
        fci_mutex_unlock(rc->mu);
        return FCI_OK;
    }

    /* Verify BLAKE3 integrity whenever the server or sidecar provides X-FastCi-Blake3 */
    if (is_valid_hex64(exp_b3)) {
        fci_digest_t got_dig;
        char         got_hex[65];
        if (fci_blake3_file(tpath, &got_dig, NULL, NULL) != FCI_OK) {
            (void)fci_remove_file(tpath);
            return FCI_OK;
        }
        fci_digest_to_hex(&got_dig, got_hex);
        if (strcmp(got_hex, exp_b3) != 0) {
            (void)fci_remove_file(tpath);
            fci_mutex_lock(rc->mu);
            rc->stats.errors++;
            fci_mutex_unlock(rc->mu);
            return FCI_OK;
        }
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

void fci_remote_cas_push_blob(fci_remote_cas_t *rc,
                              const fci_cas_t *local_cas,
                              const fci_digest_t *key) {
    if (rc == NULL || rc->read_only || local_cas == NULL || key == NULL) {
        return;
    }
    char hex[65];
    fci_digest_to_hex(key, hex);

    char lpath[FCI_MAX_PATH + 128U];
    if (local_blob_path(local_cas, hex, lpath, sizeof(lpath)) != FCI_OK ||
        !fci_file_exists(lpath)) {
        return;
    }

    fci_digest_t bdig;
    char         bhex[65];
    bhex[0] = '\0';
    if (fci_blake3_file(lpath, &bdig, NULL, NULL) == FCI_OK) {
        fci_digest_to_hex(&bdig, bhex);
    }

    uint64_t tx = 0;
    if (remote_put_file(rc, local_cas, "blobs", hex, ".blob", lpath,
                        "application/octet-stream", bhex, &tx)) {
        fci_mutex_lock(rc->mu);
        rc->stats.uploads++;
        rc->stats.bytes_tx += tx;
        fci_mutex_unlock(rc->mu);
    } else {
        fci_mutex_lock(rc->mu);
        rc->stats.errors++;
        fci_mutex_unlock(rc->mu);
    }
}

/* ============================================================================
 * Built-in Lightweight HTTP/1.1 Remote CAS Server (`fastci remote-serve`)
 * ============================================================================ */

static void srv_send_simple(fci_sock_t c, int code, const char *reason, const char *body) {
    size_t blen = (body != NULL) ? strlen(body) : 0U;
    char   resp[512];
    int    n = snprintf(resp, sizeof(resp),
                        "HTTP/1.1 %d %s\r\n"
                        "Server: FastCi/%s\r\n"
                        "Content-Type: application/json\r\n"
                        "Content-Length: %zu\r\n"
                        "Connection: close\r\n\r\n%s",
                        code, reason, FCI_VERSION_STR, blen, body ? body : "");
    if (n > 0 && (size_t)n < sizeof(resp)) {
        (void)sock_send_all(c, (const uint8_t *)resp, (size_t)n);
    }
}

static bool srv_route_path(const char *uri, const char *storage_dir,
                           char *fs_path, size_t fs_cap) {
    const char *kind = NULL;
    const char *ext  = NULL;
    const char *hex  = NULL;

    if (strncmp(uri, "/ac/", 4U) == 0) {
        kind = "ac";
        ext  = ".json";
        hex  = uri + 4U;
    } else if (strncmp(uri, "/cas/", 5U) == 0) {
        kind = "cas";
        ext  = ".slz";
        hex  = uri + 5U;
    } else if (strncmp(uri, "/blobs/", 7U) == 0) {
        kind = "blobs";
        ext  = ".blob";
        hex  = uri + 7U;
    } else {
        return false;
    }
    if (!is_valid_hex64(hex)) {
        return false;
    }

    char pfx[3] = {hex[0], hex[1], '\0'};
    int  n = snprintf(fs_path, fs_cap, "%s/%s/%s/%s%s", storage_dir, kind, pfx, hex, ext);
    return (n > 0 && (size_t)n < fs_cap);
}

static void srv_handle_client(fci_sock_t c, const fci_remote_serve_opts_t *opts) {
    sock_set_timeouts(c, 15000U);

    uint8_t hbuf[RC_HDR_BUF_MAX];
    size_t  hlen    = 0;
    size_t  hdr_end = 0;
    while (hlen < sizeof(hbuf)) {
        int64_t n = sock_recv_some(c, hbuf + hlen, sizeof(hbuf) - hlen);
        if (n <= 0) break;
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
    if (hdr_end == 0) {
        srv_send_simple(c, 400, "Bad Request", "{\"error\":\"malformed headers\"}");
        return;
    }

    /* Parse request line: METHOD URI HTTP/1.x */
    char   method[16];
    char   uri[256];
    size_t first_nl = 0;
    while (first_nl < hdr_end && hbuf[first_nl] != '\r' && hbuf[first_nl] != '\n') {
        first_nl++;
    }
    char req_line[320];
    size_t rl_copy = (first_nl < sizeof(req_line) - 1U) ? first_nl : (sizeof(req_line) - 1U);
    memcpy(req_line, hbuf, rl_copy);
    req_line[rl_copy] = '\0';

    if (sscanf(req_line, "%15s %255s", method, uri) != 2) {
        srv_send_simple(c, 400, "Bad Request", "{\"error\":\"bad request line\"}");
        return;
    }

    if (strcmp(method, "GET") == 0 && strcmp(uri, "/healthz") == 0) {
        srv_send_simple(c, 200, "OK", "{\"status\":\"ok\",\"service\":\"fastci-remote-cas\"}");
        return;
    }

    /* Parse headers */
    int64_t content_len = 0;
    char    auth_tok[512];
    char    req_b3[65];
    auth_tok[0] = '\0';
    req_b3[0]   = '\0';

    size_t pos = first_nl;
    while (pos < hdr_end) {
        while (pos < hdr_end && (hbuf[pos] == '\r' || hbuf[pos] == '\n')) pos++;
        if (pos >= hdr_end) break;
        size_t start = pos;
        while (pos < hdr_end && hbuf[pos] != '\r' && hbuf[pos] != '\n') pos++;
        size_t llen = pos - start;
        if (llen == 0) continue;

        char line[640];
        size_t lcopy = (llen < sizeof(line) - 1U) ? llen : (sizeof(line) - 1U);
        memcpy(line, hbuf + start, lcopy);
        line[lcopy] = '\0';

        if (ascii_starts_with_ci(line, "content-length:")) {
            const char *v = line + 15U;
            while (*v == ' ' || *v == '\t') v++;
            content_len = (int64_t)strtoll(v, NULL, 10);
        } else if (ascii_starts_with_ci(line, "authorization:")) {
            const char *v = line + 14U;
            while (*v == ' ' || *v == '\t') v++;
            if (ascii_starts_with_ci(v, "bearer ")) {
                v += 7U;
                while (*v == ' ' || *v == '\t') v++;
                size_t tl = strlen(v);
                if (tl < sizeof(auth_tok)) {
                    memcpy(auth_tok, v, tl + 1U);
                }
            }
        } else if (ascii_starts_with_ci(line, "x-fastci-blake3:")) {
            const char *v = line + 16U;
            while (*v == ' ' || *v == '\t') v++;
            if (strlen(v) >= 64U) {
                memcpy(req_b3, v, 64U);
                req_b3[64] = '\0';
            }
        }
    }

    /* Enforce optional Bearer token in constant time */
    if (opts->bearer_token != NULL && opts->bearer_token[0] != '\0') {
        if (!ct_str_eq(auth_tok, opts->bearer_token)) {
            srv_send_simple(c, 401, "Unauthorized", "{\"error\":\"invalid bearer token\"}");
            return;
        }
    }

    char fs_path[FCI_MAX_PATH];
    if (!srv_route_path(uri, opts->storage_dir, fs_path, sizeof(fs_path))) {
        srv_send_simple(c, 404, "Not Found", "{\"error\":\"invalid CAS route\"}");
        return;
    }

    if (strcmp(method, "GET") == 0 || strcmp(method, "HEAD") == 0) {
        fci_stat_t fst;
        if (fci_stat(fs_path, &fst) != FCI_OK || !fst.exists || fst.is_dir) {
            srv_send_simple(c, 404, "Not Found", "{\"error\":\"not found\"}");
            return;
        }
        fci_digest_t fdig;
        char         fhex[65];
        fhex[0] = '\0';
        if (fci_blake3_file(fs_path, &fdig, NULL, NULL) == FCI_OK) {
            fci_digest_to_hex(&fdig, fhex);
        }

        char hdr[512];
        int  hn = snprintf(hdr, sizeof(hdr),
                           "HTTP/1.1 200 OK\r\n"
                           "Server: FastCi/%s\r\n"
                           "Content-Type: application/octet-stream\r\n"
                           "Content-Length: %llu\r\n"
                           "%s%s%s"
                           "Connection: close\r\n\r\n",
                           FCI_VERSION_STR, (unsigned long long)fst.size,
                           (fhex[0] != '\0') ? "X-FastCi-Blake3: " : "",
                           fhex,
                           (fhex[0] != '\0') ? "\r\n" : "");
        if (hn <= 0 || (size_t)hn >= sizeof(hdr) ||
            !sock_send_all(c, (const uint8_t *)hdr, (size_t)hn)) {
            return;
        }
        if (strcmp(method, "HEAD") == 0) {
            return;
        }

        FILE *fp = fopen(fs_path, "rb");
        if (fp == NULL) return;
        uint8_t *chunk = (uint8_t *)malloc(RC_IO_CHUNK);
        if (chunk != NULL) {
            for (;;) {
                size_t n = fread(chunk, 1U, RC_IO_CHUNK, fp);
                if (n == 0) break;
                if (!sock_send_all(c, chunk, n)) break;
            }
            free(chunk);
        }
        (void)fclose(fp);
        return;
    }

    if (strcmp(method, "PUT") == 0) {
        if (opts->read_only) {
            srv_send_simple(c, 403, "Forbidden", "{\"error\":\"server is read-only\"}");
            return;
        }
        if (content_len < 0 || content_len > (int64_t)RC_MAX_BODY_BYTES) {
            srv_send_simple(c, 413, "Payload Too Large", "{\"error\":\"body exceeds limit\"}");
            return;
        }
        if (ensure_parent_dir(fs_path) != FCI_OK) {
            srv_send_simple(c, 500, "Internal Server Error", "{\"error\":\"mkdir failed\"}");
            return;
        }

        char tmp_path[FCI_MAX_PATH + 128U];
        int  tn = snprintf(tmp_path, sizeof(tmp_path), "%s.srv_%llu.part",
                           fs_path, (unsigned long long)fci_now_ns());
        if (tn < 0 || (size_t)tn >= sizeof(tmp_path)) {
            srv_send_simple(c, 500, "Internal Server Error", "{\"error\":\"path too long\"}");
            return;
        }

        FILE *fp = fopen(tmp_path, "wb");
        if (fp == NULL) {
            srv_send_simple(c, 500, "Internal Server Error", "{\"error\":\"open failed\"}");
            return;
        }

        uint64_t got      = 0;
        size_t   buffered = hlen - hdr_end;
        if (buffered > (size_t)content_len) buffered = (size_t)content_len;
        if (buffered > 0) {
            if (fwrite(hbuf + hdr_end, 1U, buffered, fp) != buffered) {
                (void)fclose(fp);
                (void)fci_remove_file(tmp_path);
                srv_send_simple(c, 500, "Internal Server Error", "{\"error\":\"write failed\"}");
                return;
            }
            got += (uint64_t)buffered;
        }

        uint8_t *chunk = (uint8_t *)malloc(RC_IO_CHUNK);
        if (chunk == NULL) {
            (void)fclose(fp);
            (void)fci_remove_file(tmp_path);
            srv_send_simple(c, 500, "Internal Server Error", "{\"error\":\"oom\"}");
            return;
        }

        bool ok = true;
        while (got < (uint64_t)content_len) {
            uint64_t rem  = (uint64_t)content_len - got;
            size_t   want = (rem < (uint64_t)RC_IO_CHUNK) ? (size_t)rem : (size_t)RC_IO_CHUNK;
            int64_t  n    = sock_recv_some(c, chunk, want);
            if (n <= 0) {
                ok = false;
                break;
            }
            if (fwrite(chunk, 1U, (size_t)n, fp) != (size_t)n) {
                ok = false;
                break;
            }
            got += (uint64_t)n;
        }
        free(chunk);
        if (fclose(fp) != 0) ok = false;

        if (!ok || got != (uint64_t)content_len) {
            (void)fci_remove_file(tmp_path);
            srv_send_simple(c, 400, "Bad Request", "{\"error\":\"truncated upload\"}");
            return;
        }

        /* Verify optional X-FastCi-Blake3 digest before committing */
        if (req_b3[0] != '\0') {
            fci_digest_t udig;
            char         uhex[65];
            if (!is_valid_hex64(req_b3) || fci_blake3_file(tmp_path, &udig, NULL, NULL) != FCI_OK) {
                (void)fci_remove_file(tmp_path);
                srv_send_simple(c, 400, "Bad Request", "{\"error\":\"invalid blake3 header\"}");
                return;
            }
            fci_digest_to_hex(&udig, uhex);
            if (strcmp(uhex, req_b3) != 0) {
                (void)fci_remove_file(tmp_path);
                srv_send_simple(c, 400, "Bad Request", "{\"error\":\"blake3 mismatch\"}");
                return;
            }
        }

        if (fci_move_file(tmp_path, fs_path, NULL) != FCI_OK) {
            (void)fci_remove_file(tmp_path);
            srv_send_simple(c, 500, "Internal Server Error", "{\"error\":\"commit failed\"}");
            return;
        }
        srv_send_simple(c, 201, "Created", "{\"status\":\"stored\"}");
        return;
    }

    srv_send_simple(c, 405, "Method Not Allowed", "{\"error\":\"method not allowed\"}");
}

fci_status_t fci_remote_cas_serve(const fci_remote_serve_opts_t *opts, fci_err_t *err) {
    if (opts == NULL || opts->storage_dir == NULL || opts->storage_dir[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "remote-serve requires storage_dir");
    }
    fci_status_t st = fci_mkdir_p(opts->storage_dir, err);
    if (st != FCI_OK) {
        return st;
    }

    net_init_once();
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
        sock_close(lsock);
        return fci_err_set(err, FCI_ERR_IO, "remote-serve bind(%s:%s) failed", host, port_buf);
    }
    freeaddrinfo(res);

    if (listen(lsock, 64) != 0) {
        sock_close(lsock);
        return fci_err_set(err, FCI_ERR_IO, "remote-serve listen() failed");
    }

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
        printf("FastCi Remote CAS listening on http://%s:%u (dir=%s%s%s)\n",
               host, (unsigned)bound_port, opts->storage_dir,
               opts->read_only ? ", read-only" : "",
               (opts->bearer_token != NULL && opts->bearer_token[0] != '\0') ? ", bearer-auth" : "");
        (void)fflush(stdout);
    }

    uint32_t handled = 0;
    while (opts->max_requests == 0U || handled < opts->max_requests) {
        fci_sock_t client = accept(lsock, NULL, NULL);
        if (client == FCI_INVALID_SOCK) {
#if !defined(FCI_OS_WINDOWS)
            if (errno == EINTR) continue;
#endif
            break;
        }
        srv_handle_client(client, opts);
        sock_close(client);
        handled++;
    }

    sock_close(lsock);
    return FCI_OK;
}
