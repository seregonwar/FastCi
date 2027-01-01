/* FastCi - Rust compiler cache (`rustc` / Cargo `RUSTC_WRAPPER`).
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

#if defined(FCI_OS_WINDOWS)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include "../core/win_wide.h"
#else
#  include <dirent.h>
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

/* ---- Rust (`rustc` / Cargo `RUSTC_WRAPPER`) caching ---- */
/* ---- Rust sysroot identity ----
 * rustup/xcrun-style proxies keep the same driver path while the real
 * toolchain changes underneath. Resolve `rustc --print sysroot` once per
 * driver/env and stat the real compiler plus the std rlibs on every run. */

static bool rustc_probe_sysroot(const char *resolved, char *out, size_t cap) {
    const char *argv[3] = {resolved, "--print", "sysroot"};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 3U;
    spec.timeout_ms       = 10000U;
    spec.max_output_bytes = 8192U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = fci_proc_run(&spec, &res, NULL) == FCI_OK && !res.timed_out &&
              res.exit_code == 0 && res.stdout_buf != NULL && res.stdout_len > 0U;
    if (ok) {
        size_t n = 0U;
        while (n < res.stdout_len && n + 1U < cap &&
               res.stdout_buf[n] != '\n' && res.stdout_buf[n] != '\r') {
            out[n] = res.stdout_buf[n];
            n++;
        }
        out[n] = '\0';
        ok = (n > 0U);
    }
    fci_proc_result_free(&res);
    return ok;
}

static bool rustc_std_name(const char *base) {
    static const char *const k_prefix[] = {
        "libstd", "libcore", "liballoc", "libproc_macro",
        "libcompiler_builtins", "libtest", "libpanic"
    };
    for (size_t i = 0U; i < sizeof(k_prefix) / sizeof(k_prefix[0]); ++i) {
        if (strncmp(base, k_prefix[i], strlen(k_prefix[i])) == 0) {
            return true;
        }
    }
    return false;
}

static int cc_cmp_cstr_ptr(const void *a, const void *b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return strcmp(sa, sb);
}

static bool cc_list_dir_names(const char *dir, fci_str_list_t *out) {
    memset(out, 0, sizeof(*out));
    if (dir == NULL || dir[0] == '\0') {
        return false;
    }
#if defined(FCI_OS_WINDOWS)
    fci_win_wstr_t wpat;
    if (!cc_win_find_pattern(dir, L"\\*", &wpat)) {
        return false;
    }
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wpat.ptr, &fd);
    fci_win_wstr_free(&wpat);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
            continue;
        }
        char *name = fci_win_wide_to_utf8(fd.cFileName);
        if (name == NULL) {
            FindClose(h);
            fci_str_list_free(out);
            return false;
        }
        if (fci_str_list_push(out, name) != FCI_OK) {
            free(name);
            FindClose(h);
            fci_str_list_free(out);
            return false;
        }
        free(name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    DIR *dp = opendir(dir);
    if (dp == NULL) {
        return false;
    }
    struct dirent *de;
    while ((de = readdir(dp)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }
        if (fci_str_list_push(out, de->d_name) != FCI_OK) {
            (void)closedir(dp);
            fci_str_list_free(out);
            return false;
        }
    }
    (void)closedir(dp);
#endif
    if (out->count > 1U) {
        qsort(out->paths, out->count, sizeof(char *), cc_cmp_cstr_ptr);
    }
    return true;
}

static void rustc_hash_std_dir(fci_blake3_t *h, const char *dir, const char *rel_prefix) {
    fci_str_list_t names;
    if (!cc_list_dir_names(dir, &names)) {
        return;
    }
    uint8_t meta[16];
    for (size_t i = 0U; i < names.count; ++i) {
        const char *base = names.paths[i];
        if (!rustc_std_name(base)) {
            continue;
        }
        char full[FCI_MAX_PATH];
        if (fci_path_join(full, sizeof(full), dir, base) != FCI_OK) {
            continue;
        }
        fci_stat_t sst;
        if (fci_stat(full, &sst) != FCI_OK || !sst.exists || sst.is_dir) {
            continue;
        }
        char rel[FCI_MAX_PATH];
        if (rel_prefix != NULL && rel_prefix[0] != '\0') {
            int rn = snprintf(rel, sizeof(rel), "%s/%s", rel_prefix, base);
            if (rn <= 0 || (size_t)rn >= sizeof(rel)) {
                continue;
            }
            hash_str(h, rel);
        } else {
            hash_str(h, base);
        }
        fci_store_le64(meta, sst.size);
        fci_store_le64(meta + 8U, (uint64_t)sst.mtime_ns);
        fci_blake3_update(h, meta, 16U);
    }
    fci_str_list_free(&names);
}

