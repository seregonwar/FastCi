/* FastCi - Pluggable Remote CAS backend adapters (Redis RESP2, S3-compatible gateway).
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#if !defined(_WIN32) && !defined(_WIN64)
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#endif

#include "fastci/remote_backend.h"
#include "fastci/hash.h"
#include "fastci/net.h"
#include "fastci/os.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    RB_DEFAULT_TO_MS   = 10000U,
    RB_MAX_BODY_BYTES  = 256U * 1024U * 1024U,
    RB_IO_CHUNK        = 65536U,
    RB_HDR_BUF_MAX     = 16384U,
    RB_MAX_KEY         = 2048U,
    RB_TOKEN_MAX       = 512U,
    RB_CONFIG_MAX      = 1536U
};

struct fci_remote_backend {
    const fci_remote_backend_ops_t *ops;
    uint32_t                        timeout_ms;
    bool                            read_only;
    char                            bearer_token[RB_TOKEN_MAX];
};

/* ============================================================================
 * Shared Helpers
 * ============================================================================ */

static void rb_wipe(void *p, size_t n) {
    if (p == NULL) return;
    volatile unsigned char *v = (volatile unsigned char *)p;
    while (n-- > 0U) *v++ = 0U;
}

static uint32_t rb_io_budget_ms(uint32_t base_ms, uint64_t bytes) {
    if (base_ms == 0U) base_ms = RB_DEFAULT_TO_MS;
    uint64_t extra_ms = (bytes / (4ULL * 1024ULL * 1024ULL)) * 1000ULL;
    if (extra_ms > 60000ULL) extra_ms = 60000ULL;
    uint64_t total = (uint64_t)base_ms + extra_ms;
    if (total > (uint64_t)UINT32_MAX) total = (uint64_t)UINT32_MAX;
    return (uint32_t)total;
}

static uint64_t rb_obj_max_bytes(const fci_remote_object_t *obj) {
    if (obj == NULL || obj->max_bytes == 0ULL || obj->max_bytes > (uint64_t)RB_MAX_BODY_BYTES) {
        return (uint64_t)RB_MAX_BODY_BYTES;
    }
    return obj->max_bytes;
}

static bool rb_ascii_alnum(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static bool rb_ascii_ieq_n(const char *a, const char *b, size_t n) {
    for (size_t i = 0U; i < n; ++i) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

static fci_status_t rb_base_init(fci_remote_backend_t *b, const fci_remote_backend_ops_t *ops,
                                 const fci_remote_backend_opts_t *opts, fci_err_t *err) {
    memset(b, 0, sizeof(*b));
    b->ops        = ops;
    b->timeout_ms = (opts != NULL && opts->timeout_ms > 0U) ? opts->timeout_ms : RB_DEFAULT_TO_MS;
    b->read_only  = (opts != NULL) ? opts->read_only : false;

    const char *tok = (opts != NULL) ? opts->bearer_token : NULL;
    if (tok == NULL || tok[0] == '\0') tok = fci_getenv("FASTCI_REMOTE_TOKEN");
    if (tok != NULL && tok[0] != '\0') {
        size_t len = strlen(tok);
        if (len >= sizeof(b->bearer_token)) {
            return fci_err_set(err, FCI_ERR_LIMIT, "remote backend bearer token too long");
        }
        for (size_t i = 0U; i < len; ++i) {
            unsigned char ch = (unsigned char)tok[i];
            if (ch < 0x20U || ch == 0x7FU) {
                return fci_err_set(err, FCI_ERR_INVAL,
                                   "remote backend bearer token contains control character");
            }
        }
        memcpy(b->bearer_token, tok, len + 1U);
    }
    return FCI_OK;
}

static bool rb_valid_object_key(const fci_remote_object_t *obj) {
    if (obj == NULL || obj->kind == NULL || obj->hex == NULL) return false;
    if (strcmp(obj->kind, "ac") != 0 && strcmp(obj->kind, "cas") != 0 &&
        strcmp(obj->kind, "blobs") != 0) {
        return false;
    }
    return fci_is_hex64(obj->hex);
}

static bool rb_header_safe(const char *s) {
    if (s == NULL) return true;
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
        if (*p < 0x20U || *p == 0x7FU) return false;
    }
    return true;
}

static bool rb_validate_put_headers(const fci_remote_object_t *obj) {
    if (!rb_header_safe(obj->content_type) || !rb_header_safe(obj->blake3_hex) ||
        !rb_header_safe(obj->action_mac)) {
        return false;
    }
    if (obj->content_type != NULL && strlen(obj->content_type) > 128U) return false;
    if (obj->blake3_hex != NULL && obj->blake3_hex[0] != '\0' &&
        !fci_is_hex64(obj->blake3_hex)) {
        return false;
    }
    if (obj->action_mac != NULL && obj->action_mac[0] != '\0' &&
        !fci_is_hex64(obj->action_mac)) {
        return false;
    }
    return true;
}

static bool rb_valid_prefix(const char *p) {
    if (p == NULL || p[0] == '\0') return true;
    if (strlen(p) >= 512U) return false;
    const char *seg = p;
    for (const char *q = p;; ++q) {
        if (*q == '/' || *q == '\0') {
            size_t slen = (size_t)(q - seg);
            if (slen == 0U ||
                (slen == 1U && seg[0] == '.') ||
                (slen == 2U && seg[0] == '.' && seg[1] == '.')) {
                return false;
            }
            if (*q == '\0') break;
            seg = q + 1;
        } else {
            unsigned char ch = (unsigned char)*q;
            if (!(rb_ascii_alnum(ch) || ch == '.' || ch == '_' || ch == '-')) return false;
            if (ch == '.' && q[1] == '.') return false;
        }
    }
    return true;
}

static bool rb_copy_prefix(const char *raw, size_t len, char *out, size_t cap) {
    while (len > 0U && raw[len - 1U] == '/') len--;
    if (len >= cap) return false;
    if (len == 0U) {
        out[0] = '\0';
        return true;
    }
    memcpy(out, raw, len);
    out[len] = '\0';
    return rb_valid_prefix(out);
}

static int rb_hex_digit(char c) {
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    return -1;
}

static bool rb_pct_decode(const char *in, size_t in_len, char *out, size_t cap,
                          size_t *out_len) {
    if (cap == 0U) return false;
    size_t o = 0U;
    for (size_t i = 0U; i < in_len; ++i) {
        unsigned char ch = (unsigned char)in[i];
        if (ch == '%') {
            if (i + 2U >= in_len) return false;
            int hi = rb_hex_digit(in[i + 1U]);
            int lo = rb_hex_digit(in[i + 2U]);
            if (hi < 0 || lo < 0) return false;
            ch = (unsigned char)((hi << 4) | lo);
            i += 2U;
        }
        if (ch < 0x20U || ch == 0x7FU) return false;
        if (o + 1U >= cap) return false;
        out[o++] = (char)ch;
    }
    out[o] = '\0';
    if (out_len != NULL) *out_len = o;
    return true;
}

static fci_status_t rb_parse_hostport(const char *spec, unsigned default_port,
                                      char host_out[256], char port_out[16],
                                      fci_err_t *err) {
    if (spec == NULL || spec[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "remote backend URL has empty host");
    }
    const char *hstart = spec;
    size_t      hlen   = 0U;
    const char *port_start = NULL;
    size_t      port_len = 0U;

    if (spec[0] == '[') {
        const char *close = strchr(spec + 1, ']');
        if (close == NULL) {
            return fci_err_set(err, FCI_ERR_INVAL, "invalid bracketed IPv6 host in URL");
        }
        hstart = spec + 1;
        hlen   = (size_t)(close - hstart);
        if (close[1] == '\0') {
            port_start = NULL;
        } else if (close[1] == ':') {
            port_start = close + 2;
            port_len   = strlen(port_start);
        } else {
            return fci_err_set(err, FCI_ERR_INVAL, "invalid characters after IPv6 host in URL");
        }
    } else {
        const char *colon = strchr(spec, ':');
        if (colon != NULL) {
            if (strchr(colon + 1, ':') != NULL) {
                return fci_err_set(err, FCI_ERR_INVAL,
                                   "IPv6 address in URL must be enclosed in brackets");
            }
            hstart     = spec;
            hlen       = (size_t)(colon - spec);
            port_start = colon + 1;
            port_len   = strlen(port_start);
        } else {
            hlen = strlen(spec);
        }
    }

    if (hlen == 0U || hlen >= 256U) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid host length in remote backend URL");
    }
    for (size_t i = 0U; i < hlen; ++i) {
        unsigned char ch = (unsigned char)hstart[i];
        if (ch <= 0x20U || ch == 0x7FU || ch == '/' || ch == '?' || ch == '#' || ch == '@') {
            return fci_err_set(err, FCI_ERR_INVAL, "invalid character in remote backend host");
        }
    }
    uint32_t port_val = default_port;
    if (port_start != NULL) {
        if (port_len == 0U || port_len >= 16U) {
            return fci_err_set(err, FCI_ERR_INVAL, "invalid port in remote backend URL");
        }
        port_val = 0U;
        for (size_t i = 0U; i < port_len; ++i) {
            unsigned char ch = (unsigned char)port_start[i];
            if (ch < '0' || ch > '9') {
                return fci_err_set(err, FCI_ERR_INVAL, "non-numeric port in remote backend URL");
            }
            port_val = port_val * 10U + (uint32_t)(ch - '0');
            if (port_val > 65535U) {
                return fci_err_set(err, FCI_ERR_INVAL, "port out of range in remote backend URL");
            }
        }
        if (port_val == 0U) {
            return fci_err_set(err, FCI_ERR_INVAL, "port 0 invalid in remote backend URL");
        }
    }

    memcpy(host_out, hstart, hlen);
    host_out[hlen] = '\0';
    (void)snprintf(port_out, 16U, "%u", (unsigned)port_val);
    return FCI_OK;
}

#if defined(FCI_OS_WINDOWS)
static volatile LONG64 g_rb_seq = 0;
static uint64_t rb_next_seq(void) {
    return (uint64_t)InterlockedIncrement64(&g_rb_seq);
}
static unsigned long rb_pid(void) {
    return (unsigned long)GetCurrentProcessId();
}
#else
static uint64_t g_rb_seq = 0;
static uint64_t rb_next_seq(void) {
    return __atomic_add_fetch(&g_rb_seq, 1ULL, __ATOMIC_RELAXED);
}
static unsigned long rb_pid(void) {
    return (unsigned long)getpid();
}
#endif

/* ============================================================================
 * Redis RESP2 Adapter
 * ============================================================================ */

typedef struct {
    fci_remote_backend_t base;
    char                 host[256];
    char                 port[16];
    char                 prefix[512];
    char                 user[256];
    size_t               user_len;
    uint8_t              pass[512];
    size_t               pass_len;
    bool                 has_user;
    bool                 has_pass;
} redis_backend_t;

typedef struct {
    fci_remote_backend_t base;
    char                 bucket[256];
    char                 prefix[512];
    char                 region[64];
    bool                 endpoint_https;
    char                 host[256];
    char                 port[16];
} s3_backend_t;

typedef enum {
    RESP_OK = 0,
    RESP_TIMEOUT,
    RESP_IO,
    RESP_PROTO,
    RESP_OVERSIZE,
    RESP_SERVER_ERR
} rb_resp_err_t;

typedef struct {
    fci_sock_t sock;
    uint8_t    buf[4096];
    size_t     pos;
    size_t     len;
    uint64_t   deadline_ns;
    char       err_line[160];
} rb_resp_conn_t;

typedef struct {
    int      status;
    int64_t  content_length;
    char     blake3_hex[65];
    char     action_mac[65];
} rb_http_resp_t;

