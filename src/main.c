/* FastCi - Hardened C11 + Assembly CI/CD acceleration engine CLI.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/asm_kernels.h"
#include "fastci/bench.h"
#include "fastci/cas.h"
#include "fastci/ccache.h"
#include "fastci/cpu.h"
#include "fastci/dep_scan.h"
#include "fastci/err.h"
#include "fastci/hash.h"
#include "fastci/manifest.h"
#include "fastci/os.h"
#include "fastci/report.h"
#include "fastci/sched.h"
#include "fastci/types.h"

#include "json_pal.h"
#include "slz.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(void) {
    fprintf(stdout,
        "FastCi %s - Ultra-fast, low-resource C11 + Assembly CI/CD engine\n"
        "License: GPL-3.0-only OR LicenseRef-FastCi-Commercial\n\n"
        "Usage:\n"
        "  fastci run      [-f fastci.json] [-j N] [--ram MB] [--target ID]\n"
        "                  [--cache-dir DIR] [--no-cache] [--keep-going] [--dry-run]\n"
        "                  [--report FILE] [--trace FILE] [--summary FILE] [-v]\n"
        "  fastci validate [-f fastci.json]\n"
        "  fastci plan     [-f fastci.json]\n"
        "  fastci cc       [--cache-dir DIR] [-v] -- <compiler> <args...>\n"
        "  fastci hash     <path...>\n"
        "  fastci pack     <out.slz> <inputs...> [--codec lz4|store|zstd] [-j N]\n"
        "  fastci unpack   <archive> <dest_dir> [-j N]\n"
        "  fastci cache    <stats|gc|clear> [--cache-dir DIR] [--max-mb N]\n"
        "  fastci emit-gha [-f fastci.json] [-o .github/workflows/fastci.yml]\n"
        "  fastci bench    [--iters N] [--json]\n"
        "  fastci version\n",
        FCI_VERSION_STR);
}

static int cmd_version(void) {
    const fci_cpu_caps_t *caps = fci_cpu_caps();
    printf("FastCi %s\n", FCI_VERSION_STR);
    printf("  Host        : %s (%u logical CPUs, %llu MiB RAM)\n",
           fci_os_host_name(), fci_os_cpu_count(), (unsigned long long)fci_os_total_ram_mb());
    printf("  Runtime     : %s\n",
           FCI_IS_FILC ? "Fil-C (Garbage-Collected Memory-Safe C + SaRCAsm)" : "Native C11");
    printf("  ASM Kernels : %s (SSE2=%d SSE4.2=%d AVX2=%d NEON=%d ARM-CRC32=%d)\n",
           FCI_HAS_ASM_KERNELS ? "enabled" : "portable-c-fallback",
           caps->has_sse2 ? 1 : 0, caps->has_sse42 ? 1 : 0, caps->has_avx2 ? 1 : 0,
           caps->has_neon ? 1 : 0, caps->has_arm_crc32 ? 1 : 0);
    printf("  Libraries   : sJson %s | slibz %s (zstd=%s)\n",
           SJSON_VERSION, slz_version_string(), slz_has_zstd() ? "yes" : "no");
    printf("  License     : GPL-3.0-only OR LicenseRef-FastCi-Commercial\n");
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

    printf("FastCi [%s] %s | wall=%.1fms saved=%.1fms | ok=%u cached=%u failed=%u skipped=%u | rss=%lluKiB\n",
           p.name,
           summary.success ? "PASS" : "FAIL",
           (double)summary.total_wall_ns / 1e6,
           (double)summary.saved_wall_ns / 1e6,
           summary.jobs_passed, summary.jobs_cached,
           summary.jobs_failed, summary.jobs_skipped,
           (unsigned long long)summary.self_peak_rss_kb);

    int rc = summary.success ? 0 : 1;
    fci_run_summary_free(&summary);
    fci_pipeline_destroy(&p);
    return rc;
}

static int cmd_cc(int argc, char **argv) {
    fci_ccache_opts_t opts;
    memset(&opts, 0, sizeof(opts));

    int cmd_start = -1;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--") == 0) {
            cmd_start = i + 1;
            break;
        } else if (strcmp(argv[i], "--cache-dir") == 0 && i + 1 < argc) {
            opts.cache_dir = argv[++i];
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

    if (cmd_start < 0 || cmd_start >= argc) {
        fprintf(stderr, "fastci cc: missing compiler command after '--'\n");
        return 2;
    }

    fci_ccache_stats_t stats;
    fci_err_t          err;
    fci_err_clear(&err);
    if (fci_ccache_exec(&opts, (const char *const *)(argv + cmd_start),
                        (size_t)(argc - cmd_start), &stats, &err) != FCI_OK) {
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
                (void)fci_path_join(fp, sizeof(fp), argv[i], files.paths[k]);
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

static int cmd_cache(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: fastci cache <stats|gc|clear> [--cache-dir DIR] [--max-mb N]\n");
        return 2;
    }
    const char *sub    = argv[2];
    const char *cdir   = ".fastci/cache";
    uint64_t    max_mb = 512U;

    for (int i = 3; i < argc; ++i) {
        if ((strcmp(argv[i], "--cache-dir") == 0 || strcmp(argv[i], "--cache") == 0) &&
            i + 1 < argc) {
            cdir = argv[++i];
        } else if (strcmp(argv[i], "--max-mb") == 0 && i + 1 < argc) {
            max_mb = (uint64_t)strtoull(argv[++i], NULL, 10);
        }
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
        printf("CAS '%s': %llu entries | archives=%llu B | meta=%llu B | total=%.2f MiB\n",
               cdir, (unsigned long long)st.entry_count,
               (unsigned long long)st.total_archive_bytes,
               (unsigned long long)st.total_meta_bytes,
               (double)(st.total_archive_bytes + st.total_meta_bytes) / (1024.0 * 1024.0));
        return 0;
    }
    if (strcmp(sub, "gc") == 0) {
        if (fci_cas_gc(&cas, max_mb * 1024ULL * 1024ULL, &st, &err) != FCI_OK) {
            fprintf(stderr, "fastci cache gc: %s\n", err.msg);
            return 1;
        }
        printf("CAS GC '%s': evicted %llu entries, reclaimed %llu B, remaining %llu entries\n",
               cdir, (unsigned long long)st.evicted_entries,
               (unsigned long long)st.reclaimed_bytes,
               (unsigned long long)st.entry_count);
        return 0;
    }

    fprintf(stderr, "fastci cache: unknown subcommand '%s'\n", sub);
    return 2;
}

static int cmd_emit_gha(int argc, char **argv) {
    const char *manifest = "fastci.json";
    const char *out_path = ".github/workflows/fastci.yml";
    bool        have_pos = false;

    for (int i = 2; i < argc; ++i) {
        if ((strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--file") == 0 ||
             strcmp(argv[i], "--manifest") == 0) &&
            i + 1 < argc) {
            manifest = argv[++i];
        } else if ((strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "--out") == 0) && i + 1 < argc) {
            out_path = argv[++i];
        } else if (argv[i][0] != '-' && !have_pos) {
            manifest = argv[i];
            have_pos = true;
        }
    }

    fci_pipeline_t p;
    fci_err_t      err;
    fci_err_clear(&err);
    if (fci_manifest_load(manifest, NULL, &p, &err) != FCI_OK) {
        fprintf(stderr, "fastci emit-gha: %s\n", err.msg);
        return 1;
    }
    if (fci_report_emit_gha(out_path, &p, manifest, &err) != FCI_OK) {
        fprintf(stderr, "fastci emit-gha: %s\n", err.msg);
        fci_pipeline_destroy(&p);
        return 1;
    }
    printf("Generated GitHub Actions workflow -> %s\n", out_path);
    fci_pipeline_destroy(&p);
    return 0;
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
    if (strcmp(cmd, "cc") == 0)       return cmd_cc(argc, argv);
    if (strcmp(cmd, "hash") == 0)     return cmd_hash(argc, argv);
    if (strcmp(cmd, "pack") == 0)     return cmd_pack(argc, argv);
    if (strcmp(cmd, "unpack") == 0)   return cmd_unpack(argc, argv);
    if (strcmp(cmd, "cache") == 0)    return cmd_cache(argc, argv);
    if (strcmp(cmd, "emit-gha") == 0) return cmd_emit_gha(argc, argv);
    if (strcmp(cmd, "bench") == 0)    return cmd_bench(argc, argv);

    fprintf(stderr, "fastci: unknown command '%s'\n", cmd);
    print_usage();
    return 2;
}
