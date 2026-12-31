/* FastCi - Report exporters (sJson JSON, Chrome Trace, GitHub Actions YAML & Summary).
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_REPORT_H
#define FCI_REPORT_H

#include "fastci/cas.h"
#include "fastci/ccache.h"
#include "fastci/err.h"
#include "fastci/manifest.h"
#include "fastci/sched.h"
#include "fastci/types.h"

/* Serialize execution summary to structured JSON using sJson. */
fci_status_t fci_report_write_json(const char *path,
                                   const fci_pipeline_t *pipeline,
                                   const fci_run_summary_t *summary,
                                   fci_err_t *err);

/* Serialize execution timeline to Chrome Trace / Perfetto JSON format using sJson. */
fci_status_t fci_report_write_trace(const char *path,
                                    const fci_pipeline_t *pipeline,
                                    const fci_run_summary_t *summary,
                                    fci_err_t *err);

/* Emit a concise Markdown summary (ideal for $GITHUB_STEP_SUMMARY). */
fci_status_t fci_report_write_markdown(const char *path,
                                       const fci_pipeline_t *pipeline,
                                       const fci_run_summary_t *summary,
                                       fci_err_t *err);

/* Generate a portable GitHub Actions workflow YAML invoking FastCi for this pipeline.
 * Windows Defender exclusions are DISABLED by default (`allow_defender_exclusion = false`)
 * so workflows executing untrusted pull-request code are never silently excluded. */
fci_status_t fci_report_emit_gha(const char *out_path,
                                 const fci_pipeline_t *pipeline,
                                 const char *manifest_rel_path,
                                 bool allow_defender_exclusion,
                                 fci_err_t *err);

/* Native cache/CAS metrics exporters for issue #224. */
typedef enum {
    FCI_METRICS_PROMETHEUS = 0, /* Prometheus text exposition format 0.0.4 */
    FCI_METRICS_OTEL_JSON  = 1  /* OpenTelemetry OTLP JSON metrics */
} fci_metrics_format_t;

/* Parse "prometheus" or "otel-json"; returns FCI_ERR_INVAL otherwise. */
fci_status_t fci_metrics_format_from_name(const char *name, fci_metrics_format_t *out);

/* Render a metrics snapshot to a newly malloc'd NUL-terminated string.
 * cache/cas may be NULL (treated as all zeros); cache_dir becomes the
 * cache_dir label (Prometheus) / fastci.cache_dir resource attribute (OTLP).
 * Missing/empty cache state therefore deterministically exports zero values. */
fci_status_t fci_metrics_render(const fci_ccache_summary_t *cache,
                                const fci_cas_stats_t *cas,
                                const char *cache_dir,
                                fci_metrics_format_t format,
                                char **out,
                                size_t *out_len,
                                fci_err_t *err);

/* Read <cache_dir>/stats.log + local CAS stats and render metrics. A missing
 * cache directory or missing stats.log yields zero-valued metrics (FCI_OK).
 * Collection is read-only and does not create cache directories. */
fci_status_t fci_metrics_collect(const char *cache_dir,
                                 fci_metrics_format_t format,
                                 char **out,
                                 size_t *out_len,
                                 fci_err_t *err);

/* Shared estimated time saved (nanoseconds) used by metrics, `fastci stats`
 * and `fastci report`: hits = local + remote; if there are misses and hits,
 * max(0, hits * (miss_exec_ns / misses) - hit_time_ns) with saturating math. */
uint64_t fci_report_estimated_time_saved_ns(const fci_ccache_summary_t *cache);

/* Rich local cache report (issue #220): deterministic snapshot of compiler
 * hit/miss stats, heaviest cache entries and near-hits. Read-only: missing or
 * empty cache directories yield zero counters/empty arrays (FCI_OK) and are
 * never created. */
#define FCI_REPORT_DEFAULT_TOP          10U
#define FCI_REPORT_MAX_TOP              1000U
#define FCI_REPORT_NEAR_DEFAULT_PCT     50U

typedef struct {
    char     *type;       /* "archive" | "blob" | "manifest" */
    char     *key;        /* entry key (filename stem) */
    uint64_t  size_bytes; /* total bytes attributed to the entry */
    uint64_t  meta_bytes; /* metadata bytes included for archives, else 0 */
} fci_report_entry_t;

typedef struct {
    char     *key;          /* manifest filename stem */
    char     *changed_path; /* lexicographically first changed/missing input */
    uint32_t  inputs_total;
    uint32_t  inputs_unchanged;
    uint32_t  inputs_changed;
    uint32_t  inputs_missing;
    double    similarity;   /* inputs_unchanged / inputs_total, in [0, 1] */
} fci_report_near_hit_t;

typedef struct {
    char                 *cache_dir;
    fci_ccache_summary_t  stats;
    uint64_t              estimated_time_saved_ns;
    uint64_t              total_exec_ns; /* miss_exec_ns + direct_exec_ns */
    fci_report_entry_t   *entries;       /* top entries, sorted deterministically */
    size_t                entry_count;
    uint64_t              entries_total; /* all scanned entries before top-N cap */
    uint64_t              bytes_total;   /* sum of all scanned entry sizes */
    uint64_t              archive_entries;
    uint64_t              blob_entries;
    uint64_t              manifest_entries;
    bool                  entries_truncated; /* per-root scan cap was hit */
    fci_report_near_hit_t *near_hits;
    size_t                 near_hit_count;
    uint64_t               near_hits_total; /* detected before top-N cap */
    uint64_t               manifests_scanned; /* valid manifests evaluated */
    uint64_t               manifests_invalid; /* corrupt/unreadable manifests */
    bool                   near_scan_truncated;
    unsigned               near_threshold_pct;
    size_t                 top_n;
} fci_report_snapshot_t;

/* Collect a deterministic report snapshot (top_n in [1, FCI_REPORT_MAX_TOP],
 * default near-hit similarity threshold 50%). */
fci_status_t fci_report_collect(const char *cache_dir, size_t top_n,
                                fci_report_snapshot_t *out, fci_err_t *err);
/* Same, with explicit near-hit minimum unchanged-input percentage (0..100). */
fci_status_t fci_report_collect_with_threshold(const char *cache_dir, size_t top_n,
                                               unsigned near_min_similarity_pct,
                                               fci_report_snapshot_t *out,
                                               fci_err_t *err);
void fci_report_snapshot_free(fci_report_snapshot_t *snap);
/* Render snapshot as compact JSON (trailing LF) or human-readable text. */
fci_status_t fci_report_render_json(const fci_report_snapshot_t *snap,
                                    char **out, size_t *out_len, fci_err_t *err);
fci_status_t fci_report_render_text(const fci_report_snapshot_t *snap,
                                    char **out, size_t *out_len, fci_err_t *err);

#endif /* FCI_REPORT_H */