typedef struct {
    uint8_t       buf[RB_HDR_BUF_MAX];
    size_t        len;
    size_t        hdr_end;
    rb_http_resp_t resp;
} rb_http_head_t;

static fci_status_t rb_redis_open(fci_remote_backend_t **out, const char *url,
                                  const fci_remote_backend_opts_t *opts, fci_err_t *err);
static void rb_redis_close(fci_remote_backend_t *b);
static bool rb_redis_get(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                         fci_remote_object_result_t *res, bool *was_error);
static bool rb_redis_put(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                         uint64_t *bytes_out);
static fci_status_t rb_redis_exists(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                                    bool *exists_out);
static fci_status_t rb_redis_remove(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                                    bool *removed_out);
static fci_status_t rb_redis_ping(fci_remote_backend_t *b, uint64_t *rtt_ns_out,
                                  char *detail, size_t detail_cap);

static const fci_remote_backend_ops_t k_redis_ops = {
    "redis", "redis://", FCI_REMOTE_REDIS,
    rb_redis_open, rb_redis_close, rb_redis_get, rb_redis_put,
    rb_redis_exists, rb_redis_remove, rb_redis_ping
};

static fci_status_t rb_s3_open(fci_remote_backend_t **out, const char *url,
                               const fci_remote_backend_opts_t *opts, fci_err_t *err);
static void rb_s3_close(fci_remote_backend_t *b);
static bool rb_s3_get(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                      fci_remote_object_result_t *res, bool *was_error);
static bool rb_s3_put(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                      uint64_t *bytes_out);
static fci_status_t rb_s3_exists(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                                 bool *exists_out);
static fci_status_t rb_s3_remove(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                                 bool *removed_out);
static fci_status_t rb_s3_ping(fci_remote_backend_t *b, uint64_t *rtt_ns_out,
                               char *detail, size_t detail_cap);

static const fci_remote_backend_ops_t k_s3_ops = {
    "s3", "s3://", FCI_REMOTE_S3,
    rb_s3_open, rb_s3_close, rb_s3_get, rb_s3_put,
    rb_s3_exists, rb_s3_remove, rb_s3_ping
};

static void rb_resp_set_err(rb_resp_conn_t *c, const char *line, size_t len) {
    size_t copy = (len < sizeof(c->err_line) - 1U) ? len : (sizeof(c->err_line) - 1U);
    memcpy(c->err_line, line, copy);
    c->err_line[copy] = '\0';
}

static rb_resp_err_t rb_resp_fill(rb_resp_conn_t *c) {
    if (c->pos < c->len) return RESP_OK;
    c->pos = 0U;
    c->len = 0U;
    int64_t n = 0;
    fci_net_io_result_t rr = fci_sock_recv_some_deadline(c->sock, c->buf, sizeof(c->buf),
                                                         c->deadline_ns, &n);
    if (rr == FCI_NET_IO_TIMEOUT) return RESP_TIMEOUT;
    if (rr != FCI_NET_IO_OK) return RESP_IO;
    if (n <= 0) return RESP_IO;
    c->len = (size_t)n;
    return RESP_OK;
}

static rb_resp_err_t rb_resp_read_line(rb_resp_conn_t *c, char *line, size_t cap,
                                       size_t *len_out) {
    if (cap < 2U) return RESP_PROTO;
    size_t n = 0U;
    for (;;) {
        if (c->pos == c->len) {
            rb_resp_err_t fe = rb_resp_fill(c);
            if (fe != RESP_OK) return fe;
        }
        uint8_t ch = c->buf[c->pos++];
        if (ch == '\n') {
            if (n == 0U || line[n - 1U] != '\r') return RESP_PROTO;
            n--;
            line[n] = '\0';
            if (len_out != NULL) *len_out = n;
            if (n > 0U && line[0] == '-') rb_resp_set_err(c, line + 1U, n - 1U);
            return RESP_OK;
        }
        if (n + 1U >= cap) return RESP_OVERSIZE;
        line[n++] = (char)ch;
    }
}

static rb_resp_err_t rb_resp_read_reply_line(rb_resp_conn_t *c, char *line, size_t cap,
                                             size_t *len_out) {
    rb_resp_err_t e = rb_resp_read_line(c, line, cap, len_out);
    if (e != RESP_OK) return e;
    if (*len_out > 0U && line[0] == '-') return RESP_SERVER_ERR;
    return RESP_OK;
}

static rb_resp_err_t rb_resp_read_exact(rb_resp_conn_t *c, uint8_t *out, size_t n) {
    size_t got = 0U;
    while (got < n) {
        if (c->pos == c->len) {
            rb_resp_err_t fe = rb_resp_fill(c);
            if (fe != RESP_OK) return fe;
        }
        size_t avail = c->len - c->pos;
        size_t take  = n - got;
        if (take > avail) take = avail;
        memcpy(out + got, c->buf + c->pos, take);
        c->pos += take;
        got    += take;
    }
    return RESP_OK;
}

static rb_resp_err_t rb_resp_send_raw(rb_resp_conn_t *c, const void *data, size_t len) {
    if (len == 0U) return RESP_OK;
    fci_net_io_result_t rr = fci_sock_send_all_deadline(c->sock, (const uint8_t *)data, len,
                                                        c->deadline_ns);
    if (rr == FCI_NET_IO_TIMEOUT) return RESP_TIMEOUT;
    if (rr != FCI_NET_IO_OK) return RESP_IO;
    return RESP_OK;
}

static rb_resp_err_t rb_resp_send_array(rb_resp_conn_t *c, unsigned count) {
    char hdr[32];
    int  n = snprintf(hdr, sizeof(hdr), "*%u\r\n", count);
    if (n <= 0 || (size_t)n >= sizeof(hdr)) return RESP_PROTO;
    return rb_resp_send_raw(c, hdr, (size_t)n);
}

static rb_resp_err_t rb_resp_send_bulk(rb_resp_conn_t *c, const void *data, size_t len) {
    char hdr[48];
    int  n = snprintf(hdr, sizeof(hdr), "$%llu\r\n", (unsigned long long)len);
    if (n <= 0 || (size_t)n >= sizeof(hdr)) return RESP_PROTO;
    rb_resp_err_t e = rb_resp_send_raw(c, hdr, (size_t)n);
    if (e != RESP_OK) return e;
    e = rb_resp_send_raw(c, data, len);
    if (e != RESP_OK) return e;
    return rb_resp_send_raw(c, "\r\n", 2U);
}

static rb_resp_err_t rb_resp_auth(rb_resp_conn_t *c, const redis_backend_t *rb) {
    if (!rb->has_pass) return RESP_OK;
    char line[1024];
    size_t llen = 0U;
    rb_resp_err_t e;
    if (rb->has_user && rb->user_len > 0U) {
        e = rb_resp_send_array(c, 3U);
        if (e == RESP_OK) e = rb_resp_send_bulk(c, "AUTH", 4U);
        if (e == RESP_OK) e = rb_resp_send_bulk(c, rb->user, rb->user_len);
        if (e == RESP_OK) e = rb_resp_send_bulk(c, rb->pass, rb->pass_len);
    } else {
        e = rb_resp_send_array(c, 2U);
        if (e == RESP_OK) e = rb_resp_send_bulk(c, "AUTH", 4U);
        if (e == RESP_OK) e = rb_resp_send_bulk(c, rb->pass, rb->pass_len);
    }
    if (e != RESP_OK) return e;
    e = rb_resp_read_reply_line(c, line, sizeof(line), &llen);
    if (e != RESP_OK) return e;
    if (llen == 0U) return RESP_PROTO;
    if (line[0] == '+') return RESP_OK;
    return RESP_PROTO;
}

static bool rb_redis_key(const redis_backend_t *rb, const fci_remote_object_t *obj,
                         char out[RB_MAX_KEY], size_t *len_out) {
    if (!rb_valid_object_key(obj)) return false;
    int n;
    if (rb->prefix[0] != '\0') {
        n = snprintf(out, RB_MAX_KEY, "%s/%s/%s", rb->prefix, obj->kind, obj->hex);
    } else {
        n = snprintf(out, RB_MAX_KEY, "%s/%s", obj->kind, obj->hex);
    }
    if (n <= 0 || (size_t)n >= RB_MAX_KEY) return false;
    if (len_out != NULL) *len_out = (size_t)n;
    return true;
}

static fci_sock_t rb_redis_connect(const redis_backend_t *rb) {
    fci_net_init_once();
    fci_sock_t s = fci_sock_connect_host(rb->host, rb->port, rb->base.timeout_ms);
    if (s != FCI_INVALID_SOCK) fci_sock_set_nodelay(s);
    return s;
}

static fci_status_t rb_redis_fail(redis_backend_t *rb, fci_err_t *err,
                                  fci_status_t code, const char *msg) {
    if (rb != NULL) {
        rb_wipe(rb, sizeof(*rb));
        free(rb);
    }
    return fci_err_set(err, code, "%s", msg);
}

