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

#endif /* FCI_REPORT_H */
