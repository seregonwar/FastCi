/* FastCi - Distributed compilation HTTP transport.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif

#include "fastci/dist_http.h"
#include "fastci/os.h"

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
typedef SOCKET dh_sock_t;
#  define DH_INVALID_SOCK INVALID_SOCKET
#  define DH_SOCKLEN_CAST(x) ((int)(x))
#else
#  include <arpa/inet.h>
#  include <fcntl.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <poll.h>
#  include <sys/socket.h>
#  include <sys/time.h>
#  include <sys/types.h>
#  include <unistd.h>
typedef int dh_sock_t;
#  define DH_INVALID_SOCK (-1)
#  define DH_SOCKLEN_CAST(x) ((socklen_t)(x))
#endif

enum {
    DH_QUEUE_CAP         = 128U,
    DH_MAX_WORKERS       = 64U,
    DH_DEFAULT_WORKERS   = 16U,
    DH_IO_CHUNK          = 65536U,
    DH_HEADER_TIMEOUT_MS = 2500U,
    DH_CONN_TIMEOUT_MS   = 5000U,
    DH_DEFAULT_TIMEOUT   = 10000U,
    DH_MAX_HEADERS       = 64U
};

/* ============================================================================
 * Portable socket helpers
 * ============================================================================ */

#if defined(FCI_OS_WINDOWS)
static INIT_ONCE g_dh_wsa_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK dh_wsa_init(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    WSADATA wd;
    return WSAStartup(MAKEWORD(2, 2), &wd) == 0 ? TRUE : FALSE;
}
static void dh_net_init(void) {
    (void)InitOnceExecuteOnce(&g_dh_wsa_once, dh_wsa_init, NULL, NULL);
}
#else
static void dh_net_init(void) {}
#endif

static void dh_sock_close(dh_sock_t s) {
    if (s == DH_INVALID_SOCK) return;
#if defined(FCI_OS_WINDOWS)
    (void)closesocket(s);
#else
    (void)close(s);
#endif
}

static void dh_sock_set_timeouts(dh_sock_t s, uint32_t timeout_ms) {
    if (timeout_ms == 0U) timeout_ms = DH_DEFAULT_TIMEOUT;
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

static void dh_sock_set_nodelay(dh_sock_t s) {
    int one = 1;
    (void)setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one,
                     DH_SOCKLEN_CAST(sizeof(one)));
#if !defined(FCI_OS_WINDOWS) && defined(SO_NOSIGPIPE)
    (void)setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, (const char *)&one,
                     DH_SOCKLEN_CAST(sizeof(one)));
#endif
}

static bool dh_send_all(dh_sock_t s, const uint8_t *buf, size_t len) {
    size_t sent = 0U;
    while (sent < len) {
        size_t rem = len - sent;
        if (rem > 1048576U) rem = 1048576U;
#if defined(FCI_OS_WINDOWS)
        int n = send(s, (const char *)(buf + sent), (int)rem, 0);
        if (n <= 0) return false;
        sent += (size_t)n;
#else
        int flags = 0;
#  if defined(MSG_NOSIGNAL)
        flags = MSG_NOSIGNAL;
#  endif
        ssize_t n = send(s, buf + sent, rem, flags);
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

static int64_t dh_recv_some(dh_sock_t s, uint8_t *buf, size_t cap) {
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

static bool dh_sock_set_nonblocking(dh_sock_t s, bool enabled) {
#if defined(FCI_OS_WINDOWS)
    u_long mode = enabled ? 1UL : 0UL;
    return ioctlsocket(s, (long)FIONBIO, &mode) == 0;
#else
    int flags = fcntl(s, F_GETFL, 0);
    if (flags < 0) return false;
    int next = enabled ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK);
    return fcntl(s, F_SETFL, next) == 0;
#endif
}

static bool dh_connect_timeout(dh_sock_t s, const struct sockaddr *addr,
                               size_t addr_len, uint32_t timeout_ms) {
    if (!dh_sock_set_nonblocking(s, true)) return false;
    int rc = connect(s, addr, DH_SOCKLEN_CAST(addr_len));
    if (rc != 0) {
#if defined(FCI_OS_WINDOWS)
        if (WSAGetLastError() != WSAEWOULDBLOCK) return false;
        fd_set wfds;
        fd_set efds;
        FD_ZERO(&wfds);
        FD_ZERO(&efds);
        FD_SET(s, &wfds);
        FD_SET(s, &efds);
        struct timeval tv;
        tv.tv_sec  = (long)((int32_t)(timeout_ms / 1000U));
        tv.tv_usec = (long)((int32_t)((timeout_ms % 1000U) * 1000U));
        int sr = select(0, NULL, &wfds, &efds, &tv);
        if (sr <= 0 || FD_ISSET(s, &efds)) return false;
        int err = 0;
        int err_len = (int)sizeof(err);
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&err, &err_len) != 0 ||
            err != 0) {
            return false;
        }
#else
        if (errno != EINPROGRESS) return false;
        uint64_t deadline_ns = fci_now_ns() + (uint64_t)timeout_ms * 1000000ULL;
        int sr = 0;
        for (;;) {
            uint64_t now_ns = fci_now_ns();
            if (now_ns >= deadline_ns) return false;
            uint64_t rem_ms = (deadline_ns - now_ns + 999999ULL) / 1000000ULL;
            int wait_ms = (rem_ms > 2147483647ULL) ? 2147483647 : (int)rem_ms;
            struct pollfd pfd;
            pfd.fd      = s;
            pfd.events  = POLLOUT;
            pfd.revents = 0;
            sr = poll(&pfd, 1, wait_ms);
            if (sr < 0 && errno == EINTR) continue;
            break;
        }
        if (sr <= 0) return false;
        int err = 0;
        socklen_t err_len = (socklen_t)sizeof(err);
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &err_len) != 0 || err != 0) {
            return false;
        }
#endif
    }
    return dh_sock_set_nonblocking(s, false);
}

static dh_sock_t dh_connect_host(const char *host, const char *port,
                                 uint32_t timeout_ms) {
    dh_net_init();
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res = NULL;
    if (getaddrinfo(host, port, &hints, &res) != 0 || res == NULL) {
        return DH_INVALID_SOCK;
    }

    dh_sock_t s = DH_INVALID_SOCK;
    for (struct addrinfo *ai = res; ai != NULL; ai = ai->ai_next) {
        dh_sock_t cand = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (cand == DH_INVALID_SOCK) continue;
        dh_sock_set_timeouts(cand, timeout_ms);
        if (dh_connect_timeout(cand, ai->ai_addr, (size_t)ai->ai_addrlen,
                               timeout_ms)) {
            dh_sock_set_nodelay(cand);
            s = cand;
            break;
        }
        dh_sock_close(cand);
    }
    freeaddrinfo(res);
    return s;
}