static fci_status_t rb_redis_open(fci_remote_backend_t **out, const char *url,
                                  const fci_remote_backend_opts_t *opts, fci_err_t *err) {
    if (out == NULL || url == NULL || strncmp(url, "redis://", 8U) != 0) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid redis:// backend URL");
    }
    *out = NULL;
    size_t ulen = strlen(url);
    if (ulen >= FCI_MAX_PATH) {
        return fci_err_set(err, FCI_ERR_LIMIT, "redis:// URL too long");
    }
    for (size_t i = 0U; i < ulen; ++i) {
        unsigned char ch = (unsigned char)url[i];
        if (ch < 0x20U || ch == 0x7FU) {
            return fci_err_set(err, FCI_ERR_INVAL, "redis:// URL contains control character");
        }
    }
    if (strchr(url, '?') != NULL || strchr(url, '#') != NULL) {
        return fci_err_set(err, FCI_ERR_UNSUP,
                           "redis:// URL query options and fragments are not supported");
    }

    redis_backend_t *rb = (redis_backend_t *)calloc(1U, sizeof(redis_backend_t));
    if (rb == NULL) return fci_err_set(err, FCI_ERR_NOMEM, "OOM creating Redis backend");

    const char *rest  = url + 8U;
    const char *slash = strchr(rest, '/');
    size_t      auth_len = (slash != NULL) ? (size_t)(slash - rest) : strlen(rest);
    if (auth_len == 0U || auth_len >= 512U) {
        return rb_redis_fail(rb, err, FCI_ERR_INVAL, "invalid redis:// authority");
    }
    char auth[512];
    memcpy(auth, rest, auth_len);
    auth[auth_len] = '\0';

    const char *hostspec = auth;
    char       *at = strrchr(auth, '@');
    if (at != NULL) {
        *at = '\0';
        const char *userinfo = auth;
        hostspec = at + 1;
        if (hostspec[0] == '\0') {
            return rb_redis_fail(rb, err, FCI_ERR_INVAL, "missing host in redis:// URL");
        }
        if (userinfo[0] == '\0') {
            return rb_redis_fail(rb, err, FCI_ERR_INVAL, "empty redis:// credentials");
        }
        const char *colon = strchr(userinfo, ':');
        if (colon != NULL) {
            size_t raw_ulen = (size_t)(colon - userinfo);
            const char *raw_pass = colon + 1;
            if (raw_ulen > 0U) {
                size_t dec_len = 0U;
                if (!rb_pct_decode(userinfo, raw_ulen, rb->user, sizeof(rb->user), &dec_len) ||
                    dec_len == 0U) {
                    return rb_redis_fail(rb, err, FCI_ERR_INVAL,
                                         "invalid redis:// username encoding");
                }
                rb->user_len = dec_len;
                rb->has_user = true;
            }
            if (raw_pass[0] == '\0') {
                return rb_redis_fail(rb, err, FCI_ERR_INVAL, "empty password in redis:// URL");
            }
            char   pbuf[512];
            size_t dec_len = 0U;
            if (!rb_pct_decode(raw_pass, strlen(raw_pass), pbuf, sizeof(pbuf), &dec_len) ||
                dec_len == 0U) {
                rb_wipe(pbuf, sizeof(pbuf));
                return rb_redis_fail(rb, err, FCI_ERR_INVAL,
                                     "invalid redis:// password encoding");
            }
            memcpy(rb->pass, pbuf, dec_len);
            rb_wipe(pbuf, sizeof(pbuf));
            rb->pass_len = dec_len;
            rb->has_pass = true;
        } else {
            char   pbuf[512];
            size_t dec_len = 0U;
            if (!rb_pct_decode(userinfo, strlen(userinfo), pbuf, sizeof(pbuf), &dec_len) ||
                dec_len == 0U) {
                rb_wipe(pbuf, sizeof(pbuf));
                return rb_redis_fail(rb, err, FCI_ERR_INVAL,
                                     "invalid redis:// password encoding");
            }
            memcpy(rb->pass, pbuf, dec_len);
            rb_wipe(pbuf, sizeof(pbuf));
            rb->pass_len = dec_len;
            rb->has_pass = true;
        }
    }

    fci_status_t hst = rb_parse_hostport(hostspec, 6379U, rb->host, rb->port, err);
    if (hst != FCI_OK) {
        rb_wipe(rb, sizeof(*rb));
        free(rb);
        return hst;
    }

    if (slash != NULL) {
        if (!rb_copy_prefix(slash + 1, strlen(slash + 1), rb->prefix, sizeof(rb->prefix))) {
            return rb_redis_fail(rb, err, FCI_ERR_INVAL, "invalid redis:// key prefix");
        }
    }

    if (!rb->has_pass) {
        const char *ep = fci_getenv("FASTCI_REDIS_PASSWORD");
        if (ep != NULL && ep[0] != '\0') {
            size_t plen = strlen(ep);
            if (plen >= sizeof(rb->pass)) {
                return rb_redis_fail(rb, err, FCI_ERR_LIMIT, "FASTCI_REDIS_PASSWORD too long");
            }
            for (size_t i = 0U; i < plen; ++i) {
                unsigned char ch = (unsigned char)ep[i];
                if (ch < 0x20U || ch == 0x7FU) {
                    return rb_redis_fail(rb, err, FCI_ERR_INVAL,
                                         "FASTCI_REDIS_PASSWORD contains control character");
                }
            }
            memcpy(rb->pass, ep, plen);
            rb->pass_len = plen;
            rb->has_pass = true;
            const char *eu = fci_getenv("FASTCI_REDIS_USERNAME");
            if (eu != NULL && eu[0] != '\0') {
                size_t ul = strlen(eu);
                if (ul >= sizeof(rb->user)) {
                    return rb_redis_fail(rb, err, FCI_ERR_LIMIT,
                                         "FASTCI_REDIS_USERNAME too long");
                }
                for (size_t i = 0U; i < ul; ++i) {
                    unsigned char ch = (unsigned char)eu[i];
                    if (ch < 0x20U || ch == 0x7FU) {
                        return rb_redis_fail(rb, err, FCI_ERR_INVAL,
                                             "FASTCI_REDIS_USERNAME contains control character");
                    }
                }
                memcpy(rb->user, eu, ul);
                rb->user[ul] = '\0';
                rb->user_len = ul;
                rb->has_user = true;
            }
        }
    }

    fci_status_t bst = rb_base_init(&rb->base, &k_redis_ops, opts, err);
    if (bst != FCI_OK) {
        rb_wipe(rb, sizeof(*rb));
        free(rb);
        return bst;
    }
    *out = &rb->base;
    return FCI_OK;
}

static void rb_redis_close(fci_remote_backend_t *b) {
    if (b == NULL) return;
    redis_backend_t *rb = (redis_backend_t *)b;
    rb_wipe(rb, sizeof(*rb));
    free(rb);
}

static bool rb_redis_get(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                         fci_remote_object_result_t *res, bool *was_error) {
    if (was_error != NULL) *was_error = false;
    if (res != NULL) memset(res, 0, sizeof(*res));
    if (b == NULL || obj == NULL || obj->dest_path == NULL || obj->dest_path[0] == '\0') {
        if (was_error != NULL) *was_error = true;
        return false;
    }
    redis_backend_t *rb = (redis_backend_t *)b;
    char   key[RB_MAX_KEY];
    size_t klen = 0U;
    if (!rb_redis_key(rb, obj, key, &klen)) {
        if (was_error != NULL) *was_error = true;
        return false;
    }
    uint64_t max = rb_obj_max_bytes(obj);
    fci_sock_t s = rb_redis_connect(rb);
    if (s == FCI_INVALID_SOCK) {
        if (was_error != NULL) *was_error = true;
        return false;
    }

    rb_resp_conn_t c;
    memset(&c, 0, sizeof(c));
    c.sock        = s;
    c.deadline_ns = fci_now_ns() + (uint64_t)rb->base.timeout_ms * 1000000ULL;
    rb_resp_err_t e = rb_resp_auth(&c, rb);
    char   line[512];
    size_t llen = 0U;
    if (e == RESP_OK) e = rb_resp_send_array(&c, 2U);
    if (e == RESP_OK) e = rb_resp_send_bulk(&c, "GET", 3U);
    if (e == RESP_OK) e = rb_resp_send_bulk(&c, key, klen);
    if (e == RESP_OK) e = rb_resp_read_line(&c, line, sizeof(line), &llen);
    if (e == RESP_OK) {
        if (llen == 0U) {
            e = RESP_PROTO;
        } else if (line[0] == '-') {
            rb_resp_set_err(&c, line + 1U, llen - 1U);
            e = RESP_SERVER_ERR;
        } else if (line[0] != '$') {
            e = RESP_PROTO;
        }
    }

    bool   ok      = false;
    bool   clean   = false;
    FILE  *fp      = NULL;
    if (e == RESP_OK) {
        if (strcmp(line, "$-1") == 0) {
            clean = true;
        } else {
            bool     digits = (llen > 1U);
            uint64_t n      = 0U;
            for (size_t i = 1U; i < llen && digits; ++i) {
                char ch = line[i];
                if (ch < '0' || ch > '9') {
                    digits = false;
                    break;
                }
                uint64_t d = (uint64_t)(ch - '0');
                if (n > (UINT64_MAX - d) / 10ULL) {
                    digits = false;
                    break;
                }
                n = n * 10ULL + d;
            }
            if (!digits) {
                e = RESP_PROTO;
            } else if (n > max) {
                e = RESP_OVERSIZE;
            } else {
                c.deadline_ns = fci_now_ns() +
                                (uint64_t)rb_io_budget_ms(rb->base.timeout_ms, n) * 1000000ULL;
                fp = fci_fopen_exclusive(obj->dest_path, "wb", 0644U, false);
                if (fp == NULL) {
                    e = RESP_IO;
                } else {
                    uint64_t got = 0U;
                    while (got < n) {
                        if (c.pos == c.len) {
                            e = rb_resp_fill(&c);
                            if (e != RESP_OK) break;
                        }
                        size_t   avail = c.len - c.pos;
                        uint64_t need  = n - got;
                        size_t   take  = avail;
                        if ((uint64_t)take > need) take = (size_t)need;
                        if (fwrite(c.buf + c.pos, 1U, take, fp) != take) {
                            e = RESP_IO;
                            break;
                        }
                        c.pos += take;
                        got   += (uint64_t)take;
                    }
                    if (e == RESP_OK) {
                        uint8_t tail[2];
                        e = rb_resp_read_exact(&c, tail, 2U);
                        if (e == RESP_OK && (tail[0] != '\r' || tail[1] != '\n')) {
                            e = RESP_PROTO;
                        }
                    }
                    if (fclose(fp) != 0 && e == RESP_OK) e = RESP_IO;
                    fp = NULL;
                    if (e == RESP_OK) {
                        if (res != NULL) res->bytes = n;
                        ok = true;
                    } else {
                        (void)fci_remove_file(obj->dest_path);
                    }
                }
            }
        }
    }
    if (fp != NULL) (void)fclose(fp);
    fci_sock_close(s);

    if (ok) {
        if (was_error != NULL) *was_error = false;
        return true;
    }
    if (was_error != NULL) *was_error = !clean;
    return false;
}

static bool rb_redis_put(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                         uint64_t *bytes_out) {
    if (bytes_out != NULL) *bytes_out = 0U;
    if (b == NULL || obj == NULL || obj->src_path == NULL || obj->src_path[0] == '\0' ||
        b->read_only) {
        return false;
    }
    redis_backend_t *rb = (redis_backend_t *)b;
    char   key[RB_MAX_KEY];
    size_t klen = 0U;
    if (!rb_redis_key(rb, obj, key, &klen)) return false;
    uint64_t max = rb_obj_max_bytes(obj);
    fci_stat_t st;
    if (fci_stat(obj->src_path, &st) != FCI_OK || !st.exists || st.is_dir ||
        !fci_is_regular_file(obj->src_path) || st.size > max) {
        return false;
    }
    FILE *fp = fci_fopen_utf8(obj->src_path, "rb");
    if (fp == NULL) return false;
    fci_sock_t s = rb_redis_connect(rb);
    if (s == FCI_INVALID_SOCK) {
        (void)fclose(fp);
        return false;
    }

    rb_resp_conn_t c;
    memset(&c, 0, sizeof(c));
    c.sock        = s;
    c.deadline_ns = fci_now_ns() +
                    (uint64_t)rb_io_budget_ms(rb->base.timeout_ms, st.size) * 1000000ULL;
    rb_resp_err_t e = rb_resp_auth(&c, rb);
    if (e == RESP_OK) e = rb_resp_send_array(&c, 3U);
    if (e == RESP_OK) e = rb_resp_send_bulk(&c, "SET", 3U);
    if (e == RESP_OK) e = rb_resp_send_bulk(&c, key, klen);
    if (e == RESP_OK) {
        char hdr[48];
        int  hn = snprintf(hdr, sizeof(hdr), "$%llu\r\n", (unsigned long long)st.size);
        if (hn <= 0 || (size_t)hn >= sizeof(hdr)) {
            e = RESP_PROTO;
        } else {
            e = rb_resp_send_raw(&c, hdr, (size_t)hn);
        }
    }

    uint8_t *chunk = NULL;
    if (e == RESP_OK) {
        chunk = (uint8_t *)malloc(RB_IO_CHUNK);
        if (chunk == NULL) e = RESP_IO;
    }
    uint64_t sent = 0U;
    while (e == RESP_OK && sent < st.size) {
        uint64_t rem  = st.size - sent;
        size_t   want = (rem < (uint64_t)RB_IO_CHUNK) ? (size_t)rem : (size_t)RB_IO_CHUNK;
        size_t   nr   = fread(chunk, 1U, want, fp);
        if (nr != want) {
            e = RESP_IO;
            break;
        }
        e = rb_resp_send_raw(&c, chunk, nr);
        if (e != RESP_OK) break;
        sent += (uint64_t)nr;
    }
    free(chunk);
    (void)fclose(fp);
    if (e == RESP_OK) e = rb_resp_send_raw(&c, "\r\n", 2U);
    if (e == RESP_OK) {
        char   line[512];
        size_t llen = 0U;
        e = rb_resp_read_reply_line(&c, line, sizeof(line), &llen);
        if (e == RESP_OK && (llen == 0U || line[0] != '+')) e = RESP_SERVER_ERR;
    }
    fci_sock_close(s);
    if (e != RESP_OK) return false;
    if (bytes_out != NULL) *bytes_out = st.size;
    return true;
}

