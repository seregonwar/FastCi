/* FastCi - Report exporters (sJson JSON, Chrome Trace, Markdown, GitHub Actions YAML).
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "fastci/report.h"
#include "fastci/hash.h"
#include "fastci/os.h"

#include "json_pal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static double runner_cost_multiplier(void) {
#if defined(FCI_OS_WINDOWS)
    return 2.0;
#elif defined(FCI_OS_MACOS)
    return 10.0;
#else
    return 1.0;
#endif
}

fci_status_t fci_report_write_json(const char *path,
                                   const fci_pipeline_t *pipeline,
                                   const fci_run_summary_t *summary,
                                   fci_err_t *err) {
    if (path == NULL || pipeline == NULL || summary == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid report_write_json arguments");
    }

    JsonArena *ja = json_arena_create(NULL, 64U * 1024U);
    if (ja == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM creating sJson arena for report");
    }

    double mult       = runner_cost_multiplier();
    double wall_ms    = (double)summary->total_wall_ns / 1e6;
    double saved_ms   = (double)summary->saved_wall_ns / 1e6;

    JsonValue *root = json_make_object(ja);
    (void)json_obj_setz(root, ja, "fastci_version", json_make_stringz(ja, FCI_VERSION_STR));
    (void)json_obj_setz(root, ja, "pipeline", json_make_stringz(ja, pipeline->name ? pipeline->name : ""));
    (void)json_obj_setz(root, ja, "host", json_make_stringz(ja, fci_os_host_name()));
    (void)json_obj_setz(root, ja, "filc_runtime", json_make_bool(ja, FCI_IS_FILC != 0));
    (void)json_obj_setz(root, ja, "success", json_make_bool(ja, summary->success));
    (void)json_obj_setz(root, ja, "wall_ms", json_make_float(ja, wall_ms));
    (void)json_obj_setz(root, ja, "cpu_ms", json_make_float(ja, (double)summary->total_cpu_ns / 1e6));
    (void)json_obj_setz(root, ja, "saved_ms", json_make_float(ja, saved_ms));
    (void)json_obj_setz(root, ja, "runner_cost_multiplier", json_make_float(ja, mult));
    (void)json_obj_setz(root, ja, "billed_wall_ms", json_make_float(ja, wall_ms * mult));
    (void)json_obj_setz(root, ja, "saved_billed_ms", json_make_float(ja, saved_ms * mult));
    (void)json_obj_setz(root, ja, "statcache_hits", json_make_int(ja, (int64_t)summary->statcache_hits));
    (void)json_obj_setz(root, ja, "statcache_misses", json_make_int(ja, (int64_t)summary->statcache_misses));
    (void)json_obj_setz(root, ja, "statcache_verified_hits",
                        json_make_int(ja, (int64_t)summary->statcache_verified_hits));
    (void)json_obj_setz(root, ja, "statcache_tamper_detected",
                        json_make_int(ja, (int64_t)summary->statcache_tamper_detected));
    (void)json_obj_setz(root, ja, "remote_hits", json_make_int(ja, (int64_t)summary->remote_hits));
    (void)json_obj_setz(root, ja, "remote_misses", json_make_int(ja, (int64_t)summary->remote_misses));
    (void)json_obj_setz(root, ja, "remote_uploads", json_make_int(ja, (int64_t)summary->remote_uploads));
    (void)json_obj_setz(root, ja, "remote_errors", json_make_int(ja, (int64_t)summary->remote_errors));
    (void)json_obj_setz(root, ja, "remote_bytes_rx", json_make_int(ja, (int64_t)summary->remote_bytes_rx));
    (void)json_obj_setz(root, ja, "remote_bytes_tx", json_make_int(ja, (int64_t)summary->remote_bytes_tx));
    (void)json_obj_setz(root, ja, "direct_spawns", json_make_int(ja, (int64_t)summary->direct_spawns));
    (void)json_obj_setz(root, ja, "self_peak_rss_kb", json_make_int(ja, (int64_t)summary->self_peak_rss_kb));
    (void)json_obj_setz(root, ja, "max_job_rss_kb", json_make_int(ja, (int64_t)summary->max_job_rss_kb));
    (void)json_obj_setz(root, ja, "workers_used", json_make_int(ja, (int64_t)summary->workers_used));
    (void)json_obj_setz(root, ja, "jobs_passed", json_make_int(ja, (int64_t)summary->jobs_passed));
    (void)json_obj_setz(root, ja, "jobs_cached", json_make_int(ja, (int64_t)summary->jobs_cached));
    (void)json_obj_setz(root, ja, "jobs_failed", json_make_int(ja, (int64_t)summary->jobs_failed));
    (void)json_obj_setz(root, ja, "jobs_skipped", json_make_int(ja, (int64_t)summary->jobs_skipped));

    JsonValue *jobs_arr = json_make_array(ja);
    for (size_t i = 0; i < summary->count; ++i) {
        const fci_job_run_t *r = &summary->runs[i];
        JsonValue *jo = json_make_object(ja);
        (void)json_obj_setz(jo, ja, "id", json_make_stringz(ja, r->job_id ? r->job_id : ""));
        (void)json_obj_setz(jo, ja, "name", json_make_stringz(ja, r->job_name ? r->job_name : ""));
        (void)json_obj_setz(jo, ja, "state", json_make_stringz(ja, fci_job_state_str(r->state)));
        (void)json_obj_setz(jo, ja, "exit_code", json_make_int(ja, (int64_t)r->exit_code));
        (void)json_obj_setz(jo, ja, "timed_out", json_make_bool(ja, r->timed_out));
        (void)json_obj_setz(jo, ja, "attempts", json_make_int(ja, (int64_t)r->attempts));
        (void)json_obj_setz(jo, ja, "worker_id", json_make_int(ja, (int64_t)r->worker_id));
        (void)json_obj_setz(jo, ja, "start_ms", json_make_float(ja, (double)r->start_offset_ns / 1e6));
        (void)json_obj_setz(jo, ja, "duration_ms", json_make_float(ja, (double)r->duration_ns / 1e6));
        (void)json_obj_setz(jo, ja, "saved_ms", json_make_float(ja, (double)r->saved_duration_ns / 1e6));
        (void)json_obj_setz(jo, ja, "peak_rss_kb", json_make_int(ja, (int64_t)r->peak_rss_kb));
        (void)json_obj_setz(jo, ja, "cache_archive_bytes",
                            json_make_int(ja, (int64_t)r->cache_archive_bytes));
        (void)json_obj_setz(jo, ja, "remote_cached", json_make_bool(ja, r->remote_cached));
        if (r->has_action_key) {
            char hex[65];
            fci_digest_to_hex(&r->action_key, hex);
            (void)json_obj_setz(jo, ja, "action_key", json_make_string(ja, hex, 64U));
        }
        if (r->error_msg[0] != '\0') {
            (void)json_obj_setz(jo, ja, "error", json_make_stringz(ja, r->error_msg));
        }
        if (r->opaque_reason[0] != '\0') {
            (void)json_obj_setz(jo, ja, "opaque_reason",
                                json_make_stringz(ja, r->opaque_reason));
        }
        (void)json_arr_push(jobs_arr, ja, jo);
    }
    (void)json_obj_setz(root, ja, "jobs", jobs_arr);

    JsonWriteOpts wopts;
    memset(&wopts, 0, sizeof(wopts));
    wopts.pretty      = true;
    wopts.indent      = 2U;
    wopts.trailing_nl = true;

    char  *out_str = NULL;
    size_t out_len = 0;
    JsonError je = json_write_arena(root, ja, &out_str, &out_len, &wopts);
    if (je != JSON_OK || out_str == NULL) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_IO, "sJson write failed for report");
    }

    fci_status_t st = fci_write_file_atomic(path, out_str, out_len, 0644U, err);
    json_arena_destroy(ja);
    return st;
}

fci_status_t fci_report_write_trace(const char *path,
                                    const fci_pipeline_t *pipeline,
                                    const fci_run_summary_t *summary,
                                    fci_err_t *err) {
    if (path == NULL || pipeline == NULL || summary == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid report_write_trace arguments");
    }

    JsonArena *ja = json_arena_create(NULL, 64U * 1024U);
    if (ja == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM creating sJson arena for trace");
    }

    JsonValue *root = json_make_object(ja);
    JsonValue *evs  = json_make_array(ja);

    for (size_t i = 0; i < summary->count; ++i) {
        const fci_job_run_t *r = &summary->runs[i];
        if (r->state == FCI_JOB_SKIPPED || r->state == FCI_JOB_PENDING) {
            continue;
        }
        JsonValue *ev = json_make_object(ja);
        (void)json_obj_setz(ev, ja, "name", json_make_stringz(ja, r->job_id ? r->job_id : ""));
        (void)json_obj_setz(ev, ja, "cat",
                            json_make_stringz(ja, (r->state == FCI_JOB_CACHED) ? "cached" : "job"));
        (void)json_obj_setz(ev, ja, "ph", json_make_stringz(ja, "X"));
        (void)json_obj_setz(ev, ja, "pid", json_make_int(ja, 1));
        (void)json_obj_setz(ev, ja, "tid", json_make_int(ja, (int64_t)(r->worker_id + 1U)));
        (void)json_obj_setz(ev, ja, "ts", json_make_int(ja, (int64_t)(r->start_offset_ns / 1000ULL)));
        (void)json_obj_setz(ev, ja, "dur",
                            json_make_int(ja, (int64_t)((r->duration_ns + 999ULL) / 1000ULL)));

        JsonValue *args = json_make_object(ja);
        (void)json_obj_setz(args, ja, "state", json_make_stringz(ja, fci_job_state_str(r->state)));
        (void)json_obj_setz(args, ja, "exit_code", json_make_int(ja, (int64_t)r->exit_code));
        (void)json_obj_setz(args, ja, "peak_rss_kb", json_make_int(ja, (int64_t)r->peak_rss_kb));
        (void)json_obj_setz(ev, ja, "args", args);

        (void)json_arr_push(evs, ja, ev);
    }

    (void)json_obj_setz(root, ja, "traceEvents", evs);
    (void)json_obj_setz(root, ja, "displayTimeUnit", json_make_stringz(ja, "ms"));

    JsonWriteOpts wopts;
    memset(&wopts, 0, sizeof(wopts));
    wopts.trailing_nl = true;

    char  *out_str = NULL;
    size_t out_len = 0;
    JsonError je = json_write_arena(root, ja, &out_str, &out_len, &wopts);
    if (je != JSON_OK || out_str == NULL) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_IO, "sJson write failed for Chrome trace");
    }

    fci_status_t st = fci_write_file_atomic(path, out_str, out_len, 0644U, err);
    json_arena_destroy(ja);
    return st;
}

typedef struct {
    char  *buf;
    size_t len;
    size_t cap;
    bool   oom;
} strbuf_t;

static bool sb_append(strbuf_t *sb, const char *s, size_t n) {
    if (sb->oom) return false;
    if (n == 0U) return true;
    if (n > (SIZE_MAX - 1U) - sb->len) {
        sb->oom = true;
        return false;
    }
    if (sb->len + n + 1U > sb->cap) {
        size_t ncap = (sb->cap == 0) ? 4096U : (sb->cap * 2U);
        while (ncap < sb->len + n + 1U) {
            if (ncap > SIZE_MAX / 2U) {
                ncap = sb->len + n + 1U;
                break;
            }
            ncap *= 2U;
        }
        char *nb = (char *)realloc(sb->buf, ncap);
        if (nb == NULL) {
            sb->oom = true;
            return false;
        }
        sb->buf = nb;
        sb->cap = ncap;
    }
    memcpy(sb->buf + sb->len, s, n);
    sb->len += n;
    sb->buf[sb->len] = '\0';
    return true;
}

static FCI_PRINTF(2, 3) bool sb_appendf(strbuf_t *sb, const char *fmt, ...) {
    if (sb->oom) return false;
    char tmp[1024];
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n < 0) {
        va_end(ap2);
        return false;
    }
    if ((size_t)n < sizeof(tmp)) {
        va_end(ap2);
        return sb_append(sb, tmp, (size_t)n);
    }
    size_t need = (size_t)n;
    char  *dyn  = (char *)malloc(need + 1U);
    if (dyn == NULL) {
        va_end(ap2);
        sb->oom = true;
        return false;
    }
    int n2 = vsnprintf(dyn, need + 1U, fmt, ap2);
    va_end(ap2);
    if (n2 < 0) {
        free(dyn);
        return false;
    }
    bool ok = sb_append(sb, dyn, ((size_t)n2 < need) ? (size_t)n2 : need);
    free(dyn);
    return ok;
}

/* Append a sanitized single-line comment fragment (no CR/LF/NUL/control chars). */
static bool sb_append_comment_safe(strbuf_t *sb, const char *s) {
    if (s == NULL) return true;
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
        char c = (*p < 0x20U || *p == 0x7FU) ? ' ' : (char)*p;
        if (!sb_append(sb, &c, 1U)) return false;
    }
    return true;
}

