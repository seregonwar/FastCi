/* FastCi - Hardened C17 + Assembly CI/CD acceleration engine CLI.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/asm_kernels.h"
#include "fastci/bench.h"
#include "fastci/cas.h"
#include "fastci/ccache.h"
#include "fastci/cpu.h"
#include "fastci/dep_scan.h"
#include "fastci/dist_service.h"
#include "fastci/dist_worker.h"
#include "fastci/err.h"
#include "fastci/hash.h"
#include "fastci/manifest.h"
#include "fastci/os.h"
#include "fastci/remote_cas.h"
#include "fastci/report.h"
#include "fastci/sched.h"
#include "fastci/statcache.h"
#include "fastci/types.h"

#include "json_pal.h"
#include "slz.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#  include <fcntl.h>
#  include <io.h>
#endif

static char  *g_scrubbed_secrets[16];
static size_t g_scrubbed_secret_count = 0U;

static void main_free_scrubbed_secrets(void) {
    for (size_t i = 0U; i < g_scrubbed_secret_count; ++i) {
        if (g_scrubbed_secrets[i] != NULL) {
            size_t n = strlen(g_scrubbed_secrets[i]);
            volatile unsigned char *p = (volatile unsigned char *)g_scrubbed_secrets[i];
            for (size_t k = 0U; k < n; ++k) p[k] = 0U;
            free(g_scrubbed_secrets[i]);
            g_scrubbed_secrets[i] = NULL;
        }
    }
    g_scrubbed_secret_count = 0U;
}

/* Duplicate a CLI secret flag and scrub argv in-place (best-effort ps hygiene;
 * callers should still prefer FASTCI_REMOTE_TOKEN / FASTCI_DIST_TOKEN env vars). */
static const char *main_take_secret_arg(char *arg) {
    if (arg == NULL) return NULL;
    size_t len = strlen(arg);
    if (len == 0U || g_scrubbed_secret_count >= 16U) return arg;
    char *copy = (char *)malloc(len + 1U);
    if (copy == NULL) return arg;
    memcpy(copy, arg, len + 1U);
    if (g_scrubbed_secret_count == 0U) {
        (void)atexit(main_free_scrubbed_secrets);
    }
    g_scrubbed_secrets[g_scrubbed_secret_count++] = copy;
    memset(arg, 'x', len);
    return copy;
}

/* FASTCI_REMOTE_CACHE is the historical env name; FASTCI_REMOTE_URL is a new alias. */
static const char *main_remote_env_url(void) {
    const char *u = fci_getenv("FASTCI_REMOTE_CACHE");
    if (u == NULL || u[0] == '\0') u = fci_getenv("FASTCI_REMOTE_URL");
    return (u != NULL && u[0] != '\0') ? u : NULL;
}

static bool main_parse_u64_range(const char *s, uint64_t min_v, uint64_t max_v,
                                 uint64_t *out) {
    if (s == NULL || s[0] < '0' || s[0] > '9' || out == NULL) return false;
    errno = 0;
    char *end = NULL;
    unsigned long long v = strtoull(s, &end, 10);
    if (errno != 0 || end == NULL || *end != '\0') return false;
    if ((uint64_t)v < min_v || (uint64_t)v > max_v) return false;
    *out = (uint64_t)v;
    return true;
}

static void print_usage(void) {
    fprintf(stdout,
        "FastCi %s - A cross-platform acceleration engine for modern CI/CD pipelines\n"
        "Accelerates GitHub Actions, GitLab CI, LocalCI, and local builds without replacing them.\n"
        "License: GPL-3.0-only\n\n"
        "Usage:\n"
        "  fastci run          [-f fastci.json] [-j N] [--ram MB] [--target ID]\n"
        "                      [--cache-dir DIR] [--no-cache] [--no-stat-cache]\n"
        "                      [--verify-inputs fast|sample|strict]\n"
        "                      [--remote-cache URL] [--remote-read-only]\n"
        "                      [--keep-going] [--dry-run] [--report FILE]\n"
        "                      [--trace FILE] [--summary FILE] [-v]\n"
        "                      (external scanners: top-level \"hooks\" + job \"dep_hook\", see fastci/hooks.h)\n"
        "  fastci init         [--dir DIR] [-o fastci.json] [--force]\n"
        "  fastci validate     [-f fastci.json]\n"
        "  fastci plan         [-f fastci.json]\n"
        "  fastci wrap         [--cache-dir DIR] [--remote-cache URL] [--remote-read-only]\n"
        "                      [--verify-inputs fast|sample|strict] [-v] -- <tool> <args...>\n"
        "                      (also works directly as CMAKE_C_COMPILER_LAUNCHER / RUSTC_WRAPPER)\n"
        "                      (external scanner hook: FASTCI_HOOKS_FILE=FILE [FASTCI_DEP_HOOK=NAME])\n"
        "  fastci cc           (alias for 'fastci wrap')\n"
        "  fastci remote-serve --dir DIR [--host 127.0.0.1] [--port 8980]\n"
        "                      [--workers N] [--max-mb N] [--read-only] [--max-requests N]\n"
        "                      (auth: set FASTCI_REMOTE_TOKEN / FASTCI_REMOTE_READ_TOKEN / FASTCI_REMOTE_SIGN_KEY)\n"
        "  fastci dist-serve   [--host H] [--port N]\n"
        "                      [--max-jobs N] [--worker-ttl-ms N] [--job-ttl-ms N]\n"
        "                      [--state-file PATH] [--save-interval-ms N]\n"
        "                      [--max-pending-jobs N] [--max-running-jobs N]\n"
        "                      [--max-slots-per-worker N] [--max-jobs-per-worker N] [--quiet]\n"
        "                      (auth: set FASTCI_DIST_TOKEN)\n"
        "  fastci dist-worker  --scheduler URL --cas URL --id ID --cc PATH\n"
        "                      [--slots N] [--work DIR] [--compiler-id HEX]\n"
        "                      [--toolchain-tag TAG] [--toolchain-hash]\n"
        "                      [--sandbox auto|off|rlimit|bwrap] [--bwrap PATH]\n"
        "                      [--sandbox-mem-mb N] [--sandbox-max-procs N]\n"
        "                      (auth: set FASTCI_DIST_TOKEN / FASTCI_DIST_CAS_TOKEN)\n"
        "  fastci dist-info    (print this build's distributed support)\n"
        "  fastci doctor       [--cache-dir DIR] [--remote-cache URL] [--json]\n",
        FCI_VERSION_STR);
    fprintf(stdout,
        "  Remote cache URL schemes (--remote-cache URL or FASTCI_REMOTE_CACHE / FASTCI_REMOTE_URL):\n"
        "    file:///path | http://host:port[/prefix] | https://host[:port][/prefix]\n"
        "    redis://[user[:password]@]host[:port][/prefix]  (RESP2 plaintext; rediss:// rejected)\n"
        "    s3://bucket[/prefix]?endpoint=http(s)://host[:port][&region=REGION]\n"
        "      (path-style S3-compatible gateway; Bearer token only, no AWS SigV4)\n"
        "  fastci deps         [--lang auto|c|asm|rust|go|zig|python|js|java|csharp|swift]\n"
        "                      [-I DIR]... [-w DIR] [--json] <files...>\n"
        "  fastci hash         <path...>\n"
        "  fastci pack         <out.slz> <inputs...> [--codec lz4|store|zstd] [-j N]\n"
        "  fastci unpack       <archive> <dest_dir> [-j N]\n"
        "  fastci cache        <stats|zero|gc|clear> [--cache-dir DIR] [--max-mb N] [--json]\n"
        "  fastci stats        (alias for 'fastci cache stats': hits, misses, why uncacheable)\n"
        "  fastci metrics      [--cache-dir DIR] [--format prometheus|otel-json]\n"
        "                      (export cache/CAS stats as Prometheus 0.0.4 or OTLP JSON)\n"
        "  fastci report       [--cache-dir DIR] [--top N] [--json]\n"
        "                      (hits/misses, time saved, heaviest entries, near-hits)\n"
        "  fastci emit-gha     [-f fastci.json] [-o .github/workflows/fastci.yml]\n"
        "                      [--unsafe-win-defender-exclude]\n"
        "  fastci bench        [--iters N] [--json]\n"
        "  fastci version\n\n"
        "Authentication (recommended via environment variables — CLI --token/--remote-token\n"
        "flags remain supported for compatibility but are visible in ps before startup):\n"
        "  FASTCI_REMOTE_URL        Alias for FASTCI_REMOTE_CACHE (selects any backend URL)\n"
        "  FASTCI_REMOTE_TOKEN      Bearer token for Remote CAS read/write (HTTP/HTTPS/S3 gateway)\n"
        "  FASTCI_REMOTE_READ_TOKEN Read-only Bearer token for PR builds (remote-serve)\n"
        "  FASTCI_REMOTE_SIGN_KEY   HMAC-BLAKE3 key for action manifest authentication (file/HTTP)\n"
        "  FASTCI_REDIS_PASSWORD    Redis AUTH password when absent from redis:// URL\n"
        "  FASTCI_S3_ENDPOINT       Fallback http(s):// gateway endpoint for s3:// URLs\n"
        "  FASTCI_DIST_TOKEN        Bearer token for dist-serve / dist-worker / cc --dist-url\n"
        "  FASTCI_DIST_CAS_TOKEN    Optional separate CAS Bearer token for dist-worker\n");
}

static int cmd_version(void) {
    const fci_cpu_caps_t *caps = fci_cpu_caps();
    printf("FastCi %s\n", FCI_VERSION_STR);
    printf("  Host        : %s (%u logical CPUs, %llu MiB RAM)\n",
           fci_os_host_name(), fci_os_cpu_count(), (unsigned long long)fci_os_total_ram_mb());
    printf("  Runtime     : %s\n",
           FCI_IS_FILC
               ? (FCI_HAS_ASM_KERNELS
                      ? "Fil-C (memory-safe C; ASM kernels outside Fil-C — build with -DFASTCI_ASM=OFF for 100% Fil-C)"
                      : "Fil-C (100% memory-safe pure C)")
               : "Native C17");
    printf("  ASM Kernels : %s (SSE2=%d SSE4.2=%d AVX2=%d NEON=%d ARM-CRC32=%d)\n",
           FCI_HAS_ASM_KERNELS ? "enabled" : "portable-c-fallback",
           caps->has_sse2 ? 1 : 0, caps->has_sse42 ? 1 : 0, caps->has_avx2 ? 1 : 0,
           caps->has_neon ? 1 : 0, caps->has_arm_crc32 ? 1 : 0);
    printf("  Libraries   : sJson %s | slibz %s (zstd=%s)\n",
           SJSON_VERSION, slz_version_string(), slz_has_zstd() ? "yes" : "no");
    printf("  License     : GPL-3.0-only\n");
    return 0;
}

static int cmd_validate_or_plan(int argc, char **argv, bool show_plan) {
    const char *manifest  = "fastci.json";
    const char *workspace = NULL;
    bool        have_pos  = false;

    for (int i = 2; i < argc; ++i) {
        if ((strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--file") == 0 ||
             strcmp(argv[i], "--manifest") == 0) &&
            i + 1 < argc) {
            manifest = argv[++i];
        } else if ((strcmp(argv[i], "-w") == 0 || strcmp(argv[i], "--workspace") == 0) &&
                   i + 1 < argc) {
            workspace = argv[++i];
        } else if (argv[i][0] != '-' && !have_pos) {
            manifest = argv[i];
            have_pos = true;
        } else {
            fprintf(stderr, "fastci: unknown option '%s'\n", argv[i]);
            return 2;
        }
    }

    fci_pipeline_t p;
    fci_err_t      err;
    fci_err_clear(&err);
    if (fci_manifest_load(manifest, workspace, &p, &err) != FCI_OK) {
        fprintf(stderr, "fastci: %s\n", err.msg);
        return 1;
    }

    if (!show_plan) {
        printf("OK: '%s' (%zu jobs, DAG acyclic, cache='%s')\n",
               p.name, p.job_count, p.cache_dir);
    } else {
        printf("Pipeline: %s (%zu jobs, topological critical-path order)\n",
               p.name, p.job_count);
        printf("  %-4s %-28s %-6s %-8s %-7s %-6s %s\n",
               "Rank", "Job ID", "Slots", "RAM(MB)", "CritWt", "Cache", "Needs");
        for (size_t i = 0; i < p.job_count; ++i) {
            const fci_job_t *j = &p.jobs[p.topo_order[i]];
            printf("  %-4zu %-28s %-6u %-8u %-7u %-6s ",
                   i, j->id, j->cpu_slots, j->mem_mb, j->critical_path_weight,
                   j->cacheable ? "yes" : "no");
            if (j->dep_count == 0) {
                printf("-");
            } else {
                for (size_t d = 0; d < j->dep_count; ++d) {
                    printf("%s%s", (d > 0) ? "," : "", p.jobs[j->dep_indices[d]].id);
                }
            }
            printf("\n");
        }
    }

    fci_pipeline_destroy(&p);
    return 0;
}

