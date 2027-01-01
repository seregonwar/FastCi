/* FastCi - Critical-path parallel DAG scheduler with CPU/RAM admission & CAS.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/sched.h"
#include "fastci/dep_scan.h"
#include "fastci/hooks.h"
#include "fastci/os.h"
#include "fastci/remote_cas.h"
#include "fastci/statcache.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *fci_job_state_str(fci_job_state_t st) {
    switch (st) {
        case FCI_JOB_PENDING: return "pending";
        case FCI_JOB_RUNNING: return "running";
        case FCI_JOB_OK:      return "ok";
        case FCI_JOB_CACHED:  return "cached";
        case FCI_JOB_FAILED:  return "failed";
        case FCI_JOB_SKIPPED: return "skipped";
        default:              return "unknown";
    }
}

/* ---- Deterministic Merkle-DAG action key computation ---- */

static void hash_str_field(fci_blake3_t *h, const char *s) {
    const char *p   = (s != NULL) ? s : "";
    uint64_t    len = (uint64_t)strlen(p);
    uint8_t     le[8];
    fci_store_le64(le, len);
    fci_blake3_update(h, le, 8U);
    if (len > 0) {
        fci_blake3_update(h, p, (size_t)len);
    }
}

static bool sched_env_key_eq(const char *a, const char *b);

static int cmp_env_kv(const void *a, const void *b) {
    const fci_env_kv_t *x = (const fci_env_kv_t *)a;
    const fci_env_kv_t *y = (const fci_env_kv_t *)b;
    return strcmp(x->key, y->key);
}

static fci_status_t merge_job_env(const fci_pipeline_t *p, const fci_job_t *job,
                                  fci_env_kv_t **out_env, size_t *out_n, fci_err_t *err) {
    size_t max_n = p->global_env_count + job->env_count;
    if (max_n == 0) {
        *out_env = NULL;
        *out_n   = 0;
        return FCI_OK;
    }
    fci_env_kv_t *merged = (fci_env_kv_t *)malloc(max_n * sizeof(fci_env_kv_t));
    if (merged == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM merging job env");
    }
    size_t n = 0;
    for (size_t i = 0; i < p->global_env_count; ++i) {
        merged[n++] = p->global_env[i];
    }
    for (size_t i = 0; i < job->env_count; ++i) {
        bool replaced = false;
        for (size_t k = 0; k < n; ++k) {
            if (sched_env_key_eq(merged[k].key, job->env[i].key)) {
                merged[k].val = job->env[i].val;
                replaced      = true;
                break;
            }
        }
        if (!replaced) {
            merged[n++] = job->env[i];
        }
    }
    if (n > 1U) {
        qsort(merged, n, sizeof(fci_env_kv_t), cmp_env_kv);
    }
    *out_env = merged;
    *out_n   = n;
    return FCI_OK;
}

static bool has_glob_chars(const char *s) {
    if (s == NULL) return false;
    for (const char *p = s; *p != '\0'; ++p) {
        if (*p == '*' || *p == '?') return true;
    }
    return false;
}

static bool path_matches_negation(const char *neg_pat, const char *ws_rel) {
    if (fci_glob_match(neg_pat, ws_rel)) {
        return true;
    }
    /* Also allow directory prefix negation like "!src/generated" -> matches "src/generated/a.c" */
    size_t nlen = strlen(neg_pat);
    if (nlen > 0 && strncmp(ws_rel, neg_pat, nlen) == 0 &&
        (ws_rel[nlen] == '/' || ws_rel[nlen] == '\\')) {
        return true;
    }
    return false;
}

static bool is_excluded_by(const char *const *patterns, size_t count, const char *ws_rel) {
    for (size_t i = 0; i < count; ++i) {
        if (patterns[i] != NULL && patterns[i][0] == '!' && patterns[i][1] != '\0') {
            if (path_matches_negation(patterns[i] + 1, ws_rel)) {
                return true;
            }
        }
    }
    return false;
}

static bool is_critical_input(const fci_job_t *job, const char *rel_path) {
    if (is_excluded_by(job->critical_inputs, job->critical_inputs_count, rel_path)) {
        return false;
    }
    for (size_t i = 0; i < job->critical_inputs_count; ++i) {
        const char *pat = job->critical_inputs[i];
        if (pat == NULL || pat[0] == '!') continue;
        if (strcmp(pat, rel_path) == 0 || (has_glob_chars(pat) && fci_glob_match(pat, rel_path))) {
            return true;
        }
    }
    return false;
}

static fci_status_t hash_input_file(fci_statcache_t *sc, const char *fpath,
                                    fci_statcache_verify_t verify,
                                    fci_digest_t *out_digest, fci_err_t *err) {
    if (sc != NULL) {
        return fci_statcache_hash_file_ex(sc, fpath, verify, out_digest, NULL, NULL, err);
    }
    return fci_blake3_file(fpath, out_digest, NULL, err);
}

static void glob_static_dir_prefix(const char *pat, char *out, size_t cap) {
    const char *last_safe_slash = NULL;
    for (const char *p = pat; *p != '\0'; ++p) {
        if (*p == '*' || *p == '?') break;
        if (*p == '/' || *p == '\\') {
            last_safe_slash = p;
        }
    }
    if (last_safe_slash == NULL) {
        (void)snprintf(out, cap, ".");
        return;
    }
    size_t len = (size_t)(last_safe_slash - pat);
    if (len == 0) {
        (void)snprintf(out, cap, ".");
        return;
    }
    if (len >= cap) len = cap - 1U;
    memcpy(out, pat, len);
    out[len] = '\0';
}

static bool sched_env_key_eq(const char *a, const char *b) {
#if defined(FCI_OS_WINDOWS)
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
#else
    return strcmp(a, b) == 0;
#endif
}

/* Runtime-only child environment for hybrid DAG + compiler-cache jobs:
 * - prepends the directory containing the running fastci binary to PATH so
 *   generated launchers (`fastci`) resolve even when the parent invoked us by
 *   absolute path or omitted the directory from PATH;
 * - points inherited FASTCI_CACHE_DIR at the pipeline CAS root so the wrapper
 *   shares content-addressed storage with the DAG job cache.
 * These entries are NOT part of merged_env/action-key hashing: absolute install
 * paths must never poison cache keys across machines/runners. */
typedef struct {
    fci_env_kv_t *items;
    size_t        count;
    char         *owned_path;
    char         *owned_cache;
} sched_spawn_env_t;

static void sched_spawn_env_free(sched_spawn_env_t *se) {
    if (se == NULL) return;
    free(se->items);
    free(se->owned_path);
    free(se->owned_cache);
    memset(se, 0, sizeof(*se));
}

static bool sched_path_list_has_dir(const char *path_list, char sep, const char *dir) {
    if (path_list == NULL || path_list[0] == '\0' || dir == NULL || dir[0] == '\0') {
        return false;
    }
    size_t      dl = strlen(dir);
    const char *p  = path_list;
    for (;;) {
        const char *q = strchr(p, sep);
        size_t      l = (q != NULL) ? (size_t)(q - p) : strlen(p);
        while (l > 0U && (p[0] == ' ' || p[0] == '\t')) {
            p++;
            l--;
        }
        while (l > 0U && (p[l - 1U] == ' ' || p[l - 1U] == '\t')) l--;
        if (l >= 2U && p[0] == '"' && p[l - 1U] == '"') {
            p++;
            l -= 2U;
        }
        if (l == dl && memcmp(p, dir, dl) == 0) return true;
        if (q == NULL) break;
        p = q + 1;
    }
    return false;
}