/* Append a YAML single-quoted scalar ('...' with '' escaping and control chars stripped). */
static bool sb_append_yaml_sq(strbuf_t *sb, const char *s) {
    if (!sb_append(sb, "'", 1U)) return false;
    if (s != NULL) {
        for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
            if (*p == '\'') {
                if (!sb_append(sb, "''", 2U)) return false;
            } else if (*p < 0x20U || *p == 0x7FU) {
                if (!sb_append(sb, " ", 1U)) return false;
            } else {
                char c = (char)*p;
                if (!sb_append(sb, &c, 1U)) return false;
            }
        }
    }
    return sb_append(sb, "'", 1U);
}

/* Append a POSIX-sh single-quoted token (escapes ' as '\'' and strips CR/LF/control chars). */
static bool sb_append_sh_sq(strbuf_t *sb, const char *s) {
    if (!sb_append(sb, "'", 1U)) return false;
    if (s != NULL) {
        for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
            if (*p == '\'') {
                if (!sb_append(sb, "'\\''", 4U)) return false;
            } else if (*p < 0x20U || *p == 0x7FU) {
                /* strip control characters so newlines cannot split shell commands */
            } else {
                char c = (char)*p;
                if (!sb_append(sb, &c, 1U)) return false;
            }
        }
    }
    return sb_append(sb, "'", 1U);
}

/* Append a GitHub Actions expression single-quoted string literal ('...' inside ${{ ... }}). */
static bool sb_append_gha_expr_sq(strbuf_t *sb, const char *s) {
    if (!sb_append(sb, "'", 1U)) return false;
    if (s != NULL) {
        for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
            if (*p == '\'') {
                if (!sb_append(sb, "''", 2U)) return false;
            } else if (*p < 0x20U || *p == 0x7FU) {
                /* strip control characters */
            } else {
                char c = (char)*p;
                if (!sb_append(sb, &c, 1U)) return false;
            }
        }
    }
    return sb_append(sb, "'", 1U);
}

fci_status_t fci_report_write_markdown(const char *path,
                                       const fci_pipeline_t *pipeline,
                                       const fci_run_summary_t *summary,
                                       fci_err_t *err) {
    if (path == NULL || pipeline == NULL || summary == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid report_write_markdown arguments");
    }

    strbuf_t sb;
    memset(&sb, 0, sizeof(sb));

    double mult     = runner_cost_multiplier();
    double wall_ms  = (double)summary->total_wall_ns / 1e6;
    double saved_ms = (double)summary->saved_wall_ns / 1e6;

    (void)sb_appendf(&sb, "## FastCi Run Summary: `%s`\n\n",
                     pipeline->name ? pipeline->name : "pipeline");
    (void)sb_appendf(&sb,
                     "- **Status**: %s\n"
                     "- **Wall time**: `%.1f ms` (saved by CAS: `%.1f ms` | runner weight `%.0fx`: `%.1f ms` billed, `%.1f ms` saved)\n"
                     "- **Jobs**: `%u` passed, `%u` cached, `%u` failed, `%u` skipped\n"
                     "- **I/O Fast Paths**: statcache `%llu` hits (`%llu` sample-verified, `%llu` tamper catches) / `%llu` misses | direct spawns: `%u`\n"
                     "- **Remote CAS**: `%llu` hits, `%llu` uploads (`%llu` B rx / `%llu` B tx, `%llu` errors)\n"
                     "- **Workers**: `%u` | **FastCi Peak RSS**: `%llu KiB` | **Runtime**: `%s`\n\n",
                     summary->success ? "PASS" : "FAIL",
                     wall_ms, saved_ms, mult, wall_ms * mult, saved_ms * mult,
                     summary->jobs_passed, summary->jobs_cached,
                     summary->jobs_failed, summary->jobs_skipped,
                     (unsigned long long)summary->statcache_hits,
                     (unsigned long long)summary->statcache_verified_hits,
                     (unsigned long long)summary->statcache_tamper_detected,
                     (unsigned long long)summary->statcache_misses,
                     summary->direct_spawns,
                     (unsigned long long)summary->remote_hits,
                     (unsigned long long)summary->remote_uploads,
                     (unsigned long long)summary->remote_bytes_rx,
                     (unsigned long long)summary->remote_bytes_tx,
                     (unsigned long long)summary->remote_errors,
                     summary->workers_used,
                     (unsigned long long)summary->self_peak_rss_kb,
                     FCI_IS_FILC ? "Fil-C (memory-safe)" : "Native C");

    (void)sb_appendf(&sb,
                     "| Job | State | Duration (ms) | Peak RSS (KiB) | CAS Archive |\n"
                     "| --- | --- | ---: | ---: | ---: |\n");

    for (size_t i = 0; i < summary->count; ++i) {
        const fci_job_run_t *r = &summary->runs[i];
        (void)sb_appendf(&sb, "| `%s` | `%s` | %.2f | %llu | %llu B |\n",
                         r->job_id ? r->job_id : "",
                         fci_job_state_str(r->state),
                         (double)r->duration_ns / 1e6,
                         (unsigned long long)r->peak_rss_kb,
                         (unsigned long long)r->cache_archive_bytes);
    }

    if (sb.buf == NULL || sb.oom) {
        free(sb.buf);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM building Markdown report");
    }
    fci_status_t st = fci_write_file_atomic(path, sb.buf, sb.len, 0644U, err);
    free(sb.buf);
    return st;
}

fci_status_t fci_report_emit_gha(const char *out_path,
                                 const fci_pipeline_t *pipeline,
                                 const char *manifest_rel_path,
                                 bool allow_defender_exclusion,
                                 fci_err_t *err) {
    if (out_path == NULL || pipeline == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid report_emit_gha arguments");
    }

    const char *mpath = (manifest_rel_path != NULL && manifest_rel_path[0] != '\0')
                        ? manifest_rel_path
                        : "fastci.json";
    const char *pname = (pipeline->name != NULL && pipeline->name[0] != '\0')
                        ? pipeline->name
                        : "FastCi Pipeline";
    const char *cdir  = (pipeline->cache_dir != NULL && pipeline->cache_dir[0] != '\0')
                        ? pipeline->cache_dir
                        : ".fastci/cache";

    strbuf_t sb;
    memset(&sb, 0, sizeof(sb));

    (void)sb_appendf(&sb, "# Generated by FastCi %s from ", FCI_VERSION_STR);
    (void)sb_append_comment_safe(&sb, mpath);
    (void)sb_appendf(&sb,
        "\n"
        "# FastCi accelerates existing CI/CD platforms (GitHub Actions, GitLab CI, LocalCI)\n"
        "# without replacing them.\n"
        "name: ");
    (void)sb_append_yaml_sq(&sb, pname);
    (void)sb_appendf(&sb,
        "\n\n"
        "on:\n"
        "  push:\n"
        "  pull_request:\n"
        "  workflow_dispatch:\n\n"
        "jobs:\n"
        "  fastci:\n"
        "    strategy:\n"
        "      fail-fast: false\n"
        "      matrix:\n"
        "        os: [ubuntu-latest, ubuntu-24.04-arm, macos-latest, windows-latest]\n"
        "    runs-on: ${{ matrix.os }}\n"
        "    steps:\n"
        "      - uses: actions/checkout@v4\n"
        "        with:\n"
        "          submodules: recursive\n");

    if (allow_defender_exclusion) {
        (void)sb_appendf(&sb,
            "      # OPT-IN ONLY (--unsafe-win-defender-exclude): excluded strictly on non-PR\n"
            "      # trusted workflows. Never enable for untrusted pull_request code.\n"
            "      - name: Opt-in Windows Defender workspace exclusion (trusted events only)\n"
            "        if: runner.os == 'Windows' && github.event_name != 'pull_request'\n"
            "        shell: pwsh\n"
            "        run: |\n"
            "          try {\n"
            "            Add-MpPreference -ExclusionPath \"$env:GITHUB_WORKSPACE\" -ErrorAction SilentlyContinue\n"
            "          } catch {}\n");
    } else {
        (void)sb_appendf(&sb,
            "      # Windows Defender exclusions are disabled by default for pull_request safety.\n"
            "      # For trusted-only workflows, re-generate with --unsafe-win-defender-exclude.\n");
    }

    (void)sb_appendf(&sb,
        "      - uses: actions/cache@v4\n"
        "        with:\n"
        "          path: ");
    (void)sb_append_yaml_sq(&sb, cdir);
    (void)sb_appendf(&sb,
        "\n"
        "          key: fastci-${{ runner.os }}-${{ runner.arch }}-${{ hashFiles(");
    (void)sb_append_gha_expr_sq(&sb, mpath);
    (void)sb_appendf(&sb,
        ") }}\n"
        "          restore-keys: |\n"
        "            fastci-${{ runner.os }}-${{ runner.arch }}-\n"
        "      - name: Run FastCi pipeline (%zu jobs)\n"
        "        shell: bash\n"
        "        env:\n"
        "          # Optional: share CAS across ephemeral runners (read-only on PRs)\n"
        "          # FASTCI_REMOTE_CACHE: ${{ vars.FASTCI_REMOTE_CACHE }}\n"
        "          # FASTCI_REMOTE_TOKEN: ${{ secrets.FASTCI_REMOTE_TOKEN }}\n"
        "          FASTCI_REMOTE_READ_ONLY: ${{ github.event_name == 'pull_request' && '1' || '0' }}\n"
        "        run: |\n"
        "          fastci run -f ",
        pipeline->job_count);
    (void)sb_append_sh_sq(&sb, mpath);
    (void)sb_appendf(&sb,
        " -v --report fastci-report.json --trace fastci-trace.json --summary \"$GITHUB_STEP_SUMMARY\"\n");

    if (sb.buf == NULL || sb.oom) {
        free(sb.buf);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM building GHA workflow YAML");
    }
    fci_status_t st = fci_write_file_atomic(out_path, sb.buf, sb.len, 0644U, err);
    free(sb.buf);
    return st;
}