static int cmd_run(int argc, char **argv) {
    const char *manifest     = "fastci.json";
    const char *workspace    = NULL;
    const char *report_path  = NULL;
    const char *trace_path   = NULL;
    const char *summary_path = NULL;

    fci_sched_opts_t opts;
    memset(&opts, 0, sizeof(opts));
    opts.use_cache = true;
    opts.fail_fast = true;

    bool have_pos = false;
    for (int i = 2; i < argc; ++i) {
        if ((strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--file") == 0 ||
             strcmp(argv[i], "--manifest") == 0) &&
            i + 1 < argc) {
            manifest = argv[++i];
        } else if ((strcmp(argv[i], "-w") == 0 || strcmp(argv[i], "--workspace") == 0) &&
                   i + 1 < argc) {
            workspace = argv[++i];
        } else if ((strcmp(argv[i], "-j") == 0 || strcmp(argv[i], "--workers") == 0) &&
                   i + 1 < argc) {
            opts.max_workers = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--ram") == 0 && i + 1 < argc) {
            opts.max_ram_mb = (uint64_t)strtoull(argv[++i], NULL, 10);
        } else if ((strcmp(argv[i], "-t") == 0 || strcmp(argv[i], "--target") == 0) &&
                   i + 1 < argc) {
            opts.only_target = argv[++i];
        } else if ((strcmp(argv[i], "--cache-dir") == 0 || strcmp(argv[i], "--cache") == 0) &&
                   i + 1 < argc) {
            opts.cache_dir = argv[++i];
        } else if (strcmp(argv[i], "--no-cache") == 0) {
            opts.use_cache = false;
        } else if (strcmp(argv[i], "--no-stat-cache") == 0) {
            opts.no_stat_cache = true;
        } else if (strcmp(argv[i], "--verify-inputs") == 0 && i + 1 < argc) {
            const char *vname = argv[++i];
            if (!fci_statcache_verify_from_name(vname, &opts.verify_inputs)) {
                fprintf(stderr, "fastci run: invalid --verify-inputs '%s' (expected fast|sample|strict)\n",
                        vname);
                return 2;
            }
            opts.has_verify_inputs = true;
        } else if (strcmp(argv[i], "--remote-cache") == 0 && i + 1 < argc) {
            opts.remote_cache_url = argv[++i];
        } else if (strcmp(argv[i], "--remote-token") == 0 && i + 1 < argc) {
            opts.remote_token = main_take_secret_arg(argv[++i]);
        } else if (strcmp(argv[i], "--remote-sign-key") == 0 && i + 1 < argc) {
            opts.remote_sign_key = main_take_secret_arg(argv[++i]);
        } else if (strcmp(argv[i], "--remote-read-only") == 0) {
            opts.remote_read_only = true;
        } else if (strcmp(argv[i], "--keep-going") == 0) {
            opts.fail_fast = false;
        } else if (strcmp(argv[i], "--dry-run") == 0) {
            opts.dry_run = true;
        } else if (strcmp(argv[i], "--report") == 0 && i + 1 < argc) {
            report_path = argv[++i];
        } else if (strcmp(argv[i], "--trace") == 0 && i + 1 < argc) {
            trace_path = argv[++i];
        } else if (strcmp(argv[i], "--summary") == 0 && i + 1 < argc) {
            summary_path = argv[++i];
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--verbose") == 0) {
            opts.verbose = true;
        } else if (argv[i][0] != '-' && !have_pos) {
            manifest = argv[i];
            have_pos = true;
        } else {
            fprintf(stderr, "fastci run: unknown option '%s'\n", argv[i]);
            return 2;
        }
    }
    if (opts.remote_cache_url == NULL || opts.remote_cache_url[0] == '\0') {
        opts.remote_cache_url = main_remote_env_url();
    }

    fci_pipeline_t p;
    fci_err_t      err;
    fci_err_clear(&err);
    if (fci_manifest_load(manifest, workspace, &p, &err) != FCI_OK) {
        fprintf(stderr, "fastci: %s\n", err.msg);
        return 1;
    }

    fci_run_summary_t summary;
    if (fci_sched_run(&p, &opts, &summary, &err) != FCI_OK) {
        fprintf(stderr, "fastci: %s\n", err.msg);
        fci_pipeline_destroy(&p);
        return 1;
    }

    /* Emit failure logs if any job failed */
    for (size_t i = 0; i < summary.count; ++i) {
        const fci_job_run_t *r = &summary.runs[i];
        if (r->state == FCI_JOB_FAILED) {
            fprintf(stderr, "\n--- FAILED JOB: %s (exit=%d) %s ---\n",
                    r->job_id, r->exit_code, r->error_msg);
            if (r->stdout_buf != NULL && r->stdout_len > 0) {
                (void)fwrite(r->stdout_buf, 1, r->stdout_len, stderr);
                if (r->stdout_buf[r->stdout_len - 1U] != '\n') fprintf(stderr, "\n");
            }
            if (r->stderr_buf != NULL && r->stderr_len > 0) {
                (void)fwrite(r->stderr_buf, 1, r->stderr_len, stderr);
                if (r->stderr_buf[r->stderr_len - 1U] != '\n') fprintf(stderr, "\n");
            }
        }
    }

    if (report_path != NULL && fci_report_write_json(report_path, &p, &summary, &err) != FCI_OK) {
        fprintf(stderr, "fastci: warning writing report: %s\n", err.msg);
    }
    if (trace_path != NULL && fci_report_write_trace(trace_path, &p, &summary, &err) != FCI_OK) {
        fprintf(stderr, "fastci: warning writing trace: %s\n", err.msg);
    }
    if (summary_path != NULL &&
        fci_report_write_markdown(summary_path, &p, &summary, &err) != FCI_OK) {
        fprintf(stderr, "fastci: warning writing summary: %s\n", err.msg);
    }

    printf("FastCi [%s] %s | wall=%.1fms saved=%.1fms | ok=%u cached=%u failed=%u skipped=%u"
           " | sc=%llu/%llu remote=%llu/%llu direct=%u | rss=%lluKiB\n",
           p.name,
           summary.success ? "PASS" : "FAIL",
           (double)summary.total_wall_ns / 1e6,
           (double)summary.saved_wall_ns / 1e6,
           summary.jobs_passed, summary.jobs_cached,
           summary.jobs_failed, summary.jobs_skipped,
           (unsigned long long)summary.statcache_hits,
           (unsigned long long)summary.statcache_misses,
           (unsigned long long)summary.remote_hits,
           (unsigned long long)summary.remote_uploads,
           summary.direct_spawns,
           (unsigned long long)summary.self_peak_rss_kb);

    int rc = summary.success ? 0 : 1;
    fci_run_summary_free(&summary);
    fci_pipeline_destroy(&p);
    return rc;
}

static int cmd_cc(int argc, char **argv) {
    fci_ccache_opts_t opts;
    memset(&opts, 0, sizeof(opts));

    int  cmd_start    = -1;
    bool saw_dashdash = false;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--") == 0) {
            cmd_start    = i + 1;
            saw_dashdash = true;
            break;
        } else if (strcmp(argv[i], "--cache-dir") == 0) {
            if (i + 1 >= argc) { fprintf(stderr, "fastci cc: --cache-dir requires a value\n"); return 2; }
            opts.cache_dir = argv[++i];
        } else if (strcmp(argv[i], "--remote-cache") == 0) {
            if (i + 1 >= argc) { fprintf(stderr, "fastci cc: --remote-cache requires a value\n"); return 2; }
            opts.remote_url = argv[++i];
        } else if (strcmp(argv[i], "--remote-token") == 0) {
            if (i + 1 >= argc) { fprintf(stderr, "fastci cc: --remote-token requires a value\n"); return 2; }
            opts.remote_token = main_take_secret_arg(argv[++i]);
        } else if (strcmp(argv[i], "--remote-sign-key") == 0) {
            if (i + 1 >= argc) { fprintf(stderr, "fastci cc: --remote-sign-key requires a value\n"); return 2; }
            opts.remote_sign_key = main_take_secret_arg(argv[++i]);
        } else if (strcmp(argv[i], "--remote-read-only") == 0) {
            opts.remote_read_only = true;
        } else if (strcmp(argv[i], "--dist-url") == 0) {
            if (i + 1 >= argc) { fprintf(stderr, "fastci cc: --dist-url requires a value\n"); return 2; }
            opts.dist_url = argv[++i];
        } else if (strcmp(argv[i], "--dist-token") == 0) {
            if (i + 1 >= argc) { fprintf(stderr, "fastci cc: --dist-token requires a value\n"); return 2; }
            opts.dist_token = main_take_secret_arg(argv[++i]);
        } else if (strcmp(argv[i], "--dist-cas") == 0) {
            if (i + 1 >= argc) { fprintf(stderr, "fastci cc: --dist-cas requires a value\n"); return 2; }
            opts.dist_cas_url = argv[++i];
        } else if (strcmp(argv[i], "--dist-cas-token") == 0) {
            if (i + 1 >= argc) { fprintf(stderr, "fastci cc: --dist-cas-token requires a value\n"); return 2; }
            opts.dist_cas_token = main_take_secret_arg(argv[++i]);
        } else if (strcmp(argv[i], "--dist-compiler-id") == 0) {
            if (i + 1 >= argc) { fprintf(stderr, "fastci cc: --dist-compiler-id requires a value\n"); return 2; }
            opts.dist_compiler_id = argv[++i];
        } else if (strcmp(argv[i], "--dist-timeout-ms") == 0) {
            if (i + 1 >= argc) { fprintf(stderr, "fastci cc: --dist-timeout-ms requires a value\n"); return 2; }
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 100ULL, 3600000ULL, &v)) {
                fprintf(stderr, "fastci cc: invalid --dist-timeout-ms (expected 100..3600000)\n");
                return 2;
            }
            opts.dist_timeout_ms = (uint32_t)v;
        } else if (strcmp(argv[i], "--verify-inputs") == 0) {
            if (i + 1 >= argc) { fprintf(stderr, "fastci cc: --verify-inputs requires a value\n"); return 2; }
            const char *vname = argv[++i];
            if (!fci_statcache_verify_from_name(vname, &opts.verify_inputs)) {
                fprintf(stderr, "fastci wrap: invalid --verify-inputs '%s'\n", vname);
                return 2;
            }
            opts.has_verify_inputs = true;
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--verbose") == 0) {
            opts.verbose = true;
        } else if (strcmp(argv[i], "--no-cache") == 0) {
            opts.disabled = true;
        } else {
            /* Allow omitting `--` if compiler name is passed directly */
            cmd_start = i;
            break;
        }
    }

    if (opts.remote_url == NULL || opts.remote_url[0] == '\0') {
        opts.remote_url = main_remote_env_url();
    }

    /* `fastci cc -c x.c ...` (e.g. CC="fastci cc" in a Makefile, or launching a compiler that
     * is literally named `cc`): without explicit `--`, a leading `-` option means `cc` itself
     * is the compiler. After `--`, the first token must be an actual compiler command. */
    bool cc_is_compiler = !saw_dashdash && cmd_start >= 0 && cmd_start < argc &&
                          argv[cmd_start][0] == '-' && strcmp(argv[1], "cc") == 0;
    if (cmd_start < 0 || cmd_start >= argc ||
        (saw_dashdash && argv[cmd_start][0] == '-')) {
        fprintf(stderr, "fastci cc: missing compiler command after '--'\n");
        return 2;
    }

    const char **exec_argv = (const char **)(argv + cmd_start);
    size_t       exec_argc = (size_t)(argc - cmd_start);
    const char **owned     = NULL;
    if (cc_is_compiler) {
        owned = (const char **)calloc(exec_argc + 2U, sizeof(const char *));
        if (owned == NULL) return 1;
        owned[0] = "cc";
        memcpy(owned + 1, exec_argv, exec_argc * sizeof(const char *));
        exec_argv = owned;
        exec_argc += 1U;
    }

    fci_ccache_stats_t stats;
    fci_err_t          err;
    fci_err_clear(&err);
    fci_status_t rc = fci_ccache_exec(&opts, (const char *const *)exec_argv, exec_argc, &stats, &err);
    free(owned);
    if (rc != FCI_OK) {
        fprintf(stderr, "fastci cc: %s\n", err.msg);
        return 1;
    }
    return stats.exit_code;
}

