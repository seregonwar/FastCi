/* FastCi - Compiler default include dirs, toolchain overrides and toolset identity.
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

/* ---- Default compiler include directories ----
 * The dependency scanner only knows explicit -I/-isystem/env paths. Headers in
 * the driver's own default list (sysroot, libstdc++, SDK) were invisible, so
 * editing one of them could restore a stale object. Ask the driver once per
 * toolchain/dialect/search flags and cache the list under <cache>/incdirs. */

static bool cc_driver_basename_is(const char *path, const char *name) {
    if (path == NULL || name == NULL) return false;
    const char *base = path;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    size_t blen = strlen(base);
    if (blen > 4U && cc_ascii_ieq(base + blen - 4U, ".exe")) {
        blen -= 4U;
    }
    size_t nlen = strlen(name);
    if (blen != nlen) return false;
    for (size_t i = 0U; i < nlen; ++i) {
        char c = base[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + ('a' - 'A'));
        if (c != name[i]) return false;
    }
    return true;
}

static void cc_incdirs_collect_args(const char *const *parse_argv, size_t parse_argc,
                                    const char **args, size_t *count) {
    size_t n = *count;
    for (size_t i = 1U; i < parse_argc; ++i) {
        const char *a = parse_argv[i];
        /* `zig cc` / `zig c++` require the language subcommand before flags in
         * every driver probe; without it the probe inspects the wrong driver
         * or fails, dropping Zig's implicit include directories from the key. */
        if (i == 1U && (strcmp(a, "cc") == 0 || strcmp(a, "c++") == 0) &&
            cc_driver_basename_is(parse_argv[0], "zig")) {
            args[n++] = a;
            continue;
        }
        if (strcmp(a, "-B") == 0 || strcmp(a, "--sysroot") == 0 ||
            strcmp(a, "-isysroot") == 0 || strcmp(a, "-target") == 0 ||
            strcmp(a, "--target") == 0 || strcmp(a, "--gcc-toolchain") == 0 ||
            strcmp(a, "-resource-dir") == 0 || strcmp(a, "-arch") == 0 ||
            strcmp(a, "-stdlib") == 0) {
            args[n++] = a;
            if (i + 1U < parse_argc) {
                args[n++] = parse_argv[++i];
            }
            continue;
        }
        if (strcmp(a, "-m32") == 0 || strcmp(a, "-m64") == 0 ||
            strcmp(a, "-mx32") == 0 || strcmp(a, "-m16") == 0 ||
            strcmp(a, "-nostdinc") == 0 || strcmp(a, "-nostdinc++") == 0 ||
            (strncmp(a, "-B", 2U) == 0 && a[2] != '\0') ||
            strncmp(a, "--sysroot=", 10U) == 0 ||
            (strncmp(a, "-isysroot", 9U) == 0 && a[9] != '\0') ||
            strncmp(a, "--target=", 9U) == 0 ||
            strncmp(a, "--gcc-toolchain=", 16U) == 0 ||
            (strncmp(a, "-resource-dir", 13U) == 0 && a[13] != '\0') ||
            strncmp(a, "-stdlib=", 8U) == 0) {
            args[n++] = a;
        }
    }
    *count = n;
}