/* ---- Native cache/CAS metrics (Prometheus 0.0.4 & OpenTelemetry OTLP JSON) ----
 * Both formats expose the same metric set derived from `fastci cache stats`:
 *   counts: calls, hits (local), remote_hits, misses, uncacheable, failed
 *   timing: miss_exec_ns, hit_time_ns, direct_exec_ns, estimated time_saved_ns
 *   storage (gauges from local CAS): entries, archive_bytes, meta_bytes, total_bytes
 *   uncacheable_reasons_total{reason="..."} (counter per reasons from stats.log)
 * All values are non-negative integers: Prometheus prints plain integers (no
 * locale-dependent decimal formatting); OTLP JSON uses proto3 int64 strings
 * ("asInt": "...") inside resourceMetrics/scopeMetrics with cumulative (2)
 * sums for counters and gauges for point-in-time values. No timestamps are
 * emitted so output is deterministic across runs. */

typedef struct {
    const char *name;
    const char *help;
    const char *unit;
    bool        gauge; /* false: monotonic counter -> OTLP sum, true: OTLP gauge */
    uint64_t    value;
} metrics_point_t;

static uint64_t metrics_sat_add(uint64_t a, uint64_t b) {
    return (a > UINT64_MAX - b) ? UINT64_MAX : (a + b);
}

static uint64_t metrics_sat_mul(uint64_t a, uint64_t b) {
    if (a == 0U || b == 0U) return 0U;
    return (a > UINT64_MAX / b) ? UINT64_MAX : (a * b);
}

uint64_t fci_report_estimated_time_saved_ns(const fci_ccache_summary_t *c) {
    if (c == NULL) return 0U;
    uint64_t hits = metrics_sat_add(c->hits, c->remote_hits);
    if (c->misses == 0U || hits == 0U) return 0U;
    uint64_t avg_miss_ns = c->miss_exec_ns / c->misses;
    uint64_t gross       = metrics_sat_mul(avg_miss_ns, hits);
    return (gross > c->hit_total_ns) ? (gross - c->hit_total_ns) : 0U;
}

static void metrics_set_point(metrics_point_t *pt, const char *name, const char *help,
                              const char *unit, bool gauge, uint64_t value) {
    pt->name  = name;
    pt->help  = help;
    pt->unit  = unit;
    pt->gauge = gauge;
    pt->value = value;
}

static size_t metrics_build_points(const fci_ccache_summary_t *c,
                                   const fci_cas_stats_t *k,
                                   metrics_point_t *pts) {
    size_t n = 0U;
    metrics_set_point(&pts[n++], "fastci_cache_calls_total",
        "Total compiler-cache wrapper invocations recorded in stats.log.",
        "1", false, c->calls);
    metrics_set_point(&pts[n++], "fastci_cache_hits_total",
        "Local compiler-cache hits (excludes remote hits).",
        "1", false, c->hits);
    metrics_set_point(&pts[n++], "fastci_cache_remote_hits_total",
        "Compiler-cache hits served from the remote cache.",
        "1", false, c->remote_hits);
    metrics_set_point(&pts[n++], "fastci_cache_misses_total",
        "Compiler-cache misses that executed the compiler.",
        "1", false, c->misses);
    metrics_set_point(&pts[n++], "fastci_cache_uncacheable_total",
        "Compiler-cache calls that were bypassed as uncacheable.",
        "1", false, c->uncacheable);
    metrics_set_point(&pts[n++], "fastci_cache_failed_total",
        "Compiler-cache calls where the wrapped tool exited non-zero.",
        "1", false, c->failed);
    metrics_set_point(&pts[n++], "fastci_cache_miss_exec_ns_total",
        "Compiler execution time on cache misses, in nanoseconds.",
        "ns", false, c->miss_exec_ns);
    metrics_set_point(&pts[n++], "fastci_cache_hit_time_ns_total",
        "Wall time spent serving cache hits (including restore), in nanoseconds.",
        "ns", false, c->hit_total_ns);
    metrics_set_point(&pts[n++], "fastci_cache_direct_exec_ns_total",
        "Compiler execution time on uncacheable calls, in nanoseconds.",
        "ns", false, c->direct_exec_ns);
    metrics_set_point(&pts[n++], "fastci_cache_time_saved_ns_total",
        "Estimated time saved by cache hits in nanoseconds "
        "(hits x average miss compile time minus hit time).",
        "ns", true, fci_report_estimated_time_saved_ns(c));
    metrics_set_point(&pts[n++], "fastci_cache_cas_entries",
        "Number of entries in the local CAS (actions and blobs).",
        "1", true, k->entry_count);
    metrics_set_point(&pts[n++], "fastci_cache_cas_archive_bytes",
        "Total archive/blob bytes stored in the local CAS.",
        "By", true, k->total_archive_bytes);
    metrics_set_point(&pts[n++], "fastci_cache_cas_meta_bytes",
        "Total metadata bytes stored in the local CAS.",
        "By", true, k->total_meta_bytes);
    metrics_set_point(&pts[n++], "fastci_cache_cas_total_bytes",
        "Total archive/blob plus metadata bytes stored in the local CAS.",
        "By", true, metrics_sat_add(k->total_archive_bytes, k->total_meta_bytes));
    return n;
}

/* Prometheus label escaping: backslash, double-quote and line feed are
 * escaped; other C0/DEL control bytes are replaced by spaces so a value can
 * never break the line-oriented text format. */
static bool sb_append_prom_label_value(strbuf_t *sb, const char *s) {
    if (s == NULL) return true;
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
        if (*p == '\\') {
            if (!sb_append(sb, "\\\\", 2U)) return false;
        } else if (*p == '"') {
            if (!sb_append(sb, "\\\"", 2U)) return false;
        } else if (*p == '\n') {
            if (!sb_append(sb, "\\n", 2U)) return false;
        } else if (*p < 0x20U || *p == 0x7FU) {
            if (!sb_append(sb, " ", 1U)) return false;
        } else {
            char c = (char)*p;
            if (!sb_append(sb, &c, 1U)) return false;
        }
    }
    return true;
}

static void prometheus_write_sample(strbuf_t *sb, const char *name,
                                    const char *cache_dir, uint64_t value) {
    (void)sb_appendf(sb, "%s{cache_dir=\"", name);
    (void)sb_append_prom_label_value(sb, cache_dir);
    (void)sb_appendf(sb, "\"} %llu\n", (unsigned long long)value);
}

static fci_status_t metrics_render_prometheus(const fci_ccache_summary_t *c,
                                              const fci_cas_stats_t *k,
                                              const char *cache_dir,
                                              char **out, size_t *out_len,
                                              fci_err_t *err) {
    metrics_point_t pts[16];
    size_t          n = metrics_build_points(c, k, pts);
    strbuf_t        sb;
    memset(&sb, 0, sizeof(sb));

    for (size_t i = 0U; i < n; ++i) {
        (void)sb_appendf(&sb, "# HELP %s %s\n# TYPE %s %s\n",
                         pts[i].name, pts[i].help, pts[i].name,
                         pts[i].gauge ? "gauge" : "counter");
        prometheus_write_sample(&sb, pts[i].name, cache_dir, pts[i].value);
    }
    (void)sb_appendf(&sb,
        "# HELP fastci_cache_uncacheable_reasons_total Uncacheable compiler-cache calls grouped by reason.\n"
        "# TYPE fastci_cache_uncacheable_reasons_total counter\n");
    size_t max_reasons = sizeof(c->top_reasons) / sizeof(c->top_reasons[0]);
    for (size_t i = 0U; i < c->top_reason_count && i < max_reasons; ++i) {
        (void)sb_appendf(&sb, "fastci_cache_uncacheable_reasons_total{cache_dir=\"");
        (void)sb_append_prom_label_value(&sb, cache_dir);
        (void)sb_appendf(&sb, "\",reason=\"");
        (void)sb_append_prom_label_value(&sb, c->top_reasons[i]);
        (void)sb_appendf(&sb, "\"} %llu\n",
                         (unsigned long long)c->top_reason_counts[i]);
    }

    if (sb.buf == NULL || sb.oom) {
        free(sb.buf);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM building Prometheus metrics");
    }
    *out     = sb.buf;
    *out_len = sb.len;
    return FCI_OK;
}

static JsonValue *metrics_otel_string_attr(JsonArena *ja, const char *key, const char *value) {
    JsonValue *attr = json_make_object(ja);
    (void)json_obj_setz(attr, ja, "key", json_make_stringz(ja, key));
    JsonValue *val = json_make_object(ja);
    (void)json_obj_setz(val, ja, "stringValue",
                        json_make_stringz(ja, value != NULL ? value : ""));
    (void)json_obj_setz(attr, ja, "value", val);
    return attr;
}

