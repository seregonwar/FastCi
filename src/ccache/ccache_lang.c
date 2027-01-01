/* FastCi - Zig / Swift / esbuild single-artifact caching.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#if !defined(_WIN32) && !defined(_WIN64)
#  if !defined(_POSIX_C_SOURCE)
#    define _POSIX_C_SOURCE 200809L
#  endif
#  if !defined(_DEFAULT_SOURCE)
#    define _DEFAULT_SOURCE
#  endif
#  if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#    define _DARWIN_C_SOURCE
#  endif
#endif
#include "fastci/ccache.h"
#include "fastci/cas.h"
#include "fastci/dep_scan.h"
#include "fastci/dist_client.h"
#include "fastci/hash.h"
#include "fastci/hooks.h"
#include "fastci/os.h"
#include "fastci/remote_cas.h"
#include "fastci/statcache.h"
#include "ccache_internal.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Zig / Swift / esbuild single-artifact caching ---- */
bool try_exec_simple_lang(const fci_ccache_opts_t *opts,
                                 const char *const *argv, size_t argc,
                                 const char *const *exec_argv, size_t exec_argc,
                                 fci_lang_t lang, const char *tool_kind,
                                 const char *src_ext,
                                 uint64_t t_total,
                                 fci_ccache_stats_t *st_local,
                                 fci_status_t *rc_out,
                                 fci_err_t *err) {
    const char  *src_file      = NULL;
    const char  *out_file      = NULL;
    const char **norm_flags    = (const char **)calloc(argc + 1U, sizeof(const char *));
    size_t       flag_count    = 0;
    bool         has_debuginfo = false;
    bool         bail          = false;
    if (norm_flags == NULL) {
        return false;
    }

    size_t start_i = 1U;
    if (lang == FCI_LANG_ZIG && argc > 1U) {
        norm_flags[flag_count++] = argv[1];
        start_i = 2U;
    }

    for (size_t i = start_i; i < argc && !bail; ++i) {
        const char *a = argv[i];
        if (strcmp(a, "-o") == 0) {
            if (i + 1U >= argc) { bail = true; break; }
            out_file = argv[++i];
        } else if (strncmp(a, "-femit-bin=", 11U) == 0 && a[11] != '\0') {
            out_file = a + 11;
        } else if (strncmp(a, "--outfile=", 10U) == 0 && a[10] != '\0') {
            out_file = a + 10;
        } else if (strncmp(a, "--outdir=", 9U) == 0 || strcmp(a, "--watch") == 0 ||
                   strcmp(a, "--serve") == 0 ||
                   strcmp(a, "-march=native") == 0 || strcmp(a, "-mcpu=native") == 0 ||
                   strcmp(a, "-mtune=native") == 0 ||
                   strcmp(a, "--sourcemap") == 0 || strncmp(a, "--sourcemap=", 12U) == 0 ||
                   strncmp(a, "--metafile=", 11U) == 0 ||
                   strncmp(a, "--inject:", 9U) == 0 ||
                   strncmp(a, "--tsconfig=", 11U) == 0 ||
                   strncmp(a, "--tsconfig-raw=", 15U) == 0 ||
                   strncmp(a, "--alias:", 8U) == 0 ||
                   strcmp(a, "-I") == 0 || strncmp(a, "-I", 2U) == 0 ||
                   strcmp(a, "-F") == 0 || strncmp(a, "-F", 2U) == 0 ||
                   strcmp(a, "-isystem") == 0 || strncmp(a, "-isystem", 8U) == 0 ||
                   strcmp(a, "-L") == 0 || strncmp(a, "-L", 2U) == 0 ||
                   strcmp(a, "-l") == 0 || strncmp(a, "-l", 2U) == 0 ||
                   strcmp(a, "-Xcc") == 0 ||
                   strcmp(a, "-femit-h") == 0 || strncmp(a, "-femit-h=", 9U) == 0 ||
                   strcmp(a, "-femit-implib") == 0 || strncmp(a, "-femit-implib=", 14U) == 0 ||
                   strcmp(a, "-femit-pdb") == 0 || strncmp(a, "-femit-pdb=", 11U) == 0 ||
                   strcmp(a, "-emit-module") == 0 || strcmp(a, "-emit-module-path") == 0 ||
                   strcmp(a, "-emit-objc-header") == 0 ||
                   strcmp(a, "-emit-objc-header-path") == 0 ||
                   strcmp(a, "-emit-dependencies") == 0 ||
                   strcmp(a, "-import-objc-header") == 0) {
            bail = true;
        } else if (strcmp(a, "-g") == 0 || (strncmp(a, "-g", 2U) == 0 && strcmp(a, "-g0") != 0)) {
            has_debuginfo            = true;
            norm_flags[flag_count++] = a;
        } else if (a[0] == '-') {
            norm_flags[flag_count++] = a;
        } else if (src_ext != NULL ? has_ext(a, src_ext) : (fci_lang_detect_ext(a) == lang)) {
            if (src_file != NULL) { bail = true; } else { src_file = a; }
        } else {
            norm_flags[flag_count++] = a;
        }
    }

    if (bail || src_file == NULL || out_file == NULL) {
        free(norm_flags);
        return false;
    }

    const char *cdir = ccache_resolve_cache_dir(opts);
    fci_cas_t   cas;
    fci_err_t   cerr;
    fci_err_clear(&cerr);
    if (fci_cas_open(&cas, cdir, 1U, &cerr) != FCI_OK) {
        free(norm_flags);
        return false;
    }

    uint64_t t_scan = fci_now_ns();
    char cwd[FCI_MAX_PATH];
    if (fci_getcwd(cwd, sizeof(cwd), NULL) != FCI_OK) {
        cwd[0] = '\0';
    }
    char scpath[FCI_MAX_PATH];
    fci_statcache_t *sc = NULL;
    if (fci_path_join(scpath, sizeof(scpath), cdir, "statcache.bin") == FCI_OK) {
        sc = fci_statcache_open(scpath);
        if (sc != NULL) {
            fci_statcache_set_verify(sc, ccache_resolve_verify_mode(opts));
        }
    }
    const char *entries[1] = {src_file};
    fci_dep_scan_result_t dres;
    fci_err_clear(&cerr);
    fci_status_t dst = fci_dep_scan(lang, cwd, entries, 1U, NULL, 0U,
                                    sc, false, &dres, &cerr);
    if (sc != NULL) {
        (void)fci_statcache_flush(sc, NULL);
        fci_statcache_close(sc);
    }
    st_local->scan_ns        = fci_now_ns() - t_scan;
    st_local->headers_hashed = dres.files_scanned;
    if (dst != FCI_OK || dres.has_time_macros || dres.has_import_directive ||
        dres.has_opaque_dep) {
        fci_dep_scan_result_free(&dres);
        free(norm_flags);
        return false;
    }

    fci_blake3_t h;
    fci_blake3_init(&h);
    hash_str(&h, "fastci-wrap-v3");
    hash_str(&h, tool_kind);
    hash_str(&h, fci_os_host_name());
    hash_str(&h, FCI_ARCH_NAME);
    hash_str(&h, fci_os_arch_name());
    hash_compiler_identity(&h, argv[0], cdir, tool_kind);
    cc_hash_diag_and_codegen_env(&h);
    for (size_t i = 0; i < flag_count; ++i) {
        hash_str(&h, norm_flags[i]);
    }
    if (has_debuginfo) {
        hash_str(&h, "debug_cwd");
        hash_str(&h, cwd);
    }
    fci_blake3_update(&h, dres.combined_digest.bytes, 32U);
    fci_dep_scan_result_free(&dres);
    free(norm_flags);

    fci_digest_t key;
    fci_blake3_final(&h, &key);
    st_local->cacheable = true;
    const char *outs[1] = {out_file};
    *rc_out = exec_with_blob_cache(opts, exec_argv, exec_argc, tool_kind, src_file,
                                   outs, 1U, NULL, false, false, &key,
                                   &cas, t_total, st_local, err);
    return true;
}

