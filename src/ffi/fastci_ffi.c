/* FastCi - C ABI implementation for native FFI integrations.
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/ffi.h"

#include "fastci/ccache.h"
#include "fastci/err.h"
#include "fastci/statcache.h"
#include "fastci/types.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char  *data;
    size_t len;
    size_t cap;
    int    oom;
} ffi_buf_t;

static void ffi_copy_text(char *dst, size_t cap, const char *src) {
    if (dst == NULL || cap == 0U) {
        return;
    }
    if (src == NULL) {
        src = "";
    }
    size_t i = 0U;
    while (i + 1U < cap && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

static const char *ffi_status_text(int status) {
    if (status < (int)FCI_ERR_UNSUP || status > (int)FCI_OK) {
        return "unknown error";
    }
    return fci_status_str((fci_status_t)status);
}

static const char *ffi_nonempty(const char *s) {
    return (s != NULL && s[0] != '\0') ? s : NULL;
}

static int ffi_result_error(fastci_ffi_ccache_result_t *result, fci_status_t status,
                            const char *message) {
    result->status = (int32_t)status;
    ffi_copy_text(result->status_text, sizeof result->status_text,
                  ffi_status_text((int)status));
    const char *msg = (message != NULL && message[0] != '\0')
                          ? message
                          : ffi_status_text((int)status);
    ffi_copy_text(result->error, sizeof result->error, msg);
    return (int)status;
}

static void ffi_fill_opts(fci_ccache_opts_t *cc, const fastci_ffi_ccache_opts_t *pub) {
    memset(cc, 0, sizeof *cc);
    if (pub == NULL) {
        return;
    }
    cc->cache_dir = ffi_nonempty(pub->cache_dir);
    cc->remote_url = ffi_nonempty(pub->remote_url);
    cc->remote_token = ffi_nonempty(pub->remote_token);
    cc->remote_sign_key = ffi_nonempty(pub->remote_sign_key);
    cc->remote_read_only = pub->remote_read_only != 0;
    cc->verbose = pub->verbose != 0;
    cc->disabled = pub->disabled != 0;
    if (pub->verify_mode >= 0 && pub->verify_mode <= 2) {
        cc->has_verify_inputs = true;
        cc->verify_inputs = (fci_statcache_verify_t)pub->verify_mode;
    }
}

static void ffi_flat_opts(fastci_ffi_ccache_opts_t *pub,
                          const char *cache_dir,
                          const char *remote_url,
                          const char *remote_token,
                          const char *remote_sign_key,
                          int remote_read_only,
                          int verify_mode,
                          int verbose,
                          int disabled) {
    memset(pub, 0, sizeof *pub);
    pub->struct_size = (uint32_t)sizeof *pub;
    pub->cache_dir = cache_dir;
    pub->remote_url = remote_url;
    pub->remote_token = remote_token;
    pub->remote_sign_key = remote_sign_key;
    pub->remote_read_only = (int32_t)remote_read_only;
    pub->verify_mode = (int32_t)verify_mode;
    pub->verbose = (int32_t)verbose;
    pub->disabled = (int32_t)disabled;
}

static int ffi_buf_reserve(ffi_buf_t *b, size_t extra) {
    if (b->oom) {
        return 0;
    }
    if (b->len >= SIZE_MAX || extra > SIZE_MAX - b->len - 1U) {
        b->oom = 1;
        return 0;
    }
    size_t need = b->len + extra + 1U;
    if (need <= b->cap) {
        return 1;
    }
    size_t ncap = b->cap != 0U ? b->cap : 256U;
    while (ncap < need) {
        if (ncap > SIZE_MAX / 2U) {
            ncap = need;
            break;
        }
        ncap *= 2U;
    }
    char *grown = (char *)realloc(b->data, ncap);
    if (grown == NULL) {
        b->oom = 1;
        return 0;
    }
    b->data = grown;
    b->cap = ncap;
    return 1;
}

static void ffi_buf_putc(ffi_buf_t *b, char c) {
    if (!ffi_buf_reserve(b, 1U)) {
        return;
    }
    b->data[b->len++] = c;
    b->data[b->len] = '\0';
}

static void ffi_buf_putn(ffi_buf_t *b, const char *s, size_t n) {
    if (n == 0U || !ffi_buf_reserve(b, n)) {
        return;
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

static void ffi_buf_puts(ffi_buf_t *b, const char *s) {
    if (s != NULL) {
        ffi_buf_putn(b, s, strlen(s));
    }
}

static void ffi_buf_free(ffi_buf_t *b) {
    free(b->data);
    b->data = NULL;
    b->len = 0U;
    b->cap = 0U;
    b->oom = 0;
}

/* Returns the length (2..4) of a valid UTF-8 sequence at s, or 0 if invalid. */
static size_t ffi_utf8_len(const unsigned char *s, size_t avail) {
    unsigned char c0 = s[0];
    if (c0 >= 0xC2U && c0 <= 0xDFU) {
        if (avail >= 2U && (s[1] & 0xC0U) == 0x80U) {
            return 2U;
        }
        return 0U;
    }
    if (c0 >= 0xE0U && c0 <= 0xEFU) {
        if (avail < 3U) {
            return 0U;
        }
        unsigned char c1 = s[1];
        unsigned char c2 = s[2];
        if ((c1 & 0xC0U) != 0x80U || (c2 & 0xC0U) != 0x80U) {
            return 0U;
        }
        if (c0 == 0xE0U && c1 < 0xA0U) {
            return 0U;
        }
        if (c0 == 0xEDU && c1 >= 0xA0U) {
            return 0U; /* UTF-16 surrogate range */
        }
        return 3U;
    }
    if (c0 >= 0xF0U && c0 <= 0xF4U) {
        if (avail < 4U) {
            return 0U;
        }
        unsigned char c1 = s[1];
        unsigned char c2 = s[2];
        unsigned char c3 = s[3];
        if ((c1 & 0xC0U) != 0x80U || (c2 & 0xC0U) != 0x80U ||
            (c3 & 0xC0U) != 0x80U) {
            return 0U;
        }
        if (c0 == 0xF0U && c1 < 0x90U) {
            return 0U;
        }
        if (c0 == 0xF4U && c1 > 0x8FU) {
            return 0U;
        }
        return 4U;
    }
    return 0U;
}