/* `--target <name>` is usually a built-in triple (covered by the compiler and
 * sysroot identity), but it can also name a custom target-spec JSON file either
 * directly or via RUST_TARGET_PATH. Hash that file's contents so editing it
 * invalidates cached objects. */
static bool rustc_hash_target_input(fci_blake3_t *h, fci_statcache_t *sc,
                                    const char *cwd, const char *target) {
    char path[FCI_MAX_PATH];
    path[0] = '\0';
    bool found = false;
    if (cc_norm_abs_path(cwd, target, path, sizeof(path)) && fci_is_regular_file(path)) {
        found = true;
    }
    if (!found) {
        const char *rtp = fci_getenv("RUST_TARGET_PATH");
        if (rtp != NULL && rtp[0] != '\0') {
#if defined(FCI_OS_WINDOWS)
            const char sep = ';';
#else
            const char sep = ':';
#endif
            const char *p = rtp;
            while (p != NULL && *p != '\0' && !found) {
                const char *end = strchr(p, sep);
                size_t      len = end != NULL ? (size_t)(end - p) : strlen(p);
                if (len > 0U && len < FCI_MAX_PATH - 64U) {
                    char dir[FCI_MAX_PATH];
                    memcpy(dir, p, len);
                    dir[len] = '\0';
                    char name[FCI_MAX_PATH];
                    int  nn = snprintf(name, sizeof(name), "%s.json", target);
                    if (nn > 0 && (size_t)nn < sizeof(name)) {
                        char cand[FCI_MAX_PATH];
                        if (fci_path_join(cand, sizeof(cand), dir, name) == FCI_OK &&
                            fci_is_regular_file(cand)) {
                            (void)snprintf(path, sizeof(path), "%s", cand);
                            found = true;
                        }
                    }
                }
                p = (end != NULL) ? end + 1 : NULL;
            }
        }
    }
    if (!found) {
        return true;
    }
    fci_digest_t dig;
    /* --target files are explicit compiler inputs supplied by the build
     * command line/RUST_TARGET_PATH, exactly the files rustc itself reads. */
    fci_status_t st = (sc != NULL)
                          ? fci_statcache_hash_file(sc, path, &dig, NULL, NULL, NULL) // lgtm[cpp/path-injection]
                          : fci_blake3_file(path, &dig, NULL, NULL); // lgtm[cpp/path-injection]
    if (st != FCI_OK) {
        return false;
    }
    hash_str(h, "rust-target-file");
    hash_str(h, path);
    fci_blake3_update(h, dig.bytes, 32U);
    return true;
}

