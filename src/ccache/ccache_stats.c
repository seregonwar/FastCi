/* FastCi - Compiler-cache statistics log (append, summary, reset).
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "ccache_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Statistics (`fastci stats`) ----
 * One tab-separated record per call is appended to <cache_dir>/stats.log:
 *   v1 <result> <tool_kind> <exec_ns> <total_ns> <reason>
 * result: hit | rhit | miss | direct | fail. Appends are single OS writes in append mode,
 * so parallel compiles never corrupt each other's records. */
#define FCI_STATS_FILE "stats.log"
#define FCI_STATS_MAX_BYTES (256U * 1024U * 1024U)

/* The cap is overridable for tests/operators; values outside [1 KiB, 256 MiB]
 * fall back to the default so a typo cannot disable the bound. */
static uint64_t stats_max_bytes(void) {
    const char *ev = fci_getenv("FASTCI_STATS_MAX_BYTES");
    if (ev != NULL && ev[0] != '\0') {
        char *end = NULL;
        unsigned long long v = strtoull(ev, &end, 10);
        if (end != ev && *end == '\0' && v >= 1024ULL && v <= FCI_STATS_MAX_BYTES) {
            return (uint64_t)v;
        }
    }
    return FCI_STATS_MAX_BYTES;
}

void ccache_stats_record(const fci_ccache_opts_t *opts, const fci_ccache_stats_t *s) {
    const char *ev = fci_getenv("FASTCI_STATS");
    if (ev != NULL && strcmp(ev, "0") == 0) {
        return;
    }
    const char *result = s->exit_code != 0 ? "fail"
                       : !s->cacheable     ? "direct"
                       : s->remote_hit     ? "rhit"
                       : s->cache_hit      ? "hit"
                                           : "miss";
    char reason[sizeof(s->reason)];
    (void)snprintf(reason, sizeof(reason), "%s",
                   (!s->cacheable && s->reason[0] == '\0') ? "unsupported invocation" : s->reason);
    for (char *p = reason; *p != '\0'; ++p) {
        if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' ';
    }
    char line[256];
    int  n = snprintf(line, sizeof(line), "v1\t%s\t%s\t%llu\t%llu\t%s\n", result,
                      s->tool_kind[0] != '\0' ? s->tool_kind : "direct",
                      (unsigned long long)s->exec_ns, (unsigned long long)s->total_ns, reason);
    if (n <= 0 || (size_t)n >= sizeof(line)) {
        return;
    }
    char path[FCI_MAX_PATH];
    if (fci_path_join(path, sizeof(path), ccache_resolve_cache_dir(opts), FCI_STATS_FILE) != FCI_OK) {
        return;
    }
    /* Never let the append-only log grow past the cap: the summary reads at
     * most stats_max_bytes() from the start, so older entries would also hide
     * every new call. Checking size on the open handle avoids an extra stat(). */
    fci_err_t e;
    fci_err_clear(&e);
    (void)fci_append_file_bounded(path, line, (size_t)n, stats_max_bytes(), &e); /* statistics never fail a build */
}

static uint64_t parse_u64(const char *p, const char *end) {
    uint64_t v = 0;
    for (; p < end && *p >= '0' && *p <= '9'; ++p) {
        v = v * 10U + (uint64_t)(*p - '0');
    }
    return v;
}

static void summary_count_reason(const char *r, size_t len,
                                 char (*names)[64], uint64_t *counts, size_t *used, size_t cap) {
    if (len == 0U) return;
    if (len >= 64U) len = 63U;
    for (size_t i = 0; i < *used; ++i) {
        if (strlen(names[i]) == len && memcmp(names[i], r, len) == 0) {
            counts[i]++;
            return;
        }
    }
    if (*used < cap) {
        memcpy(names[*used], r, len);
        names[*used][len] = '\0';
        counts[*used]     = 1U;
        (*used)++;
    }
}

static fci_ccache_tool_stats_t *summary_tool_entry(fci_ccache_summary_t *out,
                                                   const char *tool, size_t len) {
    if (tool == NULL || len == 0U) {
        tool = "direct";
        len  = 6U;
    }
    if (len >= sizeof(out->tools[0].tool)) {
        len = sizeof(out->tools[0].tool) - 1U;
    }
    for (size_t i = 0U; i < out->tool_count; ++i) {
        if (strlen(out->tools[i].tool) == len &&
            memcmp(out->tools[i].tool, tool, len) == 0) {
            return &out->tools[i];
        }
    }
    if (out->tool_count >= FCI_CCACHE_MAX_TOOLS) {
        return NULL;
    }
    fci_ccache_tool_stats_t *ts = &out->tools[out->tool_count++];
    memset(ts, 0, sizeof(*ts));
    memcpy(ts->tool, tool, len);
    ts->tool[len] = '\0';
    return ts;
}