/* ============================================================================
 * Strict request-head parser
 * ============================================================================ */

static bool dh_is_tchar(uint8_t ch) {
    if ((ch >= (uint8_t)'0' && ch <= (uint8_t)'9') ||
        (ch >= (uint8_t)'A' && ch <= (uint8_t)'Z') ||
        (ch >= (uint8_t)'a' && ch <= (uint8_t)'z')) {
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

static bool dh_name_ieq(const uint8_t *name, size_t nlen, const char *lit) {
    size_t llen = strlen(lit);
    if (nlen != llen) return false;
    for (size_t i = 0U; i < nlen; ++i) {
        uint8_t a = name[i];
        uint8_t b = (uint8_t)lit[i];
        if (a >= (uint8_t)'A' && a <= (uint8_t)'Z') a = (uint8_t)(a + 32U);
        if (b >= (uint8_t)'A' && b <= (uint8_t)'Z') b = (uint8_t)(b + 32U);
        if (a != b) return false;
    }
    return true;
}

static bool dh_parse_u64(const uint8_t *v, size_t n, uint64_t *out) {
    if (v == NULL || n == 0U || out == NULL) return false;
    uint64_t acc = 0U;
    for (size_t i = 0U; i < n; ++i) {
        uint8_t ch = v[i];
        if (ch < (uint8_t)'0' || ch > (uint8_t)'9') return false;
        uint64_t digit = (uint64_t)(ch - (uint8_t)'0');
        if (acc > ((uint64_t)INT64_MAX - digit) / 10ULL) return false;
        acc = acc * 10ULL + digit;
    }
    *out = acc;
    return true;
}

bool fci_dist_http_parse_head(const uint8_t *data, size_t len,
                              fci_dist_http_head_t *out) {
    if (data == NULL || out == NULL) return false;
    memset(out, 0, sizeof(*out));
    out->content_length = -1;
    if (len < 18U || len > (size_t)FCI_DIST_HTTP_HEAD_CAP) return false;
    if (data[len - 4U] != '\r' || data[len - 3U] != '\n' ||
        data[len - 2U] != '\r' || data[len - 1U] != '\n') {
        return false;
    }

    size_t pos = 0U;
    while (pos + 1U < len && !(data[pos] == '\r' && data[pos + 1U] == '\n')) {
        uint8_t ch = data[pos];
        if (ch < 0x20U || ch == 0x7FU) return false; /* no bare CR/LF/ctrl */
        pos++;
    }
    if (pos + 1U >= len) return false;
    size_t line_len = pos;
    pos += 2U;

    /* METHOD SP PATH[?QUERY] SP HTTP/x.y */
    size_t i = 0U;
    size_t m_start = i;
    while (i < line_len && data[i] != (uint8_t)' ') {
        uint8_t ch = data[i];
        if (ch < (uint8_t)'A' || ch > (uint8_t)'Z') return false;
        i++;
    }
    size_t m_len = i - m_start;
    if (m_len == 0U || m_len >= (size_t)FCI_DIST_HTTP_METHOD_CAP) return false;
    if (i >= line_len || data[i] != (uint8_t)' ') return false;
    i++;

    size_t u_start = i;
    while (i < line_len && data[i] != (uint8_t)' ') {
        uint8_t ch = data[i];
        if (ch <= 0x20U || ch >= 0x7FU) return false;
        i++;
    }
    size_t u_len = i - u_start;
    if (u_len == 0U || i >= line_len || data[i] != (uint8_t)' ') return false;
    i++;

    size_t p_start = i;
    size_t p_len   = line_len - p_start;
    if (p_len != 8U) return false;
    if (memcmp(data + p_start, "HTTP/1.1", 8U) != 0 &&
        memcmp(data + p_start, "HTTP/1.0", 8U) != 0) {
        return false;
    }
    bool http11 = memcmp(data + p_start, "HTTP/1.1", 8U) == 0;

    memcpy(out->method, data + m_start, m_len);
    out->method[m_len] = '\0';

    const uint8_t *uri = data + u_start;
    if (uri[0] != (uint8_t)'/') return false;
    size_t qpos = 0U;
    bool   has_query = false;
    for (size_t k = 0U; k < u_len; ++k) {
        uint8_t ch = uri[k];
        if (ch == (uint8_t)'?' && !has_query) {
            has_query = true;
            qpos      = k;
            continue;
        }
        if (ch == (uint8_t)'#' || ch == (uint8_t)'\\' ||
            ch == (uint8_t)'?' || ch < 0x21U || ch > 0x7EU) {
            return false;
        }
    }
    size_t path_len  = has_query ? qpos : u_len;
    size_t query_len = has_query ? (u_len - qpos - 1U) : 0U;
    if (path_len == 0U || path_len >= (size_t)FCI_DIST_HTTP_PATH_CAP) return false;
    if (query_len >= (size_t)FCI_DIST_HTTP_QUERY_CAP) return false;
    memcpy(out->path, uri, path_len);
    out->path[path_len] = '\0';
    if (query_len > 0U) {
        memcpy(out->query, uri + qpos + 1U, query_len);
        out->query[query_len] = '\0';
    }

    bool have_host = false;
    bool have_cl   = false;
    bool have_auth = false;
    uint32_t header_count = 0U;
    while (pos < len) {
        size_t start = pos;
        while (pos + 1U < len && !(data[pos] == '\r' && data[pos + 1U] == '\n')) {
            uint8_t ch = data[pos];
            if (ch == 0x00U) return false;
            if (ch == '\r' || ch == '\n') return false;
            pos++;
        }
        if (pos + 1U >= len) return false;
        size_t hlen = pos - start;
        pos += 2U;
        if (hlen == 0U) {
            if (pos != len) return false; /* bytes after the final CRLF */
            break;
        }
        if (++header_count > DH_MAX_HEADERS) return false;
        if (data[start] == (uint8_t)' ' || data[start] == (uint8_t)'\t') {
            return false; /* obs-fold */
        }
        size_t colon = start;
        while (colon < start + hlen && data[colon] != (uint8_t)':') colon++;
        if (colon == start || colon >= start + hlen) return false;
        size_t nlen = colon - start;
        for (size_t k = 0U; k < nlen; ++k) {
            if (!dh_is_tchar(data[start + k])) return false;
        }
        size_t vstart = colon + 1U;
        size_t vend   = start + hlen;
        while (vstart < vend &&
               (data[vstart] == (uint8_t)' ' || data[vstart] == (uint8_t)'\t')) {
            vstart++;
        }
        while (vend > vstart &&
               (data[vend - 1U] == (uint8_t)' ' || data[vend - 1U] == (uint8_t)'\t')) {
            vend--;
        }
        for (size_t k = vstart; k < vend; ++k) {
            uint8_t ch = data[k];
            if ((ch < 0x20U && ch != (uint8_t)'\t') || ch == 0x7FU) return false;
        }
        const uint8_t *val = data + vstart;
        size_t vlen = vend - vstart;

        if (dh_name_ieq(data + start, nlen, "host")) {
            if (have_host || vlen == 0U) return false;
            for (size_t k = 0U; k < vlen; ++k) {
                uint8_t ch = val[k];
                if (ch <= 0x20U || ch == (uint8_t)'/' || ch == (uint8_t)'@' ||
                    ch >= 0x7FU) {
                    return false;
                }
            }
            have_host = true;
        } else if (dh_name_ieq(data + start, nlen, "content-length")) {
            uint64_t cl = 0U;
            if (have_cl || !dh_parse_u64(val, vlen, &cl)) return false;
            have_cl = true;
            out->content_length = (int64_t)cl;
        } else if (dh_name_ieq(data + start, nlen, "authorization")) {
            if (have_auth || vlen == 0U || vlen >= (size_t)FCI_DIST_HTTP_AUTH_CAP) {
                return false;
            }
            have_auth = true;
            memcpy(out->authorization, val, vlen);
            out->authorization[vlen] = '\0';
        } else if (dh_name_ieq(data + start, nlen, "transfer-encoding")) {
            return false; /* chunked/other encodings are not modeled */
        }
    }

    if (pos != len) return false;
    if (http11 && !have_host) return false;

    bool has_body_method = strcmp(out->method, "POST") == 0 ||
                           strcmp(out->method, "PUT") == 0 ||
                           strcmp(out->method, "PATCH") == 0;
    if (has_body_method && !have_cl) return false;
    if (!has_body_method && out->content_length > 0) return false;
    if (out->content_length > (int64_t)(1024LL * 1024LL * 1024LL)) return false;
    return true;
}

/* ============================================================================
 * Server control block
 * ============================================================================ */

struct fci_dist_http_ctl {
    fci_mutex_t *mu;
    bool         stopping;
    bool         ready;
    uint16_t     port;
};

fci_dist_http_ctl_t *fci_dist_http_ctl_create(void) {
    fci_dist_http_ctl_t *ctl = (fci_dist_http_ctl_t *)calloc(1U, sizeof(*ctl));
    if (ctl == NULL) return NULL;
    ctl->mu = fci_mutex_create();
    if (ctl->mu == NULL) {
        free(ctl);
        return NULL;
    }
    return ctl;
}

void fci_dist_http_ctl_destroy(fci_dist_http_ctl_t *ctl) {
    if (ctl == NULL) return;
    if (ctl->mu != NULL) fci_mutex_destroy(ctl->mu);
    free(ctl);
}

void fci_dist_http_ctl_stop(fci_dist_http_ctl_t *ctl) {
    if (ctl == NULL) return;
    fci_mutex_lock(ctl->mu);
    ctl->stopping = true;
    fci_mutex_unlock(ctl->mu);
}

bool fci_dist_http_ctl_stopping(fci_dist_http_ctl_t *ctl) {
    if (ctl == NULL) return false;
    fci_mutex_lock(ctl->mu);
    bool v = ctl->stopping;
    fci_mutex_unlock(ctl->mu);
    return v;
}

bool fci_dist_http_ctl_ready(fci_dist_http_ctl_t *ctl) {
    if (ctl == NULL) return false;
    fci_mutex_lock(ctl->mu);
    bool v = ctl->ready;
    fci_mutex_unlock(ctl->mu);
    return v;
}

uint16_t fci_dist_http_ctl_port(fci_dist_http_ctl_t *ctl) {
    if (ctl == NULL) return 0U;
    fci_mutex_lock(ctl->mu);
    uint16_t v = ctl->port;
    fci_mutex_unlock(ctl->mu);
    return v;
}

static void dh_ctl_set_ready(fci_dist_http_ctl_t *ctl, uint16_t port) {
    if (ctl == NULL) return;
    fci_mutex_lock(ctl->mu);
    ctl->port = port;
    ctl->ready = true;
    fci_mutex_unlock(ctl->mu);
}

/* ============================================================================
 * Server
 * ============================================================================ */

typedef struct {
    const fci_dist_http_opts_t  *opts;
    fci_dist_http_handler_fn     handler;
    void                        *user;
    fci_mutex_t                 *mu;
    fci_cond_t                  *cv;
    dh_sock_t                    queue[DH_QUEUE_CAP];
    uint32_t                     qhead;
    uint32_t                     qtail;
    uint32_t                     qcount;
    bool                         stopping;
    uint64_t                     served;
    size_t                       max_body;
} dh_server_t;

static const char *dh_reason(int status) {
    switch (status) {
        case 200: return "OK";
        case 201: return "Created";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 408: return "Request Timeout";
        case 409: return "Conflict";
        case 411: return "Length Required";
        case 413: return "Payload Too Large";
        case 415: return "Unsupported Media Type";
        case 429: return "Too Many Requests";
        case 431: return "Request Header Fields Too Large";
        case 500: return "Internal Server Error";
        case 501: return "Not Implemented";
        case 503: return "Service Unavailable";
        default:  return "Error";
    }
}

static int dh_wait_readable(dh_sock_t s, uint32_t wait_ms) {
#if defined(FCI_OS_WINDOWS)
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(s, &rfds);
    struct timeval tv;
    tv.tv_sec  = (long)(wait_ms / 1000U);
    tv.tv_usec = (long)((wait_ms % 1000U) * 1000U);
    return select(0, &rfds, NULL, NULL, &tv);
#else
    struct pollfd pfd;
    pfd.fd      = s;
    pfd.events  = POLLIN;
    pfd.revents = 0;
    for (;;) {
        int r = poll(&pfd, 1, (int)wait_ms);
        if (r < 0 && errno == EINTR) continue;
        return r;
    }
#endif
}

/* Read bytes with strict total wall-clock deadline (defeating Slowloris trickle)
 * and early wake on server stop. Returns >0 bytes, 0 on EOF, -1 on error/stop,
 * -2 on deadline expiry. */
static int64_t dh_recv_deadline(dh_sock_t s, uint8_t *buf, size_t cap,
                                uint64_t deadline_ns, fci_dist_http_ctl_t *ctl) {
    for (;;) {
        if (ctl != NULL && fci_dist_http_ctl_stopping(ctl)) {
            return -1;
        }
        uint64_t now_ns = fci_now_ns();
        if (now_ns >= deadline_ns) {
            return -2;
        }
        uint64_t rem_ms = (deadline_ns - now_ns + 999999ULL) / 1000000ULL;
        uint32_t slice  = (rem_ms > 200ULL) ? 200U : (uint32_t)rem_ms;
        if (slice == 0U) slice = 1U;
        int r = dh_wait_readable(s, slice);
        if (r < 0) return -1;
        if (r == 0) continue;
        return dh_recv_some(s, buf, cap);
    }
}

static void dh_send_response(dh_sock_t c, const fci_dist_http_resp_t *resp) {
    int status = (resp->status == 0) ? 200 : resp->status;
    if (status < 200 || status > 599) status = 500;
    bool no_body = (status == 204 || status == 304);
    size_t blen = 0U;
    if (!no_body && resp->body != NULL) blen = resp->body_len;
    if (blen > (size_t)FCI_DIST_HTTP_RESP_CAP) {
        status  = 500;
        no_body = false;
        blen    = 0U;
    }

    const char *ctype = (resp->content_type != NULL && resp->content_type[0] != '\0')
                        ? resp->content_type
                        : "application/json";
    char hdr[512];
    int  n;
    if (no_body) {
        /* RFC 9110 §8.6: 204/304 responses MUST NOT include Content-Length. */
        n = snprintf(hdr, sizeof(hdr),
                     "HTTP/1.1 %d %s\r\n"
                     "Server: FastCi/%s\r\n"
                     "Connection: close\r\n\r\n",
                     status, dh_reason(status), FCI_VERSION_STR);
    } else if (resp->allow != NULL && resp->allow[0] != '\0' && status == 405) {
        n = snprintf(hdr, sizeof(hdr),
                     "HTTP/1.1 405 %s\r\n"
                     "Server: FastCi/%s\r\n"
                     "Allow: %s\r\n"
                     "Content-Type: %s\r\n"
                     "Content-Length: %zu\r\n"
                     "Connection: close\r\n\r\n",
                     dh_reason(status), FCI_VERSION_STR, resp->allow, ctype, blen);
    } else {
        n = snprintf(hdr, sizeof(hdr),
                     "HTTP/1.1 %d %s\r\n"
                     "Server: FastCi/%s\r\n"
                     "Content-Type: %s\r\n"
                     "Content-Length: %zu\r\n"
                     "Connection: close\r\n\r\n",
                     status, dh_reason(status), FCI_VERSION_STR, ctype, blen);
    }
    if (n <= 0 || (size_t)n >= sizeof(hdr)) return;
    if (!dh_send_all(c, (const uint8_t *)hdr, (size_t)n)) return;
    if (blen > 0U) {
        (void)dh_send_all(c, (const uint8_t *)resp->body, blen);
    }
}

static void dh_server_stop(dh_server_t *srv) {
    fci_mutex_lock(srv->mu);
    srv->stopping = true;
    fci_cond_broadcast(srv->cv);
    fci_mutex_unlock(srv->mu);
}

static void dh_handle_connection(dh_server_t *srv, dh_sock_t c) {
    dh_sock_set_timeouts(c, DH_CONN_TIMEOUT_MS);
    dh_sock_set_nodelay(c);
    uint64_t began_ns       = fci_now_ns();
    uint64_t hdr_deadline   = began_ns + (uint64_t)DH_HEADER_TIMEOUT_MS * 1000000ULL;
    uint64_t total_deadline = began_ns + (uint64_t)DH_CONN_TIMEOUT_MS * 1000000ULL;
    fci_dist_http_ctl_t *ctl = srv->opts->ctl;

    uint8_t hdr[FCI_DIST_HTTP_HEAD_CAP];
    size_t  hlen    = 0U;
    size_t  hdr_end = 0U;
    while (hdr_end == 0U && hlen < sizeof(hdr)) {
        int64_t n = dh_recv_deadline(c, hdr + hlen, sizeof(hdr) - hlen,
                                     hdr_deadline, ctl);
        if (n == -2) {
            fci_dist_http_resp_t resp;
            memset(&resp, 0, sizeof(resp));
            resp.status = 408;
            dh_send_response(c, &resp);
            return;
        }
        if (n <= 0) return;
        hlen += (size_t)n;
        for (size_t i = 0U; i + 4U <= hlen; ++i) {
            if (hdr[i] == '\r' && hdr[i + 1U] == '\n' &&
                hdr[i + 2U] == '\r' && hdr[i + 3U] == '\n') {
                hdr_end = i + 4U;
                break;
            }
        }
    }
    if (hdr_end == 0U) {
        fci_dist_http_resp_t resp;
        memset(&resp, 0, sizeof(resp));
        resp.status = 431;
        dh_send_response(c, &resp);
        return;
    }

    fci_dist_http_head_t head;
    if (!fci_dist_http_parse_head(hdr, hdr_end, &head)) {
        fci_dist_http_resp_t resp;
        memset(&resp, 0, sizeof(resp));
        resp.status = 400;
        dh_send_response(c, &resp);
        return;
    }

    if (head.content_length > (int64_t)srv->max_body) {
        fci_dist_http_resp_t resp;
        memset(&resp, 0, sizeof(resp));
        resp.status = 413;
        dh_send_response(c, &resp);
        return;
    }

    size_t extra = hlen - hdr_end;
    if (head.content_length < 0 && extra > 0U) {
        fci_dist_http_resp_t resp;
        memset(&resp, 0, sizeof(resp));
        resp.status = 400;
        dh_send_response(c, &resp);
        return;
    }
    if (head.content_length >= 0 && (uint64_t)extra > (uint64_t)head.content_length) {
        fci_dist_http_resp_t resp;
        memset(&resp, 0, sizeof(resp));
        resp.status = 400;
        dh_send_response(c, &resp);
        return;
    }

    char  *body = NULL;
    size_t body_len = 0U;
    if (head.content_length > 0) {
        body_len = (size_t)head.content_length;
        body = (char *)malloc(body_len + 1U);
        if (body == NULL) {
            fci_dist_http_resp_t resp;
            memset(&resp, 0, sizeof(resp));
            resp.status = 500;
            dh_send_response(c, &resp);
            return;
        }
        if (extra > 0U) memcpy(body, hdr + hdr_end, extra);
        size_t got = extra;
        while (got < body_len) {
            int64_t n = dh_recv_deadline(c, (uint8_t *)body + got,
                                         body_len - got, total_deadline, ctl);
            if (n == -2) {
                free(body);
                fci_dist_http_resp_t resp;
                memset(&resp, 0, sizeof(resp));
                resp.status = 408;
                dh_send_response(c, &resp);
                return;
            }
            if (n <= 0) {
                free(body);
                return;
            }
            got += (size_t)n;
        }
        body[body_len] = '\0';
    }

    fci_dist_http_req_t req;
    memset(&req, 0, sizeof(req));
    req.method        = head.method;
    req.path          = head.path;
    req.query         = head.query;
    req.body          = (body != NULL) ? body : "";
    req.body_len      = body_len;
    req.authorization = head.authorization;

    fci_dist_http_resp_t resp;
    memset(&resp, 0, sizeof(resp));
    fci_mutex_lock(srv->mu);
    srv->served++;
    fci_mutex_unlock(srv->mu);
    srv->handler(&req, &resp, srv->user);
    dh_send_response(c, &resp);
    free(resp.body);
    free(body);
}

static void dh_worker_main(void *arg) {
    dh_server_t *srv = (dh_server_t *)arg;
    for (;;) {
        fci_mutex_lock(srv->mu);
        while (!srv->stopping && srv->qcount == 0U) {
            fci_cond_wait(srv->cv, srv->mu);
        }
        if (srv->qcount == 0U) {
            fci_mutex_unlock(srv->mu);
            break;
        }
        dh_sock_t c = srv->queue[srv->qhead];
        srv->qhead = (srv->qhead + 1U) % DH_QUEUE_CAP;
        srv->qcount--;
        fci_mutex_unlock(srv->mu);

        dh_handle_connection(srv, c);
        dh_sock_close(c);
    }
}

static bool dh_queue_push(dh_server_t *srv, dh_sock_t c) {
    bool ok = false;
    fci_mutex_lock(srv->mu);
    if (srv->qcount < DH_QUEUE_CAP && !srv->stopping) {
        srv->queue[srv->qtail] = c;
        srv->qtail = (srv->qtail + 1U) % DH_QUEUE_CAP;
        srv->qcount++;
        fci_cond_signal(srv->cv);
        ok = true;
    }
    fci_mutex_unlock(srv->mu);
    return ok;
}

static void dh_server_destroy(dh_server_t *srv) {
    if (srv->mu != NULL) fci_mutex_destroy(srv->mu);
    if (srv->cv != NULL) fci_cond_destroy(srv->cv);
}

fci_status_t fci_dist_http_serve(const fci_dist_http_opts_t *opts,
                                 fci_dist_http_handler_fn handler, void *user,
                                 fci_err_t *err) {
    if (handler == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist http: handler required");
    }
    fci_dist_http_opts_t def;
    memset(&def, 0, sizeof(def));
    if (opts == NULL) opts = &def;

    const char *host = (opts->bind_host != NULL && opts->bind_host[0] != '\0')
                           ? opts->bind_host
                           : "127.0.0.1";
    size_t max_body = (opts->max_body_bytes == 0U)
                          ? (size_t)FCI_DIST_HTTP_BODY_CAP
                          : opts->max_body_bytes;
    if (max_body > (size_t)FCI_DIST_HTTP_BODY_CAP) {
        max_body = (size_t)FCI_DIST_HTTP_BODY_CAP;
    }
    uint32_t workers = (opts->workers == 0U) ? DH_DEFAULT_WORKERS : opts->workers;
    if (workers > DH_MAX_WORKERS) workers = DH_MAX_WORKERS;

    dh_net_init();
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags    = AI_PASSIVE;

    char port_str[16];
    (void)snprintf(port_str, sizeof(port_str), "%u", (unsigned)opts->port);

    struct addrinfo *res = NULL;
    if (getaddrinfo(host, port_str, &hints, &res) != 0 || res == NULL) {
        return fci_err_set(err, FCI_ERR_IO, "dist http: cannot resolve bind host");
    }

    dh_sock_t listen_sock = DH_INVALID_SOCK;
    for (struct addrinfo *ai = res; ai != NULL; ai = ai->ai_next) {
        dh_sock_t cand = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (cand == DH_INVALID_SOCK) continue;
#if !defined(FCI_OS_WINDOWS)
        int reuse = 1;
        (void)setsockopt(cand, SOL_SOCKET, SO_REUSEADDR, &reuse,
                         (socklen_t)sizeof(reuse));
#endif
        if (bind(cand, ai->ai_addr, DH_SOCKLEN_CAST(ai->ai_addrlen)) == 0 &&
            listen(cand, 128) == 0) {
            listen_sock = cand;
            break;
        }
        dh_sock_close(cand);
    }
    freeaddrinfo(res);
    if (listen_sock == DH_INVALID_SOCK) {
        return fci_err_set(err, FCI_ERR_IO, "dist http: cannot bind/listen");
    }

    uint16_t bound_port = opts->port;
    if (bound_port == 0U) {
        struct sockaddr_storage ss;
        memset(&ss, 0, sizeof(ss));
        socklen_t slen = (socklen_t)sizeof(ss);
        if (getsockname(listen_sock, (struct sockaddr *)&ss, &slen) == 0) {
            if (ss.ss_family == AF_INET) {
                const struct sockaddr_in *in = (const struct sockaddr_in *)&ss;
                bound_port = (uint16_t)ntohs(in->sin_port);
            } else if (ss.ss_family == AF_INET6) {
                const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *)&ss;
                bound_port = (uint16_t)ntohs(in6->sin6_port);
            }
        }
    }
    dh_server_t srv;
    memset(&srv, 0, sizeof(srv));
    srv.opts     = opts;
    srv.handler  = handler;
    srv.user     = user;
    srv.max_body = max_body;
    srv.mu       = fci_mutex_create();
    srv.cv       = fci_cond_create();
    if (srv.mu == NULL || srv.cv == NULL) {
        dh_sock_close(listen_sock);
        dh_server_destroy(&srv);
        return fci_err_set(err, FCI_ERR_NOMEM, "dist http: OOM server state");
    }

    fci_thread_t *threads[DH_MAX_WORKERS];
    memset(threads, 0, sizeof(threads));
    uint32_t started = 0U;
    for (uint32_t i = 0U; i < workers; ++i) {
        threads[i] = fci_thread_create(dh_worker_main, &srv);
        if (threads[i] == NULL) break;
        started++;
    }
    if (started == 0U) {
        dh_sock_close(listen_sock);
        dh_server_destroy(&srv);
        return fci_err_set(err, FCI_ERR_SPAWN, "dist http: cannot start workers");
    }

    dh_ctl_set_ready(opts->ctl, bound_port);
    if (!opts->quiet) {
        (void)fprintf(stderr, "FastCi dist scheduler listening on %s:%u\n",
                      host, (unsigned)bound_port);
    }

    for (;;) {
        if (fci_dist_http_ctl_stopping(opts->ctl)) break;
        fci_mutex_lock(srv.mu);
        bool stop = srv.stopping ||
                    (opts->max_requests > 0U && srv.served >= opts->max_requests);
        fci_mutex_unlock(srv.mu);
        if (stop) break;

#if defined(FCI_OS_WINDOWS)
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(listen_sock, &rfds);
        struct timeval tv;
        tv.tv_sec  = 0;
        tv.tv_usec = 100000;
        int sr = select(0, &rfds, NULL, NULL, &tv);
#else
        struct pollfd pfd;
        pfd.fd      = listen_sock;
        pfd.events  = POLLIN;
        pfd.revents = 0;
        int sr = poll(&pfd, 1, 100);
#endif
        if (sr < 0) {
#if !defined(FCI_OS_WINDOWS)
            if (errno == EINTR) continue;
#endif
            break;
        }
        if (sr == 0) continue;

        dh_sock_t c = accept(listen_sock, NULL, NULL);
        if (c == DH_INVALID_SOCK) continue;
        dh_sock_set_timeouts(c, DH_CONN_TIMEOUT_MS);
        dh_sock_set_nodelay(c);
        if (!dh_queue_push(&srv, c)) {
            dh_sock_close(c);
        }
    }

    dh_server_stop(&srv);
    for (uint32_t i = 0U; i < started; ++i) {
        fci_thread_join(threads[i]);
    }
    fci_mutex_lock(srv.mu);
    while (srv.qcount > 0U) {
        dh_sock_t c = srv.queue[srv.qhead];
        srv.qhead = (srv.qhead + 1U) % DH_QUEUE_CAP;
        srv.qcount--;
        dh_sock_close(c);
    }
    fci_mutex_unlock(srv.mu);

    dh_sock_close(listen_sock);
    dh_server_destroy(&srv);
    return FCI_OK;
}

/* ============================================================================
 * Client
 * ============================================================================ */

static bool dh_port_ok(const char *s, char out[16]) {
    if (s == NULL || s[0] == '\0') return false;
    uint32_t v = 0U;
    for (const char *p = s; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') return false;
        v = v * 10U + (uint32_t)(*p - '0');
        if (v > 65535U) return false;
    }
    if (v == 0U) return false;
    int n = snprintf(out, 16U, "%u", (unsigned)v);
    return n > 0 && n < 16;
}

fci_status_t fci_dist_http_client_init(fci_dist_http_client_t *client,
                                       const char *url, const char *token,
                                       uint32_t timeout_ms, fci_err_t *err) {
    if (client == NULL || url == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist http: invalid client");
    }
    memset(client, 0, sizeof(*client));
    // lgtm[cpp/user-controlled-bypass] -- transport choice, not authentication
    if (strncmp(url, "http://", 7U) != 0) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist http: only http:// is supported");
    }
    const char *rest = url + 7U;
    if (rest[0] == '\0' || strchr(rest, '/') != NULL || strchr(rest, '?') != NULL ||
        strchr(rest, '#') != NULL || strchr(rest, '@') != NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist http: URL must be http://host[:port]");
    }

    char host[256];
    memset(host, 0, sizeof(host));
    bool is_ipv6 = (rest[0] == '[');
    if (is_ipv6) {
        const char *close = strchr(rest, ']');
        if (close == NULL) {
            return fci_err_set(err, FCI_ERR_INVAL, "dist http: bad IPv6 host");
        }
        size_t n = (size_t)(close - rest - 1);
        if (n == 0U || n >= sizeof(host)) {
            return fci_err_set(err, FCI_ERR_INVAL, "dist http: bad IPv6 host");
        }
        memcpy(host, rest + 1, n);
        host[n] = '\0';
        if (close[1] == ':') {
            if (!dh_port_ok(close + 2, client->port)) {
                return fci_err_set(err, FCI_ERR_INVAL, "dist http: bad port");
            }
        } else if (close[1] != '\0') {
            return fci_err_set(err, FCI_ERR_INVAL, "dist http: bad authority");
        }
    } else {
        const char *colon = strrchr(rest, ':');
        size_t n = (colon != NULL) ? (size_t)(colon - rest) : strlen(rest);
        if (n == 0U || n >= sizeof(host)) {
            return fci_err_set(err, FCI_ERR_INVAL, "dist http: bad host");
        }
        memcpy(host, rest, n);
        host[n] = '\0';
        if (colon != NULL && !dh_port_ok(colon + 1, client->port)) {
            return fci_err_set(err, FCI_ERR_INVAL, "dist http: bad port");
        }
    }
    for (const char *p = host; *p != '\0'; ++p) {
        unsigned char ch = (unsigned char)*p;
        if (is_ipv6) {
            if (!(isxdigit(ch) || ch == ':' || ch == '.')) {
                return fci_err_set(err, FCI_ERR_INVAL, "dist http: bad IPv6 host character");
            }
        } else {
            if (!(isalnum(ch) || ch == '.' || ch == '-' || ch == '_')) {
                return fci_err_set(err, FCI_ERR_INVAL, "dist http: bad host character");
            }
        }
    }
    if (client->port[0] == '\0') {
        (void)snprintf(client->port, sizeof(client->port), "80");
    }
    (void)snprintf(client->host, sizeof(client->host), "%s", host);
    if (token != NULL) {
        size_t tlen = strlen(token);
        if (tlen >= sizeof(client->token) ||
            tlen + 7U >= (size_t)FCI_DIST_HTTP_AUTH_CAP) {
            return fci_err_set(err, FCI_ERR_LIMIT, "dist http: token too long");
        }
        for (const char *p = token; *p != '\0'; ++p) {
            unsigned char ch = (unsigned char)*p;
            if (ch < 0x21U || ch > 0x7EU) {
                return fci_err_set(err, FCI_ERR_INVAL, "dist http: invalid token byte");
            }
        }
        (void)snprintf(client->token, sizeof(client->token), "%s", token);
    }
    client->timeout_ms = (timeout_ms == 0U) ? DH_DEFAULT_TIMEOUT : timeout_ms;
    return FCI_OK;
}

