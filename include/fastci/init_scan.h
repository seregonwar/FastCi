/* FastCi - `fastci init` workspace auto-discovery, step cacheability analysis
 * and deterministic impact estimate.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_INIT_SCAN_H
#define FCI_INIT_SCAN_H

#include "fastci/err.h"
#include "fastci/os.h"
#include "fastci/types.h"

#include <stdio.h>

typedef struct {
    char  *id;
    char  *command;       /* shell command string or space-joined cmd argv */
    char  *source;        /* "manifest" (existing fastci.json) or "suggested" */
    bool   cacheable;
    char  *reason;        /* human-readable cacheability explanation */
    size_t inputs_count;  /* declared cacheable inputs (incl. critical_inputs) */
    size_t outputs_count; /* declared outputs */
    bool   has_scan_deps; /* job declares scan_deps / scan_c_deps */
} fci_init_step_t;

/* Generated manifest job description (fresh auto-discovery suggestions).
 * Kept separate from analyzed steps so --json can inspect an existing manifest
 * without mutating it, while normal init can still generate a fresh one. */
typedef struct {
    char  *id;
    char  *shell;
    char  *needs;         /* single dependency id or NULL */
    char **inputs;
    size_t input_count;
    char **outputs;
    size_t output_count;
    char **scan_deps;
    size_t scan_dep_count;
    char  *lang;
    char **search_dirs;
    size_t search_dir_count;
    char **env_keys;
    char **env_vals;
    size_t env_count;
} fci_init_job_t;

typedef struct {
    char          *workspace_root; /* workspace path passed to fci_init_scan */
    fci_str_list_t ecosystems;     /* unique detected ecosystem ids, detection order */
    fci_str_list_t files;          /* detected build/project marker files, sorted */
    bool           manifest_present;
    char          *manifest_path;  /* path used for analysis, or "" when none */

    fci_init_step_t *steps;        /* manifest jobs if present, else suggested steps */
    size_t           step_count;
    size_t           cacheable_steps;
    size_t           uncacheable_steps;

    /* Deterministic workspace size summary (read-only discovery). */
    uint64_t source_files;
    uint64_t source_bytes;
    uint64_t workspace_files;
    uint64_t workspace_bytes;
    uint64_t build_files;

    /* Existing FastCi compiler-cache statistics under <workspace>/.fastci/cache. */
    bool     existing_stats_available;
    uint64_t stats_calls;
    uint64_t stats_hits;
    uint64_t stats_misses;
    uint64_t stats_uncacheable;
    uint64_t stats_miss_compile_ms;
    uint64_t stats_uncacheable_compile_ms;

    /* Deterministic heuristic estimate (integer milliseconds, multiples of 100). */
    uint64_t saved_ms_low;
    uint64_t saved_ms_high;
    char    *confidence;  /* "low" or "medium" */
    char    *basis;

    /* Fresh auto-discovery manifest jobs (used by fci_init_manifest_json). */
    fci_init_job_t *manifest_jobs;
    size_t          manifest_job_count;
} fci_init_report_t;

/* Discover workspace_root and classify steps.
 * - If manifest_path is non-NULL, that manifest is loaded and analyzed.
 * - Else if analyze_existing_manifest is true and <workspace_root>/fastci.json
 *   exists, it is loaded and analyzed (never modified).
 * - Otherwise steps are suggested from detected build systems.
 * Read-only: never writes or modifies workspace files. */
fci_status_t fci_init_scan(const char *workspace_root,
                           const char *manifest_path,
                           bool analyze_existing_manifest,
                           fci_init_report_t *out,
                           fci_err_t *err);

/* Serialize the structured `fastci init --json` report. Caller frees *out_json. */
fci_status_t fci_init_report_to_json(const fci_init_report_t *report,
                                     char **out_json, size_t *out_len,
                                     fci_err_t *err);

/* Build the fastci.json manifest from fresh discovery suggestions.
 * Caller frees *out_json. */
fci_status_t fci_init_manifest_json(const fci_init_report_t *report,
                                    char **out_json, size_t *out_len,
                                    fci_err_t *err);

/* Print human-readable discovery/classification/estimate sections. */
void fci_init_report_print_human(FILE *out, const fci_init_report_t *report);

void fci_init_report_free(fci_init_report_t *report);

#endif /* FCI_INIT_SCAN_H */
