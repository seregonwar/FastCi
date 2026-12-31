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

static uint64_t metrics_estimated_time_saved_ns(const fci_ccache_summary_t *c) {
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
        "ns", true, metrics_estimated_time_saved_ns(c));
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