static void ffi_buf_put_u_escape(ffi_buf_t *b, unsigned char c) {
    char esc[7];
    (void)snprintf(esc, sizeof esc, "\\u%04x", (unsigned int)c);
    ffi_buf_puts(b, esc);
}

static void ffi_buf_put_json_string(ffi_buf_t *b, const char *s) {
    ffi_buf_putc(b, '"');
    if (s != NULL) {
        const unsigned char *p = (const unsigned char *)s;
        size_t n = strlen(s);
        size_t i = 0U;
        while (i < n && !b->oom) {
            unsigned char c = p[i];
            switch (c) {
                case '"':  ffi_buf_puts(b, "\\\""); ++i; break;
                case '\\': ffi_buf_puts(b, "\\\\"); ++i; break;
                case '\b': ffi_buf_puts(b, "\\b"); ++i; break;
                case '\f': ffi_buf_puts(b, "\\f"); ++i; break;
                case '\n': ffi_buf_puts(b, "\\n"); ++i; break;
                case '\r': ffi_buf_puts(b, "\\r"); ++i; break;
                case '\t': ffi_buf_puts(b, "\\t"); ++i; break;
                default:
                    if (c < 0x20U) {
                        ffi_buf_put_u_escape(b, c);
                        ++i;
                    } else if (c < 0x80U) {
                        ffi_buf_putc(b, (char)c);
                        ++i;
                    } else {
                        size_t seq = ffi_utf8_len(p + i, n - i);
                        if (seq > 0U) {
                            ffi_buf_putn(b, (const char *)(p + i), seq);
                            i += seq;
                        } else {
                            ffi_buf_put_u_escape(b, c);
                            ++i;
                        }
                    }
                    break;
            }
        }
    }
    ffi_buf_putc(b, '"');
}