static fci_status_t rb_resp_to_status(rb_resp_err_t e) {
    if (e == RESP_OK) return FCI_OK;
    if (e == RESP_TIMEOUT) return FCI_ERR_TIMEOUT;
    if (e == RESP_OVERSIZE) return FCI_ERR_LIMIT;
    return FCI_ERR_IO;
}

static fci_status_t rb_redis_int_cmd(redis_backend_t *rb, const fci_remote_object_t *obj,
                                     const char *cmd, size_t cmd_len, uint64_t *val_out) {
    if (!rb_valid_object_key(obj)) return FCI_ERR_INVAL;
    char   key[RB_MAX_KEY];
    size_t klen = 0U;
    if (!rb_redis_key(rb, obj, key, &klen)) return FCI_ERR_LIMIT;
    fci_sock_t s = rb_redis_connect(rb);
    if (s == FCI_INVALID_SOCK) return FCI_ERR_IO;
    rb_resp_conn_t c;
    memset(&c, 0, sizeof(c));
    c.sock        = s;
    c.deadline_ns = fci_now_ns() + (uint64_t)rb->base.timeout_ms * 1000000ULL;
    rb_resp_err_t e = rb_resp_auth(&c, rb);
    if (e == RESP_OK) e = rb_resp_send_array(&c, 2U);
    if (e == RESP_OK) e = rb_resp_send_bulk(&c, cmd, cmd_len);
    if (e == RESP_OK) e = rb_resp_send_bulk(&c, key, klen);
    char   line[512];
    size_t llen = 0U;
    if (e == RESP_OK) e = rb_resp_read_reply_line(&c, line, sizeof(line), &llen);
    uint64_t val = 0U;
    bool     parsed = false;
    if (e == RESP_OK) {
        if (llen > 1U && line[0] == ':') {
            parsed = true;
            for (size_t i = 1U; i < llen; ++i) {
                char ch = line[i];
                if (ch < '0' || ch > '9') {
                    parsed = false;
                    break;
                }
                uint64_t d = (uint64_t)(ch - '0');
                if (val > (UINT64_MAX - d) / 10ULL) {
                    parsed = false;
                    break;
                }
                val = val * 10ULL + d;
            }
        }
        if (!parsed) e = RESP_PROTO;
    }
    fci_sock_close(s);
    if (e != RESP_OK) return rb_resp_to_status(e);
    if (val_out != NULL) *val_out = val;
    return FCI_OK;
}

static fci_status_t rb_redis_exists(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                                    bool *exists_out) {
    if (exists_out != NULL) *exists_out = false;
    if (b == NULL || obj == NULL) return FCI_ERR_INVAL;
    uint64_t val = 0U;
    fci_status_t st = rb_redis_int_cmd((redis_backend_t *)b, obj, "EXISTS", 6U, &val);
    if (st != FCI_OK) return st;
    if (exists_out != NULL) *exists_out = (val > 0U);
    return FCI_OK;
}

static fci_status_t rb_redis_remove(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                                    bool *removed_out) {
    if (removed_out != NULL) *removed_out = false;
    if (b == NULL || obj == NULL) return FCI_ERR_INVAL;
    if (b->read_only) return FCI_ERR_UNSUP;
    uint64_t val = 0U;
    fci_status_t st = rb_redis_int_cmd((redis_backend_t *)b, obj, "DEL", 3U, &val);
    if (st != FCI_OK) return st;
    if (removed_out != NULL) *removed_out = (val > 0U);
    return FCI_OK;
}

static fci_status_t rb_redis_ping(fci_remote_backend_t *b, uint64_t *rtt_ns_out,
                                  char *detail, size_t detail_cap) {
    if (rtt_ns_out != NULL) *rtt_ns_out = 0U;
    if (detail != NULL && detail_cap > 0U) detail[0] = '\0';
    if (b == NULL) return FCI_ERR_INVAL;
    redis_backend_t *rb = (redis_backend_t *)b;
    uint64_t t0 = fci_now_ns();
    fci_sock_t s = rb_redis_connect(rb);
    if (s == FCI_INVALID_SOCK) {
        if (detail != NULL && detail_cap > 0U) {
            (void)snprintf(detail, detail_cap, "Redis connect failed (%s:%s)", rb->host, rb->port);
        }
        return FCI_ERR_IO;
    }
    rb_resp_conn_t c;
    memset(&c, 0, sizeof(c));
    c.sock        = s;
    c.deadline_ns = t0 + (uint64_t)rb->base.timeout_ms * 1000000ULL;
    rb_resp_err_t e = rb_resp_auth(&c, rb);
    char   line[512];
    size_t llen = 0U;
    if (e == RESP_OK) e = rb_resp_send_array(&c, 1U);
    if (e == RESP_OK) e = rb_resp_send_bulk(&c, "PING", 4U);
    if (e == RESP_OK) e = rb_resp_read_reply_line(&c, line, sizeof(line), &llen);
    fci_sock_close(s);

    fci_status_t st;
    if (e == RESP_OK) {
        if (llen == 5U && strcmp(line, "+PONG") == 0) {
            st = FCI_OK;
        } else {
            st = FCI_ERR_IO;
        }
    } else {
        st = rb_resp_to_status(e);
    }
    if (st == FCI_OK) {
        if (rtt_ns_out != NULL) *rtt_ns_out = fci_now_ns() - t0;
        if (detail != NULL && detail_cap > 0U) {
            (void)snprintf(detail, detail_cap, "Redis PONG (%s:%s)", rb->host, rb->port);
        }
        return FCI_OK;
    }
    if (detail != NULL && detail_cap > 0U) {
        const char *what = "Redis error";
        if (e == RESP_TIMEOUT) what = "Redis timeout";
        else if (e == RESP_OVERSIZE) what = "Redis reply too large";
        else if (e == RESP_SERVER_ERR) what = "Redis server error";
        else if (e == RESP_PROTO) what = "Redis protocol error";
        if (c.err_line[0] != '\0') {
            (void)snprintf(detail, detail_cap, "%s (%s:%s): %s", what, rb->host, rb->port,
                           c.err_line);
        } else {
            (void)snprintf(detail, detail_cap, "%s (%s:%s)", what, rb->host, rb->port);
        }
    }
    return st;
}

/* ============================================================================
 * S3-Compatible Gateway Adapter (Path-Style, Bearer Token, No SigV4)
 * ============================================================================ */

static bool rb_s3_valid_bucket(const char *b, size_t len) {
    if (len == 0U || len >= 256U) return false;
    for (size_t i = 0U; i < len; ++i) {
        unsigned char ch = (unsigned char)b[i];
        if (!(rb_ascii_alnum(ch) || ch == '.' || ch == '_' || ch == '-')) return false;
    }
    for (size_t i = 0U; i + 1U < len; ++i) {
        if (b[i] == '.' && b[i + 1U] == '.') return false;
    }
    return true;
}

static fci_status_t rb_s3_open(fci_remote_backend_t **out, const char *url,
                               const fci_remote_backend_opts_t *opts, fci_err_t *err) {
    if (out == NULL || url == NULL || strncmp(url, "s3://", 5U) != 0) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid s3:// backend URL");
    }
    *out = NULL;
    size_t ulen = strlen(url);
    if (ulen >= FCI_MAX_PATH) {
        return fci_err_set(err, FCI_ERR_LIMIT, "s3:// URL too long");
    }
    for (size_t i = 0U; i < ulen; ++i) {
        unsigned char ch = (unsigned char)url[i];
        if (ch < 0x20U || ch == 0x7FU) {
            return fci_err_set(err, FCI_ERR_INVAL, "s3:// URL contains control character");
        }
    }
    if (strchr(url, '#') != NULL) {
        return fci_err_set(err, FCI_ERR_UNSUP, "s3:// URL fragments are not supported");
    }

    const char *p     = url + 5U;
    const char *qmark = strchr(p, '?');
    size_t      base_len = (qmark != NULL) ? (size_t)(qmark - p) : strlen(p);
    if (base_len == 0U) {
        return fci_err_set(err, FCI_ERR_INVAL, "s3:// URL is missing a bucket name");
    }
    const char *slash = (const char *)memchr(p, '/', base_len);
    size_t      bucket_len = (slash != NULL) ? (size_t)(slash - p) : base_len;
    if (!rb_s3_valid_bucket(p, bucket_len)) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid bucket name in s3:// URL");
    }
    char bucket[256];
    memcpy(bucket, p, bucket_len);
    bucket[bucket_len] = '\0';

    char prefix[512];
    prefix[0] = '\0';
    if (slash != NULL) {
        const char *raw_pref = slash + 1;
        size_t      raw_len  = base_len - (size_t)(raw_pref - p);
        if (!rb_copy_prefix(raw_pref, raw_len, prefix, sizeof(prefix))) {
            return fci_err_set(err, FCI_ERR_INVAL, "invalid prefix in s3:// URL");
        }
    }

    char endpoint_buf[512];
    endpoint_buf[0] = '\0';
    char region_buf[64];
    region_buf[0] = '\0';
    bool have_endpoint = false;
    bool have_region   = false;
    if (qmark != NULL) {
        const char *cur = qmark + 1;
        while (*cur != '\0') {
            const char *amp = strchr(cur, '&');
            size_t      seg_len = (amp != NULL) ? (size_t)(amp - cur) : strlen(cur);
            if (seg_len == 0U) {
                return fci_err_set(err, FCI_ERR_INVAL, "empty option in s3:// URL query");
            }
            const char *eq = (const char *)memchr(cur, '=', seg_len);
            if (eq == NULL || eq == cur) {
                return fci_err_set(err, FCI_ERR_INVAL, "malformed option in s3:// URL query");
            }
            size_t klen = (size_t)(eq - cur);
            const char *val = eq + 1;
            size_t vlen = seg_len - klen - 1U;
            if (klen == 8U && memcmp(cur, "endpoint", 8U) == 0) {
                if (have_endpoint) {
                    return fci_err_set(err, FCI_ERR_INVAL, "duplicate endpoint option in s3:// URL");
                }
                if (!rb_pct_decode(val, vlen, endpoint_buf, sizeof(endpoint_buf), NULL) ||
                    endpoint_buf[0] == '\0') {
                    return fci_err_set(err, FCI_ERR_INVAL, "invalid endpoint option in s3:// URL");
                }
                have_endpoint = true;
            } else if (klen == 6U && memcmp(cur, "region", 6U) == 0) {
                if (have_region) {
                    return fci_err_set(err, FCI_ERR_INVAL, "duplicate region option in s3:// URL");
                }
                if (!rb_pct_decode(val, vlen, region_buf, sizeof(region_buf), NULL) ||
                    region_buf[0] == '\0') {
                    return fci_err_set(err, FCI_ERR_INVAL, "invalid region option in s3:// URL");
                }
                for (size_t i = 0U; region_buf[i] != '\0'; ++i) {
                    unsigned char ch = (unsigned char)region_buf[i];
                    if (!(rb_ascii_alnum(ch) || ch == '-')) {
                        return fci_err_set(err, FCI_ERR_INVAL,
                                           "invalid region option in s3:// URL");
                    }
                }
                have_region = true;
            } else {
                char ktmp[40];
                if (klen >= sizeof(ktmp)) {
                    return fci_err_set(err, FCI_ERR_UNSUP, "unsupported s3:// URL option");
                }
                memcpy(ktmp, cur, klen);
                ktmp[klen] = '\0';
                return fci_err_set(err, FCI_ERR_UNSUP,
                                   "unsupported s3:// option '%s' (supported: endpoint, region)",
                                   ktmp);
            }
            if (amp == NULL) break;
            cur = amp + 1;
        }
    }
    if (!have_endpoint) {
        const char *env = fci_getenv("FASTCI_S3_ENDPOINT");
        if (env != NULL && env[0] != '\0') {
            size_t el = strlen(env);
            if (el >= sizeof(endpoint_buf)) {
                return fci_err_set(err, FCI_ERR_LIMIT, "FASTCI_S3_ENDPOINT too long");
            }
            memcpy(endpoint_buf, env, el + 1U);
            have_endpoint = true;
        }
    }
    if (!have_endpoint || endpoint_buf[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL,
                           "s3:// URL requires ?endpoint=http(s)://host[:port] (or FASTCI_S3_ENDPOINT)");
    }

    bool        https = false;
    const char *ep    = NULL;
    if (strncmp(endpoint_buf, "http://", 7U) == 0) {
        ep = endpoint_buf + 7U;
    } else if (strncmp(endpoint_buf, "https://", 8U) == 0) {
        https = true;
        ep    = endpoint_buf + 8U;
    } else {
        return fci_err_set(err, FCI_ERR_UNSUP,
                           "s3 endpoint must use http:// or https:// (SigV4/AWS S3 is unsupported)");
    }
    if (ep[0] == '\0') {
        return fci_err_set(err, FCI_ERR_INVAL, "empty s3 endpoint host");
    }
    if (strchr(ep, '?') != NULL || strchr(ep, '#') != NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid characters in s3 endpoint");
    }
    const char *ep_slash = strchr(ep, '/');
    size_t      auth_len = (ep_slash != NULL) ? (size_t)(ep_slash - ep) : strlen(ep);
    if (ep_slash != NULL) {
        for (const char *q = ep_slash; *q != '\0'; ++q) {
            if (*q != '/') {
                return fci_err_set(err, FCI_ERR_UNSUP,
                                   "s3 endpoint base paths are not supported (path-style bucket root only)");
            }
        }
    }
    if (auth_len == 0U || auth_len >= 512U) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid s3 endpoint authority");
    }
    char ep_auth[512];
    memcpy(ep_auth, ep, auth_len);
    ep_auth[auth_len] = '\0';
    char host_tmp[256];
    char port_tmp[16];
    fci_status_t hst = rb_parse_hostport(ep_auth, https ? 443U : 80U, host_tmp, port_tmp, err);
    if (hst != FCI_OK) return hst;

    s3_backend_t *sb = (s3_backend_t *)calloc(1U, sizeof(s3_backend_t));
    if (sb == NULL) return fci_err_set(err, FCI_ERR_NOMEM, "OOM creating S3 backend");
    memcpy(sb->bucket, bucket, bucket_len + 1U);
    (void)snprintf(sb->prefix, sizeof(sb->prefix), "%s", prefix);
    if (have_region) (void)snprintf(sb->region, sizeof(sb->region), "%s", region_buf);
    sb->endpoint_https = https;
    (void)snprintf(sb->host, sizeof(sb->host), "%s", host_tmp);
    (void)snprintf(sb->port, sizeof(sb->port), "%s", port_tmp);
    fci_status_t bst = rb_base_init(&sb->base, &k_s3_ops, opts, err);
    if (bst != FCI_OK) {
        rb_wipe(sb, sizeof(*sb));
        free(sb);
        return bst;
    }
    *out = &sb->base;
    return FCI_OK;
}