static int cmd_hash(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "fastci hash: specify one or more file or directory paths\n");
        return 2;
    }
    fci_err_t err;
    for (int i = 2; i < argc; ++i) {
        fci_err_clear(&err);
        fci_stat_t st;
        if (fci_stat(argv[i], &st) != FCI_OK || !st.exists) {
            fprintf(stderr, "fastci hash: not found: %s\n", argv[i]);
            return 1;
        }
        if (st.is_dir) {
            fci_str_list_t files;
            memset(&files, 0, sizeof(files));
            if (fci_walk_files(argv[i], true, &files, &err) != FCI_OK) {
                fprintf(stderr, "fastci hash: %s\n", err.msg);
                return 1;
            }
            fci_blake3_t h;
            fci_blake3_init(&h);
            uint64_t total_bytes = 0;
            for (size_t k = 0; k < files.count; ++k) {
                char fp[FCI_MAX_PATH];
                if (fci_path_join(fp, sizeof(fp), argv[i], files.paths[k]) != FCI_OK) {
                    fprintf(stderr, "fastci hash: path too long: %s/%s\n",
                            argv[i], files.paths[k]);
                    fci_str_list_free(&files);
                    return 1;
                }
                fci_digest_t fd;
                uint64_t     nb = 0;
                if (fci_blake3_file(fp, &fd, &nb, &err) != FCI_OK) {
                    fprintf(stderr, "fastci hash: %s\n", err.msg);
                    fci_str_list_free(&files);
                    return 1;
                }
                total_bytes += nb;
                fci_blake3_update(&h, files.paths[k], strlen(files.paths[k]) + 1U);
                fci_blake3_update(&h, fd.bytes, 32U);
            }
            fci_digest_t d;
            fci_blake3_final(&h, &d);
            char hex[65];
            fci_digest_to_hex(&d, hex);
            printf("%s  dir(%zu files, %llu B)  %s\n",
                   hex, files.count, (unsigned long long)total_bytes, argv[i]);
            fci_str_list_free(&files);
        } else {
            fci_digest_t d;
            uint64_t     nb = 0;
            if (fci_blake3_file(argv[i], &d, &nb, &err) != FCI_OK) {
                fprintf(stderr, "fastci hash: %s\n", err.msg);
                return 1;
            }
            char hex[65];
            fci_digest_to_hex(&d, hex);
            printf("%s  %llu B  %s\n", hex, (unsigned long long)nb, argv[i]);
        }
    }
    return 0;
}

static int cmd_pack(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "Usage: fastci pack <out.slz> <inputs...> [--codec lz4|store|zstd] [-j N]\n");
        return 2;
    }
    const char *out_path = argv[2];
    int         codec    = SLZ_CODEC_LZ4;
    uint32_t    threads  = 0;

    const char **inputs = (const char **)calloc((size_t)argc, sizeof(const char *));
    size_t       nin    = 0;
    if (inputs == NULL) return 1;

    for (int i = 3; i < argc; ++i) {
        if (strcmp(argv[i], "--codec") == 0 && i + 1 < argc) {
            const char *c = argv[++i];
            if (strcmp(c, "lz4") == 0)        codec = SLZ_CODEC_LZ4;
            else if (strcmp(c, "store") == 0) codec = SLZ_CODEC_STORE;
            else if (strcmp(c, "zstd") == 0)  codec = SLZ_CODEC_ZSTD;
            else {
                fprintf(stderr, "fastci pack: unknown codec '%s'\n", c);
                free(inputs);
                return 2;
            }
        } else if ((strcmp(argv[i], "-j") == 0 || strcmp(argv[i], "--threads") == 0) &&
                   i + 1 < argc) {
            threads = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else {
            inputs[nin++] = argv[i];
        }
    }
    if (nin == 0) {
        fprintf(stderr, "fastci pack: no input paths specified\n");
        free(inputs);
        return 2;
    }

    uint64_t  files = 0, in_b = 0, out_b = 0;
    uint64_t  t0 = fci_now_ns();
    fci_err_t err;
    fci_err_clear(&err);
    fci_status_t st = fci_archive_pack(out_path, inputs, nin, threads, codec,
                                       &files, &in_b, &out_b, &err);
    free(inputs);
    if (st != FCI_OK) {
        fprintf(stderr, "fastci pack: %s\n", err.msg);
        return 1;
    }
    double ms    = (double)(fci_now_ns() - t0) / 1e6;
    double ratio = (in_b > 0) ? (100.0 * (double)out_b / (double)in_b) : 100.0;
    printf("Packed %llu files (%llu B -> %llu B, %.1f%%) in %.1f ms -> %s\n",
           (unsigned long long)files, (unsigned long long)in_b,
           (unsigned long long)out_b, ratio, ms, out_path);
    return 0;
}

static int cmd_unpack(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "Usage: fastci unpack <archive> <dest_dir> [-j N]\n");
        return 2;
    }
    const char *archive = argv[2];
    const char *dest    = argv[3];
    uint32_t    threads = 0;
    for (int i = 4; i < argc; ++i) {
        if ((strcmp(argv[i], "-j") == 0 || strcmp(argv[i], "--threads") == 0) && i + 1 < argc) {
            threads = (uint32_t)strtoul(argv[++i], NULL, 10);
        }
    }
    uint64_t  files = 0;
    uint64_t  t0    = fci_now_ns();
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_archive_unpack(archive, dest, threads, 0, &files, &err) != FCI_OK) {
        fprintf(stderr, "fastci unpack: %s\n", err.msg);
        return 1;
    }
    printf("Unpacked %llu files in %.1f ms -> %s\n",
           (unsigned long long)files, (double)(fci_now_ns() - t0) / 1e6, dest);
    return 0;
}

static double ns_to_s(uint64_t ns) {
    return (double)ns / 1e9;
}

static double pct(uint64_t part, uint64_t whole) {
    return whole == 0U ? 0.0 : 100.0 * (double)part / (double)whole;
}

static void print_json_escaped(const char *s) {
    if (s == NULL) {
        return;
    }
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
        switch (*p) {
            case '\\': fputs("\\\\", stdout); break;
            case '"':  fputs("\\\"", stdout); break;
            case '\b': fputs("\\b", stdout);  break;
            case '\f': fputs("\\f", stdout);  break;
            case '\n': fputs("\\n", stdout);  break;
            case '\r': fputs("\\r", stdout);  break;
            case '\t': fputs("\\t", stdout);  break;
            default:
                if (*p < 0x20U) {
                    printf("\\u%04x", (unsigned)*p);
                } else {
                    putchar((int)*p);
                }
                break;
        }
    }
}

/* Compiler-cache counters from <cache_dir>/stats.log (see fci_ccache_summary). */
static int print_compiler_stats(const char *cdir, bool json, const fci_cas_stats_t *cas_st) {
    fci_ccache_summary_t s;
    fci_err_t            err;
    fci_err_clear(&err);
    if (fci_ccache_summary(cdir, &s, &err) != FCI_OK) {
        fprintf(stderr, "fastci stats: %s\n", err.msg);
        return 1;
    }
    uint64_t cacheable = s.hits + s.remote_hits + s.misses;
    uint64_t hits      = s.hits + s.remote_hits;
    /* Shared with metrics export and `fastci report` so estimates cannot diverge. */
    uint64_t saved_ns  = fci_report_estimated_time_saved_ns(&s);
    double   saved     = ns_to_s(saved_ns);
    if (json) {
        printf("{\"cache_dir\":\"");
        print_json_escaped(cdir);
        printf("\",\"calls\":%llu,\"hits\":%llu,\"remote_hits\":%llu,\"misses\":%llu,"
               "\"uncacheable\":%llu,\"failed\":%llu,\"hit_rate\":%.4f,"
               "\"miss_compile_s\":%.3f,\"uncacheable_compile_s\":%.3f,\"estimated_saved_s\":%.3f,"
               "\"uncacheable_reasons\":{",
               (unsigned long long)s.calls, (unsigned long long)s.hits,
               (unsigned long long)s.remote_hits, (unsigned long long)s.misses,
               (unsigned long long)s.uncacheable, (unsigned long long)s.failed,
               cacheable == 0U ? 0.0 : (double)hits / (double)cacheable,
               ns_to_s(s.miss_exec_ns), ns_to_s(s.direct_exec_ns), saved);
        for (size_t i = 0; i < s.top_reason_count; ++i) {
            printf("%s\"", i == 0U ? "" : ",");
            print_json_escaped(s.top_reasons[i]);
            printf("\":%llu", (unsigned long long)s.top_reason_counts[i]);
        }
        printf("}");
        if (cas_st != NULL) {
            printf(",\"cas_entries\":%llu,\"cas_archive_bytes\":%llu,"
                   "\"cas_meta_bytes\":%llu,\"cas_total_bytes\":%llu,"
                   "\"cas_quarantined_entries\":%llu,\"cas_quarantined_bytes\":%llu",
                   (unsigned long long)cas_st->entry_count,
                   (unsigned long long)cas_st->total_archive_bytes,
                   (unsigned long long)cas_st->total_meta_bytes,
                   (unsigned long long)(cas_st->total_archive_bytes + cas_st->total_meta_bytes),
                   (unsigned long long)cas_st->quarantined_entries,
                   (unsigned long long)cas_st->quarantined_bytes);
        }
        printf("}\n");
        return 0;
    }
    printf("Compiler cache '%s'\n", cdir);
    if (s.calls == 0U) {
        printf("  no calls recorded yet\n");
        return 0;
    }
    printf("  calls              %llu\n", (unsigned long long)s.calls);
    printf("  hits               %llu (%.1f%% of cacheable)", (unsigned long long)hits, pct(hits, cacheable));
    if (s.remote_hits != 0U) printf(", %llu remote", (unsigned long long)s.remote_hits);
    printf("\n");
    printf("  misses             %llu (compiler time %.1f s)\n", (unsigned long long)s.misses,
           ns_to_s(s.miss_exec_ns));
    printf("  uncacheable        %llu (%.1f%% of calls, compiler time %.1f s)\n",
           (unsigned long long)s.uncacheable, pct(s.uncacheable, s.calls), ns_to_s(s.direct_exec_ns));
    printf("  failed             %llu (tool exited non-zero, never stored)\n", (unsigned long long)s.failed);
    printf("  estimated saved    %.1f s (hits x average miss compile, minus hit time)\n", saved);
    if (s.top_reason_count != 0U) {
        printf("  why uncacheable:\n");
        for (size_t i = 0; i < s.top_reason_count; ++i) {
            printf("    %8llu  %s\n", (unsigned long long)s.top_reason_counts[i], s.top_reasons[i]);
        }
    }
    return 0;
}

static void print_metrics_usage(FILE *out) {
    fprintf(out,
        "Usage: fastci metrics [--cache-dir DIR] [--format prometheus|otel-json]\n"
        "Export compiler-cache and CAS statistics as native metrics.\n"
        "  --cache-dir DIR   Cache directory (default: FASTCI_CACHE_DIR or .fastci/cache)\n"
        "  --format FORMAT   prometheus (text 0.0.4, default) or otel-json (OTLP JSON)\n");
}