static void ffi_buf_put_u64(ffi_buf_t *b, uint64_t value) {
    char tmp[32];
    (void)snprintf(tmp, sizeof tmp, "%llu", (unsigned long long)value);
    ffi_buf_puts(b, tmp);
}

static void ffi_buf_put_i64(ffi_buf_t *b, int64_t value) {
    char tmp[32];
    (void)snprintf(tmp, sizeof tmp, "%lld", (long long)value);
    ffi_buf_puts(b, tmp);
}

static void ffi_buf_put_bool(ffi_buf_t *b, bool value) {
    ffi_buf_puts(b, value ? "true" : "false");
}

static void ffi_buf_put_u64_field(ffi_buf_t *b, const char *name, uint64_t value,
                                  bool comma) {
    ffi_buf_puts(b, comma ? ",\"" : "\"");
    ffi_buf_puts(b, name);
    ffi_buf_puts(b, "\":");
    ffi_buf_put_u64(b, value);
}

static void ffi_buf_put_bool_field(ffi_buf_t *b, const char *name, bool value,
                                   bool comma) {
    ffi_buf_puts(b, comma ? ",\"" : "\"");
    ffi_buf_puts(b, name);
    ffi_buf_puts(b, "\":");
    ffi_buf_put_bool(b, value);
}

static void ffi_buf_put_string_field(ffi_buf_t *b, const char *name,
                                     const char *value, bool comma) {
    ffi_buf_puts(b, comma ? ",\"" : "\"");
    ffi_buf_puts(b, name);
    ffi_buf_puts(b, "\":");
    ffi_buf_put_json_string(b, value != NULL ? value : "");
}

static void ffi_serialize_exec(const fastci_ffi_ccache_result_t *r, ffi_buf_t *b) {
    ffi_buf_puts(b, "{\"status\":");
    ffi_buf_put_i64(b, (int64_t)r->status);
    ffi_buf_puts(b, ",\"status_text\":");
    ffi_buf_put_json_string(b, r->status_text);
    ffi_buf_puts(b, ",\"error\":");
    ffi_buf_put_json_string(b, r->error);
    ffi_buf_put_bool_field(b, "cache_hit", r->cache_hit != 0U, true);
    ffi_buf_put_bool_field(b, "remote_hit", r->remote_hit != 0U, true);
    ffi_buf_put_bool_field(b, "distributed", r->distributed != 0U, true);
    ffi_buf_put_bool_field(b, "cacheable", r->cacheable != 0U, true);
    ffi_buf_puts(b, ",\"exit_code\":");
    ffi_buf_put_i64(b, (int64_t)r->exit_code);
    ffi_buf_put_u64_field(b, "total_ns", r->total_ns, true);
    ffi_buf_put_u64_field(b, "scan_ns", r->scan_ns, true);
    ffi_buf_put_u64_field(b, "exec_ns", r->exec_ns, true);
    ffi_buf_put_u64_field(b, "headers_hashed", r->headers_hashed, true);
    ffi_buf_put_string_field(b, "tool_kind", r->tool_kind, true);
    ffi_buf_put_string_field(b, "key_hex", r->key_hex, true);
    ffi_buf_put_string_field(b, "reason", r->reason, true);
    ffi_buf_puts(b, "}");
}