static bool cc_incdirs_parse(const char *text, size_t len, cc_pathvec_t *out) {
    const char *p   = text;
    const char *end = text + len;
    bool        in_list = false;
    static const char begin_marker[] = "#include <...> search starts here:";
    static const char end_marker[]   = "End of search list.";
    static const char fw_suffix[]    = " (framework directory)";
    while (p < end) {
        const char *nl   = (const char *)memchr(p, '\n', (size_t)(end - p));
        const char *stop = nl != NULL ? nl : end;
        const char *s    = p;
        while (s < stop && (*s == ' ' || *s == '\t')) s++;
        const char *e = stop;
        while (e > s && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t')) e--;
        if (!in_list) {
            size_t blen = sizeof(begin_marker) - 1U;
            if ((size_t)(e - s) >= blen && memcmp(s, begin_marker, blen) == 0) {
                in_list = true;
            }
        } else {
            size_t elen = sizeof(end_marker) - 1U;
            if ((size_t)(e - s) >= elen && memcmp(s, end_marker, elen) == 0) {
                break;
            }
            size_t flen = sizeof(fw_suffix) - 1U;
            if ((size_t)(e - s) > flen && memcmp(e - flen, fw_suffix, flen) == 0) {
                e -= flen;
            }
            if (e > s && !cc_pathvec_push(out, s, (size_t)(e - s))) {
                return false;
            }
        }
        p = nl != NULL ? nl + 1 : end;
    }
    return out->count > 0U;
}

bool cc_implicit_incdirs(const char *const *parse_argv, size_t parse_argc,
                                cc_dialect_t dialect,
                                const char *cdir, const cc_compiler_info_t *cinfo,
                                cc_pathvec_t *out) {
    if (cdir == NULL || cdir[0] == '\0' || parse_argc < 2U) {
        return false;
    }
    cc_compiler_info_t local;
    const cc_compiler_info_t *ci = cinfo;
    if (ci == NULL) {
        cc_compiler_info_resolve(parse_argv[0], &local);
        ci = &local;
    }
    if (!ci->valid) {
        return false;
    }
    const char *resolved = ci->path;

    const char *xlang   = dialect == CC_DIALECT_CPP    ? "c++"
                          : dialect == CC_DIALECT_OBJC ? "objective-c"
                          : dialect == CC_DIALECT_OBJCPP ? "objective-c++"
                                                         : "c";

    const char **args = (const char **)calloc(parse_argc + 8U, sizeof(const char *));
    if (args == NULL) {
        return false;
    }
    size_t n = 0U;
    args[n++] = resolved;
    cc_incdirs_collect_args(parse_argv, parse_argc, args, &n);

    fci_blake3_t kh;
    fci_blake3_init(&kh);
    hash_str(&kh, "fastci-incdirs-v1");
    hash_str(&kh, resolved);
    if (ci->has_stat) {
        uint8_t meta[16];
        fci_store_le64(meta, ci->st.size);
        fci_store_le64(meta + 8U, (uint64_t)ci->st.mtime_ns);
        fci_blake3_update(&kh, meta, 16U);
    }
    hash_str(&kh, xlang);
    for (size_t i = 1U; i < n; ++i) {
        hash_str(&kh, args[i]);
    }
    static const char *const k_env[] = {
        "CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "OBJC_INCLUDE_PATH",
        "OBJCPLUS_INCLUDE_PATH", "GCC_EXEC_PREFIX", "COMPILER_PATH", "SDKROOT",
        "DEVELOPER_DIR", "MACOSX_DEPLOYMENT_TARGET"
    };
    for (size_t i = 0U; i < sizeof(k_env) / sizeof(k_env[0]); ++i) {
        const char *ev = fci_getenv(k_env[i]);
        hash_str(&kh, k_env[i]);
        hash_str(&kh, ev != NULL ? ev : "");
    }
    fci_digest_t kdig;
    fci_blake3_final(&kh, &kdig);
    char khex[65];
    fci_digest_to_hex(&kdig, khex);

    char idir[FCI_MAX_PATH];
    char ipath[FCI_MAX_PATH + 96U];
    bool have_path = false;
    if (fci_path_join(idir, sizeof(idir), cdir, "incdirs") == FCI_OK) {
        int pn = snprintf(ipath, sizeof(ipath), "%s/%s", idir, khex);
        have_path = (pn > 0 && (size_t)pn < sizeof(ipath) && !fci_path_has_parent_ref(ipath));
    }
    if (have_path && cc_pathvec_load(ipath, out)) {
        free(args);
        return true;
    }

    fci_file_lock_t inc_lock;
    memset(&inc_lock, 0, sizeof(inc_lock));
    if (have_path) {
        char lpath[FCI_MAX_PATH + 104U];
        int ln = snprintf(lpath, sizeof(lpath), "%s.lock", ipath);
        if (ln > 0 && (size_t)ln < sizeof(lpath) && !fci_path_has_parent_ref(lpath)) {
            (void)fci_file_lock_acquire(lpath, &inc_lock);
            if (cc_pathvec_load(ipath, out)) {
                fci_file_lock_release(&inc_lock);
                free(args);
                return true;
            }
        }
    }

    char empty[FCI_MAX_PATH];
    if (fci_path_join(empty, sizeof(empty), cdir, "probe-empty.c") != FCI_OK) {
        fci_file_lock_release(&inc_lock);
        free(args);
        return false;
    }
    (void)fci_mkdir_p(cdir, NULL);
    if (!fci_file_exists(empty)) {
        (void)fci_write_file_atomic(empty, "\n", 1U, 0644U, NULL);
    }

    args[n++] = "-E";
    args[n++] = "-v";
    args[n++] = "-x";
    args[n++] = xlang;
    args[n++] = empty;
    args[n]   = NULL;

    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = args;
    spec.argc             = n;
    spec.timeout_ms       = 5000U;
    spec.max_output_bytes = 256U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool probed = false;
    bool ok     = false;
    if (fci_proc_run(&spec, &res, NULL) == FCI_OK && !res.timed_out &&
        res.exit_code == 0 && res.stderr_buf != NULL && res.stderr_len > 0U) {
        probed = true;
        ok     = cc_incdirs_parse(res.stderr_buf, res.stderr_len, out);
    }
    if (probed && ok && have_path) {
        (void)cc_pathvec_save(ipath, out);
    }
    fci_proc_result_free(&res);
    fci_file_lock_release(&inc_lock);
    free(args);
    return ok;
}

/* ---- Toolchain overrides selected by -B / COMPILER_PATH ----
 * GCC/Clang look up cc1, as and ld under those prefixes. A binutils or
 * compiler-internal update can change code generation while the driver binary
 * (the only tool in the compiler identity) stays the same. Hash the metadata of
 * the candidates that actually exist, without reading multi-megabyte cc1 files. */
static void hash_toolchain_prefix(fci_blake3_t *h, const char *prefix) {
    static const char *const k_tools[] = {"as", "ld", "cc1", "cc1plus", "collect2"};
    if (prefix == NULL || prefix[0] == '\0') {
        return;
    }
    size_t plen = strlen(prefix);
    for (size_t i = 0U; i < sizeof(k_tools) / sizeof(k_tools[0]); ++i) {
        char path[FCI_MAX_PATH];
        int  n;
        if (prefix[plen - 1U] == '/' || prefix[plen - 1U] == '\\') {
            n = snprintf(path, sizeof(path), "%s%s", prefix, k_tools[i]);
        } else {
            n = snprintf(path, sizeof(path), "%s/%s", prefix, k_tools[i]);
        }
        if (n <= 0 || (size_t)n >= sizeof(path)) {
            continue;
        }
        fci_stat_t st;
        if (fci_stat(path, &st) != FCI_OK || !st.exists || st.is_dir) {
            continue;
        }
        hash_str(h, "tool");
        hash_str(h, k_tools[i]);
        uint8_t meta[16];
        fci_store_le64(meta, st.size);
        fci_store_le64(meta + 8U, (uint64_t)st.mtime_ns);
        fci_blake3_update(h, meta, 16U);
    }
}

void hash_toolchain_overrides(fci_blake3_t *h, const char *const *argv, size_t argc) {
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        if (strncmp(a, "-B", 2U) != 0) {
            continue;
        }
        if (a[2] != '\0') {
            hash_toolchain_prefix(h, a + 2);
        } else if (i + 1U < argc) {
            hash_toolchain_prefix(h, argv[++i]);
        }
    }
    const char *cp = fci_getenv("COMPILER_PATH");
#if defined(FCI_OS_WINDOWS)
    const char sep = ';';
#else
    const char sep = ':';
#endif
    while (cp != NULL && *cp != '\0') {
        const char *end = strchr(cp, sep);
        size_t      len = end != NULL ? (size_t)(end - cp) : strlen(cp);
        if (len > 0U && len < FCI_MAX_PATH) {
            char dir[FCI_MAX_PATH];
            memcpy(dir, cp, len);
            dir[len] = '\0';
            hash_toolchain_prefix(h, dir);
        }
        cp = end != NULL ? end + 1 : NULL;
    }
    const char *gep = fci_getenv("GCC_EXEC_PREFIX");
    if (gep != NULL && gep[0] != '\0') {
        hash_str(h, "GCC_EXEC_PREFIX");
        hash_str(h, gep);
        hash_toolchain_prefix(h, gep);
    }
}

