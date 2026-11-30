/* FastCi - Critical-path parallel DAG scheduler with CPU/RAM admission & CAS.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/sched.h"
#include "fastci/dep_scan.h"
#include "fastci/os.h"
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
            if (strcmp(merged[k].key, job->env[i].key) == 0) {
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

static fci_status_t hash_input_file(fci_statcache_t *sc, const char *fpath,
                                    fci_digest_t *out_digest, fci_err_t *err) {
    if (sc != NULL) {
        return fci_statcache_hash_file(sc, fpath, out_digest, NULL, NULL, err);
    }
    return fci_blake3_file(fpath, out_digest, NULL, err);
}

static fci_status_t compute_action_key(const fci_pipeline_t *p,
                                       const fci_job_t *job,
                                       const fci_job_run_t *runs,
                                       const fci_env_kv_t *merged_env, size_t merged_env_n,
                                       fci_statcache_t *sc,
                                       fci_digest_t *out_key, fci_err_t *err) {
    fci_blake3_t h;
    fci_blake3_init(&h);

    hash_str_field(&h, "fastci-action-v1");
    hash_str_field(&h, fci_os_host_name());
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

    /* Sorted merged environment */
    hash_str_field(&h, "env");
    for (size_t i = 0; i < merged_env_n; ++i) {
        hash_str_field(&h, merged_env[i].key);
        hash_str_field(&h, merged_env[i].val);
    }

    /* Upstream dependency action keys (Merkle-DAG invalidation) */
    hash_str_field(&h, "deps");
    for (size_t d = 0; d < job->dep_count; ++d) {
        uint32_t dep = job->dep_indices[d];
        hash_str_field(&h, p->jobs[dep].id);
        if (runs[dep].has_action_key) {
            fci_blake3_update(&h, runs[dep].action_key.bytes, 32U);
        }
    }

    /* Declared output paths */
    hash_str_field(&h, "outputs");
    for (size_t i = 0; i < job->outputs_count; ++i) {
        hash_str_field(&h, job->outputs[i]);
    }

    /* Explicit input files / directories */
    hash_str_field(&h, "inputs");
    for (size_t i = 0; i < job->inputs_count; ++i) {
        char full[FCI_MAX_PATH];
        fci_status_t st = fci_path_join(full, sizeof(full), p->workspace_root, job->inputs[i]);
        if (st != FCI_OK) return st;

        fci_stat_t fst;
        if (fci_stat(full, &fst) != FCI_OK || !fst.exists) {
            return fci_err_set(err, FCI_ERR_NOTFOUND,
                               "job '%s' input not found: %s", job->id, job->inputs[i]);
        }
        hash_str_field(&h, job->inputs[i]);
        if (fst.is_dir) {
            fci_str_list_t files;
            memset(&files, 0, sizeof(files));
            st = fci_walk_files(full, true, &files, err);
            if (st != FCI_OK) {
                return st;
            }
            for (size_t k = 0; k < files.count; ++k) {
                char fpath[FCI_MAX_PATH];
                st = fci_path_join(fpath, sizeof(fpath), full, files.paths[k]);
                if (st != FCI_OK) {
                    fci_str_list_free(&files);
                    return st;
                }
                fci_digest_t fdig;
                st = hash_input_file(sc, fpath, &fdig, err);
                if (st != FCI_OK) {
                    fci_str_list_free(&files);
                    return st;
                }
                hash_str_field(&h, files.paths[k]);
                fci_blake3_update(&h, fdig.bytes, 32U);
            }
            fci_str_list_free(&files);
        } else {
            fci_digest_t fdig;
            st = hash_input_file(sc, full, &fdig, err);
            if (st != FCI_OK) {
                return st;
            }
            fci_blake3_update(&h, fdig.bytes, 32U);
        }
    }

    /* Automatic transitive multi-language dependency graph digest */
    if (job->scan_c_deps_count > 0) {
        hash_str_field(&h, "deps_graph");
        hash_str_field(&h, fci_lang_name(job->scan_deps_lang));
        fci_dep_scan_result_t dres;
        fci_status_t st = fci_dep_scan(job->scan_deps_lang,
                                       p->workspace_root,
                                       job->scan_c_deps, job->scan_c_deps_count,
                                       job->include_dirs, job->include_dirs_count,
                                       sc, false, &dres, err);
        if (st != FCI_OK) {
            return st;
        }
        fci_blake3_update(&h, dres.combined_digest.bytes, 32U);
        fci_dep_scan_result_free(&dres);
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
    fci_statcache_t        *statcache;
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
} sched_ctx_t;

typedef struct {
    sched_ctx_t *ctx;
    uint32_t     worker_id;
} worker_arg_t;