static fci_status_t sched_spawn_env_build(const char *exe_dir, const char *cache_dir,
                                          const fci_env_kv_t *merged, size_t merged_n,
                                          sched_spawn_env_t *out, fci_err_t *err) {
    memset(out, 0, sizeof(*out));
    bool have_exe  = (exe_dir != NULL && exe_dir[0] != '\0');
    bool have_cache = (cache_dir != NULL && cache_dir[0] != '\0');
    bool explicit_cache = false;
    for (size_t i = 0U; i < merged_n; ++i) {
        if (merged[i].key != NULL && sched_env_key_eq(merged[i].key, "FASTCI_CACHE_DIR")) {
            explicit_cache = true;
            break;
        }
    }
    bool inject_cache = have_cache && !explicit_cache;
    if (!have_exe && !inject_cache) {
        return FCI_OK;
    }

    fci_env_kv_t *items = (fci_env_kv_t *)malloc((merged_n + 2U) * sizeof(*items));
    if (items == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM building child environment");
    }
    size_t n = 0U;
    for (size_t i = 0U; i < merged_n; ++i) {
        items[n++] = merged[i];
    }

    if (have_exe) {
        size_t pidx = (size_t)-1;
        for (size_t i = 0U; i < n; ++i) {
            if (items[i].key != NULL && sched_env_key_eq(items[i].key, "PATH")) {
                pidx = i;
                break;
            }
        }
        const char *base = (pidx != (size_t)-1) ? items[pidx].val : fci_getenv("PATH");
        if (base == NULL) base = "";
#if defined(FCI_OS_WINDOWS)
        const char sep = ';';
#else
        const char sep = ':';
#endif
        if (!sched_path_list_has_dir(base, sep, exe_dir)) {
            size_t el = strlen(exe_dir);
            size_t bl = strlen(base);
            char  *nv = (char *)malloc(el + bl + 2U);
            if (nv == NULL) {
                free(items);
                return fci_err_set(err, FCI_ERR_NOMEM,
                                   "OOM prepending fastci to child PATH");
            }
            if (bl > 0U) {
                (void)snprintf(nv, el + bl + 2U, "%s%c%s", exe_dir, sep, base);
            } else {
                memcpy(nv, exe_dir, el + 1U);
            }
            out->owned_path = nv;
            if (pidx != (size_t)-1) {
                items[pidx].val = nv;
            } else {
                items[n].key = "PATH";
                items[n].val = nv;
                n++;
            }
        }
    }

    if (inject_cache) {
        size_t cl = strlen(cache_dir);
        char  *cv = (char *)malloc(cl + 1U);
        if (cv == NULL) {
            free(items);
            free(out->owned_path);
            out->owned_path = NULL;
            return fci_err_set(err, FCI_ERR_NOMEM,
                               "OOM exporting FASTCI_CACHE_DIR to child");
        }
        memcpy(cv, cache_dir, cl + 1U);
        out->owned_cache = cv;
        items[n].key = "FASTCI_CACHE_DIR";
        items[n].val = cv;
        n++;
    }

    out->items = items;
    out->count = n;
    return FCI_OK;
}

static fci_status_t sched_abs_path(const char *in, char *out, size_t out_cap) {
    if (in == NULL || in[0] == '\0') {
        if (out_cap == 0U) return FCI_ERR_LIMIT;
        out[0] = '\0';
        return FCI_OK;
    }
    bool abs = (in[0] == '/' || in[0] == '\\');
#if defined(FCI_OS_WINDOWS)
    if (!abs && in[0] != '\0' && in[1] == ':') abs = true;
#endif
    if (abs) {
        size_t len = strlen(in);
        if (len >= out_cap) return FCI_ERR_LIMIT;
        memcpy(out, in, len + 1U);
        return FCI_OK;
    }
    char cwd[FCI_MAX_PATH];
    fci_status_t st = fci_getcwd(cwd, sizeof(cwd), NULL);
    if (st != FCI_OK) return st;
    return fci_path_join(out, out_cap, cwd, in);
}

static bool env_list_contains(const fci_env_kv_t *list, size_t count, const char *key) {
    for (size_t i = 0; i < count; ++i) {
        if (list[i].key != NULL && sched_env_key_eq(list[i].key, key)) {
            return true;
        }
    }
    return false;
}

/* FastCi cache-plumbing and shell-invocation bookkeeping variables that should not
 * invalidate cross-runner action keys when inherited (unless explicitly set in manifest env). */
static bool is_non_semantic_inherited_env(const char *key) {
    static const char *const k_ignored[] = {
        "FASTCI_CACHE_DIR",
        "FASTCI_REMOTE_CACHE",
        "FASTCI_REMOTE_URL",
        "FASTCI_REMOTE_TOKEN",
        "FASTCI_REMOTE_READ_TOKEN",
        "FASTCI_REMOTE_SIGN_KEY",
        "FASTCI_REMOTE_READ_ONLY",
        "FASTCI_REDIS_PASSWORD",
        "FASTCI_REDIS_USERNAME",
        "FASTCI_S3_ENDPOINT",
        "FASTCI_RSP_WORKSPACE_ONLY",
        "FASTCI_NO_CACHE",
        "FASTCI_STAT_CACHE",
        "FASTCI_VERIFY_INPUTS",
        "FASTCI_JOBS",
        "FASTCI_CC_DISABLE",
        "_",
        "SHLVL",
        "OLDPWD"
    };
    for (size_t i = 0; i < sizeof(k_ignored) / sizeof(k_ignored[0]); ++i) {
        if (sched_env_key_eq(key, k_ignored[i])) {
            return true;
        }
    }
    return false;
}

static fci_status_t hash_path_entry(fci_blake3_t *h, fci_statcache_t *sc,
                                    const char *workspace_root, const fci_job_t *job,
                                    const char *const *all_patterns, size_t all_count,
                                    const char *rel_path, fci_statcache_verify_t verify,
                                    bool force_strict, bool *out_uncacheable, fci_err_t *err) {
    if (rel_path == NULL || rel_path[0] == '!') {
        return FCI_OK;
    }
    /* Skip excluded explicit files/directories before stat/hash so an excluded
     * missing path is not a job failure and its path never enters the key. */
    if (!has_glob_chars(rel_path) &&
        is_excluded_by(all_patterns, all_count, rel_path)) {
        return FCI_OK;
    }

    if (has_glob_chars(rel_path)) {
        char prefix[FCI_MAX_PATH];
        glob_static_dir_prefix(rel_path, prefix, sizeof(prefix));
        char walk_root[FCI_MAX_PATH];
        if (strcmp(prefix, ".") == 0) {
            (void)snprintf(walk_root, sizeof(walk_root), "%s", workspace_root);
        } else {
            fci_status_t jst = fci_path_join(walk_root, sizeof(walk_root), workspace_root, prefix);
            if (jst != FCI_OK) return jst;
        }
        hash_str_field(h, rel_path);
        fci_stat_t wst;
        if (fci_stat(walk_root, &wst) != FCI_OK || !wst.exists || !wst.is_dir) {
            return FCI_OK; /* empty glob match set */
        }
        fci_str_list_t files;
        memset(&files, 0, sizeof(files));
        fci_status_t st = fci_walk_files_strict(walk_root, true, true, &files, err);
        if (st == FCI_ERR_LIMIT && out_uncacheable != NULL) {
            fci_str_list_free(&files);
            *out_uncacheable = true;
            return FCI_OK;
        }
        if (st != FCI_OK) {
            fci_str_list_free(&files);
            return st;
        }
        for (size_t k = 0; k < files.count; ++k) {
            char ws_rel[FCI_MAX_PATH];
            int  n;
            if (strcmp(prefix, ".") == 0) {
                n = snprintf(ws_rel, sizeof(ws_rel), "%s", files.paths[k]);
            } else {
                n = snprintf(ws_rel, sizeof(ws_rel), "%s/%s", prefix, files.paths[k]);
            }
            if (n < 0 || (size_t)n >= sizeof(ws_rel)) {
                fci_str_list_free(&files);
                return fci_err_set(err, FCI_ERR_LIMIT,
                                   "input relative path too long in job '%s'", job->id);
            }
            if (!fci_glob_match(rel_path, ws_rel)) continue;
            if (is_excluded_by(all_patterns, all_count, ws_rel)) continue;

            char fpath[FCI_MAX_PATH];
            st = fci_path_join(fpath, sizeof(fpath), walk_root, files.paths[k]);
            if (st != FCI_OK) {
                fci_str_list_free(&files);
                return st;
            }
            fci_statcache_verify_t vmode = (force_strict || is_critical_input(job, ws_rel))
                                           ? FCI_STATCACHE_STRICT
                                           : verify;
            fci_digest_t fdig;
            st = hash_input_file(sc, fpath, vmode, &fdig, err);
            if (st != FCI_OK) {
                fci_str_list_free(&files);
                return st;
            }
            hash_str_field(h, ws_rel);
            fci_blake3_update(h, fdig.bytes, 32U);
        }
        fci_str_list_free(&files);
        return FCI_OK;
    }

    char full[FCI_MAX_PATH];
    fci_status_t st = fci_path_join(full, sizeof(full), workspace_root, rel_path);
    if (st != FCI_OK) return st;

    fci_stat_t fst;
    if (fci_stat(full, &fst) != FCI_OK || !fst.exists) {
        return fci_err_set(err, FCI_ERR_NOTFOUND,
                           "job '%s' input not found: %s", job->id, rel_path);
    }
    hash_str_field(h, rel_path);
    if (fst.is_dir) {
        fci_str_list_t files;
        memset(&files, 0, sizeof(files));
        st = fci_walk_files_strict(full, true, true, &files, err);
        if (st == FCI_ERR_LIMIT && out_uncacheable != NULL) {
            fci_str_list_free(&files);
            *out_uncacheable = true;
            return FCI_OK;
        }
        if (st != FCI_OK) {
            fci_str_list_free(&files);
            return st;
        }
        /* Strip trailing slashes from directory input rel_path so ws_rel never
         * contains double slashes ("src//a.c") that break '!' exclusion matching. */
        char   clean_rel[FCI_MAX_PATH];
        size_t rlen = strlen(rel_path);
        while (rlen > 1U && (rel_path[rlen - 1U] == '/' || rel_path[rlen - 1U] == '\\')) {
            rlen--;
        }
        if (rlen >= sizeof(clean_rel)) {
            fci_str_list_free(&files);
            return fci_err_set(err, FCI_ERR_LIMIT,
                               "input path too long in job '%s'", job->id);
        }
        memcpy(clean_rel, rel_path, rlen);
        clean_rel[rlen] = '\0';

        for (size_t k = 0; k < files.count; ++k) {
            char ws_rel[FCI_MAX_PATH];
            int  n;
            if (strcmp(clean_rel, ".") == 0) {
                n = snprintf(ws_rel, sizeof(ws_rel), "%s", files.paths[k]);
            } else {
                n = snprintf(ws_rel, sizeof(ws_rel), "%s/%s", clean_rel, files.paths[k]);
            }
            if (n < 0 || (size_t)n >= sizeof(ws_rel)) {
                fci_str_list_free(&files);
                return fci_err_set(err, FCI_ERR_LIMIT,
                                   "input relative path too long in job '%s'", job->id);
            }
            if (is_excluded_by(all_patterns, all_count, ws_rel)) continue;

            char fpath[FCI_MAX_PATH];
            st = fci_path_join(fpath, sizeof(fpath), full, files.paths[k]);
            if (st != FCI_OK) {
                fci_str_list_free(&files);
                return st;
            }
            fci_statcache_verify_t vmode = (force_strict || is_critical_input(job, ws_rel))
                                           ? FCI_STATCACHE_STRICT
                                           : verify;
            fci_digest_t fdig;
            st = hash_input_file(sc, fpath, vmode, &fdig, err);
            if (st != FCI_OK) {
                fci_str_list_free(&files);
                return st;
            }
            hash_str_field(h, files.paths[k]);
            fci_blake3_update(h, fdig.bytes, 32U);
        }
        fci_str_list_free(&files);
    } else {
        fci_statcache_verify_t vmode = (force_strict || is_critical_input(job, rel_path))
                                       ? FCI_STATCACHE_STRICT
                                       : verify;
        fci_digest_t fdig;
        st = hash_input_file(sc, full, vmode, &fdig, err);
        if (st != FCI_OK) {
            return st;
        }
        fci_blake3_update(h, fdig.bytes, 32U);
    }
    return FCI_OK;
}