static bool dh_client_parse_head(const uint8_t *data, size_t len, int *status_out,
                                 int64_t *cl_out) {
    if (data == NULL || len < 16U || status_out == NULL || cl_out == NULL) return false;
    *cl_out = -1;
    size_t pos = 0U;
    while (pos + 1U < len && !(data[pos] == '\r' && data[pos + 1U] == '\n')) {
        uint8_t ch = data[pos];
        if (ch < 0x20U || ch > 0x7EU) return false;
        pos++;
    }
    if (pos + 1U >= len || pos < 12U) return false;
    if (memcmp(data, "HTTP/1.1 ", 9U) != 0 && memcmp(data, "HTTP/1.0 ", 9U) != 0) {
        return false;
    }
    if (pos > 12U && data[12] != (uint8_t)' ') return false;
    if (data[9] < (uint8_t)'1' || data[9] > (uint8_t)'5') return false;
    int status = 0;
    for (size_t i = 9U; i < 12U; ++i) {
        if (data[i] < (uint8_t)'0' || data[i] > (uint8_t)'9') return false;
        status = status * 10 + (int)(data[i] - (uint8_t)'0');
    }
    if (status < 100 || status > 599) return false;
    pos += 2U;

    bool     have_cl      = false;
    uint32_t header_count = 0U;
    while (pos < len) {
        size_t start = pos;
        while (pos + 1U < len && !(data[pos] == '\r' && data[pos + 1U] == '\n')) {
            uint8_t ch = data[pos];
            if (ch == 0x00U || ch == '\r' || ch == '\n') return false;
            pos++;
        }
        if (pos + 1U >= len) return false;
        size_t hlen = pos - start;
        pos += 2U;
        if (hlen == 0U) {
            if (pos != len) return false;
            break;
        }
        if (++header_count > DH_MAX_HEADERS) return false;
        if (data[start] == (uint8_t)' ' || data[start] == (uint8_t)'\t') {
            return false;
        }
        size_t colon = start;
        while (colon < start + hlen && data[colon] != (uint8_t)':') colon++;
        if (colon == start || colon >= start + hlen) return false;
        for (size_t k = start; k < colon; ++k) {
            if (!dh_is_tchar(data[k])) return false;
        }
        size_t vstart = colon + 1U;
        size_t vend   = start + hlen;
        while (vstart < vend &&
               (data[vstart] == (uint8_t)' ' || data[vstart] == (uint8_t)'\t')) {
            vstart++;
        }
        while (vend > vstart &&
               (data[vend - 1U] == (uint8_t)' ' || data[vend - 1U] == (uint8_t)'\t')) {
            vend--;
        }
        for (size_t k = vstart; k < vend; ++k) {
            uint8_t ch = data[k];
            if ((ch < 0x20U && ch != (uint8_t)'\t') || ch == 0x7FU) return false;
        }
        if (dh_name_ieq(data + start, colon - start, "content-length")) {
            uint64_t cl = 0U;
            if (have_cl || !dh_parse_u64(data + vstart, vend - vstart, &cl)) return false;
            have_cl = true;
            *cl_out = (int64_t)cl;
        } else if (dh_name_ieq(data + start, colon - start, "transfer-encoding")) {
            return false;
        }
    }
    if (pos != len) return false;
    *status_out = status;
    return true;
}