static void ffi_serialize_summary(const fastci_ffi_ccache_summary_t *r, ffi_buf_t *b) {
    ffi_buf_puts(b, "{\"status\":");
    ffi_buf_put_i64(b, (int64_t)r->status);
    ffi_buf_puts(b, ",\"status_text\":");
    ffi_buf_put_json_string(b, r->status_text);
    ffi_buf_puts(b, ",\"error\":");
    ffi_buf_put_json_string(b, r->error);
    ffi_buf_put_u64_field(b, "calls", r->calls, true);
    ffi_buf_put_u64_field(b, "hits", r->hits, true);
    ffi_buf_put_u64_field(b, "remote_hits", r->remote_hits, true);
    ffi_buf_put_u64_field(b, "misses", r->misses, true);
    ffi_buf_put_u64_field(b, "uncacheable", r->uncacheable, true);
    ffi_buf_put_u64_field(b, "failed", r->failed, true);
    ffi_buf_put_u64_field(b, "miss_exec_ns", r->miss_exec_ns, true);
    ffi_buf_put_u64_field(b, "hit_total_ns", r->hit_total_ns, true);
    ffi_buf_put_u64_field(b, "direct_exec_ns", r->direct_exec_ns, true);
    ffi_buf_puts(b, ",\"top_reasons\":[");
    uint32_t count = r->reason_count;
    if (count > 8U) {
        count = 8U;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        if (i > 0U) {
            ffi_buf_putc(b, ',');
        }
        ffi_buf_puts(b, "{\"reason\":");
        ffi_buf_put_json_string(b, r->top_reasons[i].reason);
        ffi_buf_puts(b, ",\"count\":");
        ffi_buf_put_u64(b, r->top_reasons[i].count);
        ffi_buf_puts(b, "}");
    }
    ffi_buf_puts(b, "]}");
}

static int ffi_copy_json_buffer(ffi_buf_t *b, int status, char *dst, size_t cap) {
    if (dst == NULL || cap == 0U) {
        ffi_buf_free(b);
        return (int)FCI_ERR_INVAL;
    }
    if (b->oom) {
        ffi_buf_free(b);
        if (dst != NULL && cap > 0U) {
            int n = snprintf(dst, cap,
                             "{\"status\":-1,\"status_text\":\"out of memory\","
                             "\"error\":\"out of memory\"}");
            if (n < 0 || (size_t)n >= cap) {
                dst[0] = '\0';
            }
        }
        return (int)FCI_ERR_NOMEM;
    }
    if (b->len < cap) {
        memcpy(dst, b->data, b->len + 1U);
        ffi_buf_free(b);
        return status;
    }
    uint64_t required = (uint64_t)b->len + 1U;
    ffi_buf_free(b);
    if (dst != NULL && cap > 0U) {
        ffi_buf_t eb;
        memset(&eb, 0, sizeof eb);
        ffi_buf_puts(&eb,
                     "{\"status\":-8,\"status_text\":\"resource limit exceeded\","
                     "\"error\":\"result buffer too small\",\"required_cap\":");
        ffi_buf_put_u64(&eb, required);
        ffi_buf_puts(&eb, ",\"truncated\":true}");
        if (!eb.oom && eb.len < cap) {
            memcpy(dst, eb.data, eb.len + 1U);
        } else {
            dst[0] = '\0';
        }
        ffi_buf_free(&eb);
    }
    return (int)FCI_ERR_LIMIT;
}

static int ffi_buf_to_heap(ffi_buf_t *b, int status, char **out_json,
                           size_t *out_len) {
    if (out_json == NULL) {
        ffi_buf_free(b);
        return (int)FCI_ERR_INVAL;
    }
    if (b->oom || b->data == NULL) {
        ffi_buf_free(b);
        return (int)FCI_ERR_NOMEM;
    }
    *out_json = b->data;
    if (out_len != NULL) {
        *out_len = b->len;
    }
    return status;
}

uint32_t fastci_ffi_abi_version(void) { return (uint32_t)FASTCI_FFI_ABI_VERSION; }

const char *fastci_ffi_version(void) { return FCI_VERSION_STRING; }

const char *fastci_ffi_default_cache_dir(void) { return fci_ccache_default_cache_dir(); }

const char *fastci_ffi_status_str(int status) { return ffi_status_text(status); }

void fastci_ffi_free(void *ptr) { free(ptr); }

void fastci_ffi_ccache_opts_init(fastci_ffi_ccache_opts_t *opts) {
    if (opts == NULL) {
        return;
    }
    memset(opts, 0, sizeof *opts);
    opts->struct_size = (uint32_t)sizeof *opts;
    opts->verify_mode = (int32_t)FASTCI_FFI_VERIFY_DEFAULT;
}