static JsonValue *metrics_otel_datapoint(JsonArena *ja, uint64_t value, const char *reason) {
    JsonValue *dp = json_make_object(ja);
    if (reason != NULL) {
        JsonValue *attrs = json_make_array(ja);
        (void)json_arr_push(attrs, ja, metrics_otel_string_attr(ja, "reason", reason));
        (void)json_obj_setz(dp, ja, "attributes", attrs);
    }
    char num[32];
    int  n = snprintf(num, sizeof(num), "%llu", (unsigned long long)value);
    if (n < 0 || (size_t)n >= sizeof(num)) n = 0;
    (void)json_obj_setz(dp, ja, "asInt",
                        json_make_string(ja, num, (uint32_t)n));
    return dp;
}

static JsonValue *metrics_otel_metric(JsonArena *ja, const metrics_point_t *pt) {
    JsonValue *m = json_make_object(ja);
    (void)json_obj_setz(m, ja, "name", json_make_stringz(ja, pt->name));
    (void)json_obj_setz(m, ja, "description", json_make_stringz(ja, pt->help));
    (void)json_obj_setz(m, ja, "unit", json_make_stringz(ja, pt->unit));

    JsonValue *dps = json_make_array(ja);
    (void)json_arr_push(dps, ja, metrics_otel_datapoint(ja, pt->value, NULL));
    if (pt->gauge) {
        JsonValue *g = json_make_object(ja);
        (void)json_obj_setz(g, ja, "dataPoints", dps);
        (void)json_obj_setz(m, ja, "gauge", g);
    } else {
        JsonValue *s = json_make_object(ja);
        (void)json_obj_setz(s, ja, "dataPoints", dps);
        (void)json_obj_setz(s, ja, "aggregationTemporality", json_make_int(ja, 2));
        (void)json_obj_setz(s, ja, "isMonotonic", json_make_bool(ja, true));
        (void)json_obj_setz(m, ja, "sum", s);
    }
    return m;
}

static fci_status_t metrics_render_otel_json(const fci_ccache_summary_t *c,
                                             const fci_cas_stats_t *k,
                                             const char *cache_dir,
                                             char **out, size_t *out_len,
                                             fci_err_t *err) {
    JsonArena *ja = json_arena_create(NULL, 64U * 1024U);
    if (ja == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM creating sJson arena for metrics");
    }
    metrics_point_t pts[16];
    size_t          n = metrics_build_points(c, k, pts);

    JsonValue *metrics = json_make_array(ja);
    for (size_t i = 0U; i < n; ++i) {
        (void)json_arr_push(metrics, ja, metrics_otel_metric(ja, &pts[i]));
    }

    /* Per-reason uncacheable counter; dataPoints is empty when none exist. */
    JsonValue *reason_m = json_make_object(ja);
    (void)json_obj_setz(reason_m, ja, "name",
                        json_make_stringz(ja, "fastci_cache_uncacheable_reasons_total"));
    (void)json_obj_setz(reason_m, ja, "description",
                        json_make_stringz(ja, "Uncacheable compiler-cache calls grouped by reason."));
    (void)json_obj_setz(reason_m, ja, "unit", json_make_stringz(ja, "1"));
    JsonValue *reason_dps   = json_make_array(ja);
    size_t     max_reasons  = sizeof(c->top_reasons) / sizeof(c->top_reasons[0]);
    for (size_t i = 0U; i < c->top_reason_count && i < max_reasons; ++i) {
        (void)json_arr_push(reason_dps, ja,
                            metrics_otel_datapoint(ja, c->top_reason_counts[i],
                                                   c->top_reasons[i]));
    }
    JsonValue *reason_sum = json_make_object(ja);
    (void)json_obj_setz(reason_sum, ja, "dataPoints", reason_dps);
    (void)json_obj_setz(reason_sum, ja, "aggregationTemporality", json_make_int(ja, 2));
    (void)json_obj_setz(reason_sum, ja, "isMonotonic", json_make_bool(ja, true));
    (void)json_obj_setz(reason_m, ja, "sum", reason_sum);
    (void)json_arr_push(metrics, ja, reason_m);

    JsonValue *attrs = json_make_array(ja);
    (void)json_arr_push(attrs, ja, metrics_otel_string_attr(ja, "service.name", "fastci"));
    (void)json_arr_push(attrs, ja, metrics_otel_string_attr(ja, "service.version", FCI_VERSION_STR));
    (void)json_arr_push(attrs, ja, metrics_otel_string_attr(ja, "fastci.cache_dir", cache_dir));
    JsonValue *resource = json_make_object(ja);
    (void)json_obj_setz(resource, ja, "attributes", attrs);

    JsonValue *scope = json_make_object(ja);
    (void)json_obj_setz(scope, ja, "name", json_make_stringz(ja, "fastci"));
    (void)json_obj_setz(scope, ja, "version", json_make_stringz(ja, FCI_VERSION_STR));
    JsonValue *scope_metrics = json_make_object(ja);
    (void)json_obj_setz(scope_metrics, ja, "scope", scope);
    (void)json_obj_setz(scope_metrics, ja, "metrics", metrics);
    JsonValue *scope_arr = json_make_array(ja);
    (void)json_arr_push(scope_arr, ja, scope_metrics);

    JsonValue *rm = json_make_object(ja);
    (void)json_obj_setz(rm, ja, "resource", resource);
    (void)json_obj_setz(rm, ja, "scopeMetrics", scope_arr);
    JsonValue *rm_arr = json_make_array(ja);
    (void)json_arr_push(rm_arr, ja, rm);

    JsonValue *root = json_make_object(ja);
    (void)json_obj_setz(root, ja, "resourceMetrics", rm_arr);

    JsonWriteOpts wopts;
    memset(&wopts, 0, sizeof(wopts));
    wopts.pretty      = true;
    wopts.indent      = 2U;
    wopts.trailing_nl = true;

    char  *text = NULL;
    size_t text_len = 0U;
    JsonError je = json_write_arena(root, ja, &text, &text_len, &wopts);
    if (je != JSON_OK || text == NULL) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_IO, "sJson write failed for metrics");
    }
    char *copy = (char *)malloc(text_len + 1U);
    if (copy == NULL) {
        json_arena_destroy(ja);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM copying OTLP metrics JSON");
    }
    memcpy(copy, text, text_len);
    copy[text_len] = '\0';
    json_arena_destroy(ja);

    *out     = copy;
    *out_len = text_len;
    return FCI_OK;
}

fci_status_t fci_metrics_format_from_name(const char *name, fci_metrics_format_t *out) {
    if (name == NULL || out == NULL) return FCI_ERR_INVAL;
    if (strcmp(name, "prometheus") == 0) {
        *out = FCI_METRICS_PROMETHEUS;
        return FCI_OK;
    }
    if (strcmp(name, "otel-json") == 0) {
        *out = FCI_METRICS_OTEL_JSON;
        return FCI_OK;
    }
    return FCI_ERR_INVAL;
}

fci_status_t fci_metrics_render(const fci_ccache_summary_t *cache_in,
                                const fci_cas_stats_t *cas_in,
                                const char *cache_dir,
                                fci_metrics_format_t format,
                                char **out, size_t *out_len,
                                fci_err_t *err) {
    if (out == NULL || out_len == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid metrics_render arguments");
    }
    *out     = NULL;
    *out_len = 0U;

    fci_ccache_summary_t zero_cache;
    const fci_ccache_summary_t *cache = cache_in;
    if (cache == NULL) {
        memset(&zero_cache, 0, sizeof(zero_cache));
        cache = &zero_cache;
    }
    fci_cas_stats_t zero_cas;
    const fci_cas_stats_t *cas = cas_in;
    if (cas == NULL) {
        memset(&zero_cas, 0, sizeof(zero_cas));
        cas = &zero_cas;
    }
    const char *cdir = cache_dir != NULL ? cache_dir : "";

    if (format == FCI_METRICS_PROMETHEUS) {
        return metrics_render_prometheus(cache, cas, cdir, out, out_len, err);
    }
    if (format == FCI_METRICS_OTEL_JSON) {
        return metrics_render_otel_json(cache, cas, cdir, out, out_len, err);
    }
    return fci_err_set(err, FCI_ERR_INVAL, "unsupported metrics format");
}

fci_status_t fci_metrics_collect(const char *cache_dir,
                                 fci_metrics_format_t format,
                                 char **out, size_t *out_len,
                                 fci_err_t *err) {
    const char *cdir = (cache_dir != NULL && cache_dir[0] != '\0')
                       ? cache_dir
                       : fci_ccache_default_cache_dir();

    fci_ccache_summary_t cache;
    fci_status_t st = fci_ccache_summary(cdir, &cache, err);
    if (st != FCI_OK) return st;

    fci_cas_stats_t cas;
    memset(&cas, 0, sizeof(cas));
    if (fci_is_dir(cdir)) {
        fci_cas_t cas_ctx;
        memset(&cas_ctx, 0, sizeof(cas_ctx));
        size_t clen = strlen(cdir);
        if (clen >= sizeof(cas_ctx.root_dir)) {
            return fci_err_set(err, FCI_ERR_LIMIT, "cache path too long");
        }
        memcpy(cas_ctx.root_dir, cdir, clen + 1U);
        /* fci_cas_stats only reads root_dir; skip fci_cas_open so collecting
         * metrics never creates cache subdirectories in an empty directory. */
        st = fci_cas_stats(&cas_ctx, &cas, err);
        if (st != FCI_OK) return st;
    }
    return fci_metrics_render(&cache, &cas, cdir, format, out, out_len, err);
}

/* ---- Rich local cache report (issue #220) ----
 * Deterministic, read-only snapshot of:
 *  - stats.log compiler cache breakdown (overall + per tool + shared time saved)
 *  - heaviest entries: local CAS action archives (object + metadata), CAS blobs
 *    and ccache dependency manifests (manifests/<xx>/<key>.man)
 *  - near-hits: valid FCDM v3 manifests whose recorded input files mostly still
 *    match the current workspace (>= 50% unchanged by default, at least one
 *    changed/missing input and at least one unchanged input).
 * Directory walks use fci_walk_files() which sorts paths, skips symlinks,
 * bounds depth to 64 and never follows links out of the cache. Missing/corrupt
 * files are tolerated; unreadable/corrupt manifests are counted and skipped. */

enum {
    REPORT_MAX_SCAN_FILES        = 50000,
    REPORT_MAX_MANIFESTS         = 4096,
    REPORT_MANIFEST_MAX_BYTES    = 4 * 1024 * 1024,
    REPORT_MANIFEST_HEADER_BYTES = 88,
    REPORT_MANIFEST_DIR_FIXED    = 24,
    REPORT_MANIFEST_FILE_FIXED   = 96,
    REPORT_MANIFEST_MAX_DIRS     = 1024,
    REPORT_MANIFEST_MAX_FILES    = 4096,
    REPORT_NEAR_MAX_FILE_BYTES   = 16 * 1024 * 1024,
    REPORT_DIGEST_CACHE_MAX      = 2048,
    REPORT_MAX_HASH_BYTES        = 256 * 1024 * 1024
};