static void rb_s3_close(fci_remote_backend_t *b) {
    if (b == NULL) return;
    s3_backend_t *sb = (s3_backend_t *)b;
    rb_wipe(sb, sizeof(*sb));
    free(sb);
}

static bool rb_s3_object_path(const s3_backend_t *sb, const fci_remote_object_t *obj,
                              char *out, size_t cap) {
    if (!rb_valid_object_key(obj)) return false;
    int n;
    if (sb->prefix[0] != '\0') {
        n = snprintf(out, cap, "/%s/%s/%s/%s", sb->bucket, sb->prefix, obj->kind, obj->hex);
    } else {
        n = snprintf(out, cap, "/%s/%s/%s", sb->bucket, obj->kind, obj->hex);
    }
    return n > 0 && (size_t)n < cap;
}

static bool rb_s3_bucket_path(const s3_backend_t *sb, char *out, size_t cap) {
    int n = snprintf(out, cap, "/%s", sb->bucket);
    return n > 0 && (size_t)n < cap;
}

static bool rb_http_parse_headers(const char *hdr, size_t len, rb_http_resp_t *out) {
    memset(out, 0, sizeof(*out));
    out->content_length = -1;
    const char *nl = (const char *)memchr(hdr, '\n', len);
    size_t      slen = (nl != NULL) ? (size_t)(nl - hdr) : len;
    size_t      sl   = slen;
    if (sl > 0U && hdr[sl - 1U] == '\r') sl--;
    if (sl < 12U || memcmp(hdr, "HTTP/1.", 7U) != 0) return false;
    const char *sp = (const char *)memchr(hdr, ' ', sl);
    if (sp == NULL) return false;
    const char *code = sp + 1;
    if ((size_t)(hdr + sl - code) < 3U) return false;
    int status = 0;
    for (size_t i = 0U; i < 3U; ++i) {
        if (code[i] < '0' || code[i] > '9') return false;
        status = status * 10 + (int)(code[i] - '0');
    }
    if (status < 100 || status > 599) return false;
    if ((size_t)(hdr + sl - code) > 3U && code[3] != ' ') return false;
    out->status = status;

    bool        saw_cl = false;
    const char *p      = (nl != NULL) ? nl + 1 : hdr + len;
    while (p < hdr + len) {
        const char *ln = (const char *)memchr(p, '\n', (size_t)(hdr + len - p));
        size_t      llen = (ln != NULL) ? (size_t)(ln - p) : (size_t)(hdr + len - p);
        size_t      trim = llen;
        if (trim > 0U && p[trim - 1U] == '\r') trim--;
        if (trim == 0U) break;
        const char *colon = (const char *)memchr(p, ':', trim);
        if (colon == NULL) return false;
        size_t      nlen = (size_t)(colon - p);
        const char *val  = colon + 1;
        const char *vend = p + trim;
        while (val < vend && (*val == ' ' || *val == '\t')) val++;
        while (vend > val && (vend[-1] == ' ' || vend[-1] == '\t')) vend--;
        size_t vlen = (size_t)(vend - val);
        if (nlen == 17U && rb_ascii_ieq_n(p, "transfer-encoding", 17U)) {
            return false; /* chunked/unknown framing not supported */
        }
        if (nlen == 14U && rb_ascii_ieq_n(p, "content-length", 14U)) {
            if (vlen == 0U) return false;
            uint64_t cl = 0U;
            for (size_t i = 0U; i < vlen; ++i) {
                char ch = val[i];
                if (ch < '0' || ch > '9') return false;
                uint64_t d = (uint64_t)(ch - '0');
                if (cl > ((uint64_t)INT64_MAX - d) / 10ULL) return false;
                cl = cl * 10ULL + d;
            }
            if (saw_cl && out->content_length != (int64_t)cl) return false;
            saw_cl = true;
            out->content_length = (int64_t)cl;
        } else if (nlen == 15U && rb_ascii_ieq_n(p, "x-fastci-blake3", 15U)) {
            if (vlen >= 64U) {
                memcpy(out->blake3_hex, val, 64U);
                out->blake3_hex[64] = '\0';
            }
        } else if (nlen == 19U && rb_ascii_ieq_n(p, "x-fastci-action-mac", 19U)) {
            if (vlen >= 64U) {
                memcpy(out->action_mac, val, 64U);
                out->action_mac[64] = '\0';
            }
        }
        if (ln == NULL) break;
        p = ln + 1;
    }
    return true;
}

static rb_resp_err_t rb_http_read_head(fci_sock_t s, rb_http_head_t *h, uint64_t deadline_ns) {
    h->len     = 0U;
    h->hdr_end = 0U;
    memset(&h->resp, 0, sizeof(h->resp));
    while (h->len < sizeof(h->buf)) {
        int64_t rn = 0;
        fci_net_io_result_t rr = fci_sock_recv_some_deadline(s, h->buf + h->len,
                                                             sizeof(h->buf) - h->len,
                                                             deadline_ns, &rn);
        if (rr == FCI_NET_IO_TIMEOUT) return RESP_TIMEOUT;
        if (rr != FCI_NET_IO_OK) return RESP_IO;
        if (rn <= 0) return RESP_IO;
        h->len += (size_t)rn;
        for (size_t i = 0U; i + 4U <= h->len; ++i) {
            if (h->buf[i] == '\r' && h->buf[i + 1U] == '\n' &&
                h->buf[i + 2U] == '\r' && h->buf[i + 3U] == '\n') {
                h->hdr_end = i + 4U;
                break;
            }
        }
        if (h->hdr_end > 0U) break;
    }
    if (h->hdr_end == 0U) return RESP_OVERSIZE;
    if (!rb_http_parse_headers((const char *)h->buf, h->hdr_end - 4U, &h->resp)) {
        return RESP_PROTO;
    }
    return RESP_OK;
}

static rb_resp_err_t rb_http_send_request(const s3_backend_t *sb, fci_sock_t s,
                                          const char *method, const char *path,
                                          bool is_put, uint64_t body_len,
                                          const fci_remote_object_t *obj,
                                          uint64_t deadline_ns) {
    char host_hdr[320];
    int  hn;
    if (strchr(sb->host, ':') != NULL) {
        hn = snprintf(host_hdr, sizeof(host_hdr), "[%s]:%s", sb->host, sb->port);
    } else {
        hn = snprintf(host_hdr, sizeof(host_hdr), "%s:%s", sb->host, sb->port);
    }
    if (hn <= 0 || (size_t)hn >= sizeof(host_hdr)) return RESP_PROTO;

    char   req[4096];
    size_t pos = 0U;
    int    w   = snprintf(req + pos, sizeof(req) - pos,
                          "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: FastCi/%s\r\n"
                          "Connection: close\r\n",
                          method, path, host_hdr, FCI_VERSION_STR);
    if (w <= 0 || (size_t)w >= sizeof(req) - pos) return RESP_PROTO;
    pos += (size_t)w;
    if (sb->base.bearer_token[0] != '\0') {
        w = snprintf(req + pos, sizeof(req) - pos, "Authorization: Bearer %s\r\n",
                     sb->base.bearer_token);
        if (w <= 0 || (size_t)w >= sizeof(req) - pos) return RESP_PROTO;
        pos += (size_t)w;
    }
    if (is_put) {
        const char *ct = (obj != NULL && obj->content_type != NULL &&
                          obj->content_type[0] != '\0')
                             ? obj->content_type
                             : "application/octet-stream";
        w = snprintf(req + pos, sizeof(req) - pos,
                     "Content-Type: %s\r\nContent-Length: %llu\r\n",
                     ct, (unsigned long long)body_len);
        if (w <= 0 || (size_t)w >= sizeof(req) - pos) return RESP_PROTO;
        pos += (size_t)w;
    }
    if (is_put && obj != NULL && obj->blake3_hex != NULL && obj->blake3_hex[0] != '\0') {
        w = snprintf(req + pos, sizeof(req) - pos, "X-FastCi-Blake3: %s\r\n",
                     obj->blake3_hex);
        if (w <= 0 || (size_t)w >= sizeof(req) - pos) return RESP_PROTO;
        pos += (size_t)w;
    }
    if (is_put && obj != NULL && obj->action_mac != NULL && obj->action_mac[0] != '\0') {
        w = snprintf(req + pos, sizeof(req) - pos, "X-FastCi-Action-Mac: %s\r\n",
                     obj->action_mac);
        if (w <= 0 || (size_t)w >= sizeof(req) - pos) return RESP_PROTO;
        pos += (size_t)w;
    }
    w = snprintf(req + pos, sizeof(req) - pos, "\r\n");
    if (w <= 0 || (size_t)w >= sizeof(req) - pos) return RESP_PROTO;
    pos += (size_t)w;

    fci_net_io_result_t rr = fci_sock_send_all_deadline(s, (const uint8_t *)req, pos,
                                                        deadline_ns);
    if (rr == FCI_NET_IO_TIMEOUT) return RESP_TIMEOUT;
    if (rr != FCI_NET_IO_OK) return RESP_IO;
    return RESP_OK;
}