static void mark_uncacheable(bool *out_uncacheable, char *reason, size_t reason_cap,
                             const char *msg) {
    if (out_uncacheable != NULL) {
        *out_uncacheable = true;
    }
    if (reason != NULL && reason_cap > 0U) {
        (void)snprintf(reason, reason_cap, "%s", msg != NULL ? msg : "uncacheable");
    }
}

static fci_status_t compute_action_key(const fci_pipeline_t *p,
                                       const fci_job_t *job,
                                       const fci_job_run_t *runs,
                                       const fci_env_kv_t *merged_env, size_t merged_env_n,
                                       const fci_env_snapshot_t *base_env_snap,
                                       fci_statcache_t *sc,
                                       fci_statcache_verify_t verify_mode,
                                       fci_digest_t *out_key,
                                       bool *out_uncacheable,
                                       char *opaque_reason, size_t opaque_reason_cap,
                                       fci_err_t *err) {
    if (out_uncacheable != NULL) {
        *out_uncacheable = false;
    }
    if (opaque_reason != NULL && opaque_reason_cap > 0U) {
        opaque_reason[0] = '\0';
    }

    fci_blake3_t h;
    fci_blake3_init(&h);

    hash_str_field(&h, "fastci-action-v2");
    hash_str_field(&h, fci_os_host_name());
    hash_str_field(&h, FCI_ARCH_NAME);
    hash_str_field(&h, fci_os_arch_name());
    hash_str_field(&h, job->id);
    hash_str_field(&h, job->cwd);

    /* Command vector or shell string */
    if (job->cmd_count > 0) {
        hash_str_field(&h, "argv");
        uint8_t le[8];
        fci_store_le64(le, (uint64_t)job->cmd_count);
        fci_blake3_update(&h, le, 8U);
        for (size_t i = 0; i < job->cmd_count; ++i) {
            hash_str_field(&h, job->cmd[i]);
        }
    } else {
        hash_str_field(&h, "shell");
        hash_str_field(&h, job->shell_cmd);
    }

    /* Full effective child environment (inherited process env + manifest overrides).
     * Reuse the scheduler's pre-sorted base snapshot when the job defines no overrides. */
    fci_env_snapshot_t        local_snap;
    const fci_env_snapshot_t *env_snap = NULL;
    if (merged_env_n == 0U && base_env_snap != NULL) {
        env_snap = base_env_snap;
    } else {
        fci_status_t est = fci_env_snapshot_build(merged_env, merged_env_n, &local_snap, err);
        if (est != FCI_OK) {
            return est;
        }
        env_snap = &local_snap;
    }
    hash_str_field(&h, "env");
    for (size_t i = 0; i < env_snap->count; ++i) {
        const char *k = env_snap->entries[i].key;
        if (is_non_semantic_inherited_env(k) && !env_list_contains(merged_env, merged_env_n, k)) {
            continue;
        }
        hash_str_field(&h, k);
        hash_str_field(&h, env_snap->entries[i].val);
    }
    if (env_snap == &local_snap) {
        fci_env_snapshot_free(&local_snap);
    }

    /* Upstream dependency action keys (Merkle-DAG invalidation) */
    hash_str_field(&h, "deps");
    for (size_t d = 0; d < job->dep_count; ++d) {
        uint32_t dep = job->dep_indices[d];
        hash_str_field(&h, p->jobs[dep].id);
        if (!runs[dep].has_action_key) {
            if (out_uncacheable != NULL) {
                *out_uncacheable = true;
                return FCI_OK;
            }
        } else {
            fci_blake3_update(&h, runs[dep].action_key.bytes, 32U);
        }
        /* Normalize OK and CACHED to the same success state so warm upstream hits
         * preserve downstream cache hits, while allow_failure failures get a distinct key. */
        uint32_t dep_ok = (runs[dep].state == FCI_JOB_OK ||
                           runs[dep].state == FCI_JOB_CACHED) ? 1U : 0U;
        uint8_t  dep_st[8];
        fci_store_le32(dep_st, dep_ok);
        fci_store_le32(dep_st + 4U, (uint32_t)runs[dep].exit_code);
        fci_blake3_update(&h, dep_st, sizeof(dep_st));
    }

    /* Declared output paths */
    hash_str_field(&h, "outputs");
    for (size_t i = 0; i < job->outputs_count; ++i) {
        hash_str_field(&h, job->outputs[i]);
    }

    /* Explicit input files / directories / globs (with optional '!' exclusions) */
    hash_str_field(&h, "inputs");
    for (size_t i = 0; i < job->inputs_count; ++i) {
        fci_status_t st = hash_path_entry(&h, sc, p->workspace_root, job,
                                          job->inputs, job->inputs_count,
                                          job->inputs[i], verify_mode, false,
                                          out_uncacheable, err);
        if (st != FCI_OK) {
            return st;
        }
        if (out_uncacheable != NULL && *out_uncacheable) {
            return FCI_OK;
        }
    }

    /* Critical inputs: ALWAYS verified with full BLAKE3-256 (immune to same-mtime/same-size edits) */
    if (job->critical_inputs_count > 0) {
        hash_str_field(&h, "critical_inputs");
        for (size_t i = 0; i < job->critical_inputs_count; ++i) {
            fci_status_t st = hash_path_entry(&h, sc, p->workspace_root, job,
                                              job->critical_inputs, job->critical_inputs_count,
                                              job->critical_inputs[i],
                                              FCI_STATCACHE_STRICT, true,
                                              out_uncacheable, err);
            if (st != FCI_OK) {
                return st;
            }
            if (out_uncacheable != NULL && *out_uncacheable) {
                return FCI_OK;
            }
        }
    }

    /* Optional toolchain fingerprint command (e.g. ["rustc", "-vV"]) */
    if (job->toolchain_cmd_count > 0) {
        hash_str_field(&h, "toolchain_cmd");
        for (size_t i = 0; i < job->toolchain_cmd_count; ++i) {
            hash_str_field(&h, job->toolchain_cmd[i]);
        }
        const char *tc_argv[FCI_MAX_ARGV + 1U];
        size_t      tc_n = job->toolchain_cmd_count;
        if (tc_n > FCI_MAX_ARGV) tc_n = FCI_MAX_ARGV;
        for (size_t i = 0; i < tc_n; ++i) tc_argv[i] = job->toolchain_cmd[i];
        tc_argv[tc_n] = NULL;

        fci_proc_spec_t tspec;
        memset(&tspec, 0, sizeof(tspec));
        tspec.argv             = tc_argv;
        tspec.argc             = tc_n;
        tspec.cwd              = p->workspace_root;
        tspec.env              = merged_env;
        tspec.env_count        = merged_env_n;
        tspec.timeout_ms       = 5000U;
        tspec.max_output_bytes = 16384U;
        tspec.merge_stderr     = true;

        fci_proc_result_t tres;
        fci_status_t tst = fci_proc_run(&tspec, &tres, err);
        if (tst != FCI_OK) {
            return tst;
        }
        if (tres.timed_out || tres.output_truncated) {
            fci_proc_result_free(&tres);
            mark_uncacheable(out_uncacheable, opaque_reason, opaque_reason_cap,
                             "toolchain fingerprint command timed out or output was truncated");
            return FCI_OK;
        }
        uint8_t ec_le[4];
        fci_store_le32(ec_le, (uint32_t)tres.exit_code);
        fci_blake3_update(&h, ec_le, 4U);
        if (tres.stdout_buf != NULL && tres.stdout_len > 0) {
            fci_blake3_update(&h, tres.stdout_buf, tres.stdout_len);
        }
        fci_proc_result_free(&tres);
    }

    /* Automatic transitive multi-language dependency graph digest */
    if (job->scan_c_deps_count > 0) {
        hash_str_field(&h, "deps_graph");
        hash_str_field(&h, fci_lang_name(job->scan_deps_lang));

        char scan_base[FCI_MAX_PATH];
        if (job->cwd != NULL && job->cwd[0] != '\0') {
            fci_status_t jst = fci_path_join(scan_base, sizeof(scan_base),
                                             p->workspace_root, job->cwd);
            if (jst != FCI_OK) return jst;
        } else {
            (void)snprintf(scan_base, sizeof(scan_base), "%s", p->workspace_root);
        }
        fci_dep_scan_c_opts_t copts;
        memset(&copts, 0, sizeof(copts));
        copts.use_env_includes = true;
        copts.relative_base    = scan_base;

        fci_dep_scan_result_t dres;
        fci_status_t st = fci_dep_scan_ex(job->scan_deps_lang,
                                          p->workspace_root,
                                          job->scan_c_deps, job->scan_c_deps_count,
                                          job->include_dirs, job->include_dirs_count,
                                          &copts, sc, false, &dres, err);
        if (st == FCI_ERR_LIMIT && out_uncacheable != NULL) {
            *out_uncacheable = true;
            return FCI_OK;
        }
        if (st != FCI_OK) {
            return st;
        }
        if ((dres.has_computed_include || dres.has_opaque_dep ||
             dres.rust_env_opaque || dres.unresolved_asm_include ||
             dres.has_asm_file_directive || dres.has_import_directive ||
             dres.has_time_macros) && out_uncacheable != NULL) {
            fci_dep_scan_result_free(&dres);
            *out_uncacheable = true;
            return FCI_OK;
        }
        fci_blake3_update(&h, dres.combined_digest.bytes, 32U);
        fci_dep_scan_result_free(&dres);
    }

    /* External dependency scanner hook (fail closed on any error/verdict) */
    if (job->dep_hook != NULL) {
        hash_str_field(&h, "dep_hook");
        const char *hname = (job->dep_hook_name != NULL)
                            ? job->dep_hook_name
                            : (job->dep_hook->name != NULL ? job->dep_hook->name : "hook");
        hash_str_field(&h, hname);
        fci_hook_request_t hreq;
        memset(&hreq, 0, sizeof(hreq));
        hreq.workspace_root = p->workspace_root;
        hreq.job_cwd        = job->cwd;
        hreq.kind           = "dep";
        hreq.job_id         = job->id;
        hreq.lang           = job->lang_name;
        fci_err_t herr;
        fci_err_clear(&herr);
        size_t hdeps = 0U;
        fci_status_t hst = fci_hook_run_and_hash(job->dep_hook, &hreq, sc,
                                                 verify_mode, &h, &hdeps, &herr);
        if (hst != FCI_OK) {
            char reason[256];
            (void)snprintf(reason, sizeof(reason), "dep_hook '%s': %s", hname,
                           herr.msg[0] != '\0' ? herr.msg : fci_status_str(hst));
            mark_uncacheable(out_uncacheable, opaque_reason, opaque_reason_cap, reason);
            return FCI_OK;
        }
    }

    fci_blake3_final(&h, out_key);
    return FCI_OK;
}