static int cmd_metrics(int argc, char **argv) {
    const char *cdir        = fci_ccache_default_cache_dir();
    const char *format_name = "prometheus";

    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_metrics_usage(stdout);
            return 0;
        } else if (strcmp(argv[i], "--cache-dir") == 0 || strcmp(argv[i], "--cache") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "fastci metrics: %s requires a directory\n", argv[i]);
                return 2;
            }
            cdir = argv[++i];
        } else if (strncmp(argv[i], "--cache-dir=", 12U) == 0) {
            cdir = argv[i] + 12;
        } else if (strcmp(argv[i], "--format") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "fastci metrics: --format requires a value\n");
                return 2;
            }
            format_name = argv[++i];
        } else if (strncmp(argv[i], "--format=", 9U) == 0) {
            format_name = argv[i] + 9;
        } else {
            fprintf(stderr, "fastci metrics: unknown option '%s'\n", argv[i]);
            print_metrics_usage(stderr);
            return 2;
        }
    }

    fci_metrics_format_t fmt;
    if (fci_metrics_format_from_name(format_name, &fmt) != FCI_OK) {
        fprintf(stderr,
                "fastci metrics: invalid --format '%s' (expected prometheus or otel-json)\n",
                format_name);
        return 2;
    }

    fci_err_t err;
    fci_err_clear(&err);
    char  *out = NULL;
    size_t len = 0U;
    if (fci_metrics_collect(cdir, fmt, &out, &len, &err) != FCI_OK) {
        fprintf(stderr, "fastci metrics: %s\n", err.msg);
        return 1;
    }
#if defined(_WIN32)
    /* Machine-readable metrics must use LF line endings even through a pipe. */
    (void)_setmode(_fileno(stdout), _O_BINARY);
#endif
    int rc = 0;
    if (len > 0U && fwrite(out, 1U, len, stdout) != len) {
        fprintf(stderr, "fastci metrics: failed to write output\n");
        rc = 1;
    } else if (fflush(stdout) != 0) {
        fprintf(stderr, "fastci metrics: failed to flush output\n");
        rc = 1;
    }
    free(out);
    return rc;
}

static void print_report_usage(FILE *out) {
    fprintf(out,
        "Usage: fastci report [--cache-dir DIR] [--top N] [--json]\n"
        "Show local cache hit/miss breakdown, estimated time saved, heaviest\n"
        "cache entries and near-hit candidates (inputs changed slightly).\n"
        "  --cache-dir DIR   Cache directory (default: FASTCI_CACHE_DIR or .fastci/cache)\n"
        "  --top N           Max heaviest entries and near-hits to list (1..1000, default 10)\n"
        "  --json            Emit stable machine-readable JSON\n");
}

static int cmd_report(int argc, char **argv) {
    const char *cdir = fci_ccache_default_cache_dir();
    size_t      top_n = FCI_REPORT_DEFAULT_TOP;
    bool        json  = false;

    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_report_usage(stdout);
            return 0;
        } else if (strcmp(argv[i], "--cache-dir") == 0 || strcmp(argv[i], "--cache") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == '\0') {
                fprintf(stderr, "fastci report: %s requires a directory\n", argv[i]);
                return 2;
            }
            cdir = argv[++i];
        } else if (strncmp(argv[i], "--cache-dir=", 12U) == 0 ||
                   strncmp(argv[i], "--cache=", 8U) == 0) {
            const char *val = strchr(argv[i], '=');
            val = (val != NULL) ? (val + 1) : "";
            if (val[0] == '\0') {
                fprintf(stderr, "fastci report: %s requires a directory\n", argv[i]);
                return 2;
            }
            cdir = val;
        } else if (strcmp(argv[i], "--top") == 0 || strncmp(argv[i], "--top=", 6U) == 0) {
            const char *val = NULL;
            if (strcmp(argv[i], "--top") == 0) {
                if (i + 1 >= argc) {
                    fprintf(stderr, "fastci report: --top requires a value\n");
                    return 2;
                }
                val = argv[++i];
            } else {
                val = argv[i] + 6;
            }
            uint64_t v = 0U;
            if (!main_parse_u64_range(val, 1U, FCI_REPORT_MAX_TOP, &v)) {
                fprintf(stderr,
                        "fastci report: invalid --top '%s' (expected 1..%u)\n",
                        val, (unsigned)FCI_REPORT_MAX_TOP);
                return 2;
            }
            top_n = (size_t)v;
        } else if (strcmp(argv[i], "--json") == 0) {
            json = true;
        } else {
            fprintf(stderr, "fastci report: unknown option '%s'\n", argv[i]);
            print_report_usage(stderr);
            return 2;
        }
    }

    fci_err_t err;
    fci_err_clear(&err);
    fci_report_snapshot_t snap;
    memset(&snap, 0, sizeof(snap));
    if (fci_report_collect(cdir, top_n, &snap, &err) != FCI_OK) {
        fprintf(stderr, "fastci report: %s\n", err.msg);
        return 1;
    }
    char  *out = NULL;
    size_t len = 0U;
    fci_status_t st = json
        ? fci_report_render_json(&snap, &out, &len, &err)
        : fci_report_render_text(&snap, &out, &len, &err);
    fci_report_snapshot_free(&snap);
    if (st != FCI_OK) {
        fprintf(stderr, "fastci report: %s\n", err.msg);
        return 1;
    }
#if defined(_WIN32)
    /* Keep LF line endings for machine-readable JSON/text through pipes. */
    (void)_setmode(_fileno(stdout), _O_BINARY);
#endif
    int rc = 0;
    if (len > 0U && fwrite(out, 1U, len, stdout) != len) {
        fprintf(stderr, "fastci report: failed to write output\n");
        rc = 1;
    } else if (fflush(stdout) != 0) {
        fprintf(stderr, "fastci report: failed to flush output\n");
        rc = 1;
    }
    free(out);
    return rc;
}

static int cmd_cache(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: fastci cache <stats|zero|gc|clear> [--cache-dir DIR] [--max-mb N] [--json]\n");
        return 2;
    }
    const char *sub    = argv[2];
    const char *cdir   = fci_ccache_default_cache_dir(); /* FASTCI_CACHE_DIR, as the wrapper uses */
    uint64_t    max_mb = 512U;
    bool        json   = false;

    for (int i = 3; i < argc; ++i) {
        if ((strcmp(argv[i], "--cache-dir") == 0 || strcmp(argv[i], "--cache") == 0) &&
            i + 1 < argc) {
            cdir = argv[++i];
        } else if (strcmp(argv[i], "--max-mb") == 0 && i + 1 < argc) {
            max_mb = (uint64_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--json") == 0) {
            json = true;
        }
    }

    if (strcmp(sub, "zero") == 0) {
        fci_err_t zerr;
        fci_err_clear(&zerr);
        if (fci_ccache_stats_zero(cdir, &zerr) != FCI_OK) {
            fprintf(stderr, "fastci cache zero: %s\n", zerr.msg);
            return 1;
        }
        printf("Reset compiler-cache statistics: %s\n", cdir);
        return 0;
    }

    fci_err_t err;
    fci_err_clear(&err);
    if (strcmp(sub, "clear") == 0) {
        if (fci_remove_tree(cdir, &err) != FCI_OK) {
            fprintf(stderr, "fastci cache clear: %s\n", err.msg);
            return 1;
        }
        printf("Cleared CAS directory: %s\n", cdir);
        return 0;
    }

    fci_cas_t cas;
    if (fci_cas_open(&cas, cdir, 1U, &err) != FCI_OK) {
        fprintf(stderr, "fastci cache: %s\n", err.msg);
        return 1;
    }

    fci_cas_stats_t st;
    if (strcmp(sub, "stats") == 0) {
        if (fci_cas_stats(&cas, &st, &err) != FCI_OK) {
            fprintf(stderr, "fastci cache stats: %s\n", err.msg);
            return 1;
        }
        if (json) {
            return print_compiler_stats(cdir, true, &st);
        }
        int rc = print_compiler_stats(cdir, false, NULL);
        printf("CAS '%s': %llu entries | archives=%llu B | meta=%llu B | total=%.2f MiB"
               " | quarantined=%llu (%llu B)\n",
               cdir, (unsigned long long)st.entry_count,
               (unsigned long long)st.total_archive_bytes,
               (unsigned long long)st.total_meta_bytes,
               (double)(st.total_archive_bytes + st.total_meta_bytes) / (1024.0 * 1024.0),
               (unsigned long long)st.quarantined_entries,
               (unsigned long long)st.quarantined_bytes);
        return rc;
    }
    if (strcmp(sub, "gc") == 0) {
        uint64_t max_bytes = (max_mb > UINT64_MAX / (1024ULL * 1024ULL))
                             ? UINT64_MAX
                             : (max_mb * 1024ULL * 1024ULL);
        if (fci_cas_gc(&cas, max_bytes, &st, &err) != FCI_OK) {
            fprintf(stderr, "fastci cache gc: %s\n", err.msg);
            return 1;
        }
        printf("CAS GC '%s': evicted %llu entries, reclaimed %llu B, remaining %llu entries,"
               " quarantined %llu entries (%llu B)\n",
               cdir, (unsigned long long)st.evicted_entries,
               (unsigned long long)st.reclaimed_bytes,
               (unsigned long long)st.entry_count,
               (unsigned long long)st.quarantined_entries,
               (unsigned long long)st.quarantined_bytes);
        return 0;
    }

    fprintf(stderr, "fastci cache: unknown subcommand '%s'\n", sub);
    return 2;
}

static int cmd_emit_gha(int argc, char **argv) {
    const char *manifest          = "fastci.json";
    const char *out_path          = ".github/workflows/fastci.yml";
    bool        have_pos          = false;
    bool        allow_def_exclude = false;

    for (int i = 2; i < argc; ++i) {
        if ((strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--file") == 0 ||
             strcmp(argv[i], "--manifest") == 0) &&
            i + 1 < argc) {
            manifest = argv[++i];
        } else if ((strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "--out") == 0) && i + 1 < argc) {
            out_path = argv[++i];
        } else if (strcmp(argv[i], "--unsafe-win-defender-exclude") == 0) {
            allow_def_exclude = true;
        } else if (argv[i][0] != '-' && !have_pos) {
            manifest = argv[i];
            have_pos = true;
        } else {
            fprintf(stderr, "fastci emit-gha: unknown option '%s'\n", argv[i]);
            return 2;
        }
    }

    fci_pipeline_t p;
    fci_err_t      err;
    fci_err_clear(&err);
    if (fci_manifest_load(manifest, NULL, &p, &err) != FCI_OK) {
        fprintf(stderr, "fastci emit-gha: %s\n", err.msg);
        return 1;
    }
    if (fci_report_emit_gha(out_path, &p, manifest, allow_def_exclude, &err) != FCI_OK) {
        fprintf(stderr, "fastci emit-gha: %s\n", err.msg);
        fci_pipeline_destroy(&p);
        return 1;
    }
    printf("Generated GitHub Actions workflow -> %s%s\n",
           out_path,
           allow_def_exclude ? " (opt-in Windows Defender exclusion gated on non-PR events)" : "");
    fci_pipeline_destroy(&p);
    return 0;
}