static void rustc_sysroot_hash(fci_blake3_t *h, const char *cmd, const char *cdir,
                               const char *cwd, const char *sysroot_override) {
    if (h == NULL || cmd == NULL) {
        return;
    }
    char resolved[FCI_MAX_PATH];
    if (!resolve_compiler_path(cmd, resolved, sizeof(resolved))) {
        return;
    }
    char sysroot[FCI_MAX_PATH];
    bool have_sysroot = false;

    if (sysroot_override != NULL && sysroot_override[0] != '\0') {
        if (!cc_norm_abs_path(cwd, sysroot_override, sysroot, sizeof(sysroot)) ||
            !fci_is_dir(sysroot)) {
            hash_str(h, "rustc-sysroot-override-unresolved");
            hash_str(h, sysroot_override);
            return;
        }
        have_sysroot = true;
    }

    /* Cache `rustc --print sysroot` per driver stat + rustup env in <cdir>/toolchains/. */
    char sr_cache_file[FCI_MAX_PATH + 96U];
    bool have_sr_cache_path = false;
    fci_stat_t dst;
    if (!have_sysroot && cdir != NULL && cdir[0] != '\0' &&
        fci_stat(resolved, &dst) == FCI_OK && dst.exists) {
        fci_blake3_t sk;
        fci_blake3_init(&sk);
        hash_str(&sk, "fastci-rustc-sysroot-v1");
        hash_str(&sk, resolved);
        uint8_t dmeta[16];
        fci_store_le64(dmeta, dst.size);
        fci_store_le64(dmeta + 8U, (uint64_t)dst.mtime_ns);
        fci_blake3_update(&sk, dmeta, 16U);
        static const char *const k_rs_env[] = {
            "RUSTUP_TOOLCHAIN", "RUSTC_BOOTSTRAP", "RUSTUP_HOME"
        };
        for (size_t i = 0U; i < sizeof(k_rs_env) / sizeof(k_rs_env[0]); ++i) {
            const char *ev      = fci_getenv(k_rs_env[i]);
            uint8_t     present = (ev != NULL) ? 1U : 0U;
            hash_str(&sk, k_rs_env[i]);
            fci_blake3_update(&sk, &present, 1U);
            if (ev != NULL) hash_str(&sk, ev);
        }
        fci_digest_t sdig;
        fci_blake3_final(&sk, &sdig);
        char shex[65];
        fci_digest_to_hex(&sdig, shex);
        char tc_dir[FCI_MAX_PATH];
        if (fci_path_join(tc_dir, sizeof(tc_dir), cdir, "toolchains") == FCI_OK) {
            int sn = snprintf(sr_cache_file, sizeof(sr_cache_file), "%s/%s.sysroot", tc_dir, shex);
            have_sr_cache_path = (sn > 0 && (size_t)sn < sizeof(sr_cache_file));
        }
        if (have_sr_cache_path) {
            uint8_t *sdata = NULL;
            size_t   slen  = 0U;
            if (fci_read_file(sr_cache_file, sizeof(sysroot) - 1U, &sdata, &slen, NULL) == FCI_OK &&
                sdata != NULL && slen > 0U && slen < sizeof(sysroot) &&
                memchr(sdata, '\0', slen) == NULL) {
                memcpy(sysroot, sdata, slen);
                sysroot[slen] = '\0';
                if (fci_is_dir(sysroot)) {
                    have_sysroot = true;
                }
            }
            free(sdata);
        }
    }

    if (!have_sysroot) {
        if (!rustc_probe_sysroot(resolved, sysroot, sizeof(sysroot))) {
            hash_str(h, "rustc-sysroot-unresolved");
            return;
        }
        if (have_sr_cache_path) {
            (void)fci_write_file_atomic(sr_cache_file, sysroot, strlen(sysroot), 0644U, NULL);
        }
    }
    hash_str(h, "rustc-sysroot");
    hash_str(h, sysroot);

    uint8_t meta[16];
    char real[FCI_MAX_PATH + 32U];
#if defined(FCI_OS_WINDOWS)
    int rn = snprintf(real, sizeof(real), "%s/bin/rustc.exe", sysroot);
#else
    int rn = snprintf(real, sizeof(real), "%s/bin/rustc", sysroot);
#endif
    if (rn > 0 && (size_t)rn < sizeof(real)) {
        fci_stat_t rst;
        if (fci_stat(real, &rst) == FCI_OK && rst.exists && !rst.is_dir) {
            hash_str(h, "rustc-real");
            hash_str(h, real);
            fci_store_le64(meta, rst.size);
            fci_store_le64(meta + 8U, (uint64_t)rst.mtime_ns);
            fci_blake3_update(h, meta, 16U);
        } else {
            hash_str(h, "rustc-real-absent");
        }
    }

    /* Scan only <rustlib>/, <rustlib>/<target>/, and <rustlib>/<target>/lib/ rather
     * than recursively walking lib/rustlib/src/ (which can contain 20,000+ std source files). */
    char rustlib[FCI_MAX_PATH];
    if (fci_path_join(rustlib, sizeof(rustlib), sysroot, "lib/rustlib") == FCI_OK) {
        fci_str_list_t top;
        if (cc_list_dir_names(rustlib, &top)) {
            hash_str(h, "rustc-std-v2");
            for (size_t i = 0U; i < top.count; ++i) {
                const char *entry = top.paths[i];
                if (strcmp(entry, "src") == 0 || strcmp(entry, "etc") == 0 ||
                    strcmp(entry, "share") == 0 || strcmp(entry, "multirust") == 0) {
                    continue;
                }
                char sub[FCI_MAX_PATH];
                if (fci_path_join(sub, sizeof(sub), rustlib, entry) != FCI_OK) {
                    continue;
                }
                fci_stat_t est;
                if (fci_stat(sub, &est) != FCI_OK || !est.exists) {
                    continue;
                }
                if (!est.is_dir) {
                    if (rustc_std_name(entry)) {
                        hash_str(h, entry);
                        fci_store_le64(meta, est.size);
                        fci_store_le64(meta + 8U, (uint64_t)est.mtime_ns);
                        fci_blake3_update(h, meta, 16U);
                    }
                    continue;
                }
                rustc_hash_std_dir(h, sub, entry);
                char libdir[FCI_MAX_PATH];
                if (fci_path_join(libdir, sizeof(libdir), sub, "lib") == FCI_OK &&
                    fci_is_dir(libdir)) {
                    char rel_lib[FCI_MAX_PATH];
                    int ln = snprintf(rel_lib, sizeof(rel_lib), "%s/lib", entry);
                    if (ln > 0 && (size_t)ln < sizeof(rel_lib)) {
                        rustc_hash_std_dir(h, libdir, rel_lib);
                    }
                }
            }
            fci_str_list_free(&top);
        }
    }
}

