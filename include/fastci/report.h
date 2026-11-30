/* FastCi - Report exporters (sJson JSON, Chrome Trace, GitHub Actions YAML & Summary).
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#ifndef FCI_REPORT_H
#define FCI_REPORT_H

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

/* Generate a portable GitHub Actions workflow YAML invoking FastCi for this pipeline. */
fci_status_t fci_report_emit_gha(const char *out_path,
                                 const fci_pipeline_t *pipeline,
                                 const char *manifest_rel_path,
                                 fci_err_t *err);

#endif /* FCI_REPORT_H */
