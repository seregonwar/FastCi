/* FastCi - Content-addressed C/C++ compiler cache wrapper (`fastci cc`).
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#include "fastci/ccache.h"
#include "fastci/cas.h"
#include "fastci/dep_scan.h"
#include "fastci/hash.h"
#include "fastci/os.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool has_source_ext(const char *arg) {
    const char *dot = strrchr(arg, '.');
    if (dot == NULL) return false;
    return strcmp(dot, ".c") == 0 || strcmp(dot, ".cc") == 0 ||
           strcmp(dot, ".cpp") == 0 || strcmp(dot, ".cxx") == 0 ||
           strcmp(dot, ".C") == 0 || strcmp(dot, ".m") == 0 ||
           strcmp(dot, ".mm") == 0;
}

static bool resolve_compiler_path(const char *cmd, char *out, size_t out_cap) {
    if (cmd == NULL || cmd[0] == '\0') return false;
    if (strchr(cmd, '/') != NULL || strchr(cmd, '\\') != NULL) {
        if (fci_file_exists(cmd)) {
            (void)snprintf(out, out_cap, "%s", cmd);
            return true;
        }
        return false;
    }
    const char *path_env = fci_getenv("PATH");
    if (path_env == NULL) return false;
#if defined(FCI_OS_WINDOWS)
    const char sep = ';';
#else
    const char sep = ':';
#endif
    const char *p = path_env;
    while (*p != '\0') {
        const char *q    = strchr(p, sep);
        size_t      dlen = (q != NULL) ? (size_t)(q - p) : strlen(p);
        if (dlen > 0 && dlen < FCI_MAX_PATH - 64U) {
            char dir[FCI_MAX_PATH];
            memcpy(dir, p, dlen);
            dir[dlen] = '\0';
            char cand[FCI_MAX_PATH];
            if (fci_path_join(cand, sizeof(cand), dir, cmd) == FCI_OK &&
                fci_file_exists(cand) && !fci_is_dir(cand)) {
                (void)snprintf(out, out_cap, "%s", cand);
                return true;
            }
#if defined(FCI_OS_WINDOWS)
            char cand_exe[FCI_MAX_PATH];
            int  n = snprintf(cand_exe, sizeof(cand_exe), "%s.exe", cand);
            if (n > 0 && (size_t)n < sizeof(cand_exe) &&
                fci_file_exists(cand_exe) && !fci_is_dir(cand_exe)) {
                (void)snprintf(out, out_cap, "%s", cand_exe);
                return true;
            }
#endif
        }
        if (q == NULL) break;
        p = q + 1;
    }
    return false;
}

static void hash_str(fci_blake3_t *h, const char *s) {
    const char *p   = (s != NULL) ? s : "";
    uint64_t    len = (uint64_t)strlen(p);
    uint8_t     le[8];
    fci_store_le64(le, len);
    fci_blake3_update(h, le, 8U);
    if (len > 0) {
        fci_blake3_update(h, p, (size_t)len);
    }
}

static fci_status_t run_direct(const char *const *argv, size_t argc,
                               int *exit_code_out, uint64_t *exec_ns_out, fci_err_t *err) {
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv          = argv;
    spec.argc          = argc;
    spec.inherit_stdio = true;

    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_status_t st = fci_proc_run(&spec, &res, err);
    if (exit_code_out != NULL) *exit_code_out = res.exit_code;
    if (exec_ns_out != NULL)   *exec_ns_out   = res.duration_ns;
    fci_proc_result_free(&res);
    return st;
}

fci_status_t fci_ccache_exec(const fci_ccache_opts_t *opts,
                             const char *const *argv, size_t argc,
                             fci_ccache_stats_t *stats_out,
                             fci_err_t *err) {
    if (argv == NULL || argc == 0) {
        return fci_err_set(err, FCI_ERR_INVAL, "fastci cc requires a compiler command");
    }

    uint64_t t_total = fci_now_ns();
    fci_ccache_stats_t st_local;
    memset(&st_local, 0, sizeof(st_local));

    const char *env_disable = fci_getenv("FASTCI_CC_DISABLE");
    bool disabled = (opts != NULL && opts->disabled) ||
                    (env_disable != NULL && strcmp(env_disable, "1") == 0);

    /* Parse compiler arguments to see if this is a clean single-TU compilation */
    bool        compile_only = false;
    bool        bail         = disabled;
    const char *src_file     = NULL;
    const char *obj_file     = NULL;
    const char *dep_file     = NULL;
    bool        wants_dep    = false;

    const char **inc_dirs    = (const char **)calloc(argc + 1U, sizeof(const char *));
    size_t       inc_count   = 0;
    const char **norm_flags  = (const char **)calloc(argc + 1U, sizeof(const char *));
    size_t       flag_count  = 0;

    if (inc_dirs == NULL || norm_flags == NULL) {
        free(inc_dirs);
        free(norm_flags);
        return fci_err_set(err, FCI_ERR_NOMEM, "OOM parsing compiler arguments");
    }

    for (size_t i = 1U; i < argc && !bail; ++i) {
        const char *a = argv[i];
        if (strcmp(a, "-c") == 0 || strcmp(a, "/c") == 0) {
            compile_only = true;
            norm_flags[flag_count++] = a;
        } else if (strcmp(a, "-E") == 0 || strcmp(a, "-M") == 0 || strcmp(a, "-MM") == 0 ||
                   strcmp(a, "-S") == 0 || strcmp(a, "-x") == 0 || strcmp(a, "-") == 0 ||
                   strncmp(a, "@", 1U) == 0 ||
                   strcmp(a, "-ftest-coverage") == 0 || strcmp(a, "--coverage") == 0 ||
                   strcmp(a, "-fprofile-generate") == 0 || strcmp(a, "-fprofile-use") == 0) {
            bail = true;
        } else if (strcmp(a, "-o") == 0) {
            if (i + 1U >= argc) { bail = true; break; }
            obj_file = argv[++i];
        } else if (strncmp(a, "-o", 2U) == 0 && a[2] != '\0') {
            obj_file = a + 2;
        } else if (strncmp(a, "/Fo", 3U) == 0 && a[3] != '\0') {
            obj_file = a + 3;
        } else if (strcmp(a, "-I") == 0 || strcmp(a, "-isystem") == 0 ||
                   strcmp(a, "-iquote") == 0 || strcmp(a, "/I") == 0) {
            if (i + 1U >= argc) { bail = true; break; }
            const char *dir = argv[++i];
            inc_dirs[inc_count++] = dir;
            norm_flags[flag_count++] = a;
            norm_flags[flag_count++] = dir;
        } else if (strncmp(a, "-I", 2U) == 0 && a[2] != '\0') {
            inc_dirs[inc_count++] = a + 2;
            norm_flags[flag_count++] = a;
        } else if (strncmp(a, "/I", 2U) == 0 && a[2] != '\0') {
            inc_dirs[inc_count++] = a + 2;
            norm_flags[flag_count++] = a;
        } else if (strncmp(a, "-isystem", 8U) == 0 && a[8] != '\0') {
            inc_dirs[inc_count++] = a + 8;
            norm_flags[flag_count++] = a;
        } else if (strcmp(a, "-MD") == 0 || strcmp(a, "-MMD") == 0) {
            wants_dep = true;
            norm_flags[flag_count++] = a;
        } else if (strcmp(a, "-MF") == 0) {
            if (i + 1U >= argc) { bail = true; break; }
            dep_file = argv[++i];
            wants_dep = true;
        } else if (strncmp(a, "-MF", 3U) == 0 && a[3] != '\0') {
            dep_file = a + 3;
            wants_dep = true;
        } else if (strcmp(a, "-MT") == 0 || strcmp(a, "-MQ") == 0) {
            if (i + 1U >= argc) { bail = true; break; }
            norm_flags[flag_count++] = a;
            norm_flags[flag_count++] = argv[++i];
        } else if (a[0] == '-' || (a[0] == '/' && a[1] != '\0' && !fci_file_exists(a))) {
            norm_flags[flag_count++] = a;
        } else if (has_source_ext(a)) {
            if (src_file != NULL) {
                bail = true; /* multiple source files */
            } else {
                src_file = a;
            }
        } else {
            norm_flags[flag_count++] = a;
        }
    }

    /* Require -c, single source file, explicit -o output, and if -MD/-MMD then explicit -MF */
    if (!compile_only || src_file == NULL || obj_file == NULL || (wants_dep && dep_file == NULL)) {
        bail = true;
    }

    if (bail) {
        free(inc_dirs);
        free(norm_flags);
        fci_status_t st = run_direct(argv, argc, &st_local.exit_code, &st_local.exec_ns, err);
        st_local.total_ns = fci_now_ns() - t_total;
        if (stats_out != NULL) *stats_out = st_local;
        return st;
    }

    st_local.cacheable = true;

    /* Resolve cache directory */
    const char *cdir = (opts != NULL && opts->cache_dir != NULL && opts->cache_dir[0] != '\0')
                       ? opts->cache_dir
                       : fci_getenv("FASTCI_CACHE_DIR");
    if (cdir == NULL || cdir[0] == '\0') {
        cdir = ".fastci/cache";
    }

    fci_cas_t cas;
    fci_err_t cerr;
    fci_err_clear(&cerr);
    if (fci_cas_open(&cas, cdir, 1U, &cerr) != FCI_OK) {
        free(inc_dirs);
        free(norm_flags);
        fci_status_t st = run_direct(argv, argc, &st_local.exit_code, &st_local.exec_ns, err);
        st_local.total_ns = fci_now_ns() - t_total;
        if (stats_out != NULL) *stats_out = st_local;
        return st;
    }

    /* Scan source + transitive #include graph with SSE2/ARM64 accelerated dep_scan */
    uint64_t t_scan = fci_now_ns();
    char cwd[FCI_MAX_PATH];
    if (fci_getcwd(cwd, sizeof(cwd), NULL) != FCI_OK) {
        cwd[0] = '\0';
    }

    const char *entries[1] = {src_file};
    fci_dep_scan_result_t dres;
    fci_err_clear(&cerr);
    fci_status_t dst = fci_dep_scan_c(cwd, entries, 1U, inc_dirs, inc_count, false, &dres, &cerr);
    st_local.scan_ns        = fci_now_ns() - t_scan;
    st_local.headers_hashed = dres.files_scanned;

    if (dst != FCI_OK) {
        fci_dep_scan_result_free(&dres);
        free(inc_dirs);
        free(norm_flags);
        fci_status_t st = run_direct(argv, argc, &st_local.exit_code, &st_local.exec_ns, err);
        st_local.total_ns = fci_now_ns() - t_total;
        if (stats_out != NULL) *stats_out = st_local;
        return st;
    }

    /* Compute deterministic BLAKE3 compiler cache key */
    fci_blake3_t h;
    fci_blake3_init(&h);
    hash_str(&h, "fastci-cc-v1");
    hash_str(&h, fci_os_host_name());
    hash_str(&h, argv[0]);

    char cc_resolved[FCI_MAX_PATH];
    if (resolve_compiler_path(argv[0], cc_resolved, sizeof(cc_resolved))) {
        fci_stat_t cst;
        if (fci_stat(cc_resolved, &cst) == FCI_OK && cst.exists) {
            hash_str(&h, cc_resolved);
            uint8_t meta[16];
            fci_store_le64(meta, cst.size);
            fci_store_le64(meta + 8U, (uint64_t)cst.mtime_ns);
            fci_blake3_update(&h, meta, 16U);
        }
    }

    for (size_t i = 0; i < flag_count; ++i) {
        hash_str(&h, norm_flags[i]);
    }
    if (dep_file != NULL) {
        hash_str(&h, "with_dep");
    }
    fci_blake3_update(&h, dres.combined_digest.bytes, 32U);

    fci_digest_t obj_key;
    fci_blake3_final(&h, &obj_key);
    fci_digest_to_hex(&obj_key, st_local.key_hex);

    fci_digest_t dep_key;
    if (dep_file != NULL) {
        fci_blake3_t dh;
        fci_blake3_init(&dh);
        fci_blake3_update(&dh, obj_key.bytes, 32U);
        hash_str(&dh, "depfile");
        fci_blake3_final(&dh, &dep_key);
    }

    fci_dep_scan_result_free(&dres);
    free(inc_dirs);
    free(norm_flags);

    /* Attempt CAS blob hit */
    bool obj_hit = false;
    bool dep_hit = (dep_file == NULL);
    fci_err_clear(&cerr);
    if (fci_cas_get_blob(&cas, &obj_key, obj_file, &obj_hit, &cerr) == FCI_OK && obj_hit) {
        if (dep_file != NULL) {
            (void)fci_cas_get_blob(&cas, &dep_key, dep_file, &dep_hit, &cerr);
        }
        if (dep_hit) {
            st_local.cache_hit = true;
            st_local.exit_code = 0;
            st_local.total_ns  = fci_now_ns() - t_total;
            if (opts != NULL && opts->verbose) {
                fprintf(stderr, "[fastci cc] HIT  %s (%zu files, %.2f ms) -> %s\n",
                        src_file, st_local.headers_hashed,
                        (double)st_local.total_ns / 1e6, obj_file);
            }
            if (stats_out != NULL) *stats_out = st_local;
            return FCI_OK;
        }
    }

    /* Cache miss: invoke real compiler */
    fci_status_t st = run_direct(argv, argc, &st_local.exit_code, &st_local.exec_ns, err);
    if (st == FCI_OK && st_local.exit_code == 0 && fci_file_exists(obj_file)) {
        (void)fci_cas_put_blob(&cas, &obj_key, obj_file, NULL);
        if (dep_file != NULL && fci_file_exists(dep_file)) {
            (void)fci_cas_put_blob(&cas, &dep_key, dep_file, NULL);
        }
    }

    st_local.total_ns = fci_now_ns() - t_total;
    if (opts != NULL && opts->verbose) {
        fprintf(stderr, "[fastci cc] MISS %s (%zu files, scan=%.2f ms, cc=%.2f ms) -> %s\n",
                src_file, st_local.headers_hashed,
                (double)st_local.scan_ns / 1e6,
                (double)st_local.exec_ns / 1e6, obj_file);
    }
    if (stats_out != NULL) *stats_out = st_local;
    return st;
}