/* ---- Parallel Scheduler State ---- */

typedef struct {
    const fci_pipeline_t   *pipeline;
    const fci_sched_opts_t *opts;
    fci_cas_t               cas;
    bool                    cas_ready;
    fci_remote_cas_t       *remote_cas;
    fci_statcache_t        *statcache;
    fci_statcache_verify_t  default_verify;
    fci_env_snapshot_t      base_env_snap;
    bool                    has_base_env_snap;
    uint32_t                direct_spawns;
    fci_job_run_t          *runs;

    uint32_t               *rem_deps;
    bool                   *active;
    uint32_t              **children;
    uint32_t               *child_counts;

    uint32_t               *ready;
    size_t                  ready_count;

    uint32_t                max_cpu_slots;
    uint32_t                used_cpu_slots;
    uint64_t                max_ram_mb;
    uint64_t                used_ram_mb;
    uint32_t                running_count;
    size_t                  remaining_active;
    bool                    abort_pipeline;
    uint64_t                pipeline_start_ns;

    fci_mutex_t            *mu;
    fci_cond_t             *cv;
    char                    exe_dir[FCI_MAX_PATH];
    char                    cache_path[FCI_MAX_PATH];
} sched_ctx_t;

typedef struct {
    sched_ctx_t *ctx;
    uint32_t     worker_id;
} worker_arg_t;

/* Insert ready job keeping ctx->ready[] sorted by critical_path_weight descending */
static void ready_push_sorted(sched_ctx_t *ctx, uint32_t idx) {
    uint32_t w   = ctx->pipeline->jobs[idx].critical_path_weight;
    size_t   pos = ctx->ready_count;
    while (pos > 0U &&
           ctx->pipeline->jobs[ctx->ready[pos - 1U]].critical_path_weight < w) {
        ctx->ready[pos] = ctx->ready[pos - 1U];
        pos--;
    }
    ctx->ready[pos] = idx;
    ctx->ready_count++;
}

/* Pick highest critical-path-weight ready job that fits CPU/RAM budgets */
static bool pick_next_job(sched_ctx_t *ctx, uint32_t *job_idx_out) {
    if (ctx->ready_count == 0 || ctx->abort_pipeline) {
        return false;
    }

    size_t best_pos = SIZE_MAX;

    /* ready[] is sorted descending by critical_path_weight, so the first job
     * that fits CPU/RAM budgets is guaranteed to have maximum weight. */
    for (size_t i = 0; i < ctx->ready_count; ++i) {
        uint32_t         idx = ctx->ready[i];
        const fci_job_t *j   = &ctx->pipeline->jobs[idx];

        bool fits_cpu = (ctx->used_cpu_slots + j->cpu_slots <= ctx->max_cpu_slots);
        bool fits_ram = (ctx->used_ram_mb + (uint64_t)j->mem_mb <= ctx->max_ram_mb);

        /* Deadlock prevention: if no jobs are currently running, admit regardless of cap */
        if ((fits_cpu && fits_ram) || ctx->running_count == 0) {
            best_pos = i;
            break;
        }
    }

    if (best_pos == SIZE_MAX) {
        return false;
    }

    uint32_t picked = ctx->ready[best_pos];
    /* Preserve descending weight order on removal */
    if (best_pos + 1U < ctx->ready_count) {
        memmove(&ctx->ready[best_pos], &ctx->ready[best_pos + 1U],
                (ctx->ready_count - best_pos - 1U) * sizeof(uint32_t));
    }
    ctx->ready_count--;

    const fci_job_t *j = &ctx->pipeline->jobs[picked];
    ctx->used_cpu_slots += j->cpu_slots;
    ctx->used_ram_mb    += (uint64_t)j->mem_mb;
    ctx->running_count++;

    *job_idx_out = picked;
    return true;
}