int fastci_ffi_ccache_exec_ex(const fastci_ffi_ccache_opts_t *opts,
                              int argc,
                              const char *const *argv,
                              fastci_ffi_ccache_result_t *result) {
    if (result == NULL) {
        return (int)FCI_ERR_INVAL;
    }
    memset(result, 0, sizeof *result);
    fci_ccache_opts_t cc;
    memset(&cc, 0, sizeof cc);
    if (opts != NULL) {
        if (opts->struct_size < (uint32_t)sizeof(fastci_ffi_ccache_opts_t)) {
            return ffi_result_error(result, FCI_ERR_INVAL,
                                    "opts.struct_size is smaller than fastci_ffi_ccache_opts_t");
        }
        if (opts->verify_mode < -1 || opts->verify_mode > 2) {
            return ffi_result_error(result, FCI_ERR_INVAL,
                                    "verify_mode must be -1, 0, 1, or 2");
        }
        ffi_fill_opts(&cc, opts);
    }
    if (argc <= 0 || argv == NULL) {
        return ffi_result_error(result, FCI_ERR_INVAL, "command argv is empty");
    }
    if (argc > FASTCI_FFI_MAX_ARGC) {
        return ffi_result_error(result, FCI_ERR_INVAL,
                                "command argv has too many arguments");
    }
    for (int i = 0; i < argc; ++i) {
        if (argv[i] == NULL) {
            return ffi_result_error(result, FCI_ERR_INVAL,
                                    "command argv contains a NULL entry");
        }
    }

    fci_ccache_stats_t stats;
    fci_err_t err;
    memset(&stats, 0, sizeof stats);
    fci_err_clear(&err);
    fci_status_t st = fci_ccache_exec(&cc, argv, (size_t)argc, &stats, &err);

    result->status = (int32_t)st;
    ffi_copy_text(result->status_text, sizeof result->status_text,
                  ffi_status_text((int)st));
    result->exit_code = (int32_t)stats.exit_code;
    result->cache_hit = stats.cache_hit ? 1U : 0U;
    result->remote_hit = stats.remote_hit ? 1U : 0U;
    result->distributed = stats.distributed ? 1U : 0U;
    result->cacheable = stats.cacheable ? 1U : 0U;
    result->reserved = 0U;
    result->headers_hashed = (uint64_t)stats.headers_hashed;
    result->total_ns = stats.total_ns;
    result->scan_ns = stats.scan_ns;
    result->exec_ns = stats.exec_ns;
    ffi_copy_text(result->tool_kind, sizeof result->tool_kind, stats.tool_kind);
    ffi_copy_text(result->key_hex, sizeof result->key_hex, stats.key_hex);
    ffi_copy_text(result->reason, sizeof result->reason, stats.reason);
    ffi_copy_text(result->error, sizeof result->error,
                  st == FCI_OK
                      ? ""
                      : (err.msg[0] != '\0' ? err.msg : ffi_status_text((int)st)));
    return (int)st;
}

int fastci_ffi_ccache_summary_ex(const char *cache_dir,
                                 fastci_ffi_ccache_summary_t *result) {
    if (result == NULL) {
        return (int)FCI_ERR_INVAL;
    }
    memset(result, 0, sizeof *result);
    fci_ccache_summary_t summary;
    fci_err_t err;
    memset(&summary, 0, sizeof summary);
    fci_err_clear(&err);
    const char *dir = ffi_nonempty(cache_dir);
    fci_status_t st = fci_ccache_summary(dir, &summary, &err);

    result->status = (int32_t)st;
    ffi_copy_text(result->status_text, sizeof result->status_text,
                  ffi_status_text((int)st));
    ffi_copy_text(result->error, sizeof result->error,
                  st == FCI_OK
                      ? ""
                      : (err.msg[0] != '\0' ? err.msg : ffi_status_text((int)st)));
    result->calls = summary.calls;
    result->hits = summary.hits;
    result->remote_hits = summary.remote_hits;
    result->misses = summary.misses;
    result->uncacheable = summary.uncacheable;
    result->failed = summary.failed;
    result->miss_exec_ns = summary.miss_exec_ns;
    result->hit_total_ns = summary.hit_total_ns;
    result->direct_exec_ns = summary.direct_exec_ns;
    size_t count = summary.top_reason_count;
    if (count > 8U) {
        count = 8U;
    }
    result->reason_count = (uint32_t)count;
    for (size_t i = 0U; i < count; ++i) {
        ffi_copy_text(result->top_reasons[i].reason,
                      sizeof result->top_reasons[i].reason,
                      summary.top_reasons[i]);
        result->top_reasons[i].count = summary.top_reason_counts[i];
    }
    return (int)st;
}