static int cmd_remote_serve(int argc, char **argv) {
    fci_remote_serve_opts_t opts;
    memset(&opts, 0, sizeof(opts));
    opts.storage_dir = ".fastci/remote-cas";
    opts.bind_host   = "127.0.0.1";
    opts.port        = 8980U;

    for (int i = 2; i < argc; ++i) {
        if ((strcmp(argv[i], "--dir") == 0 || strcmp(argv[i], "-d") == 0) && i + 1 < argc) {
            opts.storage_dir = argv[++i];
        } else if (strcmp(argv[i], "--host") == 0 && i + 1 < argc) {
            opts.bind_host = argv[++i];
        } else if ((strcmp(argv[i], "--port") == 0 || strcmp(argv[i], "-p") == 0) &&
                   i + 1 < argc) {
            unsigned long pv = strtoul(argv[++i], NULL, 10);
            if (pv > 65535UL) {
                fprintf(stderr, "fastci remote-serve: invalid port\n");
                return 2;
            }
            opts.port = (uint16_t)pv;
        } else if (strcmp(argv[i], "--token") == 0 && i + 1 < argc) {
            opts.bearer_token = main_take_secret_arg(argv[++i]);
        } else if (strcmp(argv[i], "--read-token") == 0 && i + 1 < argc) {
            opts.read_token = main_take_secret_arg(argv[++i]);
        } else if (strcmp(argv[i], "--sign-key") == 0 && i + 1 < argc) {
            opts.signing_key = main_take_secret_arg(argv[++i]);
        } else if (strcmp(argv[i], "--read-only") == 0) {
            opts.read_only = true;
        } else if ((strcmp(argv[i], "--workers") == 0 || strcmp(argv[i], "-j") == 0) &&
                   i + 1 < argc) {
            opts.workers = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--max-mb") == 0 && i + 1 < argc) {
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 0ULL,
                                      UINT64_MAX / (1024ULL * 1024ULL), &v)) {
                fprintf(stderr, "fastci remote-serve: invalid --max-mb\n");
                return 2;
            }
            opts.max_mb = v;
        } else if (strcmp(argv[i], "--max-requests") == 0 && i + 1 < argc) {
            opts.max_requests = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "-q") == 0 || strcmp(argv[i], "--quiet") == 0) {
            opts.quiet = true;
        } else {
            fprintf(stderr, "fastci remote-serve: unknown option '%s'\n", argv[i]);
            return 2;
        }
    }
    if (opts.bearer_token == NULL) {
        opts.bearer_token = fci_getenv("FASTCI_REMOTE_TOKEN");
    }
    if (opts.read_token == NULL) {
        opts.read_token = fci_getenv("FASTCI_REMOTE_READ_TOKEN");
    }
    if (opts.signing_key == NULL) {
        opts.signing_key = fci_getenv("FASTCI_REMOTE_SIGN_KEY");
    }

    fci_err_t err;
    fci_err_clear(&err);
    if (fci_remote_cas_serve(&opts, &err) != FCI_OK) {
        fprintf(stderr, "fastci remote-serve: %s\n", err.msg);
        return 1;
    }
    return 0;
}

static int cmd_dist_serve(int argc, char **argv) {
    fci_dist_service_opts_t opts;
    memset(&opts, 0, sizeof(opts));
    opts.bind_host = "127.0.0.1";
    opts.port      = 8981U;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--host") == 0 && i + 1 < argc) {
            opts.bind_host = argv[++i];
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 0ULL, 65535ULL, &v)) {
                fprintf(stderr, "fastci dist-serve: invalid port\n");
                return 2;
            }
            opts.port = (uint16_t)v;
        } else if (strcmp(argv[i], "--token") == 0 && i + 1 < argc) {
            opts.bearer_token = main_take_secret_arg(argv[++i]);
        } else if (strcmp(argv[i], "--max-jobs") == 0 && i + 1 < argc) {
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 1ULL, (uint64_t)FCI_DIST_MAX_JOBS, &v)) {
                fprintf(stderr, "fastci dist-serve: invalid --max-jobs\n");
                return 2;
            }
            opts.max_jobs = (uint32_t)v;
        } else if (strcmp(argv[i], "--worker-ttl-ms") == 0 && i + 1 < argc) {
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 1ULL, (uint64_t)FCI_DIST_MAX_JOB_TTL_MS, &v)) {
                fprintf(stderr, "fastci dist-serve: invalid --worker-ttl-ms\n");
                return 2;
            }
            opts.worker_ttl_ms = v;
        } else if (strcmp(argv[i], "--job-ttl-ms") == 0 && i + 1 < argc) {
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 1ULL, (uint64_t)FCI_DIST_MAX_JOB_TTL_MS, &v)) {
                fprintf(stderr, "fastci dist-serve: invalid --job-ttl-ms\n");
                return 2;
            }
            opts.job_ttl_ms = v;
        } else if (strcmp(argv[i], "--state-file") == 0 && i + 1 < argc) {
            opts.state_file = argv[++i];
        } else if (strcmp(argv[i], "--save-interval-ms") == 0 && i + 1 < argc) {
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 100ULL, 3600000ULL, &v)) {
                fprintf(stderr, "fastci dist-serve: invalid --save-interval-ms\n");
                return 2;
            }
            opts.save_interval_ms = (uint32_t)v;
        } else if (strcmp(argv[i], "--max-pending-jobs") == 0 && i + 1 < argc) {
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 1ULL, (uint64_t)FCI_DIST_MAX_JOBS, &v)) {
                fprintf(stderr, "fastci dist-serve: invalid --max-pending-jobs\n");
                return 2;
            }
            opts.max_pending_jobs = (uint32_t)v;
        } else if (strcmp(argv[i], "--max-running-jobs") == 0 && i + 1 < argc) {
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 1ULL, (uint64_t)FCI_DIST_MAX_JOBS, &v)) {
                fprintf(stderr, "fastci dist-serve: invalid --max-running-jobs\n");
                return 2;
            }
            opts.max_running_jobs = (uint32_t)v;
        } else if (strcmp(argv[i], "--max-slots-per-worker") == 0 && i + 1 < argc) {
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 1ULL, 64ULL, &v)) {
                fprintf(stderr, "fastci dist-serve: invalid --max-slots-per-worker\n");
                return 2;
            }
            opts.max_slots_per_worker = (uint32_t)v;
        } else if (strcmp(argv[i], "--max-jobs-per-worker") == 0 && i + 1 < argc) {
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 1ULL, (uint64_t)FCI_DIST_MAX_JOBS, &v)) {
                fprintf(stderr, "fastci dist-serve: invalid --max-jobs-per-worker\n");
                return 2;
            }
            opts.max_jobs_per_worker = (uint32_t)v;
        } else if (strcmp(argv[i], "-q") == 0 || strcmp(argv[i], "--quiet") == 0) {
            opts.quiet = true;
        } else {
            fprintf(stderr, "fastci dist-serve: unknown option '%s'\n", argv[i]);
            return 2;
        }
    }
    if (opts.bearer_token == NULL) {
        opts.bearer_token = fci_getenv("FASTCI_DIST_TOKEN");
    }
    if (opts.bearer_token == NULL || opts.bearer_token[0] == '\0') {
        fprintf(stderr, "fastci dist-serve: set FASTCI_DIST_TOKEN (recommended) or pass --token\n");
        return 2;
    }
    fci_dist_http_ctl_t *ctl = fci_dist_http_ctl_create();
    if (ctl == NULL) {
        fprintf(stderr, "fastci dist-serve: out of memory\n");
        return 1;
    }
    opts.ctl = ctl;
    fci_err_t err;
    fci_err_clear(&err);
    fci_status_t st = fci_dist_service_serve(&opts, &err);
    fci_dist_http_ctl_destroy(ctl);
    if (st != FCI_OK) {
        fprintf(stderr, "fastci dist-serve: %s\n", err.msg);
        return 1;
    }
    return 0;
}

static int cmd_dist_worker(int argc, char **argv) {
    fci_dist_worker_opts_t opts;
    memset(&opts, 0, sizeof(opts));
    opts.slots           = 1U;
    opts.poll_interval_ms = 200U;
    opts.work_root       = ".fastci/dist-worker";
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--scheduler") == 0 && i + 1 < argc) {
            opts.scheduler_url = argv[++i];
        } else if (strcmp(argv[i], "--token") == 0 && i + 1 < argc) {
            opts.scheduler_token = main_take_secret_arg(argv[++i]);
        } else if (strcmp(argv[i], "--cas") == 0 && i + 1 < argc) {
            opts.cas_url = argv[++i];
        } else if (strcmp(argv[i], "--cas-token") == 0 && i + 1 < argc) {
            opts.cas_token = main_take_secret_arg(argv[++i]);
        } else if (strcmp(argv[i], "--id") == 0 && i + 1 < argc) {
            opts.worker_id = argv[++i];
        } else if (strcmp(argv[i], "--cc") == 0 && i + 1 < argc) {
            opts.compiler_path = argv[++i];
        } else if (strcmp(argv[i], "--compiler-id") == 0 && i + 1 < argc) {
            opts.compiler_id = argv[++i];
        } else if (strcmp(argv[i], "--slots") == 0 && i + 1 < argc) {
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 1ULL, 32ULL, &v)) {
                fprintf(stderr, "fastci dist-worker: --slots must be 1..32\n");
                return 2;
            }
            opts.slots = (uint32_t)v;
        } else if (strcmp(argv[i], "--work") == 0 && i + 1 < argc) {
            opts.work_root = argv[++i];
        } else if (strcmp(argv[i], "--os") == 0 && i + 1 < argc) {
            opts.os = argv[++i];
        } else if (strcmp(argv[i], "--arch") == 0 && i + 1 < argc) {
            opts.arch = argv[++i];
        } else if (strcmp(argv[i], "--target-triple") == 0 && i + 1 < argc) {
            opts.target_triple = argv[++i];
        } else if (strcmp(argv[i], "--sysroot-hash") == 0 && i + 1 < argc) {
            opts.sysroot_hash = argv[++i];
        } else if (strcmp(argv[i], "--toolchain-tag") == 0 && i + 1 < argc) {
            opts.toolchain_tag = argv[++i];
        } else if (strcmp(argv[i], "--toolchain-hash") == 0) {
            opts.include_binary_hash = true;
        } else if (strcmp(argv[i], "--sandbox") == 0 && i + 1 < argc) {
            const char *m = argv[++i];
            if (strcmp(m, "auto") == 0) {
                opts.sandbox_mode = FCI_DIST_SANDBOX_AUTO;
            } else if (strcmp(m, "off") == 0) {
                opts.sandbox_mode = FCI_DIST_SANDBOX_OFF;
            } else if (strcmp(m, "rlimit") == 0) {
                opts.sandbox_mode = FCI_DIST_SANDBOX_RLIMIT;
            } else if (strcmp(m, "bwrap") == 0) {
                opts.sandbox_mode = FCI_DIST_SANDBOX_BWRAP;
            } else {
                fprintf(stderr,
                        "fastci dist-worker: --sandbox must be auto|off|rlimit|bwrap\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--bwrap") == 0 && i + 1 < argc) {
            opts.bwrap_path = argv[++i];
        } else if (strcmp(argv[i], "--sandbox-mem-mb") == 0 && i + 1 < argc) {
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 1ULL, 1048576ULL, &v)) {
                fprintf(stderr, "fastci dist-worker: invalid --sandbox-mem-mb\n");
                return 2;
            }
            opts.sandbox_mem_bytes = v * 1024ULL * 1024ULL;
        } else if (strcmp(argv[i], "--sandbox-max-procs") == 0 && i + 1 < argc) {
            uint64_t v = 0U;
            if (!main_parse_u64_range(argv[++i], 1ULL, 4096ULL, &v)) {
                fprintf(stderr, "fastci dist-worker: invalid --sandbox-max-procs\n");
                return 2;
            }
            opts.sandbox_max_procs = (uint32_t)v;
        } else if (strcmp(argv[i], "-q") == 0 || strcmp(argv[i], "--quiet") == 0) {
            opts.quiet = true;
        } else {
            fprintf(stderr, "fastci dist-worker: unknown option '%s'\n", argv[i]);
            return 2;
        }
    }
    if (opts.scheduler_token == NULL) {
        opts.scheduler_token = fci_getenv("FASTCI_DIST_TOKEN");
    }
    if (opts.cas_url == NULL || opts.cas_url[0] == '\0') {
        const char *cas_env = fci_getenv("FASTCI_DIST_CAS_URL");
        if (cas_env != NULL && cas_env[0] != '\0') {
            opts.cas_url = cas_env;
        } else {
            opts.cas_url = main_remote_env_url();
        }
    }
    if (opts.cas_token == NULL) {
        opts.cas_token = fci_getenv("FASTCI_DIST_CAS_TOKEN");
    }
    if (opts.toolchain_tag == NULL) {
        opts.toolchain_tag = fci_getenv("FASTCI_DIST_TOOLCHAIN_TAG");
    }
    if (opts.target_triple == NULL) {
        opts.target_triple = fci_getenv("FASTCI_DIST_TARGET_TRIPLE");
    }
    if (opts.sysroot_hash == NULL) {
        opts.sysroot_hash = fci_getenv("FASTCI_DIST_SYSROOT_HASH");
    }
    if (!opts.include_binary_hash) {
        const char *th = fci_getenv("FASTCI_DIST_TOOLCHAIN_HASH");
        if (th != NULL && (strcmp(th, "1") == 0 || strcmp(th, "true") == 0)) {
            opts.include_binary_hash = true;
        }
    }
    if (opts.scheduler_url == NULL || opts.scheduler_token == NULL ||
        opts.cas_url == NULL || opts.worker_id == NULL || opts.compiler_path == NULL) {
        fprintf(stderr,
                "fastci dist-worker: --scheduler, FASTCI_DIST_TOKEN (or --token), --cas, --id and --cc are required\n");
        return 2;
    }
    char compiler_id[FCI_DIST_COMPILER_ID_CAP];
    if (opts.compiler_id == NULL) {
        fci_err_t cerr;
        fci_err_clear(&cerr);
        if (fci_dist_toolchain_id(opts.compiler_path, opts.toolchain_tag,
                                  opts.include_binary_hash, compiler_id,
                                  &cerr) != FCI_OK) {
            fprintf(stderr, "fastci dist-worker: compiler identity: %s\n", cerr.msg);
            return 1;
        }
        opts.compiler_id = compiler_id;
    }
    if (!opts.quiet) {
        fprintf(stderr, "FastCi dist-worker compiler_id=%s\n", opts.compiler_id);
    }
    fci_dist_http_ctl_t *ctl = fci_dist_http_ctl_create();
    if (ctl == NULL) {
        fprintf(stderr, "fastci dist-worker: out of memory\n");
        return 1;
    }
    opts.ctl = ctl;
    fci_err_t err;
    fci_err_clear(&err);
    fci_status_t st = fci_dist_worker_run(&opts, &err);
    fci_dist_http_ctl_destroy(ctl);
    if (st != FCI_OK) {
        fprintf(stderr, "fastci dist-worker: %s\n", err.msg);
        return 1;
    }
    return 0;
}