fci_status_t fci_dist_http_client_call(const fci_dist_http_client_t *client,
                                       const char *method, const char *path,
                                       const char *body, size_t body_len,
                                       int *status_out, char **body_out,
                                       size_t *body_len_out, fci_err_t *err) {
    if (status_out != NULL) *status_out = 0;
    if (body_out != NULL) *body_out = NULL;
    if (body_len_out != NULL) *body_len_out = 0U;
    if (client == NULL || method == NULL || path == NULL ||
        status_out == NULL || body_out == NULL || body_len_out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "dist http: invalid request");
    }
    size_t mlen = strlen(method);
    size_t plen = strlen(path);
    if (mlen == 0U || mlen >= 16U || plen == 0U || plen >= 512U ||
        path[0] != '/') {
        return fci_err_set(err, FCI_ERR_INVAL, "dist http: invalid method/path");
    }
    for (size_t i = 0U; i < mlen; ++i) {
        if (method[i] < 'A' || method[i] > 'Z') {
            return fci_err_set(err, FCI_ERR_INVAL, "dist http: invalid method byte");
        }
    }
    for (size_t i = 0U; i < plen; ++i) {
        unsigned char ch = (unsigned char)path[i];
        if (ch <= 0x20U || ch >= 0x7FU) {
            return fci_err_set(err, FCI_ERR_INVAL, "dist http: invalid path byte");
        }
    }
    if (body_len > (size_t)FCI_DIST_HTTP_BODY_CAP ||
        (body_len > 0U && body == NULL)) {
        return fci_err_set(err, FCI_ERR_LIMIT, "dist http: body too large");
    }

    uint64_t began_ns    = fci_now_ns();
    uint64_t deadline_ns = (uint64_t)client->timeout_ms * 1000000ULL;

    dh_sock_t s = dh_connect_host(client->host, client->port, client->timeout_ms);
    if (s == DH_INVALID_SOCK) {
        return fci_err_set(err, FCI_ERR_IO, "dist http: connect failed");
    }

    char host_hdr[300];
    if (strchr(client->host, ':') != NULL) {
        (void)snprintf(host_hdr, sizeof(host_hdr), "[%s]", client->host);
    } else {
        (void)snprintf(host_hdr, sizeof(host_hdr), "%s", client->host);
    }

    bool send_cl = (body_len > 0U || strcmp(method, "POST") == 0 ||
                    strcmp(method, "PUT") == 0 || strcmp(method, "PATCH") == 0);
    char cl_hdr[64];
    if (send_cl) {
        (void)snprintf(cl_hdr, sizeof(cl_hdr), "Content-Length: %zu\r\n", body_len);
    } else {
        cl_hdr[0] = '\0';
    }

    char hdrs[1536];
    int  n = snprintf(hdrs, sizeof(hdrs),
                      "%s %s HTTP/1.1\r\n"
                      "Host: %s:%s\r\n"
                      "%s%s%s"
                      "%s"
                      "Connection: close\r\n\r\n",
                      method, path, host_hdr, client->port,
                      (client->token[0] != '\0') ? "Authorization: Bearer " : "",
                      (client->token[0] != '\0') ? client->token : "",
                      (client->token[0] != '\0') ? "\r\n" : "",
                      cl_hdr);
    if (n <= 0 || (size_t)n >= sizeof(hdrs)) {
        dh_sock_close(s);
        return fci_err_set(err, FCI_ERR_INVAL, "dist http: request header too long");
    }
    if (!dh_send_all(s, (const uint8_t *)hdrs, (size_t)n) ||
        (body_len > 0U && !dh_send_all(s, (const uint8_t *)body, body_len))) {
        dh_sock_close(s);
        return fci_err_set(err, FCI_ERR_IO, "dist http: send failed");
    }

    uint8_t hdr[FCI_DIST_HTTP_HEAD_CAP];
    size_t  hlen    = 0U;
    size_t  hdr_end = 0U;
    while (hdr_end == 0U && hlen < sizeof(hdr)) {
        if (fci_now_ns() - began_ns > deadline_ns) {
            dh_sock_close(s);
            return fci_err_set(err, FCI_ERR_TIMEOUT, "dist http: response timeout");
        }
        int64_t rn = dh_recv_some(s, hdr + hlen, sizeof(hdr) - hlen);
        if (rn <= 0) break;
        hlen += (size_t)rn;
        for (size_t i = 0U; i + 4U <= hlen; ++i) {
            if (hdr[i] == '\r' && hdr[i + 1U] == '\n' &&
                hdr[i + 2U] == '\r' && hdr[i + 3U] == '\n') {
                hdr_end = i + 4U;
                break;
            }
        }
    }
    if (hdr_end == 0U) {
        dh_sock_close(s);
        return fci_err_set(err, FCI_ERR_IO, "dist http: incomplete response header");
    }
    int     status = 0;
    int64_t cl     = -1;
    if (!dh_client_parse_head(hdr, hdr_end, &status, &cl)) {
        dh_sock_close(s);
        return fci_err_set(err, FCI_ERR_IO, "dist http: malformed response header");
    }
    if (cl > (int64_t)FCI_DIST_HTTP_RESP_CAP) {
        dh_sock_close(s);
        return fci_err_set(err, FCI_ERR_LIMIT, "dist http: response too large");
    }
    size_t extra = hlen - hdr_end;
    if (cl >= 0 && (uint64_t)extra > (uint64_t)cl) {
        dh_sock_close(s);
        return fci_err_set(err, FCI_ERR_IO, "dist http: response smuggling");
    }
    if (status == 204 || status == 304) {
        dh_sock_close(s);
        if (cl > 0 || extra > 0U) {
            return fci_err_set(err, FCI_ERR_IO, "dist http: unexpected body on 204/304");
        }
        *status_out = status;
        return FCI_OK;
    }

    char  *out_body = NULL;
    size_t out_len  = 0U;
    if (cl >= 0) {
        out_len = (size_t)cl;
        out_body = (char *)malloc(out_len + 1U);
        if (out_body == NULL) {
            dh_sock_close(s);
            return fci_err_set(err, FCI_ERR_NOMEM, "dist http: OOM response");
        }
        if (extra > 0U) memcpy(out_body, hdr + hdr_end, extra);
        size_t got = extra;
        while (got < out_len) {
            if (fci_now_ns() - began_ns > deadline_ns) {
                free(out_body);
                dh_sock_close(s);
                return fci_err_set(err, FCI_ERR_TIMEOUT, "dist http: response timeout");
            }
            int64_t rn = dh_recv_some(s, (uint8_t *)out_body + got, out_len - got);
            if (rn <= 0) {
                free(out_body);
                dh_sock_close(s);
                return fci_err_set(err, FCI_ERR_IO, "dist http: truncated response");
            }
            got += (size_t)rn;
        }
        out_body[out_len] = '\0';
    } else {
        if (extra > (size_t)FCI_DIST_HTTP_RESP_CAP) {
            dh_sock_close(s);
            return fci_err_set(err, FCI_ERR_LIMIT, "dist http: response too large");
        }
        size_t cap = (extra > 4096U) ? extra : 4096U;
        out_body = (char *)malloc(cap + 1U);
        if (out_body == NULL) {
            dh_sock_close(s);
            return fci_err_set(err, FCI_ERR_NOMEM, "dist http: OOM response");
        }
        if (extra > 0U) {
            memcpy(out_body, hdr + hdr_end, extra);
            out_len = extra;
        }
        for (;;) {
            if (fci_now_ns() - began_ns > deadline_ns) {
                free(out_body);
                dh_sock_close(s);
                return fci_err_set(err, FCI_ERR_TIMEOUT, "dist http: response timeout");
            }
            if (out_len == cap) {
                if (cap >= (size_t)FCI_DIST_HTTP_RESP_CAP) {
                    free(out_body);
                    dh_sock_close(s);
                    return fci_err_set(err, FCI_ERR_LIMIT, "dist http: response too large");
                }
                size_t ncap = cap * 2U;
                if (ncap > (size_t)FCI_DIST_HTTP_RESP_CAP) ncap = (size_t)FCI_DIST_HTTP_RESP_CAP;
                char *nb = (char *)realloc(out_body, ncap + 1U);
                if (nb == NULL) {
                    free(out_body);
                    dh_sock_close(s);
                    return fci_err_set(err, FCI_ERR_NOMEM, "dist http: OOM response");
                }
                out_body = nb;
                cap      = ncap;
            }
            int64_t rn = dh_recv_some(s, (uint8_t *)out_body + out_len, cap - out_len);
            if (rn < 0) {
                free(out_body);
                dh_sock_close(s);
                return fci_err_set(err, FCI_ERR_IO, "dist http: response read failed");
            }
            if (rn == 0) break;
            out_len += (size_t)rn;
        }
        out_body[out_len] = '\0';
    }

    dh_sock_close(s);
    *status_out  = status;
    *body_out    = out_body;
    *body_len_out = out_len;
    return FCI_OK;
}
