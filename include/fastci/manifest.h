/* FastCi - Pipeline manifest (fastci.json), matrix expansion, and DAG validation.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_MANIFEST_H
#define FCI_MANIFEST_H

#include "fastci/arena.h"
#include "fastci/dep_scan.h"
#include "fastci/err.h"
#include "fastci/hooks.h"
#include "fastci/os.h"
#include "fastci/statcache.h"
#include "fastci/types.h"

typedef struct {
    const char  *id;
    const char  *name;
    const char  *cwd;           /* relative to workspace, or "" */
    const char **cmd;           /* direct argv vector (preferred, zero shell overhead) */
    size_t       cmd_count;
    const char  *shell_cmd;     /* optional shell command string (explicitly opted-in) */
    const char **toolchain_cmd; /* optional command whose output fingerprints the toolchain */
    size_t       toolchain_cmd_count;

    const char **needs;         /* upstream job IDs */
    size_t       needs_count;
    uint32_t    *dep_indices;   /* resolved indices into pipeline->jobs */
    size_t       dep_count;

    const char **inputs;        /* files/dirs hashed into CAS key */
    size_t       inputs_count;
    const char **critical_inputs; /* files/dirs ALWAYS verified with full BLAKE3-256 (strict) */
    size_t       critical_inputs_count;
    const char **outputs;       /* relative files/dirs packed into CAS on success */
    size_t       outputs_count;
    const char **scan_c_deps;   /* optional entry files for transitive dep hashing (scan_deps/scan_c_deps) */
    size_t       scan_c_deps_count;
    fci_lang_t   scan_deps_lang;/* language for transitive dependency scanner (default AUTO) */
    const char  *lang_name;     /* raw expanded 'lang' token (default "auto") */
    const char **include_dirs;  /* include/module search dirs for dependency scanning */
    size_t       include_dirs_count;

    const fci_hook_def_t *dep_hook;      /* optional external dependency scanner hook */
    const char           *dep_hook_name; /* hook name (diagnostics/policy) */

    bool                   has_verify_inputs;
    fci_statcache_verify_t verify_inputs; /* per-job override: fast | sample | strict */

    fci_env_kv_t *env;
    size_t        env_count;

    uint32_t     cpu_slots;     /* logical CPU slots reserved (default 1) */
    uint32_t     mem_mb;        /* estimated RAM budget MB (default 256) */
    uint32_t     retries;       /* retries on non-zero exit (default 0) */
    uint64_t     timeout_ms;    /* 0 = unlimited */
    uint32_t     weight;        /* hint for critical path priority (default 10) */
    bool         cacheable;     /* default true when outputs_count > 0 or inputs_count > 0 */
    bool         allow_failure; /* continue pipeline even if job fails */

    /* Computed during DAG analysis */
    uint32_t     topo_rank;
    uint32_t     critical_path_weight;
} fci_job_t;

typedef struct {
    fci_arena_t   arena;
    const char   *name;
    const char   *version;
    const char            *workspace_root;
    const char            *cache_dir;
    bool                   cache_dir_explicit; /* true when manifest sets cache_dir */
    const char            *remote_cache;     /* optional file://, http://, https:// URL */
    bool                   remote_read_only; /* pull-only remote cache */
    fci_statcache_verify_t verify_inputs;    /* pipeline default: fast | sample | strict */
    uint32_t               default_workers;
    uint64_t      max_ram_mb;
    fci_env_kv_t *global_env;
    size_t        global_env_count;

    fci_hook_def_t *hooks;     /* top-level "hooks" registry (arena-owned) */
    size_t          hook_count;

    fci_job_t    *jobs;
    size_t        job_count;
    uint32_t     *topo_order; /* indices in valid topological execution order */
} fci_pipeline_t;

/* Parse fastci.json from memory or file using sJson, expand matrices & variables,
 * validate paths/limits/dependencies, detect cycles, and compute critical-path order. */
fci_status_t fci_manifest_parse_mem(const char *json_text, size_t json_len,
                                    const char *workspace_root,
                                    fci_pipeline_t *out, fci_err_t *err);

fci_status_t fci_manifest_load(const char *manifest_path,
                               const char *workspace_root,
                               fci_pipeline_t *out, fci_err_t *err);

void fci_pipeline_destroy(fci_pipeline_t *p);

/* Lookup job index by exact ID; returns -1 if not found. */
int32_t fci_pipeline_find_job(const fci_pipeline_t *p, const char *id);

#endif /* FCI_MANIFEST_H */