static int cmd_dist_info(void) {
    printf("FastCi distributed compilation: enabled\n");
    printf("languages: c, c++, msvc-c, msvc-c++, rust\n");
    printf("transport: HTTP/1.1 + Remote CAS (preproc + FCIA input-tree archive)\n");
    printf("endpoints: /healthz /dist/register /dist/jobs /dist/jobs/next "
           "/dist/heartbeat /dist/jobs/<id>/result /dist/jobs/<id> "
           "/dist/stats /dist/metrics\n");
    printf("sandbox: bwrap=%s rlimit=%s win-job=%s\n",
           fci_dist_worker_bwrap_available("bwrap") ? "yes" : "no",
#if defined(FCI_OS_WINDOWS)
           "no", "yes"
#else
           "yes", "no"
#endif
    );
    printf("env: FASTCI_DIST_URL FASTCI_DIST_TOKEN FASTCI_DIST_CAS_URL "
           "FASTCI_DIST_CAS_TOKEN FASTCI_DIST_TIMEOUT_MS FASTCI_DIST_COMPILER_ID "
           "FASTCI_DIST_TOOLCHAIN_TAG FASTCI_DIST_TOOLCHAIN_HASH FASTCI_DIST_ARCHIVE\n");
    return 0;
}


static bool doctor_tool_on_path(const char *tool, char *found_out, size_t found_cap) {
    if (found_out != NULL && found_cap > 0) found_out[0] = '\0';
    const char *path_env = fci_getenv("PATH");
    if (path_env == NULL || path_env[0] == '\0') return false;
#if defined(FCI_OS_WINDOWS)
    const char sep = ';';
#else
    const char sep = ':';
#endif
    const char *p = path_env;
    while (*p != '\0') {
        const char *next = strchr(p, sep);
        size_t      dlen = (next != NULL) ? (size_t)(next - p) : strlen(p);
        if (dlen > 0 && dlen < FCI_MAX_PATH - 64U) {
            char dir[FCI_MAX_PATH];
            memcpy(dir, p, dlen);
            dir[dlen] = '\0';
            char cand[FCI_MAX_PATH];
            if (fci_path_join(cand, sizeof(cand), dir, tool) == FCI_OK) {
                fci_stat_t st;
                if (fci_stat(cand, &st) == FCI_OK && st.exists && !st.is_dir) {
                    if (found_out != NULL && found_cap > 0) {
                        (void)snprintf(found_out, found_cap, "%s", cand);
                    }
                    return true;
                }
            }
#if defined(FCI_OS_WINDOWS)
            char exe_name[128];
            (void)snprintf(exe_name, sizeof(exe_name), "%s.exe", tool);
            if (fci_path_join(cand, sizeof(cand), dir, exe_name) == FCI_OK) {
                fci_stat_t st;
                if (fci_stat(cand, &st) == FCI_OK && st.exists && !st.is_dir) {
                    if (found_out != NULL && found_cap > 0) {
                        (void)snprintf(found_out, found_cap, "%s", cand);
                    }
                    return true;
                }
            }
#endif
        }
        if (next == NULL) break;
        p = next + 1;
    }
    return false;
}

static int cmd_doctor(int argc, char **argv) {
    const char *cache_dir    = fci_getenv("FASTCI_CACHE_DIR");
    const char *remote_url   = main_remote_env_url();
    const char *remote_token = fci_getenv("FASTCI_REMOTE_TOKEN");
    bool        json_out     = false;

    if (cache_dir == NULL || cache_dir[0] == '\0') {
        cache_dir = ".fastci/cache";
    }

    for (int i = 2; i < argc; ++i) {
        if ((strcmp(argv[i], "--cache-dir") == 0 || strcmp(argv[i], "--cache") == 0) &&
            i + 1 < argc) {
            cache_dir = argv[++i];
        } else if (strcmp(argv[i], "--remote-cache") == 0 && i + 1 < argc) {
            remote_url = argv[++i];
        } else if (strcmp(argv[i], "--remote-token") == 0 && i + 1 < argc) {
            remote_token = main_take_secret_arg(argv[++i]);
        } else if (strcmp(argv[i], "--json") == 0) {
            json_out = true;
        } else {
            fprintf(stderr, "fastci doctor: unknown option '%s'\n", argv[i]);
            return 2;
        }
    }

    const fci_cpu_caps_t *caps = fci_cpu_caps();

    /* Check local cache dir writability & CAS stats */
    bool            cache_ok = false;
    fci_cas_stats_t cas_st;
    memset(&cas_st, 0, sizeof(cas_st));
    {
        fci_cas_t cas;
        fci_err_t cerr;
        fci_err_clear(&cerr);
        if (fci_cas_open(&cas, cache_dir, 1U, &cerr) == FCI_OK) {
            cache_ok = (fci_cas_stats(&cas, &cas_st, &cerr) == FCI_OK);
        }
    }

    /* Check optional remote CAS reachability */
    bool     remote_configured = (remote_url != NULL && remote_url[0] != '\0');
    bool     remote_ok         = false;
    uint64_t remote_rtt_ns     = 0;
    char     remote_detail[256];
    remote_detail[0] = '\0';
    if (remote_configured) {
        fci_remote_cas_opts_t ropts;
        memset(&ropts, 0, sizeof(ropts));
        ropts.url          = remote_url;
        ropts.bearer_token = remote_token;
        ropts.timeout_ms   = 5000U;
        ropts.read_only    = true;
        fci_err_t rerr;
        fci_err_clear(&rerr);
        fci_remote_cas_t *rc = fci_remote_cas_open(&ropts, &rerr);
        if (rc != NULL) {
            remote_ok = (fci_remote_cas_ping(rc, &remote_rtt_ns,
                                             remote_detail, sizeof(remote_detail)) == FCI_OK);
            fci_remote_cas_close(rc);
        } else {
            (void)snprintf(remote_detail, sizeof(remote_detail), "%s", rerr.msg);
        }
    }

    static const char *const k_tools[] = {
        "cc", "clang", "gcc", "cl", "cmake", "ninja",
        "rustc", "cargo", "zig", "go", "python3", "python",
        "node", "esbuild", "java", "gradle", "dotnet", "swiftc", "curl"
    };
    enum { K_TOOL_N = (int)(sizeof(k_tools) / sizeof(k_tools[0])) };
    bool tool_present[K_TOOL_N];
    for (int t = 0; t < K_TOOL_N; ++t) {
        tool_present[t] = doctor_tool_on_path(k_tools[t], NULL, 0U);
    }

    if (json_out) {
        JsonArena *ja = json_arena_create(NULL, 32U * 1024U);
        if (ja == NULL) return 1;
        JsonValue *root = json_make_object(ja);
        (void)json_obj_setz(root, ja, "version", json_make_stringz(ja, FCI_VERSION_STR));
        (void)json_obj_setz(root, ja, "host", json_make_stringz(ja, fci_os_host_name()));
        (void)json_obj_setz(root, ja, "cpus", json_make_int(ja, (int64_t)fci_os_cpu_count()));
        (void)json_obj_setz(root, ja, "ram_mb", json_make_int(ja, (int64_t)fci_os_total_ram_mb()));
        (void)json_obj_setz(root, ja, "runtime",
                            json_make_stringz(ja, FCI_IS_FILC ? "fil-c" : "native-c17"));
        (void)json_obj_setz(root, ja, "asm_kernels", json_make_bool(ja, FCI_HAS_ASM_KERNELS != 0));
        (void)json_obj_setz(root, ja, "avx2", json_make_bool(ja, caps->has_avx2));
        (void)json_obj_setz(root, ja, "sse42", json_make_bool(ja, caps->has_sse42));
        (void)json_obj_setz(root, ja, "neon", json_make_bool(ja, caps->has_neon));
        (void)json_obj_setz(root, ja, "arm_crc32", json_make_bool(ja, caps->has_arm_crc32));
        (void)json_obj_setz(root, ja, "sjson_version", json_make_stringz(ja, SJSON_VERSION));
        (void)json_obj_setz(root, ja, "slibz_version", json_make_stringz(ja, slz_version_string()));
        (void)json_obj_setz(root, ja, "zstd", json_make_bool(ja, slz_has_zstd() != 0));

        JsonValue *cobj = json_make_object(ja);
        (void)json_obj_setz(cobj, ja, "dir", json_make_stringz(ja, cache_dir));
        (void)json_obj_setz(cobj, ja, "writable", json_make_bool(ja, cache_ok));
        (void)json_obj_setz(cobj, ja, "entries", json_make_int(ja, (int64_t)cas_st.entry_count));
        (void)json_obj_setz(cobj, ja, "bytes",
                            json_make_int(ja, (int64_t)(cas_st.total_archive_bytes +
                                                        cas_st.total_meta_bytes)));
        (void)json_obj_setz(root, ja, "cache", cobj);

        JsonValue *robj = json_make_object(ja);
        (void)json_obj_setz(robj, ja, "configured", json_make_bool(ja, remote_configured));
        (void)json_obj_setz(robj, ja, "reachable", json_make_bool(ja, remote_ok));
        (void)json_obj_setz(robj, ja, "rtt_ms",
                            json_make_float(ja, (double)remote_rtt_ns / 1e6));
        (void)json_obj_setz(robj, ja, "detail", json_make_stringz(ja, remote_detail));
        (void)json_obj_setz(root, ja, "remote_cache", robj);

        JsonValue *tarr = json_make_array(ja);
        for (int t = 0; t < K_TOOL_N; ++t) {
            if (tool_present[t]) {
                (void)json_arr_push(tarr, ja, json_make_stringz(ja, k_tools[t]));
            }
        }
        (void)json_obj_setz(root, ja, "toolchains", tarr);

        JsonWriteOpts wopts;
        memset(&wopts, 0, sizeof(wopts));
        wopts.pretty      = true;
        wopts.indent      = 2U;
        wopts.trailing_nl = true;
        char  *txt     = NULL;
        size_t txt_len = 0;
        if (json_write_arena(root, ja, &txt, &txt_len, &wopts) == JSON_OK && txt != NULL) {
            (void)fwrite(txt, 1U, txt_len, stdout);
        }
        json_arena_destroy(ja);
        return (cache_ok && (!remote_configured || remote_ok)) ? 0 : 1;
    }

    printf("FastCi Doctor (%s)\n", FCI_VERSION_STR);
    printf("  [OK] Host        : %s (%u logical CPUs, %llu MiB RAM)\n",
           fci_os_host_name(), fci_os_cpu_count(), (unsigned long long)fci_os_total_ram_mb());
    printf("  [OK] Runtime     : %s\n",
           FCI_IS_FILC
               ? (FCI_HAS_ASM_KERNELS
                      ? "Fil-C (memory-safe C; ASM kernels outside Fil-C — build with -DFASTCI_ASM=OFF for 100% Fil-C)"
                      : "Fil-C (100% memory-safe pure C)")
               : "Native C17");
    printf("  [OK] ASM Kernels : %s (SSE2=%d SSE4.2=%d AVX2=%d NEON=%d ARM-CRC32=%d)\n",
           FCI_HAS_ASM_KERNELS ? "enabled" : "portable-c-fallback",
           caps->has_sse2 ? 1 : 0, caps->has_sse42 ? 1 : 0, caps->has_avx2 ? 1 : 0,
           caps->has_neon ? 1 : 0, caps->has_arm_crc32 ? 1 : 0);
    printf("  [OK] Libraries   : sJson %s | slibz %s (zstd=%s)\n",
           SJSON_VERSION, slz_version_string(), slz_has_zstd() ? "yes" : "no");
    printf("  [%s] Local CAS   : %s (%llu entries, %.2f MiB)\n",
           cache_ok ? "OK" : "FAIL", cache_dir,
           (unsigned long long)cas_st.entry_count,
           (double)(cas_st.total_archive_bytes + cas_st.total_meta_bytes) / (1024.0 * 1024.0));
    if (remote_configured) {
        printf("  [%s] Remote CAS  : %s (%.2f ms, %s)\n",
               remote_ok ? "OK" : "WARN", remote_url,
               (double)remote_rtt_ns / 1e6, remote_detail);
    } else {
        printf("  [--] Remote CAS  : not configured (set FASTCI_REMOTE_CACHE / FASTCI_REMOTE_URL or --remote-cache)\n");
    }
    printf("  [OK] Toolchains  :");
    bool any_tool = false;
    for (int t = 0; t < K_TOOL_N; ++t) {
        if (tool_present[t]) {
            printf(" %s", k_tools[t]);
            any_tool = true;
        }
    }
    if (!any_tool) printf(" (none detected on PATH)");
    printf("\n");
#if defined(FCI_OS_WINDOWS)
    printf("  [INFO] Windows   : Set FASTCI_CACHE_DIR to a short local path; Defender exclusions are opt-in only.\n");
#endif
    return (cache_ok && (!remote_configured || remote_ok)) ? 0 : 1;
}

