/* FastCi - Safe external dependency scanner hooks (manifest/config extension).
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Manifest syntax (fastci.json):
 *   {
 *     "hooks": {
 *       "my-hook": {
 *         "command": ["tools/dep-scan", "--flag"],   // required argv (no shell)
 *         "timeout_ms": 5000,                        // 1..600000, default 10000
 *         "max_output_bytes": 262144,                // 64..4194304, default 262144
 *         "languages": ["foo", "bar"]                // optional declared languages
 *       }
 *     },
 *     "jobs": [
 *       { "id": "build", "cmd": ["mycc", "-c", "src/a.foo"], "outputs": ["a.o"],
 *         "dep_hook": "my-hook" }
 *     ]
 *   }
 *
 * A job may name a hook directly with "dep_hook", or a job with an explicit
 * "lang" is bound to a unique hook whose "languages" contains that token.
 *
 * Hook execution: the resolved executable is spawned directly (never via a
 * shell) with a sanitized allowlisted environment, cwd = workspace root, an
 * absolute timeout (process tree/group killed on expiry), and bounded
 * stdout/stderr. A hook receives FASTCI_HOOK_* context variables and writes a
 * strict JSON object to stdout:
 *
 *   {
 *     "dependencies": ["src/a.foo", "include/b.foo"],  // required, safe relative
 *     "cacheable": true,                               // optional bool (default true)
 *     "digest_inputs": ["flag=value"],                 // optional opaque key inputs
 *     "reason": "..."                                  // optional <=255 chars
 *   }
 *
 * Unknown fields, unsafe paths, non-zero exits, timeouts, output overflow and
 * malformed JSON all fail closed: callers mark the step uncacheable/opaque and
 * never produce a cache hit. Hook identity (command argv, resolved executable
 * path and content hash, timeout, output cap, languages) is part of the cache
 * key contribution.
 *
 * ccache/config syntax: FASTCI_HOOKS_FILE points to a JSON file of the form
 * {"hooks": { ...same hook object... }} and FASTCI_DEP_HOOK optionally selects
 * a hook by name; otherwise a hook whose "languages" matches the source
 * extension, detected language, or tool basename is auto-selected.
 */
#ifndef FCI_HOOKS_H
#define FCI_HOOKS_H

#include "fastci/arena.h"
#include "fastci/err.h"
#include "fastci/hash.h"
#include "fastci/os.h"
#include "fastci/statcache.h"
#include "fastci/types.h"

#define FCI_HOOK_MAX_HOOKS            64U
#define FCI_HOOK_MAX_ARG_BYTES        4096U
#define FCI_HOOK_MAX_LANGUAGES        16U
#define FCI_HOOK_MAX_LANG_BYTES       64U
#define FCI_HOOK_MAX_DEPS             4096U
#define FCI_HOOK_MAX_DIGEST_INPUTS    256U
#define FCI_HOOK_MAX_DIGEST_INPUT_LEN 4096U
#define FCI_HOOK_MAX_REASON           256U
#define FCI_HOOK_MIN_OUTPUT_BYTES     64U
#define FCI_HOOK_DEFAULT_OUTPUT_BYTES (256U * 1024U)
#define FCI_HOOK_MAX_OUTPUT_BYTES     (4U * 1024U * 1024U)
#define FCI_HOOK_DEFAULT_TIMEOUT_MS   10000ULL
#define FCI_HOOK_MAX_TIMEOUT_MS       600000ULL
#define FCI_HOOK_NAME_MAX             128U

typedef struct {
    const char  *name;
    const char **command;
    size_t       command_count;
    uint64_t     timeout_ms;
    size_t       max_output_bytes;
    const char **languages;
    size_t       language_count;
} fci_hook_def_t;

typedef struct {
    fci_arena_t     arena;
    fci_hook_def_t *hooks;
    size_t          count;
} fci_hook_registry_t;

typedef struct {
    const char       *workspace_root; /* workspace for relative dependency paths */
    const char       *job_cwd;        /* optional relative job cwd (context only) */
    const char       *kind;           /* "dep" or "ccache" */
    const char       *job_id;         /* optional pipeline job id */
    const char       *lang;           /* optional language token */
    const char       *tool;           /* optional tool basename */
    const char       *source;         /* optional source path */
    const char       *output;         /* optional output path */
    const char *const *tool_argv;     /* optional wrapped tool argv */
    size_t            tool_argc;
} fci_hook_request_t;

typedef struct {
    char     **dependencies;   /* sorted, deduplicated, workspace-relative */
    size_t     dependency_count;
    char     **digest_inputs;  /* sorted, deduplicated opaque key inputs */
    size_t     digest_input_count;
    bool       cacheable;      /* optional verdict from hook (default true) */
    char       reason[FCI_HOOK_MAX_REASON];
    uint64_t   duration_ns;
} fci_hook_result_t;

/* Parse/load a strict hooks registry file ({"hooks": {...}}). Strings are
 * stored in the registry arena and freed by fci_hook_registry_free. */
fci_status_t fci_hook_registry_parse_mem(const char *json_text, size_t json_len,
                                         const char *workspace_root,
                                         fci_hook_registry_t *out, fci_err_t *err);
fci_status_t fci_hook_registry_load(const char *path, const char *workspace_root,
                                    fci_hook_registry_t *out, fci_err_t *err);
void         fci_hook_registry_free(fci_hook_registry_t *reg);
const fci_hook_def_t *fci_hook_registry_find(const fci_hook_registry_t *reg,
                                             const char *name);
bool         fci_hook_language_matches(const fci_hook_def_t *hook, const char *lang);

/* Strict stdout JSON parser for hook output. */
fci_status_t fci_hook_parse_output(const char *json, size_t json_len,
                                   fci_hook_result_t *out, fci_err_t *err);
void         fci_hook_result_free(fci_hook_result_t *res);

/* Run one hook under the fail-closed safety envelope. Returns FCI_OK only when
 * the hook exited 0 with complete, schema-valid stdout (a cacheable=false
 * verdict is still FCI_OK with out->cacheable=false and out->reason set). */
fci_status_t fci_hook_run(const fci_hook_def_t *hook,
                          const fci_hook_request_t *req,
                          fci_hook_result_t *out, fci_err_t *err);

/* Run + validate + hash the hook contribution (identity + executable content +
 * dependencies via statcache/BLAKE3 + digest_inputs) into `h`. Any hook
 * failure, uncacheable verdict, unsafe/missing dependency, or hash error is
 * returned as an error; callers must mark the step uncacheable/opaque. */
fci_status_t fci_hook_run_and_hash(const fci_hook_def_t *hook,
                                   const fci_hook_request_t *req,
                                   fci_statcache_t *sc,
                                   fci_statcache_verify_t verify_mode,
                                   fci_blake3_t *h,
                                   size_t *out_dep_count,
                                   fci_err_t *err);

/* ccache integration helper: resolve hook configuration from FASTCI_HOOKS_FILE
 * and FASTCI_DEP_HOOK (or automatic language match against `source`/`tool`),
 * execute it, and return a digest contribution. selected_out is false when no
 * hook is configured, preserving normal behavior. */
fci_status_t fci_hook_eval_ccache(const char *workspace_root,
                                  const char *const *tool_argv, size_t tool_argc,
                                  const char *tool, const char *source,
                                  const char *output,
                                  fci_statcache_t *sc,
                                  fci_digest_t *contribution_out,
                                  bool *selected_out,
                                  size_t *dep_count_out,
                                  fci_err_t *err);

#endif /* FCI_HOOKS_H */