/* ---- Default compiler tools (cc1/as/ld/liblto_plugin) ----
 * The compiler identity hashes the driver only, but GCC resolves cc1/as/ld and
 * the LTO plugin from its install/exec prefixes. Resolve them once per
 * compiler/search-flags and cache the paths under <cache>/toolchains, then stat
 * the tools on every compile/link so in-place binutils or cc1 updates change
 * the key. */

static const char *const k_cc_tool_names[CC_TOOL_COUNT] = {
    "cc1", "cc1plus", "as", "ld", "collect2", "lto1", "liblto_plugin"
};

static bool cc_tool_resolve(const char *raw, char *out, size_t out_cap) {
    size_t len = strlen(raw);
    while (len > 0U) {
        char c = raw[len - 1U];
        if (c != '\n' && c != '\r' && c != ' ' && c != '\t') break;
        len--;
    }
    if (len == 0U || len >= out_cap) {
        return false;
    }
    char tmp[FCI_MAX_PATH];
    memcpy(tmp, raw, len);
    tmp[len] = '\0';
    if (strchr(tmp, '/') != NULL || strchr(tmp, '\\') != NULL ||
        (len >= 2U && tmp[1] == ':')) {
        memcpy(out, tmp, len + 1U);
        return true;
    }
    const char *path = fci_getenv("PATH");
#if defined(FCI_OS_WINDOWS)
    const char sep = ';';
#else
    const char sep = ':';
#endif
    while (path != NULL && *path != '\0') {
        const char *end = strchr(path, sep);
        size_t      dlen = end != NULL ? (size_t)(end - path) : strlen(path);
        if (dlen > 0U && dlen < FCI_MAX_PATH) {
            char dir[FCI_MAX_PATH];
            memcpy(dir, path, dlen);
            dir[dlen] = '\0';
            char candidate[FCI_MAX_PATH];
            if (fci_path_join(candidate, sizeof(candidate), dir, tmp) == FCI_OK) {
                fci_stat_t st;
                if (fci_stat(candidate, &st) == FCI_OK && st.exists && !st.is_dir) {
                    memcpy(out, candidate, strlen(candidate) + 1U);
                    return true;
                }
            }
#if defined(FCI_OS_WINDOWS)
            if (strchr(tmp, '.') == NULL) {
                char exe[FCI_MAX_PATH];
                int en = snprintf(exe, sizeof(exe), "%s.exe", tmp);
                if (en > 0 && (size_t)en < sizeof(exe) &&
                    fci_path_join(candidate, sizeof(candidate), dir, exe) == FCI_OK) {
                    fci_stat_t st;
                    if (fci_stat(candidate, &st) == FCI_OK && st.exists && !st.is_dir) {
                        memcpy(out, candidate, strlen(candidate) + 1U);
                        return true;
                    }
                }
            }
#endif
        }
        path = end != NULL ? end + 1 : NULL;
    }
    return false;
}