static int cmd_bench(int argc, char **argv) {
    uint32_t iters = 16U;
    bool     json  = false;
    for (int i = 2; i < argc; ++i) {
        if ((strcmp(argv[i], "--iters") == 0 || strcmp(argv[i], "--size-mb") == 0) &&
            i + 1 < argc) {
            iters = (uint32_t)strtoul(argv[++i], NULL, 10);
            if (iters == 0) iters = 1U;
        } else if (strcmp(argv[i], "--json") == 0) {
            json = true;
        }
    }
    fci_err_t err;
    fci_err_clear(&err);
    if (fci_bench_run(iters, json, NULL, &err) != FCI_OK) {
        fprintf(stderr, "fastci bench: %s\n", err.msg);
        return 1;
    }
    return 0;
}

static bool has_file_in(const char *dir, const char *name) {
    char       p[FCI_MAX_PATH];
    fci_stat_t st;
    if (fci_path_join(p, sizeof(p), dir, name) != FCI_OK) return false;
    return fci_stat(p, &st) == FCI_OK && st.exists && !st.is_dir;
}

static bool has_dir_in(const char *dir, const char *name) {
    char p[FCI_MAX_PATH];
    if (fci_path_join(p, sizeof(p), dir, name) != FCI_OK) return false;
    return fci_is_dir(p);
}

static bool has_ext_in(const char *dir, const char *ext) {
    fci_str_list_t list;
    memset(&list, 0, sizeof(list));
    if (fci_walk_files(dir, false, &list, NULL) != FCI_OK) return false;
    size_t elen  = strlen(ext);
    bool   found = false;
    for (size_t i = 0; i < list.count; ++i) {
        size_t flen = strlen(list.paths[i]);
        if (flen >= elen && strcmp(list.paths[i] + flen - elen, ext) == 0) {
            found = true;
            break;
        }
    }
    fci_str_list_free(&list);
    return found;
}

static void init_add_job(JsonArena *ja, JsonValue *jobs,
                         const char *id, const char *shell_cmd,
                         const char *dep_id,
                         const char *const *inputs, size_t n_in,
                         const char *const *outputs, size_t n_out,
                         const char *const *scan_deps, size_t n_scan,
                         const char *lang,
                         const char *const *search_dirs, size_t n_dirs) {
    JsonValue *j = json_make_object(ja);
    (void)json_obj_setz(j, ja, "id", json_make_stringz(ja, id));
    (void)json_obj_setz(j, ja, "shell", json_make_stringz(ja, shell_cmd));
    if (dep_id != NULL) {
        JsonValue *deps = json_make_array(ja);
        (void)json_arr_push(deps, ja, json_make_stringz(ja, dep_id));
        (void)json_obj_setz(j, ja, "needs", deps);
    }
    if (inputs != NULL && n_in > 0) {
        JsonValue *arr = json_make_array(ja);
        for (size_t i = 0; i < n_in; ++i) {
            (void)json_arr_push(arr, ja, json_make_stringz(ja, inputs[i]));
        }
        (void)json_obj_setz(j, ja, "inputs", arr);
    }
    if (outputs != NULL && n_out > 0) {
        JsonValue *arr = json_make_array(ja);
        for (size_t i = 0; i < n_out; ++i) {
            (void)json_arr_push(arr, ja, json_make_stringz(ja, outputs[i]));
        }
        (void)json_obj_setz(j, ja, "outputs", arr);
    }
    if (scan_deps != NULL && n_scan > 0) {
        JsonValue *arr = json_make_array(ja);
        for (size_t i = 0; i < n_scan; ++i) {
            (void)json_arr_push(arr, ja, json_make_stringz(ja, scan_deps[i]));
        }
        (void)json_obj_setz(j, ja, "scan_deps", arr);
    }
    if (lang != NULL) {
        (void)json_obj_setz(j, ja, "lang", json_make_stringz(ja, lang));
    }
    if (search_dirs != NULL && n_dirs > 0) {
        JsonValue *arr = json_make_array(ja);
        for (size_t i = 0; i < n_dirs; ++i) {
            (void)json_arr_push(arr, ja, json_make_stringz(ja, search_dirs[i]));
        }
        (void)json_obj_setz(j, ja, "search_dirs", arr);
    }
    (void)json_arr_push(jobs, ja, j);
}

static int cmd_deps(int argc, char **argv) {
    fci_lang_t  lang       = FCI_LANG_AUTO;
    const char *workspace  = ".";
    bool        json_out   = false;
    const char *search[64];
    size_t      n_search   = 0;
    const char *entries[128];
    size_t      n_entries  = 0;

    for (int i = 2; i < argc; ++i) {
        if ((strcmp(argv[i], "--lang") == 0 || strcmp(argv[i], "-l") == 0) && i + 1 < argc) {
            const char *lname = argv[++i];
            lang = fci_lang_from_name(lname);
            if (lang == FCI_LANG_AUTO && strcmp(lname, "auto") != 0 && strcmp(lname, "AUTO") != 0) {
                fprintf(stderr, "fastci deps: unknown language '%s'\n", lname);
                return 2;
            }
        } else if (strcmp(argv[i], "-I") == 0 && i + 1 < argc) {
            if (n_search < 64U) search[n_search++] = argv[++i];
        } else if (strncmp(argv[i], "-I", 2) == 0 && argv[i][2] != '\0') {
            if (n_search < 64U) search[n_search++] = argv[i] + 2;
        } else if ((strcmp(argv[i], "-w") == 0 || strcmp(argv[i], "--workspace") == 0) &&
                   i + 1 < argc) {
            workspace = argv[++i];
        } else if (strcmp(argv[i], "--json") == 0) {
            json_out = true;
        } else if (argv[i][0] != '-') {
            if (n_entries < 128U) entries[n_entries++] = argv[i];
        } else {
            fprintf(stderr, "fastci deps: unknown option '%s'\n", argv[i]);
            return 2;
        }
    }

    if (n_entries == 0) {
        fprintf(stderr, "Usage: fastci deps [--lang LANG] [-I DIR]... [-w DIR] [--json] <files...>\n");
        return 2;
    }

    fci_dep_scan_result_t res;
    fci_err_t             err;
    fci_err_clear(&err);
    if (fci_dep_scan(lang, workspace, entries, n_entries, search, n_search,
                     NULL, true, &res, &err) != FCI_OK) {
        fprintf(stderr, "fastci deps: %s\n", err.msg);
        return 1;
    }

    char hex[65];
    fci_digest_to_hex(&res.combined_digest, hex);

    if (json_out) {
        JsonArena *ja = json_arena_create(NULL, 32U * 1024U);
        if (ja == NULL) {
            fci_dep_scan_result_free(&res);
            return 1;
        }
        JsonValue *root = json_make_object(ja);
        (void)json_obj_setz(root, ja, "lang", json_make_stringz(ja, fci_lang_name(lang)));
        (void)json_obj_setz(root, ja, "combined_digest", json_make_stringz(ja, hex));
        (void)json_obj_setz(root, ja, "files_scanned", json_make_int(ja, (int64_t)res.files_scanned));
        (void)json_obj_setz(root, ja, "bytes_scanned", json_make_int(ja, (int64_t)res.bytes_scanned));
        JsonValue *arr = json_make_array(ja);
        for (size_t i = 0; i < res.resolved_files.count; ++i) {
            (void)json_arr_push(arr, ja, json_make_stringz(ja, res.resolved_files.paths[i]));
        }
        (void)json_obj_setz(root, ja, "files", arr);
        JsonWriteOpts wopts;
        memset(&wopts, 0, sizeof(wopts));
        wopts.pretty      = true;
        wopts.indent      = 2U;
        wopts.trailing_nl = true;
        char  *txt     = NULL;
        size_t txt_len = 0;
        if (json_write_arena(root, ja, &txt, &txt_len, &wopts) == JSON_OK && txt != NULL) {
            (void)fwrite(txt, 1U, txt_len, stdout);
        }
        json_arena_destroy(ja);
    } else {
        printf("lang=%s files=%zu bytes=%llu merkle=%s\n",
               fci_lang_name(lang), res.resolved_files.count,
               (unsigned long long)res.bytes_scanned, hex);
        for (size_t i = 0; i < res.resolved_files.count; ++i) {
            printf("  %s\n", res.resolved_files.paths[i]);
        }
    }

    fci_dep_scan_result_free(&res);
    return 0;
}