static bool report_sb_lit(strbuf_t *sb, const char *s) {
    return sb_append(sb, s, strlen(s));
}

static char *report_dup(const char *s) {
    if (s == NULL) s = "";
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1U);
    if (p != NULL) {
        memcpy(p, s, n + 1U);
    }
    return p;
}

static const char *report_basename(const char *rel) {
    const char *b = rel;
    for (const char *p = rel; p != NULL && *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            b = p + 1;
        }
    }
    return b;
}

static bool report_has_suffix(const char *s, const char *suffix) {
    if (s == NULL || suffix == NULL) return false;
    size_t n = strlen(s);
    size_t m = strlen(suffix);
    return n >= m && memcmp(s + n - m, suffix, m) == 0;
}

static bool report_is_stale_name(const char *base) {
    if (base == NULL) return true;
    if (strstr(base, ".tmp.") != NULL || strstr(base, ".cp.") != NULL) {
        return true;
    }
    size_t n = strlen(base);
    return n >= 5U && strcmp(base + n - 5U, ".part") == 0;
}

/* Copy base without the given extension into key (NUL-terminated). */
static bool report_stem_copy(const char *base, const char *ext, char *key, size_t cap) {
    size_t bl = strlen(base);
    size_t el = strlen(ext);
    if (bl <= el || bl - el >= cap) return false;
    size_t kl = bl - el;
    memcpy(key, base, kl);
    key[kl] = '\0';
    return true;
}

static int report_entry_cmp(uint64_t asize, const char *akey, const char *atype,
                            uint64_t bsize, const char *bkey, const char *btype) {
    if (asize != bsize) return (asize > bsize) ? -1 : 1;
    int kc = strcmp(akey, bkey);
    if (kc != 0) return kc;
    return strcmp(atype, btype);
}

static bool report_entries_add(fci_report_snapshot_t *out, size_t top_n, size_t *cap,
                               const char *type, const char *key,
                               uint64_t size_bytes, uint64_t meta_bytes) {
    size_t pos = 0U;
    while (pos < out->entry_count &&
           report_entry_cmp(size_bytes, key, type,
                            out->entries[pos].size_bytes,
                            out->entries[pos].key,
                            out->entries[pos].type) > 0) {
        ++pos;
    }
    if (out->entry_count == top_n && pos >= top_n) {
        return true; /* does not make the top-N cut */
    }
    if (out->entry_count < top_n && out->entry_count == *cap) {
        size_t ncap = (*cap == 0U) ? 16U : (*cap * 2U);
        if (ncap > top_n) ncap = top_n;
        if (ncap <= *cap) ncap = out->entry_count + 1U;
        fci_report_entry_t *ne = (fci_report_entry_t *)realloc(
            out->entries, ncap * sizeof(fci_report_entry_t));
        if (ne == NULL) return false;
        out->entries = ne;
        *cap = ncap;
    }
    char *tcopy = report_dup(type);
    char *kcopy = report_dup(key);
    if (tcopy == NULL || kcopy == NULL) {
        free(tcopy);
        free(kcopy);
        return false;
    }
    fci_report_entry_t rec;
    memset(&rec, 0, sizeof(rec));
    rec.type       = tcopy;
    rec.key        = kcopy;
    rec.size_bytes = size_bytes;
    rec.meta_bytes = meta_bytes;

    if (out->entry_count == top_n) {
        free(out->entries[top_n - 1U].type);
        free(out->entries[top_n - 1U].key);
        for (size_t i = top_n - 1U; i > pos; --i) {
            out->entries[i] = out->entries[i - 1U];
        }
        out->entries[pos] = rec;
    } else {
        for (size_t i = out->entry_count; i > pos; --i) {
            out->entries[i] = out->entries[i - 1U];
        }
        out->entries[pos] = rec;
        out->entry_count++;
    }
    return true;
}

static int report_near_cmp(uint32_t auch, uint32_t atot, const char *akey,
                           uint32_t buch, uint32_t btot, const char *bkey) {
    uint64_t lhs = (uint64_t)auch * (uint64_t)btot;
    uint64_t rhs = (uint64_t)buch * (uint64_t)atot;
    if (lhs != rhs) return (lhs > rhs) ? -1 : 1;
    return strcmp(akey, bkey);
}

static bool report_near_add(fci_report_snapshot_t *out, size_t top_n, size_t *cap,
                            const fci_report_near_hit_t *rec) {
    size_t pos = 0U;
    while (pos < out->near_hit_count &&
           report_near_cmp(rec->inputs_unchanged, rec->inputs_total, rec->key,
                           out->near_hits[pos].inputs_unchanged,
                           out->near_hits[pos].inputs_total,
                           out->near_hits[pos].key) > 0) {
        ++pos;
    }
    if (out->near_hit_count == top_n && pos >= top_n) {
        return true;
    }
    if (out->near_hit_count < top_n && out->near_hit_count == *cap) {
        size_t ncap = (*cap == 0U) ? 8U : (*cap * 2U);
        if (ncap > top_n) ncap = top_n;
        if (ncap <= *cap) ncap = out->near_hit_count + 1U;
        fci_report_near_hit_t *nh = (fci_report_near_hit_t *)realloc(
            out->near_hits, ncap * sizeof(fci_report_near_hit_t));
        if (nh == NULL) return false;
        out->near_hits = nh;
        *cap = ncap;
    }
    fci_report_near_hit_t copy = *rec;
    copy.key          = report_dup(rec->key);
    copy.changed_path = report_dup(rec->changed_path);
    if (copy.key == NULL || copy.changed_path == NULL) {
        free(copy.key);
        free(copy.changed_path);
        return false;
    }
    if (out->near_hit_count == top_n) {
        free(out->near_hits[top_n - 1U].key);
        free(out->near_hits[top_n - 1U].changed_path);
        for (size_t i = top_n - 1U; i > pos; --i) {
            out->near_hits[i] = out->near_hits[i - 1U];
        }
        out->near_hits[pos] = copy;
    } else {
        for (size_t i = out->near_hit_count; i > pos; --i) {
            out->near_hits[i] = out->near_hits[i - 1U];
        }
        out->near_hits[pos] = copy;
        out->near_hit_count++;
    }
    return true;
}

static bool report_stat_regular(const char *path, uint64_t *size_out) {
    fci_stat_t st;
    memset(&st, 0, sizeof(st));
    if (fci_stat(path, &st) != FCI_OK || !st.exists || st.is_dir || st.is_symlink) {
        return false;
    }
    if (size_out != NULL) *size_out = st.size;
    return true;
}

static void report_walk_list_free(fci_str_list_t *list) {
    if (list == NULL) return;
    fci_str_list_free(list);
    memset(list, 0, sizeof(*list));
}

static fci_status_t report_walk_dir(const char *root, fci_str_list_t *list,
                                    fci_err_t *err) {
    memset(list, 0, sizeof(*list));
    if (!fci_is_dir(root)) return FCI_OK;
    fci_err_t werr;
    fci_err_clear(&werr);
    fci_status_t st = fci_walk_files(root, false, list, &werr);
    if (st == FCI_OK) return FCI_OK;
    report_walk_list_free(list);
    if (st == FCI_ERR_NOMEM) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM walking cache directory");
    }
    return FCI_OK; /* tolerate unreadable/vanished/corrupt cache trees */
}

static fci_status_t report_scan_entries(fci_report_snapshot_t *out, const char *cache_dir,
                                        size_t top_n, size_t *entries_cap,
                                        fci_err_t *err) {
    char blobs_root[FCI_MAX_PATH], meta_root[FCI_MAX_PATH];
    char objects_root[FCI_MAX_PATH], man_root[FCI_MAX_PATH];
    if (fci_path_join(blobs_root, sizeof(blobs_root), cache_dir, "blobs") != FCI_OK ||
        fci_path_join(meta_root, sizeof(meta_root), cache_dir, "meta") != FCI_OK ||
        fci_path_join(objects_root, sizeof(objects_root), cache_dir, "objects") != FCI_OK ||
        fci_path_join(man_root, sizeof(man_root), cache_dir, "manifests") != FCI_OK) {
        return fci_err_set(err, FCI_ERR_LIMIT, "cache path too long");
    }

    fci_str_list_t list;
    char keybuf[FCI_MAX_PATH];
    char full[FCI_MAX_PATH];

    /* 1. CAS blobs: blobs/<xx>/<key>.blob */
    fci_status_t st = report_walk_dir(blobs_root, &list, err);
    if (st != FCI_OK) return st;
    size_t limit = list.count;
    if (limit > (size_t)REPORT_MAX_SCAN_FILES) {
        limit = (size_t)REPORT_MAX_SCAN_FILES;
        out->entries_truncated = true;
    }
    for (size_t i = 0U; i < limit; ++i) {
        const char *rel = list.paths[i];
        const char *base = report_basename(rel);
        if (report_is_stale_name(base) || !report_has_suffix(base, ".blob")) continue;
        if (!report_stem_copy(base, ".blob", keybuf, sizeof(keybuf))) continue;
        if (fci_path_join(full, sizeof(full), blobs_root, rel) != FCI_OK) continue;
        uint64_t sz = 0U;
        if (!report_stat_regular(full, &sz)) continue;
        out->entries_total++;
        out->blob_entries++;
        out->bytes_total = metrics_sat_add(out->bytes_total, sz);
        if (!report_entries_add(out, top_n, entries_cap, "blob", keybuf, sz, 0U)) {
            report_walk_list_free(&list);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM recording cache report entries");
        }
    }
    report_walk_list_free(&list);

    /* 2. CAS action archives: meta/<xx>/<key>.json + objects/<xx>/<key>.slz */
    st = report_walk_dir(meta_root, &list, err);
    if (st != FCI_OK) return st;
    limit = list.count;
    if (limit > (size_t)REPORT_MAX_SCAN_FILES) {
        limit = (size_t)REPORT_MAX_SCAN_FILES;
        out->entries_truncated = true;
    }
    for (size_t i = 0U; i < limit; ++i) {
        const char *rel = list.paths[i];
        const char *base = report_basename(rel);
        if (report_is_stale_name(base) || !report_has_suffix(base, ".json")) continue;
        if (!report_stem_copy(base, ".json", keybuf, sizeof(keybuf))) continue;
        if (fci_path_join(full, sizeof(full), meta_root, rel) != FCI_OK) continue;
        uint64_t meta_sz = 0U;
        if (!report_stat_regular(full, &meta_sz)) continue;

        uint64_t obj_sz = 0U;
        size_t rlen = strlen(rel);
        if (rlen > 5U && rlen < FCI_MAX_PATH) {
            char obj_rel[FCI_MAX_PATH];
            memcpy(obj_rel, rel, rlen + 1U);
            memcpy(obj_rel + rlen - 5U, ".slz", 4U);
            obj_rel[rlen - 1U] = '\0';
            char obj_full[FCI_MAX_PATH];
            if (fci_path_join(obj_full, sizeof(obj_full), objects_root, obj_rel) == FCI_OK) {
                (void)report_stat_regular(obj_full, &obj_sz);
            }
        }
        uint64_t total = metrics_sat_add(meta_sz, obj_sz);
        out->entries_total++;
        out->archive_entries++;
        out->bytes_total = metrics_sat_add(out->bytes_total, total);
        if (!report_entries_add(out, top_n, entries_cap, "archive", keybuf,
                                total, meta_sz)) {
            report_walk_list_free(&list);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM recording cache report entries");
        }
    }
    report_walk_list_free(&list);

    /* 3. ccache dependency manifests: manifests/<xx>/<key>.man */
    st = report_walk_dir(man_root, &list, err);
    if (st != FCI_OK) return st;
    limit = list.count;
    if (limit > (size_t)REPORT_MAX_SCAN_FILES) {
        limit = (size_t)REPORT_MAX_SCAN_FILES;
        out->entries_truncated = true;
    }
    for (size_t i = 0U; i < limit; ++i) {
        const char *rel = list.paths[i];
        const char *base = report_basename(rel);
        if (report_is_stale_name(base) || !report_has_suffix(base, ".man")) continue;
        if (!report_stem_copy(base, ".man", keybuf, sizeof(keybuf))) continue;
        if (fci_path_join(full, sizeof(full), man_root, rel) != FCI_OK) continue;
        uint64_t sz = 0U;
        if (!report_stat_regular(full, &sz)) continue;
        out->entries_total++;
        out->manifest_entries++;
        out->bytes_total = metrics_sat_add(out->bytes_total, sz);
        if (!report_entries_add(out, top_n, entries_cap, "manifest", keybuf, sz, 0U)) {
            report_walk_list_free(&list);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM recording cache report entries");
        }
    }
    report_walk_list_free(&list);
    return FCI_OK;
}