static bool rustc_native_lib_name(const char *name) {
    const char *dot = strrchr(name, '.');
    if (dot == NULL || dot == name) return false;
    if (cc_ascii_ieq(dot, ".a") || cc_ascii_ieq(dot, ".lib") ||
        cc_ascii_ieq(dot, ".so") || cc_ascii_ieq(dot, ".dylib") ||
        cc_ascii_ieq(dot, ".dll") || cc_ascii_ieq(dot, ".tbd") ||
        cc_ascii_ieq(dot, ".o") || cc_ascii_ieq(dot, ".obj")) {
        return true;
    }
    /* Versioned shared objects: libfoo.so.1, libfoo.so.1.2. */
    const char *so = strstr(name, ".so.");
    return so != NULL && so[4] >= '0' && so[4] <= '9';
}

/* A Cargo crate can link native libraries found through
 * `-L dependency=<target>/deps` via #[link] in its own source or in a
 * dependency rlib. --extern covers the rlibs, but not those native archives;
 * hash every native library in the search directory (statcache-backed) and
 * include the directory listing so add/remove also invalidates. */
static bool rustc_hash_dep_native_libs(fci_blake3_t *h, fci_statcache_t *sc,
                                       const char *const *dirs, size_t count) {
    static const char k_tag[] = "fastci-rust-native-deps-v1";
    for (size_t d = 0U; d < count; ++d) {
        const char *dir = dirs[d];
        if (dir == NULL || dir[0] == '\0') continue;
        fci_str_list_t names;
        if (!cc_list_dir_names(dir, &names)) {
            /* A missing search path is harmless, but an unreadable one is not. */
            fci_stat_t st;
            memset(&st, 0, sizeof(st));
            if (fci_stat(dir, &st) == FCI_OK && st.exists) {
                return false;
            }
            fci_blake3_update(h, k_tag, sizeof(k_tag));
            hash_str(h, "rust-native-dir-missing");
            hash_str(h, dir);
            continue;
        }
        fci_blake3_update(h, k_tag, sizeof(k_tag));
        hash_str(h, dir);
        bool any = false;
        for (size_t i = 0U; i < names.count; ++i) {
            const char *name = names.paths[i];
            if (!rustc_native_lib_name(name)) continue;
            char path[FCI_MAX_PATH];
            if (fci_path_join(path, sizeof(path), dir, name) != FCI_OK) {
                fci_str_list_free(&names);
                return false;
            }
            fci_digest_t dig;
            if ((sc != NULL
                     ? fci_statcache_hash_file(sc, path, &dig, NULL, NULL, NULL)
                     : fci_blake3_file(path, &dig, NULL, NULL)) != FCI_OK) {
                fci_str_list_free(&names);
                return false;
            }
            hash_str(h, name);
            fci_blake3_update(h, dig.bytes, 32U);
            any = true;
        }
        if (!any) {
            hash_str(h, "rust-native-dir-empty");
        }
        fci_str_list_free(&names);
    }
    return true;
}