static bool cc_tool_find_in_dirs(const char *dir_list, const char *name,
                                 char *out, size_t out_cap) {
    if (dir_list == NULL || dir_list[0] == '\0' || name == NULL || name[0] == '\0') {
        return false;
    }
#if defined(FCI_OS_WINDOWS)
    const char sep = ';';
#else
    const char sep = ':';
#endif
    const char *p = dir_list;
    if (*p == '=') {
        p++;
    }
    while (*p != '\0') {
        const char *end  = strchr(p, sep);
        size_t      dlen = end != NULL ? (size_t)(end - p) : strlen(p);
        while (dlen > 0U && (p[dlen - 1U] == '\r' || p[dlen - 1U] == '\n' ||
                             p[dlen - 1U] == ' ' || p[dlen - 1U] == '\t')) {
            dlen--;
        }
        if (dlen > 0U && dlen < FCI_MAX_PATH) {
            char dir[FCI_MAX_PATH];
            memcpy(dir, p, dlen);
            dir[dlen] = '\0';
            char cand[FCI_MAX_PATH];
            if (fci_path_join(cand, sizeof(cand), dir, name) == FCI_OK) {
                fci_stat_t st;
                if (fci_stat(cand, &st) == FCI_OK && st.exists && !st.is_dir) {
                    size_t clen = strlen(cand);
                    if (clen + 1U <= out_cap) {
                        memcpy(out, cand, clen + 1U);
                        return true;
                    }
                }
            }
#if defined(FCI_OS_WINDOWS)
            if (strchr(name, '.') == NULL) {
                char exe[FCI_MAX_PATH];
                int en = snprintf(exe, sizeof(exe), "%s.exe", name);
                if (en > 0 && (size_t)en < sizeof(exe) &&
                    fci_path_join(cand, sizeof(cand), dir, exe) == FCI_OK) {
                    fci_stat_t st;
                    if (fci_stat(cand, &st) == FCI_OK && st.exists && !st.is_dir) {
                        size_t clen = strlen(cand);
                        if (clen + 1U <= out_cap) {
                            memcpy(out, cand, clen + 1U);
                            return true;
                        }
                    }
                }
            }
#endif
        }
        if (end == NULL) {
            break;
        }
        p = end + 1;
    }
    return false;
}