static fci_sock_t rb_s3_connect(const s3_backend_t *sb) {
    fci_net_init_once();
    fci_sock_t s = fci_sock_connect_host(sb->host, sb->port, sb->base.timeout_ms);
    if (s != FCI_INVALID_SOCK) fci_sock_set_nodelay(s);
    return s;
}

static bool rb_s3_http_get(s3_backend_t *sb, const fci_remote_object_t *obj, const char *path,
                           fci_remote_object_result_t *res, bool *was_error) {
    uint64_t max = rb_obj_max_bytes(obj);
    fci_sock_t s = rb_s3_connect(sb);
    if (s == FCI_INVALID_SOCK) {
        if (was_error != NULL) *was_error = true;
        return false;
    }
    uint64_t req_deadline = fci_now_ns() + (uint64_t)sb->base.timeout_ms * 1000000ULL;
    rb_resp_err_t e = rb_http_send_request(sb, s, "GET", path, false, 0U, NULL, req_deadline);
    rb_http_head_t head;
    memset(&head, 0, sizeof(head));
    if (e == RESP_OK) e = rb_http_read_head(s, &head, req_deadline);
    if (e != RESP_OK) {
        fci_sock_close(s);
        if (was_error != NULL) *was_error = true;
        return false;
    }
    int status = head.resp.status;
    if (status == 404) {
        fci_sock_close(s);
        if (was_error != NULL) *was_error = false;
        return false;
    }
    if (status != 200) {
        fci_sock_close(s);
        if (was_error != NULL) *was_error = true;
        return false;
    }
    if (head.resp.content_length > (int64_t)max) {
        fci_sock_close(s);
        if (was_error != NULL) *was_error = true;
        return false;
    }
    FILE *fp = fci_fopen_exclusive(obj->dest_path, "wb", 0644U, false);
    if (fp == NULL) {
        fci_sock_close(s);
        if (was_error != NULL) *was_error = true;
        return false;
    }
    bool     exact = (head.resp.content_length >= 0);
    uint64_t cl    = exact ? (uint64_t)head.resp.content_length : 0ULL;
    uint64_t body_deadline = fci_now_ns() +
                             (uint64_t)rb_io_budget_ms(sb->base.timeout_ms,
                                                       exact ? cl : 0ULL) * 1000000ULL;
    uint64_t total = 0U;
    bool     io_ok = true;
    size_t   leftover = head.len - head.hdr_end;
    if (leftover > 0U) {
        size_t wr = leftover;
        if (exact && (uint64_t)wr > cl) wr = (size_t)cl;
        if ((uint64_t)wr > max - total) {
            io_ok = false;
        } else if (wr > 0U && fwrite(head.buf + head.hdr_end, 1U, wr, fp) != wr) {
            io_ok = false;
        } else {
            total += (uint64_t)wr;
        }
    }
    uint8_t *chunk = NULL;
    if (io_ok && (!exact || total < cl)) {
        chunk = (uint8_t *)malloc(RB_IO_CHUNK);
        if (chunk == NULL) io_ok = false;
    }
    while (io_ok && (!exact || total < cl)) {
        size_t want = RB_IO_CHUNK;
        if (exact) {
            uint64_t rem = cl - total;
            if (rem < (uint64_t)want) want = (size_t)rem;
        }
        int64_t rn = 0;
        fci_net_io_result_t rr = fci_sock_recv_some_deadline(s, chunk, want, body_deadline, &rn);
        if (rr != FCI_NET_IO_OK) {
            io_ok = false;
            break;
        }
        if (rn == 0) break;
        if ((uint64_t)rn > max - total) {
            io_ok = false;
            break;
        }
        if (fwrite(chunk, 1U, (size_t)rn, fp) != (size_t)rn) {
            io_ok = false;
            break;
        }
        total += (uint64_t)rn;
    }
    free(chunk);
    if (fclose(fp) != 0) io_ok = false;
    fci_sock_close(s);
    bool complete = io_ok && (!exact || total == cl) && total <= max;
    if (!complete) {
        (void)fci_remove_file(obj->dest_path);
        if (was_error != NULL) *was_error = true;
        return false;
    }
    if (res != NULL) {
        res->bytes = total;
        memcpy(res->blake3_hex, head.resp.blake3_hex, 65U);
        memcpy(res->action_mac, head.resp.action_mac, 65U);
    }
    if (was_error != NULL) *was_error = false;
    return true;
}

static bool rb_s3_http_put(s3_backend_t *sb, const fci_remote_object_t *obj, const char *path,
                           uint64_t *bytes_out) {
    if (sb->base.read_only) return false;
    if (!rb_validate_put_headers(obj)) return false;
    uint64_t max = rb_obj_max_bytes(obj);
    fci_stat_t st;
    if (fci_stat(obj->src_path, &st) != FCI_OK || !st.exists || st.is_dir ||
        !fci_is_regular_file(obj->src_path) || st.size > max) {
        return false;
    }
    FILE *fp = fci_fopen_utf8(obj->src_path, "rb");
    if (fp == NULL) return false;
    fci_sock_t s = rb_s3_connect(sb);
    if (s == FCI_INVALID_SOCK) {
        (void)fclose(fp);
        return false;
    }
    uint64_t hdr_deadline = fci_now_ns() + (uint64_t)sb->base.timeout_ms * 1000000ULL;
    rb_resp_err_t e = rb_http_send_request(sb, s, "PUT", path, true, st.size, obj, hdr_deadline);
    uint8_t *chunk = NULL;
    if (e == RESP_OK) {
        chunk = (uint8_t *)malloc(RB_IO_CHUNK);
        if (chunk == NULL) e = RESP_IO;
    }
    uint64_t upload_deadline = fci_now_ns() +
                               (uint64_t)rb_io_budget_ms(sb->base.timeout_ms, st.size) * 1000000ULL;
    uint64_t sent = 0U;
    while (e == RESP_OK && sent < st.size) {
        uint64_t rem  = st.size - sent;
        size_t   want = (rem < (uint64_t)RB_IO_CHUNK) ? (size_t)rem : (size_t)RB_IO_CHUNK;
        size_t   nr   = fread(chunk, 1U, want, fp);
        if (nr != want) {
            e = RESP_IO;
            break;
        }
        fci_net_io_result_t rr = fci_sock_send_all_deadline(s, chunk, nr, upload_deadline);
        if (rr == FCI_NET_IO_TIMEOUT) {
            e = RESP_TIMEOUT;
            break;
        }
        if (rr != FCI_NET_IO_OK) {
            e = RESP_IO;
            break;
        }
        sent += (uint64_t)nr;
    }
    free(chunk);
    (void)fclose(fp);
    if (e == RESP_OK) {
        uint64_t resp_deadline = fci_now_ns() +
                                 (uint64_t)sb->base.timeout_ms * 1000000ULL;
        rb_http_head_t head;
        memset(&head, 0, sizeof(head));
        e = rb_http_read_head(s, &head, resp_deadline);
        if (e == RESP_OK && head.resp.status >= 200 && head.resp.status < 300) {
            fci_sock_close(s);
            if (bytes_out != NULL) *bytes_out = st.size;
            return true;
        }
    }
    fci_sock_close(s);
    return false;
}

static rb_resp_err_t rb_s3_http_status(s3_backend_t *sb, const char *method, const char *path,
                                       int *status_out) {
    if (status_out != NULL) *status_out = 0;
    fci_sock_t s = rb_s3_connect(sb);
    if (s == FCI_INVALID_SOCK) return RESP_IO;
    uint64_t deadline = fci_now_ns() + (uint64_t)sb->base.timeout_ms * 1000000ULL;
    rb_resp_err_t e = rb_http_send_request(sb, s, method, path, false, 0U, NULL, deadline);
    rb_http_head_t head;
    memset(&head, 0, sizeof(head));
    if (e == RESP_OK) e = rb_http_read_head(s, &head, deadline);
    fci_sock_close(s);
    if (e == RESP_OK && status_out != NULL) *status_out = head.resp.status;
    return e;
}

/* ---- HTTPS S3 transport via system curl (same policy as https:// Remote CAS) ---- */

static void rb_pick_tmp_dir(const fci_remote_object_t *obj, const char *hint_path,
                            char *out, size_t cap) {
    const char *d = NULL;
    if (obj != NULL && obj->tmp_dir != NULL && obj->tmp_dir[0] != '\0') {
        d = obj->tmp_dir;
    } else if (hint_path != NULL) {
        const char *sl = strrchr(hint_path, '/');
        const char *bs = strrchr(hint_path, '\\');
        const char *sep = (sl > bs) ? sl : bs;
        if (sep != NULL && sep != hint_path) {
            size_t len = (size_t)(sep - hint_path);
            if (len < cap) {
                memcpy(out, hint_path, len);
                out[len] = '\0';
                return;
            }
        }
    }
    if (d == NULL || d[0] == '\0') d = fci_getenv("TMPDIR");
    if (d == NULL || d[0] == '\0') d = fci_getenv("TEMP");
    if (d == NULL || d[0] == '\0') d = fci_getenv("TMP");
    if (d == NULL || d[0] == '\0') d = ".";
    (void)snprintf(out, cap, "%s", d);
}

static bool rb_make_tmp_path(const char *dir, const char *tag, char *out, size_t cap) {
    int n = snprintf(out, cap, "%s/rb_%s_%lu_%llu_%llu.tmp", dir, tag, rb_pid(),
                     (unsigned long long)fci_now_ns(), (unsigned long long)rb_next_seq());
    return n > 0 && (size_t)n < cap;
}

static bool rb_curl_write_cfg(const s3_backend_t *sb, const char *path) {
    if (sb->base.bearer_token[0] == '\0') return true;
    char   body[RB_CONFIG_MAX];
    size_t pos = 0U;
    const char *pfx = "header = \"Authorization: Bearer ";
    size_t pfx_len = strlen(pfx);
    if (pfx_len + 4U >= sizeof(body)) return false;
    memcpy(body, pfx, pfx_len);
    pos = pfx_len;
    for (const char *p = sb->base.bearer_token; *p != '\0'; ++p) {
        unsigned char ch = (unsigned char)*p;
        if (ch < 0x20U || ch == 0x7FU) return false;
        if (ch == '\\' || ch == '"') {
            if (pos + 2U >= sizeof(body) - 3U) return false;
            body[pos++] = '\\';
        } else if (pos + 1U >= sizeof(body) - 3U) {
            return false;
        }
        body[pos++] = (char)ch;
    }
    body[pos++] = '"';
    body[pos++] = '\n';
    body[pos]   = '\0';
    return fci_write_file_atomic(path, body, pos, 0600U, NULL) == FCI_OK;
}

static bool rb_curl_run(const char *const *argv, size_t argc, uint32_t timeout_ms,
                        fci_proc_result_t *res) {
    memset(res, 0, sizeof(*res));
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = argc;
    spec.timeout_ms       = (uint64_t)timeout_ms + 2000ULL;
    spec.max_output_bytes = 65536U;
    fci_status_t st = fci_proc_run(&spec, res, NULL);
    /* curl exits 0 for any completed HTTP exchange (including 4xx/5xx) unless
     * --fail is used. A non-zero exit means the transfer itself failed, was
     * truncated, or was aborted by --max-time/--max-filesize, even if curl
     * already emitted an HTTP status code to stdout. Never treat that as a
     * successful transfer. */
    if (st != FCI_OK || res->timed_out || res->exit_code != 0) {
        fci_proc_result_free(res);
        memset(res, 0, sizeof(*res));
        return false;
    }
    return true;
}