bool try_exec_rustc(const fci_ccache_opts_t *opts,
                           const char *const *argv, size_t argc,
                           const char *const *exec_argv, size_t exec_argc,
                           uint64_t t_total,
                           fci_ccache_stats_t *st_local,
                           fci_status_t *rc_out,
                           fci_err_t *err) {
    /* Bail safely if Cargo build script OUT_DIR codegen is active */
    if (fci_getenv("OUT_DIR") != NULL) {
        return false;
    }

    const char  *src_file       = NULL;
    const char  *out_file       = NULL;
    const char  *out_dir        = NULL;
    const char  *crate_name     = NULL;
    const char  *crate_type     = NULL;
    const char  *extra_filename = "";
    const char  *sysroot_arg    = NULL;
    const char  *target_arg     = NULL;
    bool         wants_dep_info = false;
    bool         wants_metadata = false;
    bool         wants_link     = true;
    bool         saw_emit       = false;
    bool         has_debuginfo  = false;
    bool         json_stderr    = false;
    bool         bail           = false;

    const char **extern_paths = (const char **)calloc(argc + 1U, sizeof(const char *));
    size_t       extern_count = 0;
    const char  *dep_dirs[8];
    size_t       dep_dir_count = 0U;
    const char **norm_flags   = (const char **)calloc(argc + 1U, sizeof(const char *));
    size_t       flag_count   = 0;
    if (extern_paths == NULL || norm_flags == NULL) {
        free(extern_paths);
        free(norm_flags);
        return false;
    }

    for (size_t i = 1U; i < argc && !bail; ++i) {
        const char *a = argv[i];
        if (strcmp(a, "-") == 0 || strcmp(a, "-vV") == 0 || strcmp(a, "--version") == 0 ||
            strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0 ||
            strcmp(a, "--print") == 0 || strncmp(a, "--print=", 8U) == 0 ||
            strcmp(a, "--test") == 0) {
            bail = true;
        } else if (strcmp(a, "-g") == 0) {
            has_debuginfo            = true;
            norm_flags[flag_count++] = a;
        } else if (strcmp(a, "-o") == 0) {
            if (i + 1U >= argc) { bail = true; break; }
            out_file = argv[++i];
        } else if (strcmp(a, "--out-dir") == 0) {
            if (i + 1U >= argc) { bail = true; break; }
            out_dir = argv[++i];
        } else if (strncmp(a, "--out-dir=", 10U) == 0) {
            out_dir = a + 10;
        } else if (strcmp(a, "--crate-name") == 0) {
            if (i + 1U >= argc) { bail = true; break; }
            crate_name = argv[++i];
            norm_flags[flag_count++] = a;
            norm_flags[flag_count++] = crate_name;
        } else if (strncmp(a, "--crate-name=", 13U) == 0) {
            crate_name = a + 13;
            norm_flags[flag_count++] = a;
        } else if (strcmp(a, "--crate-type") == 0) {
            if (i + 1U >= argc) { bail = true; break; }
            if (crate_type != NULL) { bail = true; break; } /* multi crate-type */
            crate_type = argv[++i];
            norm_flags[flag_count++] = a;
            norm_flags[flag_count++] = crate_type;
        } else if (strncmp(a, "--crate-type=", 13U) == 0) {
            if (crate_type != NULL) { bail = true; break; }
            crate_type = a + 13;
            norm_flags[flag_count++] = a;
        } else if (strcmp(a, "--emit") == 0 || strncmp(a, "--emit=", 7U) == 0) {
            const char *eval = NULL;
            if (strcmp(a, "--emit") == 0) {
                if (i + 1U >= argc) { bail = true; break; }
                eval = argv[++i];
                norm_flags[flag_count++] = a;
                norm_flags[flag_count++] = eval;
            } else {
                eval = a + 7;
                norm_flags[flag_count++] = a;
            }
            saw_emit       = true;
            wants_dep_info = (strstr(eval, "dep-info") != NULL);
            wants_metadata = (strstr(eval, "metadata") != NULL);
            wants_link     = (strstr(eval, "link") != NULL);
            if (strstr(eval, "asm") != NULL || strstr(eval, "llvm") != NULL ||
                strstr(eval, "mir") != NULL || strstr(eval, "obj") != NULL) {
                bail = true;
            }
        } else if (strcmp(a, "-C") == 0 && i + 1U < argc) {
            const char *cval = argv[++i];
            if (strcmp(cval, "target-cpu=native") == 0 ||
                strncmp(cval, "incremental=", 12U) == 0 ||
                strncmp(cval, "split-debuginfo=", 16U) == 0 ||
                strncmp(cval, "link-arg=", 9U) == 0 ||
                strncmp(cval, "link-args=", 10U) == 0) {
                bail = true;
            } else if (strncmp(cval, "extra-filename=", 15U) == 0) {
                extra_filename = cval + 15;
            } else if (strncmp(cval, "debuginfo=", 10U) == 0 &&
                       strcmp(cval + 10, "0") != 0 && strcmp(cval + 10, "none") != 0) {
                has_debuginfo = true;
            }
            norm_flags[flag_count++] = a;
            norm_flags[flag_count++] = cval;
        } else if (strcmp(a, "-Ctarget-cpu=native") == 0 ||
                   strncmp(a, "-Cincremental=", 14U) == 0 ||
                   strncmp(a, "-Csplit-debuginfo=", 18U) == 0 ||
                   strncmp(a, "-Clink-arg=", 11U) == 0 ||
                   strncmp(a, "-Clink-args=", 12U) == 0) {
            bail = true;
        } else if (strncmp(a, "-L", 2U) == 0) {
            /* Cargo always passes `-L dependency=<target>/deps`, even when the
             * crate has no external crates. Rust dependencies that affect codegen
             * arrive through --extern and are content-hashed below; hash this
             * path as a key input instead of refusing every Cargo invocation.
             * Other -L kinds (native=, framework=) still bail because their
             * contents are not modeled. */
            const char *lval = a + 2;
            norm_flags[flag_count++] = a;
            if (lval[0] == '\0') {
                if (i + 1U >= argc) {
                    bail = true;
                    break;
                }
                lval = argv[++i];
                norm_flags[flag_count++] = lval;
            }
            if (strncmp(lval, "dependency=", 11U) != 0) {
                bail = true;
            } else if (lval[11] != '\0') {
                if (dep_dir_count >= sizeof(dep_dirs) / sizeof(dep_dirs[0])) {
                    bail = true;
                } else {
                    dep_dirs[dep_dir_count++] = lval + 11;
                }
            }
        } else if (strcmp(a, "-l") == 0 || strncmp(a, "-l", 2U) == 0 ||
                   a[0] == '@') {
            /* Native/search libraries and response files are not hashed here. */
            bail = true;
        } else if (strncmp(a, "-Cextra-filename=", 17U) == 0) {
            extra_filename = a + 17;
            norm_flags[flag_count++] = a;
        } else if (strncmp(a, "-Cdebuginfo=", 12U) == 0) {
            if (strcmp(a + 12, "0") != 0 && strcmp(a + 12, "none") != 0) {
                has_debuginfo = true;
            }
            norm_flags[flag_count++] = a;
        } else if (strcmp(a, "--extern") == 0 && i + 1U < argc) {
            const char *ev = argv[++i];
            const char *eq = strchr(ev, '=');
            if (eq != NULL && eq[1] != '\0') {
                extern_paths[extern_count++] = eq + 1;
            }
            norm_flags[flag_count++] = a;
            norm_flags[flag_count++] = ev;
        } else if (strncmp(a, "--extern=", 9U) == 0) {
            const char *eq = strchr(a + 9, '=');
            if (eq != NULL && eq[1] != '\0') {
                extern_paths[extern_count++] = eq + 1;
            }
            norm_flags[flag_count++] = a;
        } else if (strncmp(a, "--json=", 7U) == 0 ||
                   strcmp(a, "--error-format=json") == 0) {
            json_stderr              = true;
            norm_flags[flag_count++] = a;
        } else if (strcmp(a, "--sysroot") == 0) {
            if (i + 1U >= argc) { bail = true; break; }
            sysroot_arg              = argv[++i];
            norm_flags[flag_count++] = a;
            norm_flags[flag_count++] = sysroot_arg;
        } else if (strncmp(a, "--sysroot=", 10U) == 0 && a[10] != '\0') {
            sysroot_arg              = a + 10;
            norm_flags[flag_count++] = a;
        } else if (strcmp(a, "--target") == 0) {
            if (i + 1U >= argc) { bail = true; break; }
            target_arg               = argv[++i];
            norm_flags[flag_count++] = a;
            norm_flags[flag_count++] = target_arg;
        } else if (strncmp(a, "--target=", 9U) == 0 && a[9] != '\0') {
            target_arg               = a + 9;
            norm_flags[flag_count++] = a;
        } else if (a[0] == '-') {
            norm_flags[flag_count++] = a;
        } else if (has_ext(a, ".rs")) {
            if (src_file != NULL) { bail = true; } else { src_file = a; }
        } else {
            norm_flags[flag_count++] = a;
        }
    }

    char        out_buf[4][FCI_MAX_PATH];
    const char *out_ptrs[4];
    size_t      out_count = 0;

    if (!bail && out_file != NULL) {
        if (wants_dep_info || wants_metadata || !wants_link) {
            /* `-o <file>` combined with `--emit=dep-info`/`metadata` emits sidecars
             * whose names depend on the stem/out-dir; fall back to direct rustc. */
            bail = true;
        } else {
            out_ptrs[out_count++] = out_file;
        }
    } else if (!bail && out_dir != NULL && crate_name != NULL) {
        if (strcmp(crate_name, "build_script_build") == 0) {
            bail = true;
        } else if (crate_type != NULL &&
                   (strcmp(crate_type, "rlib") == 0 || strcmp(crate_type, "lib") == 0)) {
            if (wants_link) {
                char fname[256];
                (void)snprintf(fname, sizeof(fname), "lib%s%s.rlib", crate_name, extra_filename);
                if (fci_path_join(out_buf[out_count], sizeof(out_buf[0]), out_dir, fname) != FCI_OK) {
                    bail = true;
                } else {
                    out_ptrs[out_count] = out_buf[out_count];
                    out_count++;
                }
            }
            if (!bail && wants_metadata) {
                char mname[256];
                (void)snprintf(mname, sizeof(mname), "lib%s%s.rmeta", crate_name, extra_filename);
                if (fci_path_join(out_buf[out_count], sizeof(out_buf[0]), out_dir, mname) != FCI_OK) {
                    bail = true;
                } else {
                    out_ptrs[out_count] = out_buf[out_count];
                    out_count++;
                }
            }
            if (!bail && wants_dep_info) {
                char dfname[256];
                (void)snprintf(dfname, sizeof(dfname), "%s%s.d", crate_name, extra_filename);
                if (fci_path_join(out_buf[out_count], sizeof(out_buf[0]), out_dir, dfname) != FCI_OK) {
                    bail = true;
                } else {
                    out_ptrs[out_count] = out_buf[out_count];
                    out_count++;
                }
            }
        } else if (crate_type != NULL && strcmp(crate_type, "bin") == 0 && wants_link &&
                   !wants_metadata) {
#if defined(FCI_OS_WINDOWS)
            if (has_debuginfo) {
                bail = true; /* Windows bin + debuginfo emits sidecar .pdb */
            }
            const char *exe_ext = ".exe";
#else
            (void)has_debuginfo;
            const char *exe_ext = "";
#endif
            if (!bail) {
                char bname[256];
                (void)snprintf(bname, sizeof(bname), "%s%s%s", crate_name, extra_filename, exe_ext);
                if (fci_path_join(out_buf[out_count], sizeof(out_buf[0]), out_dir, bname) != FCI_OK) {
                    bail = true;
                } else {
                    out_ptrs[out_count] = out_buf[out_count];
                    out_count++;
                }
            }
            if (!bail && wants_dep_info) {
                char dfname[256];
                (void)snprintf(dfname, sizeof(dfname), "%s%s.d", crate_name, extra_filename);
                if (fci_path_join(out_buf[out_count], sizeof(out_buf[0]), out_dir, dfname) != FCI_OK) {
                    bail = true;
                } else {
                    out_ptrs[out_count] = out_buf[out_count];
                    out_count++;
                }
            }
        } else {
            bail = true;
        }
    } else if (saw_emit && !wants_link && !wants_metadata) {
        bail = true;
    }

    if (bail || src_file == NULL || out_count == 0) {
        free(extern_paths);
        free(norm_flags);
        return false;
    }

    const char *cdir = ccache_resolve_cache_dir(opts);
    fci_cas_t   cas;
    fci_err_t   cerr;
    fci_err_clear(&cerr);
    if (fci_cas_open(&cas, cdir, 1U, &cerr) != FCI_OK) {
        free(extern_paths);
        free(norm_flags);
        return false;
    }

    char scpath[FCI_MAX_PATH];
    fci_statcache_t *sc = NULL;
    if (fci_path_join(scpath, sizeof(scpath), cdir, "statcache.bin") == FCI_OK) {
        sc = fci_statcache_open(scpath);
        if (sc != NULL) {
            fci_statcache_set_verify(sc, ccache_resolve_verify_mode(opts));
        }
    }

    uint64_t t_scan = fci_now_ns();
    char cwd[FCI_MAX_PATH];
    if (fci_getcwd(cwd, sizeof(cwd), NULL) != FCI_OK) {
        cwd[0] = '\0';
    }

    const char *entries[1] = {src_file};
    fci_dep_scan_result_t dres;
    fci_err_clear(&cerr);
    fci_status_t dst = fci_dep_scan(FCI_LANG_RUST, cwd, entries, 1U, NULL, 0U,
                                    sc, false, &dres, &cerr);
    st_local->scan_ns        = fci_now_ns() - t_scan;
    st_local->headers_hashed = dres.files_scanned;
    if (dst != FCI_OK) {
        fci_dep_scan_result_free(&dres);
        fci_statcache_close(sc);
        free(extern_paths);
        free(norm_flags);
        return false;
    }

    fci_blake3_t h;
    fci_blake3_init(&h);
    hash_str(&h, "fastci-rustc-v3");
    hash_str(&h, fci_os_host_name());
    hash_str(&h, FCI_ARCH_NAME);
    hash_str(&h, fci_os_arch_name());
    hash_compiler_identity(&h, argv[0], cdir, "rustc");
    cc_hash_diag_and_codegen_env(&h);
    rustc_sysroot_hash(&h, argv[0], cdir, cwd, sysroot_arg);
    for (size_t i = 0; i < flag_count; ++i) {
        hash_str(&h, norm_flags[i]);
    }
    if (has_debuginfo) {
        hash_str(&h, "debug_cwd");
        hash_str(&h, cwd);
    }
    /* The cached dep-info and metadata embed the requested output paths. */
    hash_str(&h, "rust_out");
    hash_str(&h, out_file != NULL ? out_file : "");
    hash_str(&h, out_dir != NULL ? out_dir : "");
    for (size_t i = 0U; i < out_count; ++i) {
        hash_str(&h, out_ptrs[i]);
    }
    /* Hash relevant Cargo package metadata env vars (excluding volatile
     * CARGO_MAKEFLAGS / CARGO_HOME style values). */
    static const char *const k_cargo_env[] = {
        "CARGO_MANIFEST_DIR", "CARGO_BIN_NAME", "CARGO_PRIMARY_PACKAGE",
        "CARGO_PKG_VERSION", "CARGO_PKG_VERSION_MAJOR", "CARGO_PKG_VERSION_MINOR",
        "CARGO_PKG_VERSION_PATCH", "CARGO_PKG_VERSION_PRE", "CARGO_PKG_NAME",
        "CARGO_PKG_AUTHORS", "CARGO_PKG_DESCRIPTION", "CARGO_PKG_HOMEPAGE",
        "CARGO_PKG_REPOSITORY", "CARGO_PKG_LICENSE", "CARGO_PKG_LICENSE_FILE",
        "CARGO_PKG_RUST_VERSION", "CARGO_CRATE_NAME", "CARGO_ENCODED_RUSTFLAGS",
        "RUSTFLAGS", "RUSTC_WRAPPER", "RUSTC_WORKSPACE_WRAPPER"
    };
    for (size_t i = 0; i < sizeof(k_cargo_env) / sizeof(k_cargo_env[0]); ++i) {
        const char *ev      = fci_getenv(k_cargo_env[i]);
        uint8_t     present = (ev != NULL) ? 1U : 0U;
        hash_str(&h, k_cargo_env[i]);
        fci_blake3_update(&h, &present, 1U);
        if (ev != NULL) {
            hash_str(&h, ev);
        }
    }
    /* Hash all --extern dependency crates via statcache */
    bool ext_ok = true;
    if (target_arg != NULL && target_arg[0] != '\0' &&
        !rustc_hash_target_input(&h, sc, cwd, target_arg)) {
        ext_ok = false;
    }
    for (size_t i = 0; i < extern_count; ++i) {
        fci_digest_t edig;
        fci_status_t est = (sc != NULL)
                           ? fci_statcache_hash_file(sc, extern_paths[i], &edig, NULL, NULL, NULL)
                           : fci_blake3_file(extern_paths[i], &edig, NULL, NULL);
        if (est != FCI_OK) {
            ext_ok = false;
            break;
        }
        fci_blake3_update(&h, edig.bytes, 32U);
    }
    fci_blake3_update(&h, dres.combined_digest.bytes, 32U);
    const bool rust_deps_ok = !dres.rust_env_opaque && !dres.has_opaque_dep;
    if (rust_deps_ok) {
        fci_str_list_sort(&dres.rust_env_names);
        hash_str(&h, "rust_env_deps_v1");
        for (size_t i = 0U; i < dres.rust_env_names.count; ++i) {
            const char *name = dres.rust_env_names.paths[i];
            const char *val  = fci_getenv(name);
            uint8_t     present = (val != NULL) ? 1U : 0U;
            hash_str(&h, name);
            fci_blake3_update(&h, &present, 1U);
            if (val != NULL) hash_str(&h, val);
        }
    }
    fci_dep_scan_result_free(&dres);
    if (!rust_deps_ok || !rustc_hash_dep_native_libs(&h, sc, dep_dirs, dep_dir_count)) {
        if (sc != NULL) {
            (void)fci_statcache_flush(sc, NULL);
            fci_statcache_close(sc);
        }
        free(extern_paths);
        free(norm_flags);
        return false;
    }
    free(extern_paths);
    free(norm_flags);

    if (sc != NULL) {
        (void)fci_statcache_flush(sc, NULL);
        fci_statcache_close(sc);
    }
    if (!ext_ok) {
        return false;
    }

    fci_digest_t key;
    fci_blake3_final(&h, &key);
    st_local->cacheable = true;
    *rc_out = exec_with_blob_cache(opts, exec_argv, exec_argc, "rustc", src_file,
                                   out_ptrs, out_count, NULL, false, json_stderr,
                                   &key, &cas, t_total, st_local, err);
    return true;
}