/* Case-insensitive ASCII comparison for shell builtin detection */
static bool ascii_ieq(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool is_shell_builtin(const char *cmd) {
    static const char *const k_builtins[] = {
        "cd", "set", "export", "unset", "echo", "dir", "copy", "move", "del",
        "erase", "rd", "rmdir", "md", "mkdir", "type", "cls", "exit", "if",
        "for", "call", "start", "pushd", "popd", "rem", "true", "false",
        "test", "[", ".", "source", "eval", "exec", "shift", "pwd", "umask",
        "alias", "ulimit", "trap", "ver", "vol", "path", "assoc", "ftype",
        "mklink", "ren", "rename", "title", "color", "prompt", "verify"
    };
    for (size_t i = 0; i < sizeof(k_builtins) / sizeof(k_builtins[0]); ++i) {
        if (ascii_ieq(cmd, k_builtins[i])) {
            return true;
        }
    }
    return false;
}

/* Split a simple shell string with zero shell metacharacters directly into argv[]
 * so we can bypass cmd.exe / /bin/sh startup latency (~30-60 ms saved per job on Windows). */
static bool try_split_simple_shell(const char *cmd, char **buf_out,
                                   const char **argv_out, size_t max_argv,
                                   size_t *argc_out) {
    *buf_out  = NULL;
    *argc_out = 0;
    if (cmd == NULL || cmd[0] == '\0') {
        return false;
    }

    for (const char *p = cmd; *p != '\0'; ++p) {
        char c = *p;
        if (c == '|' || c == '&' || c == ';' || c == '<' || c == '>' ||
            c == '(' || c == ')' || c == '$' || c == '`' || c == '\\' ||
            c == '"' || c == '\'' || c == '*' || c == '?' || c == '[' ||
            c == ']' || c == '{' || c == '}' || c == '~' || c == '!' ||
            c == '#' || c == '=' || c == '\n' || c == '\r' || c == '%' ||
            c == '^') {
            return false;
        }
    }

    size_t len = strlen(cmd);
    char  *buf = (char *)malloc(len + 1U);
    if (buf == NULL) {
        return false;
    }
    memcpy(buf, cmd, len + 1U);

    size_t argc = 0;
    char  *p    = buf;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        if (argc >= max_argv) {
            free(buf);
            return false;
        }
        argv_out[argc++] = p;
        while (*p != '\0' && *p != ' ' && *p != '\t') {
            p++;
        }
        if (*p != '\0') {
            *p++ = '\0';
        }
    }

    if (argc == 0 || is_shell_builtin(argv_out[0])) {
        free(buf);
        return false;
    }

    *buf_out  = buf;
    *argc_out = argc;
    return true;
}