static int cmd_init(int argc, char **argv) {
    const char *dir      = ".";
    const char *out_path = "fastci.json";
    bool        force    = false;

    for (int i = 2; i < argc; ++i) {
        if ((strcmp(argv[i], "--dir") == 0 || strcmp(argv[i], "-w") == 0) && i + 1 < argc) {
            dir = argv[++i];
        } else if ((strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "--output") == 0) &&
                   i + 1 < argc) {
            out_path = argv[++i];
        } else if (strcmp(argv[i], "--force") == 0 || strcmp(argv[i], "-f") == 0) {
            force = true;
        } else {
            fprintf(stderr, "fastci init: unknown option '%s'\n", argv[i]);
            return 2;
        }
    }

    fci_stat_t st;
    if (!force && fci_stat(out_path, &st) == FCI_OK && st.exists) {
        fprintf(stderr, "fastci init: %s already exists (pass --force to overwrite)\n", out_path);
        return 1;
    }

    JsonArena *ja = json_arena_create(NULL, 32U * 1024U);
    if (ja == NULL) {
        fprintf(stderr, "fastci init: out of memory\n");
        return 1;
    }

    JsonValue *root = json_make_object(ja);
    (void)json_obj_setz(root, ja, "version", json_make_stringz(ja, "1"));
    (void)json_obj_setz(root, ja, "name", json_make_stringz(ja, "fastci-pipeline"));
    (void)json_obj_setz(root, ja, "cache_dir", json_make_stringz(ja, ".fastci/cache"));

    JsonValue *jobs = json_make_array(ja);
    uint32_t   detected = 0;

    if (has_file_in(dir, "CMakeLists.txt")) {
        const char *in[3];
        size_t      n_in = 0;
        const char *sd[2];
        size_t      n_sd = 0;
        const char *out[] = {"build"};
        in[n_in++] = "CMakeLists.txt";
        if (has_dir_in(dir, "include")) {
            in[n_in++] = "include";
            sd[n_sd++] = "include";
        }
        if (has_dir_in(dir, "src")) {
            in[n_in++] = "src";
            sd[n_sd++] = "src";
        }
        init_add_job(ja, jobs, "c-build",
                     "cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --parallel",
                     NULL, in, n_in, out, 1U, NULL, 0U, "c", sd, n_sd);
        init_add_job(ja, jobs, "c-test",
                     "ctest --test-dir build --output-on-failure --parallel",
                     "c-build", NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U);
        detected++;
    }
    if (has_file_in(dir, "Cargo.toml")) {
        const char *in[2];
        size_t      n_in = 0;
        const char *sd[1];
        size_t      n_sd = 0;
        const char *out[] = {"target/release"};
        in[n_in++] = "Cargo.toml";
        if (has_dir_in(dir, "src")) {
            in[n_in++] = "src";
            sd[n_sd++] = "src";
        }
        init_add_job(ja, jobs, "rust-build",
                     "cargo build --release",
                     NULL, in, n_in, out, 1U, NULL, 0U, "rust", sd, n_sd);
        init_add_job(ja, jobs, "rust-test",
                     "cargo test --release",
                     "rust-build", NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U);
        detected++;
    }
    if (has_file_in(dir, "go.mod")) {
        const char *in[]  = {"go.mod"};
        const char *sd[]  = {"."};
        init_add_job(ja, jobs, "go-build", "go build ./...",
                     NULL, in, 1U, NULL, 0U, NULL, 0U, "go", sd, 1U);
        init_add_job(ja, jobs, "go-test", "go test ./...",
                     "go-build", NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U);
        detected++;
    }
    if (has_file_in(dir, "build.zig")) {
        const char *in[2];
        size_t      n_in = 0;
        const char *sd[1];
        size_t      n_sd = 0;
        const char *out[] = {"zig-out"};
        in[n_in++] = "build.zig";
        if (has_dir_in(dir, "src")) {
            in[n_in++] = "src";
            sd[n_sd++] = "src";
        }
        init_add_job(ja, jobs, "zig-build", "zig build -Doptimize=ReleaseFast",
                     NULL, in, n_in, out, 1U, NULL, 0U, "zig", sd, n_sd);
        init_add_job(ja, jobs, "zig-test", "zig build test",
                     "zig-build", NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U);
        detected++;
    }
    if (has_file_in(dir, "pyproject.toml") || has_file_in(dir, "requirements.txt")) {
        const char *in[] = {has_file_in(dir, "pyproject.toml") ? "pyproject.toml" : "requirements.txt"};
        const char *sd[] = {"."};
        init_add_job(ja, jobs, "python-test", "pytest -q",
                     NULL, in, 1U, NULL, 0U, NULL, 0U, "python", sd, 1U);
        detected++;
    }
    if (has_file_in(dir, "package.json")) {
        const char *in[2];
        size_t      n_in = 0;
        const char *sd[1];
        size_t      n_sd = 0;
        in[n_in++] = "package.json";
        if (has_dir_in(dir, "src")) {
            in[n_in++] = "src";
            sd[n_sd++] = "src";
        }
        init_add_job(ja, jobs, "js-build", "npm run build",
                     NULL, in, n_in, NULL, 0U, NULL, 0U, "js", sd, n_sd);
        init_add_job(ja, jobs, "js-test", "npm test",
                     "js-build", NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U);
        detected++;
    }
    if (has_file_in(dir, "pom.xml")) {
        const char *in[2];
        size_t      n_in = 0;
        in[n_in++] = "pom.xml";
        if (has_dir_in(dir, "src")) in[n_in++] = "src";
        init_add_job(ja, jobs, "java-build", "mvn -B -T 1C test-compile",
                     NULL, in, n_in, NULL, 0U, NULL, 0U, "java", NULL, 0U);
        init_add_job(ja, jobs, "java-test", "mvn -B -T 1C test",
                     "java-build", NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U);
        detected++;
    } else if (has_file_in(dir, "build.gradle") || has_file_in(dir, "build.gradle.kts")) {
        const char *in[] = {has_file_in(dir, "build.gradle.kts") ? "build.gradle.kts" : "build.gradle"};
        init_add_job(ja, jobs, "gradle-test", "gradle test --parallel",
                     NULL, in, 1U, NULL, 0U, NULL, 0U, "java", NULL, 0U);
        detected++;
    }
    if (has_ext_in(dir, ".sln") || has_ext_in(dir, ".csproj")) {
        init_add_job(ja, jobs, "dotnet-build", "dotnet build -c Release --nologo",
                     NULL, NULL, 0U, NULL, 0U, NULL, 0U, "csharp", NULL, 0U);
        init_add_job(ja, jobs, "dotnet-test", "dotnet test -c Release --no-build --nologo",
                     "dotnet-build", NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U);
        detected++;
    }
    if (has_file_in(dir, "Package.swift")) {
        const char *in[2];
        size_t      n_in = 0;
        in[n_in++] = "Package.swift";
        if (has_dir_in(dir, "Sources")) in[n_in++] = "Sources";
        init_add_job(ja, jobs, "swift-build", "swift build -c release",
                     NULL, in, n_in, NULL, 0U, NULL, 0U, "swift", NULL, 0U);
        init_add_job(ja, jobs, "swift-test", "swift test",
                     "swift-build", NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U);
        detected++;
    }
    if (detected == 0) {
        init_add_job(ja, jobs, "hello", "echo FastCi ready",
                     NULL, NULL, 0U, NULL, 0U, NULL, 0U, NULL, NULL, 0U);
    }

    (void)json_obj_setz(root, ja, "jobs", jobs);

    JsonWriteOpts wopts;
    memset(&wopts, 0, sizeof(wopts));
    wopts.pretty      = true;
    wopts.indent      = 2U;
    wopts.trailing_nl = true;

    char  *json_text = NULL;
    size_t json_len  = 0;
    if (json_write_arena(root, ja, &json_text, &json_len, &wopts) != JSON_OK ||
        json_text == NULL) {
        json_arena_destroy(ja);
        fprintf(stderr, "fastci init: failed to serialize manifest\n");
        return 1;
    }

    fci_err_t err;
    fci_err_clear(&err);
    fci_status_t st_w = fci_write_file_atomic(out_path, json_text, json_len, 0644U, &err);
    json_arena_destroy(ja);
    if (st_w != FCI_OK) {
        fprintf(stderr, "fastci init: %s\n", err.msg);
        return 1;
    }

    printf("Generated %s (detected %u ecosystem%s)\n",
           out_path, detected, (detected == 1U) ? "" : "s");
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        print_usage();
        return 0;
    }
    const char *cmd = argv[1];
    if (strcmp(cmd, "-h") == 0 || strcmp(cmd, "--help") == 0 || strcmp(cmd, "help") == 0) {
        print_usage();
        return 0;
    }
    if (strcmp(cmd, "version") == 0 || strcmp(cmd, "--version") == 0 || strcmp(cmd, "-V") == 0) {
        return cmd_version();
    }
    if (strcmp(cmd, "validate") == 0) return cmd_validate_or_plan(argc, argv, false);
    if (strcmp(cmd, "plan") == 0)     return cmd_validate_or_plan(argc, argv, true);
    if (strcmp(cmd, "run") == 0)      return cmd_run(argc, argv);
    if (strcmp(cmd, "init") == 0)     return cmd_init(argc, argv);
    if (strcmp(cmd, "cc") == 0 || strcmp(cmd, "wrap") == 0) return cmd_cc(argc, argv);
    if (strcmp(cmd, "deps") == 0)     return cmd_deps(argc, argv);
    if (strcmp(cmd, "hash") == 0)     return cmd_hash(argc, argv);
    if (strcmp(cmd, "pack") == 0)     return cmd_pack(argc, argv);
    if (strcmp(cmd, "unpack") == 0)   return cmd_unpack(argc, argv);
    if (strcmp(cmd, "cache") == 0)    return cmd_cache(argc, argv);
    if (strcmp(cmd, "metrics") == 0)  return cmd_metrics(argc, argv);
    if (strcmp(cmd, "report") == 0)   return cmd_report(argc, argv);
    if (strcmp(cmd, "stats") == 0) {
        /* `fastci stats [opts]` == `fastci cache stats [opts]` */
        char **cargv = (char **)calloc((size_t)argc + 2U, sizeof(char *));
        if (cargv == NULL) return 1;
        cargv[0] = argv[0];
        cargv[1] = (char *)"cache";
        cargv[2] = (char *)"stats";
        for (int i = 2; i < argc; ++i) cargv[i + 1] = argv[i];
        int rc = cmd_cache(argc + 1, cargv);
        free(cargv);
        return rc;
    }
    if (strcmp(cmd, "emit-gha") == 0)     return cmd_emit_gha(argc, argv);
    if (strcmp(cmd, "remote-serve") == 0) return cmd_remote_serve(argc, argv);
    if (strcmp(cmd, "dist-serve") == 0)  return cmd_dist_serve(argc, argv);
    if (strcmp(cmd, "dist-worker") == 0) return cmd_dist_worker(argc, argv);
    if (strcmp(cmd, "dist-info") == 0)   return cmd_dist_info();
    if (strcmp(cmd, "doctor") == 0)       return cmd_doctor(argc, argv);
    if (strcmp(cmd, "bench") == 0)        return cmd_bench(argc, argv);

    /* Direct compiler-launcher support:
     *   - Cargo: RUSTC_WRAPPER=fastci (`fastci /path/to/rustc <args...>`)
     *   - CMake: -DCMAKE_C_COMPILER_LAUNCHER=fastci (`fastci /usr/bin/cc <args...>`)
     *   - CMake: -DCMAKE_<LANG>_LINKER_LAUNCHER=fastci. GCC/Clang link through the compiler
     *     driver; MSVC and clang-cl call link.exe / lld-link.exe directly. Safe MSVC
     *     link.exe / lld-link.exe and cl link-mode steps are cached fail-closed (unmodeled
     *     options or ambiguous inputs run direct exactly as under `fastci wrap --`). */
    {
        const char *slash  = strrchr(cmd, '/');
        const char *bslash = strrchr(cmd, '\\');
        const char *base   = cmd;
        if (slash != NULL && slash + 1 > base) base = slash + 1;
        if (bslash != NULL && bslash + 1 > base) base = bslash + 1;
        char low[64];
        size_t blen = strlen(base);
        if (blen > 4U &&
            (strcmp(base + blen - 4U, ".exe") == 0 || strcmp(base + blen - 4U, ".EXE") == 0)) {
            blen -= 4U;
        }
        if (blen >= sizeof(low)) blen = sizeof(low) - 1U;
        for (size_t i = 0; i < blen; ++i) {
            char c = base[i];
            low[i] = (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
        }
        low[blen] = '\0';

        static const char *const k_wrapped_tools[] = {
            "rustc", "gcc", "g++", "cc", "c++", "clang", "clang++",
            "cl", "clang-cl", "zig", "swiftc", "esbuild", "link", "lld-link"
        };
        bool matched = false;
        for (size_t i = 0; i < sizeof(k_wrapped_tools) / sizeof(k_wrapped_tools[0]); ++i) {
            if (strcmp(low, k_wrapped_tools[i]) == 0 ||
                strncmp(low, "gcc-", 4U) == 0 || strncmp(low, "clang-", 6U) == 0 ||
                strncmp(low, "g++-", 4U) == 0) {
                matched = true;
                break;
            }
        }
        if (matched) {
            fci_ccache_opts_t opts;
            memset(&opts, 0, sizeof(opts));
            opts.remote_url = main_remote_env_url();
            fci_ccache_stats_t stats;
            fci_err_t          err;
            fci_err_clear(&err);
            if (fci_ccache_exec(&opts, (const char *const *)(argv + 1),
                                (size_t)(argc - 1), &stats, &err) != FCI_OK) {
                fprintf(stderr, "fastci wrap: %s\n", err.msg);
                return 1;
            }
            return stats.exit_code;
        }
    }

    fprintf(stderr, "fastci: unknown command '%s'\n", cmd);
    print_usage();
    return 2;
}