static bool cc_toolset_load_cache(const char *tpath,
                                  char paths[CC_TOOL_COUNT][FCI_MAX_PATH]) {
    uint8_t *data = NULL;
    size_t   len  = 0U;
    bool     loaded = false;
    if (fci_read_file(tpath, CC_TOOL_COUNT * FCI_MAX_PATH, &data, &len, NULL) == FCI_OK &&
        data != NULL) {
        size_t pos = 0U;
        loaded = true;
        for (size_t i = 0U; i < CC_TOOL_COUNT; ++i) {
            size_t end = pos;
            while (end < len && data[end] != '\0') end++;
            if (end >= len) { loaded = false; break; }
            size_t plen = end - pos;
            if (plen >= FCI_MAX_PATH) { loaded = false; break; }
            memcpy(paths[i], data + pos, plen);
            paths[i][plen] = '\0';
            pos = end + 1U;
        }
        if (loaded && pos != len) {
            loaded = false;
        }
    }
    free(data);
    return loaded;
}

bool cc_toolset_get(const char *const *parse_argv, size_t parse_argc,
                           const char *cdir, const cc_compiler_info_t *cinfo,
                           cc_toolset_t *out) {
    memset(out, 0, sizeof(*out));
    if (cdir == NULL || cdir[0] == '\0' || parse_argc < 1U) {
        return false;
    }
    cc_compiler_info_t local;
    const cc_compiler_info_t *ci = cinfo;
    if (ci == NULL) {
        cc_compiler_info_resolve(parse_argv[0], &local);
        ci = &local;
    }
    if (!ci->valid) {
        return false;
    }
    const char *resolved = ci->path;
    const char **args = (const char **)calloc(parse_argc + 8U, sizeof(const char *));
    if (args == NULL) {
        return false;
    }
    size_t n = 0U;
    args[n++] = resolved;
    cc_incdirs_collect_args(parse_argv, parse_argc, args, &n);

    fci_blake3_t kh;
    fci_blake3_init(&kh);
    hash_str(&kh, "fastci-tools-v4");
    hash_str(&kh, resolved);
    if (ci->has_stat) {
        uint8_t meta[16];
        fci_store_le64(meta, ci->st.size);
        fci_store_le64(meta + 8U, (uint64_t)ci->st.mtime_ns);
        fci_blake3_update(&kh, meta, 16U);
    }
    for (size_t i = 1U; i < n; ++i) {
        hash_str(&kh, args[i]);
    }
    /* PATH participates in sub-tool lookup (cc1/as/ld fallbacks in
     * cc_tool_resolve and the driver's own program search): switching PATH to
     * a directory with a different as/ld must re-probe and invalidate the key. */
    static const char *const k_env[] = {"COMPILER_PATH", "GCC_EXEC_PREFIX", "PATH"};
    for (size_t i = 0U; i < sizeof(k_env) / sizeof(k_env[0]); ++i) {
        const char *ev = fci_getenv(k_env[i]);
        hash_str(&kh, k_env[i]);
        hash_str(&kh, ev != NULL ? ev : "");
    }
    fci_digest_t kdig;
    fci_blake3_final(&kh, &kdig);
    char khex[65];
    fci_digest_to_hex(&kdig, khex);

    char tdir[FCI_MAX_PATH];
    char tpath[FCI_MAX_PATH + 96U];
    bool have_path = false;
    if (fci_path_join(tdir, sizeof(tdir), cdir, "toolchains") == FCI_OK) {
        int pn = snprintf(tpath, sizeof(tpath), "%s/%s.tools", tdir, khex);
        have_path = (pn > 0 && (size_t)pn < sizeof(tpath) && !fci_path_has_parent_ref(tpath));
    }
    char paths[CC_TOOL_COUNT][FCI_MAX_PATH];
    memset(paths, 0, sizeof(paths));
    bool loaded = have_path && cc_toolset_load_cache(tpath, paths);
    if (!loaded) {
        fci_file_lock_t tlock;
        memset(&tlock, 0, sizeof(tlock));
        if (have_path) {
            char lpath[FCI_MAX_PATH + 104U];
            int ln = snprintf(lpath, sizeof(lpath), "%s.lock", tpath);
            if (ln > 0 && (size_t)ln < sizeof(lpath) && !fci_path_has_parent_ref(lpath)) {
                (void)fci_file_lock_acquire(lpath, &tlock);
                loaded = cc_toolset_load_cache(tpath, paths);
            }
        }
        if (!loaded) {
            /* Single -print-search-dirs invocation replaces 7 sequential
             * -print-prog-name / -print-file-name subprocess spawns. */
            (void)fci_mkdir_p(tdir, NULL);
            args[n]      = "-print-search-dirs";
            args[n + 1U] = NULL;
            fci_proc_spec_t spec;
            memset(&spec, 0, sizeof(spec));
            spec.argv             = args;
            spec.argc             = n + 1U;
            spec.timeout_ms       = 5000U;
            spec.max_output_bytes = 65536U;
            fci_proc_result_t res;
            memset(&res, 0, sizeof(res));
            char *prog_dirs = NULL;
            char *lib_dirs  = NULL;
            if (fci_proc_run(&spec, &res, NULL) == FCI_OK && !res.timed_out &&
                res.exit_code == 0 && res.stdout_buf != NULL && res.stdout_len > 0U) {
                size_t pos = 0U;
                while (pos < res.stdout_len) {
                    size_t end = pos;
                    while (end < res.stdout_len && res.stdout_buf[end] != '\n') {
                        end++;
                    }
                    size_t llen = end - pos;
                    while (llen > 0U && res.stdout_buf[pos + llen - 1U] == '\r') {
                        llen--;
                    }
                    const char *line = res.stdout_buf + pos;
                    if (llen > 10U && memcmp(line, "programs: ", 10U) == 0 && prog_dirs == NULL) {
                        prog_dirs = (char *)malloc(llen - 10U + 1U);
                        if (prog_dirs != NULL) {
                            memcpy(prog_dirs, line + 10U, llen - 10U);
                            prog_dirs[llen - 10U] = '\0';
                        }
                    } else if (llen > 11U && memcmp(line, "libraries: ", 11U) == 0 && lib_dirs == NULL) {
                        lib_dirs = (char *)malloc(llen - 11U + 1U);
                        if (lib_dirs != NULL) {
                            memcpy(lib_dirs, line + 11U, llen - 11U);
                            lib_dirs[llen - 11U] = '\0';
                        }
                    }
                    pos = (end < res.stdout_len) ? (end + 1U) : res.stdout_len;
                }
            }
            fci_proc_result_free(&res);

            static const char *const k_tool_files[CC_TOOL_COUNT] = {
                "cc1", "cc1plus", "as", "ld", "collect2", "lto1", "liblto_plugin.so"
            };
            for (size_t i = 0U; i < CC_TOOL_COUNT; ++i) {
                bool found = false;
                if (i == 6U) {
                    found = cc_tool_find_in_dirs(prog_dirs, k_tool_files[i], paths[i], sizeof(paths[i])) ||
                            cc_tool_find_in_dirs(lib_dirs,  k_tool_files[i], paths[i], sizeof(paths[i]));
                } else {
                    found = cc_tool_find_in_dirs(prog_dirs, k_tool_files[i], paths[i], sizeof(paths[i]));
                    if (!found && (i == 2U || i == 3U)) {
                        found = cc_tool_resolve(k_tool_files[i], paths[i], sizeof(paths[i]));
                    }
                }
                (void)found;
            }
            free(prog_dirs);
            free(lib_dirs);

            if (have_path) {
                char *blob = (char *)calloc(1U, CC_TOOL_COUNT * FCI_MAX_PATH);
                if (blob != NULL) {
                    size_t off = 0U;
                    for (size_t i = 0U; i < CC_TOOL_COUNT; ++i) {
                        size_t plen = strlen(paths[i]);
                        memcpy(blob + off, paths[i], plen + 1U);
                        off += plen + 1U;
                    }
                    (void)fci_write_file_atomic(tpath, blob, off, 0644U, NULL);
                    free(blob);
                }
            }
        }
        fci_file_lock_release(&tlock);
    }

    for (size_t i = 0U; i < CC_TOOL_COUNT; ++i) {
        if (paths[i][0] == '\0') continue;
        fci_stat_t st;
        if (fci_stat(paths[i], &st) == FCI_OK && st.exists && !st.is_dir) {
            memcpy(out->tools[i].path, paths[i], strlen(paths[i]) + 1U);
            out->tools[i].size     = st.size;
            out->tools[i].mtime_ns = st.mtime_ns;
            out->tools[i].valid    = true;
        }
    }
    free(args);
    return true;
}

void cc_toolset_hash(fci_blake3_t *h, const cc_toolset_t *ts) {
    hash_str(h, "toolset");
    for (size_t i = 0U; i < CC_TOOL_COUNT; ++i) {
        hash_str(h, k_cc_tool_names[i]);
        if (!ts->tools[i].valid) {
            hash_str(h, "absent");
            continue;
        }
        hash_str(h, ts->tools[i].path);
        uint8_t meta[16];
        fci_store_le64(meta, ts->tools[i].size);
        fci_store_le64(meta + 8U, (uint64_t)ts->tools[i].mtime_ns);
        fci_blake3_update(h, meta, 16U);
    }
}