static int rb_curl_status_from_output(const char *buf) {
    if (buf == NULL) return -1;
    const char *marker = "FASTCI_HTTP_CODE:";
    const char *found  = NULL;
    for (const char *p = buf; (p = strstr(p, marker)) != NULL; p += strlen(marker)) {
        found = p;
    }
    if (found == NULL) return -1;
    found += strlen(marker);
    if (found[0] < '0' || found[0] > '9' || found[1] < '0' || found[1] > '9' ||
        found[2] < '0' || found[2] > '9') {
        return -1;
    }
    int code = (found[0] - '0') * 100 + (found[1] - '0') * 10 + (found[2] - '0');
    if (found[3] >= '0' && found[3] <= '9') return -1;
    if (code < 100 || code > 599) return -1;
    return code;
}

static bool rb_s3_build_https_url(const s3_backend_t *sb, const char *path,
                                  char *out, size_t cap) {
    int n;
    if (strchr(sb->host, ':') != NULL) {
        n = snprintf(out, cap, "https://[%s]:%s%s", sb->host, sb->port, path);
    } else {
        n = snprintf(out, cap, "https://%s:%s%s", sb->host, sb->port, path);
    }
    return n > 0 && (size_t)n < cap;
}

static void rb_curl_secs(uint32_t timeout_ms, char *out, size_t cap) {
    uint64_t secs = ((uint64_t)timeout_ms + 999ULL) / 1000ULL;
    if (secs < 1ULL) secs = 1ULL;
    (void)snprintf(out, cap, "%llu", (unsigned long long)secs);
}

static bool rb_s3_https_get(s3_backend_t *sb, const fci_remote_object_t *obj, const char *path,
                            fci_remote_object_result_t *res, bool *was_error) {
    uint64_t max = rb_obj_max_bytes(obj);
    char tdir[FCI_MAX_PATH];
    rb_pick_tmp_dir(obj, obj->dest_path, tdir, sizeof(tdir));
    char cfg[FCI_MAX_PATH + 128U];
    cfg[0] = '\0';
    bool have_cfg = sb->base.bearer_token[0] != '\0';
    if (have_cfg) {
        if (!rb_make_tmp_path(tdir, "cfg", cfg, sizeof(cfg)) || !rb_curl_write_cfg(sb, cfg)) {
            if (was_error != NULL) *was_error = true;
            return false;
        }
    }
    char hdrp[FCI_MAX_PATH + 128U];
    if (!rb_make_tmp_path(tdir, "hdr", hdrp, sizeof(hdrp))) {
        if (have_cfg) (void)fci_remove_file(cfg);
        if (was_error != NULL) *was_error = true;
        return false;
    }
    char url[FCI_MAX_PATH + 700U];
    if (!rb_s3_build_https_url(sb, path, url, sizeof(url))) {
        if (have_cfg) (void)fci_remove_file(cfg);
        (void)fci_remove_file(hdrp);
        if (was_error != NULL) *was_error = true;
        return false;
    }
    char secs[24];
    rb_curl_secs(sb->base.timeout_ms, secs, sizeof(secs));
    char maxfs[32];
    (void)snprintf(maxfs, sizeof(maxfs), "%llu", (unsigned long long)max);
    const char *argv[24];
    size_t      argc = 0U;
    argv[argc++] = "curl";
    argv[argc++] = "--silent";
    argv[argc++] = "--max-time";
    argv[argc++] = secs;
    argv[argc++] = "--max-filesize";
    argv[argc++] = maxfs;
    if (have_cfg) {
        argv[argc++] = "-K";
        argv[argc++] = cfg;
    }
    argv[argc++] = "-D";
    argv[argc++] = hdrp;
    argv[argc++] = "-o";
    argv[argc++] = obj->dest_path;
    argv[argc++] = "-w";
    argv[argc++] = "\nFASTCI_HTTP_CODE:%{http_code}";
    argv[argc++] = url;
    argv[argc]   = NULL;

    fci_proc_result_t pr;
    bool ran = rb_curl_run(argv, argc, sb->base.timeout_ms, &pr);
    int  status = ran ? rb_curl_status_from_output(pr.stdout_buf) : -1;
    if (ran) fci_proc_result_free(&pr);

    bool ok = false;
    if (ran && status == 200) {
        fci_stat_t dstat;
        if (fci_stat(obj->dest_path, &dstat) == FCI_OK && dstat.exists && !dstat.is_dir &&
            fci_is_regular_file(obj->dest_path) && dstat.size <= max) {
            rb_http_resp_t hr;
            memset(&hr, 0, sizeof(hr));
            uint8_t *hdata = NULL;
            size_t   hlen  = 0U;
            if (fci_read_file(hdrp, RB_HDR_BUF_MAX, &hdata, &hlen, NULL) == FCI_OK &&
                hdata != NULL) {
                (void)rb_http_parse_headers((const char *)hdata, hlen, &hr);
                free(hdata);
            }
            if (res != NULL) {
                res->bytes = dstat.size;
                memcpy(res->blake3_hex, hr.blake3_hex, 65U);
                memcpy(res->action_mac, hr.action_mac, 65U);
            }
            if (was_error != NULL) *was_error = false;
            ok = true;
        }
    }
    if (!ok) {
        (void)fci_remove_file(obj->dest_path);
        if (was_error != NULL) *was_error = !(ran && status == 404);
    }
    if (have_cfg) (void)fci_remove_file(cfg);
    (void)fci_remove_file(hdrp);
    return ok;
}

static bool rb_s3_https_put(s3_backend_t *sb, const fci_remote_object_t *obj, const char *path,
                            uint64_t *bytes_out) {
    if (sb->base.read_only) return false;
    if (!rb_validate_put_headers(obj)) return false;
    uint64_t max = rb_obj_max_bytes(obj);
    fci_stat_t st;
    if (fci_stat(obj->src_path, &st) != FCI_OK || !st.exists || st.is_dir ||
        !fci_is_regular_file(obj->src_path) || st.size > max) {
        return false;
    }
    char tdir[FCI_MAX_PATH];
    rb_pick_tmp_dir(obj, obj->src_path, tdir, sizeof(tdir));
    char cfg[FCI_MAX_PATH + 128U];
    cfg[0] = '\0';
    bool have_cfg = sb->base.bearer_token[0] != '\0';
    if (have_cfg) {
        if (!rb_make_tmp_path(tdir, "cfg", cfg, sizeof(cfg)) || !rb_curl_write_cfg(sb, cfg)) {
            return false;
        }
    }
    char outtmp[FCI_MAX_PATH + 128U];
    if (!rb_make_tmp_path(tdir, "out", outtmp, sizeof(outtmp))) {
        if (have_cfg) (void)fci_remove_file(cfg);
        return false;
    }
    char url[FCI_MAX_PATH + 700U];
    if (!rb_s3_build_https_url(sb, path, url, sizeof(url))) {
        if (have_cfg) (void)fci_remove_file(cfg);
        (void)fci_remove_file(outtmp);
        return false;
    }
    char secs[24];
    rb_curl_secs(sb->base.timeout_ms, secs, sizeof(secs));
    char ct_hdr[192];
    const char *ct = (obj->content_type != NULL && obj->content_type[0] != '\0')
                         ? obj->content_type
                         : "application/octet-stream";
    (void)snprintf(ct_hdr, sizeof(ct_hdr), "Content-Type: %s", ct);
    char b3_hdr[128];
    b3_hdr[0] = '\0';
    if (obj->blake3_hex != NULL && obj->blake3_hex[0] != '\0') {
        (void)snprintf(b3_hdr, sizeof(b3_hdr), "X-FastCi-Blake3: %s", obj->blake3_hex);
    }
    char mac_hdr[128];
    mac_hdr[0] = '\0';
    if (obj->action_mac != NULL && obj->action_mac[0] != '\0') {
        (void)snprintf(mac_hdr, sizeof(mac_hdr), "X-FastCi-Action-Mac: %s", obj->action_mac);
    }
    const char *argv[32];
    size_t      argc = 0U;
    argv[argc++] = "curl";
    argv[argc++] = "--silent";
    argv[argc++] = "--max-time";
    argv[argc++] = secs;
    argv[argc++] = "--max-filesize";
    argv[argc++] = "1048576"; /* response body is unused; bound disk use */
    if (have_cfg) {
        argv[argc++] = "-K";
        argv[argc++] = cfg;
    }
    argv[argc++] = "-X";
    argv[argc++] = "PUT";
    argv[argc++] = "--upload-file";
    argv[argc++] = obj->src_path;
    argv[argc++] = "-H";
    argv[argc++] = ct_hdr;
    if (b3_hdr[0] != '\0') {
        argv[argc++] = "-H";
        argv[argc++] = b3_hdr;
    }
    if (mac_hdr[0] != '\0') {
        argv[argc++] = "-H";
        argv[argc++] = mac_hdr;
    }
    argv[argc++] = "-o";
    argv[argc++] = outtmp;
    argv[argc++] = "-w";
    argv[argc++] = "\nFASTCI_HTTP_CODE:%{http_code}";
    argv[argc++] = url;
    argv[argc]   = NULL;

    fci_proc_result_t pr;
    bool ran = rb_curl_run(argv, argc, sb->base.timeout_ms, &pr);
    int  status = ran ? rb_curl_status_from_output(pr.stdout_buf) : -1;
    if (ran) fci_proc_result_free(&pr);
    if (have_cfg) (void)fci_remove_file(cfg);
    (void)fci_remove_file(outtmp);
    if (ran && status >= 200 && status < 300) {
        if (bytes_out != NULL) *bytes_out = st.size;
        return true;
    }
    return false;
}

static fci_status_t rb_s3_https_status(s3_backend_t *sb, const fci_remote_object_t *obj_for_tmp,
                                       const char *method, const char *path, int *status_out) {
    if (status_out != NULL) *status_out = 0;
    char tdir[FCI_MAX_PATH];
    rb_pick_tmp_dir(obj_for_tmp,
                    (obj_for_tmp != NULL) ? obj_for_tmp->dest_path : NULL,
                    tdir, sizeof(tdir));
    char cfg[FCI_MAX_PATH + 128U];
    cfg[0] = '\0';
    bool have_cfg = sb->base.bearer_token[0] != '\0';
    if (have_cfg) {
        if (!rb_make_tmp_path(tdir, "cfg", cfg, sizeof(cfg)) || !rb_curl_write_cfg(sb, cfg)) {
            return FCI_ERR_IO;
        }
    }
    bool is_head = (strcmp(method, "HEAD") == 0);
    char outtmp[FCI_MAX_PATH + 128U];
    outtmp[0] = '\0';
    if (!is_head && !rb_make_tmp_path(tdir, "out", outtmp, sizeof(outtmp))) {
        if (have_cfg) (void)fci_remove_file(cfg);
        return FCI_ERR_IO;
    }
    char url[FCI_MAX_PATH + 700U];
    if (!rb_s3_build_https_url(sb, path, url, sizeof(url))) {
        if (have_cfg) (void)fci_remove_file(cfg);
        return FCI_ERR_LIMIT;
    }
    char secs[24];
    rb_curl_secs(sb->base.timeout_ms, secs, sizeof(secs));
    const char *argv[24];
    size_t      argc = 0U;
    argv[argc++] = "curl";
    argv[argc++] = "--silent";
    argv[argc++] = "--max-time";
    argv[argc++] = secs;
    if (have_cfg) {
        argv[argc++] = "-K";
        argv[argc++] = cfg;
    }
    if (is_head) {
        argv[argc++] = "-I";
    } else {
        argv[argc++] = "--max-filesize";
        argv[argc++] = "1048576"; /* response body is unused; bound disk use */
        argv[argc++] = "-X";
        argv[argc++] = method;
        argv[argc++] = "-o";
        argv[argc++] = outtmp;
    }
    argv[argc++] = "-w";
    argv[argc++] = "\nFASTCI_HTTP_CODE:%{http_code}";
    argv[argc++] = url;
    argv[argc]   = NULL;

    fci_proc_result_t pr;
    bool ran = rb_curl_run(argv, argc, sb->base.timeout_ms, &pr);
    int  status = ran ? rb_curl_status_from_output(pr.stdout_buf) : -1;
    if (ran) fci_proc_result_free(&pr);
    if (have_cfg) (void)fci_remove_file(cfg);
    if (!is_head) (void)fci_remove_file(outtmp);
    if (!ran) return FCI_ERR_IO;
    if (status < 100 || status > 599) return FCI_ERR_IO;
    if (status_out != NULL) *status_out = status;
    return FCI_OK;
}