typedef struct {
    uint32_t file_count;
    char   **paths;
    uint8_t *digests;
} report_manifest_t;

static void report_manifest_free(report_manifest_t *m) {
    if (m == NULL) return;
    if (m->paths != NULL) {
        for (uint32_t i = 0U; i < m->file_count; ++i) {
            free(m->paths[i]);
        }
        free(m->paths);
    }
    free(m->digests);
    memset(m, 0, sizeof(*m));
}

static bool report_manifest_parse(const uint8_t *data, size_t len,
                                  report_manifest_t *out, bool *oom) {
    *oom = false;
    memset(out, 0, sizeof(*out));
    if (data == NULL || len < (size_t)REPORT_MANIFEST_HEADER_BYTES) return false;
    uint32_t magic      = fci_load_le32(data + 0U);
    uint32_t version    = fci_load_le32(data + 4U);
    uint32_t dir_count  = fci_load_le32(data + 8U);
    uint32_t file_count = fci_load_le32(data + 12U);
    uint32_t exp_crc    = fci_load_le32(data + 48U);
    if (magic != 0x4D444346U || version != 3U ||
        dir_count > (uint32_t)REPORT_MANIFEST_MAX_DIRS ||
        file_count == 0U || file_count > (uint32_t)REPORT_MANIFEST_MAX_FILES) {
        return false;
    }
    static const uint8_t zero_crc[4] = {0U, 0U, 0U, 0U};
    uint32_t crc = fci_crc32c(data, 48U);
    crc = fci_crc32c_update(crc, zero_crc, sizeof(zero_crc));
    crc = fci_crc32c_update(crc, data + 52U, len - 52U);
    if (crc != exp_crc) return false;

    size_t off = (size_t)REPORT_MANIFEST_HEADER_BYTES;
    char pbuf[FCI_MAX_PATH];
    for (uint32_t i = 0U; i < dir_count; ++i) {
        if (off + (size_t)REPORT_MANIFEST_DIR_FIXED > len) return false;
        uint32_t plen = fci_load_le32(data + off);
        off += (size_t)REPORT_MANIFEST_DIR_FIXED;
        if (plen == 0U || plen >= (uint32_t)FCI_MAX_PATH ||
            off + (size_t)plen > len ||
            memchr(data + off, '\0', (size_t)plen) != NULL) {
            return false;
        }
        memcpy(pbuf, data + off, (size_t)plen);
        pbuf[plen] = '\0';
        off += (size_t)plen;
        if (fci_path_has_parent_ref(pbuf)) return false;
    }

    out->paths = (char **)calloc((size_t)file_count, sizeof(char *));
    out->digests = (uint8_t *)calloc((size_t)file_count * 32U, 1U);
    if (out->paths == NULL || out->digests == NULL) {
        report_manifest_free(out);
        *oom = true;
        return false;
    }
    for (uint32_t i = 0U; i < file_count; ++i) {
        if (off + (size_t)REPORT_MANIFEST_FILE_FIXED > len) {
            report_manifest_free(out);
            return false;
        }
        uint32_t plen = fci_load_le32(data + off);
        const uint8_t *dig = data + off + 64U;
        off += (size_t)REPORT_MANIFEST_FILE_FIXED;
        if (plen == 0U || plen >= (uint32_t)FCI_MAX_PATH ||
            off + (size_t)plen > len ||
            memchr(data + off, '\0', (size_t)plen) != NULL) {
            report_manifest_free(out);
            return false;
        }
        memcpy(pbuf, data + off, (size_t)plen);
        pbuf[plen] = '\0';
        if (fci_path_has_parent_ref(pbuf)) {
            report_manifest_free(out);
            return false;
        }
        char *path = (char *)malloc((size_t)plen + 1U);
        if (path == NULL) {
            report_manifest_free(out);
            *oom = true;
            return false;
        }
        memcpy(path, pbuf, (size_t)plen + 1U);
        out->paths[i] = path;
        out->file_count = i + 1U;
        memcpy(out->digests + (size_t)i * 32U, dig, 32U);
        off += (size_t)plen;
    }
    if (off != len) {
        report_manifest_free(out);
        return false;
    }
    return true;
}

typedef struct {
    char    *path;
    uint64_t size;
    int64_t  mtime_ns;
    uint8_t  digest[32];
} report_digest_entry_t;

typedef struct {
    report_digest_entry_t *entries;
    size_t                 count;
    size_t                 cap;
    uint64_t               hashed_bytes;
    bool                   truncated;
} report_digest_cache_t;

static void report_digest_cache_free(report_digest_cache_t *c) {
    if (c == NULL) return;
    for (size_t i = 0U; i < c->count; ++i) {
        free(c->entries[i].path);
    }
    free(c->entries);
    memset(c, 0, sizeof(*c));
}

static report_digest_entry_t *report_digest_cache_find(report_digest_cache_t *c,
                                                       const char *path,
                                                       const fci_stat_t *st) {
    for (size_t i = 0U; i < c->count; ++i) {
        report_digest_entry_t *e = &c->entries[i];
        if (e->size == st->size && e->mtime_ns == st->mtime_ns &&
            strcmp(e->path, path) == 0) {
            return e;
        }
    }
    return NULL;
}

static void report_digest_cache_store(report_digest_cache_t *c, const char *path,
                                      const fci_stat_t *st, const uint8_t digest[32]) {
    if (c->count >= (size_t)REPORT_DIGEST_CACHE_MAX) return;
    if (c->count == c->cap) {
        size_t ncap = (c->cap == 0U) ? 64U : (c->cap * 2U);
        if (ncap > (size_t)REPORT_DIGEST_CACHE_MAX) {
            ncap = (size_t)REPORT_DIGEST_CACHE_MAX;
        }
        report_digest_entry_t *ne = (report_digest_entry_t *)realloc(
            c->entries, ncap * sizeof(report_digest_entry_t));
        if (ne == NULL) return;
        c->entries = ne;
        c->cap = ncap;
    }
    char *pcopy = report_dup(path);
    if (pcopy == NULL) return;
    report_digest_entry_t *e = &c->entries[c->count++];
    e->path = pcopy;
    e->size = st->size;
    e->mtime_ns = st->mtime_ns;
    memcpy(e->digest, digest, 32U);
}

static bool report_current_digest(const char *path, const fci_stat_t *st,
                                  report_digest_cache_t *cache, uint8_t out[32]) {
    report_digest_entry_t *cached = report_digest_cache_find(cache, path, st);
    if (cached != NULL) {
        memcpy(out, cached->digest, 32U);
        return true;
    }
    if (st->size > (uint64_t)REPORT_NEAR_MAX_FILE_BYTES) return false;
    if (cache->hashed_bytes >= (uint64_t)REPORT_MAX_HASH_BYTES ||
        st->size > (uint64_t)REPORT_MAX_HASH_BYTES - cache->hashed_bytes) {
        cache->truncated = true;
        return false;
    }
    uint8_t *data = NULL;
    size_t   len  = 0U;
    fci_err_t rerr;
    fci_err_clear(&rerr);
    if (fci_read_file(path, (size_t)REPORT_NEAR_MAX_FILE_BYTES + 1U,
                      &data, &len, &rerr) != FCI_OK || data == NULL) {
        free(data);
        return false;
    }
    if (len > (size_t)REPORT_NEAR_MAX_FILE_BYTES) {
        free(data);
        return false;
    }
    fci_digest_t dig;
    fci_blake3(data, len, &dig);
    free(data);
    memcpy(out, dig.bytes, 32U);
    cache->hashed_bytes = metrics_sat_add(cache->hashed_bytes, (uint64_t)len);
    report_digest_cache_store(cache, path, st, out);
    return true;
}

static void report_note_changed_path(char *first, size_t cap, const char *path) {
    if (first == NULL || cap == 0U || path == NULL) return;
    if (first[0] == '\0' || strcmp(path, first) < 0) {
        size_t n = strlen(path);
        if (n >= cap) n = cap - 1U;
        memcpy(first, path, n);
        first[n] = '\0';
    }
}