fci_status_t fci_ccache_summary(const char *cache_dir, fci_ccache_summary_t *out, fci_err_t *err) {
    if (out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid stats arguments");
    }
    memset(out, 0, sizeof(*out));
    char path[FCI_MAX_PATH];
    fci_status_t st = fci_path_join(path, sizeof(path),
                                    cache_dir != NULL ? cache_dir : ccache_resolve_cache_dir(NULL),
                                    FCI_STATS_FILE);
    if (st != FCI_OK) {
        return fci_err_set(err, st, "stats path too long");
    }
    if (!fci_file_exists(path)) {
        return FCI_OK; /* nothing recorded yet */
    }
    uint8_t *data = NULL;
    size_t   len  = 0;
    st = fci_read_file(path, (size_t)stats_max_bytes(), &data, &len, err);
    if (st != FCI_OK) {
        return st;
    }

    enum { REASON_CAP = 64 };
    char     names[REASON_CAP][64];
    uint64_t counts[REASON_CAP];
    size_t   used = 0;

    const char *p   = (const char *)data;
    const char *end = p + len;
    while (p < end) {
        const char *eol = memchr(p, '\n', (size_t)(end - p));
        if (eol == NULL) break; /* a record still being written */
        const char *f[6];
        const char *fe[6];
        size_t      nf = 0;
        const char *q  = p;
        while (nf < 6U && q <= eol) {
            const char *t = q;
            while (t < eol && *t != '\t') ++t;
            f[nf]  = q;
            fe[nf] = t;
            ++nf;
            q = t + 1;
            if (t == eol) break;
        }
        if (nf >= 5U && (size_t)(fe[0] - f[0]) == 2U && memcmp(f[0], "v1", 2U) == 0) {
            size_t      rl    = (size_t)(fe[1] - f[1]);
            uint64_t    exec  = parse_u64(f[3], fe[3]);
            uint64_t    total = parse_u64(f[4], fe[4]);
            out->calls++;
            fci_ccache_tool_stats_t *ts =
                summary_tool_entry(out, f[2], (size_t)(fe[2] - f[2]));
            if (ts != NULL) {
                ts->calls++;
            }
            if (rl == 3U && memcmp(f[1], "hit", 3U) == 0) {
                out->hits++;
                out->hit_total_ns += total;
                if (ts != NULL) {
                    ts->hits++;
                    ts->hit_total_ns += total;
                }
            } else if (rl == 4U && memcmp(f[1], "rhit", 4U) == 0) {
                out->remote_hits++;
                out->hit_total_ns += total;
                if (ts != NULL) {
                    ts->remote_hits++;
                    ts->hit_total_ns += total;
                }
            } else if (rl == 4U && memcmp(f[1], "miss", 4U) == 0) {
                out->misses++;
                out->miss_exec_ns += exec;
                if (ts != NULL) {
                    ts->misses++;
                    ts->miss_exec_ns += exec;
                }
            } else if (rl == 6U && memcmp(f[1], "direct", 6U) == 0) {
                out->uncacheable++;
                out->direct_exec_ns += exec;
                if (ts != NULL) {
                    ts->uncacheable++;
                    ts->direct_exec_ns += exec;
                }
                if (nf >= 6U) {
                    summary_count_reason(f[5], (size_t)(fe[5] - f[5]), names, counts,
                                         &used, REASON_CAP);
                }
            } else if (rl == 4U && memcmp(f[1], "fail", 4U) == 0) {
                out->failed++;
                if (ts != NULL) {
                    ts->failed++;
                }
            }
        }
        p = eol + 1;
    }
    free(data);

    /* Keep the most frequent reasons, highest first. */
    size_t keep = sizeof(out->top_reason_counts) / sizeof(out->top_reason_counts[0]);
    for (size_t k = 0; k < keep && k < used; ++k) {
        size_t best = k;
        for (size_t i = k + 1U; i < used; ++i) {
            if (counts[i] > counts[best]) best = i;
        }
        if (best != k) {
            char     tn[64];
            uint64_t tc = counts[k];
            memcpy(tn, names[k], sizeof(tn));
            memcpy(names[k], names[best], sizeof(tn));
            memcpy(names[best], tn, sizeof(tn));
            counts[k]    = counts[best];
            counts[best] = tc;
        }
        memcpy(out->top_reasons[k], names[k], sizeof(out->top_reasons[k]));
        out->top_reason_counts[k] = counts[k];
        out->top_reason_count     = k + 1U;
    }

    /* Deterministic per-tool order: calls descending, then tool name ascending. */
    for (size_t i = 1U; i < out->tool_count; ++i) {
        fci_ccache_tool_stats_t key = out->tools[i];
        size_t j = i;
        while (j > 0U &&
               (out->tools[j - 1U].calls < key.calls ||
                (out->tools[j - 1U].calls == key.calls &&
                 strcmp(out->tools[j - 1U].tool, key.tool) > 0))) {
            out->tools[j] = out->tools[j - 1U];
            --j;
        }
        out->tools[j] = key;
    }
    return FCI_OK;
}

fci_status_t fci_ccache_stats_zero(const char *cache_dir, fci_err_t *err) {
    char path[FCI_MAX_PATH];
    fci_status_t st = fci_path_join(path, sizeof(path),
                                    cache_dir != NULL ? cache_dir : ccache_resolve_cache_dir(NULL),
                                    FCI_STATS_FILE);
    if (st != FCI_OK) {
        return fci_err_set(err, st, "stats path too long");
    }
    if (fci_file_exists(path) && fci_remove_file(path) != FCI_OK) {
        return fci_err_set(err, FCI_ERR_IO, "cannot reset %s", path);
    }
    return FCI_OK;
}