/* ---- S3 vtable entry points ---- */

static bool rb_s3_get(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                      fci_remote_object_result_t *res, bool *was_error) {
    if (was_error != NULL) *was_error = false;
    if (res != NULL) memset(res, 0, sizeof(*res));
    if (b == NULL || obj == NULL || obj->dest_path == NULL || obj->dest_path[0] == '\0') {
        if (was_error != NULL) *was_error = true;
        return false;
    }
    s3_backend_t *sb = (s3_backend_t *)b;
    char path[2048];
    if (!rb_s3_object_path(sb, obj, path, sizeof(path))) {
        if (was_error != NULL) *was_error = true;
        return false;
    }
    if (sb->endpoint_https) return rb_s3_https_get(sb, obj, path, res, was_error);
    return rb_s3_http_get(sb, obj, path, res, was_error);
}

static bool rb_s3_put(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                      uint64_t *bytes_out) {
    if (bytes_out != NULL) *bytes_out = 0U;
    if (b == NULL || obj == NULL || obj->src_path == NULL || obj->src_path[0] == '\0' ||
        b->read_only) {
        return false;
    }
    s3_backend_t *sb = (s3_backend_t *)b;
    char path[2048];
    if (!rb_s3_object_path(sb, obj, path, sizeof(path))) return false;
    if (sb->endpoint_https) return rb_s3_https_put(sb, obj, path, bytes_out);
    return rb_s3_http_put(sb, obj, path, bytes_out);
}

static fci_status_t rb_s3_exists(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                                 bool *exists_out) {
    if (exists_out != NULL) *exists_out = false;
    if (b == NULL || obj == NULL) return FCI_ERR_INVAL;
    s3_backend_t *sb = (s3_backend_t *)b;
    if (!rb_valid_object_key(obj)) return FCI_ERR_INVAL;
    char path[2048];
    if (!rb_s3_object_path(sb, obj, path, sizeof(path))) return FCI_ERR_LIMIT;
    int status = 0;
    if (sb->endpoint_https) {
        fci_status_t st = rb_s3_https_status(sb, obj, "HEAD", path, &status);
        if (st != FCI_OK) return st;
    } else {
        rb_resp_err_t e = rb_s3_http_status(sb, "HEAD", path, &status);
        if (e != RESP_OK) return rb_resp_to_status(e);
    }
    if (status == 404) return FCI_OK;
    if (status >= 200 && status < 300) {
        if (exists_out != NULL) *exists_out = true;
        return FCI_OK;
    }
    return FCI_ERR_IO;
}

static fci_status_t rb_s3_remove(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                                 bool *removed_out) {
    if (removed_out != NULL) *removed_out = false;
    if (b == NULL || obj == NULL) return FCI_ERR_INVAL;
    if (b->read_only) return FCI_ERR_UNSUP;
    s3_backend_t *sb = (s3_backend_t *)b;
    if (!rb_valid_object_key(obj)) return FCI_ERR_INVAL;
    char path[2048];
    if (!rb_s3_object_path(sb, obj, path, sizeof(path))) return FCI_ERR_LIMIT;
    int status = 0;
    if (sb->endpoint_https) {
        fci_status_t st = rb_s3_https_status(sb, obj, "DELETE", path, &status);
        if (st != FCI_OK) return st;
    } else {
        rb_resp_err_t e = rb_s3_http_status(sb, "DELETE", path, &status);
        if (e != RESP_OK) return rb_resp_to_status(e);
    }
    if (status == 404) return FCI_OK;
    if (status >= 200 && status < 300) {
        if (removed_out != NULL) *removed_out = true;
        return FCI_OK;
    }
    return FCI_ERR_IO;
}

static fci_status_t rb_s3_ping(fci_remote_backend_t *b, uint64_t *rtt_ns_out,
                               char *detail, size_t detail_cap) {
    if (rtt_ns_out != NULL) *rtt_ns_out = 0U;
    if (detail != NULL && detail_cap > 0U) detail[0] = '\0';
    if (b == NULL) return FCI_ERR_INVAL;
    s3_backend_t *sb = (s3_backend_t *)b;
    char path[320];
    if (!rb_s3_bucket_path(sb, path, sizeof(path))) return FCI_ERR_LIMIT;
    uint64_t t0 = fci_now_ns();
    int status = 0;
    fci_status_t st;
    if (sb->endpoint_https) {
        st = rb_s3_https_status(sb, NULL, "HEAD", path, &status);
        if (st == FCI_OK && !(status >= 200 && status < 400)) st = FCI_ERR_IO;
    } else {
        rb_resp_err_t e = rb_s3_http_status(sb, "HEAD", path, &status);
        if (e != RESP_OK) {
            st = rb_resp_to_status(e);
        } else {
            st = (status >= 200 && status < 400) ? FCI_OK : FCI_ERR_IO;
        }
    }
    if (st == FCI_OK) {
        if (rtt_ns_out != NULL) *rtt_ns_out = fci_now_ns() - t0;
        if (detail != NULL && detail_cap > 0U) {
            (void)snprintf(detail, detail_cap, "S3 gateway HTTP %d (%s:%s/%s)",
                           status, sb->host, sb->port, sb->bucket);
        }
    } else if (detail != NULL && detail_cap > 0U) {
        if (status > 0) {
            (void)snprintf(detail, detail_cap, "S3 gateway HTTP %d (%s:%s/%s)",
                           status, sb->host, sb->port, sb->bucket);
        } else if (sb->endpoint_https) {
            (void)snprintf(detail, detail_cap,
                           "S3 HTTPS request failed (curl unavailable or network error) (%s:%s/%s)",
                           sb->host, sb->port, sb->bucket);
        } else {
            (void)snprintf(detail, detail_cap, "%s (%s:%s/%s)",
                           st == FCI_ERR_TIMEOUT ? "S3 timeout" : "S3 request failed",
                           sb->host, sb->port, sb->bucket);
        }
    }
    return st;
}

/* ============================================================================
 * Registry & Public Dispatch
 * ============================================================================ */

static const fci_remote_backend_ops_t *const k_backends[] = {
    &k_redis_ops,
    &k_s3_ops
};

const fci_remote_backend_ops_t *fci_remote_backend_find(const char *name) {
    if (name == NULL) return NULL;
    for (size_t i = 0U; i < sizeof(k_backends) / sizeof(k_backends[0]); ++i) {
        if (strcmp(k_backends[i]->name, name) == 0) return k_backends[i];
    }
    return NULL;
}

const fci_remote_backend_ops_t *fci_remote_backend_find_scheme(fci_remote_scheme_t scheme) {
    for (size_t i = 0U; i < sizeof(k_backends) / sizeof(k_backends[0]); ++i) {
        if (k_backends[i]->scheme == scheme) return k_backends[i];
    }
    return NULL;
}

fci_remote_scheme_t fci_remote_backend_scheme_from_url(const char *url) {
    if (url == NULL) return FCI_REMOTE_NONE;
    for (size_t i = 0U; i < sizeof(k_backends) / sizeof(k_backends[0]); ++i) {
        size_t slen = strlen(k_backends[i]->url_scheme);
        if (strncmp(url, k_backends[i]->url_scheme, slen) == 0) return k_backends[i]->scheme;
    }
    return FCI_REMOTE_NONE;
}

fci_status_t fci_remote_backend_open(const char *url, const fci_remote_backend_opts_t *opts,
                                     fci_remote_backend_t **out, fci_err_t *err) {
    if (out != NULL) *out = NULL;
    if (url == NULL || out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid remote backend open arguments");
    }
    fci_remote_scheme_t scheme = fci_remote_backend_scheme_from_url(url);
    const fci_remote_backend_ops_t *ops = fci_remote_backend_find_scheme(scheme);
    if (ops == NULL || ops->open == NULL) {
        return fci_err_set(err, FCI_ERR_UNSUP,
                           "unsupported remote backend URL scheme (supported: redis://, s3://)");
    }
    return ops->open(out, url, opts, err);
}

void fci_remote_backend_close(fci_remote_backend_t *b) {
    if (b == NULL) return;
    if (b->ops != NULL && b->ops->close != NULL) {
        b->ops->close(b);
    }
}

fci_remote_scheme_t fci_remote_backend_scheme(const fci_remote_backend_t *b) {
    return (b != NULL && b->ops != NULL) ? b->ops->scheme : FCI_REMOTE_NONE;
}

const char *fci_remote_backend_name(const fci_remote_backend_t *b) {
    return (b != NULL && b->ops != NULL) ? b->ops->name : NULL;
}

bool fci_remote_backend_get(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                            fci_remote_object_result_t *res, bool *was_error) {
    if (res != NULL) memset(res, 0, sizeof(*res));
    if (was_error != NULL) *was_error = false;
    if (b == NULL || b->ops == NULL || b->ops->get == NULL || obj == NULL) {
        if (was_error != NULL) *was_error = true;
        return false;
    }
    return b->ops->get(b, obj, res, was_error);
}

bool fci_remote_backend_put(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                            uint64_t *bytes_out) {
    if (bytes_out != NULL) *bytes_out = 0U;
    if (b == NULL || b->ops == NULL || b->ops->put == NULL || obj == NULL) return false;
    return b->ops->put(b, obj, bytes_out);
}

fci_status_t fci_remote_backend_exists(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                                       bool *exists_out) {
    if (exists_out != NULL) *exists_out = false;
    if (b == NULL || b->ops == NULL || b->ops->exists == NULL || obj == NULL) {
        return FCI_ERR_INVAL;
    }
    return b->ops->exists(b, obj, exists_out);
}

fci_status_t fci_remote_backend_remove(fci_remote_backend_t *b, const fci_remote_object_t *obj,
                                       bool *removed_out) {
    if (removed_out != NULL) *removed_out = false;
    if (b == NULL || b->ops == NULL || b->ops->remove == NULL || obj == NULL) {
        return FCI_ERR_INVAL;
    }
    return b->ops->remove(b, obj, removed_out);
}

fci_status_t fci_remote_backend_ping(fci_remote_backend_t *b, uint64_t *rtt_ns_out,
                                     char *detail, size_t detail_cap) {
    if (rtt_ns_out != NULL) *rtt_ns_out = 0U;
    if (detail != NULL && detail_cap > 0U) detail[0] = '\0';
    if (b == NULL || b->ops == NULL || b->ops->ping == NULL) return FCI_ERR_INVAL;
    return b->ops->ping(b, rtt_ns_out, detail, detail_cap);
}