static void execute_job(sched_ctx_t *ctx, uint32_t idx, uint32_t worker_id) {
    const fci_pipeline_t *p   = ctx->pipeline;
    const fci_job_t      *job = &p->jobs[idx];
    fci_job_run_t        *run = &ctx->runs[idx];

    uint64_t t0          = fci_now_ns();
    run->worker_id       = worker_id;
    run->start_offset_ns = (t0 >= ctx->pipeline_start_ns) ? (t0 - ctx->pipeline_start_ns) : 0ULL;
    run->opaque_reason[0] = '\0';

    fci_err_t     err;
    fci_err_clear(&err);

    fci_env_kv_t *merged_env   = NULL;
    size_t        merged_env_n = 0;
    fci_status_t  st           = merge_job_env(p, job, &merged_env, &merged_env_n, &err);
    if (st != FCI_OK) {
        run->state       = FCI_JOB_FAILED;
        run->exit_code   = -1;
        run->duration_ns = fci_now_ns() - t0;
        (void)snprintf(run->error_msg, sizeof(run->error_msg), "%s", err.msg);
        return;
    }

    /* Dry-run mode skips actual execution */
    if (ctx->opts->dry_run) {
        run->state       = FCI_JOB_OK;
        run->exit_code   = 0;
        run->duration_ns = fci_now_ns() - t0;
        free(merged_env);
        return;
    }

    /* Compute action key (used both for CAS and downstream Merkle invalidation) */
    if (ctx->cas_ready || job->cacheable) {
        fci_statcache_verify_t job_verify = ctx->opts->has_verify_inputs
                                            ? ctx->opts->verify_inputs
                                            : (job->has_verify_inputs ? job->verify_inputs
                                                                      : ctx->default_verify);
        bool uncacheable = false;
        char opaque_reason[sizeof(run->opaque_reason)];
        opaque_reason[0] = '\0';
        st = compute_action_key(p, job, ctx->runs, merged_env, merged_env_n,
                                ctx->has_base_env_snap ? &ctx->base_env_snap : NULL,
                                ctx->statcache, job_verify, &run->action_key,
                                &uncacheable, opaque_reason, sizeof(opaque_reason), &err);
        if (st == FCI_OK) {
            run->has_action_key = !uncacheable;
            if (uncacheable && opaque_reason[0] != '\0') {
                (void)snprintf(run->opaque_reason, sizeof(run->opaque_reason),
                               "%s", opaque_reason);
            }
        } else if (job->inputs_count > 0 || job->critical_inputs_count > 0 ||
                   job->scan_c_deps_count > 0 || job->dep_hook != NULL) {
            run->state       = FCI_JOB_FAILED;
            run->exit_code   = -1;
            run->duration_ns = fci_now_ns() - t0;
            (void)snprintf(run->error_msg, sizeof(run->error_msg), "%s", err.msg);
            free(merged_env);
            return;
        }
    }

    /* 1. Try local CAS lookup, then Remote CAS fallback (with BLAKE3 verification) */
    if (ctx->cas_ready && ctx->opts->use_cache && job->cacheable && run->has_action_key) {
        fci_cas_restore_t rest;
        fci_err_clear(&err);
        bool from_remote = false;
        bool got_hit     = (fci_cas_get_ex(&ctx->cas, &run->action_key, p->workspace_root,
                                           job->outputs, job->outputs_count,
                                           &rest, &err) == FCI_OK && rest.hit);
        if (!got_hit && ctx->remote_cas != NULL) {
            bool rhit = false;
            (void)fci_remote_cas_fetch_action(ctx->remote_cas, &ctx->cas, &run->action_key, &rhit);
            if (rhit) {
                fci_err_clear(&err);
                if (fci_cas_get_ex(&ctx->cas, &run->action_key, p->workspace_root,
                                   job->outputs, job->outputs_count,
                                   &rest, &err) == FCI_OK && rest.hit) {
                    got_hit     = true;
                    from_remote = true;
                }
            }
        }
        if (got_hit) {
            run->state               = FCI_JOB_CACHED;
            run->remote_cached       = from_remote;
            run->exit_code           = rest.exit_code;
            run->duration_ns         = fci_now_ns() - t0;
            run->saved_duration_ns   = rest.original_duration_ns;
            run->cache_archive_bytes = rest.archive_bytes;
            run->stdout_buf          = rest.stdout_buf;
            run->stdout_len          = rest.stdout_len;
            run->stderr_buf          = rest.stderr_buf;
            run->stderr_len          = rest.stderr_len;
            free(merged_env);
            return;
        }
    }

    /* 2. Build working directory & argv */
    char cwd_full[FCI_MAX_PATH];
    if (job->cwd != NULL && job->cwd[0] != '\0') {
        st = fci_path_join(cwd_full, sizeof(cwd_full), p->workspace_root, job->cwd);
        if (st != FCI_OK) {
            run->state       = FCI_JOB_FAILED;
            run->exit_code   = -1;
            run->duration_ns = fci_now_ns() - t0;
            (void)snprintf(run->error_msg, sizeof(run->error_msg), "invalid job cwd");
            free(merged_env);
            return;
        }
    } else {
        (void)snprintf(cwd_full, sizeof(cwd_full), "%s", p->workspace_root);
    }

    const char        *shell_argv[4];
    const char        *direct_argv[FCI_MAX_ARGV];
    char              *direct_buf      = NULL;
    size_t             direct_argc     = 0;
    bool               used_direct_sh  = false;
    const char *const *run_argv        = NULL;
    size_t             run_argc        = 0;

    if (job->cmd_count > 0) {
        run_argv = job->cmd;
        run_argc = job->cmd_count;
    } else {
#if defined(FCI_OS_WINDOWS)
        shell_argv[0] = "cmd.exe";
        shell_argv[1] = "/d";
        shell_argv[2] = "/c";
        shell_argv[3] = job->shell_cmd;
        size_t shell_argc = 4U;
#else
        shell_argv[0] = "/bin/sh";
        shell_argv[1] = "-c";
        shell_argv[2] = job->shell_cmd;
        size_t shell_argc = 3U;
#endif
        if (try_split_simple_shell(job->shell_cmd, &direct_buf, direct_argv,
                                   FCI_MAX_ARGV, &direct_argc)) {
            run_argv       = direct_argv;
            run_argc       = direct_argc;
            used_direct_sh = true;
        } else {
            run_argv = shell_argv;
            run_argc = shell_argc;
        }
    }

    sched_spawn_env_t spawn_env;
    st = sched_spawn_env_build(ctx->exe_dir, ctx->cache_path,
                               merged_env, merged_env_n, &spawn_env, &err);
    if (st != FCI_OK) {
        free(direct_buf);
        free(merged_env);
        run->state       = FCI_JOB_FAILED;
        run->exit_code   = -1;
        run->duration_ns = fci_now_ns() - t0;
        (void)snprintf(run->error_msg, sizeof(run->error_msg), "%s", err.msg);
        return;
    }

    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv             = run_argv;
    pspec.argc             = run_argc;
    pspec.cwd              = cwd_full;
    pspec.env              = (spawn_env.items != NULL) ? spawn_env.items : merged_env;
    pspec.env_count        = (spawn_env.items != NULL) ? spawn_env.count : merged_env_n;
    pspec.timeout_ms       = job->timeout_ms;
    pspec.max_output_bytes = FCI_MAX_LOG_BYTES;
    pspec.merge_stderr     = false;
    pspec.inherit_stdio    = false;

    uint32_t max_attempts = job->retries + 1U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));

    for (uint32_t attempt = 1U; attempt <= max_attempts; ++attempt) {
        fci_proc_result_free(&pres);
        fci_err_clear(&err);
        run->attempts = attempt;
        st = fci_proc_run(&pspec, &pres, &err);
        if (st == FCI_ERR_SPAWN && used_direct_sh) {
            /* Fallback to real shell (e.g., Windows .cmd/.bat shims like npm/mvn) */
            used_direct_sh = false;
            pspec.argv     = shell_argv;
#if defined(FCI_OS_WINDOWS)
            pspec.argc     = 4U;
#else
            pspec.argc     = 3U;
#endif
            fci_proc_result_free(&pres);
            fci_err_clear(&err);
            st = fci_proc_run(&pspec, &pres, &err);
        }
        if (st == FCI_OK && pres.exit_code == 0 && !pres.timed_out) {
            break;
        }
    }

    free(direct_buf);
    sched_spawn_env_free(&spawn_env);
    free(merged_env);

    if (used_direct_sh && st == FCI_OK) {
        fci_mutex_lock(ctx->mu);
        ctx->direct_spawns++;
        fci_mutex_unlock(ctx->mu);
    }

    run->duration_ns = fci_now_ns() - t0;
    run->exit_code   = pres.exit_code;
    run->timed_out   = pres.timed_out;
    run->user_us     = pres.user_us;
    run->sys_us      = pres.sys_us;
    run->peak_rss_kb = pres.peak_rss_kb;
    run->stdout_buf  = pres.stdout_buf;
    run->stdout_len  = pres.stdout_len;
    run->stderr_buf  = pres.stderr_buf;
    run->stderr_len  = pres.stderr_len;
    pres.stdout_buf  = NULL;
    pres.stderr_buf  = NULL;

    if (st != FCI_OK) {
        run->state = FCI_JOB_FAILED;
        (void)snprintf(run->error_msg, sizeof(run->error_msg), "%s", err.msg);
        return;
    }
    if (run->timed_out) {
        run->state = FCI_JOB_FAILED;
        (void)snprintf(run->error_msg, sizeof(run->error_msg),
                       "job timed out after %llu ms", (unsigned long long)job->timeout_ms);
        return;
    }
    if (run->exit_code != 0) {
        run->state = FCI_JOB_FAILED;
        (void)snprintf(run->error_msg, sizeof(run->error_msg),
                       "exited with status %d", run->exit_code);
        return;
    }

    run->state = FCI_JOB_OK;

    /* 3. Populate local CAS (and optionally push to Remote CAS) on clean success */
    if (ctx->cas_ready && ctx->opts->use_cache && job->cacheable && run->has_action_key) {
        fci_err_t cerr;
        fci_err_clear(&cerr);
        uint64_t arch_bytes = 0;
        if (fci_cas_put(&ctx->cas, &run->action_key, job->id, p->workspace_root,
                        job->outputs, job->outputs_count,
                        run->exit_code, run->duration_ns,
                        run->stdout_buf, run->stdout_len,
                        run->stderr_buf, run->stderr_len,
                        &arch_bytes, &cerr) == FCI_OK) {
            run->cache_archive_bytes = arch_bytes;
            if (ctx->remote_cas != NULL) {
                fci_remote_cas_push_action(ctx->remote_cas, &ctx->cas, &run->action_key);
            }
        } else if (job->outputs_count > 0 && cerr.code == FCI_ERR_NOTFOUND) {
            /* Declared output missing -> fail the job: build artifacts must exist. */
            run->state = FCI_JOB_FAILED;
            (void)snprintf(run->error_msg, sizeof(run->error_msg),
                           "CAS store failed: %s", cerr.msg);
        } else if (ctx->opts->verbose) {
            /* A transient store error (lock, AV, disk) must not fail a job whose
             * command succeeded and whose output exists. It only skips caching. */
            fprintf(stderr, "[fastci] warning: cache store failed for '%s': %s\n",
                    job->id, cerr.msg);
        }
    }
}

static void worker_thread_fn(void *arg) {
    worker_arg_t *wa  = (worker_arg_t *)arg;
    sched_ctx_t  *ctx = wa->ctx;

    for (;;) {
        uint32_t job_idx = 0;

        fci_mutex_lock(ctx->mu);
        for (;;) {
            if (ctx->remaining_active == 0) {
                fci_mutex_unlock(ctx->mu);
                return;
            }
            if (ctx->abort_pipeline) {
                /* Drain nothing new; exit once ready work is suppressed */
                fci_mutex_unlock(ctx->mu);
                return;
            }
            if (pick_next_job(ctx, &job_idx)) {
                ctx->runs[job_idx].state = FCI_JOB_RUNNING;
                break;
            }
            /* If nothing is running and nothing is ready, we are deadlocked/done */
            if (ctx->running_count == 0 && ctx->ready_count == 0) {
                fci_mutex_unlock(ctx->mu);
                return;
            }
            fci_cond_wait(ctx->cv, ctx->mu);
        }
        fci_mutex_unlock(ctx->mu);

        /* Execute outside scheduler lock */
        execute_job(ctx, job_idx, wa->worker_id);

        const fci_job_t *j   = &ctx->pipeline->jobs[job_idx];
        fci_job_run_t   *run = &ctx->runs[job_idx];

        if (ctx->opts->verbose) {
            double ms = (double)run->duration_ns / 1e6;
            fprintf(stderr, "[fastci] %-6s %-28s %7.1f ms (w%u)%s%s\n",
                    fci_job_state_str(run->state),
                    j->id,
                    ms,
                    wa->worker_id,
                    (run->state == FCI_JOB_FAILED && run->error_msg[0] != '\0') ? " : " : "",
                    (run->state == FCI_JOB_FAILED) ? run->error_msg : "");
            if (run->state != FCI_JOB_FAILED && run->opaque_reason[0] != '\0') {
                fprintf(stderr, "[fastci] opaque %-28s : %s\n",
                        j->id, run->opaque_reason);
            }
        }

        fci_mutex_lock(ctx->mu);
        ctx->used_cpu_slots -= j->cpu_slots;
        ctx->used_ram_mb    -= (uint64_t)j->mem_mb;
        ctx->running_count--;
        ctx->remaining_active--;

        if (run->state == FCI_JOB_FAILED && !j->allow_failure) {
            if (ctx->opts->fail_fast) {
                ctx->abort_pipeline = true;
            } else {
                /* Mark transitive dependents as skipped (leave their rem_deps > 0) */
            }
        } else {
            /* Unblock children whose dependencies are now satisfied */
            for (uint32_t c = 0; c < ctx->child_counts[job_idx]; ++c) {
                uint32_t child = ctx->children[job_idx][c];
                if (!ctx->active[child]) {
                    continue;
                }
                if (ctx->rem_deps[child] > 0 && --ctx->rem_deps[child] == 0) {
                    ready_push_sorted(ctx, child);
                }
            }
        }

        fci_cond_broadcast(ctx->cv);
        fci_mutex_unlock(ctx->mu);
    }
}

