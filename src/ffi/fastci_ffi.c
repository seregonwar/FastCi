/* FastCi - C ABI implementation for native FFI integrations.
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/ffi.h"

#include "fastci/ccache.h"
#include "fastci/err.h"
#include "fastci/statcache.h"
#include "fastci/types.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    char  *buf;
    size_t cap;
    size_t len;
    int    overflow;
} ffi_writer_t;

static void ffi_writer_init(ffi_writer_t *w, char *buf, size_t cap) {
    w->buf = buf;
    w->cap = cap;
    w->len = 0U;
    w->overflow = 0;
    if (buf != NULL && cap > 0U) buf[0] = '\0';
}

static void ffi_putc(ffi_writer_t *w, char c) {
    if (w->buf == NULL || w->cap == 0U) return;
    if (w->len + 1U >= w->cap) {
        w->overflow = 1;
        return;
    }
    w->buf[w->len++] = c;
    w->buf[w->len] = '\0';
}

static void ffi_puts(ffi_writer_t *w, const char *s) {
    if (s == NULL) s = "";
    while (*s != '\0') ffi_putc(w, *s++);
}

static void ffi_put_json_string(ffi_writer_t *w, const char *s) {
    ffi_putc(w, '"');
    if (s != NULL) {
        for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
            unsigned char c = *p;
            switch (c) {
                case '"':  ffi_puts(w, "\\\""); break;
                case '\\': ffi_puts(w, "\\\\"); break;
                case '\b': ffi_puts(w, "\\b"); break;
                case '\f': ffi_puts(w, "\\f"); break;
                case '\n': ffi_puts(w, "\\n"); break;
                case '\r': ffi_puts(w, "\\r"); break;
                case '\t': ffi_puts(w, "\\t"); break;
                default:
                    if (c < 0x20U) {
                        char esc[7];
                        (void)snprintf(esc, sizeof esc, "\\u%04x", (unsigned int)c);
                        ffi_puts(w, esc);
                    } else {
                        ffi_putc(w, (char)c);
                    }
                    break;
            }
        }
    }
    ffi_putc(w, '"');
}

static void ffi_put_u64(ffi_writer_t *w, uint64_t value) {
    char tmp[32];
    (void)snprintf(tmp, sizeof tmp, "%llu", (unsigned long long)value);
    ffi_puts(w, tmp);
}

static void ffi_put_i64(ffi_writer_t *w, int64_t value) {
    char tmp[32];
    (void)snprintf(tmp, sizeof tmp, "%lld", (long long)value);
    ffi_puts(w, tmp);
}

static void ffi_put_bool(ffi_writer_t *w, bool value) {
    ffi_puts(w, value ? "true" : "false");
}

static void ffi_put_u64_field(ffi_writer_t *w, const char *name, uint64_t value, bool comma) {
    ffi_puts(w, comma ? ",\"" : "\"");
    ffi_puts(w, name);
    ffi_puts(w, "\":");
    ffi_put_u64(w, value);
}

static void ffi_put_bool_field(ffi_writer_t *w, const char *name, bool value, bool comma) {
    ffi_puts(w, comma ? ",\"" : "\"");
    ffi_puts(w, name);
    ffi_puts(w, "\":");
    ffi_put_bool(w, value);
}

static void ffi_put_string_field(ffi_writer_t *w, const char *name, const char *value, bool comma) {
    ffi_puts(w, comma ? ",\"" : "\"");
    ffi_puts(w, name);
    ffi_puts(w, "\":");
    ffi_put_json_string(w, value != NULL ? value : "");
}

const char *fastci_ffi_version(void) { return FCI_VERSION_STRING; }

const char *fastci_ffi_default_cache_dir(void) { return fci_ccache_default_cache_dir(); }

const char *fastci_ffi_status_str(int status) { return fci_status_str((fci_status_t)status); }

int fastci_ffi_ccache_exec(
    const char *cache_dir,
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
    ffi_writer_t w;
    fci_ccache_opts_t opts;
    fci_ccache_stats_t stats;
    fci_err_t err;

    ffi_writer_init(&w, result_json, result_cap);
    memset(&opts, 0, sizeof opts);
    memset(&stats, 0, sizeof stats);
    fci_err_clear(&err);

    if (argv == NULL || argc <= 0) {
        fci_err_set(&err, FCI_ERR_INVAL, "command argv is empty");
        ffi_puts(&w, "{\"status\":");
        ffi_put_i64(&w, (int64_t)FCI_ERR_INVAL);
        ffi_puts(&w, ",\"status_text\":");
        ffi_put_json_string(&w, fci_status_str(FCI_ERR_INVAL));
        ffi_puts(&w, ",\"error\":");
        ffi_put_json_string(&w, err.msg);
        ffi_puts(&w, "}");
        return (int)FCI_ERR_INVAL;
    }

    opts.cache_dir = (cache_dir != NULL && cache_dir[0] != '\0') ? cache_dir : NULL;
    opts.remote_url = (remote_url != NULL && remote_url[0] != '\0') ? remote_url : NULL;
    opts.remote_token = (remote_token != NULL && remote_token[0] != '\0') ? remote_token : NULL;
    opts.remote_sign_key = (remote_sign_key != NULL && remote_sign_key[0] != '\0') ? remote_sign_key : NULL;
    opts.remote_read_only = remote_read_only != 0;
    opts.verbose = verbose != 0;
    opts.disabled = disabled != 0;
    if (verify_mode >= 0 && verify_mode <= 2) {
        opts.has_verify_inputs = true;
        opts.verify_inputs = (fci_statcache_verify_t)verify_mode;
    }

    fci_status_t status = fci_ccache_exec(&opts, argv, (size_t)argc, &stats, &err);

    ffi_puts(&w, "{\"status\":");
    ffi_put_i64(&w, (int64_t)status);
    ffi_puts(&w, ",\"status_text\":");
    ffi_put_json_string(&w, fci_status_str(status));
    ffi_puts(&w, ",\"error\":");
    ffi_put_json_string(&w, status == FCI_OK ? "" : err.msg);
    ffi_put_bool_field(&w, "cache_hit", stats.cache_hit, true);
    ffi_put_bool_field(&w, "remote_hit", stats.remote_hit, true);
    ffi_put_bool_field(&w, "distributed", stats.distributed, true);
    ffi_put_bool_field(&w, "cacheable", stats.cacheable, true);
    ffi_puts(&w, ",\"exit_code\":");
    ffi_put_i64(&w, (int64_t)stats.exit_code);
    ffi_put_u64_field(&w, "total_ns", stats.total_ns, true);
    ffi_put_u64_field(&w, "scan_ns", stats.scan_ns, true);
    ffi_put_u64_field(&w, "exec_ns", stats.exec_ns, true);
    ffi_put_u64_field(&w, "headers_hashed", (uint64_t)stats.headers_hashed, true);
    ffi_put_string_field(&w, "tool_kind", stats.tool_kind, true);
    ffi_put_string_field(&w, "key_hex", stats.key_hex, true);
    ffi_put_string_field(&w, "reason", stats.reason, true);
    ffi_puts(&w, "}");
    return (int)status;
}

int fastci_ffi_ccache_summary(const char *cache_dir, char *result_json, size_t result_cap) {
    ffi_writer_t w;
    fci_ccache_summary_t summary;
    fci_err_t err;

    ffi_writer_init(&w, result_json, result_cap);
    memset(&summary, 0, sizeof summary);
    fci_err_clear(&err);

    fci_status_t status = fci_ccache_summary(cache_dir, &summary, &err);
    ffi_puts(&w, "{\"status\":");
    ffi_put_i64(&w, (int64_t)status);
    ffi_puts(&w, ",\"status_text\":");
    ffi_put_json_string(&w, fci_status_str(status));
    ffi_puts(&w, ",\"error\":");
    ffi_put_json_string(&w, status == FCI_OK ? "" : err.msg);
    ffi_put_u64_field(&w, "calls", summary.calls, true);
    ffi_put_u64_field(&w, "hits", summary.hits, true);
    ffi_put_u64_field(&w, "remote_hits", summary.remote_hits, true);
    ffi_put_u64_field(&w, "misses", summary.misses, true);
    ffi_put_u64_field(&w, "uncacheable", summary.uncacheable, true);
    ffi_put_u64_field(&w, "failed", summary.failed, true);
    ffi_put_u64_field(&w, "miss_exec_ns", summary.miss_exec_ns, true);
    ffi_put_u64_field(&w, "hit_total_ns", summary.hit_total_ns, true);
    ffi_put_u64_field(&w, "direct_exec_ns", summary.direct_exec_ns, true);
    ffi_puts(&w, ",\"top_reasons\":[");
    size_t count = summary.top_reason_count;
    if (count > 8U) count = 8U;
    for (size_t i = 0U; i < count; ++i) {
        if (i > 0U) ffi_puts(&w, ",");
        ffi_puts(&w, "{\"reason\":");
        ffi_put_json_string(&w, summary.top_reasons[i]);
        ffi_puts(&w, ",\"count\":");
        ffi_put_u64(&w, summary.top_reason_counts[i]);
        ffi_puts(&w, "}");
    }
    ffi_puts(&w, "]}");
    return (int)status;
}