/* Pick highest critical-path-weight ready job that fits CPU/RAM budgets */
static bool pick_next_job(sched_ctx_t *ctx, uint32_t *job_idx_out) {
    if (ctx->ready_count == 0 || ctx->abort_pipeline) {
        return false;
    }

    size_t   best_pos    = SIZE_MAX;
    uint32_t best_weight = 0;

    for (size_t i = 0; i < ctx->ready_count; ++i) {
        uint32_t         idx = ctx->ready[i];
        const fci_job_t *j   = &ctx->pipeline->jobs[idx];

        bool fits_cpu = (ctx->used_cpu_slots + j->cpu_slots <= ctx->max_cpu_slots);
        bool fits_ram = (ctx->used_ram_mb + (uint64_t)j->mem_mb <= ctx->max_ram_mb);

        /* Deadlock prevention: if no jobs are currently running, admit regardless of cap */
        if ((fits_cpu && fits_ram) || ctx->running_count == 0) {
            if (best_pos == SIZE_MAX || j->critical_path_weight > best_weight) {
                best_pos    = i;
                best_weight = j->critical_path_weight;
            }
        }
    }

    if (best_pos == SIZE_MAX) {
        return false;
    }

    uint32_t picked = ctx->ready[best_pos];
    /* Swap-remove from ready array */
    ctx->ready[best_pos] = ctx->ready[ctx->ready_count - 1U];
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
        st = compute_action_key(p, job, ctx->runs, merged_env, merged_env_n,
                                ctx->statcache, &run->action_key, &err);
        if (st == FCI_OK) {
            run->has_action_key = true;
        } else if (job->inputs_count > 0 || job->scan_c_deps_count > 0) {
            run->state       = FCI_JOB_FAILED;
            run->exit_code   = -1;
            run->duration_ns = fci_now_ns() - t0;
            (void)snprintf(run->error_msg, sizeof(run->error_msg), "%s", err.msg);
            free(merged_env);
            return;
        }
    }

    /* 1. Try CAS lookup */
    if (ctx->cas_ready && ctx->opts->use_cache && job->cacheable && run->has_action_key) {
        fci_cas_restore_t rest;
        fci_err_clear(&err);
        if (fci_cas_get(&ctx->cas, &run->action_key, p->workspace_root, &rest, &err) == FCI_OK &&
            rest.hit) {
            run->state               = FCI_JOB_CACHED;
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

    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv             = run_argv;
    pspec.argc             = run_argc;
    pspec.cwd              = cwd_full;
    pspec.env              = merged_env;
    pspec.env_count        = merged_env_n;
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

    /* 3. Populate CAS on clean success */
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
        } else if (job->outputs_count > 0) {
            /* Declared output was missing -> fail job so build artifacts are strictly verified */
            run->state = FCI_JOB_FAILED;
            (void)snprintf(run->error_msg, sizeof(run->error_msg),
                           "CAS store failed: %s", cerr.msg);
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
                    ctx->ready[ctx->ready_count++] = child;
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

    ctx.max_cpu_slots = workers;
    ctx.max_ram_mb    = ram_cap;

    /* Open CAS if caching is enabled */
    if (opts->use_cache && !opts->dry_run) {
        const char *cdir = (opts->cache_dir != NULL && opts->cache_dir[0] != '\0')
                           ? opts->cache_dir
                           : pipeline->cache_dir;
        char cpath[FCI_MAX_PATH];
        if (cdir != NULL && (cdir[0] == '/' || (cdir[0] != '\0' && cdir[1] == ':'))) {
            (void)snprintf(cpath, sizeof(cpath), "%s", cdir);
        } else {
            fci_status_t st = fci_path_join(cpath, sizeof(cpath), pipeline->workspace_root,
                                            cdir ? cdir : ".fastci/cache");
            if (st != FCI_OK) return st;
        }
        fci_status_t cst = fci_cas_open(&ctx.cas, cpath, workers, err);
        if (cst != FCI_OK) {
            return cst;
        }
        ctx.cas_ready = true;

        if (!opts->no_stat_cache) {
            char scpath[FCI_MAX_PATH];
            if (fci_path_join(scpath, sizeof(scpath), cpath, "statcache.bin") == FCI_OK) {
                ctx.statcache = fci_statcache_open(scpath);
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
            ctx.ready[ctx.ready_count++] = (uint32_t)v;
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

    for (uint32_t w = 0; w < spawn_n; ++w) {
        wargs[w].ctx       = &ctx;
        wargs[w].worker_id = w;
        threads[w]         = fci_thread_create(worker_thread_fn, &wargs[w]);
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
        summary->statcache_hits   = scs.hits;
        summary->statcache_misses = scs.misses;
        (void)fci_statcache_flush(ctx.statcache, NULL);
        fci_statcache_close(ctx.statcache);
        ctx.statcache = NULL;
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