static void mark_target_closure(const fci_pipeline_t *p, uint32_t idx, bool *active) {
    if (active[idx]) {
        return;
    }
    active[idx] = true;
    for (size_t d = 0; d < p->jobs[idx].dep_count; ++d) {
        mark_target_closure(p, p->jobs[idx].dep_indices[d], active);
    }
}

fci_status_t fci_sched_run(const fci_pipeline_t *pipeline,
                           const fci_sched_opts_t *opts,
                           fci_run_summary_t *summary,
                           fci_err_t *err) {
    if (pipeline == NULL || summary == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid sched_run arguments");
    }
    memset(summary, 0, sizeof(*summary));

    fci_sched_opts_t def_opts;
    if (opts == NULL) {
        memset(&def_opts, 0, sizeof(def_opts));
        def_opts.use_cache = true;
        def_opts.fail_fast = true;
        opts               = &def_opts;
    }

    size_t n = pipeline->job_count;
    if (n == 0) {
        summary->success = true;
        return FCI_OK;
    }

    sched_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.pipeline          = pipeline;
    ctx.opts              = opts;
    ctx.pipeline_start_ns = fci_now_ns();

    /* Determine worker & RAM budgets */
    uint32_t cpus = fci_os_cpu_count();
    uint32_t workers = (opts->max_workers > 0) ? opts->max_workers
                     : (pipeline->default_workers > 0 ? pipeline->default_workers : cpus);
    if (workers < 1U) workers = 1U;
    if (workers > FCI_MAX_WORKERS) workers = (uint32_t)FCI_MAX_WORKERS;

    uint64_t total_ram = fci_os_total_ram_mb();
    uint64_t ram_cap   = (opts->max_ram_mb > 0) ? opts->max_ram_mb
                       : (pipeline->max_ram_mb > 0 ? pipeline->max_ram_mb
                                                   : (total_ram * 8U) / 10U);
    if (ram_cap < 512U) ram_cap = 512U;

    ctx.max_cpu_slots  = workers;
    ctx.max_ram_mb     = ram_cap;
    ctx.default_verify = opts->has_verify_inputs ? opts->verify_inputs : pipeline->verify_inputs;
    if (!opts->has_verify_inputs) {
        const char *env_v = fci_getenv("FASTCI_VERIFY_INPUTS");
        if (env_v != NULL && env_v[0] != '\0') {
            fci_statcache_verify_t parsed = ctx.default_verify;
            if (fci_statcache_verify_from_name(env_v, &parsed)) {
                ctx.default_verify = parsed;
            }
        }
    }

    /* Resolve our executable directory once so hybrid launchers resolve via PATH. */
    {
        char exe_path[FCI_MAX_PATH];
        if (fci_executable_path(exe_path, sizeof(exe_path), NULL) == FCI_OK) {
            const char *sl = strrchr(exe_path, '/');
            if (sl == NULL) sl = strrchr(exe_path, '\\');
            if (sl != NULL) {
                size_t dlen = (size_t)(sl - exe_path);
                if (dlen == 0U) {
                    ctx.exe_dir[0] = '/';
                    ctx.exe_dir[1] = '\0';
                } else if (dlen < sizeof(ctx.exe_dir)) {
                    memcpy(ctx.exe_dir, exe_path, dlen);
                    ctx.exe_dir[dlen] = '\0';
                }
            }
        }
    }

    /* Open CAS (and optional Remote CAS) if caching is enabled */
    if (opts->use_cache && !opts->dry_run) {
        const char *cdir = (opts->cache_dir != NULL && opts->cache_dir[0] != '\0')
                           ? opts->cache_dir
                           : NULL;
        if (cdir == NULL) {
            const char *env_cdir = fci_getenv("FASTCI_CACHE_DIR");
            if (!pipeline->cache_dir_explicit && env_cdir != NULL && env_cdir[0] != '\0') {
                cdir = env_cdir;
            } else {
                cdir = pipeline->cache_dir;
            }
        }
        char cpath[FCI_MAX_PATH];
        if (cdir != NULL && (cdir[0] == '/' || cdir[0] == '\\' ||
                             (isalpha((unsigned char)cdir[0]) && cdir[1] == ':'))) {
            (void)snprintf(cpath, sizeof(cpath), "%s", cdir);
        } else {
            fci_status_t st = fci_path_join(cpath, sizeof(cpath), pipeline->workspace_root,
                                            cdir ? cdir : ".fastci/cache");
            if (st != FCI_OK) return st;
        }
        char abs_cpath[FCI_MAX_PATH];
        if (sched_abs_path(cpath, abs_cpath, sizeof(abs_cpath)) == FCI_OK) {
            (void)snprintf(ctx.cache_path, sizeof(ctx.cache_path), "%s", abs_cpath);
        } else {
            (void)snprintf(ctx.cache_path, sizeof(ctx.cache_path), "%s", cpath);
        }
        fci_status_t cst = fci_cas_open(&ctx.cas, cpath, workers, err);
        if (cst != FCI_OK) {
            return cst;
        }
        ctx.cas_ready = true;

        const char *rurl = opts->remote_cache_url;
        if (rurl == NULL || rurl[0] == '\0') {
            rurl = fci_getenv("FASTCI_REMOTE_CACHE");
        }
        if (rurl == NULL || rurl[0] == '\0') {
            rurl = pipeline->remote_cache;
        }
        if (rurl != NULL && rurl[0] != '\0') {
            const char *env_ro = fci_getenv("FASTCI_REMOTE_READ_ONLY");
            bool        ro     = opts->remote_read_only || pipeline->remote_read_only ||
                                 (env_ro != NULL && (strcmp(env_ro, "1") == 0 ||
                                                     strcmp(env_ro, "true") == 0));
            fci_remote_cas_opts_t ropts;
            memset(&ropts, 0, sizeof(ropts));
            ropts.url          = rurl;
            ropts.bearer_token = opts->remote_token;
            ropts.signing_key  = opts->remote_sign_key;
            ropts.read_only    = ro;
            ctx.remote_cas     = fci_remote_cas_open(&ropts, err);
            if (ctx.remote_cas == NULL) {
                return err ? err->code : FCI_ERR_INVAL;
            }
        }

        if (!opts->no_stat_cache) {
            char scpath[FCI_MAX_PATH];
            if (fci_path_join(scpath, sizeof(scpath), cpath, "statcache.bin") == FCI_OK) {
                ctx.statcache = fci_statcache_open(scpath);
                if (ctx.statcache != NULL) {
                    fci_statcache_set_verify(ctx.statcache, ctx.default_verify);
                }
            }
        }
    }

    ctx.runs         = (fci_job_run_t *)calloc(n, sizeof(fci_job_run_t));
    ctx.rem_deps     = (uint32_t *)calloc(n, sizeof(uint32_t));
    ctx.active       = (bool *)calloc(n, sizeof(bool));
    ctx.children     = (uint32_t **)calloc(n, sizeof(uint32_t *));
    ctx.child_counts = (uint32_t *)calloc(n, sizeof(uint32_t));
    ctx.ready        = (uint32_t *)malloc(n * sizeof(uint32_t));
    ctx.mu           = fci_mutex_create();
    ctx.cv           = fci_cond_create();

    if (ctx.runs == NULL || ctx.rem_deps == NULL || ctx.active == NULL ||
        ctx.children == NULL || ctx.child_counts == NULL || ctx.ready == NULL ||
        ctx.mu == NULL || ctx.cv == NULL) {
        fci_remote_cas_close(ctx.remote_cas);
        fci_statcache_close(ctx.statcache);
        free(ctx.runs);
        free(ctx.rem_deps);
        free(ctx.active);
        free(ctx.children);
        free(ctx.child_counts);
        free(ctx.ready);
        fci_mutex_destroy(ctx.mu);
        fci_cond_destroy(ctx.cv);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM initializing scheduler");
    }

    /* Select active jobs (all or target closure) */
    if (opts->only_target != NULL && opts->only_target[0] != '\0') {
        int32_t tidx = fci_pipeline_find_job(pipeline, opts->only_target);
        if (tidx < 0) {
            fci_remote_cas_close(ctx.remote_cas);
            fci_statcache_close(ctx.statcache);
            free(ctx.runs);
            free(ctx.rem_deps);
            free(ctx.active);
            free(ctx.children);
            free(ctx.child_counts);
            free(ctx.ready);
            fci_mutex_destroy(ctx.mu);
            fci_cond_destroy(ctx.cv);
            return fci_err_set(err, FCI_ERR_NOTFOUND, "target job not found: '%s'",
                               opts->only_target);
        }
        mark_target_closure(pipeline, (uint32_t)tidx, ctx.active);
    } else {
        for (size_t i = 0; i < n; ++i) {
            ctx.active[i] = true;
        }
    }

    /* Count children and build adjacency */
    for (size_t v = 0; v < n; ++v) {
        ctx.runs[v].job_id   = pipeline->jobs[v].id;
        ctx.runs[v].job_name = pipeline->jobs[v].name;
        if (!ctx.active[v]) {
            ctx.runs[v].state = FCI_JOB_SKIPPED;
            continue;
        }
        ctx.remaining_active++;
        ctx.rem_deps[v] = (uint32_t)pipeline->jobs[v].dep_count;
        for (size_t d = 0; d < pipeline->jobs[v].dep_count; ++d) {
            ctx.child_counts[pipeline->jobs[v].dep_indices[d]]++;
        }
    }

    uint32_t *cpos = (uint32_t *)calloc(n, sizeof(uint32_t));
    bool adj_ok = (cpos != NULL);
    for (size_t u = 0; adj_ok && u < n; ++u) {
        if (ctx.child_counts[u] > 0) {
            ctx.children[u] = (uint32_t *)malloc((size_t)ctx.child_counts[u] * sizeof(uint32_t));
            if (ctx.children[u] == NULL) {
                adj_ok = false;
            }
        }
    }
    if (!adj_ok) {
        free(cpos);
        fci_remote_cas_close(ctx.remote_cas);
        fci_statcache_close(ctx.statcache);
        for (size_t u = 0; u < n; ++u) free(ctx.children[u]);
        free(ctx.runs);
        free(ctx.rem_deps);
        free(ctx.active);
        free(ctx.children);
        free(ctx.child_counts);
        free(ctx.ready);
        fci_mutex_destroy(ctx.mu);
        fci_cond_destroy(ctx.cv);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM building scheduler graph");
    }

    for (size_t v = 0; v < n; ++v) {
        if (!ctx.active[v]) continue;
        for (size_t d = 0; d < pipeline->jobs[v].dep_count; ++d) {
            uint32_t u = pipeline->jobs[v].dep_indices[d];
            ctx.children[u][cpos[u]++] = (uint32_t)v;
        }
        if (ctx.rem_deps[v] == 0) {
            ready_push_sorted(&ctx, (uint32_t)v);
        }
    }
    free(cpos);

    /* Spawn minimal worker thread pool */
    uint32_t spawn_n = workers;
    if ((size_t)spawn_n > ctx.remaining_active) {
        spawn_n = (uint32_t)ctx.remaining_active;
    }
    if (spawn_n < 1U) {
        spawn_n = 1U;
    }

    fci_thread_t **threads = (fci_thread_t **)calloc(spawn_n, sizeof(fci_thread_t *));
    worker_arg_t  *wargs   = (worker_arg_t *)calloc(spawn_n, sizeof(worker_arg_t));
    if (threads == NULL || wargs == NULL) {
        free(threads);
        free(wargs);
        fci_remote_cas_close(ctx.remote_cas);
        fci_statcache_close(ctx.statcache);
        for (size_t u = 0; u < n; ++u) free(ctx.children[u]);
        free(ctx.runs);
        free(ctx.rem_deps);
        free(ctx.active);
        free(ctx.children);
        free(ctx.child_counts);
        free(ctx.ready);
        fci_mutex_destroy(ctx.mu);
        fci_cond_destroy(ctx.cv);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM creating worker pool");
    }

    ctx.has_base_env_snap = (fci_env_snapshot_build(NULL, 0U, &ctx.base_env_snap, NULL) == FCI_OK);

    uint32_t spawned = 0U;
    for (uint32_t w = 0; w < spawn_n; ++w) {
        wargs[w].ctx       = &ctx;
        wargs[w].worker_id = w;
        threads[w]         = fci_thread_create(worker_thread_fn, &wargs[w]);
        if (threads[w] != NULL) {
            spawned++;
        }
    }
    if (spawned == 0U && ctx.remaining_active > 0U) {
        free(threads);
        free(wargs);
        if (ctx.has_base_env_snap) {
            fci_env_snapshot_free(&ctx.base_env_snap);
        }
        fci_remote_cas_close(ctx.remote_cas);
        fci_statcache_close(ctx.statcache);
        for (size_t u = 0; u < n; ++u) free(ctx.children[u]);
        free(ctx.runs);
        free(ctx.rem_deps);
        free(ctx.active);
        free(ctx.children);
        free(ctx.child_counts);
        free(ctx.ready);
        fci_mutex_destroy(ctx.mu);
        fci_cond_destroy(ctx.cv);
        return fci_err_set(err, FCI_ERR_IO, "failed to create any scheduler worker threads");
    }
    for (uint32_t w = 0; w < spawn_n; ++w) {
        if (threads[w] != NULL) {
            fci_thread_join(threads[w]);
        }
    }

    /* Any pending active jobs left unrun due to fail-fast/upstream failure become SKIPPED */
    summary->runs             = ctx.runs;
    summary->count            = n;
    summary->total_wall_ns    = fci_now_ns() - ctx.pipeline_start_ns;
    summary->self_peak_rss_kb = fci_os_self_peak_rss_kb();
    summary->workers_used     = spawn_n;
    summary->direct_spawns    = ctx.direct_spawns;
    summary->success          = true;

    if (ctx.statcache != NULL) {
        fci_statcache_stats_t scs;
        fci_statcache_stats(ctx.statcache, &scs);
        summary->statcache_hits            = scs.hits;
        summary->statcache_misses          = scs.misses;
        summary->statcache_verified_hits   = scs.verified_hits;
        summary->statcache_tamper_detected = scs.tamper_detected;
        (void)fci_statcache_flush(ctx.statcache, NULL);
        fci_statcache_close(ctx.statcache);
        ctx.statcache = NULL;
    }

    if (ctx.remote_cas != NULL) {
        fci_remote_cas_stats_t rcs;
        fci_remote_cas_stats(ctx.remote_cas, &rcs);
        summary->remote_hits     = rcs.hits;
        summary->remote_misses   = rcs.misses;
        summary->remote_uploads  = rcs.uploads;
        summary->remote_errors   = rcs.errors;
        summary->remote_bytes_rx = rcs.bytes_rx;
        summary->remote_bytes_tx = rcs.bytes_tx;
        fci_remote_cas_close(ctx.remote_cas);
        ctx.remote_cas = NULL;
    }

    for (size_t i = 0; i < n; ++i) {
        fci_job_run_t *r = &ctx.runs[i];
        if (r->state == FCI_JOB_PENDING) {
            r->state = FCI_JOB_SKIPPED;
        }
        summary->total_cpu_ns += (r->user_us + r->sys_us) * 1000ULL;
        if (r->peak_rss_kb > summary->max_job_rss_kb) {
            summary->max_job_rss_kb = r->peak_rss_kb;
        }
        switch (r->state) {
            case FCI_JOB_OK:
                summary->jobs_passed++;
                break;
            case FCI_JOB_CACHED:
                summary->jobs_cached++;
                summary->saved_wall_ns += r->saved_duration_ns;
                break;
            case FCI_JOB_FAILED:
                summary->jobs_failed++;
                if (!pipeline->jobs[i].allow_failure) {
                    summary->success = false;
                }
                break;
            case FCI_JOB_SKIPPED:
                summary->jobs_skipped++;
                break;
            default:
                break;
        }
    }

    free(threads);
    free(wargs);
    if (ctx.has_base_env_snap) {
        fci_env_snapshot_free(&ctx.base_env_snap);
    }
    for (size_t u = 0; u < n; ++u) free(ctx.children[u]);
    free(ctx.rem_deps);
    free(ctx.active);
    free(ctx.children);
    free(ctx.child_counts);
    free(ctx.ready);
    fci_mutex_destroy(ctx.mu);
    fci_cond_destroy(ctx.cv);
    return FCI_OK;
}

void fci_run_summary_free(fci_run_summary_t *summary) {
    if (summary == NULL) {
        return;
    }
    if (summary->runs != NULL) {
        for (size_t i = 0; i < summary->count; ++i) {
            free(summary->runs[i].stdout_buf);
            free(summary->runs[i].stderr_buf);
        }
        free(summary->runs);
    }
    memset(summary, 0, sizeof(*summary));
}