int fastci_ffi_ccache_exec(const char *cache_dir,
                           const char *remote_url,
                           const char *remote_token,
                           const char *remote_sign_key,
                           int remote_read_only,
                           int verify_mode,
                           int verbose,
                           int disabled,
                           int argc,
                           const char *const *argv,
                           char *result_json,
                           size_t result_cap) {
    if (result_json == NULL || result_cap == 0U) {
        return (int)FCI_ERR_INVAL;
    }
    result_json[0] = '\0';
    fastci_ffi_ccache_opts_t pub;
    ffi_flat_opts(&pub, cache_dir, remote_url, remote_token, remote_sign_key,
                  remote_read_only, verify_mode, verbose, disabled);
    fastci_ffi_ccache_result_t result;
    int rc = fastci_ffi_ccache_exec_ex(&pub, argc, argv, &result);
    ffi_buf_t b;
    memset(&b, 0, sizeof b);
    ffi_serialize_exec(&result, &b);
    return ffi_copy_json_buffer(&b, rc, result_json, result_cap);
}

int fastci_ffi_ccache_summary(const char *cache_dir,
                              char *result_json,
                              size_t result_cap) {
    if (result_json == NULL || result_cap == 0U) {
        return (int)FCI_ERR_INVAL;
    }
    result_json[0] = '\0';
    fastci_ffi_ccache_summary_t result;
    int rc = fastci_ffi_ccache_summary_ex(cache_dir, &result);
    ffi_buf_t b;
    memset(&b, 0, sizeof b);
    ffi_serialize_summary(&result, &b);
    return ffi_copy_json_buffer(&b, rc, result_json, result_cap);
}

int fastci_ffi_ccache_exec_json(const char *cache_dir,
                                const char *remote_url,
                                const char *remote_token,
                                const char *remote_sign_key,
                                int remote_read_only,
                                int verify_mode,
                                int verbose,
                                int disabled,
                                int argc,
                                const char *const *argv,
                                char **result_json,
                                size_t *result_len) {
    if (result_json == NULL) {
        return (int)FCI_ERR_INVAL;
    }
    *result_json = NULL;
    if (result_len != NULL) {
        *result_len = 0U;
    }
    fastci_ffi_ccache_opts_t pub;
    ffi_flat_opts(&pub, cache_dir, remote_url, remote_token, remote_sign_key,
                  remote_read_only, verify_mode, verbose, disabled);
    fastci_ffi_ccache_result_t result;
    int rc = fastci_ffi_ccache_exec_ex(&pub, argc, argv, &result);
    ffi_buf_t b;
    memset(&b, 0, sizeof b);
    ffi_serialize_exec(&result, &b);
    return ffi_buf_to_heap(&b, rc, result_json, result_len);
}

int fastci_ffi_ccache_summary_json(const char *cache_dir,
                                   char **result_json,
                                   size_t *result_len) {
    if (result_json == NULL) {
        return (int)FCI_ERR_INVAL;
    }
    *result_json = NULL;
    if (result_len != NULL) {
        *result_len = 0U;
    }
    fastci_ffi_ccache_summary_t result;
    int rc = fastci_ffi_ccache_summary_ex(cache_dir, &result);
    ffi_buf_t b;
    memset(&b, 0, sizeof b);
    ffi_serialize_summary(&result, &b);
    return ffi_buf_to_heap(&b, rc, result_json, result_len);
}