static fci_status_t report_scan_near_hits(fci_report_snapshot_t *out,
                                          const char *cache_dir, size_t top_n,
                                          unsigned threshold_pct,
                                          size_t *near_cap, fci_err_t *err) {
    char man_root[FCI_MAX_PATH];
    if (fci_path_join(man_root, sizeof(man_root), cache_dir, "manifests") != FCI_OK) {
        return fci_err_set(err, FCI_ERR_LIMIT, "cache path too long");
    }
    fci_str_list_t list;
    fci_status_t st = report_walk_dir(man_root, &list, err);
    if (st != FCI_OK) return st;

    size_t limit = list.count;
    if (limit > (size_t)REPORT_MAX_MANIFESTS) {
        limit = (size_t)REPORT_MAX_MANIFESTS;
        out->near_scan_truncated = true;
    }

    report_digest_cache_t dcache;
    memset(&dcache, 0, sizeof(dcache));
    char full[FCI_MAX_PATH];
    char keybuf[FCI_MAX_PATH];

    for (size_t i = 0U; i < limit; ++i) {
        if (dcache.hashed_bytes >= (uint64_t)REPORT_MAX_HASH_BYTES) {
            out->near_scan_truncated = true;
            break;
        }
        const char *rel = list.paths[i];
        const char *base = report_basename(rel);
        if (report_is_stale_name(base) || !report_has_suffix(base, ".man")) continue;
        if (!report_stem_copy(base, ".man", keybuf, sizeof(keybuf))) continue;
        if (fci_path_join(full, sizeof(full), man_root, rel) != FCI_OK) continue;

        uint8_t *data = NULL;
        size_t   len  = 0U;
        fci_err_t rerr;
        fci_err_clear(&rerr);
        if (fci_read_file(full, (size_t)REPORT_MANIFEST_MAX_BYTES,
                          &data, &len, &rerr) != FCI_OK || data == NULL) {
            free(data);
            out->manifests_invalid++;
            continue;
        }
        report_manifest_t man;
        bool oom = false;
        bool valid = report_manifest_parse(data, len, &man, &oom);
        free(data);
        if (oom) {
            report_walk_list_free(&list);
            report_digest_cache_free(&dcache);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM parsing cache manifest");
        }
        if (!valid) {
            out->manifests_invalid++;
            continue;
        }
        out->manifests_scanned++;

        uint32_t unchanged = 0U, changed = 0U, missing = 0U;
        char first_changed[FCI_MAX_PATH];
        first_changed[0] = '\0';
        bool aborted = false;
        for (uint32_t f = 0U; f < man.file_count; ++f) {
            const char *ipath = man.paths[f];
            fci_stat_t fst;
            memset(&fst, 0, sizeof(fst));
            uint8_t cur[32];
            bool avail = false;
            if (fci_stat(ipath, &fst) == FCI_OK && fst.exists && !fst.is_dir) {
                avail = report_current_digest(ipath, &fst, &dcache, cur);
                if (dcache.truncated) {
                    aborted = true;
                    break;
                }
            }
            if (!avail) {
                missing++;
                report_note_changed_path(first_changed, sizeof(first_changed), ipath);
            } else if (memcmp(cur, man.digests + (size_t)f * 32U, 32U) == 0) {
                unchanged++;
            } else {
                changed++;
                report_note_changed_path(first_changed, sizeof(first_changed), ipath);
            }
        }
        if (aborted) {
            report_manifest_free(&man);
            out->near_scan_truncated = true;
            break;
        }
        uint32_t total = man.file_count;
        bool has_diff = (changed + missing) > 0U;
        bool near = has_diff && unchanged > 0U &&
                    (uint64_t)unchanged * 100ULL >=
                        (uint64_t)total * (uint64_t)threshold_pct;
        if (near) {
            out->near_hits_total++;
            fci_report_near_hit_t rec;
            memset(&rec, 0, sizeof(rec));
            rec.key              = keybuf;
            rec.changed_path     = first_changed;
            rec.inputs_total     = total;
            rec.inputs_unchanged = unchanged;
            rec.inputs_changed   = changed;
            rec.inputs_missing   = missing;
            rec.similarity       = (double)unchanged / (double)total;
            if (!report_near_add(out, top_n, near_cap, &rec)) {
                report_manifest_free(&man);
                report_walk_list_free(&list);
                report_digest_cache_free(&dcache);
                return fci_err_set(err, FCI_ERR_NOMEM, "OOM recording near-hit");
            }
        }
        report_manifest_free(&man);
    }

    report_walk_list_free(&list);
    report_digest_cache_free(&dcache);
    return FCI_OK;
}

void fci_report_snapshot_free(fci_report_snapshot_t *snap) {
    if (snap == NULL) return;
    free(snap->cache_dir);
    if (snap->entries != NULL) {
        for (size_t i = 0U; i < snap->entry_count; ++i) {
            free(snap->entries[i].type);
            free(snap->entries[i].key);
        }
        free(snap->entries);
    }
    if (snap->near_hits != NULL) {
        for (size_t i = 0U; i < snap->near_hit_count; ++i) {
            free(snap->near_hits[i].key);
            free(snap->near_hits[i].changed_path);
        }
        free(snap->near_hits);
    }
    memset(snap, 0, sizeof(*snap));
}

fci_status_t fci_report_collect_with_threshold(const char *cache_dir, size_t top_n,
                                               unsigned near_min_similarity_pct,
                                               fci_report_snapshot_t *out,
                                               fci_err_t *err) {
    if (out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid report_collect arguments");
    }
    memset(out, 0, sizeof(*out));
    if (top_n == 0U || top_n > (size_t)FCI_REPORT_MAX_TOP ||
        near_min_similarity_pct > 100U) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid report_collect options");
    }
    const char *cdir = (cache_dir != NULL && cache_dir[0] != '\0')
                       ? cache_dir
                       : fci_ccache_default_cache_dir();
    if (cdir == NULL || strlen(cdir) >= (size_t)FCI_MAX_PATH) {
        return fci_err_set(err, FCI_ERR_LIMIT, "cache path too long");
    }
    out->top_n = top_n;
    out->near_threshold_pct = near_min_similarity_pct;
    out->cache_dir = report_dup(cdir);
    if (out->cache_dir == NULL) {
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM collecting cache report");
    }
    fci_status_t st = fci_ccache_summary(cdir, &out->stats, err);
    if (st != FCI_OK) {
        fci_report_snapshot_free(out);
        return st;
    }
    out->estimated_time_saved_ns = fci_report_estimated_time_saved_ns(&out->stats);
    out->total_exec_ns = metrics_sat_add(out->stats.miss_exec_ns,
                                         out->stats.direct_exec_ns);

    size_t entries_cap = 0U;
    st = report_scan_entries(out, cdir, top_n, &entries_cap, err);
    if (st != FCI_OK) {
        fci_report_snapshot_free(out);
        return st;
    }
    size_t near_cap = 0U;
    st = report_scan_near_hits(out, cdir, top_n, near_min_similarity_pct,
                               &near_cap, err);
    if (st != FCI_OK) {
        fci_report_snapshot_free(out);
        return st;
    }
    return FCI_OK;
}

fci_status_t fci_report_collect(const char *cache_dir, size_t top_n,
                                fci_report_snapshot_t *out, fci_err_t *err) {
    return fci_report_collect_with_threshold(cache_dir, top_n,
                                             FCI_REPORT_NEAR_DEFAULT_PCT,
                                             out, err);
}

static bool report_json_string(strbuf_t *sb, const char *s) {
    if (!sb_append(sb, "\"", 1U)) return false;
    if (s != NULL) {
        for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
            switch (*p) {
                case '\\': if (!sb_append(sb, "\\\\", 2U)) return false; break;
                case '"':  if (!sb_append(sb, "\\\"", 2U)) return false; break;
                case '\b': if (!sb_append(sb, "\\b", 2U)) return false; break;
                case '\f': if (!sb_append(sb, "\\f", 2U)) return false; break;
                case '\n': if (!sb_append(sb, "\\n", 2U)) return false; break;
                case '\r': if (!sb_append(sb, "\\r", 2U)) return false; break;
                case '\t': if (!sb_append(sb, "\\t", 2U)) return false; break;
                default:
                    if (*p < 0x20U) {
                        if (!sb_appendf(sb, "\\u%04x", (unsigned)*p)) return false;
                    } else {
                        char c = (char)*p;
                        if (!sb_append(sb, &c, 1U)) return false;
                    }
                    break;
            }
        }
    }
    return sb_append(sb, "\"", 1U);
}

fci_status_t fci_report_render_json(const fci_report_snapshot_t *snap,
                                    char **out, size_t *out_len, fci_err_t *err) {
    if (snap == NULL || out == NULL || out_len == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid report_render_json arguments");
    }
    *out = NULL;
    *out_len = 0U;
    strbuf_t sb;
    memset(&sb, 0, sizeof(sb));

    const fci_ccache_summary_t *s = &snap->stats;
    uint64_t hits = metrics_sat_add(s->hits, s->remote_hits);
    uint64_t cacheable = metrics_sat_add(hits, s->misses);
    double hit_rate = cacheable == 0U ? 0.0 : (double)hits / (double)cacheable;

    (void)report_sb_lit(&sb, "{\"cache_dir\":");
    (void)report_json_string(&sb, snap->cache_dir);
    (void)sb_appendf(&sb,
        ",\"stats\":{\"calls\":%llu,\"local_hits\":%llu,\"remote_hits\":%llu,"
        "\"misses\":%llu,\"uncacheable\":%llu,\"failed\":%llu,\"hit_rate\":%.4f,"
        "\"miss_exec_ns\":%llu,\"direct_exec_ns\":%llu,\"hit_time_ns\":%llu,"
        "\"total_exec_ns\":%llu,\"estimated_time_saved_ns\":%llu,"
        "\"uncacheable_reasons\":[",
        (unsigned long long)s->calls, (unsigned long long)s->hits,
        (unsigned long long)s->remote_hits, (unsigned long long)s->misses,
        (unsigned long long)s->uncacheable, (unsigned long long)s->failed,
        hit_rate,
        (unsigned long long)s->miss_exec_ns,
        (unsigned long long)s->direct_exec_ns,
        (unsigned long long)s->hit_total_ns,
        (unsigned long long)metrics_sat_add(s->miss_exec_ns, s->direct_exec_ns),
        (unsigned long long)fci_report_estimated_time_saved_ns(s));
    size_t max_reasons = sizeof(s->top_reasons) / sizeof(s->top_reasons[0]);
    for (size_t i = 0U; i < s->top_reason_count && i < max_reasons; ++i) {
        if (i > 0U) (void)report_sb_lit(&sb, ",");
        (void)report_sb_lit(&sb, "{\"reason\":");
        (void)report_json_string(&sb, s->top_reasons[i]);
        (void)sb_appendf(&sb, ",\"count\":%llu}",
                         (unsigned long long)s->top_reason_counts[i]);
    }
    (void)report_sb_lit(&sb, "],\"tools\":[");
    size_t max_tools = sizeof(s->tools) / sizeof(s->tools[0]);
    for (size_t i = 0U; i < s->tool_count && i < max_tools; ++i) {
        const fci_ccache_tool_stats_t *t = &s->tools[i];
        uint64_t th = metrics_sat_add(t->hits, t->remote_hits);
        uint64_t tc = metrics_sat_add(th, t->misses);
        double thr = tc == 0U ? 0.0 : (double)th / (double)tc;
        if (i > 0U) (void)report_sb_lit(&sb, ",");
        (void)report_sb_lit(&sb, "{\"tool\":");
        (void)report_json_string(&sb, t->tool);
        (void)sb_appendf(&sb,
            ",\"calls\":%llu,\"local_hits\":%llu,\"remote_hits\":%llu,"
            "\"misses\":%llu,\"uncacheable\":%llu,\"failed\":%llu,"
            "\"hit_rate\":%.4f}",
            (unsigned long long)t->calls, (unsigned long long)t->hits,
            (unsigned long long)t->remote_hits, (unsigned long long)t->misses,
            (unsigned long long)t->uncacheable, (unsigned long long)t->failed,
            thr);
    }
    (void)sb_appendf(&sb,
        "]},\"cache\":{\"entries_total\":%llu,\"bytes_total\":%llu,"
        "\"entries_truncated\":%s,\"archives\":%llu,\"blobs\":%llu,"
        "\"manifests\":%llu,\"top_entries\":[",
        (unsigned long long)snap->entries_total,
        (unsigned long long)snap->bytes_total,
        snap->entries_truncated ? "true" : "false",
        (unsigned long long)snap->archive_entries,
        (unsigned long long)snap->blob_entries,
        (unsigned long long)snap->manifest_entries);
    for (size_t i = 0U; i < snap->entry_count; ++i) {
        const fci_report_entry_t *e = &snap->entries[i];
        if (i > 0U) (void)report_sb_lit(&sb, ",");
        (void)report_sb_lit(&sb, "{\"type\":");
        (void)report_json_string(&sb, e->type);
        (void)report_sb_lit(&sb, ",\"key\":");
        (void)report_json_string(&sb, e->key);
        (void)sb_appendf(&sb, ",\"size_bytes\":%llu,\"meta_bytes\":%llu}",
                         (unsigned long long)e->size_bytes,
                         (unsigned long long)e->meta_bytes);
    }
    (void)sb_appendf(&sb,
        "]},\"near_hits\":{\"threshold_pct\":%u,\"manifests_scanned\":%llu,"
        "\"manifests_invalid\":%llu,\"truncated\":%s,\"total\":%llu,\"items\":[",
        snap->near_threshold_pct,
        (unsigned long long)snap->manifests_scanned,
        (unsigned long long)snap->manifests_invalid,
        snap->near_scan_truncated ? "true" : "false",
        (unsigned long long)snap->near_hits_total);
    for (size_t i = 0U; i < snap->near_hit_count; ++i) {
        const fci_report_near_hit_t *n = &snap->near_hits[i];
        if (i > 0U) (void)report_sb_lit(&sb, ",");
        (void)report_sb_lit(&sb, "{\"key\":");
        (void)report_json_string(&sb, n->key);
        (void)sb_appendf(&sb,
            ",\"inputs_total\":%u,\"inputs_unchanged\":%u,"
            "\"inputs_changed\":%u,\"inputs_missing\":%u,"
            "\"similarity\":%.4f,\"changed_path\":",
            n->inputs_total, n->inputs_unchanged, n->inputs_changed,
            n->inputs_missing, n->similarity);
        (void)report_json_string(&sb, n->changed_path);
        (void)report_sb_lit(&sb, "}");
    }
    (void)report_sb_lit(&sb, "]}}\n");

    if (sb.buf == NULL || sb.oom) {
        free(sb.buf);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM rendering report JSON");
    }
    *out = sb.buf;
    *out_len = sb.len;
    return FCI_OK;
}

static double report_ms(uint64_t ns) {
    return (double)ns / 1e6;
}

fci_status_t fci_report_render_text(const fci_report_snapshot_t *snap,
                                    char **out, size_t *out_len, fci_err_t *err) {
    if (snap == NULL || out == NULL || out_len == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid report_render_text arguments");
    }
    *out = NULL;
    *out_len = 0U;
    strbuf_t sb;
    memset(&sb, 0, sizeof(sb));

    const fci_ccache_summary_t *s = &snap->stats;
    uint64_t hits = metrics_sat_add(s->hits, s->remote_hits);
    uint64_t cacheable = metrics_sat_add(hits, s->misses);
    double hit_rate = cacheable == 0U ? 0.0 : (double)hits / (double)cacheable;

    (void)sb_appendf(&sb,
        "FastCi local cache report\n"
        "Cache directory: %s\n\n"
        "Compiler cache (hit/miss breakdown)\n"
        "  calls: %llu\n"
        "  local hits: %llu\n"
        "  remote hits: %llu\n"
        "  misses: %llu\n"
        "  uncacheable: %llu\n"
        "  failed: %llu\n"
        "  hit rate: %.2f%% (%llu hits / %llu cacheable)\n"
        "  miss compile time: %.3f ms\n"
        "  direct compile time: %.3f ms\n"
        "  hit restore time: %.3f ms\n"
        "  total compiler time: %.3f ms\n"
        "  estimated time saved: %.3f ms\n",
        snap->cache_dir != NULL ? snap->cache_dir : "",
        (unsigned long long)s->calls,
        (unsigned long long)s->hits,
        (unsigned long long)s->remote_hits,
        (unsigned long long)s->misses,
        (unsigned long long)s->uncacheable,
        (unsigned long long)s->failed,
        hit_rate * 100.0,
        (unsigned long long)hits, (unsigned long long)cacheable,
        report_ms(s->miss_exec_ns), report_ms(s->direct_exec_ns),
        report_ms(s->hit_total_ns),
        report_ms(metrics_sat_add(s->miss_exec_ns, s->direct_exec_ns)),
        report_ms(fci_report_estimated_time_saved_ns(s)));
    if (s->top_reason_count == 0U) {
        (void)report_sb_lit(&sb, "  uncacheable reasons: (none)\n");
    } else {
        (void)report_sb_lit(&sb, "  uncacheable reasons:\n");
        size_t max_reasons = sizeof(s->top_reasons) / sizeof(s->top_reasons[0]);
        for (size_t i = 0U; i < s->top_reason_count && i < max_reasons; ++i) {
            (void)sb_appendf(&sb, "    - %s: %llu\n", s->top_reasons[i],
                             (unsigned long long)s->top_reason_counts[i]);
        }
    }
    if (s->tool_count == 0U) {
        (void)report_sb_lit(&sb, "  per-tool breakdown: (none)\n");
    } else {
        (void)report_sb_lit(&sb, "  per-tool breakdown:\n");
        size_t max_tools = sizeof(s->tools) / sizeof(s->tools[0]);
        for (size_t i = 0U; i < s->tool_count && i < max_tools; ++i) {
            const fci_ccache_tool_stats_t *t = &s->tools[i];
            uint64_t th = metrics_sat_add(t->hits, t->remote_hits);
            uint64_t tc = metrics_sat_add(th, t->misses);
            double thr = tc == 0U ? 0.0 : (double)th / (double)tc;
            (void)sb_appendf(&sb,
                "    - %s: calls=%llu local_hits=%llu remote_hits=%llu "
                "misses=%llu uncacheable=%llu failed=%llu hit_rate=%.2f%%\n",
                t->tool, (unsigned long long)t->calls,
                (unsigned long long)t->hits, (unsigned long long)t->remote_hits,
                (unsigned long long)t->misses, (unsigned long long)t->uncacheable,
                (unsigned long long)t->failed, thr * 100.0);
        }
    }

    (void)sb_appendf(&sb,
        "\nHeaviest cache entries (top %zu of %llu, %llu bytes total; "
        "%llu archives, %llu blobs, %llu manifests)\n",
        snap->entry_count, (unsigned long long)snap->entries_total,
        (unsigned long long)snap->bytes_total,
        (unsigned long long)snap->archive_entries,
        (unsigned long long)snap->blob_entries,
        (unsigned long long)snap->manifest_entries);
    if (snap->entries_truncated) {
        (void)report_sb_lit(&sb, "  (scan capped; totals cover processed entries)\n");
    }
    if (snap->entry_count == 0U) {
        (void)report_sb_lit(&sb, "  (none)\n");
    } else {
        for (size_t i = 0U; i < snap->entry_count; ++i) {
            const fci_report_entry_t *e = &snap->entries[i];
            (void)sb_appendf(&sb, "  %zu. %s %s %llu bytes", i + 1U,
                             e->type != NULL ? e->type : "",
                             e->key != NULL ? e->key : "",
                             (unsigned long long)e->size_bytes);
            if (e->meta_bytes != 0U) {
                (void)sb_appendf(&sb, " (meta %llu bytes)",
                                 (unsigned long long)e->meta_bytes);
            }
            (void)report_sb_lit(&sb, "\n");
        }
    }

    (void)sb_appendf(&sb,
        "\nNear-hits (>= %u%% unchanged inputs; showing %zu of %llu; "
        "scanned %llu manifests, %llu invalid)\n",
        snap->near_threshold_pct, snap->near_hit_count,
        (unsigned long long)snap->near_hits_total,
        (unsigned long long)snap->manifests_scanned,
        (unsigned long long)snap->manifests_invalid);
    if (snap->near_scan_truncated) {
        (void)report_sb_lit(&sb, "  (near-hit scan truncated)\n");
    }
    if (snap->near_hit_count == 0U) {
        (void)report_sb_lit(&sb, "  (none)\n");
    } else {
        for (size_t i = 0U; i < snap->near_hit_count; ++i) {
            const fci_report_near_hit_t *n = &snap->near_hits[i];
            (void)sb_appendf(&sb,
                "  %zu. %s similarity %.2f%% (%u/%u unchanged, %u changed, "
                "%u missing)",
                i + 1U, n->key != NULL ? n->key : "", n->similarity * 100.0,
                n->inputs_unchanged, n->inputs_total, n->inputs_changed,
                n->inputs_missing);
            if (n->changed_path != NULL && n->changed_path[0] != '\0') {
                (void)sb_appendf(&sb, " changed: %s", n->changed_path);
            }
            (void)report_sb_lit(&sb, "\n");
        }
    }

    if (sb.buf == NULL || sb.oom) {
        free(sb.buf);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM rendering report text");
    }
    *out = sb.buf;
    *out_len = sb.len;
    return FCI_OK;
}
