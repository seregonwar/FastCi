/* FastCi - Content-addressed multi-language compiler cache wrapper
 * (`fastci cc` / `fastci wrap` / `RUSTC_WRAPPER`).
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
static bool cc_win_find_pattern(const char *dir, const wchar_t *suffix,
                                fci_win_wstr_t *out) {
    fci_win_wstr_t wd;
    if (!fci_win_wpath_from_utf8(dir, &wd)) {
        return false;
    }
    size_t wl = wcslen(wd.ptr);
    size_t sl = wcslen(suffix);
    if (wl > 0U && wd.ptr[wl - 1U] == L'\\' && sl > 0U && suffix[0] == L'\\') {
        suffix++;
        sl--;
    }
    if (!fci_win_wstr_alloc(out, wl + sl + 1U)) {
        fci_win_wstr_free(&wd);
        return false;
    }
    memcpy(out->ptr, wd.ptr, wl * sizeof(wchar_t));
    memcpy(out->ptr + wl, suffix, (sl + 1U) * sizeof(wchar_t));
    fci_win_wstr_free(&wd);
    return true;
}
#else
#  include <dirent.h>
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

static bool cc_ascii_ieq(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool cc_ascii_istarts(const char *s, const char *prefix) {
    while (*prefix != '\0') {
        if (*s == '\0' || tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) {
            return false;
        }
        s++;
        prefix++;
    }
    return true;
}

/* Compiler options that read extra files whose contents are not part of the
 * command line: linker specs, compiler plugins, PGO/sample profiles, Clang
 * config files and sanitizer ignore lists. Any change in those files changes
 * the output while the key stays the same, so compile directly until the
 * inputs are modeled. Exact forms and `=` forms are both covered. */
static bool cc_flag_reads_unmodeled_file(const char *a) {
    static const char *const k_exact[] = {
        "-specs", "--specs", "-fplugin", "-fpass-plugin", "-fauto-profile", "-wrapper",
        "-fprofile-instr-use", "-fprofile-sample-use",
        "-fprofile-remapping-file", "-fprofile-list",
        "-fbranch-probabilities", "-fvpt",
        "-fsanitize-blacklist", "-fsanitize-ignorelist",
        "-fsanitize-coverage-allowlist", "-fsanitize-coverage-ignorelist",
        "-fxray-attr-list", "-fxray-always-instrument", "-fxray-never-instrument",
        "-fthinlto-index", "-fembed-bitcode", "-fembed-bitcode-marker",
        "-frandomize-layout-seed-file", "-ivfsoverlay",
        "--config"
    };
    static const char *const k_prefix[] = {
        "-specs=", "--specs=", "-fplugin=", "-fpass-plugin=", "-fauto-profile=",
        "-fprofile-use=", "-fprofile-instr-use=", "-fprofile-sample-use=",
        "-fprofile-remapping-file=", "-fprofile-list=",
        "-fprofile-exclude-files=", "-fprofile-filter-files=",
        "-fsanitize-blacklist=", "-fsanitize-ignorelist=",
        "-fsanitize-coverage-allowlist=", "-fsanitize-coverage-ignorelist=",
        "-fxray-attr-list=", "-fxray-always-instrument=", "-fxray-never-instrument=",
        "-fthinlto-index=", "-fembed-bitcode=", "-frandomize-layout-seed-file=",
        "-ivfsoverlay=", "--config="
    };
    for (size_t i = 0U; i < sizeof(k_exact) / sizeof(k_exact[0]); ++i) {
        if (strcmp(a, k_exact[i]) == 0) return true;
    }
    for (size_t i = 0U; i < sizeof(k_prefix) / sizeof(k_prefix[0]); ++i) {
        if (strncmp(a, k_prefix[i], strlen(k_prefix[i])) == 0) return true;
    }
    return false;
}

static bool cc_env_nonempty(const char *name) {
    const char *v = fci_getenv(name);
    return v != NULL && v[0] != '\0';
}

/* cl.exe also reads options from CL and _CL_; they can add defines, include
 * paths, forced includes and side outputs outside our parsing. */
static bool cc_msvc_cl_env(void) {
    return cc_env_nonempty("CL") || cc_env_nonempty("_CL_");
}

/* Compiler options that make debug info embed the working directory
 * (DW_AT_comp_dir) and therefore belong in the compile key alongside cwd. */
static bool cc_debug_info_requested(const char *const *argv, size_t argc, bool is_msvc) {
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        if (is_msvc) {
            if (cc_ascii_ieq(a, "/Z7") || cc_ascii_ieq(a, "-Z7") ||
                cc_ascii_ieq(a, "/Zi") || cc_ascii_ieq(a, "-Zi") ||
                cc_ascii_ieq(a, "/ZI") || cc_ascii_ieq(a, "-ZI")) {
                return true;
            }
        } else {
            if (strcmp(a, "-g0") == 0) {
                continue;
            }
            if (strncmp(a, "-g", 2U) == 0) {
                return true;
            }
        }
    }
    return false;
}

/* -frecord-command-line / -frecord-gcc-switches (object section) and
 * -grecord-command-line / -grecord-gcc-switches (DW_AT_producer) store the
 * driver command line, -o included, in the object. Last option wins. */
static bool cc_records_command_line(const char *const *argv, size_t argc, bool is_msvc) {
    bool on = false;
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        if (is_msvc && (cc_ascii_istarts(a, "/clang:") || cc_ascii_istarts(a, "-clang:"))) {
            a += 7;
        }
        if (strcmp(a, "-frecord-command-line") == 0 || strcmp(a, "-frecord-gcc-switches") == 0 ||
            strcmp(a, "-grecord-command-line") == 0 || strcmp(a, "-grecord-gcc-switches") == 0) {
            on = true;
        } else if (strcmp(a, "-fno-record-command-line") == 0 ||
                   strcmp(a, "-fno-record-gcc-switches") == 0 ||
                   strcmp(a, "-gno-record-command-line") == 0 ||
                   strcmp(a, "-gno-record-gcc-switches") == 0) {
            on = false;
        }
    }
    return on;
}

/* Clang header maps: with the Xcode generator -I/-iquote may name a .hmap file
 * instead of a directory. The scanner does not read header maps, so includes
 * they resolve would be missing from the key. */
static bool cc_is_header_map(const char *dir) {
    if (dir == NULL || dir[0] == '\0') {
        return false;
    }
    size_t n = strlen(dir);
    if (n >= 5U && cc_ascii_ieq(dir + n - 5U, ".hmap")) {
        return true;
    }
    fci_stat_t st;
    memset(&st, 0, sizeof(st));
    return fci_stat(dir, &st) == FCI_OK && st.exists && !st.is_dir;
}

static bool cc_any_header_map(const char *const *dirs, size_t count) {
    for (size_t i = 0U; i < count; ++i) {
        if (cc_is_header_map(dirs[i])) {
            return true;
        }
    }
    return false;
}

/* C++ module builds read/write compiler-specific side files (gcm.cache, .ifc,
 * .pcm). The compile cache stores only the object, so a HIT would leave the
 * module artifact missing and break the next import. Compile directly until
 * those outputs are modeled. */
static bool cc_module_translation(const char *a, bool is_msvc) {
    static const char *const k_gcc_exact[] = {
        "-fmodules", "-fmodules-ts", "-fcxx-modules", "-fmodule-header",
        "-fmodule-only", "-fimplicit-module-maps", "-fno-implicit-modules",
        "-fprebuilt-module-path"
    };
    static const char *const k_gcc_prefix[] = {
        "-fmodule-", "-fmodules-", "-fprebuilt-module-path=",
        "-fprebuilt-implicit-modules"
    };
    for (size_t i = 0U; i < sizeof(k_gcc_exact) / sizeof(k_gcc_exact[0]); ++i) {
        if (strcmp(a, k_gcc_exact[i]) == 0) return true;
    }
    for (size_t i = 0U; i < sizeof(k_gcc_prefix) / sizeof(k_gcc_prefix[0]); ++i) {
        if (strncmp(a, k_gcc_prefix[i], strlen(k_gcc_prefix[i])) == 0) return true;
    }
    if (is_msvc) {
        static const char *const k_msvc[] = {
            "/interface", "/internalPartition", "/ifcOutput", "/reference",
            "/headerUnit", "/exportHeader", "-interface", "-internalPartition",
            "-ifcOutput", "-reference", "-headerUnit", "-exportHeader"
        };
        for (size_t i = 0U; i < sizeof(k_msvc) / sizeof(k_msvc[0]); ++i) {
            if (cc_ascii_istarts(a, k_msvc[i])) return true;
        }
    }
    return false;
}

/* Include-path options outside -I/-isystem/-idirafter/-iquote: GCC's
 * -iprefix/-iwithprefix/-iwithsysroot and macOS framework search paths are not
 * modeled by the dependency scanner, so compile directly. */
static bool cc_unmodeled_include_flag(const char *a) {
    if (strcmp(a, "-iprefix") == 0 || strncmp(a, "-iprefix=", 9U) == 0) {
        return true;
    }
    if (strncmp(a, "-iwithprefix", 12U) == 0 ||
        strcmp(a, "-iwithsysroot") == 0 ||
        strncmp(a, "-iwithsysroot=", 14U) == 0) {
        return true;
    }
    if (strncmp(a, "-cxx-isystem", 12U) == 0) {
        return true;
    }
    if (strncmp(a, "-iframeworkwithsysroot", 22U) == 0) {
        return true;
    }
    return false;
}

/* Clang lets callers smuggle file-reading options past the driver with
 * `-Xclang <flag>`. Treat the known file/plugin flags as unmodeled inputs. */
static bool cc_xclang_reads_file(const char *flag, const char *next) {
    if (strcmp(flag, "-Xclang") != 0 || next == NULL) {
        return false;
    }
    static const char *const k_exact[] = {
        "-load", "-plugin", "-add-plugin", "-include", "-imacros",
        "-include-pch", "-include-pth", "-emit-pch", "-emit-module",
        "-emit-interface-stubs", "-internal-isystem", "-internal-externc-isystem",
        "-ivfsoverlay", "-frandomize-layout-seed-file"
    };
    static const char *const k_prefix[] = {
        "-fmodule-", "-fmodules-", "-fprofile-instr-use=",
        "-fprofile-sample-use=", "-fprofile-instrument-use-path=",
        "-fprebuilt-module-path=", "-dependency-file=", "-fplugin=",
        "-fpass-plugin=", "-fthinlto-index=", "-specs=",
        "-ivfsoverlay=", "-frandomize-layout-seed-file="
    };
    for (size_t i = 0U; i < sizeof(k_exact) / sizeof(k_exact[0]); ++i) {
        if (strcmp(next, k_exact[i]) == 0) return true;
    }
    for (size_t i = 0U; i < sizeof(k_prefix) / sizeof(k_prefix[0]); ++i) {
        if (strncmp(next, k_prefix[i], strlen(k_prefix[i])) == 0) return true;
    }
    return false;
}

/* Recognize `-Wp,-MD,<path>` and `-Wp,-MMD,<path>` (used by Linux kernel Kbuild
 * on every translation unit) as first-class depfile flags before the generic
 * `-Wp,` bailout rejects them. */
static bool cc_parse_wp_depfile(const char *a, const char **dep_out, bool *is_mmd_out) {
    if (a == NULL || strncmp(a, "-Wp,", 4U) != 0) {
        return false;
    }
    const char *p = a + 4;
    bool is_mmd   = false;
    if (strncmp(p, "-MMD,", 5U) == 0) {
        p += 5;
        is_mmd = true;
    } else if (strncmp(p, "-MD,", 4U) == 0) {
        p += 4;
        is_mmd = false;
    } else {
        return false;
    }
    if (*p == '\0' || strchr(p, ',') != NULL) {
        return false;
    }
    if (dep_out != NULL) *dep_out = p;
    if (is_mmd_out != NULL) *is_mmd_out = is_mmd;
    return true;
}

/* Options forwarded verbatim to the preprocessor with -Wp: read extra files or
 * write side outputs that the cache does not capture. Simple defines/warnings
 * remain cacheable because the whole argument is part of the key. */
static bool cc_wp_passthrough_reads_files(const char *a) {
    if (strncmp(a, "-Wp,", 4U) != 0) {
        return false;
    }
    static const char *const k_bad[] = {
        "-include", "--include", "-imacros", "--imacros", "-include-pch",
        "-include-pth", "-MD", "-MMD", "-MF", "-MJ", "-I", "-o", "-E", "-P", "-d"
    };
    const char *p = a + 4;
    while (*p != '\0') {
        const char *end = strchr(p, ',');
        size_t      len = end != NULL ? (size_t)(end - p) : strlen(p);
        for (size_t i = 0U; i < sizeof(k_bad) / sizeof(k_bad[0]); ++i) {
            size_t blen = strlen(k_bad[i]);
            if (len >= blen && memcmp(p, k_bad[i], blen) == 0) {
                return true;
            }
        }
        if (end == NULL) {
            break;
        }
        p = end + 1;
    }
    return false;
}

/* Options forwarded to the assembler that add include search paths, create
 * listing files, or bypass our argument parsing entirely. The dependency
 * scanner does not model those inputs/outputs, so compile directly rather
 * than risk a stale object or a missing side output. */
static bool cc_asm_passthrough_reads_files(const char *a) {
    if (strcmp(a, "-Xassembler") == 0 || strncmp(a, "-Xassembler=", 12U) == 0) {
        return true;
    }
    if (strncmp(a, "-Wa,", 4U) != 0) {
        return false;
    }
    const char *p = a + 4;
    while (*p != '\0') {
        const char *end = strchr(p, ',');
        size_t      len = end != NULL ? (size_t)(end - p) : strlen(p);
        if ((len >= 2U && p[0] == '-' && (p[1] == 'I' || p[1] == 'a')) ||
            (len >= 13U && memcmp(p, "--include-dir", 13U) == 0) ||
            (len >= 9U && memcmp(p, "--listing", 9U) == 0)) {
            return true;
        }
        if (end == NULL) {
            break;
        }
        p = end + 1;
    }
    return false;
}

typedef enum {
    CC_DIALECT_C = 0,
    CC_DIALECT_CPP,
    CC_DIALECT_OBJC,
    CC_DIALECT_OBJCPP
} cc_dialect_t;

static bool cc_is_cpp_driver(const char *tname, const char *const *parse_argv, size_t parse_argc) {
    if (tname == NULL) return false;
    if (strcmp(tname, "zig") == 0 && parse_argc >= 2U && strcmp(parse_argv[1], "c++") == 0) {
        return true;
    }
    return strstr(tname, "++") != NULL;
}

static cc_dialect_t cc_detect_dialect(const char *src_file, bool cpp_driver) {
    if (src_file != NULL) {
        const char *dot = strrchr(src_file, '.');
        if (dot != NULL) {
            if (cc_ascii_ieq(dot, ".mm")) {
                return CC_DIALECT_OBJCPP;
            }
            if (cc_ascii_ieq(dot, ".m")) {
                return cpp_driver ? CC_DIALECT_OBJCPP : CC_DIALECT_OBJC;
            }
            if (strcmp(dot, ".C") == 0 ||
                cc_ascii_ieq(dot, ".cc") || cc_ascii_ieq(dot, ".cpp") ||
                cc_ascii_ieq(dot, ".cxx") || cc_ascii_ieq(dot, ".c++") ||
                cc_ascii_ieq(dot, ".cp") || cc_ascii_ieq(dot, ".cu")) {
                return CC_DIALECT_CPP;
            }
        }
    }
    return cpp_driver ? CC_DIALECT_CPP : CC_DIALECT_C;
}

typedef struct {
    const char **items;
    char       **owned;
    size_t       count;
    size_t       cap;
    size_t       owned_count;
    size_t       owned_cap;
} cc_dir_vec_t;

static void cc_dir_vec_free(cc_dir_vec_t *v) {
    if (v == NULL) return;
    for (size_t i = 0; i < v->owned_count; ++i) {
        free(v->owned[i]);
    }
    free(v->owned);
    free(v->items);
    memset(v, 0, sizeof(*v));
}

static bool cc_dir_vec_push_ref(cc_dir_vec_t *v, const char *s) {
    if (s == NULL || s[0] == '\0') return true;
    if (v->count == v->cap) {
        size_t       ncap = (v->cap == 0U) ? 16U : (v->cap * 2U);
        const char **ni   = (const char **)realloc(v->items, ncap * sizeof(const char *));
        if (ni == NULL) return false;
        v->items = ni;
        v->cap   = ncap;
    }
    v->items[v->count++] = s;
    return true;
}

static bool cc_dir_vec_push_copy(cc_dir_vec_t *v, const char *s, size_t len) {
    if (v->owned_count == v->owned_cap) {
        size_t ncap = (v->owned_cap == 0U) ? 16U : (v->owned_cap * 2U);
        char **no   = (char **)realloc(v->owned, ncap * sizeof(char *));
        if (no == NULL) return false;
        v->owned     = no;
        v->owned_cap = ncap;
    }
    char *cp = (char *)malloc(len + 1U);
    if (cp == NULL) return false;
    memcpy(cp, s, len);
    cp[len] = '\0';
    v->owned[v->owned_count++] = cp;
    return cc_dir_vec_push_ref(v, cp);
}

static bool cc_dir_vec_append_env(cc_dir_vec_t *v, const char *env_name,
                                  char sep, bool empty_is_dot, bool strip_quotes) {
    const char *ev = fci_getenv(env_name);
    if (ev == NULL || ev[0] == '\0') {
        return true;
    }
    const char *p = ev;
    for (;;) {
        const char *q    = strchr(p, sep);
        size_t      slen = (q != NULL) ? (size_t)(q - p) : strlen(p);
        const char *seg  = p;
        if (strip_quotes) {
            while (slen > 0U && (seg[0] == ' ' || seg[0] == '\t')) { seg++; slen--; }
            while (slen > 0U && (seg[slen - 1U] == ' ' || seg[slen - 1U] == '\t')) { slen--; }
            if (slen >= 2U && seg[0] == '"' && seg[slen - 1U] == '"') {
                seg++;
                slen -= 2U;
            }
        }
        if (slen == 0U) {
            if (empty_is_dot && !cc_dir_vec_push_ref(v, ".")) {
                return false;
            }
        } else {
            if (!cc_dir_vec_push_copy(v, seg, slen)) {
                return false;
            }
        }
        if (q == NULL) break;
        p = q + 1;
    }
    return true;
}

static bool has_c_source_ext(const char *arg) {
    const char *dot = strrchr(arg, '.');
    if (dot == NULL) return false;
    return cc_ascii_ieq(dot, ".c") || cc_ascii_ieq(dot, ".cc") ||
           cc_ascii_ieq(dot, ".cpp") || cc_ascii_ieq(dot, ".cxx") ||
           cc_ascii_ieq(dot, ".c++") || cc_ascii_ieq(dot, ".cp") ||
           cc_ascii_ieq(dot, ".m") || cc_ascii_ieq(dot, ".mm") ||
           cc_ascii_ieq(dot, ".cu") || cc_ascii_ieq(dot, ".s") ||
           cc_ascii_ieq(dot, ".sx") || cc_ascii_ieq(dot, ".asm");
}

static bool has_ext(const char *arg, const char *ext) {
    const char *dot = strrchr(arg, '.');
    return dot != NULL && cc_ascii_ieq(dot, ext);
}

static void tool_basename(const char *cmd, char *out, size_t out_cap) {
    const char *s1 = strrchr(cmd, '/');
    const char *s2 = strrchr(cmd, '\\');
    const char *b  = (s1 > s2) ? (s1 + 1) : ((s2 != NULL) ? (s2 + 1) : cmd);
    size_t      len = strlen(b);
    if (len > 4U && cc_ascii_ieq(b + len - 4U, ".exe")) {
        len -= 4U;
    }
    if (len >= out_cap) {
        len = out_cap - 1U;
    }
    for (size_t i = 0; i < len; ++i) {
        out[i] = (char)tolower((unsigned char)b[i]);
    }
    out[len] = '\0';
}

static bool resolve_compiler_path(const char *cmd, char *out, size_t out_cap) {
    if (cmd == NULL || cmd[0] == '\0') return false;
    if (strchr(cmd, '/') != NULL || strchr(cmd, '\\') != NULL) {
        if (fci_file_exists(cmd)) {
            (void)snprintf(out, out_cap, "%s", cmd);
            return true;
        }
#if defined(FCI_OS_WINDOWS)
        char with_exe[FCI_MAX_PATH];
        int  wn = snprintf(with_exe, sizeof(with_exe), "%s.exe", cmd);
        if (wn > 0 && (size_t)wn < sizeof(with_exe) && fci_file_exists(with_exe)) {
            (void)snprintf(out, out_cap, "%s", with_exe);
            return true;
        }
#endif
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
                fci_is_regular_file(cand)) {
                (void)snprintf(out, out_cap, "%s", cand);
                return true;
            }
#if defined(FCI_OS_WINDOWS)
            char cand_exe[FCI_MAX_PATH];
            int  n = snprintf(cand_exe, sizeof(cand_exe), "%s.exe", cand);
            if (n > 0 && (size_t)n < sizeof(cand_exe) &&
                fci_is_regular_file(cand_exe)) {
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

static bool cc_is_clang_driver_name(const char *tname) {
    if (tname == NULL) {
        return false;
    }
    if (strcmp(tname, "clang") == 0 || strcmp(tname, "clang++") == 0) {
        return true;
    }
    return strncmp(tname, "clang-", 6U) == 0 &&
           tname[6] >= '0' && tname[6] <= '9';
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

static bool cc_mem_contains(const uint8_t *p, size_t n, const char *needle);

typedef struct {
    bool       valid;
    bool       has_stat;
    char       path[FCI_MAX_PATH];
    fci_stat_t st;
} cc_compiler_info_t;

static void cc_compiler_info_resolve(const char *cmd, cc_compiler_info_t *out) {
    memset(out, 0, sizeof(*out));
    if (cmd == NULL || cmd[0] == '\0') {
        return;
    }
    if (resolve_compiler_path(cmd, out->path, sizeof(out->path))) {
        out->valid = true;
        if (fci_stat(out->path, &out->st) == FCI_OK && out->st.exists) {
            out->has_stat = true;
        }
    }
}

static void hash_compiler_identity_ex(fci_blake3_t *h, const char *cmd,
                                      const char *cdir, const char *tname,
                                      const cc_compiler_info_t *cinfo) {
    hash_str(h, cmd);
    cc_compiler_info_t local;
    const cc_compiler_info_t *ci = cinfo;
    if (ci == NULL) {
        cc_compiler_info_resolve(cmd, &local);
        ci = &local;
    }
    if (ci->valid && ci->has_stat) {
        const char *resolved = ci->path;
        const fci_stat_t *cst = &ci->st;
        {
            hash_str(h, resolved);
            uint8_t meta[16];
            fci_store_le64(meta, cst->size);
            fci_store_le64(meta + 8U, (uint64_t)cst->mtime_ns);
            fci_blake3_update(h, meta, 16U);

            /* Real compiler version + default target fingerprint (protects proxy wrappers
             * like rustup/xcrun and cross-arch GCC/Clang) cached in <cdir>/toolchains/. */
            fci_blake3_t kh;
            fci_blake3_init(&kh);
            hash_str(&kh, "fastci-tc-v2");
            hash_str(&kh, fci_os_host_name());
            hash_str(&kh, FCI_ARCH_NAME);
            hash_str(&kh, fci_os_arch_name());
            hash_str(&kh, resolved);
            hash_str(&kh, tname != NULL ? tname : "");
            fci_blake3_update(&kh, meta, 16U);
            static const char *const k_tc_env[] = {
                "RUSTUP_TOOLCHAIN", "RUSTC_BOOTSTRAP", "DEVELOPER_DIR", "SDKROOT", "VCToolsVersion"
            };
            for (size_t i = 0; i < sizeof(k_tc_env) / sizeof(k_tc_env[0]); ++i) {
                const char *ev = fci_getenv(k_tc_env[i]);
                if (ev != NULL) {
                    hash_str(&kh, k_tc_env[i]);
                    hash_str(&kh, ev);
                }
            }
            fci_digest_t kdig;
            fci_blake3_final(&kh, &kdig);
            char khex[65];
            fci_digest_to_hex(&kdig, khex);

            char tc_dir[FCI_MAX_PATH];
            char tc_file[FCI_MAX_PATH + 96U];
            bool have_tc_path = false;
            if (cdir != NULL && cdir[0] != '\0' &&
                fci_path_join(tc_dir, sizeof(tc_dir), cdir, "toolchains") == FCI_OK) {
                int tn = snprintf(tc_file, sizeof(tc_file), "%s/%s.ver", tc_dir, khex);
                have_tc_path = (tn > 0 && (size_t)tn < sizeof(tc_file));
            }

            if (have_tc_path) {
                uint8_t *vdata = NULL;
                size_t   vlen  = 0;
                if (fci_read_file(tc_file, 128U, &vdata, &vlen, NULL) == FCI_OK &&
                    vdata != NULL && vlen == 32U) {
                    fci_blake3_update(h, vdata, 32U);
                    free(vdata);
                    return;
                }
                free(vdata);
            }

            /* Single-flight probe lock: on a cold -jN build, only one worker
             * spawns --version / -dumpmachine; peers read the cached 32-byte digest. */
            fci_file_lock_t tc_lock;
            memset(&tc_lock, 0, sizeof(tc_lock));
            if (have_tc_path && !fci_path_has_parent_ref(tc_file)) {
                char lpath[FCI_MAX_PATH + 104U];
                int ln = snprintf(lpath, sizeof(lpath), "%s.lock", tc_file);
                if (ln > 0 && (size_t)ln < sizeof(lpath) && !fci_path_has_parent_ref(lpath)) {
                    (void)fci_file_lock_acquire(lpath, &tc_lock);
                    uint8_t *vdata = NULL;
                    size_t   vlen  = 0;
                    if (fci_read_file(tc_file, 128U, &vdata, &vlen, NULL) == FCI_OK &&
                        vdata != NULL && vlen == 32U) {
                        fci_blake3_update(h, vdata, 32U);
                        free(vdata);
                        fci_file_lock_release(&tc_lock);
                        return;
                    }
                    free(vdata);
                }
            }

            const char *probe_argv[3];
            size_t      probe_argc = 0;
            bool        probe_dumpmachine = false;
            probe_argv[probe_argc++] = resolved;
            if (tname != NULL && strcmp(tname, "rustc") == 0) {
                probe_argv[probe_argc++] = "-vV";
            } else if (tname != NULL && strcmp(tname, "zig") == 0) {
                probe_argv[probe_argc++] = "version";
            } else if (tname != NULL && strcmp(tname, "cl") == 0) {
                /* MSVC cl.exe prints its compiler banner to stderr with no arguments */
            } else {
                probe_argv[probe_argc++] = "--version";
                if (tname == NULL || (strcmp(tname, "swiftc") != 0 &&
                                      strcmp(tname, "esbuild") != 0 &&
                                      strcmp(tname, "clang-cl") != 0)) {
                    probe_dumpmachine = true;
                }
            }
            probe_argv[probe_argc] = NULL;

            fci_proc_spec_t pspec;
            memset(&pspec, 0, sizeof(pspec));
            pspec.argv             = probe_argv;
            pspec.argc             = probe_argc;
            pspec.timeout_ms       = 5000U;
            pspec.max_output_bytes = 65536U;

            fci_proc_result_t pres;
            memset(&pres, 0, sizeof(pres));
            if (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && !pres.timed_out &&
                (pres.exit_code == 0 || (tname != NULL && strcmp(tname, "cl") == 0)) &&
                (pres.stdout_len > 0 || pres.stderr_len > 0)) {
                fci_blake3_t vh;
                fci_blake3_init(&vh);
                bool target_in_version = false;
                if (pres.stdout_buf != NULL && pres.stdout_len > 0) {
                    fci_blake3_update(&vh, pres.stdout_buf, pres.stdout_len);
                    if (cc_mem_contains((const uint8_t *)pres.stdout_buf,
                                        pres.stdout_len, "Target:")) {
                        target_in_version = true;
                    }
                }
                if (pres.stderr_buf != NULL && pres.stderr_len > 0) {
                    fci_blake3_update(&vh, pres.stderr_buf, pres.stderr_len);
                    if (cc_mem_contains((const uint8_t *)pres.stderr_buf,
                                        pres.stderr_len, "Target:")) {
                        target_in_version = true;
                    }
                }
                /* Clang/Apple Clang already print the default target triple in
                 * --version; a second -dumpmachine spawn would hash the same
                 * value. GCC --version omits it, so keep the extra probe there. */
                if (probe_dumpmachine && !target_in_version) {
                    const char       *dm_argv[3] = {resolved, "-dumpmachine", NULL};
                    fci_proc_spec_t   dspec;
                    fci_proc_result_t dres_dm;
                    memset(&dspec, 0, sizeof(dspec));
                    memset(&dres_dm, 0, sizeof(dres_dm));
                    dspec.argv             = dm_argv;
                    dspec.argc             = 2U;
                    dspec.timeout_ms       = 5000U;
                    dspec.max_output_bytes = 1024U;
                    if (fci_proc_run(&dspec, &dres_dm, NULL) == FCI_OK &&
                        !dres_dm.timed_out && dres_dm.exit_code == 0 &&
                        dres_dm.stdout_buf != NULL && dres_dm.stdout_len > 0) {
                        hash_str(&vh, "dumpmachine");
                        fci_blake3_update(&vh, dres_dm.stdout_buf, dres_dm.stdout_len);
                    }
                    fci_proc_result_free(&dres_dm);
                }
                fci_digest_t vdig;
                fci_blake3_final(&vh, &vdig);
                fci_blake3_update(h, vdig.bytes, 32U);
                if (have_tc_path && fci_mkdir_p(tc_dir, NULL) == FCI_OK) {
                    (void)fci_write_file_atomic(tc_file, vdig.bytes, 32U, 0644U, NULL);
                }
            }
            fci_proc_result_free(&pres);
            fci_file_lock_release(&tc_lock);
        }
    }
}

static void hash_compiler_identity(fci_blake3_t *h, const char *cmd,
                                   const char *cdir, const char *tname) {
    hash_compiler_identity_ex(h, cmd, cdir, tname, NULL);
}

/* ---- Bounded @file.rsp response-file expansion (C/C++/MSVC/rustc) ---- */

enum {
    RSP_MAX_DEPTH     = 4U,
    RSP_MAX_ARGS      = 4096U,
    RSP_MAX_FILE_SIZE = 2U * 1024U * 1024U
};

typedef struct {
    char **items;
    size_t count;
    size_t cap;
} rsp_vec_t;

static void rsp_vec_free(rsp_vec_t *v) {
    if (v == NULL) return;
    for (size_t i = 0; i < v->count; ++i) {
        free(v->items[i]);
    }
    free(v->items);
    v->items = NULL;
    v->count = 0;
    v->cap   = 0;
}

static bool rsp_vec_push(rsp_vec_t *v, const char *s, size_t len) {
    if (v->count >= RSP_MAX_ARGS) return false;
    if (v->count == v->cap) {
        size_t ncap = (v->cap == 0) ? 64U : (v->cap * 2U);
        if (ncap > RSP_MAX_ARGS) ncap = RSP_MAX_ARGS;
        char **ni = (char **)realloc(v->items, ncap * sizeof(char *));
        if (ni == NULL) return false;
        v->items = ni;
        v->cap   = ncap;
    }
    char *dup = (char *)malloc(len + 1U);
    if (dup == NULL) return false;
    if (len > 0) memcpy(dup, s, len);
    dup[len] = '\0';
    v->items[v->count++] = dup;
    return true;
}

static bool rsp_expand_file(const char *path, rsp_vec_t *out, uint32_t depth);

static bool rsp_expand_token(const char *tok, size_t len, rsp_vec_t *out, uint32_t depth) {
    if (len > 1U && tok[0] == '@') {
        if (depth >= RSP_MAX_DEPTH) return false;
        char fpath[FCI_MAX_PATH];
        if (len - 1U >= sizeof(fpath)) return false;
        memcpy(fpath, tok + 1U, len - 1U);
        fpath[len - 1U] = '\0';
        return rsp_expand_file(fpath, out, depth + 1U);
    }
    return rsp_vec_push(out, tok, len);
}

static bool rsp_expand_file(const char *path, rsp_vec_t *out, uint32_t depth) {
    const char *ws_only = fci_getenv("FASTCI_RSP_WORKSPACE_ONLY");
    if (ws_only != NULL && (strcmp(ws_only, "1") == 0 || strcmp(ws_only, "true") == 0)) {
        if (!fci_path_is_safe_rel(path)) {
            return false;
        }
    }
    uint8_t *data = NULL;
    size_t   len  = 0;
    if (fci_read_file(path, RSP_MAX_FILE_SIZE, &data, &len, NULL) != FCI_OK || data == NULL) {
        free(data);
        return false;
    }

    /* Bail safely on UTF-16 BOM response files so MSVC executes directly without misparsing */
    if (len >= 2U && ((data[0] == 0xFFU && data[1] == 0xFEU) ||
                      (data[0] == 0xFEU && data[1] == 0xFFU))) {
        free(data);
        return false;
    }

    size_t pos = 0;
    if (len >= 3U && data[0] == 0xEFU && data[1] == 0xBBU && data[2] == 0xBFU) {
        pos = 3U; /* Skip UTF-8 BOM */
    }

    char *tok = (char *)malloc(len + 1U);
    if (tok == NULL) {
        free(data);
        return false;
    }

    bool ok = true;
    while (pos < len && ok) {
        while (pos < len && isspace((unsigned char)data[pos])) pos++;
        if (pos >= len) break;

        size_t tlen      = 0;
        char   quote     = '\0';
        bool   had_quote = false;
        while (pos < len) {
            unsigned char c = data[pos];
            if (c == '\0') {
                ok = false; /* NUL byte indicates binary/UTF-16 */
                break;
            }
            if (quote != '\0') {
                if ((char)c == quote) {
                    quote = '\0';
                    pos++;
                } else if (quote == '"' && c == '\\') {
                    /* Count consecutive backslashes; only halve them when immediately
                     * followed by '"' so Windows paths/UNCs like "\\server\share" stay intact. */
                    size_t bs = 0U;
                    while (pos + bs < len && data[pos + bs] == '\\') bs++;
                    if (pos + bs < len && data[pos + bs] == '"') {
                        for (size_t k = 0U; k < bs / 2U; ++k) tok[tlen++] = '\\';
                        if ((bs & 1U) != 0U) {
                            tok[tlen++] = '"';
                            pos += bs + 1U;
                        } else {
                            pos += bs; /* next iteration closes the double quote */
                        }
                    } else {
                        for (size_t k = 0U; k < bs; ++k) tok[tlen++] = '\\';
                        pos += bs;
                    }
                } else {
                    tok[tlen++] = (char)c;
                    pos++;
                }
            } else {
                if (isspace(c)) break;
                if (c == '"' || c == '\'') {
                    quote     = (char)c;
                    had_quote = true;
                    pos++;
#if !defined(FCI_OS_WINDOWS)
                } else if (c == '\\' && pos + 1U < len) {
                    if (data[pos + 1U] == '\0') {
                        ok = false;
                        break;
                    }
                    tok[tlen++] = (char)data[pos + 1U];
                    pos += 2U;
#else
                } else if (c == '\\' && pos + 1U < len && data[pos + 1U] == '"') {
                    tok[tlen++] = '"';
                    pos += 2U;
#endif
                } else {
                    tok[tlen++] = (char)c;
                    pos++;
                }
            }
        }
        if (!ok || quote != '\0') {
            ok = false;
            break;
        }
        if ((tlen > 0U || had_quote) && !rsp_expand_token(tok, tlen, out, depth)) {
            ok = false;
            break;
        }
    }

    free(tok);
    free(data);
    return ok;
}

static bool has_rsp_arg(const char *const *argv, size_t argc) {
    for (size_t i = 1U; i < argc; ++i) {
        if (argv[i] != NULL && argv[i][0] == '@' && argv[i][1] != '\0') {
            return true;
        }
    }
    return false;
}

static bool expand_rsp_argv(const char *const *in_argv, size_t in_argc, rsp_vec_t *out) {
    memset(out, 0, sizeof(*out));
    if (in_argc == 0) return false;
    if (!rsp_vec_push(out, in_argv[0], strlen(in_argv[0]))) {
        rsp_vec_free(out);
        return false;
    }
    for (size_t i = 1U; i < in_argc; ++i) {
        if (in_argv[i] == NULL ||
            !rsp_expand_token(in_argv[i], strlen(in_argv[i]), out, 0U)) {
            rsp_vec_free(out);
            return false;
        }
    }
    return true;
}

static const char *resolve_cache_dir(const fci_ccache_opts_t *opts) {
    const char *cdir = (opts != NULL && opts->cache_dir != NULL && opts->cache_dir[0] != '\0')
                       ? opts->cache_dir
                       : fci_getenv("FASTCI_CACHE_DIR");
    return (cdir != NULL && cdir[0] != '\0') ? cdir : ".fastci/cache";
}

fci_statcache_verify_t fci_ccache_default_verify_mode(void) {
    /* Compiler-cache default: exact stat identity (size/mtime/ctime/inode plus
     * the Windows USN) is trusted on POSIX after the 2 s same-tick guard, like
     * ccache's inode cache; recent files still verify the keyed sample MAC.
     * Windows automatically upgrades FAST to SAMPLE inside the statcache.
     * `sample`/`strict` remain available via --verify-inputs/FASTCI_VERIFY_INPUTS. */
    return FCI_STATCACHE_FAST;
}

static fci_statcache_verify_t resolve_verify_mode(const fci_ccache_opts_t *opts) {
    if (opts != NULL && opts->has_verify_inputs) {
        return opts->verify_inputs;
    }
    const char *ev = fci_getenv("FASTCI_VERIFY_INPUTS");
    fci_statcache_verify_t mode = fci_ccache_default_verify_mode();
    if (ev != NULL && ev[0] != '\0') {
        (void)fci_statcache_verify_from_name(ev, &mode);
    }
    return mode;
}

static fci_remote_cas_t *open_remote_cas_if_configured(const fci_ccache_opts_t *opts) {
    const char *rurl = (opts != NULL && opts->remote_url != NULL && opts->remote_url[0] != '\0')
                       ? opts->remote_url
                       : fci_getenv("FASTCI_REMOTE_CACHE");
    if (rurl == NULL || rurl[0] == '\0') {
        return NULL;
    }
    const char *env_ro = fci_getenv("FASTCI_REMOTE_READ_ONLY");
    bool        ro     = (opts != NULL && opts->remote_read_only) ||
                         (env_ro != NULL && (strcmp(env_ro, "1") == 0 ||
                                             strcmp(env_ro, "true") == 0));
    fci_remote_cas_opts_t ropts;
    memset(&ropts, 0, sizeof(ropts));
    ropts.url          = rurl;
    ropts.bearer_token = (opts != NULL) ? opts->remote_token : NULL;
    ropts.signing_key  = (opts != NULL) ? opts->remote_sign_key : NULL;
    ropts.read_only    = ro;
    return fci_remote_cas_open(&ropts, NULL);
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

/* ---- Diagnostic colours ----
 * Captured stderr is a pipe, so GCC/Clang in their default "auto" mode would print plain
 * diagnostics even to a terminal. Like ccache: with a terminal attached and no explicit choice
 * in argv, ask the compiler for colours (outside the cache key); when replaying to something
 * that is not a terminal, strip colours a terminal run stored. */
enum { COLOR_UNSET = 0, COLOR_ALWAYS = 1, COLOR_NEVER = 2, COLOR_AUTO = 3 };

static int diagnostics_color_mode(const char *const *argv, size_t argc) {
    int mode = COLOR_UNSET;
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        if (strcmp(a, "-fdiagnostics-color") == 0 || strcmp(a, "-fdiagnostics-color=always") == 0 ||
            strcmp(a, "-fcolor-diagnostics") == 0) {
            mode = COLOR_ALWAYS;
        } else if (strcmp(a, "-fno-diagnostics-color") == 0 ||
                   strcmp(a, "-fdiagnostics-color=never") == 0 ||
                   strcmp(a, "-fno-color-diagnostics") == 0) {
            mode = COLOR_NEVER;
        } else if (strcmp(a, "-fdiagnostics-color=auto") == 0) {
            mode = COLOR_AUTO;
        }
    }
    return mode;
}

/* Removes ANSI CSI sequences (ESC '[' params final-byte) in place; returns the new length. */
static size_t strip_ansi_csi(uint8_t *buf, size_t len) {
    size_t w = 0U;
    for (size_t r = 0U; r < len; ++r) {
        if (buf[r] == 0x1BU && r + 1U < len && buf[r + 1U] == '[') {
            size_t q = r + 2U;
            while (q < len && (buf[q] < 0x40U || buf[q] > 0x7EU)) ++q;
            r = q; /* skip the final byte too */
            continue;
        }
        buf[w++] = buf[r];
    }
    return w;
}

/* A -D value such as `-DVAL=__DATE__` expands to a changing literal even though the
 * source and headers look constant. Stay conservative: any argument mentioning one of
 * the time macros makes the translation unit uncacheable. */
static bool argv_uses_time_macros(const char *const *argv, size_t argc) {
    static const char *const names[] = {"__DATE__", "__TIME__", "__TIMESTAMP__"};
    for (size_t i = 1U; i < argc; ++i) {
        if (argv[i] == NULL) continue;
        for (size_t n = 0U; n < sizeof(names) / sizeof(names[0]); ++n) {
            if (strstr(argv[i], names[n]) != NULL) {
                return true;
            }
        }
    }
    return false;
}

static bool is_msvc_driver(const char *argv0) {
    char t[64];
    tool_basename(argv0, t, sizeof(t));
    return strcmp(t, "cl") == 0 || strcmp(t, "clang-cl") == 0;
}

/* Shared helper: try CAS + Remote CAS lookup/store for 1..4 output artifacts
 * plus optional captured stdout/stderr replay (MSVC `/showIncludes`, Cargo `rustc --json`). */
static bool cc_dist_compiler_supported(const char *cmd) {
    const char *base = cmd;
    for (const char *p = cmd; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    char low[64];
    size_t n = strlen(base);
    if (n >= sizeof(low)) return false;
    for (size_t i = 0U; i <= n; ++i) {
        char c = base[i];
        low[i] = (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
    }
    if (n > 4U && strcmp(low + n - 4U, ".exe") == 0) {
        low[n - 4U] = '\0';
    }
    if (strcmp(low, "zig") == 0 || strcmp(low, "nvcc") == 0 ||
        strcmp(low, "nasm") == 0 || strcmp(low, "ml") == 0 ||
        strcmp(low, "ml64") == 0 || strcmp(low, "swiftc") == 0 ||
        strcmp(low, "esbuild") == 0) {
        return false;
    }
    return true;
}

static const char *cc_dist_first(const char *a, const char *b, const char *env) {
    if (a != NULL && a[0] != '\0') return a;
    if (b != NULL && b[0] != '\0') return b;
    const char *e = fci_getenv(env);
    return (e != NULL && e[0] != '\0') ? e : NULL;
}

static uint32_t cc_dist_timeout(const fci_ccache_opts_t *opts) {
    if (opts->dist_timeout_ms > 0U) return opts->dist_timeout_ms;
    const char *e = fci_getenv("FASTCI_DIST_TIMEOUT_MS");
    if (e != NULL && e[0] >= '0' && e[0] <= '9') {
        char *end = NULL;
        errno = 0;
        unsigned long v = strtoul(e, &end, 10);
        if (errno == 0 && end != NULL && *end == '\0' &&
            v >= 100UL && v <= 3600000UL) {
            return (uint32_t)v;
        }
    }
    return 30000U;
}

static bool cc_dist_is_configured(const fci_ccache_opts_t *opts, const char *compiler) {
    if (opts == NULL || opts->disabled || compiler == NULL || compiler[0] == '\0') {
        return false;
    }
    if (!cc_dist_compiler_supported(compiler)) {
        return false;
    }
    const char *disable = fci_getenv("FASTCI_DIST");
    if (disable != NULL && (strcmp(disable, "0") == 0 ||
                            cc_ascii_ieq(disable, "false"))) {
        return false;
    }
    const char *url = cc_dist_first(opts->dist_url, NULL, "FASTCI_DIST_URL");
    const char *token = cc_dist_first(opts->dist_token, NULL, "FASTCI_DIST_TOKEN");
    const char *cas_url = cc_dist_first(opts->dist_cas_url, opts->remote_url,
                                        "FASTCI_DIST_CAS_URL");
    if (cas_url == NULL) cas_url = fci_getenv("FASTCI_REMOTE_CACHE");
    return (url != NULL && token != NULL && cas_url != NULL);
}

/* Try distributed compilation after a confirmed cache miss. Returns true only
 * when a verified object was installed; false means the caller must compile
 * locally. Every error is a fallback, never a build failure. */
static bool cc_try_distributed(const fci_ccache_opts_t *opts,
                               const char *const *argv, size_t argc,
                               const char *src_file, const char *obj_file,
                               const fci_digest_t *key,
                               uint8_t **stderr_out, size_t *stderr_len_out,
                               fci_ccache_stats_t *st_local,
                               uint64_t t_total) {
    if (stderr_out != NULL) *stderr_out = NULL;
    if (stderr_len_out != NULL) *stderr_len_out = 0U;
    if (opts == NULL || opts->disabled || argv == NULL || argc == 0U ||
        src_file == NULL || obj_file == NULL) {
        return false;
    }
    if (!cc_dist_compiler_supported(argv[0])) return false;
    const char *disable = fci_getenv("FASTCI_DIST");
    if (disable != NULL && (strcmp(disable, "0") == 0 ||
                            cc_ascii_ieq(disable, "false"))) {
        return false;
    }
    const char *url = cc_dist_first(opts->dist_url, NULL, "FASTCI_DIST_URL");
    const char *token = cc_dist_first(opts->dist_token, NULL, "FASTCI_DIST_TOKEN");
    const char *cas_url = cc_dist_first(opts->dist_cas_url, opts->remote_url,
                                        "FASTCI_DIST_CAS_URL");
    if (cas_url == NULL) cas_url = fci_getenv("FASTCI_REMOTE_CACHE");
    if (url == NULL || token == NULL || cas_url == NULL) return false;

    rsp_vec_t dist_rsp;
    memset(&dist_rsp, 0, sizeof(dist_rsp));
    const char *const *dist_argv = argv;
    size_t             dist_argc = argc;
    if (has_rsp_arg(argv, argc)) {
        if (!expand_rsp_argv(argv, argc, &dist_rsp)) {
            return false;
        }
        dist_argv = (const char *const *)dist_rsp.items;
        dist_argc = dist_rsp.count;
    }

    const char *lang = fci_dist_client_lang(dist_argv[0], src_file);
    if (lang == NULL) {
        rsp_vec_free(&dist_rsp);
        return false;
    }

    char work_root[FCI_MAX_PATH];
    const char *cdir = resolve_cache_dir(opts);
    if (cdir == NULL || strlen(cdir) >= sizeof(work_root)) {
        rsp_vec_free(&dist_rsp);
        return false;
    }
    (void)snprintf(work_root, sizeof(work_root), "%s", cdir);

    fci_dist_client_opts_t dopts;
    memset(&dopts, 0, sizeof(dopts));
    dopts.scheduler_url   = url;
    dopts.scheduler_token = token;
    dopts.cas_url         = cas_url;
    dopts.cas_token       = cc_dist_first(opts->dist_cas_token, opts->remote_token,
                                          "FASTCI_DIST_CAS_TOKEN");
    if (dopts.cas_token == NULL) dopts.cas_token = fci_getenv("FASTCI_REMOTE_TOKEN");
    dopts.compiler_path   = dist_argv[0];
    dopts.compiler_id     = cc_dist_first(opts->dist_compiler_id, NULL,
                                          "FASTCI_DIST_COMPILER_ID");
    dopts.target_triple   = fci_getenv("FASTCI_DIST_TARGET_TRIPLE");
    dopts.sysroot_hash    = fci_getenv("FASTCI_DIST_SYSROOT_HASH");
    dopts.work_root       = work_root;
    dopts.timeout_ms      = cc_dist_timeout(opts);
    dopts.job_timeout_ms  = dopts.timeout_ms;
    dopts.http_timeout_ms = 5000U;
    dopts.verbose         = opts->verbose;
    dopts.toolchain_tag   = fci_getenv("FASTCI_DIST_TOOLCHAIN_TAG");
    const char *th_env    = fci_getenv("FASTCI_DIST_TOOLCHAIN_HASH");
    dopts.include_binary_hash = (th_env != NULL &&
                                 (strcmp(th_env, "1") == 0 || cc_ascii_ieq(th_env, "true")));
    const char *ar_env    = fci_getenv("FASTCI_DIST_ARCHIVE");
    dopts.use_archive     = (ar_env != NULL &&
                             (strcmp(ar_env, "1") == 0 || cc_ascii_ieq(ar_env, "true")));

    fci_dist_client_req_t req;
    memset(&req, 0, sizeof(req));
    req.argv           = dist_argv;
    req.argc           = dist_argc;
    req.src_file       = src_file;
    req.obj_file       = obj_file;
    req.lang           = lang;
    req.cache_key      = key;
    req.archive_root   = fci_getenv("FASTCI_DIST_ARCHIVE_ROOT");
    req.stderr_out     = stderr_out;
    req.stderr_len_out = stderr_len_out;

    uint64_t t0 = fci_now_ns();
    fci_err_t derr;
    fci_err_clear(&derr);
    fci_status_t dst = fci_dist_client_compile(&dopts, &req, &derr);
    rsp_vec_free(&dist_rsp);
    if (dst != FCI_OK) {
        if (stderr_out != NULL) {
            free(*stderr_out);
            *stderr_out = NULL;
        }
        if (stderr_len_out != NULL) *stderr_len_out = 0U;
        if (opts->verbose) {
            fprintf(stderr, "[fastci %s] DIST-FALLBACK %s: %s\n", st_local->tool_kind,
                    src_file, derr.msg[0] != '\0' ? derr.msg : "unavailable");
        }
        return false;
    }
    st_local->cache_hit   = false;
    st_local->cacheable   = true;
    st_local->distributed = true;
    st_local->exit_code  = 0;
    st_local->exec_ns    = fci_now_ns() - t0;
    st_local->total_ns   = fci_now_ns() - t_total;
    if (opts->verbose) {
        fprintf(stderr, "[fastci %s] DIST %s (%.2f ms) -> %s\n", st_local->tool_kind,
                src_file, (double)st_local->exec_ns / 1e6, obj_file);
    }
    return true;
}

static fci_status_t exec_with_blob_cache(const fci_ccache_opts_t *opts,
                                         const char *const *argv, size_t argc,
                                         const char *tool_kind,
                                         const char *src_file,
                                         const char *const *out_paths,
                                         size_t out_count,
                                         const bool *optional_outputs,
                                         bool replay_stdout,
                                         bool replay_stderr,
                                         const fci_digest_t *base_key,
                                         fci_cas_t *cas,
                                         uint64_t t_total,
                                         fci_ccache_stats_t *st_local,
                                         fci_err_t *err) {
    if (out_count == 0 || out_count > 4U) {
        return run_direct(argv, argc, &st_local->exit_code, &st_local->exec_ns, err);
    }
    (void)snprintf(st_local->tool_kind, sizeof(st_local->tool_kind), "%s", tool_kind);
    fci_digest_to_hex(base_key, st_local->key_hex);

    fci_digest_t keys[4];
    keys[0] = *base_key;
    for (size_t i = 1U; i < out_count; ++i) {
        fci_blake3_t dh;
        fci_blake3_init(&dh);
        fci_blake3_update(&dh, base_key->bytes, 32U);
        char tag[32];
        (void)snprintf(tag, sizeof(tag), "artifact-%zu", i);
        hash_str(&dh, tag);
        fci_blake3_final(&dh, &keys[i]);
    }

    fci_digest_t stdout_key, stderr_key;
    memset(&stdout_key, 0, sizeof(stdout_key));
    memset(&stderr_key, 0, sizeof(stderr_key));
    if (replay_stdout) {
        fci_blake3_t sh;
        fci_blake3_init(&sh);
        fci_blake3_update(&sh, base_key->bytes, 32U);
        hash_str(&sh, "captured-stdout-v1");
        fci_blake3_final(&sh, &stdout_key);
    }
    if (replay_stderr) {
        fci_blake3_t sh;
        fci_blake3_init(&sh);
        fci_blake3_update(&sh, base_key->bytes, 32U);
        hash_str(&sh, "captured-stderr-v1");
        fci_blake3_final(&sh, &stderr_key);
    }

    /* GCC/Clang compiles only: rustc/link/other tools keep their output untouched. */
    const bool cc_colors   = replay_stderr && strcmp(tool_kind, "cc") == 0 && !is_msvc_driver(argv[0]);
    const int  color_mode  = cc_colors ? diagnostics_color_mode(argv, argc) : COLOR_UNSET;
    const bool stderr_tty  = cc_colors && fci_stderr_is_tty();
    const bool want_colors = cc_colors && color_mode == COLOR_UNSET && stderr_tty;
    const bool strip_color = cc_colors && !stderr_tty && color_mode != COLOR_ALWAYS;

    fci_remote_cas_t *rc = open_remote_cas_if_configured(opts);

    bool      all_hit  = true;
    bool      from_rem = false;
    bool      blob_present[4] = { false, false, false, false };
    fci_err_t cerr;

    /* Read captured stdout/stderr directly from local CAS first (saves redundant
     * fci_cas_has_blob stat calls). For multi-output actions, preflight output blobs
     * before writing any artifact to disk so a partial hit never corrupts outputs.
     * Single-output actions restore directly via fci_cas_get_blob (which does not
     * touch dest_path on FCI_ERR_NOTFOUND). */
    uint8_t *sbuf = NULL;
    size_t   slen = 0U;
    uint8_t *ebuf = NULL;
    size_t   elen = 0U;

    const bool single_req_out = (out_count == 1U &&
                                 (optional_outputs == NULL || !optional_outputs[0]));

    if (replay_stdout) {
        bool shit = false;
        fci_err_clear(&cerr);
        if (fci_cas_read_blob(cas, &stdout_key, 4U * 1024U * 1024U,
                              &sbuf, &slen, &shit, &cerr) != FCI_OK || !shit) {
            all_hit = false;
            free(sbuf);
            sbuf = NULL;
            slen = 0U;
        }
    }

    if (all_hit && replay_stderr) {
        bool ehit = false;
        fci_err_clear(&cerr);
        if (fci_cas_read_blob(cas, &stderr_key, 4U * 1024U * 1024U,
                              &ebuf, &elen, &ehit, &cerr) != FCI_OK || !ehit) {
            all_hit = false;
            free(sbuf);
            free(ebuf);
            sbuf = NULL;
            ebuf = NULL;
            slen = 0U;
            elen = 0U;
        }
    }

    bool single_restored = false;
    if (all_hit) {
        if (single_req_out) {
            bool hit = false;
            fci_err_clear(&cerr);
            if (fci_cas_get_blob(cas, &keys[0], out_paths[0], &hit, &cerr) == FCI_OK && hit) {
                blob_present[0] = true;
                single_restored = true;
            } else {
                all_hit = false;
            }
        } else {
            for (size_t i = 0; i < out_count; ++i) {
                bool have = fci_cas_has_blob(cas, &keys[i]);
                blob_present[i] = have;
                if (!have) {
                    if (optional_outputs != NULL && optional_outputs[i]) {
                        continue;
                    }
                    all_hit = false;
                    break;
                }
            }
        }
    }

    if (!all_hit && rc != NULL) {
        free(sbuf);
        free(ebuf);
        sbuf = NULL;
        ebuf = NULL;
        slen = 0U;
        elen = 0U;
        bool rhit = false;
        bool rem_present[4] = { false, false, false, false };
        (void)fci_remote_cas_fetch_cc_action(rc, cas, base_key, keys, out_count,
                                             optional_outputs,
                                             replay_stdout ? &stdout_key : NULL,
                                             replay_stderr ? &stderr_key : NULL,
                                             rem_present, &rhit);
        if (rhit) {
            for (size_t i = 0; i < out_count; ++i) {
                blob_present[i] = rem_present[i];
            }
            all_hit         = true;
            from_rem        = true;
            single_restored = false;
            if (replay_stdout) {
                bool shit = false;
                fci_err_clear(&cerr);
                if (fci_cas_read_blob(cas, &stdout_key, 4U * 1024U * 1024U,
                                      &sbuf, &slen, &shit, &cerr) != FCI_OK || !shit) {
                    all_hit = false;
                }
            }
            if (all_hit && replay_stderr) {
                bool ehit = false;
                fci_err_clear(&cerr);
                if (fci_cas_read_blob(cas, &stderr_key, 4U * 1024U * 1024U,
                                      &ebuf, &elen, &ehit, &cerr) != FCI_OK || !ehit) {
                    all_hit = false;
                }
            }
        }
    }

    if (all_hit && !single_restored) {
        for (size_t i = 0; i < out_count; ++i) {
            if (!blob_present[i]) {
                /* Optional side output was absent when cached: remove any stale file on disk. */
                (void)fci_remove_file(out_paths[i]);
                continue;
            }
            bool hit = false;
            fci_err_clear(&cerr);
            if (fci_cas_get_blob(cas, &keys[i], out_paths[i], &hit, &cerr) != FCI_OK || !hit) {
                all_hit = false;
                break;
            }
        }
    }

    if (!all_hit) {
        free(sbuf);
        free(ebuf);
        sbuf = NULL;
        ebuf = NULL;
        slen = 0U;
        elen = 0U;
    }

    if (all_hit) {
        if (replay_stdout && sbuf != NULL && slen > 0U) {
            (void)fwrite(sbuf, 1U, slen, stdout);
            (void)fflush(stdout);
        }
        if (replay_stderr && ebuf != NULL && elen > 0U) {
            if (strip_color) {
                elen = strip_ansi_csi(ebuf, elen);
            }
            (void)fwrite(ebuf, 1U, elen, stderr);
            (void)fflush(stderr);
        }
        free(sbuf);
        free(ebuf);
        fci_remote_cas_close(rc);
        st_local->cache_hit  = true;
        st_local->remote_hit = from_rem;
        st_local->exit_code  = 0;
        st_local->total_ns   = fci_now_ns() - t_total;
        if (opts != NULL && opts->verbose) {
            fprintf(stderr, "[fastci %s] %s %s (%zu files, %.2f ms) -> %s\n",
                    tool_kind, from_rem ? "RHIT" : "HIT ", src_file, st_local->headers_hashed,
                    (double)st_local->total_ns / 1e6, out_paths[0]);
        }
        return FCI_OK;
    }

    /* Cache miss: a configured distributed backend gets one bounded attempt.
     * Skip when stdout replay is required (e.g. MSVC /showIncludes) since
     * remote execution does not capture stdout dependency streams.
     * Any failure falls through to the local compiler. */
    uint8_t *dist_stderr     = NULL;
    size_t   dist_stderr_len = 0U;
    if ((strcmp(tool_kind, "cc") == 0 || strcmp(tool_kind, "rustc") == 0) &&
        out_count == 1U && !replay_stdout &&
        cc_try_distributed(opts, argv, argc, src_file, out_paths[0], base_key,
                           replay_stderr ? &dist_stderr : NULL,
                           replay_stderr ? &dist_stderr_len : NULL,
                           st_local, t_total)) {
        if (replay_stderr && dist_stderr != NULL && dist_stderr_len > 0U) {
            size_t print_len = dist_stderr_len;
            if (strip_color) {
                uint8_t *tmp = (uint8_t *)malloc(dist_stderr_len);
                if (tmp != NULL) {
                    memcpy(tmp, dist_stderr, dist_stderr_len);
                    print_len = strip_ansi_csi(tmp, dist_stderr_len);
                    (void)fwrite(tmp, 1U, print_len, stderr);
                    free(tmp);
                } else {
                    (void)fwrite(dist_stderr, 1U, dist_stderr_len, stderr);
                }
            } else {
                (void)fwrite(dist_stderr, 1U, print_len, stderr);
            }
            (void)fflush(stderr);
        }
        bool ok_stderr = !replay_stderr ||
                         fci_cas_put_blob_mem(cas, &stderr_key,
                                              dist_stderr != NULL ? (const void *)dist_stderr : (const void *)"",
                                              dist_stderr != NULL ? dist_stderr_len : 0U,
                                              NULL) == FCI_OK;
        free(dist_stderr);
        if (rc != NULL && ok_stderr && fci_cas_has_blob(cas, &keys[0])) {
            bool dist_present[1] = { true };
            fci_remote_cas_push_cc_action(rc, cas, base_key, keys, dist_present, 1U,
                                          NULL,
                                          replay_stderr ? &stderr_key : NULL);
        }
        fci_remote_cas_close(rc);
        return FCI_OK;
    }
    free(dist_stderr);

    /* Cache miss: execute compiler directly (capturing stdio if replay is requested) */
    fci_status_t st = FCI_OK;
    if (replay_stdout || replay_stderr) {
        /* The colour flag is inserted for this execution only; it is not part of
         * the key. Insert it before "--" when present so it is never treated as a
         * positional filename. */
        const char **color_argv = NULL;
        if (want_colors) {
            color_argv = (const char **)calloc(argc + 2U, sizeof(const char *));
            if (color_argv != NULL) {
                size_t ins = argc;
                for (size_t i = 1U; i < argc; ++i) {
                    if (strcmp(argv[i], "--") == 0) {
                        ins = i;
                        break;
                    }
                }
                if (ins > 0U) {
                    memcpy(color_argv, argv, ins * sizeof(const char *));
                }
                color_argv[ins] = "-fdiagnostics-color=always";
                if (ins < argc) {
                    memcpy(color_argv + ins + 1U, argv + ins,
                           (argc - ins) * sizeof(const char *));
                }
            }
        }
        fci_proc_spec_t spec;
        memset(&spec, 0, sizeof(spec));
        spec.argv          = color_argv != NULL ? (const char *const *)color_argv : argv;
        spec.argc          = color_argv != NULL ? argc + 1U : argc;
        spec.inherit_stdio = false;
        fci_proc_result_t res;
        memset(&res, 0, sizeof(res));
        st = fci_proc_run(&spec, &res, err);
        free(color_argv);
        st_local->exit_code = res.exit_code;
        st_local->exec_ns   = res.duration_ns;
        if (res.stdout_buf != NULL && res.stdout_len > 0) {
            (void)fwrite(res.stdout_buf, 1U, res.stdout_len, stdout);
            (void)fflush(stdout);
        }
        if (res.stderr_buf != NULL && res.stderr_len > 0) {
            (void)fwrite(res.stderr_buf, 1U, res.stderr_len, stderr);
            (void)fflush(stderr);
        }
        if (st == FCI_OK && res.exit_code == 0 && !res.output_truncated) {
            bool all_exist = true;
            for (size_t i = 0; i < out_count; ++i) {
                bool optional = (optional_outputs != NULL && optional_outputs[i]);
                if (!fci_file_exists(out_paths[i]) && !optional) {
                    all_exist = false;
                    break;
                }
            }
            if (all_exist) {
                bool stored_present[4] = { false, false, false, false };
                bool all_stored        = true;
                if (replay_stdout) {
                    const char *sptr = (res.stdout_buf != NULL) ? res.stdout_buf : "";
                    if (fci_cas_put_blob_mem(cas, &stdout_key, sptr, res.stdout_len, NULL) != FCI_OK) {
                        all_stored = false;
                    }
                }
                if (replay_stderr) {
                    const char *eptr = (res.stderr_buf != NULL) ? res.stderr_buf : "";
                    if (fci_cas_put_blob_mem(cas, &stderr_key, eptr, res.stderr_len, NULL) != FCI_OK) {
                        all_stored = false;
                    }
                }
                for (size_t i = 0; i < out_count; ++i) {
                    if (fci_file_exists(out_paths[i])) {
                        if (fci_cas_put_blob(cas, &keys[i], out_paths[i], NULL) == FCI_OK) {
                            stored_present[i] = true;
                        } else {
                            all_stored = false;
                        }
                    }
                }
                if (rc != NULL && all_stored) {
                    fci_remote_cas_push_cc_action(rc, cas, base_key, keys, stored_present,
                                                  out_count,
                                                  replay_stdout ? &stdout_key : NULL,
                                                  replay_stderr ? &stderr_key : NULL);
                }
            }
        }
        fci_proc_result_free(&res);
    } else {
        st = run_direct(argv, argc, &st_local->exit_code, &st_local->exec_ns, err);
        if (st == FCI_OK && st_local->exit_code == 0) {
            bool all_exist = true;
            for (size_t i = 0; i < out_count; ++i) {
                bool optional = (optional_outputs != NULL && optional_outputs[i]);
                if (!fci_file_exists(out_paths[i]) && !optional) {
                    all_exist = false;
                    break;
                }
            }
            if (all_exist) {
                bool stored_present[4] = { false, false, false, false };
                bool all_stored        = true;
                for (size_t i = 0; i < out_count; ++i) {
                    if (fci_file_exists(out_paths[i])) {
                        if (fci_cas_put_blob(cas, &keys[i], out_paths[i], NULL) == FCI_OK) {
                            stored_present[i] = true;
                        } else {
                            all_stored = false;
                        }
                    }
                }
                if (rc != NULL && all_stored) {
                    fci_remote_cas_push_cc_action(rc, cas, base_key, keys, stored_present,
                                                  out_count, NULL, NULL);
                }
            }
        }
    }
    fci_remote_cas_close(rc);

    st_local->total_ns = fci_now_ns() - t_total;
    if (opts != NULL && opts->verbose) {
        fprintf(stderr, "[fastci %s] MISS %s (%zu files, scan=%.2f ms, exec=%.2f ms) -> %s\n",
                tool_kind, src_file, st_local->headers_hashed,
                (double)st_local->scan_ns / 1e6,
                (double)st_local->exec_ns / 1e6, out_paths[0]);
    }
    return st;
}

/* ---- Link cache (`fastci` as CMAKE_<LANG>_LINKER_LAUNCHER) ---- */

static bool link_input_ext(const char *path) {
    return has_ext(path, ".o") || has_ext(path, ".obj") || has_ext(path, ".a") ||
           has_ext(path, ".lib") || has_ext(path, ".so") || has_ext(path, ".dylib") ||
           has_ext(path, ".dll") || has_ext(path, ".rlib") || has_ext(path, ".bc");
}

/* Case-insensitive substring search (ASCII). */
static bool cc_ascii_icontains(const char *haystack, const char *needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0U) return true;
    for (const char *p = haystack; *p != '\0'; ++p) {
        if (cc_ascii_istarts(p, needle)) {
            return true;
        }
    }
    return false;
}

/* Match "-Wl,<option><separator><value>" when the value is the final segment.
 * Returns 1 on a complete match, -1 when the option is present but cannot be
 * parsed safely (the caller must fall back to a direct link), and 0 otherwise. */
static int link_wl_output(const char *arg, const char *opt, char *out, size_t out_cap) {
    if (!cc_ascii_istarts(arg, "-Wl,")) {
        return 0;
    }
    if (!cc_ascii_icontains(arg + 4, opt)) {
        return 0;
    }
    const char *p = arg + 4;
    if (!cc_ascii_istarts(p, opt)) {
        return -1;
    }
    p += strlen(opt);
    if (*p == '=') {
        ++p;
    } else if (*p == ',') {
        ++p;
    } else {
        return -1;
    }
    if (*p == '\0' || strchr(p, ',') != NULL) {
        return -1;
    }
    size_t len = strlen(p);
    if (len >= out_cap) {
        return -1;
    }
    memcpy(out, p, len + 1U);
    return 1;
}

/* Linker options that read files we do not hash, or write side outputs whose
 * paths/contents are build-directory specific. Direct-link those commands. */
static bool link_wl_unsupported(const char *arg) {
    static const char *const k_bad[] = {
        "-T,", "--script", "--default-script", "--version-script", "--dynamic-list",
        "--export-dynamic-symbol-list", "--retain-symbols-file", "--just-symbols",
        "-exported_symbols_list",
        "-unexported_symbols_list", "-reexported_symbols_list",
        "-order_file", "-filelist", "-sectcreate", "-sectorder", "-alias_list",
        "-force_load", "-reexport_library", "-needed_library",
        "-lazy_library", "-weak_library", "-upward_library", "-bundle_loader",
        "-dylib_file", "-dependency_info",
        "-framework", "-weak_framework", "-reexport_framework",
        "-lazy_framework", "-upward_framework",
        "--library", "--library-path",
        "-Map", "-map", "--dependency-file", "--output-def",
        "--output-exp", "--object_path_lto", "--pdb",
        "--sysroot", "-sysroot", "-syslibroot", "--syslibroot",
        "-rpath-link", "--rpath-link", "--plugin", "-plugin",
        "--load", "-load", "--symbol-ordering-file",
        "--call-graph-ordering-file", "--why-extract"
    };
    if (strcmp(arg, "-T") == 0 || strcmp(arg, "-R") == 0 ||
        (arg[0] == '-' && arg[1] == 'R' && arg[2] != '\0')) {
        return true;
    }
    /* Reject linker response files (-Wl,@file, @file) and -Wl,-L / -Wl,-l passthroughs
     * whose library search/resolution bypasses driver-level -L/-l tracking. */
    if (cc_ascii_istarts(arg, "-Wl,")) {
        const char *seg = arg + 4;
        while (*seg != '\0') {
            const char *comma = strchr(seg, ',');
            size_t      slen  = (comma != NULL) ? (size_t)(comma - seg) : strlen(seg);
            if (slen >= 1U && seg[0] == '@') {
                return true;
            }
            if (slen >= 2U && seg[0] == '-' && (seg[1] == 'L' || seg[1] == 'l' || seg[1] == 'F')) {
                return true;
            }
            if (comma == NULL) break;
            seg = comma + 1;
        }
    } else if (arg[0] == '@' ||
               (arg[0] == '-' && (arg[1] == 'L' || arg[1] == 'l' || arg[1] == 'F'))) {
        return true;
    }
    const char *tp = NULL;
    if (strncmp(arg, "-Wl,-T", 6U) == 0) {
        tp = arg + 6U;
    } else if (strncmp(arg, "-T", 2U) == 0) {
        tp = arg + 2U;
    }
    if (tp != NULL) {
        static const char *const k_addr[] = {
            "text=", "data=", "bss=", "text-segment=", "section-start="
        };
        bool is_address = false;
        for (size_t i = 0U; i < sizeof(k_addr) / sizeof(k_addr[0]); ++i) {
            size_t n = strlen(k_addr[i]);
            if (strncmp(tp, k_addr[i], n) == 0) {
                is_address = true;
                break;
            }
        }
        if (!is_address) {
            return true; /* -T<script> */
        }
    }
    for (size_t i = 0U; i < sizeof(k_bad) / sizeof(k_bad[0]); ++i) {
        if (strstr(arg, k_bad[i]) != NULL) {
            return true;
        }
    }
    return false;
}

/* Classify one linker argument passed through -Wl, or -Xlinker. Linker options
 * that can read additional files, load plugins or write extra side outputs are
 * rejected by link_wl_unsupported above. The remaining options are split into
 * ones that take no operand, ones that consume the following linker token as a
 * literal value, and bare file inputs which must be hashed by content.
 * Unknown options fail closed (uncacheable) instead of being silently ignored. */
static int link_ld_opt_kind(const char *tok) {
    static const char *const k_noarg[] = {
        "-(", "-)", "-t",
        "--whole-archive", "--no-whole-archive",
        "--start-group", "--end-group", "--start-lib", "--end-lib",
        "--as-needed", "--no-as-needed",
        "--copy-dt-needed-entries", "--no-copy-dt-needed-entries",
        "--push-state", "--pop-state",
        "--add-needed", "--no-add-needed",
        "-Bstatic", "-Bdynamic", "-Bgroup", "-Bshareable", "-Bforcearchive",
        "--shared", "-shared", "--static", "-static",
        "--pie", "-pie", "--no-pie", "-no-pie",
        "--static-pie", "-static-pie",
        "-r", "--relocatable", "-i",
        "-s", "--strip-all", "-S", "--strip-debug", "--strip-dwo",
        "-x", "--discard-all", "-X", "--discard-locals",
        "-N", "--omagic", "-n", "--nmagic", "-d", "-dc", "-dp",
        "-q", "--emit-relocs", "-M", "--print-map", "--cref",
        "--gc-sections", "--no-gc-sections", "--gc-keep-exported",
        "--check-sections", "--no-check-sections", "--sort-common",
        "--no-define-common", "--define-common",
        "--no-keep-memory", "--reduce-memory-overheads",
        "--allow-shlib-undefined", "--no-allow-shlib-undefined",
        "--allow-multiple-definition", "--no-allow-multiple-definition",
        "--no-undefined", "--undefined-version", "--no-undefined-version",
        "--fatal-warnings", "--no-fatal-warnings",
        "--warn-common", "--no-warn-common",
        "--warn-constructors", "--no-warn-constructors",
        "--warn-execstack", "--no-warn-execstack",
        "--error-execstack", "--no-error-execstack",
        "--warn-multiple-gp", "--no-warn-multiple-gp",
        "--warn-once", "--no-warn-once",
        "--warn-section-align", "--no-warn-section-align",
        "--warn-shared-textrel", "--no-warn-shared-textrel",
        "--warn-unresolved-symbols", "--no-warn-unresolved-symbols",
        "--warn-rwx-segments", "--no-warn-rwx-segments",
        "--warn-mismatch", "--no-warn-mismatch",
        "--enable-new-dtags", "--disable-new-dtags",
        "--export-dynamic", "-E", "--no-export-dynamic",
        "--dynamic-list-data", "--eh-frame-hdr", "--no-eh-frame-hdr",
        "--enable-relro", "--disable-relro",
        "--rosegment", "--no-rosegment", "--noinhibit-exec",
        "--print-gc-sections", "--no-print-gc-sections",
        "--print-memory-usage", "--no-print-memory-usage",
        "--trace", "--verbose", "-V", "--version", "-v", "--help",
        "--demangle", "--no-demangle",
        "--default-imported-symver", "--no-default-imported-symver",
        "--unique", "--use-android-relr-tags", "--no-use-android-relr-tags",
        "--no-ld-generated-unwind-info", "--relax", "--no-relax",
        "--no-gnu-unique", "--apply-dynamic-relocs", "--no-apply-dynamic-relocs",
        "--no-color", "--build-id", "--color", "--threads", "--stats",
        "--enable-auto-image-base", "--disable-auto-image-base",
        "--enable-auto-import", "--disable-auto-import",
        "--enable-runtime-pseudo-reloc", "--disable-runtime-pseudo-reloc",
        "--enable-reloc-section", "--disable-reloc-section",
        "--dynamicbase", "--disable-dynamicbase",
        "--high-entropy-va", "--disable-high-entropy-va",
        "--nxcompat", "--disable-nxcompat",
        "--tsaware", "--disable-tsaware",
        "--large-address-aware", "--disable-large-address-aware",
        "--enable-stdcall-fixup", "--disable-stdcall-fixup",
        "--export-all-symbols", "--exclude-all-symbols",
        "--insert-timestamp", "--no-insert-timestamp", "--dll",
        "--dead_strip", "-dead_strip",
        "--dead_strip_dylibs", "-dead_strip_dylibs",
        "-no_dead_strip_inits_and_terms", "-flat_namespace",
        "-two_levelnamespace", "-single_module", "-multi_module",
        "-no_weak_imports", "-bind_at_load", "-dynamic", "-dylib",
        "-bundle", "-execute", "-preload", "-all_load", "-ObjC",
        "-search_paths_first", "-headerpad_max_install_names",
        "-no_implicit_dylibs", "-no_pie"
    };
    static const char *const k_value[] = {
        "-e", "--entry", "-u", "--undefined", "--require-defined",
        "-init", "--init", "-fini", "--fini", "-z",
        "-rpath", "--rpath", "-soname", "-h", "--soname",
        "-b", "--format", "-m", "--emulation", "-A", "--architecture",
        "--dynamic-linker", "-dynamic-linker",
        "--hash-style", "--sort-section", "--orphan-handling",
        "--section-start", "--defsym", "--wrap",
        "--exclude-libs", "--exclude-symbols", "--auxiliary", "--filter",
        "--export-dynamic-symbol",
        "--image-base", "--stack", "--subsystem",
        "--major-image-version", "--minor-image-version",
        "--major-os-version", "--minor-os-version",
        "--major-subsystem-version", "--minor-subsystem-version",
        "--file-alignment", "--section-alignment", "--heap",
        "-install_name", "--install_name",
        "-compatibility_version", "--compatibility_version",
        "-current_version", "--current_version",
        "-weak_reference_mismatches", "--weak_reference_mismatches", "-arch"
    };
    static const char *const k_attached[] = {
        "--entry=", "--undefined=", "--require-defined=",
        "--init=", "--fini=", "--rpath=", "--soname=",
        "--dynamic-linker=", "--hash-style=", "--sort-section=",
        "--orphan-handling=", "--section-start=", "--defsym=", "--wrap=",
        "--exclude-libs=", "--exclude-symbols=", "--auxiliary=", "--filter=",
        "--export-dynamic-symbol=", "--build-id=", "--color=",
        "--pack-dyn-relocs=", "--thread-count=", "--threads=",
        "--image-base=", "--stack=", "--subsystem=",
        "--major-image-version=", "--minor-image-version=",
        "--major-os-version=", "--minor-os-version=",
        "--major-subsystem-version=", "--minor-subsystem-version=",
        "--file-alignment=", "--section-alignment=", "--heap=",
        "-install_name=", "--install_name=",
        "-compatibility_version=", "--compatibility_version=",
        "-current_version=", "--current_version=",
        "-weak_reference_mismatches=", "--weak_reference_mismatches=",
        "-rpath=", "-soname=", "-h=", "-z=",
        "-Ttext=", "-Tdata=", "-Tbss=", "-Ttext-segment=", "-Tsection-start=",
        "--enable-auto-image-base=", "-e=", "-u=", "-b=", "-m=", "-A=",
        "-init=", "-fini=", "-arch="
    };
    for (size_t i = 0U; i < sizeof(k_noarg) / sizeof(k_noarg[0]); ++i) {
        if (strcmp(tok, k_noarg[i]) == 0) return 1;
    }
    for (size_t i = 0U; i < sizeof(k_value) / sizeof(k_value[0]); ++i) {
        if (strcmp(tok, k_value[i]) == 0) return 2;
    }
    for (size_t i = 0U; i < sizeof(k_attached) / sizeof(k_attached[0]); ++i) {
        size_t n = strlen(k_attached[i]);
        if (strncmp(tok, k_attached[i], n) == 0 && tok[n] != '\0') return 1;
    }
    for (size_t i = 0U; i < sizeof(k_value) / sizeof(k_value[0]); ++i) {
        size_t n = strlen(k_value[i]);
        if (strncmp(tok, k_value[i], n) == 0 && tok[n] == '=' && tok[n + 1U] != '\0') {
            return 1;
        }
    }
    if (tok[0] == '-' && tok[1] == 'z' && tok[2] != '\0') {
        return 1; /* -z<keyword> joined form, no file operand */
    }
    return 0;
}

typedef struct {
    bool pending_value;
} link_ld_state_t;

typedef enum {
    LINK_TOK_BAD = 0,
    LINK_TOK_STRING,
    LINK_TOK_FILE
} link_tok_action_t;

static link_tok_action_t link_ld_next_action(link_ld_state_t *st, const char *tok) {
    if (tok == NULL || tok[0] == '\0') {
        return LINK_TOK_BAD;
    }
    if (st->pending_value) {
        st->pending_value = false;
        return LINK_TOK_STRING;
    }
    if (tok[0] == '-') {
        if (link_wl_unsupported(tok)) {
            return LINK_TOK_BAD;
        }
        int kind = link_ld_opt_kind(tok);
        if (kind == 1) {
            return LINK_TOK_STRING;
        }
        if (kind == 2) {
            st->pending_value = true;
            return LINK_TOK_STRING;
        }
        return LINK_TOK_BAD;
    }
    return LINK_TOK_FILE;
}

/* Extract the next comma-separated segment of a -Wl, argument. Returns 1 on a
 * segment, 0 at the end, and -1 for an empty/oversized/trailing segment. */
static int link_wl_next_segment(const char *arg, size_t *pos, char *out, size_t cap) {
    const char *s = arg + *pos;
    if (*s == '\0') {
        return 0;
    }
    const char *comma = strchr(s, ',');
    size_t      len   = (comma != NULL) ? (size_t)(comma - s) : strlen(s);
    if (len == 0U || len >= cap || (comma != NULL && comma[1] == '\0')) {
        return -1;
    }
    memcpy(out, s, len);
    out[len] = '\0';
    if (comma != NULL) {
        *pos = (size_t)(comma - arg) + 1U;
    } else {
        *pos = strlen(arg);
    }
    return 1;
}

typedef struct {
    char  **items;
    size_t  count;
    size_t  cap;
    bool    tried;
    bool    ready;
} cc_pathvec_t;

static void cc_pathvec_free(cc_pathvec_t *d) {
    for (size_t i = 0U; i < d->count; ++i) {
        free(d->items[i]);
    }
    free(d->items);
    memset(d, 0, sizeof(*d));
}

/* NUL-separated directory list used for the default include search path. */
static bool cc_pathvec_push(cc_pathvec_t *d, const char *dir, size_t len);

static bool cc_pathvec_save(const char *path, const cc_pathvec_t *v) {
    size_t total = 0U;
    for (size_t i = 0U; i < v->count; ++i) {
        size_t n = strlen(v->items[i]) + 1U;
        if (total > 256U * 1024U - n) {
            return false;
        }
        total += n;
    }
    if (total == 0U) {
        return fci_write_file_atomic(path, "\0", 1U, 0644U, NULL) == FCI_OK;
    }
    uint8_t *buf = (uint8_t *)malloc(total);
    if (buf == NULL) {
        return false;
    }
    size_t off = 0U;
    for (size_t i = 0U; i < v->count; ++i) {
        size_t n = strlen(v->items[i]) + 1U;
        memcpy(buf + off, v->items[i], n);
        off += n;
    }
    bool ok = fci_write_file_atomic(path, buf, total, 0644U, NULL) == FCI_OK;
    free(buf);
    return ok;
}

/* Returns true when the file was read, even if it holds no directories (the
 * probe may legitimately report an empty list). */
static bool cc_pathvec_load(const char *path, cc_pathvec_t *v) {
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (fci_read_file(path, 256U * 1024U, &data, &len, NULL) != FCI_OK) {
        free(data);
        return false;
    }
    size_t pos = 0U;
    bool   ok  = true;
    while (pos < len) {
        size_t end = pos;
        while (end < len && data[end] != '\0') {
            end++;
        }
        if (end > pos &&
            !cc_pathvec_push(v, (const char *)data + pos, end - pos)) {
            ok = false;
            break;
        }
        pos = end + 1U;
    }
    free(data);
    return ok;
}

static bool cc_is_abs_path(const char *p) {
#if defined(FCI_OS_WINDOWS)
    return p[0] == '/' || p[0] == '\\' ||
           (isalpha((unsigned char)p[0]) != 0 && p[1] == ':');
#else
    return p[0] == '/';
#endif
}

static bool cc_norm_abs_path(const char *cwd, const char *path, char *out, size_t cap);

static bool cc_contains_bytes(const uint8_t *hay, size_t hay_len, const char *needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0U || hay_len < nlen) {
        return false;
    }
    for (size_t i = 0U; i + nlen <= hay_len; ++i) {
        if (memcmp(hay + i, needle, nlen) == 0) {
            return true;
        }
    }
    return false;
}

typedef struct {
    const char *const *parse_argv;
    size_t             parse_argc;
    cc_pathvec_t      *defaults;
} link_resolve_t;

static bool link_hash_candidate(const char *path, fci_statcache_t *sc,
                                fci_blake3_t *acc, bool *hash_error, unsigned depth,
                                const link_resolve_t *resolve);
static bool link_library_digest(const char *const *parse_argv, size_t parse_argc,
                                const char *name, fci_statcache_t *sc,
                                cc_pathvec_t *defaults, fci_digest_t *out,
                                bool *hash_error, unsigned depth);

typedef struct {
    char     path[FCI_MAX_PATH];
    uint64_t size;
    int64_t  mtime_ns;
    bool     valid;
} cc_tool_entry_t;

enum { CC_TOOL_COUNT = 7 };

typedef struct {
    cc_tool_entry_t tools[CC_TOOL_COUNT];
} cc_toolset_t;

static bool cc_toolset_get(const char *const *parse_argv, size_t parse_argc,
                           const char *cdir, const cc_compiler_info_t *cinfo,
                           cc_toolset_t *out);
static void cc_toolset_hash(fci_blake3_t *h, const cc_toolset_t *ts);

static void hash_toolchain_overrides(fci_blake3_t *h, const char *const *argv, size_t argc);

static void link_ld_skip_ws(const uint8_t *data, size_t len, size_t *pos) {
    size_t p = *pos;
    for (;;) {
        while (p < len && (data[p] == ' ' || data[p] == '\t' || data[p] == '\r' ||
                           data[p] == '\n' || data[p] == '\f' || data[p] == '\v')) {
            p++;
        }
        if (p + 1U < len && data[p] == '/' && data[p + 1U] == '*') {
            p += 2U;
            while (p + 1U < len && !(data[p] == '*' && data[p + 1U] == '/')) p++;
            p = (p + 1U < len) ? (p + 2U) : len;
            continue;
        }
        if (p < len && data[p] == '#') {
            while (p < len && data[p] != '\n') p++;
            continue;
        }
        break;
    }
    *pos = p;
}

static bool link_ld_looks_like_file(const char *tok) {
    if (tok == NULL || tok[0] == '\0' || tok[0] == '-' || strchr(tok, '*') != NULL) {
        return false;
    }
    if (strchr(tok, '/') != NULL || strchr(tok, '\\') != NULL) {
        return true;
    }
    static const char *const k_exts[] = {
        ".a", ".so", ".dylib", ".tbd", ".o", ".obj", ".lib", ".dll", ".lo", ".la"
    };
    size_t l = strlen(tok);
    for (size_t i = 0U; i < sizeof(k_exts) / sizeof(k_exts[0]); ++i) {
        size_t el = strlen(k_exts[i]);
        if (l > el && strcmp(tok + l - el, k_exts[i]) == 0) return true;
    }
    return strstr(tok, ".so.") != NULL;
}

static bool link_ld_word_byte(uint8_t c) {
    return isalnum((unsigned char)c) != 0 || strchr("/._-+:\\", (int)c) != NULL;
}

typedef enum {
    LINK_LD_TOK_EOF = 0,
    LINK_LD_TOK_WORD,
    LINK_LD_TOK_STRING,
    LINK_LD_TOK_PUNCT
} link_ld_tok_kind_t;

typedef struct {
    link_ld_tok_kind_t kind;
    uint8_t            punct;
    bool               over;
    char               text[FCI_MAX_PATH];
} link_ld_tok_t;

static void link_ld_next_tok(const uint8_t *data, size_t len, size_t *pos,
                             link_ld_tok_t *tok) {
    memset(tok, 0, sizeof(*tok));
    link_ld_skip_ws(data, len, pos);
    size_t p = *pos;
    if (p >= len) {
        tok->kind = LINK_LD_TOK_EOF;
        return;
    }
    uint8_t c = data[p];
    if (c == (uint8_t)'"' || c == (uint8_t)'\'') {
        uint8_t q = c;
        p++;
        size_t n = 0U;
        while (p < len && data[p] != q) {
            uint8_t ch = data[p++];
            if (ch == (uint8_t)'\\' && p < len) {
                uint8_t next = data[p];
                if (next == q || next == (uint8_t)'\\' || next == (uint8_t)' ' ||
                    next == (uint8_t)'\t' || next == (uint8_t)'\n') {
                    ch = data[p++];
                }
            }
            if (n + 1U < sizeof(tok->text)) tok->text[n++] = (char)ch;
            else tok->over = true;
        }
        if (p < len) p++;
        tok->text[n] = '\0';
        tok->kind = LINK_LD_TOK_STRING;
        *pos = p;
        return;
    }
    if (link_ld_word_byte(c)) {
        size_t s = p;
        while (p < len && link_ld_word_byte(data[p])) {
            if (data[p] == (uint8_t)'/' && p + 1U < len && data[p + 1U] == (uint8_t)'*') {
                break;
            }
            p++;
        }
        size_t n = p - s;
        if (n >= sizeof(tok->text)) {
            n = sizeof(tok->text) - 1U;
            tok->over = true;
        }
        memcpy(tok->text, data + s, n);
        tok->text[n] = '\0';
        tok->kind = LINK_LD_TOK_WORD;
        *pos = p;
        return;
    }
    tok->kind  = LINK_LD_TOK_PUNCT;
    tok->punct = c;
    *pos = p + 1U;
}

static bool link_ld_input_cmd(const char *word) {
    return strcmp(word, "GROUP") == 0 || strcmp(word, "INPUT") == 0 ||
           strcmp(word, "AS_NEEDED") == 0;
}

static bool link_ld_single_cmd(const char *word) {
    return strcmp(word, "STARTUP") == 0 || strcmp(word, "INCLUDE") == 0;
}

static bool link_ld_skip_cmd(const char *word) {
    static const char *const k_cmds[] = {
        "SEARCH_DIR", "OUTPUT_FORMAT", "OUTPUT_ARCH", "TARGET", "OUTPUT",
        "ENTRY", "EXTERN", "PROVIDE", "PROVIDE_HIDDEN", "ASSERT", "NOCROSSREFS",
        "LD_FEATURE"
    };
    for (size_t i = 0U; i < sizeof(k_cmds) / sizeof(k_cmds[0]); ++i) {
        if (strcmp(word, k_cmds[i]) == 0) return true;
    }
    return false;
}

static bool link_ld_group_flag(const char *ref) {
    static const char *const k_flags[] = {
        "--start-group", "--end-group", "--whole-archive", "--no-whole-archive",
        "--as-needed", "--no-as-needed", "-Bstatic", "-Bdynamic", "--push-state",
        "--pop-state"
    };
    for (size_t i = 0U; i < sizeof(k_flags) / sizeof(k_flags[0]); ++i) {
        if (strcmp(ref, k_flags[i]) == 0) return true;
    }
    return false;
}

static bool link_hash_ld_ref(const char *dir, const char *ref,
                             fci_statcache_t *sc, fci_blake3_t *acc,
                             bool *hash_error, unsigned depth,
                             const link_resolve_t *resolve) {
    if (ref[0] == '\0') {
        return true;
    }
    if (ref[0] == '-') {
        if (strncmp(ref, "-l", 2U) == 0 && ref[2] != '\0' &&
            resolve != NULL && resolve->parse_argv != NULL &&
            resolve->parse_argc > 0U) {
            fci_digest_t ld;
            if (!link_library_digest(resolve->parse_argv, resolve->parse_argc,
                                     ref + 2, sc, resolve->defaults, &ld,
                                     hash_error, depth + 1U)) {
                *hash_error = true;
                return false;
            }
            hash_str(acc, "ld-script-lib");
            hash_str(acc, ref);
            fci_blake3_update(acc, ld.bytes, 32U);
            return true;
        }
        if (link_ld_group_flag(ref)) {
            return true;
        }
        *hash_error = true;
        return false;
    }
    fci_stat_t st;
    if (cc_is_abs_path(ref)) {
        if (fci_stat(ref, &st) != FCI_OK || !st.exists || st.is_dir) {
            *hash_error = true;
            return false;
        }
        return link_hash_candidate(ref, sc, acc, hash_error, depth + 1U, resolve);
    }
    /* Relative names inside linker scripts have been seen resolved both
     * relative to the script directory and to the current directory. Hash all
     * existing candidates (over-approximation) so either interpretation is
     * covered, and refuse to cache if none resolves. Bare filenames (no slash)
     * are additionally searched through the linker's library path. */
    bool found = false;
    if (fci_stat(ref, &st) == FCI_OK && st.exists && !st.is_dir) {
        found = true;
        if (!link_hash_candidate(ref, sc, acc, hash_error, depth + 1U, resolve)) {
            return false;
        }
    }
    char full[FCI_MAX_PATH];
    if (fci_path_join(full, sizeof(full), dir, ref) == FCI_OK &&
        fci_stat(full, &st) == FCI_OK && st.exists && !st.is_dir) {
        found = true;
        if (!link_hash_candidate(full, sc, acc, hash_error, depth + 1U, resolve)) {
            return false;
        }
    }
    bool bare = strchr(ref, '/') == NULL && strchr(ref, '\\') == NULL;
    if (bare && resolve != NULL && resolve->parse_argv != NULL &&
        resolve->parse_argc > 0U && strlen(ref) + 2U < FCI_MAX_PATH) {
        char exact[FCI_MAX_PATH];
        exact[0] = ':';
        (void)snprintf(exact + 1, sizeof(exact) - 1U, "%s", ref);
        fci_digest_t ld;
        if (link_library_digest(resolve->parse_argv, resolve->parse_argc, exact,
                                sc, resolve->defaults, &ld, hash_error,
                                depth + 1U)) {
            found = true;
            hash_str(acc, "ld-script-search");
            hash_str(acc, ref);
            fci_blake3_update(acc, ld.bytes, 32U);
        } else if (*hash_error) {
            return false;
        }
    }
    if (!found) {
        *hash_error = true;
        return false;
    }
    return true;
}

/* GNU ld reads small text scripts such as libc.so, which in turn name the real
 * shared object and the static helper libraries. Hash those referenced files
 * too, otherwise a glibc/library update leaves the link key unchanged. Both
 * absolute and relative (script-dir/CWD) filenames are followed; unresolved
 * file-looking references make the link uncacheable instead of stale. */
static void link_path_dirname(const char *path, char *dir, size_t cap) {
    if (cap == 0U) return;
    const char *slash  = strrchr(path, '/');
    const char *bslash = strrchr(path, '\\');
    if (bslash != NULL && (slash == NULL || bslash > slash)) {
        slash = bslash;
    }
    if (slash == NULL) {
        dir[0] = '.';
        dir[1] = '\0';
        return;
    }
    size_t n = (size_t)(slash - path);
    if (n == 0U) {
        if (cap >= 2U) {
            dir[0] = slash[0];
            dir[1] = '\0';
        } else {
            dir[0] = '\0';
        }
        return;
    }
    if (n < cap) {
        memcpy(dir, path, n);
        dir[n] = '\0';
    } else {
        dir[0] = '.';
        dir[1] = '\0';
    }
}

static bool link_hash_ld_script(const char *path, const uint8_t *data, size_t len,
                                fci_statcache_t *sc, fci_blake3_t *acc,
                                bool *hash_error, unsigned depth,
                                const link_resolve_t *resolve) {
    if (len < 4U || len > 64U * 1024U) {
        return true;
    }
    if (memchr(data, 0, len) != NULL) {
        return true;
    }
    if ((data[0] == 0x7fU && data[1] == 'E' && data[2] == 'L' && data[3] == 'F') ||
        (data[0] == 'M' && data[1] == 'Z') ||
        (data[0] == 0xcfU && data[1] == 0xfaU && data[2] == 0xedU && data[3] == 0xfeU) ||
        (data[0] == 0xcaU && data[1] == 0xfeU && data[2] == 0xbaU && data[3] == 0xbeU) ||
        (data[0] == '!' && len >= 8U && memcmp(data, "!<arch>\n", 8U) == 0) ||
        (data[0] == '!' && len >= 8U && memcmp(data, "!<thin>\n", 8U) == 0)) {
        return true;
    }
    if (!cc_contains_bytes(data, len, "GROUP") &&
        !cc_contains_bytes(data, len, "INPUT") &&
        !cc_contains_bytes(data, len, "AS_NEEDED") &&
        !cc_contains_bytes(data, len, "STARTUP") &&
        !cc_contains_bytes(data, len, "INCLUDE") &&
        !cc_contains_bytes(data, len, "SECTIONS") &&
        !cc_contains_bytes(data, len, "MEMORY") &&
        !cc_contains_bytes(data, len, "OUTPUT_FORMAT") &&
        !cc_contains_bytes(data, len, "SEARCH_DIR") &&
        !cc_contains_bytes(data, len, "GNU ld script")) {
        return true;
    }
    if (depth >= 6U) {
        *hash_error = true;
        return false;
    }

    char dir[FCI_MAX_PATH];
    link_path_dirname(path, dir, sizeof(dir));

    enum {
        LINK_LD_PEND_NONE = 0,
        LINK_LD_PEND_INPUT,
        LINK_LD_PEND_SINGLE,
        LINK_LD_PEND_SKIP
    };
    int      pending = LINK_LD_PEND_NONE;
    int      paren = 0;
    int      skip_paren = 0;
    int      input_starts[16];
    int      input_n = 0;
    size_t   p = 0U;
    unsigned refs = 0U;
    for (;;) {
        link_ld_tok_t tok;
        link_ld_next_tok(data, len, &p, &tok);
        if (tok.kind == LINK_LD_TOK_EOF) break;
        if (skip_paren > 0) {
            if (tok.kind == LINK_LD_TOK_PUNCT) {
                if (tok.punct == (uint8_t)'(') skip_paren++;
                else if (tok.punct == (uint8_t)')') skip_paren--;
            }
            continue;
        }
        if (pending == LINK_LD_PEND_SKIP) {
            pending = LINK_LD_PEND_NONE;
            if (tok.kind == LINK_LD_TOK_PUNCT && tok.punct == (uint8_t)'(') {
                skip_paren = 1;
                continue;
            }
        }
        if (pending == LINK_LD_PEND_INPUT) {
            if (tok.kind == LINK_LD_TOK_PUNCT && tok.punct == (uint8_t)'(') {
                pending = LINK_LD_PEND_NONE;
                paren++;
                if (input_n >= (int)(sizeof(input_starts) / sizeof(input_starts[0]))) {
                    *hash_error = true;
                    return false;
                }
                input_starts[input_n++] = paren;
                continue;
            }
            pending = LINK_LD_PEND_NONE;
        } else if (pending == LINK_LD_PEND_SINGLE) {
            if (tok.kind == LINK_LD_TOK_PUNCT && tok.punct == (uint8_t)'(') {
                continue;
            }
            if (tok.kind == LINK_LD_TOK_PUNCT && tok.punct == (uint8_t)')') {
                pending = LINK_LD_PEND_NONE;
                continue;
            }
            if (tok.kind == LINK_LD_TOK_STRING || tok.kind == LINK_LD_TOK_WORD) {
                pending = LINK_LD_PEND_NONE;
                if (tok.over || ++refs > 64U) {
                    *hash_error = true;
                    return false;
                }
                if (!link_hash_ld_ref(dir, tok.text, sc, acc, hash_error, depth,
                                      resolve)) {
                    return false;
                }
                continue;
            }
            pending = LINK_LD_PEND_NONE;
        }
        if (tok.kind == LINK_LD_TOK_PUNCT) {
            if (tok.punct == (uint8_t)'(') {
                paren++;
            } else if (tok.punct == (uint8_t)')') {
                if (paren > 0) paren--;
                while (input_n > 0 && input_starts[input_n - 1] > paren) input_n--;
            }
            continue;
        }
        bool in_input = input_n > 0;
        if (tok.kind == LINK_LD_TOK_WORD) {
            if (link_ld_input_cmd(tok.text)) {
                pending = LINK_LD_PEND_INPUT;
                continue;
            }
            if (link_ld_single_cmd(tok.text)) {
                pending = LINK_LD_PEND_SINGLE;
                continue;
            }
            if (link_ld_skip_cmd(tok.text)) {
                pending = LINK_LD_PEND_SKIP;
                continue;
            }
        }
        if (!in_input && !link_ld_looks_like_file(tok.text)) {
            continue;
        }
        if (tok.over || ++refs > 64U) {
            *hash_error = true;
            return false;
        }
        if (!link_hash_ld_ref(dir, tok.text, sc, acc, hash_error, depth, resolve)) {
            return false;
        }
    }
    return true;
}

enum {
    LINK_SCRIPT_MAX_BYTES     = 64U * 1024U,
    LINK_THIN_ARCHIVE_MAX     = 16U * 1024U * 1024U,
    LINK_THIN_MEMBER_MAX      = 100000U
};

static bool link_read_file_prefix(const char *path, uint8_t *out, size_t n) {
#if defined(FCI_OS_WINDOWS)
    HANDLE h = fci_win_open_file(path, GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD got = 0U;
    bool ok = ReadFile(h, out, (DWORD)n, &got, NULL) != 0 && got == (DWORD)n;
    CloseHandle(h);
    return ok;
#else
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    size_t got = 0U;
    while (got < n) {
        ssize_t r = read(fd, out + got, n - got);
        if (r <= 0) break;
        got += (size_t)r;
    }
    (void)close(fd);
    return got == n;
#endif
}

static bool link_ld_decimal(const uint8_t *field, size_t n, uint64_t *out) {
    size_t i = 0U;
    while (i < n && (field[i] == ' ' || field[i] == '\t')) i++;
    uint64_t v = 0U;
    bool any = false;
    while (i < n && field[i] >= '0' && field[i] <= '9') {
        unsigned d = (unsigned)(field[i] - '0');
        if (v > (UINT64_MAX - d) / 10U) return false;
        v = v * 10U + d;
        any = true;
        i++;
    }
    while (i < n && (field[i] == ' ' || field[i] == '\t' || field[i] == '\0')) i++;
    if (!any || i != n) return false;
    *out = v;
    return true;
}

static bool link_thin_name_at(const uint8_t *tab, size_t tab_len, uint64_t off,
                              char *out, size_t cap) {
    if (tab == NULL || off >= (uint64_t)tab_len) {
        return false;
    }
    size_t s = (size_t)off;
    size_t e = s;
    while (e < tab_len && tab[e] != '\n' && tab[e] != '\0') e++;
    size_t len = e - s;
    if (len > 0U && tab[s + len - 1U] == '/') len--;
    if (len == 0U || len + 1U > cap) {
        return false;
    }
    memcpy(out, tab + s, len);
    out[len] = '\0';
    return true;
}

/* GNU/LLVM thin archives store member paths instead of member bytes, so the
 * archive digest alone does not change when a referenced object is rebuilt.
 * Hash every external member's content (transitively) or make the link
 * uncacheable when the thin archive cannot be parsed/resolved. */
static bool link_hash_thin_archive(const char *path, const uint8_t *data, size_t len,
                                   fci_statcache_t *sc, fci_blake3_t *acc,
                                   bool *hash_error, unsigned depth,
                                   const link_resolve_t *resolve) {
    if (len < 8U || memcmp(data, "!<thin>\n", 8U) != 0) {
        return true;
    }
    if (depth >= 8U) {
        *hash_error = true;
        return false;
    }
    char dir[FCI_MAX_PATH];
    link_path_dirname(path, dir, sizeof(dir));

    const uint8_t *longtab = NULL;
    size_t         longlen = 0U;
    size_t         pos     = 8U;
    unsigned       members = 0U;
    while (pos < len) {
        if (len - pos < 60U || data[pos + 58U] != (uint8_t)'`' ||
            data[pos + 59U] != (uint8_t)'\n') {
            *hash_error = true;
            return false;
        }
        const uint8_t *hdr = data + pos;
        char           name[17];
        size_t         nn = 16U;
        while (nn > 0U && (hdr[nn - 1U] == ' ' || hdr[nn - 1U] == '\0')) nn--;
        memcpy(name, hdr, nn);
        name[nn] = '\0';
        uint64_t msize = 0U;
        if (!link_ld_decimal(hdr + 48U, 10U, &msize)) {
            *hash_error = true;
            return false;
        }
        pos += 60U;

        bool symtab = strcmp(name, "/") == 0 || strcmp(name, "/SYM64/") == 0 ||
                      strcmp(name, "//SYM64/") == 0;
        bool ltab = strcmp(name, "//") == 0;
        if (symtab || ltab) {
            if (msize > (uint64_t)(len - pos)) {
                *hash_error = true;
                return false;
            }
            if (ltab) {
                longtab = data + pos;
                longlen = (size_t)msize;
            }
            pos += (size_t)msize;
            if ((pos & 1U) != 0U && pos < len) pos++;
            continue;
        }

        char member[FCI_MAX_PATH];
        if (name[0] == '/' && name[1] >= '0' && name[1] <= '9') {
            uint64_t off = 0U;
            for (const char *q = name + 1; *q != '\0'; ++q) {
                if (*q < '0' || *q > '9') {
                    *hash_error = true;
                    return false;
                }
                unsigned d = (unsigned)(*q - '0');
                if (off > (UINT64_MAX - d) / 10U) {
                    *hash_error = true;
                    return false;
                }
                off = off * 10U + d;
            }
            if (!link_thin_name_at(longtab, longlen, off, member, sizeof(member))) {
                *hash_error = true;
                return false;
            }
        } else if (name[0] == '/' || name[0] == '#' || name[0] == '\0') {
            *hash_error = true;
            return false;
        } else {
            size_t ml = strlen(name);
            while (ml > 0U && name[ml - 1U] == '/') name[--ml] = '\0';
            if (ml == 0U || ml + 1U > sizeof(member)) {
                *hash_error = true;
                return false;
            }
            memcpy(member, name, ml + 1U);
        }
        if (++members > LINK_THIN_MEMBER_MAX) {
            *hash_error = true;
            return false;
        }
        if (!link_hash_ld_ref(dir, member, sc, acc, hash_error, depth, resolve)) {
            return false;
        }
    }
    if (pos != len) {
        *hash_error = true;
        return false;
    }
    return true;
}

/* Deterministic digest of a regular (non-thin) ar archive. Member header
 * timestamps/uid/gid differ between otherwise identical builds (notably
 * Apple ar), which broke link-cache hits; the linker does not use those fields.
 * Everything else, including member names, modes, contents, order and padding,
 * is hashed. Returns false for non-ar or malformed input so callers fall back
 * to the raw content digest. */
static bool link_hash_ar_semantic(const char *path, fci_digest_t *out) {
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        return false;
    }
    uint8_t magic[8];
    if (fread(magic, 1U, 8U, fp) != 8U || memcmp(magic, "!<arch>\n", 8U) != 0) {
        fclose(fp);
        return false;
    }
    fci_blake3_t h;
    fci_blake3_init(&h);
    hash_str(&h, "fastci-ar-semantic-v1");
    fci_blake3_update(&h, magic, 8U);
    bool     ok = true;
    uint8_t  hdr[60];
    uint8_t  buf[65536];
    for (;;) {
        size_t got = fread(hdr, 1U, sizeof(hdr), fp);
        if (got == 0U) {
            if (feof(fp)) {
                break;
            }
            ok = false;
            break;
        }
        if (got != sizeof(hdr) || hdr[58] != (uint8_t)'`' || hdr[59] != (uint8_t)'\n') {
            ok = false;
            break;
        }
        uint64_t msize = 0U;
        bool     any   = false;
        for (size_t i = 48U; i < 58U; ++i) {
            uint8_t c = hdr[i];
            if (c == (uint8_t)' ') {
                if (any) {
                    break;
                }
                continue;
            }
            if (c < (uint8_t)'0' || c > (uint8_t)'9') {
                ok = false;
                break;
            }
            if (msize > (UINT64_MAX - 9U) / 10U) {
                ok = false;
                break;
            }
            msize = msize * 10U + (uint64_t)(c - (uint8_t)'0');
            any = true;
        }
        if (!ok || !any) {
            ok = false;
            break;
        }
        memset(hdr + 16U, 0, 24U); /* date, uid, gid are not linked */
        fci_blake3_update(&h, hdr, sizeof(hdr));
        uint64_t rem = msize;
        while (rem > 0U) {
            size_t want = rem > (uint64_t)sizeof(buf) ? sizeof(buf) : (size_t)rem;
            if (fread(buf, 1U, want, fp) != want) {
                ok = false;
                break;
            }
            fci_blake3_update(&h, buf, want);
            rem -= (uint64_t)want;
        }
        if (!ok) {
            break;
        }
        if ((msize & 1U) != 0U) {
            uint8_t pad = 0U;
            if (fread(&pad, 1U, 1U, fp) != 1U) {
                ok = false;
                break;
            }
            fci_blake3_update(&h, &pad, 1U);
        }
    }
    fclose(fp);
    if (!ok) {
        return false;
    }
    fci_blake3_final(&h, out);
    return true;
}

/* Hash the transitive contents of a linker script or thin archive input.
 * Returns false only when an input cannot be safely modeled; ordinary binary
 * inputs return true. */
static bool link_hash_file_refs(const char *path, fci_statcache_t *sc,
                                fci_blake3_t *acc, bool *hash_error, unsigned depth,
                                const link_resolve_t *resolve) {
    if (depth >= 8U) {
        *hash_error = true;
        return false;
    }
    fci_stat_t st;
    if (fci_stat(path, &st) != FCI_OK || !st.exists || st.is_dir ||
        st.size < 4U) {
        return true;
    }
    if (st.size <= (uint64_t)LINK_SCRIPT_MAX_BYTES) {
        uint8_t *data = NULL;
        size_t   len  = 0U;
        if (fci_read_file(path, LINK_SCRIPT_MAX_BYTES, &data, &len, NULL) != FCI_OK ||
            data == NULL) {
            free(data);
            return true;
        }
        bool ok;
        if (len >= 8U && memcmp(data, "!<thin>\n", 8U) == 0) {
            ok = link_hash_thin_archive(path, data, len, sc, acc, hash_error, depth,
                                        resolve);
        } else {
            ok = link_hash_ld_script(path, data, len, sc, acc, hash_error, depth,
                                     resolve);
        }
        free(data);
        return ok;
    }

    uint8_t magic[8];
    if (!link_read_file_prefix(path, magic, sizeof(magic)) ||
        memcmp(magic, "!<thin>\n", 8U) != 0) {
        return true;
    }
    if (st.size > (uint64_t)LINK_THIN_ARCHIVE_MAX) {
        *hash_error = true;
        return false;
    }
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (fci_read_file(path, LINK_THIN_ARCHIVE_MAX, &data, &len, NULL) != FCI_OK ||
        data == NULL || len < 8U) {
        free(data);
        *hash_error = true;
        return false;
    }
    bool ok = link_hash_thin_archive(path, data, len, sc, acc, hash_error, depth,
                                     resolve);
    free(data);
    return ok;
}

/* Hash a file input named by a linker option stream (-Wl, or -Xlinker).
 * Existence and content are checked directly; bare filenames are also resolved
 * through the linker search paths. Archives/scripts recurse through
 * link_hash_file_refs so thin archives and ld scripts invalidate the key. */
static bool link_hash_linker_file(const char *path, fci_statcache_t *sc,
                                  fci_blake3_t *acc, bool *hash_error,
                                  const link_resolve_t *resolve) {
    fci_stat_t st;
    if (fci_stat(path, &st) == FCI_OK && st.exists && !st.is_dir) {
        fci_digest_t fd;
        fci_err_t    herr;
        fci_err_clear(&herr);
        if (fci_statcache_hash_file(sc, path, &fd, NULL, NULL, &herr) != FCI_OK) {
            *hash_error = true;
            return false;
        }
        hash_str(acc, "linker-input");
        fci_blake3_update(acc, fd.bytes, 32U);
        bool refs_herr = false;
        if (!link_hash_file_refs(path, sc, acc, &refs_herr, 0U, resolve) ||
            refs_herr) {
            *hash_error = true;
            return false;
        }
        return true;
    }
    if (strchr(path, '/') == NULL && strchr(path, '\\') == NULL &&
        resolve != NULL && resolve->parse_argv != NULL &&
        strlen(path) + 2U < FCI_MAX_PATH) {
        char exact[FCI_MAX_PATH];
        exact[0] = ':';
        (void)snprintf(exact + 1, sizeof(exact) - 1U, "%s", path);
        fci_digest_t ld;
        bool         herr = false;
        if (link_library_digest(resolve->parse_argv, resolve->parse_argc, exact,
                                sc, resolve->defaults, &ld, &herr, 0U)) {
            hash_str(acc, "linker-search");
            hash_str(acc, path);
            fci_blake3_update(acc, ld.bytes, 32U);
            return true;
        }
        if (herr) {
            *hash_error = true;
            return false;
        }
    }
    *hash_error = true;
    return false;
}

static bool link_hash_candidate(const char *path, fci_statcache_t *sc,
                                fci_blake3_t *acc, bool *hash_error, unsigned depth,
                                const link_resolve_t *resolve) {
    fci_digest_t fd;
    if (fci_statcache_hash_file(sc, path, &fd, NULL, NULL, NULL) != FCI_OK) {
        *hash_error = true;
        return false;
    }
    hash_str(acc, path);
    fci_blake3_update(acc, fd.bytes, 32U);
    return link_hash_file_refs(path, sc, acc, hash_error, depth, resolve);
}

enum {
    LINK_TARGET_ELF = 0,
    LINK_TARGET_DARWIN = 1,
    LINK_TARGET_WINDOWS = 2
};

static bool link_ascii_contains_ci(const char *hay, const char *needle) {
    if (hay == NULL || needle == NULL || needle[0] == '\0') {
        return false;
    }
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p != '\0'; ++p) {
        size_t i = 0U;
        while (i < nlen && p[i] != '\0' &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

/* Determine the target library extension family from the host, driver name
 * and explicit target flags. Cross tools that do not match one of the known
 * families return -1 so callers use the conservative all-candidates path. */
static int link_target_family(const char *const *argv, size_t argc) {
    const char *driver = (argc > 0U) ? argv[0] : "";
    const char *base = driver;
    for (const char *p = driver; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    bool win = false;
    bool mac = false;
#if defined(FCI_OS_WINDOWS)
    win = true;
#endif
#if defined(__APPLE__)
    mac = true;
#endif
    if (link_ascii_contains_ci(base, "mingw") ||
        link_ascii_contains_ci(base, "w64") ||
        link_ascii_contains_ci(base, "msvc") ||
        link_ascii_contains_ci(base, "windows")) {
        win = true;
    }
    if (link_ascii_contains_ci(base, "darwin") ||
        link_ascii_contains_ci(base, "apple")) {
        mac = true;
    }
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        const char *t = NULL;
        if (strcmp(a, "--target") == 0 || strcmp(a, "-target") == 0) {
            if (i + 1U < argc) {
                t = argv[++i];
            }
        } else if (strncmp(a, "--target=", 9U) == 0) {
            t = a + 9U;
        } else if (strncmp(a, "-target=", 8U) == 0) {
            t = a + 8U;
        }
        if (t == NULL) {
            continue;
        }
        if (link_ascii_contains_ci(t, "windows") ||
            link_ascii_contains_ci(t, "mingw") ||
            link_ascii_contains_ci(t, "msvc") ||
            link_ascii_contains_ci(t, "win32")) {
            win = true;
        } else if (link_ascii_contains_ci(t, "darwin") ||
                   link_ascii_contains_ci(t, "macos") ||
                   link_ascii_contains_ci(t, "apple") ||
                   link_ascii_contains_ci(t, "ios")) {
            mac = true;
        } else if (link_ascii_contains_ci(t, "linux") ||
                   link_ascii_contains_ci(t, "gnu") ||
                   link_ascii_contains_ci(t, "android") ||
                   link_ascii_contains_ci(t, "freebsd") ||
                   link_ascii_contains_ci(t, "netbsd") ||
                   link_ascii_contains_ci(t, "openbsd")) {
            /* Explicit ELF family target; keep host default. */
        } else {
            return -1;
        }
    }
    if (win && mac) {
        return -1;
    }
    if (win) {
        return LINK_TARGET_WINDOWS;
    }
    if (mac) {
        return LINK_TARGET_DARWIN;
    }
    return LINK_TARGET_ELF;
}

/* Static/-Bstatic/-dn switches (including ones forwarded through -Wl, and
 * -Xlinker) change which archive/import candidate the linker picks; when any
 * of them is present, hash every matching candidate instead of just the
 * dynamic winner. */
static bool link_arg_is_static_switch(const char *p, size_t len) {
    if (p == NULL) return false;
    return (len == 7U && memcmp(p, "-static", 7U) == 0) ||
           (len == 8U && memcmp(p, "--static", 8U) == 0) ||
           (len == 11U && memcmp(p, "-static-pie", 11U) == 0) ||
           (len == 12U && memcmp(p, "--static-pie", 12U) == 0) ||
           (len == 8U && memcmp(p, "-Bstatic", 8U) == 0) ||
           (len == 9U && memcmp(p, "--Bstatic", 9U) == 0) ||
           (len == 3U && memcmp(p, "-dn", 3U) == 0) ||
           (len == 11U && memcmp(p, "-non_shared", 11U) == 0);
}

static bool link_args_need_all_candidates(const char *const *argv, size_t argc) {
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        if (link_arg_is_static_switch(a, strlen(a))) {
            return true;
        }
        const char *p = NULL;
        if (strncmp(a, "-Wl,", 4U) == 0) {
            p = a + 4U;
        } else if (strcmp(a, "-Xlinker") == 0 && i + 1U < argc) {
            const char *x = argv[i + 1U];
            if (link_arg_is_static_switch(x, strlen(x))) return true;
            continue;
        } else if (strncmp(a, "-Xlinker=", 9U) == 0) {
            const char *x = a + 9U;
            if (link_arg_is_static_switch(x, strlen(x))) return true;
            continue;
        }
        while (p != NULL && *p != '\0') {
            const char *end = strchr(p, ',');
            size_t      len = end != NULL ? (size_t)(end - p) : strlen(p);
            if (link_arg_is_static_switch(p, len)) {
                return true;
            }
            p = (end != NULL) ? end + 1 : NULL;
        }
    }
    return false;
}

static bool link_library_dir_digest(const char *dir, const char *name,
                                    fci_statcache_t *sc, fci_blake3_t *acc,
                                    bool *found, bool *hash_error, unsigned depth,
                                    const link_resolve_t *resolve,
                                    bool hash_all, int target_family) {
    char candidate[FCI_MAX_PATH];
    if (name[0] == ':') {
        if (fci_path_join(candidate, sizeof(candidate), dir, name + 1) != FCI_OK) {
            return true;
        }
        fci_stat_t st;
        if (fci_stat(candidate, &st) == FCI_OK && st.exists && !st.is_dir) {
            if (!link_hash_candidate(candidate, sc, acc, hash_error, depth, resolve)) {
                return false;
            }
            *found = true;
        }
        return true;
    }
    char paths[7][FCI_MAX_PATH];
    bool exists[7];
    memset(paths, 0, sizeof(paths));
    memset(exists, 0, sizeof(exists));
    for (size_t f = 0U; f < 7U; ++f) {
        char leaf[256];
        int  n = 0;
        switch (f) {
            case 0: n = snprintf(leaf, sizeof(leaf), "lib%s.a", name); break;
            case 1: n = snprintf(leaf, sizeof(leaf), "lib%s.dll.a", name); break;
            case 2: n = snprintf(leaf, sizeof(leaf), "lib%s.so", name); break;
            case 3: n = snprintf(leaf, sizeof(leaf), "lib%s.dylib", name); break;
            case 4: n = snprintf(leaf, sizeof(leaf), "lib%s.tbd", name); break;
            case 5: n = snprintf(leaf, sizeof(leaf), "%s.lib", name); break;
            default: n = snprintf(leaf, sizeof(leaf), "lib%s.lib", name); break;
        }
        if (n <= 0 || (size_t)n >= sizeof(leaf)) continue;
        if (fci_path_join(paths[f], sizeof(paths[f]), dir, leaf) != FCI_OK) continue;
        fci_stat_t st;
        if (fci_stat(paths[f], &st) == FCI_OK && st.exists && !st.is_dir) {
            exists[f] = true;
        }
    }
    if (hash_all || target_family < 0) {
        for (size_t f = 0U; f < 7U; ++f) {
            if (!exists[f]) continue;
            if (!link_hash_candidate(paths[f], sc, acc, hash_error, depth, resolve)) {
                return false;
            }
            *found = true;
        }
        return true;
    }
    /* Normal dynamic link: the linker picks the first candidate it finds in
     * its own extension order. Hashing only that candidate avoids reading
     * multi-megabyte static archives (e.g. libc.a) that the dynamic link never
     * touches. If several shared/flavor candidates exist (cross-target
     * ambiguity), fall back to hashing all of them. */
    size_t shared_count = 0U;
    size_t shared_idx   = 7U;
    for (size_t f = 1U; f < 7U; ++f) {
        if (exists[f]) {
            shared_count++;
            shared_idx = f;
        }
    }
    size_t winner = 7U;
    static const size_t k_order_elf[]    = {2U, 0U};
    static const size_t k_order_darwin[] = {4U, 3U, 0U};
    static const size_t k_order_windows[] = {1U, 5U, 6U, 0U};
    const size_t *order = k_order_elf;
    size_t order_n = sizeof(k_order_elf) / sizeof(k_order_elf[0]);
    if (target_family == LINK_TARGET_DARWIN) {
        order = k_order_darwin;
        order_n = sizeof(k_order_darwin) / sizeof(k_order_darwin[0]);
    } else if (target_family == LINK_TARGET_WINDOWS) {
        order = k_order_windows;
        order_n = sizeof(k_order_windows) / sizeof(k_order_windows[0]);
    }
    for (size_t i = 0U; i < order_n; ++i) {
        if (exists[order[i]]) {
            winner = order[i];
            break;
        }
    }
    if (winner == 0U) {
        /* Only the static archive is usable in this directory unless some
         * foreign shared candidate is also present (ambiguous family). */
        if (shared_count > 0U) {
            winner = 7U; /* hash all existing candidates below */
        }
    } else if (winner < 7U) {
        if (shared_count == 1U && shared_idx == winner) {
            if (!link_hash_candidate(paths[winner], sc, acc, hash_error, depth, resolve)) {
                return false;
            }
            *found = true;
            return true;
        }
        winner = 7U; /* multiple shared candidates: conservative */
    } else if (shared_count > 0U) {
        winner = 7U;
    }
    if (winner < 7U) {
        if (!link_hash_candidate(paths[winner], sc, acc, hash_error, depth, resolve)) {
            return false;
        }
        *found = true;
        return true;
    }
    for (size_t f = 0U; f < 7U; ++f) {
        if (!exists[f]) continue;
        if (!link_hash_candidate(paths[f], sc, acc, hash_error, depth, resolve)) {
            return false;
        }
        *found = true;
    }
    (void)candidate;
    return true;
}

static bool cc_pathvec_push(cc_pathvec_t *d, const char *dir, size_t len) {
    while (len > 0U && (dir[len - 1U] == ' ' || dir[len - 1U] == '\t' ||
                        dir[len - 1U] == '\r')) {
        len--;
    }
    if (len == 0U || len >= FCI_MAX_PATH || d->count >= 256U) {
        return true;
    }
    char tmp[FCI_MAX_PATH];
    memcpy(tmp, dir, len);
    tmp[len] = '\0';
    if (strcmp(tmp, "=") == 0) {
        return true;
    }
    for (size_t i = 0U; i < d->count; ++i) {
        if (strcmp(d->items[i], tmp) == 0) {
            return true;
        }
    }
    if (d->count == d->cap) {
        size_t ncap = d->cap == 0U ? 32U : d->cap * 2U;
        char **grown = (char **)realloc(d->items, ncap * sizeof(char *));
        if (grown == NULL) {
            return false;
        }
        d->items = grown;
        d->cap   = ncap;
    }
    char *copy = (char *)malloc(len + 1U);
    if (copy == NULL) {
        return false;
    }
    memcpy(copy, tmp, len + 1U);
    d->items[d->count++] = copy;
    return true;
}

/* Parse the `libraries:` line of `<cc> -print-search-dirs`. GCC prefixes the
 * list with '=' and uses ';' on Windows, ':' elsewhere. */
static bool link_libdirs_parse(const char *text, size_t len, cc_pathvec_t *d) {
    const char *line = text;
    const char *end  = text + len;
    while (line < end) {
        const char *nl = memchr(line, '\n', (size_t)(end - line));
        const char *stop = nl != NULL ? nl : end;
        const char *p = line;
        while (p < stop && (*p == ' ' || *p == '\t')) p++;
        if ((size_t)(stop - p) > 10U && memcmp(p, "libraries:", 10U) == 0) {
            p += 10;
            while (p < stop && (*p == ' ' || *p == '\t')) p++;
            if (p < stop && *p == '=') p++;
#if defined(FCI_OS_WINDOWS)
            const char sep = ';';
#else
            const char sep = ':';
#endif
            while (p <= stop) {
                const char *tok_end = p;
                while (tok_end < stop && *tok_end != sep) tok_end++;
                if (!cc_pathvec_push(d, p, (size_t)(tok_end - p))) {
                    return false;
                }
                if (tok_end >= stop) break;
                p = tok_end + 1;
            }
            break;
        }
        line = nl != NULL ? nl + 1 : end;
    }
    return d->count > 0U;
}

/* Ask the driver for its default library search directories, passing through
 * the flags that change them (multilib, sysroot, -B, target). Performed only
 * when a `-l` library was not found in -L or LIBRARY_PATH. */
/* Context for the per-command small side caches (driver library resolution and
 * default library search directories). Set only while computing one link key
 * inside link_implicit_hash; cleared before returning. */
static const char        *g_link_probe_cdir = NULL;
static const fci_digest_t *g_link_probe_key = NULL;

enum {
    LINK_PROBE_CACHE_MAGIC  = 0x31424C46U, /* "FLB1" */
    LINK_PROBE_CACHE_HEADER = 12U,
    LINK_PROBE_CACHE_MAX    = 512U * 1024U
};

static bool link_probe_cache_path(const char *cdir, const fci_digest_t *base,
                                  const char *label, const char *name,
                                  const char *ext, char *out, size_t cap) {
    if (cdir == NULL || cdir[0] == '\0' || base == NULL) {
        return false;
    }
    fci_blake3_t kh;
    fci_blake3_init(&kh);
    fci_blake3_update(&kh, base->bytes, 32U);
    hash_str(&kh, "link-probe-v1");
    hash_str(&kh, label != NULL ? label : "");
    hash_str(&kh, name != NULL ? name : "");
    hash_str(&kh, ext != NULL ? ext : "");
    fci_digest_t dig;
    fci_blake3_final(&kh, &dig);
    char hex[65];
    fci_digest_to_hex(&dig, hex);
    int n = snprintf(out, cap, "%s/linkprobe/%s.dat", cdir, hex);
    if (n <= 0 || (size_t)n >= cap || fci_path_has_parent_ref(out)) {
        return false;
    }
    return true;
}

static bool link_probe_cache_load(const char *path, uint8_t **data_out,
                                  size_t *len_out) {
    uint8_t *raw = NULL;
    size_t   raw_len = 0U;
    if (fci_read_file(path, (size_t)LINK_PROBE_CACHE_HEADER + (size_t)LINK_PROBE_CACHE_MAX,
                      &raw, &raw_len, NULL) != FCI_OK ||
        raw == NULL || raw_len < (size_t)LINK_PROBE_CACHE_HEADER) {
        free(raw);
        return false;
    }
    uint32_t magic = fci_load_le32(raw + 0U);
    uint32_t crc   = fci_load_le32(raw + 4U);
    uint32_t glen  = fci_load_le32(raw + 8U);
    if (magic != (uint32_t)LINK_PROBE_CACHE_MAGIC ||
        (size_t)glen != raw_len - (size_t)LINK_PROBE_CACHE_HEADER ||
        glen > (uint32_t)LINK_PROBE_CACHE_MAX ||
        fci_crc32c(raw + (size_t)LINK_PROBE_CACHE_HEADER, (size_t)glen) != crc) {
        free(raw);
        return false;
    }
    if (glen == 0U) {
        free(raw);
        *data_out = NULL;
        *len_out  = 0U;
        return true;
    }
    uint8_t *out = (uint8_t *)malloc((size_t)glen);
    if (out == NULL) {
        free(raw);
        return false;
    }
    memcpy(out, raw + (size_t)LINK_PROBE_CACHE_HEADER, (size_t)glen);
    free(raw);
    *data_out = out;
    *len_out  = (size_t)glen;
    return true;
}

static void link_probe_cache_store(const char *path, const void *data, size_t len) {
    if (path == NULL || len > (size_t)LINK_PROBE_CACHE_MAX) {
        return;
    }
    char dir[FCI_MAX_PATH];
    link_path_dirname(path, dir, sizeof(dir));
    if (fci_mkdir_p(dir, NULL) != FCI_OK) {
        return;
    }
    size_t   total = (size_t)LINK_PROBE_CACHE_HEADER + len;
    uint8_t *raw   = (uint8_t *)malloc(total);
    if (raw == NULL) {
        return;
    }
    fci_store_le32(raw + 0U, (uint32_t)LINK_PROBE_CACHE_MAGIC);
    fci_store_le32(raw + 8U, (uint32_t)len);
    if (len > 0U) {
        memcpy(raw + (size_t)LINK_PROBE_CACHE_HEADER, data, len);
    }
    fci_store_le32(raw + 4U, fci_crc32c(raw + (size_t)LINK_PROBE_CACHE_HEADER, len));
    (void)fci_write_file_atomic(path, raw, total, 0644U, NULL);
    free(raw);
}

static bool link_libdirs_probe(const char *const *parse_argv, size_t parse_argc,
                               cc_pathvec_t *d) {
    char cache_path[FCI_MAX_PATH + 64U];
    bool use_cache = (g_link_probe_cdir != NULL && g_link_probe_key != NULL &&
                      link_probe_cache_path(g_link_probe_cdir, g_link_probe_key,
                                            "libdirs", NULL, NULL, cache_path,
                                            sizeof(cache_path)));
    if (use_cache) {
        uint8_t *data = NULL;
        size_t   len  = 0U;
        if (link_probe_cache_load(cache_path, &data, &len)) {
            if (len == 0U) {
                free(data);
                return false;
            }
            bool   ok = true;
            size_t pos = 0U;
            size_t before = d->count;
            while (pos < len) {
                const uint8_t *nul = (const uint8_t *)memchr(data + pos, 0, len - pos);
                if (nul == NULL || nul == data + pos) {
                    ok = false;
                    break;
                }
                size_t dlen = (size_t)(nul - (data + pos));
                if (!cc_pathvec_push(d, (const char *)data + pos, dlen)) {
                    ok = false;
                    break;
                }
                pos += dlen + 1U;
            }
            free(data);
            if (ok) {
                return true;
            }
            /* Keep directories collected before this probe (for example
             * -syslibroot entries); only roll back the cached additions. */
            for (size_t ri = before; ri < d->count; ++ri) {
                free(d->items[ri]);
                d->items[ri] = NULL;
            }
            d->count = before;
            (void)fci_remove_file(cache_path);
        }
    }
    char resolved[FCI_MAX_PATH];
    if (!resolve_compiler_path(parse_argv[0], resolved, sizeof(resolved))) {
        return false;
    }
    const char **args = (const char **)calloc(parse_argc + 4U, sizeof(const char *));
    if (args == NULL) {
        return false;
    }
    size_t n = 0U;
    args[n++] = resolved;
    for (size_t i = 1U; i < parse_argc; ++i) {
        const char *a = parse_argv[i];
        if (strcmp(a, "-B") == 0 || strcmp(a, "--sysroot") == 0 ||
            strcmp(a, "-isysroot") == 0 || strcmp(a, "-target") == 0 ||
            strcmp(a, "--target") == 0 || strcmp(a, "--gcc-toolchain") == 0 ||
            strcmp(a, "-resource-dir") == 0) {
            args[n++] = a;
            if (i + 1U < parse_argc) {
                args[n++] = parse_argv[++i];
            }
            continue;
        }
        if (strcmp(a, "-m32") == 0 || strcmp(a, "-m64") == 0 ||
            strcmp(a, "-mx32") == 0 || strcmp(a, "-m16") == 0 ||
            (strncmp(a, "-B", 2U) == 0 && a[2] != '\0') ||
            strncmp(a, "--sysroot=", 10U) == 0 ||
            (strncmp(a, "-isysroot", 9U) == 0 && a[9] != '\0') ||
            strncmp(a, "--target=", 9U) == 0 ||
            strncmp(a, "--gcc-toolchain=", 16U) == 0 ||
            (strncmp(a, "-resource-dir", 13U) == 0 && a[13] != '\0')) {
            args[n++] = a;
        }
    }
    args[n++] = "-print-search-dirs";
    args[n]   = NULL;

    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = args;
    spec.argc             = n;
    spec.timeout_ms       = 5000U;
    spec.max_output_bytes = 256U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    bool ok = false;
    fci_status_t probe_st = fci_proc_run(&spec, &res, NULL);
    if (probe_st == FCI_OK && !res.timed_out &&
        res.exit_code == 0 && res.stdout_buf != NULL && res.stdout_len > 0U) {
        ok = link_libdirs_parse((const char *)res.stdout_buf, res.stdout_len, d);
    }
    if (use_cache && probe_st == FCI_OK && !res.timed_out) {
        if (ok && d->count > 0U) {
            size_t total = 0U;
            for (size_t i = 0U; i < d->count; ++i) {
                total += strlen(d->items[i]) + 1U;
            }
            if (total > 0U && total <= (size_t)LINK_PROBE_CACHE_MAX) {
                uint8_t *buf = (uint8_t *)malloc(total);
                if (buf != NULL) {
                    size_t off = 0U;
                    for (size_t i = 0U; i < d->count; ++i) {
                        size_t l = strlen(d->items[i]) + 1U;
                        memcpy(buf + off, d->items[i], l);
                        off += l;
                    }
                    link_probe_cache_store(cache_path, buf, total);
                    free(buf);
                }
            }
        } else {
            link_probe_cache_store(cache_path, NULL, 0U);
        }
    }
    fci_proc_result_free(&res);
    free(args);
    return ok;
}

/* Resolve `-l<name>` against the command's `-L` directories, LIBRARY_PATH and
 * finally the driver's default library directories, then hash every matching
 * library candidate. */
static bool link_library_digest(const char *const *parse_argv, size_t parse_argc,
                                const char *name, fci_statcache_t *sc,
                                cc_pathvec_t *defaults,
                                fci_digest_t *out, bool *hash_error,
                                unsigned depth) {
    if (name == NULL || name[0] == '\0' || strlen(name) >= 200U) {
        return false;
    }
    link_resolve_t resolve;
    resolve.parse_argv = parse_argv;
    resolve.parse_argc = parse_argc;
    resolve.defaults   = defaults;
    fci_blake3_t acc;
    fci_blake3_init(&acc);
    bool found = false;
    bool hash_all = link_args_need_all_candidates(parse_argv, parse_argc);
    int  family   = hash_all ? -1 : link_target_family(parse_argv, parse_argc);
    for (size_t i = 1U; i < parse_argc; ++i) {
        const char *dir = NULL;
        const char *a   = parse_argv[i];
        if (strcmp(a, "-L") == 0) {
            if (i + 1U >= parse_argc) break;
            dir = parse_argv[++i];
        } else if (strncmp(a, "-L", 2U) == 0 && a[2] != '\0') {
            dir = a + 2;
        }
        if (dir == NULL || dir[0] == '\0') continue;
        if (!link_library_dir_digest(dir, name, sc, &acc, &found, hash_error,
                                     depth, &resolve, hash_all, family)) {
            return false;
        }
        if (found && !hash_all) {
            break;
        }
    }

    const char *lp = found ? NULL : fci_getenv("LIBRARY_PATH");
#if defined(FCI_OS_WINDOWS)
    const char sep = ';';
#else
    const char sep = ':';
#endif
    while (lp != NULL && *lp != '\0') {
        const char *end = strchr(lp, sep);
        size_t      len = end != NULL ? (size_t)(end - lp) : strlen(lp);
        if (len > 0U && len < FCI_MAX_PATH) {
            char dir[FCI_MAX_PATH];
            memcpy(dir, lp, len);
            dir[len] = '\0';
            if (!link_library_dir_digest(dir, name, sc, &acc, &found, hash_error,
                                         depth, &resolve, hash_all, family)) {
                return false;
            }
            if (found && !hash_all) {
                break;
            }
        }
        lp = end != NULL ? end + 1 : NULL;
    }

    if (!found && defaults != NULL) {
        size_t start_idx = 0U;
        for (size_t i = 0U; i < defaults->count; ++i) {
            if (!link_library_dir_digest(defaults->items[i], name, sc, &acc,
                                         &found, hash_error, depth, &resolve,
                                         hash_all, family)) {
                return false;
            }
            if (found && !hash_all) {
                break;
            }
        }
        start_idx = defaults->count;
        if (!found && !defaults->tried) {
            defaults->tried = true;
            defaults->ready = link_libdirs_probe(parse_argv, parse_argc, defaults);
            if (defaults->ready) {
                for (size_t i = start_idx; i < defaults->count; ++i) {
                    if (!link_library_dir_digest(defaults->items[i], name, sc, &acc,
                                                 &found, hash_error, depth, &resolve,
                                                 hash_all, family)) {
                        return false;
                    }
                    if (found && !hash_all) {
                        break;
                    }
                }
            }
        }
    }

    if (!found) {
        return false;
    }
    fci_blake3_final(&acc, out);
    return true;
}

/* Cache a final link command. Input files are hashed by content and output
 * paths are excluded from the key, so the cache is reusable when Ninja/CMake
 * moves the build directory. Only GCC/Clang-style drivers are handled here. */
/* The driver adds startup files (Scrt1.o, crti.o, crtbeginS.o, crtn.o, ...)
 * and runtime libraries (-lc, -lgcc, -lSystem, ...) that never appear on the
 * command line. Updating one of those files in place kept the link key
 * unchanged, so the cache served a stale executable. Ask the driver to print
 * the real link line with -### (nothing is executed) and hash every file and
 * -l library it names. */

/* Split one shell-like token from the -### output. GCC quotes arguments with
 * single quotes, Clang/Windows use double quotes, and spaces may be escaped. */
static bool link_implicit_token(const char *text, size_t len, size_t *pos,
                                char *out, size_t cap, bool *truncated) {
    size_t i = *pos;
    while (i < len && (text[i] == ' ' || text[i] == '\t' ||
                       text[i] == '\r' || text[i] == '\n')) {
        i++;
    }
    *truncated = false;
    if (i >= len) {
        *pos = i;
        return false;
    }
    size_t n = 0U;
    char   quote = '\0';
    if (text[i] == '\'' || text[i] == '"') {
        quote = text[i];
        i++;
    }
    while (i < len) {
        char c = text[i];
        if (quote != '\0') {
            if (c == quote) {
                i++;
                break;
            }
            if (c == '\\' && i + 1U < len &&
                (text[i + 1U] == quote || text[i + 1U] == '\\')) {
                c = text[i + 1U];
                i++;
            }
        } else {
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                break;
            }
            if (c == '\\' && i + 1U < len &&
                (text[i + 1U] == ' ' || text[i + 1U] == '\t' ||
                 text[i + 1U] == '\'' || text[i + 1U] == '"')) {
                c = text[i + 1U];
                i++;
            }
        }
        if (n + 1U < cap) {
            out[n++] = c;
        } else {
            *truncated = true;
        }
        i++;
    }
    out[n] = '\0';
    *pos = i;
    return true;
}

static bool link_implicit_is_file(const char *path) {
    if (has_ext(path, ".o") || has_ext(path, ".obj") || has_ext(path, ".a") ||
        has_ext(path, ".so") || has_ext(path, ".dylib") ||
        has_ext(path, ".tbd") || has_ext(path, ".lib")) {
        return true;
    }
    return strstr(path, ".so.") != NULL;
}

/* Fallback for drivers whose printed line does not include -L directories
 * (notably Apple ld): ask the driver where lib<name> lives and hash that. */
static bool link_implicit_driver_lib(const char *const *base_args, size_t base_argc,
                                     const char *name, fci_statcache_t *sc,
                                     fci_blake3_t *h, bool *hash_error,
                                     const link_resolve_t *resolve) {
    static const char *const k_ext[] = {
        ".tbd", ".dylib", ".so", ".a", ".lib"
    };
    const char **args = (const char **)calloc(base_argc + 2U, sizeof(*args));
    if (args == NULL) {
        return false;
    }
    for (size_t i = 0U; i + 1U < base_argc; ++i) {
        args[i] = base_args[i];
    }
    size_t n = base_argc - 1U; /* drop "-###" */
    bool   found = false;
    for (size_t e = 0U; e < sizeof(k_ext) / sizeof(k_ext[0]) && !found; ++e) {
        char opt[512];
        int  on = snprintf(opt, sizeof(opt), "-print-file-name=lib%s%s", name, k_ext[e]);
        if (on <= 0 || (size_t)on >= sizeof(opt)) {
            continue;
        }
        char cache_path[FCI_MAX_PATH + 64U];
        bool use_cache = (g_link_probe_cdir != NULL && g_link_probe_key != NULL &&
                          link_probe_cache_path(g_link_probe_cdir, g_link_probe_key,
                                                "lib", name, k_ext[e], cache_path,
                                                sizeof(cache_path)));
        char   line[FCI_MAX_PATH];
        bool   have_line = false;
        if (use_cache) {
            uint8_t *data = NULL;
            size_t   len  = 0U;
            if (link_probe_cache_load(cache_path, &data, &len)) {
                if (len == 0U) {
                    free(data);
                    continue; /* cached negative probe */
                }
                if (len < sizeof(line) && memchr(data, 0, len) == NULL) {
                    memcpy(line, data, len);
                    line[len] = '\0';
                    have_line = true;
                }
                free(data);
            }
        }
        if (have_line) {
            fci_stat_t st;
            if (fci_stat(line, &st) != FCI_OK || !st.exists || st.is_dir) {
                (void)fci_remove_file(cache_path);
                have_line = false;
            }
        }
        if (!have_line) {
            args[n]      = opt;
            args[n + 1U] = NULL;
            fci_proc_spec_t spec;
            memset(&spec, 0, sizeof(spec));
            spec.argv             = args;
            spec.argc             = n + 1U;
            spec.timeout_ms       = 5000U;
            spec.max_output_bytes = 8192U;
            fci_proc_result_t res;
            memset(&res, 0, sizeof(res));
            fci_status_t probe_st = fci_proc_run(&spec, &res, NULL);
            if (probe_st != FCI_OK || res.timed_out ||
                res.exit_code != 0 || res.stdout_buf == NULL ||
                res.stdout_len == 0U) {
                fci_proc_result_free(&res);
                continue;
            }
            size_t llen = 0U;
            while (llen < res.stdout_len && llen + 1U < sizeof(line) &&
                   res.stdout_buf[llen] != '\n' && res.stdout_buf[llen] != '\r') {
                line[llen] = res.stdout_buf[llen];
                llen++;
            }
            line[llen] = '\0';
            fci_proc_result_free(&res);
            fci_stat_t pst;
            bool line_exists = (llen != 0U && strcmp(line, opt) != 0 &&
                                fci_stat(line, &pst) == FCI_OK && pst.exists && !pst.is_dir);
            if (use_cache) {
                if (line_exists) {
                    link_probe_cache_store(cache_path, line, llen);
                } else {
                    link_probe_cache_store(cache_path, NULL, 0U);
                }
            }
            if (!line_exists) {
                continue;
            }
        }
        fci_stat_t st;
        if (fci_stat(line, &st) != FCI_OK || !st.exists || st.is_dir) {
            continue;
        }
        hash_str(h, "implicit-lib");
        hash_str(h, name);
        hash_str(h, k_ext[e]);
        if (!link_hash_candidate(line, sc, h, hash_error, 0U, resolve)) {
            found = true;
            break;
        }
        found = true;
    }
    free(args);
    return found;
}

/* Inputs that already appear on the command line are hashed by content in the
 * main link key loop; hashing their path here would break cross-build-dir
 * reuse for the same object contents. */
static bool link_implicit_in_argv(const char *const *argv, size_t argc,
                                  const char *tok) {
    for (size_t i = 1U; i < argc; ++i) {
        if (strcmp(argv[i], tok) == 0) {
            return true;
        }
    }
    return false;
}

/* Clang prints the absolute linker path as the first token of its -### line,
 * including the linker selected by -fuse-ld=/--ld-path. Hash that file's stat
 * so an in-place update of the real linker invalidates the key. */
static bool link_is_linker_basename(const char *path) {
    const char *s1 = strrchr(path, '/');
    const char *s2 = strrchr(path, '\\');
    const char *b  = (s1 > s2) ? (s1 + 1) : ((s2 != NULL) ? (s2 + 1) : path);
    char        base[64];
    size_t      n = strlen(b);
    if (n > 4U && cc_ascii_ieq(b + n - 4U, ".exe")) {
        n -= 4U;
    }
    if (n == 0U || n >= sizeof(base)) {
        return false;
    }
    memcpy(base, b, n);
    base[n] = '\0';
    static const char *const k_names[] = {
        "collect2", "ld", "ld.lld", "ld.gold", "ld.bfd",
        "ld64", "ld64.lld", "lld-link", "mold", "wasm-ld"
    };
    for (size_t i = 0U; i < sizeof(k_names) / sizeof(k_names[0]); ++i) {
        if (cc_ascii_ieq(base, k_names[i])) {
            return true;
        }
    }
    return false;
}

/* Cache the compiler driver's `-###` expansion that names implicit linker
 * inputs. For Clang/Fil-C this spawns the whole driver on every link-cache
 * lookup (tens of ms on macOS/Windows, ~180 ms on slow WSL); for GCC it is
 * smaller but still a process spawn per link. The expansion is a pure function
 * of compiler identity, toolchain, full argv and the effective environment, so
 * a CRC32C-protected record under <cdir>/linkdirs/ is safe to reuse. Every
 * implicit input is still re-hashed on each link lookup; only the expansion
 * discovery is skipped. */
enum {
    LINK_CMD_CACHE_MAGIC  = 0x31434C46U, /* "FCL1" */
    LINK_CMD_CACHE_HEADER = 12U,
    LINK_CMD_CACHE_MAX    = 1024U * 1024U
};

static bool link_cmd_cache_key(const fci_blake3_t *prefix_h,
                               const char *const *args, size_t argc,
                               fci_digest_t *out) {
    fci_env_snapshot_t snap;
    fci_err_t          e;
    fci_err_clear(&e);
    if (fci_env_snapshot_build(NULL, 0U, &snap, &e) != FCI_OK) {
        return false;
    }
    fci_blake3_t ck = *prefix_h;
    hash_str(&ck, "link-cmd-v1");
    for (size_t i = 0U; i < argc; ++i) {
        hash_str(&ck, args[i] != NULL ? args[i] : "");
    }
    char cwd[FCI_MAX_PATH];
    if (fci_getcwd(cwd, sizeof(cwd), NULL) != FCI_OK) {
        cwd[0] = '\0';
    }
    hash_str(&ck, "cwd");
    hash_str(&ck, cwd);
    uint64_t envc = 0U;
    for (size_t i = 0U; i < snap.count; ++i) {
        const char *k = snap.entries[i].key;
        /* Shell bookkeeping variables change per invocation without affecting
         * compiler driver output; all real environment inputs are hashed. */
        if (strcmp(k, "_") == 0 || strcmp(k, "SHLVL") == 0 ||
            strcmp(k, "OLDPWD") == 0) {
            continue;
        }
        envc++;
    }
    uint8_t le[8];
    fci_store_le64(le, envc);
    fci_blake3_update(&ck, le, 8U);
    for (size_t i = 0U; i < snap.count; ++i) {
        const char *k = snap.entries[i].key;
        if (strcmp(k, "_") == 0 || strcmp(k, "SHLVL") == 0 ||
            strcmp(k, "OLDPWD") == 0) {
            continue;
        }
        hash_str(&ck, k);
        hash_str(&ck, snap.entries[i].val);
    }
    fci_blake3_final(&ck, out);
    fci_env_snapshot_free(&snap);
    return true;
}

static bool link_cmd_cache_path(const char *cdir, const fci_digest_t *key,
                                char *dir_out, size_t dir_cap,
                                char *path_out, size_t path_cap) {
    if (cdir == NULL || cdir[0] == '\0' || key == NULL) {
        return false;
    }
    char hex[65];
    fci_digest_to_hex(key, hex);
    int dn = snprintf(dir_out, dir_cap, "%s/linkdirs", cdir);
    int pn = snprintf(path_out, path_cap, "%s/linkdirs/%s.lch", cdir, hex);
    if (dn <= 0 || (size_t)dn >= dir_cap || pn <= 0 || (size_t)pn >= path_cap) {
        return false;
    }
    return !fci_path_has_parent_ref(dir_out) && !fci_path_has_parent_ref(path_out);
}

static bool link_cmd_cache_load(const char *cdir, const fci_digest_t *key,
                                char **text_out, size_t *len_out) {
    char     dir[FCI_MAX_PATH];
    char     path[FCI_MAX_PATH + 96U];
    if (!link_cmd_cache_path(cdir, key, dir, sizeof(dir), path, sizeof(path))) {
        return false;
    }
    uint8_t *raw = NULL;
    size_t   raw_len = 0U;
    if (fci_read_file(path, (size_t)LINK_CMD_CACHE_HEADER + (size_t)LINK_CMD_CACHE_MAX,
                      &raw, &raw_len, NULL) != FCI_OK ||
        raw == NULL || raw_len < (size_t)LINK_CMD_CACHE_HEADER) {
        free(raw);
        return false;
    }
    uint32_t magic = fci_load_le32(raw + 0U);
    uint32_t crc   = fci_load_le32(raw + 4U);
    uint32_t glen  = fci_load_le32(raw + 8U);
    if (magic != (uint32_t)LINK_CMD_CACHE_MAGIC ||
        (size_t)glen != raw_len - (size_t)LINK_CMD_CACHE_HEADER ||
        glen == 0U || glen > (uint32_t)LINK_CMD_CACHE_MAX ||
        memchr(raw + (size_t)LINK_CMD_CACHE_HEADER, '\0', (size_t)glen) != NULL ||
        fci_crc32c(raw + (size_t)LINK_CMD_CACHE_HEADER, (size_t)glen) != crc) {
        free(raw);
        return false;
    }
    char *txt = (char *)malloc((size_t)glen + 1U);
    if (txt == NULL) {
        free(raw);
        return false;
    }
    memcpy(txt, raw + (size_t)LINK_CMD_CACHE_HEADER, (size_t)glen);
    txt[glen] = '\0';
    free(raw);
    *text_out = txt;
    *len_out  = (size_t)glen;
    return true;
}

static void link_cmd_cache_store(const char *cdir, const fci_digest_t *key,
                                 const char *text, size_t len) {
    if (text == NULL || len == 0U || len > (size_t)LINK_CMD_CACHE_MAX) {
        return;
    }
    char dir[FCI_MAX_PATH];
    char path[FCI_MAX_PATH + 96U];
    if (!link_cmd_cache_path(cdir, key, dir, sizeof(dir), path, sizeof(path))) {
        return;
    }
    if (fci_mkdir_p(dir, NULL) != FCI_OK) {
        return;
    }
    size_t   total = (size_t)LINK_CMD_CACHE_HEADER + len;
    uint8_t *raw   = (uint8_t *)malloc(total);
    if (raw == NULL) {
        return;
    }
    fci_store_le32(raw + 0U, (uint32_t)LINK_CMD_CACHE_MAGIC);
    fci_store_le32(raw + 8U, (uint32_t)len);
    memcpy(raw + (size_t)LINK_CMD_CACHE_HEADER, text, len);
    fci_store_le32(raw + 4U, fci_crc32c(raw + (size_t)LINK_CMD_CACHE_HEADER, len));
    (void)fci_write_file_atomic(path, raw, total, 0644U, NULL);
    free(raw);
}

static void link_implicit_hash(fci_blake3_t *h, const char *const *parse_argv,
                               size_t parse_argc, fci_statcache_t *sc,
                               const char *cdir,
                               cc_pathvec_t *defdirs, bool *ok) {
    if (parse_argc < 1U) {
        *ok = false;
        return;
    }
    char resolved[FCI_MAX_PATH];
    if (!resolve_compiler_path(parse_argv[0], resolved, sizeof(resolved))) {
        *ok = false;
        return;
    }
    const char **args = (const char **)calloc(parse_argc + 2U, sizeof(*args));
    if (args == NULL) {
        *ok = false;
        return;
    }
    size_t n = 0U;
    args[n++] = resolved;
    for (size_t i = 1U; i < parse_argc; ++i) {
        args[n++] = parse_argv[i];
    }
    args[n]     = "-###";
    args[n + 1U] = NULL;

    char  *cached_text = NULL;
    size_t cached_len  = 0U;
    bool   have_cmd_key = false;
    fci_digest_t cmd_key;
    memset(&cmd_key, 0, sizeof(cmd_key));
    if (link_cmd_cache_key(h, args, n + 1U, &cmd_key)) {
        have_cmd_key = true;
        if (link_cmd_cache_load(cdir, &cmd_key, &cached_text, &cached_len)) {
            /* cache hit */
        }
    }
    if (have_cmd_key) {
        g_link_probe_cdir = cdir;
        g_link_probe_key  = &cmd_key;
    }

    const char *text = cached_text;
    size_t      len  = cached_len;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    if (text == NULL) {
        fci_proc_spec_t spec;
        memset(&spec, 0, sizeof(spec));
        spec.argv             = args;
        spec.argc             = n + 1U;
        spec.timeout_ms       = 15000U;
        spec.max_output_bytes = (size_t)LINK_CMD_CACHE_MAX;
        fci_status_t spst = fci_proc_run(&spec, &res, NULL);
        if (spst != FCI_OK || res.timed_out ||
            res.output_truncated || res.exit_code != 0 ||
            res.stderr_buf == NULL || res.stderr_len == 0U ||
            memchr(res.stderr_buf, '\0', res.stderr_len) != NULL) {
            fci_proc_result_free(&res);
            free(cached_text);
            free(args);
            g_link_probe_cdir = NULL;
            g_link_probe_key  = NULL;
            *ok = false;
            return;
        }
        text = res.stderr_buf;
        len  = res.stderr_len;
        if (have_cmd_key) {
            link_cmd_cache_store(cdir, &cmd_key, text, len);
        }
    }

    /* First pass: collect the -L and -syslibroot directories named by the real link line. */
    cc_pathvec_t ldirs;
    memset(&ldirs, 0, sizeof(ldirs));
    {
        size_t pos = 0U;
        char   tok[FCI_MAX_PATH * 2U];
        bool   trunc = false;
        while (link_implicit_token(text, len, &pos, tok, sizeof(tok), &trunc)) {
            if (trunc) {
                continue;
            }
            const char *dir = NULL;
            if (strcmp(tok, "-L") == 0) {
                if (!link_implicit_token(text, len, &pos, tok, sizeof(tok), &trunc) ||
                    trunc) {
                    continue;
                }
                dir = tok;
            } else if (strncmp(tok, "-L", 2U) == 0 && tok[2] != '\0') {
                dir = tok + 2;
            } else if (strcmp(tok, "-syslibroot") == 0) {
                if (link_implicit_token(text, len, &pos, tok, sizeof(tok), &trunc) && !trunc) {
                    char sdk_lib[FCI_MAX_PATH];
                    if (fci_path_join(sdk_lib, sizeof(sdk_lib), tok, "usr/lib") == FCI_OK) {
                        (void)cc_pathvec_push(&ldirs, sdk_lib, strlen(sdk_lib));
                        if (defdirs != NULL) {
                            (void)cc_pathvec_push(defdirs, sdk_lib, strlen(sdk_lib));
                        }
                    }
                }
                continue;
            }
            if (dir != NULL && dir[0] != '\0') {
                (void)cc_pathvec_push(&ldirs, dir, strlen(dir));
                if (defdirs != NULL) {
                    (void)cc_pathvec_push(defdirs, dir, strlen(dir));
                }
            }
        }
    }

    const char **synth = (const char **)calloc(parse_argc + 2U * ldirs.count + 2U,
                                               sizeof(*synth));
    if (synth == NULL) {
        cc_pathvec_free(&ldirs);
        fci_proc_result_free(&res);
        free(cached_text);
        free(args);
        g_link_probe_cdir = NULL;
        g_link_probe_key  = NULL;
        *ok = false;
        return;
    }
    size_t sn = 0U;
    for (size_t i = 0U; i < parse_argc; ++i) {
        synth[sn++] = parse_argv[i];
    }
    for (size_t i = 0U; i < ldirs.count; ++i) {
        synth[sn++] = "-L";
        synth[sn++] = ldirs.items[i];
    }
    synth[sn] = NULL;

    link_resolve_t resolve;
    resolve.parse_argv = synth;
    resolve.parse_argc = sn;
    resolve.defaults   = defdirs;

    /* Second pass: hash every input file and -l library of the real link. */
    size_t pos = 0U;
    char   tok[FCI_MAX_PATH * 2U];
    bool   trunc = false;
    bool   found = false;
    bool   herr  = false;
    /* Drivers often repeat the same -l tokens (e.g. GCC emit -lgcc/-lgcc_s
     * twice around --as-needed). Resolve/hash each distinct library name once
     * per link scan and feed the same digest into the key at every occurrence. */
    enum { LINK_LIB_CACHE_MAX = 16U };
    char         lib_cache_names[LINK_LIB_CACHE_MAX][200];
    fci_digest_t lib_cache_digests[LINK_LIB_CACHE_MAX];
    bool         lib_cache_ok[LINK_LIB_CACHE_MAX];
    bool         lib_cache_err[LINK_LIB_CACHE_MAX];
    size_t       lib_cache_count = 0U;
    memset(lib_cache_names, 0, sizeof(lib_cache_names));
    memset(lib_cache_digests, 0, sizeof(lib_cache_digests));
    memset(lib_cache_ok, 0, sizeof(lib_cache_ok));
    memset(lib_cache_err, 0, sizeof(lib_cache_err));
    while (link_implicit_token(text, len, &pos, tok, sizeof(tok), &trunc)) {
        if (trunc) {
            continue;
        }
        if (strcmp(tok, "-o") == 0 || strcmp(tok, "--out-implib") == 0 ||
            strcmp(tok, "--dependency-file") == 0) {
            (void)link_implicit_token(text, len, &pos, tok, sizeof(tok), &trunc);
            continue;
        }
        if ((strncmp(tok, "-o", 2U) == 0 && tok[2] != '\0') ||
            strncmp(tok, "--out-implib=", 13U) == 0 ||
            strncmp(tok, "--dependency-file=", 18U) == 0) {
            continue;
        }
        if (strcmp(tok, "-L") == 0 || strcmp(tok, "-syslibroot") == 0) {
            (void)link_implicit_token(text, len, &pos, tok, sizeof(tok), &trunc);
            continue;
        }
        if (strncmp(tok, "-L", 2U) == 0 && tok[2] != '\0') {
            continue;
        }
        /* ld64 options that begin with "-l" are not -l<library> shorthands.
         * In particular Apple clang prints "-lto_library <path>"; treating it
         * as lib name "to_library" made every Darwin link uncacheable and
         * hashed the whole libLTO.dylib instead of its metadata. */
        if (strcmp(tok, "-lto_library") == 0) {
            if (!link_implicit_token(text, len, &pos, tok, sizeof(tok), &trunc) ||
                trunc) {
                herr = true;
                continue;
            }
            fci_stat_t lst;
            if (fci_stat(tok, &lst) == FCI_OK && lst.exists && !lst.is_dir) {
                hash_str(h, "implicit-lto-lib");
                hash_str(h, tok);
                uint8_t meta[16];
                fci_store_le64(meta, lst.size);
                fci_store_le64(meta + 8U, (uint64_t)lst.mtime_ns);
                fci_blake3_update(h, meta, 16U);
            }
            continue;
        }
        if (strcmp(tok, "-ld_classic") == 0 || strcmp(tok, "-ld_new") == 0 ||
            strcmp(tok, "-ld_no_deduplicate") == 0) {
            continue;
        }
        if (strcmp(tok, "-lazy_library") == 0 || strcmp(tok, "-lazy_framework") == 0 ||
            strcmp(tok, "-reexport_library") == 0 ||
            strcmp(tok, "-reexported_library") == 0 ||
            strcmp(tok, "-weak_library") == 0 || strcmp(tok, "-upward_library") == 0) {
            /* Lazy/reexport library options read files whose dependencies are
             * not modeled here; fail closed rather than building an incomplete key. */
            (void)link_implicit_token(text, len, &pos, tok, sizeof(tok), &trunc);
            herr = true;
            continue;
        }
        const char *libname = NULL;
        if (strcmp(tok, "-l") == 0) {
            if (!link_implicit_token(text, len, &pos, tok, sizeof(tok), &trunc) ||
                trunc) {
                continue;
            }
            libname = tok;
        } else if (strncmp(tok, "-l", 2U) == 0 && tok[2] != '\0') {
            libname = tok + 2;
        }
        if (libname != NULL) {
            hash_str(h, "implicit-lib");
            hash_str(h, libname);
            fci_digest_t ld;
            bool         lherr = false;
            bool         lresolved = false;
            bool         cached = false;
            for (size_t ci = 0U; ci < lib_cache_count; ++ci) {
                if (strcmp(lib_cache_names[ci], libname) == 0) {
                    ld         = lib_cache_digests[ci];
                    lherr      = lib_cache_err[ci];
                    lresolved  = lib_cache_ok[ci];
                    cached     = true;
                    break;
                }
            }
            if (!cached) {
                memset(&ld, 0, sizeof(ld));
                lresolved = link_library_digest(synth, sn, libname, sc, defdirs,
                                                &ld, &lherr, 0U);
                if (lib_cache_count < (size_t)LINK_LIB_CACHE_MAX &&
                    strlen(libname) < sizeof(lib_cache_names[0])) {
                    (void)snprintf(lib_cache_names[lib_cache_count],
                                   sizeof(lib_cache_names[0]), "%s", libname);
                    lib_cache_digests[lib_cache_count] = ld;
                    lib_cache_ok[lib_cache_count]      = lresolved;
                    lib_cache_err[lib_cache_count]     = lherr;
                    lib_cache_count++;
                }
            }
            if (lresolved) {
                hash_str(h, "resolved");
                fci_blake3_update(h, ld.bytes, 32U);
            } else if (libname[0] != ':' && !herr) {
                bool fherr = false;
                bool lfound = link_implicit_driver_lib(args, n + 1U, libname, sc, h,
                                                       &fherr, &resolve);
                if (fherr || !lfound) {
                    herr = true;
                }
            }
            if (lherr) {
                herr = true;
            }
            found = true;
            continue;
        }
        if (tok[0] == '-') {
            continue;
        }
        if (link_is_linker_basename(tok)) {
            fci_stat_t lst;
            if (fci_stat(tok, &lst) == FCI_OK && lst.exists && !lst.is_dir) {
                hash_str(h, "implicit-linker");
                hash_str(h, tok);
                uint8_t lmeta[16];
                fci_store_le64(lmeta, lst.size);
                fci_store_le64(lmeta + 8U, (uint64_t)lst.mtime_ns);
                fci_blake3_update(h, lmeta, 16U);
                found = true;
            }
            continue;
        }
        if (!link_implicit_is_file(tok)) {
            continue;
        }
        if (link_implicit_in_argv(parse_argv, parse_argc, tok)) {
            continue;
        }
        fci_stat_t st;
        if (fci_stat(tok, &st) == FCI_OK && st.exists && !st.is_dir) {
            hash_str(h, "implicit-input");
            if (!link_hash_candidate(tok, sc, h, &herr, 0U, &resolve)) {
                herr = true;
            }
            found = true;
        }
    }

    cc_pathvec_free(&ldirs);
    free(synth);
    fci_proc_result_free(&res);
    free(cached_text);
    free(args);
    g_link_probe_cdir = NULL;
    g_link_probe_key  = NULL;
    if (!found || herr) {
        *ok = false;
    }
}

/* A -fuse-ld=/--ld-path= linker is resolved by the driver outside the usual
 * toolset probe (-print-prog-name=ld keeps reporting the default ld). Hash the
 * resolved linker by stat so an in-place lld/gold/mold update invalidates the
 * link key; if it cannot be resolved, refuse to cache the link. */
static bool fuse_ld_stat(const char *path, char *out, size_t cap, fci_stat_t *st) {
    if (fci_stat(path, st) != FCI_OK || !st->exists || st->is_dir) {
        return false;
    }
    size_t n = strlen(path);
    if (n + 1U > cap) {
        return false;
    }
    memcpy(out, path, n + 1U);
    return true;
}

static bool fuse_ld_try_dir(const char *dir, const char *const *leafs, size_t leaf_n,
                            char *out, size_t cap, fci_stat_t *st) {
    for (size_t i = 0U; i < leaf_n; ++i) {
        char candidate[FCI_MAX_PATH];
        if (fci_path_join(candidate, sizeof(candidate), dir, leafs[i]) != FCI_OK) {
            continue;
        }
        if (fuse_ld_stat(candidate, out, cap, st)) {
            return true;
        }
    }
    return false;
}

static bool fuse_ld_resolve(const char *const *argv, size_t argc,
                            char *out, size_t cap, fci_stat_t *st) {
    const char *value   = NULL;
    bool        ld_path = false;
    /* Last-wins semantics match GCC/Clang when multiple -fuse-ld/--ld-path
     * options appear on the same command line. */
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        if (strcmp(a, "-fuse-ld") == 0 && i + 1U < argc) {
            value   = argv[++i];
            ld_path = false;
        } else if (strncmp(a, "-fuse-ld=", 9U) == 0) {
            value   = a + 9U;
            ld_path = false;
        } else if (strcmp(a, "--ld-path") == 0 && i + 1U < argc) {
            value   = argv[++i];
            ld_path = true;
        } else if (strncmp(a, "--ld-path=", 10U) == 0) {
            value   = a + 10U;
            ld_path = true;
        }
    }
    if (value == NULL || value[0] == '\0') {
        return false; /* not requested */
    }

    bool has_sep = strchr(value, '/') != NULL || strchr(value, '\\') != NULL ||
                   (value[0] != '\0' && value[1] == ':');
    if (has_sep || ld_path) {
        return fuse_ld_stat(value, out, cap, st);
    }

    char        leaf_store[6][256];
    const char *leafs[6];
    size_t      leaf_n = 0U;
    int ln = snprintf(leaf_store[leaf_n], sizeof(leaf_store[0]), "ld.%s", value);
    if (ln > 0 && (size_t)ln < sizeof(leaf_store[0])) {
        leafs[leaf_n] = leaf_store[leaf_n];
        leaf_n++;
    }
    ln = snprintf(leaf_store[leaf_n], sizeof(leaf_store[0]), "%s", value);
    if (ln > 0 && (size_t)ln < sizeof(leaf_store[0])) {
        leafs[leaf_n] = leaf_store[leaf_n];
        leaf_n++;
    }
    ln = snprintf(leaf_store[leaf_n], sizeof(leaf_store[0]), "ld64.%s", value);
    if (ln > 0 && (size_t)ln < sizeof(leaf_store[0])) {
        leafs[leaf_n] = leaf_store[leaf_n];
        leaf_n++;
    }
#if defined(FCI_OS_WINDOWS)
    ln = snprintf(leaf_store[leaf_n], sizeof(leaf_store[0]), "ld.%s.exe", value);
    if (ln > 0 && (size_t)ln < sizeof(leaf_store[0])) {
        leafs[leaf_n] = leaf_store[leaf_n];
        leaf_n++;
    }
    ln = snprintf(leaf_store[leaf_n], sizeof(leaf_store[0]), "%s.exe", value);
    if (ln > 0 && (size_t)ln < sizeof(leaf_store[0])) {
        leafs[leaf_n] = leaf_store[leaf_n];
        leaf_n++;
    }
#endif

    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        const char *dir = NULL;
        if (strcmp(a, "-B") == 0 && i + 1U < argc) {
            dir = argv[++i];
        } else if (strncmp(a, "-B", 2U) == 0 && a[2] != '\0') {
            dir = a + 2U;
        }
        if (dir != NULL && fuse_ld_try_dir(dir, leafs, leaf_n, out, cap, st)) {
            return true;
        }
    }

    static const char *const k_env[] = {"COMPILER_PATH", "PATH"};
    for (size_t e = 0U; e < sizeof(k_env) / sizeof(k_env[0]); ++e) {
        const char *p = fci_getenv(k_env[e]);
#if defined(FCI_OS_WINDOWS)
        const char sep = ';';
#else
        const char sep = ':';
#endif
        while (p != NULL && *p != '\0') {
            const char *end = strchr(p, sep);
            size_t      n   = (end != NULL) ? (size_t)(end - p) : strlen(p);
            if (n > 0U && n < FCI_MAX_PATH) {
                char dir[FCI_MAX_PATH];
                memcpy(dir, p, n);
                dir[n] = '\0';
                if (fuse_ld_try_dir(dir, leafs, leaf_n, out, cap, st)) {
                    return true;
                }
            }
            p = (end != NULL) ? (end + 1) : NULL;
        }
    }
    return false;
}

static void link_fuse_ld_hash(fci_blake3_t *h, const char *const *argv, size_t argc,
                              bool *ok) {
    if (argc < 2U) {
        return;
    }
    bool requested = false;
    for (size_t i = 1U; i < argc; ++i) {
        if (strcmp(argv[i], "-fuse-ld") == 0 || strncmp(argv[i], "-fuse-ld=", 9U) == 0 ||
            strcmp(argv[i], "--ld-path") == 0 || strncmp(argv[i], "--ld-path=", 10U) == 0) {
            requested = true;
            break;
        }
    }
    if (!requested) {
        return;
    }
    char       path[FCI_MAX_PATH];
    fci_stat_t st;
    if (!fuse_ld_resolve(argv, argc, path, sizeof(path), &st)) {
        hash_str(h, "fuse-ld-unresolved");
        *ok = false;
        return;
    }
    hash_str(h, "fuse-ld");
    hash_str(h, path);
    uint8_t meta[16];
    fci_store_le64(meta, st.size);
    fci_store_le64(meta + 8U, (uint64_t)st.mtime_ns);
    fci_blake3_update(h, meta, 16U);
}

static void cc_hash_diag_and_codegen_env(fci_blake3_t *h);

static bool try_exec_link(const fci_ccache_opts_t *opts,
                          const char *const *argv, size_t argc,
                          const char *const *parse_argv, size_t parse_argc,
                          const char *tname, bool is_msvc,
                          uint64_t t_total,
                          fci_ccache_stats_t *st_local,
                          fci_status_t *rc_out,
                          fci_err_t *err) {
    if (is_msvc || tname == NULL || strcmp(tname, "zig") == 0 || parse_argc < 3U) {
        return false;
    }

    const char       *link_out  = NULL;
    char              extra_buf[3][FCI_MAX_PATH];
    const char       *extra_outs[3];
    size_t            extra_count = 0U;
    size_t            input_count = 0U;
    bool              has_object  = false;
    bool              bad         = false;
    bool              has_link_depfile = false;
    char              link_depfile[FCI_MAX_PATH];
    link_depfile[0] = '\0';

    link_ld_state_t ld_state;
    memset(&ld_state, 0, sizeof(ld_state));
    char ld_tok[FCI_MAX_PATH];

    for (size_t i = 1U; i < parse_argc && !bad; ++i) {
        const char *a    = parse_argv[i];
        bool        is_wl = strncmp(a, "-Wl,", 4U) == 0;
        bool        is_xl = strcmp(a, "-Xlinker") == 0 ||
                            strncmp(a, "-Xlinker=", 9U) == 0;
        if (ld_state.pending_value && !is_wl && !is_xl) {
            bad = true;
            break;
        }
        if (strcmp(a, "-o") == 0) {
            if (i + 1U >= parse_argc) {
                return false;
            }
            link_out = parse_argv[++i];
            continue;
        }
        if (strncmp(a, "-o", 2U) == 0 && a[2] != '\0') {
            link_out = a + 2;
            continue;
        }
        if (is_wl) {
            char tmp[FCI_MAX_PATH];
            int  m = link_wl_output(a, "--out-implib", tmp, sizeof(tmp));
            if (m != 0) {
                if (m < 0 || extra_count >= 3U) {
                    bad = true;
                    break;
                }
                size_t n = strlen(tmp);
                if (n >= sizeof(extra_buf[0])) {
                    return false;
                }
                memcpy(extra_buf[extra_count], tmp, n + 1U);
                extra_outs[extra_count] = extra_buf[extra_count];
                ++extra_count;
                continue;
            }
            /* CMake 3.31+ emits -Wl,--dependency-file=<path> for Ninja; the
             * linker writes a Make depfile there. Cache and restore it as a side
             * output like the primary artifact; its key includes both raw paths
             * because the depfile can embed absolute output paths. */
            m = link_wl_output(a, "--dependency-file", tmp, sizeof(tmp));
            if (m != 0) {
                if (m < 0 || has_link_depfile || extra_count >= 3U) {
                    bad = true;
                    break;
                }
                size_t n = strlen(tmp);
                if (n == 0U || n >= sizeof(link_depfile) ||
                    n >= sizeof(extra_buf[0])) {
                    return false;
                }
                memcpy(link_depfile, tmp, n + 1U);
                memcpy(extra_buf[extra_count], tmp, n + 1U);
                extra_outs[extra_count] = extra_buf[extra_count];
                ++extra_count;
                has_link_depfile = true;
                continue;
            }
            if (link_wl_unsupported(a) || a[4] == '\0') {
                bad = true;
                break;
            }
            size_t pos  = 4U;
            int    have = 0;
            int    sr   = 0;
            while ((sr = link_wl_next_segment(a, &pos, ld_tok, sizeof(ld_tok))) > 0) {
                have = 1;
                link_tok_action_t act = link_ld_next_action(&ld_state, ld_tok);
                if (act == LINK_TOK_BAD) {
                    bad = true;
                    break;
                }
                if (act == LINK_TOK_FILE) {
                    ++input_count;
                    if (link_input_ext(ld_tok)) {
                        has_object = true;
                    }
                }
            }
            if (bad || sr < 0 || !have) {
                bad = true;
                break;
            }
            continue;
        }
        if (is_xl) {
            const char *xarg;
            if (strcmp(a, "-Xlinker") == 0) {
                if (i + 1U >= parse_argc) {
                    bad = true;
                    break;
                }
                xarg = parse_argv[++i];
            } else {
                xarg = a + 9U;
            }
            if (xarg[0] == '\0' || link_wl_unsupported(xarg) ||
                cc_ascii_icontains(xarg, "--out-implib")) {
                bad = true;
                break;
            }
            link_tok_action_t act = link_ld_next_action(&ld_state, xarg);
            if (act == LINK_TOK_BAD) {
                bad = true;
                break;
            }
            if (act == LINK_TOK_FILE) {
                ++input_count;
                if (link_input_ext(xarg)) {
                    has_object = true;
                }
            }
            continue;
        }
        /* Standalone driver linker-script/list/map/framework options that read unhashed
         * files or write side outputs without going through -Wl,. */
        if (strcmp(a, "-T") == 0 ||
            (strncmp(a, "-T", 2U) == 0 && link_wl_unsupported(a)) ||
            strcmp(a, "--script") == 0 || strncmp(a, "--script=", 9U) == 0 ||
            strcmp(a, "--default-script") == 0 || strncmp(a, "--default-script=", 17U) == 0 ||
            strcmp(a, "--version-script") == 0 || strncmp(a, "--version-script=", 17U) == 0 ||
            strcmp(a, "--dynamic-list") == 0 || strncmp(a, "--dynamic-list=", 15U) == 0 ||
            strcmp(a, "-Map") == 0 || strncmp(a, "-Map=", 5U) == 0 ||
            strcmp(a, "-exported_symbols_list") == 0 ||
            strcmp(a, "-filelist") == 0 || strcmp(a, "-order_file") == 0 ||
            strcmp(a, "-force_load") == 0 || strcmp(a, "-bundle_loader") == 0 ||
            strcmp(a, "-framework") == 0 || strcmp(a, "-weak_framework") == 0 ||
            strcmp(a, "-reexport_framework") == 0 || strcmp(a, "-lazy_framework") == 0 ||
            strcmp(a, "-upward_framework") == 0 ||
            strcmp(a, "-F") == 0 || (strncmp(a, "-F", 2U) == 0 && a[2] != '\0')) {
            bad = true;
            break;
        }
        /* These flags pull implicit runtime libraries (libasan, libgomp,
         * libgcov, ...) that are not part of the link command line. */
        if (strncmp(a, "-fsanitize", 10U) == 0 ||
            strcmp(a, "-fopenmp") == 0 || strncmp(a, "-fopenmp=", 9U) == 0 ||
            strcmp(a, "-fopenacc") == 0 ||
            strcmp(a, "-fprofile-generate") == 0 ||
            strncmp(a, "-fprofile-generate=", 19U) == 0 ||
            strncmp(a, "-fprofile-use", 13U) == 0 ||
            strcmp(a, "-fprofile-arcs") == 0 ||
            strcmp(a, "--coverage") == 0 || strcmp(a, "-ftest-coverage") == 0 ||
            strcmp(a, "-pg") == 0 || strcmp(a, "-p") == 0 ||
            strncmp(a, "-static-lib", 11U) == 0 ||
            strncmp(a, "-shared-lib", 11U) == 0 ||
            strncmp(a, "-rtlib=", 7U) == 0) {
            bad = true;
            break;
        }
        if (strcmp(a, "-save-temps") == 0 ||
            strncmp(a, "-save-temps=", 12U) == 0) {
            bad = true;
            break;
        }
        if (a[0] == '-') {
            continue;
        }
        if (a[0] == '/' && !fci_file_exists(a)) {
            continue;
        }
        /* Reject mixed compile+link invocations (e.g. "cc main.c helper.o -o app"):
         * source files depend on headers that the link cache does not scan. */
        if (has_c_source_ext(a)) {
            bad = true;
            break;
        }
        fci_stat_t fst;
        if (fci_stat(a, &fst) == FCI_OK && fst.exists && !fst.is_dir) {
            ++input_count;
            if (link_input_ext(a)) {
                has_object = true;
            }
        }
    }

    if (ld_state.pending_value) {
        bad = true;
    }
    if (bad || link_out == NULL || link_out[0] == '\0' ||
        !has_object || input_count == 0U) {
        return false;
    }
    if (cc_ascii_ieq(link_out, "/dev/null") || cc_ascii_ieq(link_out, "NUL")) {
        return false;
    }

    const char *out_paths[4];
    size_t      out_count = 0U;
    out_paths[out_count++] = link_out;
    for (size_t i = 0U; i < extra_count; ++i) {
        bool duplicate = false;
        for (size_t j = 0U; j < out_count; ++j) {
            if (cc_ascii_ieq(out_paths[j], extra_outs[i])) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            out_paths[out_count++] = extra_outs[i];
        }
    }
    if (out_count > 4U) {
        return false;
    }

    bool link_shared = false;
    for (size_t i = 1U; i < parse_argc; ++i) {
        if (strcmp(parse_argv[i], "-shared") == 0 ||
            strcmp(parse_argv[i], "-Wl,-shared") == 0) {
            link_shared = true;
            break;
        }
    }
    if (has_ext(link_out, ".dll") || has_ext(link_out, ".so") ||
        has_ext(link_out, ".dylib")) {
        link_shared = true;
    }
    bool optional_outputs[4] = { false, false, false, false };
    for (size_t i = 1U; i < out_count; ++i) {
        optional_outputs[i] = !link_shared;
    }
    cc_pathvec_t defdirs;
    memset(&defdirs, 0, sizeof(defdirs));
    link_resolve_t resolve;
    resolve.parse_argv = parse_argv;
    resolve.parse_argc = parse_argc;
    resolve.defaults   = &defdirs;

    const char *cdir = resolve_cache_dir(opts);
    fci_cas_t   cas;
    fci_err_t   cerr;
    fci_err_clear(&cerr);
    if (fci_cas_open(&cas, cdir, 1U, &cerr) != FCI_OK) {
        return false;
    }

    char             scpath[FCI_MAX_PATH];
    fci_statcache_t *sc = NULL;
    if (fci_path_join(scpath, sizeof(scpath), cdir, "statcache.bin") == FCI_OK) {
        sc = fci_statcache_open(scpath);
        if (sc != NULL) {
            fci_statcache_set_verify(sc, resolve_verify_mode(opts));
        }
    }

    uint64_t     t_scan = fci_now_ns();
    fci_blake3_t lh;
    fci_blake3_init(&lh);
    hash_str(&lh, "fastci-link-v1");
    hash_str(&lh, fci_os_host_name());
    hash_str(&lh, FCI_ARCH_NAME);
    hash_str(&lh, fci_os_arch_name());
    hash_compiler_identity(&lh, parse_argv[0], cdir, tname);
    hash_toolchain_overrides(&lh, parse_argv, parse_argc);
    if (!cc_is_clang_driver_name(tname)) {
        /* Clang's real linker is captured from `-###` below (path + stat),
         * so the extra -print-search-dirs driver spawn only repeats work. */
        cc_toolset_t ts;
        memset(&ts, 0, sizeof(ts));
        if (cc_toolset_get(parse_argv, parse_argc, cdir, NULL, &ts)) {
            cc_toolset_hash(&lh, &ts);
        }
    }

    char out_base[256];
    tool_basename(link_out, out_base, sizeof(out_base));
    hash_str(&lh, "output");
    hash_str(&lh, out_base);
    if (has_link_depfile) {
        /* The linker depfile embeds the exact output path spelling (target
         * line) and is restored as a side output; bind its spelling too. */
        hash_str(&lh, "link-depfile");
        hash_str(&lh, link_depfile);
        hash_str(&lh, link_out);
    }

    static const char *const k_link_env[] = {
        "LIBRARY_PATH", "LD_LIBRARY_PATH", "LD_RUN_PATH", "COMPILER_PATH",
        "GCC_EXEC_PREFIX", "SOURCE_DATE_EPOCH", "ZERO_AR_DATE"
    };
    for (size_t i = 0U; i < sizeof(k_link_env) / sizeof(k_link_env[0]); ++i) {
        const char *ev      = fci_getenv(k_link_env[i]);
        uint8_t     present = (ev != NULL) ? 1U : 0U;
        hash_str(&lh, k_link_env[i]);
        fci_blake3_update(&lh, &present, 1U);
        if (ev != NULL) {
            hash_str(&lh, ev);
        }
    }
    cc_hash_diag_and_codegen_env(&lh);

    bool ok = true;
    link_fuse_ld_hash(&lh, parse_argv, parse_argc, &ok);
    {
        bool implicit_ok = true;
        link_implicit_hash(&lh, parse_argv, parse_argc, sc, cdir, &defdirs, &implicit_ok);
        if (!implicit_ok) {
            ok = false;
        }
    }
    memset(&ld_state, 0, sizeof(ld_state));
    for (size_t i = 1U; i < parse_argc && ok; ++i) {
        const char *a = parse_argv[i];
        if (strcmp(a, "-o") == 0) {
            ++i;
            continue;
        }
        if (strncmp(a, "-o", 2U) == 0 && a[2] != '\0') {
            continue;
        }
        if (strncmp(a, "-Wl,", 4U) == 0) {
            char tmp[FCI_MAX_PATH];
            if (link_wl_output(a, "--out-implib", tmp, sizeof(tmp)) == 1) {
                hash_str(&lh, "out-implib");
                continue;
            }
            if (link_wl_output(a, "--dependency-file", tmp, sizeof(tmp)) == 1) {
                hash_str(&lh, "link-depfile");
                continue;
            }
            if (a[4] == '\0') {
                ok = false;
                break;
            }
            size_t pos  = 4U;
            int    have = 0;
            int    sr   = 0;
            while ((sr = link_wl_next_segment(a, &pos, ld_tok, sizeof(ld_tok))) > 0) {
                have = 1;
                link_tok_action_t act = link_ld_next_action(&ld_state, ld_tok);
                if (act == LINK_TOK_BAD) {
                    ok = false;
                    break;
                }
                if (act == LINK_TOK_STRING) {
                    hash_str(&lh, "linker-arg");
                    hash_str(&lh, ld_tok);
                } else {
                    hash_str(&lh, "linker-file");
                    bool fherr = false;
                    if (!link_hash_linker_file(ld_tok, sc, &lh, &fherr, &resolve) ||
                        fherr) {
                        ok = false;
                        break;
                    }
                }
            }
            if (ok && (sr < 0 || !have)) {
                ok = false;
            }
            continue;
        }
        if (strcmp(a, "-Xlinker") == 0 || strncmp(a, "-Xlinker=", 9U) == 0) {
            const char *xarg;
            if (strcmp(a, "-Xlinker") == 0) {
                if (i + 1U >= parse_argc) {
                    ok = false;
                    break;
                }
                xarg = parse_argv[++i];
            } else {
                xarg = a + 9U;
            }
            link_tok_action_t act = link_ld_next_action(&ld_state, xarg);
            if (act == LINK_TOK_BAD) {
                ok = false;
                break;
            }
            hash_str(&lh, "linker-arg");
            hash_str(&lh, "-Xlinker");
            if (act == LINK_TOK_STRING) {
                hash_str(&lh, xarg);
            } else {
                hash_str(&lh, "linker-file");
                bool fherr = false;
                if (!link_hash_linker_file(xarg, sc, &lh, &fherr, &resolve) ||
                    fherr) {
                    ok = false;
                    break;
                }
            }
            continue;
        }
        if (strcmp(a, "-L") == 0) {
            hash_str(&lh, a);
            if (i + 1U < parse_argc) {
                hash_str(&lh, parse_argv[++i]);
            }
            continue;
        }
        if (strncmp(a, "-L", 2U) == 0 && a[2] != '\0') {
            hash_str(&lh, a);
            continue;
        }
        if (strcmp(a, "-l") == 0 || (strncmp(a, "-l", 2U) == 0 && a[2] != '\0')) {
            const char *libname;
            if (strcmp(a, "-l") == 0) {
                if (i + 1U >= parse_argc) {
                    hash_str(&lh, a);
                    continue;
                }
                libname = parse_argv[++i];
            } else {
                libname = a + 2;
            }
            hash_str(&lh, "lib");
            hash_str(&lh, libname);
            fci_digest_t ld;
            bool         herr = false;
            if (link_library_digest(parse_argv, parse_argc, libname, sc, &defdirs,
                                    &ld, &herr, 0U)) {
                hash_str(&lh, "resolved-lib");
                fci_blake3_update(&lh, ld.bytes, 32U);
            } else {
                /* Cannot verify library content on disk: fall back to direct link
                 * rather than serving a stale binary when the library changes. */
                ok = false;
            }
            if (herr) {
                ok = false;
            }
            continue;
        }
        if (a[0] == '-') {
            hash_str(&lh, a);
            continue;
        }
        if (a[0] == '/' && !fci_file_exists(a)) {
            hash_str(&lh, a);
            continue;
        }
        fci_stat_t fst;
        if (fci_stat(a, &fst) == FCI_OK && fst.exists && !fst.is_dir) {
            fci_digest_t fd;
            bool         have_fd = false;
            if (has_ext(a, ".a") && link_hash_ar_semantic(a, &fd)) {
                have_fd = true;
            }
            if (!have_fd) {
                fci_err_t herr;
                fci_err_clear(&herr);
                if (fci_statcache_hash_file(sc, a, &fd, NULL, NULL, &herr) != FCI_OK) {
                    ok = false;
                    break;
                }
            }
            hash_str(&lh, "input");
            fci_blake3_update(&lh, fd.bytes, 32U);
            if (!have_fd) {
                bool refs_herr = false;
                if (!link_hash_file_refs(a, sc, &lh, &refs_herr, 0U, &resolve) ||
                    refs_herr) {
                    ok = false;
                    break;
                }
            }
        } else {
            hash_str(&lh, a);
        }
    }
    if (sc != NULL) {
        (void)fci_statcache_flush(sc, NULL);
        fci_statcache_close(sc);
    }
    cc_pathvec_free(&defdirs);
    if (!ok) {
        return false;
    }

    fci_digest_t lkey;
    fci_blake3_final(&lh, &lkey);

    st_local->cacheable     = true;
    st_local->scan_ns       = fci_now_ns() - t_scan;
    st_local->headers_hashed = input_count;

    *rc_out = exec_with_blob_cache(opts, argv, argc, "link", link_out,
                                   out_paths, out_count, optional_outputs,
                                   true, true, &lkey, &cas, t_total,
                                   st_local, err);
    return true;
}

/* ---- MSVC link cache (link.exe / lld-link / cl link mode) ----
 * Conservative, fail-closed caching for Windows link steps. Every input object,
 * resource and static/import library is hashed by content; .drectve sections
 * (including nested /DEFAULTLIB directives from CRT/SDK libraries) are parsed
 * so the effective CRT/SDK library closure is hashed too. Unsupported or
 * ambiguous options fall back to direct execution. */

enum {
    MSVC_LINK_MAX_FILE_BYTES = 128 * 1024 * 1024,
    MSVC_LINK_VEC_LIMIT      = 8192U,
    MSVC_LINK_TOKEN_MAX      = 8192U
};

typedef struct {
    char  **items;
    size_t  count;
    size_t  cap;
} msvc_strvec_t;

static void msvc_strvec_free(msvc_strvec_t *v) {
    if (v == NULL) return;
    for (size_t i = 0U; i < v->count; ++i) free(v->items[i]);
    free(v->items);
    memset(v, 0, sizeof(*v));
}

static bool msvc_strvec_contains(const msvc_strvec_t *v, const char *s) {
    for (size_t i = 0U; i < v->count; ++i) {
        if (strcmp(v->items[i], s) == 0) return true;
    }
    return false;
}

static bool msvc_strvec_push(msvc_strvec_t *v, const char *s) {
    if (v->count >= MSVC_LINK_VEC_LIMIT) return false;
    if (s == NULL) s = "";
    size_t len = strlen(s);
    if (len >= FCI_MAX_PATH) return false;
    if (v->count == v->cap) {
        size_t ncap = (v->cap == 0U) ? 16U : v->cap * 2U;
        if (ncap > MSVC_LINK_VEC_LIMIT) ncap = MSVC_LINK_VEC_LIMIT;
        char **grown = (char **)realloc(v->items, ncap * sizeof(char *));
        if (grown == NULL) return false;
        v->items = grown;
        v->cap   = ncap;
    }
    char *copy = (char *)malloc(len + 1U);
    if (copy == NULL) return false;
    memcpy(copy, s, len + 1U);
    v->items[v->count++] = copy;
    return true;
}

static bool msvc_strvec_push_unique(msvc_strvec_t *v, const char *s) {
    if (msvc_strvec_contains(v, s)) return true;
    return msvc_strvec_push(v, s);
}

static bool msvc_ascii_lower_copy(const char *src, char *dst, size_t cap) {
    if (src == NULL || dst == NULL || cap == 0U) return false;
    size_t n = strlen(src);
    if (n + 1U > cap) return false;
    for (size_t i = 0U; i < n; ++i) {
        dst[i] = (char)tolower((unsigned char)src[i]);
    }
    dst[n] = '\0';
    return true;
}

static const char *msvc_path_leaf(const char *path) {
    const char *leaf = path;
    for (const char *p = path; p != NULL && *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') leaf = p + 1;
    }
    return leaf;
}

static bool msvc_has_path_sep(const char *s) {
    if (s == NULL) return false;
    if (strchr(s, '/') != NULL || strchr(s, '\\') != NULL) return true;
    return isalpha((unsigned char)s[0]) != 0 && s[1] == ':';
}

/* Normalize a library name to lowercase. With strip_ext=false the result is a
 * lookup key (adds .lib when no extension is present); with strip_ext=true the
 * trailing .lib is removed so /NODEFAULTLIB:foo matches /DEFAULTLIB:foo.lib. */
static bool msvc_norm_lib_name(const char *raw, bool strip_ext, char *out, size_t cap) {
    if (raw == NULL || raw[0] == '\0') return false;
    if (!msvc_ascii_lower_copy(raw, out, cap)) return false;
    size_t n = strlen(out);
    const char *leaf = msvc_path_leaf(out);
    if (strip_ext) {
        if (n >= 4U && strcmp(out + n - 4U, ".lib") == 0) {
            out[n - 4U] = '\0';
        }
        return true;
    }
    if (strchr(leaf, '.') == NULL) {
        if (n + 4U + 1U > cap) return false;
        memcpy(out + n, ".lib", 5U);
    }
    return true;
}

static bool msvc_split_option(const char *tok, char *name, size_t name_cap,
                              const char **val, bool *has_val) {
    if (tok == NULL || (tok[0] != '/' && tok[0] != '-') || tok[1] == '\0') {
        return false;
    }
    const char *s   = tok + 1;
    const char *end = s;
    while (*end != '\0' && *end != ':' && *end != '=') {
        end++;
    }
    size_t n = (size_t)(end - s);
    if (n == 0U || n >= name_cap) return false;
    for (size_t i = 0U; i < n; ++i) {
        name[i] = (char)tolower((unsigned char)s[i]);
    }
    name[n] = '\0';
    if (*end == '\0') {
        *val     = NULL;
        *has_val = false;
    } else {
        *val     = end + 1;
        *has_val = true;
    }
    return true;
}

typedef struct {
    char  *raw;
    int    kind;
} msvc_link_input_t;

typedef struct {
    char  *text;
    bool   is_input;
    size_t input_idx;
} msvc_link_event_t;

typedef struct {
    msvc_link_input_t *inputs;
    size_t             input_count;
    size_t             input_cap;
    msvc_link_event_t *events;
    size_t             event_count;
    size_t             event_cap;
} msvc_link_plan_t;

typedef struct {
    msvc_strvec_t  libdirs;
    msvc_strvec_t  disabled_libs;
    msvc_strvec_t  default_names;
    msvc_strvec_t  whole_names;
    msvc_strvec_t  explicit_lib_keys;
    msvc_strvec_t  search_dirs;
    msvc_link_plan_t plan;
    const char    *out;
    const char    *pdb_out;
    const char    *implib_out;
    const char    *manifest_out;
    int            manifest_mode; /* 0 default, 1 side, 2 embed, 3 no */
    bool           is_dll;
    bool           no_implib;
    bool           debug;
    bool           no_default_all;
    bool           has_exports;
    bool           parsing_archive;
    bool           cl_mode;
} msvc_link_parse_t;

enum {
    MSVC_IN_OBJ = 0,
    MSVC_IN_LIB,
    MSVC_IN_RES,
    MSVC_IN_EXP,
    MSVC_IN_DEF,
    MSVC_IN_MANIFESTIN,
    MSVC_IN_MANIFEST
};

static void msvc_link_plan_free(msvc_link_plan_t *pl) {
    for (size_t i = 0U; i < pl->input_count; ++i) free(pl->inputs[i].raw);
    free(pl->inputs);
    for (size_t i = 0U; i < pl->event_count; ++i) free(pl->events[i].text);
    free(pl->events);
    memset(pl, 0, sizeof(*pl));
}

static void msvc_link_parse_free(msvc_link_parse_t *p) {
    msvc_strvec_free(&p->libdirs);
    msvc_strvec_free(&p->disabled_libs);
    msvc_strvec_free(&p->default_names);
    msvc_strvec_free(&p->whole_names);
    msvc_strvec_free(&p->explicit_lib_keys);
    msvc_strvec_free(&p->search_dirs);
    msvc_link_plan_free(&p->plan);
}

static bool msvc_plan_add_event_text(msvc_link_plan_t *pl, const char *text,
                                     bool is_input, size_t input_idx) {
    if (text != NULL && strlen(text) >= FCI_MAX_PATH * 2U) return false;
    if (pl->event_count >= MSVC_LINK_VEC_LIMIT * 2U) return false;
    if (pl->event_count == pl->event_cap) {
        size_t ncap = (pl->event_cap == 0U) ? 32U : pl->event_cap * 2U;
        if (ncap > MSVC_LINK_VEC_LIMIT * 2U) ncap = MSVC_LINK_VEC_LIMIT * 2U;
        msvc_link_event_t *grown =
            (msvc_link_event_t *)realloc(pl->events, ncap * sizeof(*grown));
        if (grown == NULL) return false;
        pl->events = grown;
        pl->event_cap = ncap;
    }
    msvc_link_event_t *ev = &pl->events[pl->event_count];
    memset(ev, 0, sizeof(*ev));
    if (text != NULL) {
        size_t n = strlen(text);
        ev->text = (char *)malloc(n + 1U);
        if (ev->text == NULL) return false;
        memcpy(ev->text, text, n + 1U);
    }
    ev->is_input  = is_input;
    ev->input_idx = input_idx;
    pl->event_count++;
    return true;
}

static bool msvc_plan_add_opt_key(msvc_link_parse_t *p, const char *key) {
    return msvc_plan_add_event_text(&p->plan, key, false, 0U);
}

static bool msvc_plan_add_opt_kv(msvc_link_parse_t *p, const char *key, const char *val) {
    char buf[FCI_MAX_PATH * 2U];
    int  n = snprintf(buf, sizeof(buf), "%s:%s", key, val != NULL ? val : "");
    if (n <= 0 || (size_t)n >= sizeof(buf)) return false;
    return msvc_plan_add_event_text(&p->plan, buf, false, 0U);
}

static bool msvc_plan_add_input(msvc_link_parse_t *p, int kind, const char *raw) {
    if (raw == NULL || raw[0] == '\0' || strlen(raw) >= FCI_MAX_PATH) return false;
    if (p->plan.input_count >= MSVC_LINK_VEC_LIMIT) return false;
    if (p->plan.input_count == p->plan.input_cap) {
        size_t ncap = (p->plan.input_cap == 0U) ? 16U : p->plan.input_cap * 2U;
        if (ncap > MSVC_LINK_VEC_LIMIT) ncap = MSVC_LINK_VEC_LIMIT;
        msvc_link_input_t *grown =
            (msvc_link_input_t *)realloc(p->plan.inputs, ncap * sizeof(*grown));
        if (grown == NULL) return false;
        p->plan.inputs = grown;
        p->plan.input_cap = ncap;
    }
    size_t n = strlen(raw);
    char *copy = (char *)malloc(n + 1U);
    if (copy == NULL) return false;
    memcpy(copy, raw, n + 1U);
    size_t idx = p->plan.input_count;
    p->plan.inputs[idx].raw  = copy;
    p->plan.inputs[idx].kind = kind;
    p->plan.input_count++;
    if (!msvc_plan_add_event_text(&p->plan, NULL, true, idx)) {
        return false;
    }
    return true;
}

static bool msvc_plan_add_input_token(msvc_link_parse_t *p, const char *raw) {
    if (raw == NULL || raw[0] == '\0') return false;
    int kind;
    if (has_ext(raw, ".obj")) kind = MSVC_IN_OBJ;
    else if (has_ext(raw, ".lib")) kind = MSVC_IN_LIB;
    else if (has_ext(raw, ".res")) kind = MSVC_IN_RES;
    else if (has_ext(raw, ".exp")) kind = MSVC_IN_EXP;
    else if (has_ext(raw, ".def")) {
        kind = MSVC_IN_DEF;
        p->has_exports = true;
    } else if (has_ext(raw, ".manifest")) kind = MSVC_IN_MANIFEST;
    else return false;
    return msvc_plan_add_input(p, kind, raw);
}

static bool msvc_opt_word_value_ok(const char *v) {
    if (v == NULL || v[0] == '\0') return false;
    for (const char *c = v; *c != '\0'; ++c) {
        unsigned char u = (unsigned char)*c;
        if (!(isalnum(u) != 0 || u == ',' || u == '=' || u == '_' ||
              u == '-' || u == '.' || u == '+')) {
            return false;
        }
    }
    return true;
}

static bool msvc_parse_link_option(msvc_link_parse_t *p, const char *tok, bool from_env) {
    char        name[64];
    const char *val = NULL;
    bool        has_val = false;
    if (!msvc_split_option(tok, name, sizeof(name), &val, &has_val)) return false;

    if (strcmp(name, "out") == 0) {
        if (from_env || !has_val || val == NULL || val[0] == '\0') return false;
        p->out = val;
        return true;
    }
    if (strcmp(name, "pdb") == 0) {
        if (from_env || !has_val || val == NULL || val[0] == '\0') return false;
        p->pdb_out = val;
        return true;
    }
    if (strcmp(name, "implib") == 0) {
        if (from_env || !has_val || val == NULL || val[0] == '\0') return false;
        p->implib_out = val;
        return true;
    }
    if (strcmp(name, "manifestfile") == 0) {
        if (from_env || !has_val || val == NULL || val[0] == '\0') return false;
        p->manifest_out = val;
        return true;
    }
    if (strcmp(name, "def") == 0) {
        if (!has_val || val == NULL || val[0] == '\0') return false;
        p->has_exports = true;
        if (!msvc_plan_add_opt_key(p, "def")) return false;
        return msvc_plan_add_input(p, MSVC_IN_DEF, val);
    }
    if (strcmp(name, "export") == 0) {
        if (!has_val || val == NULL || val[0] == '\0') return false;
        p->has_exports = true;
        return msvc_plan_add_opt_kv(p, "export", val);
    }
    if (strcmp(name, "manifestinput") == 0) {
        if (!has_val || val == NULL || val[0] == '\0') return false;
        if (!msvc_plan_add_opt_key(p, "manifestinput")) return false;
        return msvc_plan_add_input(p, MSVC_IN_MANIFESTIN, val);
    }
    if (strcmp(name, "dll") == 0) {
        if (has_val) return false;
        p->is_dll = true;
        return msvc_plan_add_opt_key(p, "dll");
    }
    if (strcmp(name, "nologo") == 0) {
        if (has_val) return false;
        return msvc_plan_add_opt_key(p, "nologo");
    }
    if (strcmp(name, "incremental") == 0) {
        if (!has_val || !cc_ascii_ieq(val, "NO")) return false;
        return msvc_plan_add_opt_kv(p, "incremental", "no");
    }
    if (strcmp(name, "debug") == 0) {
        if (!has_val) {
            p->debug = true;
            return msvc_plan_add_opt_key(p, "debug");
        }
        if (cc_ascii_ieq(val, "FULL")) {
            p->debug = true;
            return msvc_plan_add_opt_kv(p, "debug", "full");
        }
        if (cc_ascii_ieq(val, "NONE")) {
            p->debug = false;
            return msvc_plan_add_opt_kv(p, "debug", "none");
        }
        return false; /* FASTLINK and unknown debug modes are not modeled */
    }
    if (strcmp(name, "manifest") == 0) {
        if (!has_val) {
            p->manifest_mode = 1;
            return msvc_plan_add_opt_key(p, "manifest");
        }
        if (cc_ascii_ieq(val, "NO")) {
            p->manifest_mode = 3;
            return msvc_plan_add_opt_kv(p, "manifest", "no");
        }
        if (cc_ascii_istarts(val, "EMBED")) {
            const char *rest = val + 5;
            if (*rest != '\0' && *rest != ',') return false;
            p->manifest_mode = 2;
            return msvc_plan_add_opt_kv(p, "manifest", val);
        }
        return false;
    }
    if (strcmp(name, "manifestdependency") == 0 ||
        strcmp(name, "manifestuac") == 0 ||
        strcmp(name, "pdbaltpath") == 0) {
        if (!has_val || val == NULL || val[0] == '\0') return false;
        return msvc_plan_add_opt_kv(p, name, val);
    }
    if (strcmp(name, "libpath") == 0) {
        if (!has_val || val == NULL || val[0] == '\0') return false;
        if (!msvc_strvec_push(&p->libdirs, val)) return false;
        return msvc_plan_add_opt_kv(p, "libpath", val);
    }
    if (strcmp(name, "defaultlib") == 0) {
        char norm[FCI_MAX_PATH];
        if (!has_val || val == NULL || val[0] == '\0' ||
            !msvc_norm_lib_name(val, false, norm, sizeof(norm))) {
            return false;
        }
        if (!msvc_strvec_push_unique(&p->default_names, norm)) return false;
        return msvc_plan_add_opt_kv(p, "defaultlib", norm);
    }
    if (strcmp(name, "nodefaultlib") == 0) {
        if (!has_val) {
            p->no_default_all = true;
            return msvc_plan_add_opt_key(p, "nodefaultlib");
        }
        char norm[FCI_MAX_PATH];
        if (val == NULL || val[0] == '\0' ||
            !msvc_norm_lib_name(val, true, norm, sizeof(norm))) {
            return false;
        }
        if (!msvc_strvec_push_unique(&p->disabled_libs, norm)) return false;
        return msvc_plan_add_opt_kv(p, "nodefaultlib", norm);
    }
    if (strcmp(name, "wholearchive") == 0) {
        if (!has_val) return msvc_plan_add_opt_key(p, "wholearchive");
        char norm[FCI_MAX_PATH];
        if (val == NULL || val[0] == '\0' ||
            !msvc_norm_lib_name(val, false, norm, sizeof(norm))) {
            return false;
        }
        if (!msvc_strvec_push_unique(&p->whole_names, norm)) return false;
        return msvc_plan_add_opt_kv(p, "wholearchive", norm);
    }
    if (strcmp(name, "noimplib") == 0) {
        if (has_val) return false;
        p->no_implib = true;
        return msvc_plan_add_opt_key(p, "noimplib");
    }

    static const char *const k_val_opts[] = {
        "machine", "subsystem", "opt", "version", "entry", "stack", "heap",
        "section", "merge", "align", "include", "alternatename",
        "failifmismatch", "ignore", "comment", "cgthreads", "guard",
        "dependentloadflag", "swaprun"
    };
    for (size_t i = 0U; i < sizeof(k_val_opts) / sizeof(k_val_opts[0]); ++i) {
        if (strcmp(name, k_val_opts[i]) == 0) {
            if (!has_val || val == NULL || val[0] == '\0') return false;
            return msvc_plan_add_opt_kv(p, name, val);
        }
    }

    static const char *const k_flag_opts[] = {
        "noexp", "noentry", "largeaddressaware", "dynamicbase", "nxcompat",
        "highentropyva", "safeseh", "cetcompat", "fixed", "free", "release",
        "integritycheck", "allowisolation", "novcfeature", "brepro", "wx",
        "verbose", "headers", "toc", "ltcg", "profile", "appcontainer"
    };
    for (size_t i = 0U; i < sizeof(k_flag_opts) / sizeof(k_flag_opts[0]); ++i) {
        if (strcmp(name, k_flag_opts[i]) == 0) {
            if (has_val) {
                if (!msvc_opt_word_value_ok(val)) return false;
                if (strcmp(name, "ltcg") == 0 && cc_ascii_icontains(val, "incremental")) {
                    return false;
                }
                return msvc_plan_add_opt_kv(p, name, val);
            }
            return msvc_plan_add_opt_key(p, name);
        }
    }
    return false;
}

static bool msvc_env_tokenize(const char *text, msvc_strvec_t *out) {
    if (text == NULL) return true;
    size_t i = 0U;
    size_t n = strlen(text);
    char   tok[FCI_MAX_PATH * 2U];
    while (i < n) {
        while (i < n && isspace((unsigned char)text[i])) i++;
        if (i >= n) break;
        size_t tlen = 0U;
        bool   quote = false;
        while (i < n) {
            char c = text[i];
            if (quote) {
                if (c == '"') {
                    quote = false;
                    i++;
                } else if (c == '\\' && i + 1U < n && text[i + 1U] == '"') {
                    if (tlen + 1U >= sizeof(tok)) return false;
                    tok[tlen++] = '"';
                    i += 2U;
                } else {
                    if (tlen + 1U >= sizeof(tok)) return false;
                    tok[tlen++] = c;
                    i++;
                }
            } else {
                if (isspace((unsigned char)c)) break;
                if (c == '"') {
                    quote = true;
                    i++;
                } else if (c == '\\' && i + 1U < n && text[i + 1U] == '"') {
                    if (tlen + 1U >= sizeof(tok)) return false;
                    tok[tlen++] = '"';
                    i += 2U;
                } else {
                    if (tlen + 1U >= sizeof(tok)) return false;
                    tok[tlen++] = c;
                    i++;
                }
            }
        }
        if (quote) return false;
        tok[tlen] = '\0';
        if (tlen > 0U && !msvc_strvec_push(out, tok)) return false;
    }
    return true;
}

static bool msvc_parse_link_env(msvc_link_parse_t *p) {
    static const char *const k_envs[] = {"LINK", "_LINK_"};
    for (size_t e = 0U; e < sizeof(k_envs) / sizeof(k_envs[0]); ++e) {
        const char *ev = fci_getenv(k_envs[e]);
        if (ev == NULL || ev[0] == '\0') continue;
        msvc_strvec_t toks;
        memset(&toks, 0, sizeof(toks));
        bool ok = msvc_env_tokenize(ev, &toks);
        for (size_t i = 0U; ok && i < toks.count; ++i) {
            const char *tok = toks.items[i];
            if (tok[0] == '@') {
                ok = false;
                break;
            }
            if (tok[0] == '/' || tok[0] == '-') {
                if (!msvc_parse_link_option(p, tok, true)) {
                    ok = false;
                    break;
                }
            } else {
                if (!msvc_plan_add_input_token(p, tok)) {
                    ok = false;
                    break;
                }
            }
        }
        msvc_strvec_free(&toks);
        if (!ok) return false;
    }
    return true;
}

static bool msvc_link_parse_all(msvc_link_parse_t *p, const char *const *argv,
                                size_t argc, bool cl_mode) {
    p->cl_mode = cl_mode;
    if (!msvc_parse_link_env(p)) return false;
    if (!cl_mode) {
        for (size_t i = 1U; i < argc; ++i) {
            const char *a = argv[i];
            if (a == NULL) continue;
            if (a[0] == '/' || a[0] == '-') {
                if (!msvc_parse_link_option(p, a, false)) return false;
            } else {
                if (!msvc_plan_add_input_token(p, a)) return false;
            }
        }
        return true;
    }

    bool        saw_link_sep = false;
    const char *cl_out = NULL;
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        if (a == NULL) continue;
        if (!saw_link_sep && (cc_ascii_ieq(a, "/link") || cc_ascii_ieq(a, "-link"))) {
            saw_link_sep = true;
            if (cl_out != NULL) {
                p->out = cl_out;
                cl_out = NULL;
            }
            continue;
        }
        if (!saw_link_sep) {
            if (cc_ascii_ieq(a, "/nologo") || cc_ascii_ieq(a, "-nologo")) {
                if (!msvc_plan_add_opt_key(p, "nologo")) return false;
                continue;
            }
            if (cc_ascii_ieq(a, "/c") || cc_ascii_ieq(a, "-c")) return false;
            if (cc_ascii_ieq(a, "/LD") || cc_ascii_ieq(a, "-LD")) {
                p->is_dll = true;
                if (!msvc_plan_add_opt_key(p, "dll")) return false;
                continue;
            }
            if (cc_ascii_istarts(a, "/Fe") || cc_ascii_istarts(a, "-Fe")) {
                const char *v = NULL;
                if (a[3] == ':') {
                    v = a + 4;
                } else if (a[3] != '\0') {
                    v = a + 3;
                } else if (i + 1U < argc) {
                    v = argv[++i];
                }
                if (v == NULL || v[0] == '\0') return false;
                cl_out = v;
                continue;
            }
            if (a[0] == '/' || a[0] == '-') return false;
            if (!msvc_plan_add_input_token(p, a)) return false;
            continue;
        }
        if (a[0] == '/' || a[0] == '-') {
            if (!msvc_parse_link_option(p, a, false)) return false;
        } else {
            if (!msvc_plan_add_input_token(p, a)) return false;
        }
    }
    if (!saw_link_sep && cl_out != NULL) p->out = cl_out;
    return true;
}

static bool msvc_directive_name_safe(const char *name) {
    static const char *const k_safe[] = {
        "alternatename", "assemblydebug", "comment", "delayload",
        "dependentloadflag", "export", "failifmismatch", "guardsym", "ignore",
        "include", "manifestdependency", "merge", "section", "throwingnew",
        "subsystem", "version", "entry", "align", "stack", "heap", "opt",
        "noentry", "fixed", "largeaddressaware", "dynamicbase", "nxcompat",
        "highentropyva", "safeseh", "cetcompat", "guard", "appcontainer",
        "allowisolation", "ltcg", "release", "integritycheck", "noimplib",
        "noexp", "verbose", "wx", "machine", "manifestuac", "pdbaltpath"
    };
    for (size_t i = 0U; i < sizeof(k_safe) / sizeof(k_safe[0]); ++i) {
        if (strcmp(name, k_safe[i]) == 0) return true;
    }
    return false;
}

static bool msvc_handle_directive_token(msvc_link_parse_t *p, const char *tok) {
    char        name[64];
    const char *val = NULL;
    bool        has_val = false;
    if (!msvc_split_option(tok, name, sizeof(name), &val, &has_val)) return false;
    if (strcmp(name, "defaultlib") == 0) {
        char norm[FCI_MAX_PATH];
        if (!has_val || val == NULL || val[0] == '\0' ||
            !msvc_norm_lib_name(val, false, norm, sizeof(norm))) {
            return false;
        }
        return msvc_strvec_push_unique(&p->default_names, norm);
    }
    if (strcmp(name, "wholearchive") == 0) {
        if (!has_val) return true;
        char norm[FCI_MAX_PATH];
        if (val == NULL || val[0] == '\0' ||
            !msvc_norm_lib_name(val, false, norm, sizeof(norm))) {
            return false;
        }
        return msvc_strvec_push_unique(&p->whole_names, norm);
    }
    if (strcmp(name, "disallowlib") == 0 || strcmp(name, "nodefaultlib") == 0) {
        /* Command-line /NODEFAULTLIB controls suppression. Treating a directive's
         * disallow list as extra hashed inputs is conservative and avoids stale
         * hits if order semantics differ. */
        if (has_val && (val == NULL || val[0] == '\0')) return false;
        return true;
    }
    if (strcmp(name, "export") == 0) {
        if (!has_val || val == NULL || val[0] == '\0') return false;
        if (!p->parsing_archive) p->has_exports = true;
        return true;
    }
    static const char *const k_reject[] = {
        "assemblymodule", "assemblyresource", "order", "stub", "keyfile",
        "certificate", "map", "mapinfo", "pdb", "pdbstripped", "ilk",
        "pdbinject", "manifestfile", "manifestinput", "def", "natvis",
        "sourcelink", "linkrepro", "linkreprotarget", "winmd", "winmdfile",
        "winmdkeyfile", "base"
    };
    for (size_t i = 0U; i < sizeof(k_reject) / sizeof(k_reject[0]); ++i) {
        if (strcmp(name, k_reject[i]) == 0) return false;
    }
    if (!msvc_directive_name_safe(name)) return false;
    return true;
}

static bool msvc_parse_directive_text(msvc_link_parse_t *p, const uint8_t *d, size_t len) {
    size_t pos = 0U;
    char   tok[MSVC_LINK_TOKEN_MAX];
    while (pos < len) {
        while (pos < len && (d[pos] == '\0' || isspace((int)d[pos]) != 0)) pos++;
        if (pos >= len) break;
        size_t tlen = 0U;
        bool   quote = false;
        while (pos < len) {
            uint8_t c = d[pos];
            if (quote) {
                if (c == '"') {
                    quote = false;
                    pos++;
                } else {
                    if (tlen + 1U >= sizeof(tok)) return false;
                    tok[tlen++] = (char)c;
                    pos++;
                }
            } else {
                if (c == '\0' || isspace((int)c) != 0) break;
                if (c == '"') {
                    quote = true;
                    pos++;
                } else {
                    if (tlen + 1U >= sizeof(tok)) return false;
                    tok[tlen++] = (char)c;
                    pos++;
                }
            }
        }
        if (quote) return false;
        tok[tlen] = '\0';
        if (tlen == 0U) continue;
        if (!msvc_handle_directive_token(p, tok)) return false;
    }
    return true;
}

static uint16_t msvc_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}

static uint32_t msvc_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool msvc_parse_coff_directives(msvc_link_parse_t *p, const uint8_t *d, size_t len) {
    if (d == NULL || len < 20U) return false;
    uint64_t nsec = 0U;
    uint64_t sec_off = 0U;
    uint16_t sig1 = msvc_le16(d);
    uint16_t sig2 = msvc_le16(d + 2U);
    if (sig1 == 0U && sig2 == 0xFFFFU) {
        if (len < 56U) return false;
        uint16_t ver = msvc_le16(d + 4U);
        if (ver < 2U) return false; /* import header or ANON(/GL) object */
        nsec    = (uint64_t)msvc_le32(d + 44U);
        sec_off = 56U;
    } else {
        nsec    = (uint64_t)msvc_le16(d + 2U);
        uint16_t opt_hdr = msvc_le16(d + 16U);
        sec_off = 20U + (uint64_t)opt_hdr;
    }
    if (sec_off > (uint64_t)len) return false;
    uint64_t avail = (uint64_t)len - sec_off;
    if (nsec > avail / 40U) return false;

    for (uint64_t si = 0U; si < nsec; ++si) {
        const uint8_t *sec = d + sec_off + si * 40U;
        if (memcmp(sec, ".drectve", 8U) != 0) continue;
        uint32_t raw_size = msvc_le32(sec + 16U);
        uint32_t raw_ptr  = msvc_le32(sec + 20U);
        if ((uint64_t)raw_ptr > (uint64_t)len ||
            (uint64_t)raw_size > (uint64_t)len - (uint64_t)raw_ptr) {
            return false;
        }
        if (!msvc_parse_directive_text(p, d + raw_ptr, (size_t)raw_size)) return false;
    }
    return true;
}

static bool msvc_parse_archive_directives(msvc_link_parse_t *p, const uint8_t *d, size_t len) {
    if (d == NULL || len < 8U || memcmp(d, "!<arch>\n", 8U) != 0) return false;
    bool prev_archive = p->parsing_archive;
    p->parsing_archive = true;
    bool ok = true;
    size_t pos = 8U;
    while (ok && pos < len) {
        if (len - pos < 60U) { ok = false; break; }
        const uint8_t *hdr = d + pos;
        if (hdr[58] != '`' || hdr[59] != '\n') { ok = false; break; }
        char namebuf[17];
        memcpy(namebuf, hdr, 16U);
        namebuf[16] = '\0';
        size_t nlen = 16U;
        while (nlen > 0U && (namebuf[nlen - 1U] == ' ' || namebuf[nlen - 1U] == '\0')) {
            nlen--;
        }
        namebuf[nlen] = '\0';

        char sizebuf[11];
        memcpy(sizebuf, hdr + 48U, 10U);
        sizebuf[10] = '\0';
        size_t sp = 0U;
        while (sp < 10U && (sizebuf[sp] == ' ' || sizebuf[sp] == '\t')) sp++;
        if (sp == 10U) { ok = false; break; }
        uint64_t msize = 0U;
        bool any_digit = false;
        for (; sp < 10U; ++sp) {
            char c = sizebuf[sp];
            if (c == ' ' || c == '\t' || c == '\0') break;
            if (c < '0' || c > '9') { ok = false; break; }
            any_digit = true;
            msize = msize * 10U + (uint64_t)(c - '0');
            if (msize > (uint64_t)(len - pos - 60U)) { ok = false; break; }
        }
        if (!ok || !any_digit) { ok = false; break; }
        size_t data_pos = pos + 60U;
        if (msize > (uint64_t)(len - data_pos)) { ok = false; break; }
        size_t next = data_pos + (size_t)msize + ((msize & 1U) != 0U ? 1U : 0U);
        if (next > len) { ok = false; break; }

        if (strcmp(namebuf, "/") == 0 || strcmp(namebuf, "//") == 0) {
            pos = next;
            continue;
        }
        const uint8_t *m = d + data_pos;
        size_t         mlen = (size_t)msize;
        if (mlen < 4U) { ok = false; break; }
        uint16_t msig1 = msvc_le16(m);
        uint16_t msig2 = msvc_le16(m + 2U);
        if (msig1 == 0U && msig2 == 0xFFFFU) {
            if (mlen < 6U) { ok = false; break; }
            uint16_t mver = msvc_le16(m + 4U);
            if (mver == 0U) {
                pos = next; /* short import member: no linker directives */
                continue;
            }
            if (mver < 2U) { ok = false; break; } /* unsupported ANON/LTCG member */
        }
        if (!msvc_parse_coff_directives(p, m, mlen)) { ok = false; break; }
        pos = next;
    }
    p->parsing_archive = prev_archive;
    return ok && pos == len;
}

static bool msvc_link_read_bytes(const char *path, uint8_t **data_out, size_t *len_out,
                                 fci_stat_t *meta_out) {
    uint8_t *data = NULL;
    size_t   len  = 0U;
    fci_stat_t meta;
    memset(&meta, 0, sizeof(meta));
    if (fci_read_file_meta(path, (size_t)MSVC_LINK_MAX_FILE_BYTES, &data, &len, &meta, NULL) !=
            FCI_OK || data == NULL) {
        free(data);
        return false;
    }
    if (!meta.exists || meta.is_dir) {
        free(data);
        return false;
    }
    *data_out = data;
    *len_out  = len;
    if (meta_out != NULL) *meta_out = meta;
    return true;
}

static bool msvc_build_search_dirs(msvc_link_parse_t *p) {
    if (!msvc_strvec_push_unique(&p->search_dirs, ".")) return false;
    for (size_t i = 0U; i < p->libdirs.count; ++i) {
        if (!msvc_strvec_push_unique(&p->search_dirs, p->libdirs.items[i])) return false;
    }
    const char *lib = fci_getenv("LIB");
    while (lib != NULL && *lib != '\0') {
        const char *semi = strchr(lib, ';');
        const char *seg  = lib;
        size_t      slen = semi != NULL ? (size_t)(semi - lib) : strlen(lib);
        while (slen > 0U && (seg[0] == ' ' || seg[0] == '\t')) { seg++; slen--; }
        while (slen > 0U && (seg[slen - 1U] == ' ' || seg[slen - 1U] == '\t')) slen--;
        if (slen >= 2U && seg[0] == '"' && seg[slen - 1U] == '"') { seg++; slen -= 2U; }
        if (slen > 0U && slen < FCI_MAX_PATH) {
            char dir[FCI_MAX_PATH];
            memcpy(dir, seg, slen);
            dir[slen] = '\0';
            if (!msvc_strvec_push_unique(&p->search_dirs, dir)) return false;
        }
        if (semi == NULL) break;
        lib = semi + 1;
    }
    return true;
}

static void msvc_hash_link_env(fci_blake3_t *h) {
    static const char *const k_env[] = {
        "LIB", "LIBPATH", "INCLUDE", "LINK", "_LINK_",
        "VCToolsVersion", "VCToolsInstallDir", "WindowsSdkDir",
        "WindowsSDKVersion", "UniversalCRTSdkDir", "UCRTVersion",
        "VCINSTALLDIR", "VSINSTALLDIR", "Platform"
    };
    for (size_t i = 0U; i < sizeof(k_env) / sizeof(k_env[0]); ++i) {
        const char *ev = fci_getenv(k_env[i]);
        uint8_t present = (ev != NULL) ? 1U : 0U;
        hash_str(h, k_env[i]);
        fci_blake3_update(h, &present, 1U);
        if (ev != NULL) hash_str(h, ev);
    }
}

static bool msvc_hash_link_tool_identity(fci_blake3_t *h, const char *cmd, bool lld_link) {
    char       resolved[FCI_MAX_PATH];
    fci_stat_t st;
    if (!resolve_compiler_path(cmd, resolved, sizeof(resolved))) return false;
    if (fci_stat(resolved, &st) != FCI_OK || !st.exists || st.is_dir) return false;
    hash_str(h, "msvc-link-tool");
    hash_str(h, lld_link ? "lld-link" : "link");
    hash_str(h, cmd);
    hash_str(h, resolved);
    uint8_t meta[16];
    fci_store_le64(meta, st.size);
    fci_store_le64(meta + 8U, (uint64_t)st.mtime_ns);
    fci_blake3_update(h, meta, 16U);

    const char *pargs[3];
    size_t      pn = 0U;
    pargs[pn++] = resolved;
    if (lld_link) pargs[pn++] = "--version";
    pargs[pn] = NULL;
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = pargs;
    spec.argc             = pn;
    spec.timeout_ms       = 10000U;
    spec.max_output_bytes = 65536U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_status_t ps = fci_proc_run(&spec, &res, NULL);
    bool ok = (ps == FCI_OK && !res.timed_out &&
               (res.stdout_len > 0U || res.stderr_len > 0U) &&
               (!lld_link || res.exit_code == 0));
    if (ok) {
        hash_str(h, "version");
        if (res.stdout_buf != NULL && res.stdout_len > 0U) {
            fci_blake3_update(h, res.stdout_buf, res.stdout_len);
        }
        if (res.stderr_buf != NULL && res.stderr_len > 0U) {
            fci_blake3_update(h, res.stderr_buf, res.stderr_len);
        }
    }
    fci_proc_result_free(&res);
    return ok;
}

static bool msvc_find_cl_linker(const char *cl_path, char *out, size_t cap) {
    const char *base = cl_path;
    for (const char *s = cl_path; s != NULL && *s != '\0'; ++s) {
        if (*s == '/' || *s == '\\') base = s;
    }
    if (base != cl_path) {
        size_t dlen = (size_t)(base - cl_path);
        if (dlen + 9U < cap) {
            char dir[FCI_MAX_PATH];
            if (dlen < sizeof(dir)) {
                memcpy(dir, cl_path, dlen);
                dir[dlen] = '\0';
                if (fci_path_join(out, cap, dir, "link.exe") == FCI_OK &&
                    fci_is_regular_file(out)) {
                    return true;
                }
            }
        }
    }
    return resolve_compiler_path("link", out, cap);
}

static bool msvc_path_join_checked(char *out, size_t cap, const char *dir, const char *leaf) {
    return fci_path_join(out, cap, dir, leaf) == FCI_OK;
}

static bool msvc_resolve_lib_candidates(const msvc_link_parse_t *p, const char *name,
                                        bool has_path, msvc_strvec_t *out) {
    memset(out, 0, sizeof(*out));
    if (has_path) {
        fci_stat_t st;
        if (fci_stat(name, &st) == FCI_OK && st.exists && !st.is_dir) {
            return msvc_strvec_push(out, name);
        }
        return false;
    }
    for (size_t i = 0U; i < p->search_dirs.count; ++i) {
        char cand[FCI_MAX_PATH];
        if (!msvc_path_join_checked(cand, sizeof(cand), p->search_dirs.items[i], name)) {
            continue;
        }
        fci_stat_t st;
        if (fci_stat(cand, &st) == FCI_OK && st.exists && !st.is_dir) {
            if (!msvc_strvec_push_unique(out, cand)) return false;
        }
    }
    return out->count > 0U;
}

static bool msvc_lib_is_disabled(const msvc_link_parse_t *p, const char *lib_key) {
    char stripped[FCI_MAX_PATH];
    if (!msvc_norm_lib_name(lib_key, true, stripped, sizeof(stripped))) return false;
    return msvc_strvec_contains(&p->disabled_libs, stripped);
}

static bool msvc_hash_lib_file(fci_blake3_t *h, const char *path,
                               msvc_link_parse_t *p, fci_statcache_t *sc, bool debug) {
    uint8_t *data = NULL;
    size_t   len  = 0U;
    fci_stat_t meta;
    if (!msvc_link_read_bytes(path, &data, &len, &meta)) return false;
    fci_digest_t dig;
    fci_statcache_hash_buffer_ex(sc, path, data, len, &meta, &dig, NULL);
    bool ok = msvc_parse_archive_directives(p, data, len);
    free(data);
    if (!ok) return false;
    hash_str(h, "msvc-lib-candidate");
    if (debug) hash_str(h, path);
    fci_blake3_update(h, dig.bytes, 32U);
    return true;
}

static bool msvc_hash_lib_request(fci_blake3_t *h, const char *marker,
                                  const char *key, const char *lookup, bool has_path,
                                  msvc_link_parse_t *p, fci_statcache_t *sc, bool debug) {
    msvc_strvec_t cands;
    memset(&cands, 0, sizeof(cands));
    if (!msvc_resolve_lib_candidates(p, lookup, has_path, &cands) || cands.count == 0U) {
        msvc_strvec_free(&cands);
        return false;
    }
    hash_str(h, marker);
    hash_str(h, key);
    bool ok = true;
    for (size_t i = 0U; ok && i < cands.count; ++i) {
        ok = msvc_hash_lib_file(h, cands.items[i], p, sc, debug);
    }
    msvc_strvec_free(&cands);
    return ok;
}

static bool msvc_hash_input_event(fci_blake3_t *h, const msvc_link_input_t *in,
                                  msvc_link_parse_t *p, fci_statcache_t *sc, bool debug) {
    if (in->kind == MSVC_IN_LIB) {
        bool has_path = msvc_has_path_sep(in->raw);
        char key[FCI_MAX_PATH];
        if (!msvc_norm_lib_name(in->raw, false, key, sizeof(key))) return false;
        const char *lookup = has_path ? in->raw : msvc_path_leaf(in->raw);
        if (!has_path && !msvc_strvec_push_unique(&p->explicit_lib_keys, key)) {
            return false;
        }
        return msvc_hash_lib_request(h, "msvc-input-lib", key, lookup, has_path, p, sc,
                                     debug);
    }
    if (in->kind == MSVC_IN_OBJ) {
        fci_stat_t st;
        if (fci_stat(in->raw, &st) != FCI_OK || !st.exists || st.is_dir) return false;
        uint8_t *data = NULL;
        size_t   len  = 0U;
        fci_stat_t meta;
        if (!msvc_link_read_bytes(in->raw, &data, &len, &meta)) return false;
        fci_digest_t dig;
        fci_statcache_hash_buffer_ex(sc, in->raw, data, len, &meta, &dig, NULL);
        bool ok = msvc_parse_coff_directives(p, data, len);
        free(data);
        if (!ok) return false;
        hash_str(h, "msvc-input");
        hash_str(h, "obj");
        if (debug) hash_str(h, in->raw);
        fci_blake3_update(h, dig.bytes, 32U);
        return true;
    }
    const char *kinds = NULL;
    switch (in->kind) {
        case MSVC_IN_RES: kinds = "res"; break;
        case MSVC_IN_EXP: kinds = "exp"; break;
        case MSVC_IN_DEF: kinds = "def"; break;
        case MSVC_IN_MANIFESTIN: kinds = "manifestinput"; break;
        case MSVC_IN_MANIFEST: kinds = "manifest"; break;
        default: return false;
    }
    fci_stat_t st;
    if (fci_stat(in->raw, &st) != FCI_OK || !st.exists || st.is_dir) return false;
    fci_digest_t dig;
    if (fci_statcache_hash_file(sc, in->raw, &dig, NULL, NULL, NULL) != FCI_OK) {
        return false;
    }
    hash_str(h, "msvc-input");
    hash_str(h, kinds);
    if (debug) hash_str(h, in->raw);
    fci_blake3_update(h, dig.bytes, 32U);
    return true;
}

static bool msvc_hash_lib_closure(fci_blake3_t *h, msvc_link_parse_t *p,
                                  fci_statcache_t *sc, bool debug) {
    msvc_strvec_t seen;
    msvc_strvec_t queue;
    memset(&seen, 0, sizeof(seen));
    memset(&queue, 0, sizeof(queue));
    bool ok = true;
    for (size_t i = 0U; ok && i < p->explicit_lib_keys.count; ++i) {
        ok = msvc_strvec_push_unique(&seen, p->explicit_lib_keys.items[i]);
    }
    size_t def_cur = 0U;
    size_t whole_cur = 0U;
    size_t qi = 0U;
    while (ok) {
        while (ok && def_cur < p->default_names.count) {
            const char *nm = p->default_names.items[def_cur++];
            if (p->no_default_all || msvc_lib_is_disabled(p, nm)) continue;
            if (!msvc_strvec_contains(&seen, nm)) {
                if (!msvc_strvec_push(&seen, nm) || !msvc_strvec_push(&queue, nm)) {
                    ok = false;
                }
            }
        }
        while (ok && whole_cur < p->whole_names.count) {
            const char *nm = p->whole_names.items[whole_cur++];
            if (!msvc_strvec_contains(&seen, nm)) {
                if (!msvc_strvec_push(&seen, nm) || !msvc_strvec_push(&queue, nm)) {
                    ok = false;
                }
            }
        }
        if (!ok || qi >= queue.count) break;
        const char *nm = queue.items[qi++];
        bool has_path = msvc_has_path_sep(nm);
        const char *lookup = has_path ? nm : msvc_path_leaf(nm);
        if (!msvc_hash_lib_request(h, "msvc-link-lib", nm, lookup, has_path, p, sc,
                                   debug)) {
            ok = false;
        }
    }
    msvc_strvec_free(&seen);
    msvc_strvec_free(&queue);
    return ok;
}

static bool msvc_replace_ext(const char *path, const char *ext, char *out, size_t cap) {
    size_t plen = strlen(path);
    const char *leaf = msvc_path_leaf(path);
    const char *dot = strrchr(leaf, '.');
    size_t keep = dot != NULL ? (size_t)(dot - path) : plen;
    size_t elen = strlen(ext);
    if (keep + elen + 1U > cap) return false;
    memcpy(out, path, keep);
    memcpy(out + keep, ext, elen + 1U);
    return true;
}

static bool msvc_append_suffix(const char *path, const char *suffix, char *out, size_t cap) {
    size_t plen = strlen(path);
    size_t slen = strlen(suffix);
    if (plen + slen + 1U > cap) return false;
    memcpy(out, path, plen);
    memcpy(out + plen, suffix, slen + 1U);
    return true;
}

static bool msvc_out_dup(const char *const *outs, size_t count, const char *candidate) {
    for (size_t i = 0U; i < count; ++i) {
        if (cc_ascii_ieq(outs[i], candidate)) return true;
    }
    return false;
}

static bool msvc_cl_args_look_like_link(const char *const *argv, size_t argc) {
    bool has_input = false;
    bool after_link = false;
    for (size_t i = 1U; i < argc; ++i) {
        const char *a = argv[i];
        if (a == NULL) continue;
        if (!after_link && (cc_ascii_ieq(a, "/link") || cc_ascii_ieq(a, "-link"))) {
            after_link = true;
            continue;
        }
        if (!after_link && (cc_ascii_ieq(a, "/c") || cc_ascii_ieq(a, "-c"))) return false;
        if (has_c_source_ext(a)) return false;
        if (a[0] == '/' || a[0] == '-') continue;
        if (has_ext(a, ".obj") || has_ext(a, ".lib") || has_ext(a, ".res") ||
            has_ext(a, ".exp") || has_ext(a, ".def") || has_ext(a, ".manifest")) {
            has_input = true;
        } else {
            return false;
        }
    }
    return has_input;
}

static bool try_exec_msvc_link_core(const fci_ccache_opts_t *opts,
                                    const char *const *argv, size_t argc,
                                    const char *const *parse_argv, size_t parse_argc,
                                    const char *tname, bool cl_mode,
                                    uint64_t t_total,
                                    fci_ccache_stats_t *st_local,
                                    fci_status_t *rc_out,
                                    fci_err_t *err) {
    msvc_link_parse_t p;
    memset(&p, 0, sizeof(p));
    const char *cdir = resolve_cache_dir(opts);
    const char *stage = "parse";
    bool ok = false;
    fci_cas_t cas;
    memset(&cas, 0, sizeof(cas));
    fci_statcache_t *sc = NULL;

    if (!msvc_link_parse_all(&p, parse_argv, parse_argc, cl_mode)) goto fail;

    stage = "validate";
    if (p.out == NULL || p.out[0] == '\0') goto fail;
    if (cc_ascii_ieq(p.out, "/dev/null") || cc_ascii_ieq(p.out, "NUL")) goto fail;
    {
        size_t olen = strlen(p.out);
        if (olen == 0U || p.out[olen - 1U] == '/' || p.out[olen - 1U] == '\\') goto fail;
    }
    if (cl_mode && cc_msvc_cl_env()) goto fail;

    if (p.no_implib && p.implib_out != NULL) goto fail;
    bool manifest_side = false;
    if (p.manifest_mode == 2) {
        if (p.manifest_out != NULL) goto fail;
    } else if (p.manifest_mode == 3) {
        if (p.manifest_out != NULL) goto fail;
    } else if (p.manifest_mode == 1) {
        manifest_side = true;
    } else if (p.manifest_out != NULL) {
        /* /MANIFESTFILE without /MANIFEST produces no file; stay conservative. */
        goto fail;
    }

    size_t n_obj = 0U, n_lib = 0U, n_res = 0U;
    for (size_t i = 0U; i < p.plan.input_count; ++i) {
        if (p.plan.inputs[i].kind == MSVC_IN_OBJ) n_obj++;
        else if (p.plan.inputs[i].kind == MSVC_IN_LIB) n_lib++;
        else if (p.plan.inputs[i].kind == MSVC_IN_RES) n_res++;
    }
    if (n_obj + n_lib + n_res == 0U) goto fail;
    if (!msvc_build_search_dirs(&p)) goto fail;

    stage = "cache-open";
    {
        fci_err_t cerr;
        fci_err_clear(&cerr);
        if (fci_cas_open(&cas, cdir, 1U, &cerr) != FCI_OK) goto fail;
        char scpath[FCI_MAX_PATH];
        if (fci_path_join(scpath, sizeof(scpath), cdir, "statcache.bin") == FCI_OK) {
            sc = fci_statcache_open(scpath);
            if (sc != NULL) fci_statcache_set_verify(sc, resolve_verify_mode(opts));
        }
    }

    uint64_t     t_scan = fci_now_ns();
    fci_blake3_t lh;
    fci_blake3_init(&lh);
    hash_str(&lh, "fastci-link-msvc-v1");
    hash_str(&lh, fci_os_host_name());
    hash_str(&lh, FCI_ARCH_NAME);
    hash_str(&lh, fci_os_arch_name());

    stage = "identity";
    if (cl_mode) {
        char       cl_path[FCI_MAX_PATH];
        fci_stat_t cl_st;
        if (!resolve_compiler_path(parse_argv[0], cl_path, sizeof(cl_path)) ||
            fci_stat(cl_path, &cl_st) != FCI_OK || !cl_st.exists || cl_st.is_dir) {
            goto fail;
        }
        hash_compiler_identity(&lh, parse_argv[0], cdir, "cl");
        char link_path[FCI_MAX_PATH];
        if (!msvc_find_cl_linker(cl_path, link_path, sizeof(link_path))) goto fail;
        if (!msvc_hash_link_tool_identity(&lh, link_path, false)) goto fail;
    } else {
        bool is_lld = strcmp(tname, "lld-link") == 0;
        if (!msvc_hash_link_tool_identity(&lh, parse_argv[0], is_lld)) goto fail;
    }

    msvc_hash_link_env(&lh);
    cc_hash_diag_and_codegen_env(&lh);

    char cwd[FCI_MAX_PATH];
    bool have_cwd = (fci_getcwd(cwd, sizeof(cwd), NULL) == FCI_OK);

    const char *out_paths[4];
    bool        optional[4] = {false, false, false, false};
    size_t      out_count = 0U;
    char        derived[4][FCI_MAX_PATH];
    size_t      derived_count = 0U;

    out_paths[out_count++] = p.out;
    {
        char out_leaf[512];
        const char *leaf = msvc_path_leaf(p.out);
        if (leaf == NULL || leaf[0] == '\0' || strlen(leaf) >= sizeof(out_leaf)) goto fail;
        memcpy(out_leaf, leaf, strlen(leaf) + 1U);
        hash_str(&lh, "output");
        hash_str(&lh, out_leaf);
    }
    if (p.debug) {
        if (!have_cwd) goto fail;
        hash_str(&lh, "debug-cwd");
        hash_str(&lh, cwd);
        hash_str(&lh, "debug-out");
        hash_str(&lh, p.out);
    }
    if (p.debug) {
        const char *pdbout = NULL;
        if (p.pdb_out != NULL) {
            pdbout = p.pdb_out;
        } else {
            if (derived_count >= 4U ||
                !msvc_replace_ext(p.out, ".pdb", derived[derived_count],
                                  sizeof(derived[0]))) {
                goto fail;
            }
            pdbout = derived[derived_count++];
        }
        if (msvc_out_dup(out_paths, out_count, pdbout) || out_count >= 4U) goto fail;
        out_paths[out_count] = pdbout;
        optional[out_count]  = false;
        out_count++;
        hash_str(&lh, "debug-pdb");
        hash_str(&lh, pdbout);
    }
    if (manifest_side) {
        const char *manout = NULL;
        if (p.manifest_out != NULL) {
            manout = p.manifest_out;
        } else {
            if (derived_count >= 4U ||
                !msvc_append_suffix(p.out, ".manifest", derived[derived_count],
                                    sizeof(derived[0]))) {
                goto fail;
            }
            manout = derived[derived_count++];
        }
        if (msvc_out_dup(out_paths, out_count, manout) || out_count >= 4U) goto fail;
        out_paths[out_count] = manout;
        optional[out_count]  = false;
        out_count++;
    }

    stage = "inputs";
    size_t input_count = 0U;
    for (size_t ev_i = 0U; ev_i < p.plan.event_count; ++ev_i) {
        const msvc_link_event_t *ev = &p.plan.events[ev_i];
        if (!ev->is_input) {
            hash_str(&lh, "opt");
            hash_str(&lh, ev->text != NULL ? ev->text : "");
        } else {
            if (ev->input_idx >= p.plan.input_count) goto fail;
            const msvc_link_input_t *in = &p.plan.inputs[ev->input_idx];
            if (!msvc_hash_input_event(&lh, in, &p, sc, p.debug)) goto fail;
            input_count++;
        }
    }

    stage = "default-libs";
    if (!msvc_hash_lib_closure(&lh, &p, sc, p.debug)) goto fail;
    input_count += p.default_names.count + p.whole_names.count;

    /* Import library and export object are produced for DLLs and whenever any
     * export is requested (command-line or .drectve). They are optional because
     * links without exports create neither file. */
    if (p.is_dll || p.has_exports) {
        if (!p.no_implib) {
            const char *libout = NULL;
            if (p.implib_out != NULL) {
                libout = p.implib_out;
            } else {
                if (derived_count >= 4U ||
                    !msvc_replace_ext(p.out, ".lib", derived[derived_count],
                                      sizeof(derived[0]))) {
                    goto fail;
                }
                libout = derived[derived_count++];
            }
            if (msvc_out_dup(out_paths, out_count, libout) || out_count >= 4U) goto fail;
            out_paths[out_count] = libout;
            optional[out_count]  = true;
            out_count++;
        }
        {
            const char *expout = NULL;
            if (derived_count >= 4U) goto fail;
            if (p.implib_out != NULL) {
                if (!msvc_replace_ext(p.implib_out, ".exp", derived[derived_count],
                                      sizeof(derived[0]))) {
                    goto fail;
                }
            } else {
                if (!msvc_replace_ext(p.out, ".exp", derived[derived_count],
                                      sizeof(derived[0]))) {
                    goto fail;
                }
            }
            expout = derived[derived_count++];
            if (msvc_out_dup(out_paths, out_count, expout) || out_count >= 4U) goto fail;
            out_paths[out_count] = expout;
            optional[out_count]  = true;
            out_count++;
        }
    }

    if (sc != NULL) {
        (void)fci_statcache_flush(sc, NULL);
        fci_statcache_close(sc);
        sc = NULL;
    }

    fci_digest_t lkey;
    fci_blake3_final(&lh, &lkey);

    st_local->cacheable      = true;
    st_local->scan_ns        = fci_now_ns() - t_scan;
    st_local->headers_hashed = input_count;

    *rc_out = exec_with_blob_cache(opts, argv, argc, "link", p.out,
                                   out_paths, out_count, optional,
                                   true, true, &lkey, &cas, t_total,
                                   st_local, err);
    ok = true;

fail:
    if (!ok && opts != NULL && opts->verbose) {
        fprintf(stderr, "[fastci link] fallback (%s)\n", stage);
    }
    if (sc != NULL) fci_statcache_close(sc);
    msvc_link_parse_free(&p);
    return ok;
}

static bool try_exec_msvc_link(const fci_ccache_opts_t *opts,
                               const char *const *argv, size_t argc,
                               const char *const *parse_argv, size_t parse_argc,
                               const char *tname, uint64_t t_total,
                               fci_ccache_stats_t *st_local,
                               fci_status_t *rc_out, fci_err_t *err) {
    return try_exec_msvc_link_core(opts, argv, argc, parse_argv, parse_argc,
                                   tname, false, t_total, st_local, rc_out, err);
}

static bool try_exec_msvc_cl_link(const fci_ccache_opts_t *opts,
                                  const char *const *argv, size_t argc,
                                  const char *const *parse_argv, size_t parse_argc,
                                  uint64_t t_total,
                                  fci_ccache_stats_t *st_local,
                                  fci_status_t *rc_out, fci_err_t *err) {
    return try_exec_msvc_link_core(opts, argv, argc, parse_argv, parse_argc,
                                   "cl", true, t_total, st_local, rc_out, err);
}

static void cc_hash_diag_and_codegen_env(fci_blake3_t *h) {
    /* Diagnostics language/colours are replayed from the cache, and MSVC's
     * /showIncludes prefix follows VSLANG. ccache treats these as inputs. */
    static const char *const k_diag_env[] = {
        "LANG", "LC_ALL", "LC_CTYPE", "LC_MESSAGES", "GCC_COLORS", "VSLANG",
        "FORCE_COLOR", "NO_COLOR", "CLICOLOR_FORCE", "GCC_EXTRA_DIAGNOSTIC_OUTPUT"
    };
    for (size_t i = 0; i < sizeof(k_diag_env) / sizeof(k_diag_env[0]); ++i) {
        const char *ev      = fci_getenv(k_diag_env[i]);
        uint8_t     present = (ev != NULL) ? 1U : 0U;
        hash_str(h, k_diag_env[i]);
        fci_blake3_update(h, &present, 1U);
        if (ev != NULL) {
            hash_str(h, ev);
        }
    }
    /* Toolchain/platform variables that change code generation, embedded
     * timestamps, or compiler selection without changing probed include dirs. */
    static const char *const k_codegen_env[] = {
        "GCC_COMPARE_DEBUG", "I_MPI_CC", "I_MPI_CXX", "CCC_OVERRIDE_OPTIONS",
        "MACOSX_DEPLOYMENT_TARGET", "IPHONEOS_DEPLOYMENT_TARGET",
        "TVOS_DEPLOYMENT_TARGET", "WATCHOS_DEPLOYMENT_TARGET",
        "XROS_DEPLOYMENT_TARGET", "DRIVERKIT_DEPLOYMENT_TARGET",
        "DEVELOPER_DIR", "SDKROOT", "SOURCE_DATE_EPOCH", "ZERO_AR_DATE",
        "CLANG_CONFIG_FILE_SYSTEM_DIR", "CLANG_CONFIG_FILE_USER_DIR",
        "ZIG_LIB_DIR", "RUST_TARGET_PATH"
    };
    for (size_t i = 0; i < sizeof(k_codegen_env) / sizeof(k_codegen_env[0]); ++i) {
        const char *ev      = fci_getenv(k_codegen_env[i]);
        uint8_t     present = (ev != NULL) ? 1U : 0U;
        hash_str(h, k_codegen_env[i]);
        fci_blake3_update(h, &present, 1U);
        if (ev != NULL) {
            hash_str(h, ev);
        }
    }
}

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

static bool try_exec_rustc(const fci_ccache_opts_t *opts,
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

    const char *cdir = resolve_cache_dir(opts);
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
            fci_statcache_set_verify(sc, resolve_verify_mode(opts));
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

/* ---- Zig / Swift / esbuild single-artifact caching ---- */
static bool try_exec_simple_lang(const fci_ccache_opts_t *opts,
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

    const char *cdir = resolve_cache_dir(opts);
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
            fci_statcache_set_verify(sc, resolve_verify_mode(opts));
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

static bool cc_implicit_incdirs(const char *const *parse_argv, size_t parse_argc,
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

static void hash_toolchain_overrides(fci_blake3_t *h, const char *const *argv, size_t argc) {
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

static bool cc_toolset_get(const char *const *parse_argv, size_t parse_argc,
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

static void cc_toolset_hash(fci_blake3_t *h, const cc_toolset_t *ts) {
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

/* ---- Direct-mode include manifest cache (<cdir>/manifests/<h0..1>/<hex>.man) ----
 * Caches the resolved dependency file list + combined_digest of a C/C++ translation unit
 * keyed by (lang, flags, cwd, src_file, search_dirs, forced_includes).
 *
 * Soundness invariants:
 * - Every searched directory (iquote_dirs, scan_dirs, source parent, resolved file parents,
 *   and earlier-search-dir relative subdirs) is verified on lookup via stat mtime_ns.
 * - Any "hot" directory (mtime within 2s of wall time, or clock skew) ALSO records and
 *   verifies an order-independent hash of all direct entry names, catching same-tick
 *   shadow header creation, .gch creation, and file deletion.
 * - Every resolved dependency file is verified through fci_statcache_hash_file_ex() with
 *   the active verify mode (FAST/SAMPLE/STRICT), requiring an exact BLAKE3 digest match.
 * - Manifests are never written for computed includes, time macros, inline-asm file
 *   directives, MSVC #import, unresolved asm includes, or non-regular entries (.gch/ dirs). */
enum {
    CC_MAN_MAGIC              = 0x4D444346U, /* "FCDM" */
    CC_MAN_VERSION            = 3U,
    CC_MAN_CRC_FIELD_OFFSET   = 48U,
    CC_MAN_SAMPLE_KEY_OFFSET  = 56U,
    CC_MAN_HEADER_BYTES       = 88U, /* 56B fixed header + 32B statcache sample_key */
    CC_MAN_DIR_FIXED          = 24U,
    CC_MAN_FILE_FIXED         = 96U, /* 4B plen + 44B stat meta/flags + 16B MAC + 32B digest */
    CC_MAN_MAX_DIRS           = 1024U,
    CC_MAN_MAX_FILES          = 4096U,
    CC_MAN_MAX_BYTES          = 4U * 1024U * 1024U,
    CC_MAN_MAX_DIR_ENTRIES    = 8192U
};

/* CRC32C covers the complete FCDM record with the CRC field zeroed, so magic,
 * version, counts, combined_digest and the sample key are all authenticated
 * against accidental corruption. */
static uint32_t cc_man_crc32(const uint8_t *data, size_t len) {
    static const uint8_t zero_crc[4] = { 0U, 0U, 0U, 0U };
    if (data == NULL || len < (size_t)CC_MAN_CRC_FIELD_OFFSET + 4U) {
        return 0U;
    }
    uint32_t crc = fci_crc32c(data, (size_t)CC_MAN_CRC_FIELD_OFFSET);
    crc = fci_crc32c_update(crc, zero_crc, sizeof(zero_crc));
    return fci_crc32c_update(crc, data + (size_t)CC_MAN_CRC_FIELD_OFFSET + 4U,
                             len - ((size_t)CC_MAN_CRC_FIELD_OFFSET + 4U));
}

static const int64_t CC_MAN_HOT_NS = 2000000000LL; /* 2s coarse-mtime guard */

static bool cc_norm_abs_path(const char *cwd, const char *path, char *out, size_t cap) {
    if (path == NULL || path[0] == '\0' || out == NULL || cap < 2U) {
        return false;
    }
    char tmp[FCI_MAX_PATH];
    if (cc_is_abs_path(path) || cwd == NULL || cwd[0] == '\0') {
        size_t l = strlen(path);
        if (l >= sizeof(tmp)) {
            return false;
        }
        memcpy(tmp, path, l + 1U);
    } else {
        if (fci_path_join(tmp, sizeof(tmp), cwd, path) != FCI_OK) {
            return false;
        }
    }
    size_t tlen = strlen(tmp);
    for (size_t i = 0U; i < tlen; ++i) {
        if (tmp[i] == '\\') {
            tmp[i] = '/';
        }
    }

    /* Extract root prefix ("/", "C:/", or "//server/share/") */
    size_t pos      = 0U;
    size_t root_len = 0U;
    char   root[64];
    if (tlen >= 3U && isalpha((unsigned char)tmp[0]) && tmp[1] == ':' && tmp[2] == '/') {
        root[0]  = tmp[0];
        root[1]  = ':';
        root[2]  = '/';
        root_len = 3U;
        pos      = 3U;
    } else if (tlen >= 2U && tmp[0] == '/' && tmp[1] == '/') {
        /* UNC path: keep //host/share/ as root */
        size_t s1 = 2U;
        while (s1 < tlen && tmp[s1] != '/') {
            ++s1;
        }
        if (s1 == 2U || s1 >= tlen) {
            return false;
        }
        size_t s2 = s1 + 1U;
        while (s2 < tlen && tmp[s2] != '/') {
            ++s2;
        }
        if (s2 == s1 + 1U) {
            return false;
        }
        size_t ulen = (s2 < tlen) ? (s2 + 1U) : s2;
        if (ulen >= sizeof(root)) {
            return false;
        }
        memcpy(root, tmp, ulen);
        if (root[ulen - 1U] != '/') {
            if (ulen + 1U >= sizeof(root)) {
                return false;
            }
            root[ulen++] = '/';
        }
        root_len = ulen;
        pos      = (s2 < tlen) ? (s2 + 1U) : s2;
    } else if (tlen >= 1U && tmp[0] == '/') {
        root[0]  = '/';
        root_len = 1U;
        pos      = 1U;
    } else {
        return false; /* require an absolute path after joining cwd */
    }

    const char *seg_ptr[256];
    size_t      seg_len[256];
    size_t      nseg = 0U;
    while (pos < tlen) {
        while (pos < tlen && tmp[pos] == '/') {
            ++pos;
        }
        if (pos >= tlen) {
            break;
        }
        size_t start = pos;
        while (pos < tlen && tmp[pos] != '/') {
            ++pos;
        }
        size_t slen = pos - start;
        if (slen == 1U && tmp[start] == '.') {
            continue;
        }
        if (slen == 2U && tmp[start] == '.' && tmp[start + 1U] == '.') {
            if (nseg == 0U) {
                return false;
            }
            --nseg;
            continue;
        }
        if (nseg >= 256U) {
            return false;
        }
        seg_ptr[nseg] = tmp + start;
        seg_len[nseg] = slen;
        ++nseg;
    }

    size_t out_len = root_len;
    for (size_t i = 0U; i < nseg; ++i) {
        if (i > 0U) {
            ++out_len;
        }
        out_len += seg_len[i];
    }
    if (out_len >= cap) {
        return false;
    }
    memcpy(out, root, root_len);
    size_t w = root_len;
    for (size_t i = 0U; i < nseg; ++i) {
        if (i > 0U) {
            out[w++] = '/';
        }
        memcpy(out + w, seg_ptr[i], seg_len[i]);
        w += seg_len[i];
    }
    out[w] = '\0';
    if (fci_path_has_parent_ref(out)) {
        return false;
    }
    return w > 0U;
}

static bool cc_norm_parent_dir(const char *cwd, const char *file_path, char *out, size_t cap) {
    char abs[FCI_MAX_PATH];
    if (!cc_norm_abs_path(cwd, file_path, abs, sizeof(abs))) {
        return false;
    }
    char *slash = strrchr(abs, '/');
    if (slash == NULL) {
        return false;
    }
    if (slash == abs) {
        if (cap < 2U) return false;
        out[0] = '/';
        out[1] = '\0';
        return true;
    }
    size_t dlen = (size_t)(slash - abs);
    if (dlen == 2U && isalpha((unsigned char)abs[0]) && abs[1] == ':') {
        dlen = 3U; /* "C:/" */
    }
    if (dlen >= cap) {
        return false;
    }
    memcpy(out, abs, dlen);
    out[dlen] = '\0';
    return true;
}

static bool cc_dir_eq(const char *a, const char *b) {
#if defined(FCI_OS_WINDOWS)
    return cc_ascii_ieq(a, b);
#else
    return strcmp(a, b) == 0;
#endif
}

static bool cc_dir_is_strict_prefix(const char *prefix, const char *path, const char **tail_out) {
    size_t plen = strlen(prefix);
    size_t len  = strlen(path);
    if (plen == 0U || len <= plen) {
        return false;
    }
#if defined(FCI_OS_WINDOWS)
    for (size_t i = 0U; i < plen; ++i) {
        if (tolower((unsigned char)prefix[i]) != tolower((unsigned char)path[i])) {
            return false;
        }
    }
#else
    if (memcmp(prefix, path, plen) != 0) {
        return false;
    }
#endif
    if (prefix[plen - 1U] == '/') {
        *tail_out = path + plen;
        return (*tail_out)[0] != '\0';
    }
    if (path[plen] != '/' || path[plen + 1U] == '\0') {
        return false;
    }
    *tail_out = path + plen + 1U;
    return true;
}

static bool cc_dir_entry_is_build_artifact(const char *name) {
    if (name == NULL || name[0] == '\0') {
        return false;
    }
    if (strstr(name, ".tmp.") != NULL || strstr(name, ".lnk.") != NULL ||
        strncmp(name, ".tmp_", 5U) == 0) {
        return true;
    }
    const char *dot = strrchr(name, '.');
    if (dot == NULL) {
        return false;
    }
    return cc_ascii_ieq(dot, ".o")       || cc_ascii_ieq(dot, ".obj")    ||
           cc_ascii_ieq(dot, ".lo")      || cc_ascii_ieq(dot, ".la")     ||
           cc_ascii_ieq(dot, ".a")       || cc_ascii_ieq(dot, ".lib")    ||
           cc_ascii_ieq(dot, ".so")      || cc_ascii_ieq(dot, ".dll")    ||
           cc_ascii_ieq(dot, ".dylib")   || cc_ascii_ieq(dot, ".exe")    ||
           cc_ascii_ieq(dot, ".exp")     || cc_ascii_ieq(dot, ".d")      ||
           cc_ascii_ieq(dot, ".Tpo")     || cc_ascii_ieq(dot, ".Po")     ||
           cc_ascii_ieq(dot, ".mj")      || cc_ascii_ieq(dot, ".pdb")    ||
           cc_ascii_ieq(dot, ".idb")     || cc_ascii_ieq(dot, ".ilk")    ||
           cc_ascii_ieq(dot, ".su")      || cc_ascii_ieq(dot, ".gcno")   ||
           cc_ascii_ieq(dot, ".gcda")    || cc_ascii_ieq(dot, ".tlog")   ||
           cc_ascii_ieq(dot, ".cmd")     || cc_ascii_ieq(dot, ".order")  ||
           cc_ascii_ieq(dot, ".mod")     || cc_ascii_ieq(dot, ".symvers")||
           cc_ascii_ieq(dot, ".tmp");
}

/* binutils (ar, ranlib, objcopy, strip) writes a new archive or object as a
 * mkstemp file named "st" + 6 random characters next to the target, then
 * renames it. With a library built into an include directory (CMake puts
 * libfoo.a next to a generated config.h), a compile that lists the directory
 * at that moment would see a new name and drop its manifest. The caller also
 * checks for the mode mkstemp gives (0600) where the platform has one. */
static bool cc_dir_entry_is_binutils_temp(const char *name) {
    if (name == NULL || strlen(name) != 8U || name[0] != 's' || name[1] != 't') {
        return false;
    }
    for (size_t i = 2U; i < 8U; ++i) {
        const char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
            return false;
        }
    }
    return true;
}

#if defined(FCI_OS_WINDOWS) || defined(DT_DIR)
static bool cc_dir_entry_is_watched_dir(const char *name) {
    size_t len = strlen(name);
    return (len > 10U && cc_ascii_ieq(name + len - 10U, ".framework")) ||
           (len > 4U  && cc_ascii_ieq(name + len - 4U,  ".gch"));
}
#endif

static bool cc_dir_entry_matches_skip_out(const char *name,
                                          const char *const *skip_outs,
                                          size_t skip_out_count) {
    if (skip_outs == NULL || skip_out_count == 0U) {
        return false;
    }
    for (size_t i = 0U; i < skip_out_count; ++i) {
        const char *p = skip_outs[i];
        if (p == NULL || p[0] == '\0') {
            continue;
        }
        const char *bn = strrchr(p, '/');
        const char *bs = strrchr(p, '\\');
        const char *base = (bn != NULL && (bs == NULL || bn > bs)) ? (bn + 1)
                         : ((bs != NULL) ? (bs + 1) : p);
#if defined(FCI_OS_WINDOWS)
        if (cc_ascii_ieq(name, base)) return true;
#else
        if (strcmp(name, base) == 0) return true;
#endif
    }
    return false;
}

static bool cc_dir_name_hash(const char *dir,
                             const char *const *skip_outs,
                             size_t skip_out_count,
                             uint64_t *hash_out) {
    if (dir == NULL || dir[0] == '\0' || hash_out == NULL) {
        return false;
    }
    uint64_t acc   = 0x9E3779B97F4A7C15ULL;
    uint64_t count = 0U;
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
        char *name = fci_win_wide_to_utf8(fd.cFileName);
        if (name == NULL) {
            FindClose(h);
            return false;
        }
        bool skip = strcmp(name, ".") == 0 || strcmp(name, "..") == 0 ||
                    cc_dir_entry_is_build_artifact(name) ||
                    cc_dir_entry_matches_skip_out(name, skip_outs, skip_out_count) ||
                    ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0U &&
                     cc_dir_entry_is_binutils_temp(name)) ||
                    ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0U &&
                     (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0U &&
                     !cc_dir_entry_is_watched_dir(name));
        if (skip) {
            free(name);
            continue;
        }
        count++;
        if (count > (uint64_t)CC_MAN_MAX_DIR_ENTRIES) {
            free(name);
            FindClose(h);
            return false;
        }
        acc ^= fci_mix64(name, strlen(name), 0xA0761D6478BD642FULL);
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
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0 ||
            cc_dir_entry_is_build_artifact(de->d_name) ||
            cc_dir_entry_matches_skip_out(de->d_name, skip_outs, skip_out_count)) {
            continue;
        }
#if defined(DT_DIR)
        if (de->d_type == DT_DIR && !cc_dir_entry_is_watched_dir(de->d_name)) {
            continue;
        }
#endif
        /* Skip extensionless POSIX executable binaries (e.g. linked test/app
         * binaries like curl, zstd, vmlinux) and DT_UNKNOWN subdirs while
         * preserving extensionless headers (mode 0644, e.g. C++ <vector>) and
         * symlinks. Only runs when a directory's mtime actually changed or
         * during cold manifest save, and only for entries with no '.'. */
        if (strchr(de->d_name, '.') == NULL) {
            char ep[FCI_MAX_PATH];
            int  en = snprintf(ep, sizeof(ep), "%s/%s", dir, de->d_name);
            if (en > 0 && (size_t)en < sizeof(ep)) {
                struct stat est;
                if (lstat(ep, &est) == 0) {
                    if (S_ISDIR(est.st_mode)) {
                        continue;
                    }
                    if (S_ISREG(est.st_mode) &&
                        (est.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)) != 0) {
                        continue;
                    }
                    if (S_ISREG(est.st_mode) && (est.st_mode & 0777) == 0600 &&
                        cc_dir_entry_is_binutils_temp(de->d_name)) {
                        continue;
                    }
                }
            }
        }
        count++;
        if (count > (uint64_t)CC_MAN_MAX_DIR_ENTRIES) {
            (void)closedir(dp);
            return false;
        }
        acc ^= fci_mix64(de->d_name, strlen(de->d_name), 0xA0761D6478BD642FULL);
    }
    (void)closedir(dp);
#endif
    *hash_out = acc ^ (count * 0xBF58476D1CE4E5B9ULL);
    return true;
}

static bool cc_dep_manifest_path(const char *cdir, const fci_digest_t *key,
                                 char *out, size_t cap) {
    if (cdir == NULL || cdir[0] == '\0' || key == NULL || out == NULL) {
        return false;
    }
    char hex[65];
    fci_digest_to_hex(key, hex);
    int n = snprintf(out, cap, "%s/manifests/%.2s/%s.man", cdir, hex, hex);
    return (n > 0 && (size_t)n < cap && !fci_path_has_parent_ref(out));
}

/* Per-file safety scan bits persisted in statcache.bin upper flag bits
 * (FCI_SC_USER_FLAG_MASK). Cleared automatically whenever a file changes. */
#define CC_SAFE_TIME       (1U << 17)
#define CC_SAFE_ASMINC     (1U << 18)
#define CC_SAFE_IMPORT     (1U << 19)
#define CC_SAFE_EXISTPROBE (1U << 20) /* __has_include / __has_embed */
/* Bits 16 and 21 marked records scanned by older detection (before
 * CC_SAFE_EXISTPROBE, and before it covered aliases such as
 * __glibc_has_include); those are rescanned once instead of trusted. */
#define CC_SAFE_SCANNED    (1U << 22)
/* WSL's realtime clock can lag the Windows host by seconds after a VM
 * suspend, while /mnt timestamps keep the host time. */
#define CC_MAX_CLOCK_SKEW_NS (60LL * 1000000000LL)

static bool cc_str_list_push_unique(fci_str_list_t *list, const char *s) {
    if (list == NULL || s == NULL || s[0] == '\0') {
        return true;
    }
    for (size_t i = 0U; i < list->count; ++i) {
        if (cc_dir_eq(list->paths[i], s)) {
            return true;
        }
    }
    return fci_str_list_push(list, s) == FCI_OK;
}

/* Scan a local search directory for GCC implicit precompiled headers (*.gch).
 * GCC omits both the header and its .gch from -MD/-MMD depfiles when a .gch
 * replaces a leaf header, so we track regular .gch files in deps and bail on
 * multi-variant .gch directories. */
static bool cc_collect_dir_gch_files(const char *dir,
                                     fci_str_list_t *deps,
                                     const char **bail_reason_out) {
    if (dir == NULL || dir[0] == '\0' || deps == NULL) {
        return true;
    }
    bool ok = true;
#if defined(FCI_OS_WINDOWS)
    fci_win_wstr_t wpat;
    if (!cc_win_find_pattern(dir, L"\\*.gch", &wpat)) {
        return true;
    }
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wpat.ptr, &fd);
    fci_win_wstr_free(&wpat);
    if (h == INVALID_HANDLE_VALUE) {
        return true;
    }
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
            continue;
        }
        char *name = fci_win_wide_to_utf8(fd.cFileName);
        if (name == NULL) {
            ok = false;
            break;
        }
        char full[FCI_MAX_PATH];
        if (fci_path_join(full, sizeof(full), dir, name) != FCI_OK) {
            free(name);
            continue;
        }
        char norm[FCI_MAX_PATH];
        if (!cc_norm_abs_path(NULL, full, norm, sizeof(norm))) {
            free(name);
            continue;
        }
        free(name);
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0U) {
            if (bail_reason_out != NULL) {
                *bail_reason_out = "implicit .gch directory";
            }
            break;
        } else if (!cc_str_list_push_unique(deps, norm)) {
            ok = false;
            break;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    DIR *dp = opendir(dir);
    if (dp == NULL) {
        return true;
    }
    struct dirent *de;
    while ((de = readdir(dp)) != NULL && ok &&
           (bail_reason_out == NULL || *bail_reason_out == NULL)) {
        size_t nlen = strlen(de->d_name);
        if (nlen <= 4U || !cc_ascii_ieq(de->d_name + nlen - 4U, ".gch")) {
            continue;
        }
        char full[FCI_MAX_PATH];
        if (fci_path_join(full, sizeof(full), dir, de->d_name) != FCI_OK) {
            continue;
        }
        char norm[FCI_MAX_PATH];
        if (!cc_norm_abs_path(NULL, full, norm, sizeof(norm))) {
            continue;
        }
        fci_stat_t gst;
        memset(&gst, 0, sizeof(gst));
        if (fci_stat(norm, &gst) == FCI_OK && gst.exists) {
            if (gst.is_dir) {
                if (bail_reason_out != NULL) {
                    *bail_reason_out = "implicit .gch directory";
                }
            } else if (!cc_str_list_push_unique(deps, norm)) {
                ok = false;
            }
        }
    }
    (void)closedir(dp);
#endif
    return ok;
}

static bool cc_make_tmp_dep_path(const char *cdir, char *out, size_t cap) {
    char tdir[FCI_MAX_PATH];
    if (fci_path_join(tdir, sizeof(tdir), cdir, "tmp") != FCI_OK) {
        return false;
    }
    (void)fci_mkdir_p(tdir, NULL);
#if defined(FCI_OS_WINDOWS)
    static volatile LONG64 s_seq = 0;
    unsigned long          pid   = (unsigned long)GetCurrentProcessId();
    uint64_t               seq   = (uint64_t)InterlockedIncrement64(&s_seq);
#else
    static uint64_t s_seq = 0U;
    unsigned long   pid   = (unsigned long)getpid();
    uint64_t        seq   = __atomic_add_fetch(&s_seq, 1U, __ATOMIC_RELAXED);
#endif
    int n = snprintf(out, cap, "%s/dep_%lu_%llu_%llu.d", tdir, pid,
                     (unsigned long long)fci_now_ns(), (unsigned long long)seq);
    return (n > 0 && (size_t)n < cap && !fci_path_has_parent_ref(out));
}

/* Parse a GNU Make dependency file emitted by GCC/Clang (-MD/-MMD/-M).
 * Handles Windows drive colons (C:\ / C:/), line continuations, escaped spaces,
 * `#`, `:`, `$$`, and `-MP` phony targets with empty prerequisites. */
static bool cc_parse_make_depfile(const uint8_t *data, size_t len,
                                  const char *cwd, fci_str_list_t *out) {
    if (data == NULL || out == NULL) {
        return false;
    }
    size_t i = 0U;
    bool   in_deps = false;
    char   tok[FCI_MAX_PATH];
    char   norm[FCI_MAX_PATH];

    while (i < len) {
        if (!in_deps) {
            /* Skip leading whitespace and blank/comment lines before target */
            while (i < len && (data[i] == ' ' || data[i] == '\t' ||
                               data[i] == '\r' || data[i] == '\n')) {
                ++i;
            }
            if (i >= len) {
                break;
            }
            if (data[i] == '#') {
                while (i < len && data[i] != '\n') {
                    ++i;
                }
                continue;
            }
            /* Scan targets until an unescaped non-drive-letter ':' */
            size_t tok_start = i;
            bool   found_colon = false;
            while (i < len) {
                uint8_t c = data[i];
                if (c == '\\') {
                    if (i + 1U < len && data[i + 1U] == '\n') {
                        i += 2U;
                        tok_start = i;
                        continue;
                    }
                    if (i + 2U < len && data[i + 1U] == '\r' && data[i + 2U] == '\n') {
                        i += 3U;
                        tok_start = i;
                        continue;
                    }
                    if (i + 1U < len && (data[i + 1U] == ':' || data[i + 1U] == ' ' ||
                                         data[i + 1U] == '#')) {
                        i += 2U;
                        continue;
                    }
                    ++i;
                    continue;
                }
                if (c == ' ' || c == '\t') {
                    ++i;
                    tok_start = i;
                    continue;
                }
                if (c == '\r' || c == '\n') {
                    ++i;
                    break;
                }
                if (c == ':') {
                    bool win_drive = (i == tok_start + 1U &&
                                      isalpha((unsigned char)data[tok_start]) &&
                                      i + 1U < len &&
                                      (data[i + 1U] == '\\' || data[i + 1U] == '/'));
                    if (!win_drive) {
                        ++i;
                        found_colon = true;
                        break;
                    }
                }
                ++i;
            }
            if (found_colon) {
                in_deps = true;
            }
            continue;
        }

        /* Inside prerequisites list for the current rule */
        while (i < len && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r')) {
            ++i;
        }
        if (i >= len) {
            break;
        }
        if (data[i] == '\n') {
            ++i;
            in_deps = false;
            continue;
        }
        if (data[i] == '\\') {
            if (i + 1U < len && data[i + 1U] == '\n') {
                i += 2U;
                continue;
            }
            if (i + 2U < len && data[i + 1U] == '\r' && data[i + 2U] == '\n') {
                i += 3U;
                continue;
            }
        }

        /* Read one prerequisite path token */
        size_t tlen = 0U;
        while (i < len) {
            uint8_t c = data[i];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                break;
            }
            if (c == '\\') {
                if (i + 1U < len && (data[i + 1U] == '\n' ||
                                     (data[i + 1U] == '\r' && i + 2U < len &&
                                      data[i + 2U] == '\n'))) {
                    break;
                }
                size_t bs = 0U;
                while (i + bs < len && data[i + bs] == '\\') {
                    ++bs;
                }
                if (i + bs < len && (data[i + bs] == ' ' || data[i + bs] == '#' ||
                                     data[i + bs] == ':')) {
                    size_t lit = bs / 2U;
                    for (size_t b = 0U; b < lit; ++b) {
                        if (tlen + 1U >= sizeof(tok)) return false;
                        tok[tlen++] = '\\';
                    }
                    if ((bs & 1U) != 0U) {
                        if (tlen + 1U >= sizeof(tok)) return false;
                        tok[tlen++] = (char)data[i + bs];
                        i += bs + 1U;
                    } else {
                        i += bs;
                    }
                    continue;
                }
                for (size_t b = 0U; b < bs; ++b) {
                    if (tlen + 1U >= sizeof(tok)) return false;
                    tok[tlen++] = '\\';
                }
                i += bs;
                continue;
            }
            if (c == '$' && i + 1U < len && data[i + 1U] == '$') {
                if (tlen + 1U >= sizeof(tok)) return false;
                tok[tlen++] = '$';
                i += 2U;
                continue;
            }
            if (tlen + 1U >= sizeof(tok)) {
                return false;
            }
            tok[tlen++] = (char)c;
            ++i;
        }
        tok[tlen] = '\0';
        if (tlen > 0U) {
            if (!cc_norm_abs_path(cwd, tok, norm, sizeof(norm))) {
                return false;
            }
            if (!cc_str_list_push_unique(out, norm)) {
                return false;
            }
        }
    }
    return true;
}

/* Locate the include path in one /showIncludes line. The prefix is localized by
 * cl.exe (VSLANG) and configurable like ccache's msvc_dep_prefix, so after the
 * configured prefix fall back to the first absolute path token or, for relative
 * paths, the last "<text>: <existing file>" tail. */
static bool cc_msvc_show_include_path(const char *line, size_t len, const char *cwd,
                                      const char *prefix, size_t *path_start,
                                      size_t *path_len) {
    size_t p = 0U;
    while (p < len && (line[p] == ' ' || line[p] == '\t')) {
        ++p;
    }
    size_t plen = (prefix != NULL) ? strlen(prefix) : 0U;
    if (plen > 0U && len - p >= plen) {
#if defined(FCI_OS_WINDOWS)
        bool eq = true;
        for (size_t i = 0U; i < plen; ++i) {
            if (tolower((unsigned char)line[p + i]) !=
                tolower((unsigned char)prefix[i])) {
                eq = false;
                break;
            }
        }
#else
        bool eq = memcmp(line + p, prefix, plen) == 0;
#endif
        if (eq) {
            size_t q = p + plen;
            while (q < len && (line[q] == ' ' || line[q] == '\t')) {
                ++q;
            }
            if (q < len) {
                size_t e = len;
                while (e > q && (line[e - 1U] == '\r' || line[e - 1U] == '\n' ||
                                 line[e - 1U] == ' ' || line[e - 1U] == '\t')) {
                    --e;
                }
                if (e > q) {
                    *path_start = q;
                    *path_len   = e - q;
                    return true;
                }
            }
        }
    }

    for (size_t i = p; i < len; ++i) {
        bool boundary  = (i == 0U || line[i - 1U] == ' ' || line[i - 1U] == '\t' ||
                          line[i - 1U] == ':');
        bool abs_drive = (boundary && i + 2U < len &&
                          isalpha((unsigned char)line[i]) &&
                          line[i + 1U] == ':' &&
                          (line[i + 2U] == '\\' || line[i + 2U] == '/'));
        bool abs_posix = (boundary && line[i] == '/' && i + 1U < len &&
                          line[i + 1U] != '/');
        if (abs_drive || abs_posix) {
            size_t e = len;
            while (e > i && (line[e - 1U] == '\r' || line[e - 1U] == '\n' ||
                             line[e - 1U] == ' ' || line[e - 1U] == '\t')) {
                --e;
            }
            *path_start = i;
            *path_len   = e - i;
            return *path_len > 0U;
        }
    }

    char pbuf[FCI_MAX_PATH];
    char norm[FCI_MAX_PATH];
    /* Localized text may put words between the ':' and a relative path, e.g.
     * "Nota: file incluso  inc2\sub/v.h". Try each whitespace-delimited suffix
     * on a line that contains a ':' and accept the first one naming a file. */
    if (memchr(line, ':', len) != NULL) {
        for (size_t i = p; i < len; ++i) {
            bool boundary = (i == 0U || line[i - 1U] == ' ' || line[i - 1U] == '\t');
            if (!boundary) {
                continue;
            }
            size_t e = len;
            while (e > i && (line[e - 1U] == '\r' || line[e - 1U] == '\n' ||
                             line[e - 1U] == ' ' || line[e - 1U] == '\t')) {
                --e;
            }
            size_t n = e - i;
            if (n == 0U || n >= sizeof(pbuf)) {
                continue;
            }
            memcpy(pbuf, line + i, n);
            pbuf[n] = '\0';
            if (cc_norm_abs_path(cwd, pbuf, norm, sizeof(norm)) &&
                fci_is_regular_file(norm)) {
                *path_start = i;
                *path_len   = n;
                return true;
            }
        }
    }
    return false;
}

/* Parse MSVC cl.exe `/showIncludes` stdout stream. When `strip_lines` is true
 * (FastCi injected `/showIncludes` itself), every include line is stripped from
 * `*filtered_out` so user-visible stdout stays identical. */
static bool cc_parse_msvc_show_includes(const char *stdout_buf, size_t stdout_len,
                                        const char *cwd, bool strip_lines,
                                        fci_str_list_t *deps_out,
                                        char **filtered_out, size_t *filtered_len_out) {
    const char *prefix = fci_getenv("FASTCI_MSVC_DEP_PREFIX");
    if (prefix == NULL || prefix[0] == '\0') {
        prefix = "Note: including file:";
    }
    if (filtered_out != NULL) *filtered_out = NULL;
    if (filtered_len_out != NULL) *filtered_len_out = 0U;
    if (deps_out == NULL) {
        return false;
    }
    char  *fbuf = NULL;
    size_t flen = 0U;
    if (strip_lines && stdout_buf != NULL && stdout_len > 0U) {
        fbuf = (char *)malloc(stdout_len + 1U);
        if (fbuf == NULL) {
            return false;
        }
    }

    size_t pos = 0U;
    char   pbuf[FCI_MAX_PATH];
    char   norm[FCI_MAX_PATH];
    while (stdout_buf != NULL && pos < stdout_len) {
        size_t lstart = pos;
        while (pos < stdout_len && stdout_buf[pos] != '\n') {
            ++pos;
        }
        size_t lend = (pos < stdout_len) ? (pos + 1U) : pos;
        pos         = lend;

        size_t line_n     = lend - lstart;
        size_t path_start = 0U;
        size_t path_len   = 0U;
        bool   is_inc     = cc_msvc_show_include_path(stdout_buf + lstart, line_n,
                                                      cwd, prefix,
                                                      &path_start, &path_len);
        if (is_inc && path_len < sizeof(pbuf)) {
            memcpy(pbuf, stdout_buf + lstart + path_start, path_len);
            pbuf[path_len] = '\0';
            if (!cc_norm_abs_path(cwd, pbuf, norm, sizeof(norm)) ||
                !cc_str_list_push_unique(deps_out, norm)) {
                free(fbuf);
                return false;
            }
        }
        if (strip_lines && is_inc) {
            continue;
        }
        if (strip_lines && fbuf != NULL) {
            memcpy(fbuf + flen, stdout_buf + lstart, line_n);
            flen += line_n;
        }
    }

    if (strip_lines && fbuf != NULL) {
        fbuf[flen] = '\0';
    }
    if (filtered_out != NULL) *filtered_out = fbuf;
    else free(fbuf);
    if (filtered_len_out != NULL) *filtered_len_out = flen;
    return true;
}

typedef struct {
    const char *abs_path;
} cc_dep_sort_item_t;

static int cc_cmp_dep_sort_item(const void *a, const void *b) {
    const cc_dep_sort_item_t *da = (const cc_dep_sort_item_t *)a;
    const cc_dep_sort_item_t *db = (const cc_dep_sort_item_t *)b;
    return strcmp(da->abs_path, db->abs_path);
}

/* GCC silently consumes <header>.gch for any dependency (or the main source)
 * without naming it in -MD output. If it is missing from the key, swapping the
 * PCH while keeping the header bytes returns a stale object (ccache 3.4.2,
 * 4.2 and 4.14.3). Add file and directory forms explicitly. */
static bool cc_add_implicit_pch_files(fci_str_list_t *deps, const char *cwd) {
    if (deps == NULL) {
        return false;
    }
    const size_t base_count = deps->count;
    for (size_t i = 0U; i < base_count; ++i) {
        const char *dep = deps->paths[i];
        if (dep == NULL || dep[0] == '\0') {
            continue;
        }
        char cand[FCI_MAX_PATH];
        int  n = snprintf(cand, sizeof(cand), "%s.gch", dep);
        if (n <= 0 || (size_t)n >= sizeof(cand)) {
            return false;
        }
        fci_stat_t st;
        memset(&st, 0, sizeof(st));
        if (fci_stat(cand, &st) != FCI_OK || !st.exists) {
            continue;
        }
        if (!st.is_dir) {
            if (!cc_str_list_push_unique(deps, cand)) {
                return false;
            }
            continue;
        }
        fci_str_list_t files;
        memset(&files, 0, sizeof(files));
        fci_err_t err;
        fci_err_clear(&err);
        if (fci_walk_files_strict(cand, false, false, &files, &err) != FCI_OK) {
            fci_str_list_free(&files);
            return false;
        }
        bool ok = true;
        for (size_t k = 0U; k < files.count && ok; ++k) {
            char full[FCI_MAX_PATH];
            if (fci_path_join(full, sizeof(full), cand, files.paths[k]) != FCI_OK ||
                fci_path_has_parent_ref(full) ||
                !cc_str_list_push_unique(deps, full)) {
                ok = false;
            }
        }
        fci_str_list_free(&files);
        if (!ok) {
            return false;
        }
        (void)cwd;
        if (deps->count > 8192U) {
            return false;
        }
    }
    return true;
}

/* Hash every compiler-reported dependency file in exact `fastci-deps-v2` wire
 * order (matching fci_dep_scan_ex bit-for-bit) and verify per-file safety bits
 * (__DATE__/__TIME__, inline-asm file reads, MSVC #import) cached in statcache. */
static bool cc_dep_is_precompiled(const char *path) {
    if (path == NULL) {
        return false;
    }
    size_t len = strlen(path);
    if (len >= 4U && cc_ascii_ieq(path + len - 4U, ".gch")) {
        return true;
    }
    if (len >= 4U && cc_ascii_ieq(path + len - 4U, ".pch")) {
        return true;
    }
    return strstr(path, ".gch/") != NULL;
}

/* Include search directories of one compile, for the existence fingerprint. */
typedef struct {
    const char *const *iquote;
    size_t             iquote_count;
    const char *const *scan;
    size_t             scan_count;
} cc_search_dirs_t;

static bool cc_is_ident_char(uint8_t c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c >= 0x80U;
}

static bool cc_mem_contains(const uint8_t *p, size_t n, const char *needle) {
    const size_t nl = strlen(needle);
    for (size_t i = 0U; i + nl <= n; ++i) {
        if (p[i] == (uint8_t)needle[0] && memcmp(p + i, needle, nl) == 0) return true;
    }
    return false;
}

/* An identifier that probes for a file: the builtins themselves, or a name that
 * contains them, such as glibc's `__glibc_has_include` alias. */
static bool cc_ident_is_existence_probe(const uint8_t *w, size_t wl) {
    return cc_mem_contains(w, wl, "has_include") || cc_mem_contains(w, wl, "has_embed");
}

static bool cc_buffer_has_existence_probe(const uint8_t *buf, size_t len) {
    return cc_mem_contains(buf, len, "has_include") || cc_mem_contains(buf, len, "has_embed");
}

static bool cc_word_eq(const uint8_t *w, size_t wl, const char *s) {
    const size_t sl = strlen(s);
    return wl == sl && memcmp(w, s, sl) == 0;
}

/* Collects the operands of file-existence probes (__has_include,
 * __has_include_next, __has_embed, and macros whose names contain them, such as
 * glibc's __glibc_has_include) as "q:<name>" or "a:<name>". Comments and string
 * literals are skipped. Returns false for a use it cannot read: a macro
 * operand, a wrapper or alias whose name does not say it probes (its uses
 * would go unseen), a wrapper that does not pass its own parameter straight
 * through, or an operand followed by more tokens. A bare use as the operand of
 * `defined`, `#ifdef`, `#ifndef`, `#elifdef`, `#elifndef` or `#undef` probes
 * nothing. */
static bool cc_collect_existence_probes(const uint8_t *buf, size_t len, fci_str_list_t *names) {
    enum { DIR_NONE, DIR_DEFINE, DIR_NAMEONLY, DIR_OTHER } dir = DIR_NONE;
    bool          line_start   = true;
    const uint8_t *def_name    = NULL;
    size_t        def_name_len = 0U;
    bool          def_fn       = false;
    const uint8_t *def_params  = NULL; /* "(a, b)" span of a function-like define */
    size_t        def_params_len = 0U;
    size_t i = 0U;
    while (i < len) {
        const uint8_t c = buf[i];
        if (c == '\n') {
            size_t b = i;
            if (b > 0U && buf[b - 1U] == '\r') --b;
            if (!(b > 0U && buf[b - 1U] == '\\')) {
                dir = DIR_NONE;
                def_name = NULL;
                def_name_len = 0U;
                def_fn = false;
                def_params = NULL;
                def_params_len = 0U;
                line_start = true;
            }
            ++i;
            continue;
        }
        if (c == '/' && i + 1U < len && buf[i + 1U] == '/') {
            while (i < len && buf[i] != '\n') ++i;
            continue;
        }
        if (c == '/' && i + 1U < len && buf[i + 1U] == '*') {
            i += 2U;
            while (i + 1U < len && !(buf[i] == '*' && buf[i + 1U] == '/')) ++i;
            i = (i + 2U <= len) ? i + 2U : len;
            continue;
        }
        if (line_start) {
            if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
                ++i;
                continue;
            }
            line_start = false;
            if (c == '#') {
                size_t j = i + 1U;
                while (j < len && (buf[j] == ' ' || buf[j] == '\t')) ++j;
                size_t ws = j;
                while (j < len && cc_is_ident_char(buf[j])) ++j;
                const uint8_t *w  = buf + ws;
                const size_t   wl = j - ws;
                if (cc_word_eq(w, wl, "define")) {
                    while (j < len && (buf[j] == ' ' || buf[j] == '\t')) ++j;
                    size_t ns = j;
                    while (j < len && cc_is_ident_char(buf[j])) ++j;
                    def_name     = buf + ns;
                    def_name_len = j - ns;
                    dir          = DIR_DEFINE;
                    if (j < len && buf[j] == '(') {
                        def_fn = true;
                        size_t ps = j;
                        while (j < len && buf[j] != ')' && buf[j] != '\n') ++j;
                        if (j >= len || buf[j] != ')') return false;
                        ++j;
                        def_params     = buf + ps;
                        def_params_len = j - ps;
                    }
                } else if (cc_word_eq(w, wl, "ifdef") || cc_word_eq(w, wl, "ifndef") ||
                           cc_word_eq(w, wl, "elifdef") || cc_word_eq(w, wl, "elifndef") ||
                           cc_word_eq(w, wl, "undef")) {
                    dir = DIR_NAMEONLY;
                } else {
                    dir = DIR_OTHER;
                }
                i = j;
                continue;
            }
        }
        if (c == '"' || c == '\'') {
            const size_t ls = i;
            ++i;
            while (i < len && buf[i] != c && buf[i] != '\n') {
                if (buf[i] == '\\' && i + 1U < len) ++i;
                ++i;
            }
            if (i < len && buf[i] == c) ++i;
            /* A probe inside what looks like a literal (a digit separator or an
             * apostrophe in a header name can open one) is not skipped blindly. */
            if (cc_buffer_has_existence_probe(buf + ls, i - ls)) return false;
            continue;
        }
        if (!cc_is_ident_char(c)) {
            ++i;
            continue;
        }
        const size_t s0 = i;
        while (i < len && cc_is_ident_char(buf[i])) ++i;
        if (c >= '0' && c <= '9') continue; /* pp-number */
        const uint8_t *w  = buf + s0;
        const size_t   wl = i - s0;
        if (!cc_ident_is_existence_probe(w, wl)) continue;
        if (dir == DIR_NAMEONLY) continue;

        size_t k = i;
        while (k < len && (buf[k] == ' ' || buf[k] == '\t')) ++k;
        const bool call = (k < len && buf[k] == '(');

        if (dir == DIR_DEFINE) {
            /* In a #define body. The macro is itself a probe whose uses must be
             * readable, so its name has to say so. */
            if (def_name == NULL || !cc_ident_is_existence_probe(def_name, def_name_len)) {
                return false;
            }
            if (!call) {
                if (def_fn) return false; /* function-like macro hiding the operand */
                continue;                 /* object-like alias: its uses are read */
            }
            /* Wrapper: the operand must be one of its own parameters. */
            size_t a = k + 1U;
            while (a < len && (buf[a] == ' ' || buf[a] == '\t')) ++a;
            size_t pe = a;
            while (pe < len && cc_is_ident_char(buf[pe])) ++pe;
            size_t z = pe;
            while (z < len && (buf[z] == ' ' || buf[z] == '\t')) ++z;
            if (pe == a || z >= len || buf[z] != ')' || def_params == NULL) return false;
            bool is_param = false;
            for (size_t q = 0U; q + (pe - a) <= def_params_len; ++q) {
                if (memcmp(def_params + q, buf + a, pe - a) == 0 &&
                    (q == 0U || !cc_is_ident_char(def_params[q - 1U])) &&
                    (q + (pe - a) >= def_params_len ||
                     !cc_is_ident_char(def_params[q + (pe - a)]))) {
                    is_param = true;
                    break;
                }
            }
            if (!is_param) return false;
            i = z + 1U;
            continue;
        }

        if (call) {
            size_t a = k + 1U;
            while (a < len && (buf[a] == ' ' || buf[a] == '\t')) ++a;
            if (a >= len || (buf[a] != '"' && buf[a] != '<')) return false;
            const uint8_t close = (buf[a] == '"') ? (uint8_t)'"' : (uint8_t)'>';
            const char    kind  = (buf[a] == '"') ? 'q' : 'a';
            size_t m = a + 1U;
            while (m < len && buf[m] != close && buf[m] != '\n' && buf[m] != '\r') ++m;
            if (m >= len || buf[m] != close) return false;
            const size_t nlen = m - (a + 1U);
            if (nlen == 0U || nlen + 3U > FCI_MAX_PATH ||
                memchr(buf + a + 1U, '\0', nlen) != NULL) {
                return false;
            }
            size_t z = m + 1U;
            while (z < len && (buf[z] == ' ' || buf[z] == '\t')) ++z;
            /* __has_embed takes parameters after the resource name. */
            const bool embed = cc_mem_contains(w, wl, "has_embed");
            if (!embed && (z >= len || buf[z] != ')')) return false;
            char item[FCI_MAX_PATH];
            item[0] = kind;
            item[1] = ':';
            memcpy(item + 2, buf + a + 1U, nlen);
            item[nlen + 2U] = '\0';
            if (!cc_str_list_push_unique(names, item)) return false;
            i = m + 1U;
            continue;
        }

        /* Not a call: only `defined NAME` / `defined(NAME)` reads nothing. */
        size_t b = s0;
        while (b > 0U && (buf[b - 1U] == ' ' || buf[b - 1U] == '\t')) --b;
        if (b > 0U && buf[b - 1U] == '(') {
            --b;
            while (b > 0U && (buf[b - 1U] == ' ' || buf[b - 1U] == '\t')) --b;
        }
        size_t a = b;
        while (a > 0U && cc_is_ident_char(buf[a - 1U])) --a;
        if (!cc_word_eq(buf + a, b - a, "defined")) return false;
    }
    return true;
}

/* The compiler's dependency list names only the files it found, so a key built
 * from it cannot see a file that was looked for and not found: creating it
 * later changes the object, not the key. For every name a dependency probes
 * with __has_include/__has_include_next/__has_embed, hash whether it exists in
 * each directory the compile can search (the directories of the dependencies,
 * which hold every includer, then the quote, -I, system and implicit
 * directories). Only existence bits are hashed: the names and the directory
 * order come from inputs that are already in the key. *complete_out is false
 * when an operand could not be read; such a key still matches between the
 * compile and the probe paths, but it does not cover creation, so the caller
 * must not serve a hit from a dependency list that may be missing a probe. */
static void cc_hash_existence_probes(fci_blake3_t *hasher,
                                     const fci_str_list_t *probe_files,
                                     const fci_str_list_t *deps,
                                     const char *cwd,
                                     const cc_search_dirs_t *sd,
                                     bool *complete_out) {
    bool           complete = (sd != NULL);
    fci_str_list_t names;
    fci_str_list_t dirs;
    memset(&names, 0, sizeof(names));
    memset(&dirs, 0, sizeof(dirs));
    for (size_t i = 0U; i < probe_files->count && complete; ++i) {
        uint8_t   *buf = NULL;
        size_t     len = 0U;
        fci_stat_t meta;
        memset(&meta, 0, sizeof(meta));
        if (fci_read_file_meta(probe_files->paths[i], 64U * 1024U * 1024U,
                               &buf, &len, &meta, NULL) != FCI_OK) {
            complete = false;
            break;
        }
        complete = cc_collect_existence_probes(buf, len, &names);
        free(buf);
    }
    char nbuf[FCI_MAX_PATH];
    for (size_t i = 0U; i < deps->count && complete; ++i) {
        if (cc_norm_parent_dir(cwd, deps->paths[i], nbuf, sizeof(nbuf))) {
            complete = cc_str_list_push_unique(&dirs, nbuf);
        }
    }
    for (size_t i = 0U; sd != NULL && i < sd->iquote_count && complete; ++i) {
        if (cc_norm_abs_path(cwd, sd->iquote[i], nbuf, sizeof(nbuf))) {
            complete = cc_str_list_push_unique(&dirs, nbuf);
        }
    }
    for (size_t i = 0U; sd != NULL && i < sd->scan_count && complete; ++i) {
        if (cc_norm_abs_path(cwd, sd->scan[i], nbuf, sizeof(nbuf))) {
            complete = cc_str_list_push_unique(&dirs, nbuf);
        }
    }

    static const char k_tag[] = "fastci-exist-v1\0";
    fci_blake3_update(hasher, k_tag, sizeof(k_tag));
    const uint8_t cflag = complete ? 1U : 0U;
    fci_blake3_update(hasher, &cflag, 1U);
    if (complete) {
        uint8_t le[8];
        fci_store_le64(le, (uint64_t)names.count);
        fci_blake3_update(hasher, le, 8U);
        for (size_t n = 0U; n < names.count; ++n) {
            const char  *item = names.paths[n];
            const size_t il   = strlen(item);
            fci_store_le64(le, (uint64_t)il);
            fci_blake3_update(hasher, le, 8U);
            fci_blake3_update(hasher, item, il);
            const char *name = item + 2;
            const bool  absolute =
                name[0] == '/' || name[0] == '\\' ||
                (((name[0] >= 'A' && name[0] <= 'Z') || (name[0] >= 'a' && name[0] <= 'z')) &&
                 name[1] == ':');
            if (absolute) {
                const uint8_t bit = fci_file_exists(name) ? 1U : 0U;
                fci_blake3_update(hasher, &bit, 1U);
                continue;
            }
            for (size_t d = 0U; d < dirs.count; ++d) {
                char cand[FCI_MAX_PATH];
                uint8_t bit = 2U; /* path too long: hashed as its own state */
                if (fci_path_join(cand, sizeof(cand), dirs.paths[d], name) == FCI_OK) {
                    bit = fci_file_exists(cand) ? 1U : 0U;
                }
                fci_blake3_update(hasher, &bit, 1U);
            }
        }
    }
    fci_str_list_free(&names);
    fci_str_list_free(&dirs);
    if (complete_out != NULL) *complete_out = complete;
}

static bool cc_hash_dep_files_and_check_safety(const fci_str_list_t *deps,
                                               const char *cwd,
                                               bool is_msvc,
                                               const cc_search_dirs_t *sd,
                                               fci_statcache_t *sc,
                                               uint64_t compile_start_ns,
                                               fci_digest_t *combined_out,
                                               const char **bail_reason_out,
                                               bool *exist_complete_out) {
    if (bail_reason_out != NULL) *bail_reason_out = NULL;
    if (exist_complete_out != NULL) *exist_complete_out = true;
    if (deps == NULL || deps->count == 0U || combined_out == NULL) {
        return false;
    }

    cc_dep_sort_item_t *items =
        (cc_dep_sort_item_t *)malloc(deps->count * sizeof(cc_dep_sort_item_t));
    if (items == NULL) {
        return false;
    }
    for (size_t i = 0U; i < deps->count; ++i) {
        items[i].abs_path = deps->paths[i];
    }
    qsort(items, deps->count, sizeof(cc_dep_sort_item_t), cc_cmp_dep_sort_item);

    char   norm_ws[FCI_MAX_PATH];
    size_t norm_ws_len = 0U;
    if (cwd != NULL && cwd[0] != '\0' && cc_norm_abs_path(NULL, cwd, norm_ws, sizeof(norm_ws))) {
        norm_ws_len = strlen(norm_ws);
        while (norm_ws_len > 1U && norm_ws[norm_ws_len - 1U] == '/') {
            norm_ws[--norm_ws_len] = '\0';
        }
    } else {
        norm_ws[0] = '\0';
    }

    fci_blake3_t hasher;
    fci_blake3_init(&hasher);
    static const char k_tag[] = "fastci-deps-v2\0";
    fci_blake3_update(&hasher, k_tag, sizeof(k_tag));

    const char    *bail_reason = NULL;
    bool           ok          = true;
    fci_str_list_t probe_files;
    memset(&probe_files, 0, sizeof(probe_files));

    for (size_t i = 0U; i < deps->count; ++i) {
        if (i > 0U && strcmp(items[i].abs_path, items[i - 1U].abs_path) == 0) {
            continue;
        }
        const char  *abs_p = items[i].abs_path;
        if (abs_p == NULL || abs_p[0] == '\0' || fci_path_has_parent_ref(abs_p)) {
            ok = false;
            break;
        }
        const bool is_pch = cc_dep_is_precompiled(abs_p);
        fci_digest_t fdig;
        uint32_t     sflags = 0U;
        bool         fast_hit = false;

        if (sc != NULL) {
            fci_statcache_record_t pre_rec;
            if (fci_statcache_get_record(sc, abs_p, &pre_rec) &&
                (pre_rec.flags & CC_SAFE_SCANNED) != 0U) {
                bool sc_hit = false;
                if (fci_statcache_hash_file(sc, abs_p, &fdig, NULL, &sc_hit, NULL) == FCI_OK &&
                    sc_hit) {
                    fci_statcache_record_t post_rec;
                    if (fci_statcache_get_record(sc, abs_p, &post_rec) &&
                        (post_rec.flags & CC_SAFE_SCANNED) != 0U) {
                        sflags   = is_pch ? CC_SAFE_SCANNED : post_rec.flags;
                        fast_hit = true;
                        if (bail_reason == NULL && compile_start_ns != 0U &&
                            ((post_rec.mtime_ns > 0 &&
                              (uint64_t)post_rec.mtime_ns >= compile_start_ns) ||
                             (post_rec.ctime_ns > 0 &&
                              (uint64_t)post_rec.ctime_ns >= compile_start_ns))) {
                            bail_reason = "input modified during compile";
                        }
                    }
                }
            }
        }

        if (!fast_hit) {
            uint8_t   *fbuf = NULL;
            size_t     flen = 0U;
            fci_stat_t fmeta;
            memset(&fmeta, 0, sizeof(fmeta));
            if (fci_read_file_meta(abs_p, 64U * 1024U * 1024U,
                                   &fbuf, &flen, &fmeta, NULL) != FCI_OK) {
                const char *dbg = fci_getenv("FASTCI_CC_DEBUG");
                if (dbg != NULL && dbg[0] != '\0') {
                    fprintf(stderr, "[fastci cc] cannot hash dependency '%s'\n", abs_p);
                }
                ok = false;
                break;
            }
            if (bail_reason == NULL && compile_start_ns != 0U &&
                ((fmeta.mtime_ns > 0 &&
                  (uint64_t)fmeta.mtime_ns >= compile_start_ns) ||
                 (fmeta.ctime_ns > 0 &&
                  (uint64_t)fmeta.ctime_ns >= compile_start_ns))) {
                bail_reason = "input modified during compile";
            }
            bool f_time = false, f_asminc = false, f_import = false, f_exist = false;
            if (!is_pch) {
                /* A PCH is a compiler binary; scanning it as C text produces
                 * false __DATE__/inline-asm hits. Its bytes are still hashed. */
                fci_dep_check_c_safety(fbuf, flen, &f_time, &f_asminc, &f_import);
                f_exist = cc_buffer_has_existence_probe(fbuf, flen);
            }
            sflags = CC_SAFE_SCANNED |
                     (f_time   ? CC_SAFE_TIME       : 0U) |
                     (f_asminc ? CC_SAFE_ASMINC     : 0U) |
                     (f_import ? CC_SAFE_IMPORT     : 0U) |
                     (f_exist  ? CC_SAFE_EXISTPROBE : 0U);
            if (sc != NULL) {
                (void)fci_statcache_hash_buffer_ex(sc, abs_p, fbuf, flen, &fmeta, &fdig, NULL);
                fci_statcache_set_user_flags(sc, abs_p, sflags);
            } else {
                fci_blake3(fbuf, flen, &fdig);
            }
            free(fbuf);
        }

        if (bail_reason == NULL) {
            if ((sflags & CC_SAFE_ASMINC) != 0U) {
                bail_reason = "inline assembly reads files";
            } else if (is_msvc && (sflags & CC_SAFE_IMPORT) != 0U) {
                bail_reason = "MSVC #import side outputs";
            } else if ((sflags & CC_SAFE_TIME) != 0U) {
                bail_reason = "source or included header uses __DATE__/__TIME__";
            }
        }

        const char *p = abs_p;
        if (norm_ws_len > 0U && strncmp(p, norm_ws, norm_ws_len) == 0 && p[norm_ws_len] == '/') {
            p += norm_ws_len + 1U;
        }
        uint64_t plen = (uint64_t)strlen(p);
        uint8_t  len_le[8];
        fci_store_le64(len_le, plen);
        fci_blake3_update(&hasher, len_le, 8U);
        fci_blake3_update(&hasher, p, (size_t)plen);
        fci_blake3_update(&hasher, fdig.bytes, 32U);
        if (!is_pch && (sflags & CC_SAFE_EXISTPROBE) != 0U &&
            !cc_str_list_push_unique(&probe_files, abs_p)) {
            ok = false;
            break;
        }
    }

    free(items);
    if (!ok) {
        fci_str_list_free(&probe_files);
        return false;
    }
    if (bail_reason != NULL) {
        fci_str_list_free(&probe_files);
        if (bail_reason_out != NULL) *bail_reason_out = bail_reason;
        return true;
    }
    if (probe_files.count > 0U) {
        cc_hash_existence_probes(&hasher, &probe_files, deps, cwd, sd, exist_complete_out);
    }
    fci_str_list_free(&probe_files);
    fci_blake3_final(&hasher, combined_out);
    return true;
}

/* Run a preprocessor-only `-M -MF <tmp_dep>` pass after a successful compile
 * so `-MMD` invocations track system headers (and `.gch`/forced includes)
 * without modifying the user's `-MMD` depfile. */
static bool cc_run_m_probe(const char *const *parse_argv, size_t parse_argc,
                           const char *tmp_dep, const char *cwd,
                           fci_str_list_t *deps_out) {
    const char **m_argv = (const char **)calloc(parse_argc + 5U, sizeof(const char *));
    if (m_argv == NULL) {
        return false;
    }
    size_t mc   = 0U;
    size_t ins  = SIZE_MAX;
    m_argv[mc++] = parse_argv[0];
    for (size_t i = 1U; i < parse_argc; ++i) {
        const char *a = parse_argv[i];
        if (strcmp(a, "--") == 0 && ins == SIZE_MAX) {
            ins = mc;
            m_argv[mc++] = a;
            continue;
        }
        if (strcmp(a, "-c") == 0 || strcmp(a, "-MD") == 0 || strcmp(a, "-MMD") == 0 ||
            strcmp(a, "-MP") == 0 || strcmp(a, "-MG") == 0) {
            continue;
        }
        if (cc_parse_wp_depfile(a, NULL, NULL)) {
            continue;
        }
        if (strcmp(a, "-o") == 0 || strcmp(a, "-MF") == 0 ||
            strcmp(a, "-MT") == 0 || strcmp(a, "-MQ") == 0 || strcmp(a, "-MJ") == 0) {
            if (i + 1U < parse_argc) ++i;
            continue;
        }
        if ((strncmp(a, "-o", 2U) == 0 && a[2] != '\0') ||
            ((strncmp(a, "-MF", 3U) == 0 || strncmp(a, "-MT", 3U) == 0 ||
              strncmp(a, "-MQ", 3U) == 0 || strncmp(a, "-MJ", 3U) == 0) &&
             a[3] != '\0')) {
            continue;
        }
        m_argv[mc++] = a;
    }
    if (ins == SIZE_MAX) {
        ins = mc;
    } else {
        memmove(m_argv + ins + 3U, m_argv + ins, (mc - ins) * sizeof(const char *));
    }
    m_argv[ins]      = "-M";
    m_argv[ins + 1U] = "-MF";
    m_argv[ins + 2U] = tmp_dep;
    mc += 3U;
    m_argv[mc] = NULL;

    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv             = m_argv;
    pspec.argc             = mc;
    pspec.timeout_ms       = 30000U;
    pspec.max_output_bytes = 64U * 1024U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    bool ok = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK &&
               !pres.timed_out && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    free(m_argv);

    if (ok) {
        uint8_t *dbuf = NULL;
        size_t   dlen = 0U;
        ok = (fci_read_file(tmp_dep, 16U * 1024U * 1024U, &dbuf, &dlen, NULL) == FCI_OK &&
              dbuf != NULL &&
              cc_parse_make_depfile(dbuf, dlen, cwd, deps_out));
        free(dbuf);
    }
    (void)fci_remove_file(tmp_dep);
    return ok;
}

/* Is there any <header>.gch directly in this search directory? A cheap
 * directory scan decides whether a compiler-exact -M probe is needed: when a
 * PCH is consumed, -MD intentionally omits the header it replaces. */
static bool cc_dir_has_gch(const char *dir) {
    if (dir == NULL || dir[0] == '\0' || !fci_is_dir(dir)) {
        return false;
    }
#if defined(FCI_OS_WINDOWS)
    fci_win_wstr_t wpat;
    if (!cc_win_find_pattern(dir, L"\\*.gch", &wpat)) {
        return false;
    }
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wpat.ptr, &fd);
    fci_win_wstr_free(&wpat);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    bool found = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0U;
    FindClose(h);
    return found;
#else
    DIR *dp = opendir(dir);
    if (dp == NULL) {
        return false;
    }
    bool          found = false;
    struct dirent *de;
    while (!found && (de = readdir(dp)) != NULL) {
        size_t len = strlen(de->d_name);
        if (len > 4U && cc_ascii_ieq(de->d_name + len - 4U, ".gch")) {
            found = true;
        }
    }
    (void)closedir(dp);
    return found;
#endif
}

static bool cc_gch_present_near(const char *cwd, const char *src_file,
                                const char *const *scan_dirs, size_t scan_count,
                                const char *const *iquote_dirs, size_t iquote_count,
                                const char *const *forced_incs, size_t forced_count) {
    char dir[FCI_MAX_PATH];
    if (cc_norm_parent_dir(cwd, src_file, dir, sizeof(dir)) && cc_dir_has_gch(dir)) {
        return true;
    }
    if (cwd != NULL && cc_dir_has_gch(cwd)) {
        return true;
    }
    for (size_t i = 0U; i < scan_count; ++i) {
        if (cc_dir_has_gch(scan_dirs[i])) {
            return true;
        }
    }
    for (size_t i = 0U; i < iquote_count; ++i) {
        if (cc_dir_has_gch(iquote_dirs[i])) {
            return true;
        }
    }
    for (size_t i = 0U; i < forced_count; ++i) {
        if (cc_norm_parent_dir(cwd, forced_incs[i], dir, sizeof(dir)) &&
            cc_dir_has_gch(dir)) {
            return true;
        }
    }
    return false;
}

static void cc_derive_manifest_remote_keys(const fci_digest_t *man_key,
                                           fci_digest_t *action_key_out,
                                           fci_digest_t *blob_key_out) {
    fci_blake3_t h;
    fci_blake3_init(&h);
    hash_str(&h, "fastci-cc-man-action-v2");
    fci_blake3_update(&h, man_key->bytes, 32U);
    fci_blake3_final(&h, action_key_out);

    fci_blake3_init(&h);
    hash_str(&h, "fastci-cc-man-blob-v2");
    fci_blake3_update(&h, man_key->bytes, 32U);
    fci_blake3_final(&h, blob_key_out);
}

static void cc_dep_manifest_key(const fci_digest_t *prefix_digest,
                                fci_lang_t src_lang, bool is_msvc,
                                bool no_std_inc, bool no_std_inc_pp, bool cpp_driver,
                                const char *cwd, const char *src_file,
                                const char *const *iquote_dirs, size_t iquote_count,
                                const char *const *scan_dirs, size_t scan_count,
                                const char *const *forced_incs, size_t forced_count,
                                fci_digest_t *out) {
    fci_blake3_t mh;
    fci_blake3_init(&mh);
    hash_str(&mh, "fastci-depman-v2");
    if (prefix_digest != NULL) {
        fci_blake3_update(&mh, prefix_digest->bytes, 32U);
    }
    uint8_t mflags[8];
    fci_store_le32(mflags, (uint32_t)src_lang);
    mflags[4] = is_msvc ? 1U : 0U;
    mflags[5] = no_std_inc ? 1U : 0U;
    mflags[6] = no_std_inc_pp ? 1U : 0U;
    mflags[7] = cpp_driver ? 1U : 0U;
    fci_blake3_update(&mh, mflags, sizeof(mflags));
    hash_str(&mh, cwd != NULL ? cwd : "");
    hash_str(&mh, src_file != NULL ? src_file : "");
    uint8_t cnt[8];
    fci_store_le64(cnt, (uint64_t)iquote_count);
    fci_blake3_update(&mh, cnt, 8U);
    for (size_t i = 0U; i < iquote_count; ++i) {
        hash_str(&mh, iquote_dirs[i]);
    }
    fci_store_le64(cnt, (uint64_t)scan_count);
    fci_blake3_update(&mh, cnt, 8U);
    for (size_t i = 0U; i < scan_count; ++i) {
        hash_str(&mh, scan_dirs[i]);
    }
    fci_store_le64(cnt, (uint64_t)forced_count);
    fci_blake3_update(&mh, cnt, 8U);
    for (size_t i = 0U; i < forced_count; ++i) {
        hash_str(&mh, forced_incs[i]);
    }
    fci_blake3_final(&mh, out);
}

static bool cc_dep_manifest_try_hit(const char *man_path,
                                    fci_statcache_verify_t verify_mode,
                                    const char *const *skip_outs,
                                    size_t skip_out_count,
                                    fci_digest_t *combined_out,
                                    size_t *files_out,
                                    fci_str_list_t *stale_files_out) {
    if (man_path == NULL || man_path[0] == '\0' || fci_path_has_parent_ref(man_path) ||
        combined_out == NULL || files_out == NULL) {
        return false;
    }
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (fci_read_file(man_path, (size_t)CC_MAN_MAX_BYTES, &data, &len, NULL) != FCI_OK ||
        data == NULL) {
        return false;
    }
    if (len < (size_t)CC_MAN_HEADER_BYTES) {
        free(data);
        return false;
    }
    uint32_t magic      = fci_load_le32(data + 0U);
    uint32_t version    = fci_load_le32(data + 4U);
    uint32_t dir_count  = fci_load_le32(data + 8U);
    uint32_t file_count = fci_load_le32(data + 12U);
    uint32_t exp_crc    = fci_load_le32(data + (size_t)CC_MAN_CRC_FIELD_OFFSET);
    if (magic != (uint32_t)CC_MAN_MAGIC || version != (uint32_t)CC_MAN_VERSION ||
        dir_count > (uint32_t)CC_MAN_MAX_DIRS ||
        file_count == 0U || file_count > (uint32_t)CC_MAN_MAX_FILES) {
        free(data);
        return false;
    }
    if (cc_man_crc32(data, len) != exp_crc) {
        free(data);
        return false;
    }
    const uint8_t *sample_key = data + (size_t)CC_MAN_SAMPLE_KEY_OFFSET;

    int64_t now_wall_ns = fci_wall_time_ms() * 1000000LL;
    size_t  off         = (size_t)CC_MAN_HEADER_BYTES;
    char    pbuf[FCI_MAX_PATH];

    for (uint32_t i = 0U; i < dir_count; ++i) {
        if (off + (size_t)CC_MAN_DIR_FIXED > len) {
            free(data);
            return false;
        }
        uint32_t plen       = fci_load_le32(data + off + 0U);
        uint8_t  rec_exists = data[off + 4U];
        uint8_t  rec_has_nh = data[off + 5U];
        int64_t  rec_mtime  = (int64_t)fci_load_le64(data + off + 8U);
        uint64_t rec_nh     = fci_load_le64(data + off + 16U);
        off += (size_t)CC_MAN_DIR_FIXED;
        if (plen == 0U || plen >= FCI_MAX_PATH || off + (size_t)plen > len ||
            memchr(data + off, '\0', (size_t)plen) != NULL) {
            free(data);
            return false;
        }
        memcpy(pbuf, data + off, (size_t)plen);
        pbuf[plen] = '\0';
        off += (size_t)plen;
        if (fci_path_has_parent_ref(pbuf)) {
            free(data);
            return false;
        }

        fci_stat_t dst;
        memset(&dst, 0, sizeof(dst));
        if (fci_stat(pbuf, &dst) != FCI_OK) {
            free(data);
            return false;
        }
        if (rec_exists == 0U) {
            if (dst.exists) {
                free(data);
                return false;
            }
            continue;
        }
        if (!dst.exists || !dst.is_dir || dst.mtime_ns == 0) {
            free(data);
            return false;
        }
        bool mtime_changed = (dst.mtime_ns != rec_mtime);
        bool was_hot       = (rec_has_nh & 0x02U) != 0U;
        bool has_nh        = (rec_has_nh & 0x01U) != 0U;
        bool is_hot        = (dst.mtime_ns > now_wall_ns) ||
                             ((now_wall_ns - dst.mtime_ns) < CC_MAN_HOT_NS);
        if (mtime_changed || was_hot || is_hot) {
            if (!has_nh) {
                free(data);
                return false;
            }
            uint64_t cur_nh = 0U;
            if (!cc_dir_name_hash(pbuf, skip_outs, skip_out_count, &cur_nh) ||
                cur_nh != rec_nh) {
                free(data);
                return false;
            }
        }
    }

    const size_t files_start_off = off;
    bool         all_verified    = true;

    for (uint32_t i = 0U; i < file_count; ++i) {
        if (off + (size_t)CC_MAN_FILE_FIXED > len) {
            free(data);
            return false;
        }
        uint32_t               plen = fci_load_le32(data + off + 0U);
        fci_statcache_record_t rec;
        rec.size      = fci_load_le64(data + off + 4U);
        rec.mtime_ns  = (int64_t)fci_load_le64(data + off + 12U);
        rec.ctime_ns  = (int64_t)fci_load_le64(data + off + 20U);
        rec.inode_id  = fci_load_le64(data + off + 28U);
        rec.change_id = fci_load_le64(data + off + 36U);
        rec.flags     = fci_load_le32(data + off + 44U);
        memcpy(rec.sample_mac, data + off + 48U, sizeof(rec.sample_mac));
        memcpy(rec.digest.bytes, data + off + 64U, 32U);
        off += (size_t)CC_MAN_FILE_FIXED;
        if (plen == 0U || plen >= FCI_MAX_PATH || off + (size_t)plen > len ||
            memchr(data + off, '\0', (size_t)plen) != NULL) {
            free(data);
            return false;
        }
        memcpy(pbuf, data + off, (size_t)plen);
        pbuf[plen] = '\0';
        off += (size_t)plen;
        if (all_verified) {
            bool verified = false;
            if (!fci_path_has_parent_ref(pbuf)) {
                verified = fci_statcache_verify_record(pbuf, sample_key, verify_mode, &rec);
            }
            if (!verified) {
                if (stale_files_out == NULL) {
                    free(data);
                    return false;
                }
                all_verified = false;
            }
        }
    }
    if (off != len) {
        free(data);
        return false;
    }

    if (!all_verified) {
        /* Tier 2 fallback: all watched dirs passed (no shadow headers), but 1+
         * files changed mtime/inode (e.g. git checkout, cmake reconfigure,
         * copytree). Return the exact file list for content-verified CAS lookup. */
        if (stale_files_out != NULL) {
            size_t soff = files_start_off;
            for (uint32_t i = 0U; i < file_count; ++i) {
                uint32_t plen = fci_load_le32(data + soff + 0U);
                soff += (size_t)CC_MAN_FILE_FIXED;
                memcpy(pbuf, data + soff, (size_t)plen);
                pbuf[plen] = '\0';
                soff += (size_t)plen;
                if (fci_path_has_parent_ref(pbuf) ||
                    !cc_str_list_push_unique(stale_files_out, pbuf)) {
                    fci_str_list_free(stale_files_out);
                    break;
                }
            }
        }
        free(data);
        return false;
    }

    memcpy(combined_out->bytes, data + 16U, 32U);
    *files_out = (size_t)file_count;
    free(data);
    return true;
}

static bool cc_man_dirs_push_unique(fci_str_list_t *dirs, const char *dir) {
    if (dir == NULL || dir[0] == '\0') {
        return true;
    }
    for (size_t i = 0U; i < dirs->count; ++i) {
        if (cc_dir_eq(dirs->paths[i], dir)) {
            return true;
        }
    }
    if (dirs->count >= (size_t)CC_MAN_MAX_DIRS) {
        return false;
    }
    return fci_str_list_push(dirs, dir) == FCI_OK;
}

static bool cc_dep_manifest_save_files(const char *man_path,
                                       const char *cwd,
                                       const char *src_file,
                                       const char *obj_file,
                                       const char *dep_file,
                                       const char *const *iquote_dirs, size_t iquote_count,
                                       const char *const *scan_dirs, size_t scan_count,
                                       const fci_str_list_t *resolved_files,
                                       const fci_digest_t *combined_digest,
                                       const char *const *skip_outs, size_t skip_out_count,
                                       fci_statcache_t *sc) {
    if (man_path == NULL || man_path[0] == '\0' || resolved_files == NULL ||
        combined_digest == NULL || sc == NULL) {
        return false;
    }
    if (resolved_files->count == 0U ||
        resolved_files->count > (size_t)CC_MAN_MAX_FILES) {
        return false;
    }

    fci_str_list_t norm_search;
    fci_str_list_t watch_dirs;
    memset(&norm_search, 0, sizeof(norm_search));
    memset(&watch_dirs, 0, sizeof(watch_dirs));
    bool ok = true;
    char dbuf[FCI_MAX_PATH];
    char src_dir[FCI_MAX_PATH];
    char obj_dir[FCI_MAX_PATH];
    char dep_dir[FCI_MAX_PATH];
    bool has_src_dir = cc_norm_parent_dir(cwd, src_file, src_dir, sizeof(src_dir));
    bool has_obj_dir = (obj_file != NULL && obj_file[0] != '\0') &&
                       cc_norm_parent_dir(cwd, obj_file, obj_dir, sizeof(obj_dir));
    bool has_dep_dir = (dep_file != NULL && dep_file[0] != '\0') &&
                       cc_norm_parent_dir(cwd, dep_file, dep_dir, sizeof(dep_dir));

    for (size_t i = 0U; i < iquote_count && ok; ++i) {
        if (cc_norm_abs_path(cwd, iquote_dirs[i], dbuf, sizeof(dbuf))) {
            ok = cc_man_dirs_push_unique(&watch_dirs, dbuf) &&
                 cc_man_dirs_push_unique(&norm_search, dbuf);
        }
    }
    for (size_t i = 0U; i < scan_count && ok; ++i) {
        if (cc_norm_abs_path(cwd, scan_dirs[i], dbuf, sizeof(dbuf))) {
            ok = cc_man_dirs_push_unique(&watch_dirs, dbuf) &&
                 cc_man_dirs_push_unique(&norm_search, dbuf);
        }
    }
    if (ok && has_src_dir) {
        ok = cc_man_dirs_push_unique(&watch_dirs, src_dir);
    }

    for (size_t i = 0U; i < resolved_files->count && ok; ++i) {
        char pdir[FCI_MAX_PATH];
        if (!cc_norm_parent_dir(cwd, resolved_files->paths[i], pdir, sizeof(pdir))) {
            continue;
        }
        ok = cc_man_dirs_push_unique(&watch_dirs, pdir);
        /* If a header resolved inside <search_dir[j]>/<rel_sub>, also watch
         * <search_dir[0..j-1]>/<rel_sub> so adding a file to a pre-existing empty
         * subdirectory (or framework bundle) earlier in search order invalidates us. */
        for (size_t j = 0U; j < norm_search.count && ok; ++j) {
            const char *rel_sub = NULL;
            if (cc_dir_is_strict_prefix(norm_search.paths[j], pdir, &rel_sub)) {
                for (size_t k = 0U; k < j && ok; ++k) {
                    char earlier[FCI_MAX_PATH];
                    if (fci_path_join(earlier, sizeof(earlier),
                                      norm_search.paths[k], rel_sub) == FCI_OK) {
                        char norm_e[FCI_MAX_PATH];
                        if (cc_norm_abs_path(NULL, earlier, norm_e, sizeof(norm_e))) {
                            ok = cc_man_dirs_push_unique(&watch_dirs, norm_e);
                        }
                    }
                }
                break;
            }
        }
    }
    fci_str_list_free(&norm_search);
    if (!ok) {
        fci_str_list_free(&watch_dirs);
        return false;
    }

    typedef struct {
        uint8_t  exists;
        uint8_t  has_nh;
        int64_t  mtime_ns;
        uint64_t nh;
        uint32_t plen;
    } man_dir_meta_t;

    man_dir_meta_t *dmeta = NULL;
    if (watch_dirs.count > 0U) {
        dmeta = (man_dir_meta_t *)calloc(watch_dirs.count, sizeof(man_dir_meta_t));
        if (dmeta == NULL) {
            fci_str_list_free(&watch_dirs);
            return false;
        }
    }
    fci_statcache_record_t *frecs =
        (fci_statcache_record_t *)calloc(resolved_files->count, sizeof(fci_statcache_record_t));
    if (frecs == NULL) {
        free(dmeta);
        fci_str_list_free(&watch_dirs);
        return false;
    }
    fci_str_list_t fpaths;
    memset(&fpaths, 0, sizeof(fpaths));

    int64_t now_wall_ns = fci_wall_time_ms() * 1000000LL;
    size_t  total_bytes = (size_t)CC_MAN_HEADER_BYTES;

    for (size_t i = 0U; i < watch_dirs.count && ok; ++i) {
        const char *dp   = watch_dirs.paths[i];
        size_t      plen = strlen(dp);
        if (plen == 0U || plen >= FCI_MAX_PATH) {
            ok = false;
            break;
        }
        dmeta[i].plen = (uint32_t)plen;
        fci_stat_t dst;
        memset(&dst, 0, sizeof(dst));
        if (fci_stat(dp, &dst) != FCI_OK) {
            ok = false;
            break;
        }
        if (dst.exists) {
            if (!dst.is_dir || dst.mtime_ns == 0) {
                ok = false;
                break;
            }
            dmeta[i].exists   = 1U;
            dmeta[i].mtime_ns = dst.mtime_ns;
            bool is_hot = (dst.mtime_ns > now_wall_ns) ||
                          ((now_wall_ns - dst.mtime_ns) < CC_MAN_HOT_NS);
            (void)has_obj_dir;
            (void)has_dep_dir;
            (void)obj_dir;
            (void)dep_dir;
            if (cc_dir_name_hash(dp, skip_outs, skip_out_count, &dmeta[i].nh)) {
                dmeta[i].has_nh = (uint8_t)(0x01U | (is_hot ? 0x02U : 0x00U));
            } else if (is_hot) {
                ok = false;
                break;
            }
        }
        total_bytes += (size_t)CC_MAN_DIR_FIXED + plen;
    }

    for (size_t i = 0U; i < resolved_files->count && ok; ++i) {
        const char *fp = resolved_files->paths[i];
        const char *bn = strrchr(fp, '/');
        const char *bs = strrchr(fp, '\\');
        const char *base_name = (bn != NULL && (bs == NULL || bn > bs)) ? (bn + 1)
                                : ((bs != NULL) ? (bs + 1) : fp);
        if (cc_dir_entry_is_build_artifact(base_name)) {
            ok = false;
            break;
        }
        char        abs_fp[FCI_MAX_PATH];
        const char *key_p = NULL;
        if (cc_norm_abs_path(cwd, fp, abs_fp, sizeof(abs_fp)) &&
            !fci_path_has_parent_ref(abs_fp) &&
            fci_statcache_get_record(sc, abs_fp, &frecs[i])) {
            key_p = abs_fp;
        } else if (!fci_path_has_parent_ref(fp) &&
                   fci_statcache_get_record(sc, fp, &frecs[i])) {
            key_p = fp;
        }
        if (key_p == NULL) {
            ok = false; /* e.g., synthetic .gch directory entry or uncached file */
            break;
        }
        size_t plen = strlen(key_p);
        if (plen == 0U || plen >= FCI_MAX_PATH ||
            fci_str_list_push(&fpaths, key_p) != FCI_OK) {
            ok = false;
            break;
        }
        total_bytes += (size_t)CC_MAN_FILE_FIXED + plen;
    }

    if (!ok || fpaths.count != resolved_files->count ||
        total_bytes > (size_t)CC_MAN_MAX_BYTES) {
        fci_str_list_free(&fpaths);
        free(frecs);
        free(dmeta);
        fci_str_list_free(&watch_dirs);
        return false;
    }

    uint8_t *buf = (uint8_t *)malloc(total_bytes);
    if (buf == NULL) {
        fci_str_list_free(&fpaths);
        free(frecs);
        free(dmeta);
        fci_str_list_free(&watch_dirs);
        return false;
    }

    uint8_t sample_key[FCI_BLAKE3_OUT_LEN];
    fci_statcache_get_sample_key(sc, sample_key);
    memcpy(buf + (size_t)CC_MAN_SAMPLE_KEY_OFFSET, sample_key, FCI_BLAKE3_OUT_LEN);

    size_t off = (size_t)CC_MAN_HEADER_BYTES;
    for (size_t i = 0U; i < watch_dirs.count; ++i) {
        fci_store_le32(buf + off + 0U, dmeta[i].plen);
        buf[off + 4U] = dmeta[i].exists;
        buf[off + 5U] = dmeta[i].has_nh;
        buf[off + 6U] = 0U;
        buf[off + 7U] = 0U;
        fci_store_le64(buf + off + 8U, (uint64_t)dmeta[i].mtime_ns);
        fci_store_le64(buf + off + 16U, dmeta[i].nh);
        off += (size_t)CC_MAN_DIR_FIXED;
        memcpy(buf + off, watch_dirs.paths[i], (size_t)dmeta[i].plen);
        off += (size_t)dmeta[i].plen;
    }
    for (size_t i = 0U; i < fpaths.count; ++i) {
        uint32_t plen = (uint32_t)strlen(fpaths.paths[i]);
        fci_store_le32(buf + off + 0U, plen);
        fci_store_le64(buf + off + 4U, frecs[i].size);
        fci_store_le64(buf + off + 12U, (uint64_t)frecs[i].mtime_ns);
        fci_store_le64(buf + off + 20U, (uint64_t)frecs[i].ctime_ns);
        fci_store_le64(buf + off + 28U, frecs[i].inode_id);
        fci_store_le64(buf + off + 36U, frecs[i].change_id);
        fci_store_le32(buf + off + 44U, frecs[i].flags);
        memcpy(buf + off + 48U, frecs[i].sample_mac, sizeof(frecs[i].sample_mac));
        memcpy(buf + off + 64U, frecs[i].digest.bytes, 32U);
        off += (size_t)CC_MAN_FILE_FIXED;
        memcpy(buf + off, fpaths.paths[i], (size_t)plen);
        off += (size_t)plen;
    }

    fci_store_le32(buf + 0U, (uint32_t)CC_MAN_MAGIC);
    fci_store_le32(buf + 4U, (uint32_t)CC_MAN_VERSION);
    fci_store_le32(buf + 8U, (uint32_t)watch_dirs.count);
    fci_store_le32(buf + 12U, (uint32_t)fpaths.count);
    memcpy(buf + 16U, combined_digest->bytes, 32U);
    fci_store_le32(buf + (size_t)CC_MAN_CRC_FIELD_OFFSET, 0U);
    fci_store_le32(buf + 52U, 0U);
    uint32_t crc = cc_man_crc32(buf, off);
    fci_store_le32(buf + (size_t)CC_MAN_CRC_FIELD_OFFSET, crc);

    bool wrote = (fci_write_file_atomic(man_path, buf, off, 0644U, NULL) == FCI_OK);
    free(buf);
    fci_str_list_free(&fpaths);
    free(frecs);
    free(dmeta);
    fci_str_list_free(&watch_dirs);
    return wrote;
}

/* Validate a manifest fetched from Remote CAS against the local filesystem:
 * verify directory name hashes (shadow-header check), hash every listed file
 * locally via statcache + BLAKE3-256, and check per-file safety bits. */
static bool cc_dep_manifest_try_remote_hit(const uint8_t *data, size_t len,
                                           const char *cwd, bool is_msvc,
                                           const char *const *skip_outs,
                                           size_t skip_out_count,
                                           const cc_search_dirs_t *sd,
                                           fci_statcache_t *sc,
                                           fci_digest_t *combined_out,
                                           fci_str_list_t *files_out) {
    if (data == NULL || len < (size_t)CC_MAN_HEADER_BYTES ||
        combined_out == NULL || files_out == NULL) {
        return false;
    }
    uint32_t magic      = fci_load_le32(data + 0U);
    uint32_t version    = fci_load_le32(data + 4U);
    uint32_t dir_count  = fci_load_le32(data + 8U);
    uint32_t file_count = fci_load_le32(data + 12U);
    uint32_t exp_crc    = fci_load_le32(data + (size_t)CC_MAN_CRC_FIELD_OFFSET);
    if (magic != (uint32_t)CC_MAN_MAGIC || version != (uint32_t)CC_MAN_VERSION ||
        dir_count > (uint32_t)CC_MAN_MAX_DIRS ||
        file_count == 0U || file_count > (uint32_t)CC_MAN_MAX_FILES) {
        return false;
    }
    if (cc_man_crc32(data, len) != exp_crc) {
        return false;
    }

    int64_t now_wall_ns = fci_wall_time_ms() * 1000000LL;
    size_t  off         = (size_t)CC_MAN_HEADER_BYTES;
    char    pbuf[FCI_MAX_PATH];
    char    norm[FCI_MAX_PATH];

    for (uint32_t i = 0U; i < dir_count; ++i) {
        if (off + (size_t)CC_MAN_DIR_FIXED > len) {
            return false;
        }
        uint32_t plen       = fci_load_le32(data + off + 0U);
        uint8_t  rec_exists = data[off + 4U];
        uint8_t  rec_has_nh = data[off + 5U];
        int64_t  rec_mtime  = (int64_t)fci_load_le64(data + off + 8U);
        uint64_t rec_nh     = fci_load_le64(data + off + 16U);
        off += (size_t)CC_MAN_DIR_FIXED;
        if (plen == 0U || plen >= FCI_MAX_PATH || off + (size_t)plen > len ||
            memchr(data + off, '\0', (size_t)plen) != NULL) {
            return false;
        }
        memcpy(pbuf, data + off, (size_t)plen);
        pbuf[plen] = '\0';
        off += (size_t)plen;
        if (fci_path_has_parent_ref(pbuf) || !cc_norm_abs_path(cwd, pbuf, norm, sizeof(norm))) {
            return false;
        }
        fci_stat_t dst;
        memset(&dst, 0, sizeof(dst));
        if (fci_stat(norm, &dst) != FCI_OK) {
            return false;
        }
        if (rec_exists == 0U) {
            if (dst.exists) {
                return false;
            }
            continue;
        }
        if (!dst.exists || !dst.is_dir || dst.mtime_ns == 0) {
            return false;
        }
        /* Mirror local manifest verification: a changed or hot directory
         * without a stored name hash cannot be validated, so reject the
         * remote manifest instead of trusting a partial watched-dir set. */
        bool mtime_changed = (dst.mtime_ns != rec_mtime);
        bool was_hot       = (rec_has_nh & 0x02U) != 0U;
        bool has_nh        = (rec_has_nh & 0x01U) != 0U;
        bool is_hot        = (dst.mtime_ns > now_wall_ns) ||
                             ((now_wall_ns - dst.mtime_ns) < CC_MAN_HOT_NS);
        if (mtime_changed || was_hot || is_hot) {
            if (!has_nh) {
                return false;
            }
        }
        if (has_nh) {
            uint64_t cur_nh = 0U;
            if (!cc_dir_name_hash(norm, skip_outs, skip_out_count, &cur_nh) ||
                cur_nh != rec_nh) {
                return false;
            }
        }
    }

    for (uint32_t i = 0U; i < file_count; ++i) {
        if (off + (size_t)CC_MAN_FILE_FIXED > len) {
            fci_str_list_free(files_out);
            return false;
        }
        uint32_t plen = fci_load_le32(data + off + 0U);
        off += (size_t)CC_MAN_FILE_FIXED;
        if (plen == 0U || plen >= FCI_MAX_PATH || off + (size_t)plen > len ||
            memchr(data + off, '\0', (size_t)plen) != NULL) {
            fci_str_list_free(files_out);
            return false;
        }
        memcpy(pbuf, data + off, (size_t)plen);
        pbuf[plen] = '\0';
        off += (size_t)plen;
        if (fci_path_has_parent_ref(pbuf) ||
            !cc_norm_abs_path(cwd, pbuf, norm, sizeof(norm)) ||
            !cc_str_list_push_unique(files_out, norm)) {
            fci_str_list_free(files_out);
            return false;
        }
    }
    if (off != len || files_out->count == 0U) {
        fci_str_list_free(files_out);
        return false;
    }

    const char *bail_reason = NULL;
    if (!cc_hash_dep_files_and_check_safety(files_out, cwd, is_msvc, sd, sc, 0U,
                                            combined_out, &bail_reason, NULL) ||
        bail_reason != NULL) {
        fci_str_list_free(files_out);
        return false;
    }
    return true;
}

static void cc_remote_push_manifest(fci_remote_cas_t *rc, fci_cas_t *cas,
                                    const fci_digest_t *man_key,
                                    const char *man_path) {
    if (rc == NULL || cas == NULL || man_key == NULL ||
        man_path == NULL || man_path[0] == '\0') {
        return;
    }
    fci_digest_t action_key, blob_key;
    cc_derive_manifest_remote_keys(man_key, &action_key, &blob_key);
    if (fci_cas_put_blob(cas, &blob_key, man_path, NULL) != FCI_OK) {
        return;
    }
    bool present[1] = { true };
    fci_remote_cas_push_cc_action(rc, cas, &action_key, &blob_key, present, 1U,
                                  NULL, NULL);
}

static bool cc_remote_fetch_manifest(fci_remote_cas_t *rc, fci_cas_t *cas,
                                     const fci_digest_t *man_key,
                                     uint8_t **data_out, size_t *len_out) {
    *data_out = NULL;
    *len_out  = 0U;
    if (rc == NULL || cas == NULL || man_key == NULL) {
        return false;
    }
    fci_digest_t action_key, blob_key;
    cc_derive_manifest_remote_keys(man_key, &action_key, &blob_key);
    bool rhit = false;
    bool present[1] = { false };
    if (fci_remote_cas_fetch_cc_action(rc, cas, &action_key, &blob_key, 1U,
                                       NULL, NULL, NULL, present, &rhit) != FCI_OK ||
        !rhit || !present[0]) {
        return false;
    }
    bool hit = false;
    if (fci_cas_read_blob(cas, &blob_key, (size_t)CC_MAN_MAX_BYTES,
                          data_out, len_out, &hit, NULL) != FCI_OK || !hit) {
        free(*data_out);
        *data_out = NULL;
        *len_out  = 0U;
        return false;
    }
    return true;
}

/* Derive artifact & stdio keys matching exec_with_blob_cache bit-for-bit. */
static void cc_derive_output_keys(const fci_digest_t *base_key, size_t out_count,
                                  bool replay_stdout, bool replay_stderr,
                                  fci_digest_t keys[4],
                                  fci_digest_t *stdout_key,
                                  fci_digest_t *stderr_key) {
    keys[0] = *base_key;
    for (size_t i = 1U; i < out_count && i < 4U; ++i) {
        fci_blake3_t dh;
        fci_blake3_init(&dh);
        fci_blake3_update(&dh, base_key->bytes, 32U);
        char tag[32];
        (void)snprintf(tag, sizeof(tag), "artifact-%zu", i);
        hash_str(&dh, tag);
        fci_blake3_final(&dh, &keys[i]);
    }
    memset(stdout_key, 0, sizeof(*stdout_key));
    memset(stderr_key, 0, sizeof(*stderr_key));
    if (replay_stdout) {
        fci_blake3_t sh;
        fci_blake3_init(&sh);
        fci_blake3_update(&sh, base_key->bytes, 32U);
        hash_str(&sh, "captured-stdout-v1");
        fci_blake3_final(&sh, stdout_key);
    }
    if (replay_stderr) {
        fci_blake3_t sh;
        fci_blake3_init(&sh);
        fci_blake3_update(&sh, base_key->bytes, 32U);
        hash_str(&sh, "captured-stderr-v1");
        fci_blake3_final(&sh, stderr_key);
    }
}

/* Store cold-compiled outputs + captured stdio in local CAS (CoW where supported)
 * and optionally push to Remote CAS. */
static void cc_store_cold_outputs(fci_cas_t *cas, fci_remote_cas_t *rc,
                                  const fci_digest_t *base_key,
                                  const char *const *out_paths, size_t out_count,
                                  bool replay_stdout, const char *sbuf, size_t slen,
                                  bool replay_stderr, const char *ebuf, size_t elen) {
    if (out_count == 0U || out_count > 4U) {
        return;
    }
    for (size_t i = 0U; i < out_count; ++i) {
        if (!fci_file_exists(out_paths[i])) {
            return;
        }
    }
    fci_digest_t keys[4];
    fci_digest_t stdout_key, stderr_key;
    cc_derive_output_keys(base_key, out_count, replay_stdout, replay_stderr,
                          keys, &stdout_key, &stderr_key);

    bool stored_present[4] = { false, false, false, false };
    bool all_stored        = true;
    if (replay_stdout) {
        if (fci_cas_put_blob_mem(cas, &stdout_key,
                                 sbuf != NULL ? sbuf : "", slen, NULL) != FCI_OK) {
            all_stored = false;
        }
    }
    if (replay_stderr) {
        if (fci_cas_put_blob_mem(cas, &stderr_key,
                                 ebuf != NULL ? ebuf : "", elen, NULL) != FCI_OK) {
            all_stored = false;
        }
    }
    for (size_t i = 0U; i < out_count; ++i) {
        if (fci_cas_put_blob(cas, &keys[i], out_paths[i], NULL) == FCI_OK) {
            stored_present[i] = true;
        } else {
            all_stored = false;
        }
    }
    if (rc != NULL && all_stored) {
        fci_remote_cas_push_cc_action(rc, cas, base_key, keys, stored_present, out_count,
                                      replay_stdout ? &stdout_key : NULL,
                                      replay_stderr ? &stderr_key : NULL);
    }
}

/* Try to satisfy a compile strictly from Local or Remote CAS without invoking the
 * compiler. Returns true on a complete verified hit (and restores outputs + stdio). */
/* Turn the compiler-reported dependency list into the set the object key hashes:
 * add the source and implicit PCH inputs and, for GCC/Clang, the .gch files the
 * compiler may consume without listing them (bail on multi-variant .gch/ dirs).
 * Shared by the compile path and the preprocess-only probe so both give the
 * same key for the same inputs. */
static bool cc_complete_dep_list(fci_str_list_t *deps, const char *cwd, const char *src_file,
                                 bool is_msvc,
                                 const char *const *iquote_dirs, size_t iquote_count,
                                 const char *const *scan_dirs, size_t scan_count,
                                 const char *const *forced_incs, size_t forced_count,
                                 const char **bail_reason, const char **stage) {
    char norm_src[FCI_MAX_PATH];
    norm_src[0] = '\0';
    if (!cc_norm_abs_path(cwd, src_file, norm_src, sizeof(norm_src)) ||
        !cc_str_list_push_unique(deps, norm_src) ||
        !cc_add_implicit_pch_files(deps, cwd)) {
        *stage = "source/PCH path";
        return false;
    }
    if (is_msvc) {
        return true;
    }
    bool deps_ok = true;
    char gch_dir[FCI_MAX_PATH];
    if (cc_norm_parent_dir(cwd, src_file, gch_dir, sizeof(gch_dir))) {
        deps_ok = cc_collect_dir_gch_files(gch_dir, deps, bail_reason);
    }
    for (size_t i = 0U; i < iquote_count && deps_ok && *bail_reason == NULL; ++i) {
        if (cc_norm_abs_path(cwd, iquote_dirs[i], gch_dir, sizeof(gch_dir))) {
            deps_ok = cc_collect_dir_gch_files(gch_dir, deps, bail_reason);
        }
    }
    for (size_t i = 0U; i < scan_count && deps_ok && *bail_reason == NULL; ++i) {
        if (cc_norm_abs_path(cwd, scan_dirs[i], gch_dir, sizeof(gch_dir))) {
            deps_ok = cc_collect_dir_gch_files(gch_dir, deps, bail_reason);
        }
    }
    for (size_t i = 0U; i < forced_count && deps_ok && *bail_reason == NULL; ++i) {
        if (cc_norm_parent_dir(cwd, forced_incs[i], gch_dir, sizeof(gch_dir))) {
            deps_ok = cc_collect_dir_gch_files(gch_dir, deps, bail_reason);
        }
    }
    size_t orig_dep_count = deps->count;
    for (size_t i = 0U; i < orig_dep_count && deps_ok && *bail_reason == NULL; ++i) {
        const char *hp = deps->paths[i];
        if (hp == NULL || hp[0] == '\0' || strcmp(hp, norm_src) == 0) {
            continue;
        }
        size_t hlen = strlen(hp);
        if (hlen + 5U >= FCI_MAX_PATH ||
            (hlen > 4U && cc_ascii_ieq(hp + hlen - 4U, ".gch"))) {
            continue;
        }
        char gch_path[FCI_MAX_PATH];
        memcpy(gch_path, hp, hlen);
        memcpy(gch_path + hlen, ".gch", 5U);
        fci_stat_t gst;
        memset(&gst, 0, sizeof(gst));
        if (fci_stat(gch_path, &gst) == FCI_OK && gst.exists) {
            if (gst.is_dir) {
                *bail_reason = "implicit .gch directory";
            } else if (!cc_str_list_push_unique(deps, gch_path)) {
                deps_ok = false;
            }
        }
    }
    return deps_ok;
}

/* MSVC-style preprocess-only probe: cl / clang-cl with /P into a temp file,
 * /showIncludes on stdout, and for clang-cl a /clang:-MD depfile (which also
 * lists #embed inputs). Output options are dropped so nothing the build owns
 * is written. */
static bool cc_run_msvc_pp_probe(const char *const *parse_argv, size_t parse_argc,
                                 bool is_clang_cl, const char *cdir, const char *cwd,
                                 fci_str_list_t *deps_out) {
    char tmp_i[FCI_MAX_PATH], tmp_d[FCI_MAX_PATH];
    if (!cc_make_tmp_dep_path(cdir, tmp_i, sizeof(tmp_i)) ||
        (is_clang_cl && !cc_make_tmp_dep_path(cdir, tmp_d, sizeof(tmp_d)))) {
        return false;
    }
    char fi[FCI_MAX_PATH + 8U], mf[FCI_MAX_PATH + 16U];
    int  n1 = snprintf(fi, sizeof(fi), "/Fi%s", tmp_i);
    int  n2 = is_clang_cl ? snprintf(mf, sizeof(mf), "/clang:-MF%s", tmp_d) : 1;
    if (n1 <= 0 || (size_t)n1 >= sizeof(fi) || n2 <= 0 || (size_t)n2 >= sizeof(mf)) {
        return false;
    }
    const char **p_argv = (const char **)calloc(parse_argc + 6U, sizeof(const char *));
    if (p_argv == NULL) {
        return false;
    }
    size_t pc = 0U;
    p_argv[pc++] = parse_argv[0];
    size_t ins = SIZE_MAX;
    for (size_t i = 1U; i < parse_argc; ++i) {
        const char *a = parse_argv[i];
        if (strcmp(a, "--") == 0 && ins == SIZE_MAX) {
            ins = pc;
            p_argv[pc++] = a;
            continue;
        }
        if (cc_ascii_ieq(a, "/c") || cc_ascii_ieq(a, "-c") ||
            cc_ascii_ieq(a, "/showIncludes") || cc_ascii_ieq(a, "-showIncludes") ||
            cc_ascii_istarts(a, "/Fo") || cc_ascii_istarts(a, "-Fo") ||
            cc_ascii_istarts(a, "/Fi") || cc_ascii_istarts(a, "-Fi") ||
            cc_ascii_istarts(a, "/Fd") || cc_ascii_istarts(a, "-Fd") ||
            cc_ascii_istarts(a, "/Fa") || cc_ascii_istarts(a, "-Fa") ||
            cc_ascii_istarts(a, "/sourceDependencies") ||
            cc_ascii_istarts(a, "-sourceDependencies")) {
            continue;
        }
        p_argv[pc++] = a;
    }
    const char *extra[5];
    size_t      en = 0U;
    extra[en++] = "/P";
    extra[en++] = fi;
    extra[en++] = "/showIncludes";
    if (is_clang_cl) {
        extra[en++] = "/clang:-MD";
        extra[en++] = mf;
    }
    if (ins == SIZE_MAX) {
        ins = pc;
    } else {
        memmove(p_argv + ins + en, p_argv + ins, (pc - ins) * sizeof(const char *));
    }
    for (size_t k = 0U; k < en; ++k) {
        p_argv[ins + k] = extra[k];
    }
    pc += en;
    p_argv[pc] = NULL;

    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv             = p_argv;
    pspec.argc             = pc;
    pspec.timeout_ms       = 120000U;
    pspec.max_output_bytes = 16U * 1024U * 1024U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    bool ok = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK &&
               !pres.timed_out && pres.exit_code == 0 && !pres.output_truncated);
    free(p_argv);
    if (ok) {
        /* With /P, cl writes the /showIncludes notes to stderr (stdout during a
         * compile); clang-cl may use either. Parse both streams: a missed note
         * would shorten the dependency list and could match an older entry. */
        char  *clean     = NULL;
        size_t clean_len = 0U;
        ok = cc_parse_msvc_show_includes(pres.stdout_buf, pres.stdout_len, cwd, true,
                                         deps_out, &clean, &clean_len);
        free(clean);
        clean = NULL;
        if (ok) {
            ok = cc_parse_msvc_show_includes(pres.stderr_buf, pres.stderr_len, cwd, true,
                                             deps_out, &clean, &clean_len);
            free(clean);
        }
    }
    fci_proc_result_free(&pres);
    if (ok && is_clang_cl) {
        uint8_t *dbuf = NULL;
        size_t   dlen = 0U;
        ok = (fci_read_file(tmp_d, 16U * 1024U * 1024U, &dbuf, &dlen, NULL) == FCI_OK &&
              dbuf != NULL && cc_parse_make_depfile(dbuf, dlen, cwd, deps_out));
        free(dbuf);
    }
    (void)fci_remove_file(tmp_i);
    if (is_clang_cl) {
        (void)fci_remove_file(tmp_d);
    }
    return ok;
}

static bool cc_try_cache_hit_only(const fci_ccache_opts_t *opts,
                                  const char *const *argv, size_t argc,
                                  const char *src_file,
                                  const char *const *out_paths, size_t out_count,
                                  bool replay_stdout, bool replay_stderr,
                                  const fci_digest_t *base_key,
                                  fci_cas_t *cas, fci_remote_cas_t *rc,
                                  uint64_t t_total,
                                  fci_ccache_stats_t *st_local) {
    if (out_count == 0U || out_count > 4U) {
        return false;
    }
    fci_digest_t keys[4];
    fci_digest_t stdout_key, stderr_key;
    cc_derive_output_keys(base_key, out_count, replay_stdout, replay_stderr,
                          keys, &stdout_key, &stderr_key);

    const bool cc_colors   = replay_stderr && !is_msvc_driver(argv[0]);
    const int  color_mode  = cc_colors ? diagnostics_color_mode(argv, argc) : COLOR_UNSET;
    const bool stderr_tty  = cc_colors && fci_stderr_is_tty();
    const bool strip_color = cc_colors && !stderr_tty && color_mode != COLOR_ALWAYS;

    bool     all_hit  = true;
    bool     from_rem = false;
    uint8_t *sbuf     = NULL;
    size_t   slen     = 0U;
    uint8_t *ebuf     = NULL;
    size_t   elen     = 0U;

    if (replay_stdout) {
        bool shit = false;
        if (fci_cas_read_blob(cas, &stdout_key, 4U * 1024U * 1024U,
                              &sbuf, &slen, &shit, NULL) != FCI_OK || !shit) {
            all_hit = false;
        }
    }
    if (all_hit && replay_stderr) {
        bool ehit = false;
        if (fci_cas_read_blob(cas, &stderr_key, 4U * 1024U * 1024U,
                              &ebuf, &elen, &ehit, NULL) != FCI_OK || !ehit) {
            all_hit = false;
        }
    }
    if (all_hit) {
        for (size_t i = 0U; i < out_count; ++i) {
            if (!fci_cas_has_blob(cas, &keys[i])) {
                all_hit = false;
                break;
            }
        }
    }
    if (!all_hit && rc != NULL) {
        free(sbuf);
        free(ebuf);
        sbuf = NULL;
        ebuf = NULL;
        slen = 0U;
        elen = 0U;
        bool rhit = false;
        bool rem_present[4] = { false, false, false, false };
        (void)fci_remote_cas_fetch_cc_action(rc, cas, base_key, keys, out_count,
                                             NULL,
                                             replay_stdout ? &stdout_key : NULL,
                                             replay_stderr ? &stderr_key : NULL,
                                             rem_present, &rhit);
        if (rhit) {
            all_hit  = true;
            from_rem = true;
            for (size_t i = 0U; i < out_count; ++i) {
                if (!rem_present[i]) {
                    all_hit = false;
                    break;
                }
            }
            if (all_hit && replay_stdout) {
                bool shit = false;
                if (fci_cas_read_blob(cas, &stdout_key, 4U * 1024U * 1024U,
                                      &sbuf, &slen, &shit, NULL) != FCI_OK || !shit) {
                    all_hit = false;
                }
            }
            if (all_hit && replay_stderr) {
                bool ehit = false;
                if (fci_cas_read_blob(cas, &stderr_key, 4U * 1024U * 1024U,
                                      &ebuf, &elen, &ehit, NULL) != FCI_OK || !ehit) {
                    all_hit = false;
                }
            }
        }
    }
    if (all_hit) {
        for (size_t i = 0U; i < out_count; ++i) {
            bool hit = false;
            if (fci_cas_get_blob(cas, &keys[i], out_paths[i], &hit, NULL) != FCI_OK || !hit) {
                all_hit = false;
                break;
            }
        }
    }
    if (!all_hit) {
        free(sbuf);
        free(ebuf);
        return false;
    }

    if (replay_stdout && sbuf != NULL && slen > 0U) {
        (void)fwrite(sbuf, 1U, slen, stdout);
        (void)fflush(stdout);
    }
    if (replay_stderr && ebuf != NULL && elen > 0U) {
        if (strip_color) {
            elen = strip_ansi_csi(ebuf, elen);
        }
        (void)fwrite(ebuf, 1U, elen, stderr);
        (void)fflush(stderr);
    }
    free(sbuf);
    free(ebuf);
    (void)snprintf(st_local->tool_kind, sizeof(st_local->tool_kind), "cc");
    fci_digest_to_hex(base_key, st_local->key_hex);
    st_local->cacheable  = true;
    st_local->cache_hit  = true;
    st_local->remote_hit = from_rem;
    st_local->exit_code  = 0;
    st_local->total_ns   = fci_now_ns() - t_total;
    if (opts != NULL && opts->verbose) {
        fprintf(stderr, "[fastci cc] %s %s (%zu files, %.2f ms) -> %s\n",
                from_rem ? "RHIT" : "HIT ", src_file, st_local->headers_hashed,
                (double)st_local->total_ns / 1e6, out_paths[0]);
    }
    return true;
}

static fci_status_t ccache_exec_impl(const fci_ccache_opts_t *opts,
                             const char *const *argv, size_t argc,
                             fci_ccache_stats_t *stats_out,
                             fci_err_t *err) {
    if (argv == NULL || argc == 0) {
        return fci_err_set(err, FCI_ERR_INVAL, "fastci cc/wrap requires a compiler command");
    }

    uint64_t           t_total = fci_now_ns();
    fci_ccache_stats_t st_local;
    memset(&st_local, 0, sizeof(st_local));
    (void)snprintf(st_local.tool_kind, sizeof(st_local.tool_kind), "direct");

    const char *env_disable = fci_getenv("FASTCI_CC_DISABLE");
    bool        disabled    = (opts != NULL && opts->disabled) ||
                              (env_disable != NULL && strcmp(env_disable, "1") == 0);
    if (disabled) {
        (void)snprintf(st_local.reason, sizeof(st_local.reason), "cache disabled (--no-cache/FASTCI_CC_DISABLE)");
        fci_status_t st = run_direct(argv, argc, &st_local.exit_code, &st_local.exec_ns, err);
        st_local.total_ns = fci_now_ns() - t_total;
        if (stats_out != NULL) *stats_out = st_local;
        return st;
    }

    /* Dynamic linker preload can intercept compiler I/O, time, or codegen
     * invisibly; bail safely to direct execution so poisoned output is never cached. */
    if (cc_env_nonempty("LD_PRELOAD") || cc_env_nonempty("DYLD_INSERT_LIBRARIES")) {
        (void)snprintf(st_local.reason, sizeof(st_local.reason), "dynamic linker preload env set");
        fci_status_t st = run_direct(argv, argc, &st_local.exit_code, &st_local.exec_ns, err);
        st_local.total_ns = fci_now_ns() - t_total;
        if (stats_out != NULL) *stats_out = st_local;
        return st;
    }

    /* Expand any @file.rsp response files for flag/input parsing while retaining original argv
     * for direct child execution (keeps Windows command lines safely within 32 KiB). */
    rsp_vec_t          rsp_expanded;
    memset(&rsp_expanded, 0, sizeof(rsp_expanded));
    const char *const *parse_argv = argv;
    size_t             parse_argc = argc;
    if (has_rsp_arg(argv, argc)) {
        if (!expand_rsp_argv(argv, argc, &rsp_expanded)) {
            (void)snprintf(st_local.reason, sizeof(st_local.reason), "unreadable @response file");
            fci_status_t st = run_direct(argv, argc, &st_local.exit_code, &st_local.exec_ns, err);
            st_local.total_ns = fci_now_ns() - t_total;
            if (stats_out != NULL) *stats_out = st_local;
            return st;
        }
        parse_argv = (const char *const *)rsp_expanded.items;
        parse_argc = rsp_expanded.count;
    }

    /* Dispatch by tool basename for multi-language wrapper support */
    char tname[64];
    tool_basename(parse_argv[0], tname, sizeof(tname));

    /* MSVC linkers invoked directly (`fastci link.exe ...` / CMAKE_LINKER_LAUNCHER)
     * and cl.exe link mode are cached fail-closed; anything unmodeled runs direct. */
    if (strcmp(tname, "link") == 0 || strcmp(tname, "lld-link") == 0) {
        fci_status_t link_rc = FCI_OK;
        if (try_exec_msvc_link(opts, argv, argc, parse_argv, parse_argc, tname,
                               t_total, &st_local, &link_rc, err)) {
            rsp_vec_free(&rsp_expanded);
            if (stats_out != NULL) *stats_out = st_local;
            return link_rc;
        }
        if (st_local.reason[0] == '\0') {
            (void)snprintf(st_local.reason, sizeof(st_local.reason),
                           "MSVC link not cacheable");
        }
        rsp_vec_free(&rsp_expanded);
        fci_status_t st = run_direct(argv, argc, &st_local.exit_code,
                                     &st_local.exec_ns, err);
        st_local.total_ns = fci_now_ns() - t_total;
        if (stats_out != NULL) *stats_out = st_local;
        return st;
    }
    if (strcmp(tname, "cl") == 0 &&
        msvc_cl_args_look_like_link(parse_argv, parse_argc)) {
        fci_status_t link_rc = FCI_OK;
        if (try_exec_msvc_cl_link(opts, argv, argc, parse_argv, parse_argc,
                                  t_total, &st_local, &link_rc, err)) {
            rsp_vec_free(&rsp_expanded);
            if (stats_out != NULL) *stats_out = st_local;
            return link_rc;
        }
        if (st_local.reason[0] == '\0') {
            (void)snprintf(st_local.reason, sizeof(st_local.reason),
                           "MSVC link not cacheable");
        }
        rsp_vec_free(&rsp_expanded);
        fci_status_t st = run_direct(argv, argc, &st_local.exit_code,
                                     &st_local.exec_ns, err);
        st_local.total_ns = fci_now_ns() - t_total;
        if (stats_out != NULL) *stats_out = st_local;
        return st;
    }

    fci_status_t lang_rc = FCI_OK;
    if (strcmp(tname, "rustc") == 0) {
        if (try_exec_rustc(opts, parse_argv, parse_argc, argv, argc, t_total,
                           &st_local, &lang_rc, err)) {
            rsp_vec_free(&rsp_expanded);
            if (stats_out != NULL) *stats_out = st_local;
            return lang_rc;
        }
        rsp_vec_free(&rsp_expanded);
        fci_status_t st = run_direct(argv, argc, &st_local.exit_code, &st_local.exec_ns, err);
        st_local.total_ns = fci_now_ns() - t_total;
        if (stats_out != NULL) *stats_out = st_local;
        return st;
    }
    if (strcmp(tname, "zig") == 0 && parse_argc >= 2U) {
        if (strcmp(parse_argv[1], "build-obj") == 0 || strcmp(parse_argv[1], "build-lib") == 0 ||
            strcmp(parse_argv[1], "build-exe") == 0) {
            if (try_exec_simple_lang(opts, parse_argv, parse_argc, argv, argc,
                                     FCI_LANG_ZIG, "zig", ".zig",
                                     t_total, &st_local, &lang_rc, err)) {
                rsp_vec_free(&rsp_expanded);
                if (stats_out != NULL) *stats_out = st_local;
                return lang_rc;
            }
            rsp_vec_free(&rsp_expanded);
            fci_status_t st = run_direct(argv, argc, &st_local.exit_code, &st_local.exec_ns, err);
            st_local.total_ns = fci_now_ns() - t_total;
            if (stats_out != NULL) *stats_out = st_local;
            return st;
        }
        /* `zig cc` / `zig c++` fall through to C/C++ caching below with arg offset */
    }
    if (strcmp(tname, "swiftc") == 0) {
        if (try_exec_simple_lang(opts, parse_argv, parse_argc, argv, argc,
                                 FCI_LANG_SWIFT, "swiftc", ".swift",
                                 t_total, &st_local, &lang_rc, err)) {
            rsp_vec_free(&rsp_expanded);
            if (stats_out != NULL) *stats_out = st_local;
            return lang_rc;
        }
        rsp_vec_free(&rsp_expanded);
        fci_status_t st = run_direct(argv, argc, &st_local.exit_code, &st_local.exec_ns, err);
        st_local.total_ns = fci_now_ns() - t_total;
        if (stats_out != NULL) *stats_out = st_local;
        return st;
    }
    if (strcmp(tname, "esbuild") == 0) {
        if (try_exec_simple_lang(opts, parse_argv, parse_argc, argv, argc,
                                 FCI_LANG_JS, "esbuild", NULL,
                                 t_total, &st_local, &lang_rc, err)) {
            rsp_vec_free(&rsp_expanded);
            if (stats_out != NULL) *stats_out = st_local;
            return lang_rc;
        }
        rsp_vec_free(&rsp_expanded);
        fci_status_t st = run_direct(argv, argc, &st_local.exit_code, &st_local.exec_ns, err);
        st_local.total_ns = fci_now_ns() - t_total;
        if (stats_out != NULL) *stats_out = st_local;
        return st;
    }

    /* ---- C / C++ / ObjC / CUDA / ASM compiler cache (`gcc`, `clang`, `cl`, `zig cc`, ...) ---- */
    bool        is_msvc       = (strcmp(tname, "cl") == 0 || strcmp(tname, "clang-cl") == 0);
    bool        cpp_driver    = cc_is_cpp_driver(tname, parse_argv, parse_argc);
    bool        compile_only  = false;
    bool        bail          = false;
    bool        no_std_inc    = false;
    bool        no_std_inc_pp = false;
    const char *src_file      = NULL;
    const char *obj_file      = NULL;
    const char *positional_candidate = NULL;
    bool        src_from_hook_candidate = false;
    bool        hook_env_present = false;
    {
        const char *hfile = fci_getenv("FASTCI_HOOKS_FILE");
        const char *hname = fci_getenv("FASTCI_DEP_HOOK");
        hook_env_present = (hfile != NULL && hfile[0] != '\0') ||
                           (hname != NULL && hname[0] != '\0');
    }
    char        implicit_obj[FCI_MAX_PATH];
    char        implicit_dep[FCI_MAX_PATH];
    const char *dep_file      = NULL;
    const char *mj_file       = NULL;
    bool        wants_dep     = false;
    bool        user_has_mmd  = false;
    bool        show_includes = false;

    enum { CC_STACK_ARGS = 64U };
    const char  *stack_argbuf[7U * CC_STACK_ARGS];
    const char **heap_argbuf = NULL;
    const char **arg_base    = stack_argbuf;
    size_t       arg_stride  = (size_t)CC_STACK_ARGS;
    if (parse_argc + 1U > (size_t)CC_STACK_ARGS) {
        if (parse_argc >= (SIZE_MAX / 7U) - 1U) {
            rsp_vec_free(&rsp_expanded);
            return fci_err_set(err, FCI_ERR_NOMEM, "too many compiler arguments");
        }
        arg_stride  = parse_argc + 1U;
        heap_argbuf = (const char **)calloc(7U * arg_stride, sizeof(const char *));
        if (heap_argbuf == NULL) {
            rsp_vec_free(&rsp_expanded);
            return fci_err_set(err, FCI_ERR_NOMEM, "OOM parsing compiler arguments");
        }
        arg_base = heap_argbuf;
    }

    const char **iquote_dirs     = arg_base + 0U * arg_stride;
    size_t       iquote_count    = 0;
    const char **i_dirs          = arg_base + 1U * arg_stride;
    size_t       i_count         = 0;
    const char **isystem_dirs    = arg_base + 2U * arg_stride;
    size_t       isystem_count   = 0;
    const char **idirafter_dirs  = arg_base + 3U * arg_stride;
    size_t       idirafter_count = 0;
    const char **ext_i_dirs      = arg_base + 4U * arg_stride;
    size_t       ext_i_count     = 0;
    const char **forced_incs     = arg_base + 5U * arg_stride;
    size_t       forced_count    = 0;
    const char **norm_flags      = arg_base + 6U * arg_stride;
    size_t       flag_count      = 0;

    cc_dir_vec_t     scan_dirs;
    memset(&scan_dirs, 0, sizeof(scan_dirs));
    fci_statcache_t *sc = NULL;

    size_t arg_start = 1U;
    if (strcmp(tname, "zig") == 0 && parse_argc >= 2U &&
        (strcmp(parse_argv[1], "cc") == 0 || strcmp(parse_argv[1], "c++") == 0)) {
        norm_flags[flag_count++] = parse_argv[1];
        arg_start                = 2U;
    }

    const char *bail_arg = NULL; /* the argument that made the call uncacheable */
    fci_lang_t  x_lang_override = FCI_LANG_AUTO;
    cc_dialect_t x_dialect_override = CC_DIALECT_C;
    bool         has_x_dialect      = false;
    for (size_t i = arg_start; i < parse_argc && !bail; ++i) {
        const char *a      = parse_argv[i];
        const char *wp_dep = NULL;
        bool        wp_mmd = false;
        bail_arg           = a;
        if (strcmp(a, "-c") == 0 || (is_msvc && strcmp(a, "/c") == 0)) {
            compile_only             = true;
            norm_flags[flag_count++] = a;
        } else if (!is_msvc && strcmp(a, "-x") == 0) {
            if (i + 1U >= parse_argc) { bail = true; break; }
            const char *xl = parse_argv[++i];
            norm_flags[flag_count++] = a;
            norm_flags[flag_count++] = xl;
            if (strcmp(xl, "c") == 0 || strcmp(xl, "objective-c") == 0 ||
                strcmp(xl, "c++") == 0 || strcmp(xl, "objective-c++") == 0) {
                /* One scanner covers C, C++, Objective-C and Objective-C++. */
                x_lang_override = FCI_LANG_C;
                has_x_dialect   = true;
                if (strcmp(xl, "c") == 0) {
                    x_dialect_override = CC_DIALECT_C;
                } else if (strcmp(xl, "c++") == 0) {
                    x_dialect_override = CC_DIALECT_CPP;
                } else if (strcmp(xl, "objective-c") == 0) {
                    x_dialect_override = CC_DIALECT_OBJC;
                } else {
                    x_dialect_override = CC_DIALECT_OBJCPP;
                }
            } else if (strcmp(xl, "assembler-with-cpp") == 0) {
                x_lang_override = FCI_LANG_ASM;
                has_x_dialect   = false;
            } else if (strcmp(xl, "none") == 0) {
                x_lang_override = FCI_LANG_AUTO;
                has_x_dialect   = false;
            } else {
                bail = true;
            }
        } else if (!is_msvc && cc_parse_wp_depfile(a, &wp_dep, &wp_mmd)) {
            wants_dep                = true;
            dep_file                 = wp_dep;
            if (wp_mmd) {
                user_has_mmd = true;
            }
            norm_flags[flag_count++] = wp_mmd ? "-MMD" : "-MD";
        } else if (strcmp(a, "-E") == 0 || strcmp(a, "-M") == 0 || strcmp(a, "-MM") == 0 ||
                   strcmp(a, "-S") == 0 ||
                   (strncmp(a, "-x", 2U) == 0 && a[2] != '\0') || strcmp(a, "-") == 0 ||
                   strcmp(a, "-fsyntax-only") == 0 ||
                   (is_msvc && (cc_ascii_ieq(a, "/Zs") || cc_ascii_ieq(a, "-Zs"))) ||
                   strcmp(a, "-I-") == 0 ||
                   /* Verbose driver output names the compiler's own install paths (build
                    * systems such as CMake parse it for the implicit include directories),
                    * so it must come from this compiler, never from a cached run. */
                   strcmp(a, "-v") == 0 || strcmp(a, "-###") == 0 || strcmp(a, "--verbose") == 0 ||
                   strcmp(a, "-march=native") == 0 || strcmp(a, "-mcpu=native") == 0 ||
                   strcmp(a, "-mtune=native") == 0 ||
                   /* External assembler driver path: keep the toolset probe in
                    * the key by refusing the integrated-assembler fast path. */
                   strcmp(a, "-fno-integrated-as") == 0 ||
                   strcmp(a, "-no-integrated-as") == 0 ||
                   strcmp(a, "-include-pch") == 0 || strcmp(a, "-include-pth") == 0 ||
                   strncmp(a, "-include-pch=", 13U) == 0 || strncmp(a, "-include-pth=", 13U) == 0 ||
                   strcmp(a, "-ftest-coverage") == 0 || strcmp(a, "--coverage") == 0 ||
                   strcmp(a, "-fprofile-generate") == 0 || strcmp(a, "-fprofile-use") == 0 ||
                   cc_flag_reads_unmodeled_file(a) ||
                   cc_module_translation(a, is_msvc) ||
                   cc_unmodeled_include_flag(a) ||
                   cc_xclang_reads_file(a, i + 1U < parse_argc ? parse_argv[i + 1U] : NULL) ||
                   cc_wp_passthrough_reads_files(a) ||
                   cc_asm_passthrough_reads_files(a) ||
                   (is_msvc && (strcmp(a, "/P") == 0 || strcmp(a, "/E") == 0 ||
                                strcmp(a, "/Zi") == 0 || strcmp(a, "/ZI") == 0 ||
                                strcmp(a, "-Zi") == 0 || strcmp(a, "-ZI") == 0 ||
                                strncmp(a, "/Yu", 3U) == 0 || strncmp(a, "-Yu", 3U) == 0 ||
                                strncmp(a, "/Yc", 3U) == 0 || strncmp(a, "-Yc", 3U) == 0 ||
                                cc_ascii_istarts(a, "/clang:") ||
                                cc_ascii_istarts(a, "-clang:") ||
                                cc_ascii_istarts(a, "/dynamicdeopt") ||
                                cc_ascii_istarts(a, "-dynamicdeopt")))) {
            bail = true;
        } else if (strcmp(a, "-gsplit-dwarf") == 0 ||
                   strncmp(a, "-gsplit-dwarf=", 14U) == 0 ||
                   strcmp(a, "-save-temps") == 0 ||
                   strncmp(a, "-save-temps=", 12U) == 0 ||
                   strcmp(a, "-ftime-trace") == 0 ||
                   strncmp(a, "-ftime-trace=", 13U) == 0 ||
                   strcmp(a, "-fstack-usage") == 0 ||
                   strcmp(a, "-fcallgraph-info") == 0 ||
                   strncmp(a, "-fcallgraph-info=", 17U) == 0 ||
                   strcmp(a, "-fprofile-arcs") == 0 ||
                   strcmp(a, "-ftest-coverage") == 0 ||
                   strcmp(a, "--coverage") == 0 ||
                   strcmp(a, "-fprofile-generate") == 0 ||
                   strncmp(a, "-fprofile-generate=", 19U) == 0 ||
                   strcmp(a, "-fcs-profile-generate") == 0 ||
                   strncmp(a, "-fcs-profile-generate=", 23U) == 0 ||
                   strcmp(a, "-fprofile-instr-generate") == 0 ||
                   strncmp(a, "-fprofile-instr-generate=", 25U) == 0 ||
                   strcmp(a, "-fcoverage-mapping") == 0 ||
                   strcmp(a, "-fsave-optimization-record") == 0 ||
                   strncmp(a, "-fsave-optimization-record=", 27U) == 0 ||
                   strcmp(a, "-foptimization-record-file") == 0 ||
                   strncmp(a, "-foptimization-record-file=", 27U) == 0 ||
                   strncmp(a, "-fdump-", 7U) == 0 ||
                   (is_msvc &&
                     (strncmp(a, "/Fa", 3U) == 0 || strncmp(a, "-Fa", 3U) == 0 ||
                     strncmp(a, "/FA", 3U) == 0 || strncmp(a, "-FA", 3U) == 0 ||
                     strncmp(a, "/FR", 3U) == 0 || strncmp(a, "-FR", 3U) == 0 ||
                     strncmp(a, "/Fr", 3U) == 0 || strncmp(a, "-Fr", 3U) == 0 ||
                     cc_ascii_istarts(a, "/analyze") || cc_ascii_istarts(a, "-analyze") ||
                     cc_ascii_ieq(a, "/doc") || cc_ascii_ieq(a, "-doc") ||
                     cc_ascii_istarts(a, "/sourceDependencies") ||
                     cc_ascii_istarts(a, "-sourceDependencies")))) {
            /* These flags create side outputs that are not part of the cached
             * object/depfile/MJ set. Compile directly until they are modeled. */
            bail = true;
        } else if (strcmp(a, "-include") == 0 || strcmp(a, "--include") == 0 ||
                   strcmp(a, "-imacros") == 0 || strcmp(a, "--imacros") == 0) {
            if (i + 1U >= parse_argc) { bail = true; break; }
            const char *finc             = parse_argv[++i];
            forced_incs[forced_count++]  = finc;
            norm_flags[flag_count++]     = a;
            norm_flags[flag_count++]     = finc;
        } else if ((strncmp(a, "--include=", 10U) == 0 || strncmp(a, "--imacros=", 10U) == 0) &&
                   a[10] != '\0') {
            forced_incs[forced_count++]  = a + 10;
            norm_flags[flag_count++]     = a;
        } else if (is_msvc && (strcmp(a, "/FI") == 0 || strcmp(a, "-FI") == 0)) {
            if (i + 1U >= parse_argc) { bail = true; break; }
            const char *finc             = parse_argv[++i];
            forced_incs[forced_count++]  = finc;
            norm_flags[flag_count++]     = a;
            norm_flags[flag_count++]     = finc;
        } else if (is_msvc && (strncmp(a, "/FI", 3U) == 0 || strncmp(a, "-FI", 3U) == 0) &&
                   a[3] != '\0') {
            forced_incs[forced_count++]  = a + 3;
            norm_flags[flag_count++]     = a;
        } else if (!is_msvc && strcmp(a, "-nostdinc") == 0) {
            no_std_inc               = true;
            norm_flags[flag_count++] = a;
        } else if (!is_msvc && strcmp(a, "-nostdinc++") == 0) {
            no_std_inc_pp            = true;
            norm_flags[flag_count++] = a;
        } else if (is_msvc && (strcmp(a, "/X") == 0 || strcmp(a, "-X") == 0)) {
            no_std_inc               = true;
            norm_flags[flag_count++] = a;
        } else if (is_msvc && (cc_ascii_ieq(a, "/showIncludes") || cc_ascii_ieq(a, "-showIncludes"))) {
            show_includes            = true;
            norm_flags[flag_count++] = a;
        } else if (strcmp(a, "-o") == 0) {
            if (i + 1U >= parse_argc) { bail = true; break; }
            obj_file = parse_argv[++i];
        } else if (strncmp(a, "-o", 2U) == 0 && a[2] != '\0') {
            obj_file = a + 2;
        } else if (is_msvc && (strncmp(a, "/Fo:", 4U) == 0 || strncmp(a, "-Fo:", 4U) == 0) && a[4] != '\0') {
            obj_file = a + 4;
        } else if (is_msvc && (strncmp(a, "/Fo", 3U) == 0 || strncmp(a, "-Fo", 3U) == 0) && a[3] != '\0') {
            obj_file = a + 3;
        } else if (strcmp(a, "-MJ") == 0) {
            if (i + 1U >= parse_argc) { bail = true; break; }
            mj_file                  = parse_argv[++i];
            if (mj_file[0] == '\0') { bail = true; break; }
            norm_flags[flag_count++] = a;
            norm_flags[flag_count++] = mj_file;
        } else if (strncmp(a, "-MJ", 3U) == 0 && a[3] != '\0') {
            mj_file                  = a + 3;
            norm_flags[flag_count++] = a;
        } else if (strcmp(a, "-I") == 0 || (is_msvc && strcmp(a, "/I") == 0)) {
            if (i + 1U >= parse_argc) { bail = true; break; }
            const char *dir          = parse_argv[++i];
            i_dirs[i_count++]        = dir;
            norm_flags[flag_count++] = a;
            norm_flags[flag_count++] = dir;
        } else if (strncmp(a, "-I", 2U) == 0 && a[2] != '\0') {
            i_dirs[i_count++]        = a + 2;
            norm_flags[flag_count++] = a;
        } else if (is_msvc && strncmp(a, "/I", 2U) == 0 && a[2] != '\0') {
            i_dirs[i_count++]        = a + 2;
            norm_flags[flag_count++] = a;
        } else if (strcmp(a, "-F") == 0 || strcmp(a, "-iframework") == 0) {
            if (i + 1U >= parse_argc) { bail = true; break; }
            const char *dir          = parse_argv[++i];
            i_dirs[i_count++]        = dir;
            norm_flags[flag_count++] = a;
            norm_flags[flag_count++] = dir;
        } else if (strncmp(a, "-F", 2U) == 0 && a[2] != '\0') {
            i_dirs[i_count++]        = a + 2;
            norm_flags[flag_count++] = a;
        } else if (strncmp(a, "-iframework=", 12U) == 0 && a[12] != '\0') {
            i_dirs[i_count++]        = a + 12;
            norm_flags[flag_count++] = a;
        } else if (strcmp(a, "-iquote") == 0) {
            if (i + 1U >= parse_argc) { bail = true; break; }
            const char *dir              = parse_argv[++i];
            iquote_dirs[iquote_count++]  = dir;
            norm_flags[flag_count++]     = a;
            norm_flags[flag_count++]     = dir;
        } else if (strncmp(a, "-iquote", 7U) == 0 && a[7] != '\0') {
            iquote_dirs[iquote_count++] = a + 7;
            norm_flags[flag_count++]    = a;
        } else if (strcmp(a, "-isystem") == 0) {
            if (i + 1U >= parse_argc) { bail = true; break; }
            const char *dir                = parse_argv[++i];
            isystem_dirs[isystem_count++]  = dir;
            norm_flags[flag_count++]       = a;
            norm_flags[flag_count++]       = dir;
        } else if (strncmp(a, "-isystem", 8U) == 0 && a[8] != '\0') {
            isystem_dirs[isystem_count++] = a + 8;
            norm_flags[flag_count++]      = a;
        } else if (strcmp(a, "-idirafter") == 0) {
            if (i + 1U >= parse_argc) { bail = true; break; }
            const char *dir                    = parse_argv[++i];
            idirafter_dirs[idirafter_count++]  = dir;
            norm_flags[flag_count++]           = a;
            norm_flags[flag_count++]           = dir;
        } else if (strncmp(a, "-idirafter", 10U) == 0 && a[10] != '\0') {
            idirafter_dirs[idirafter_count++] = a + 10;
            norm_flags[flag_count++]          = a;
        } else if (is_msvc && (cc_ascii_ieq(a, "/external:I") || cc_ascii_ieq(a, "-external:I"))) {
            if (i + 1U >= parse_argc) { bail = true; break; }
            const char *dir            = parse_argv[++i];
            ext_i_dirs[ext_i_count++]  = dir;
            norm_flags[flag_count++]   = a;
            norm_flags[flag_count++]   = dir;
        } else if (is_msvc && (cc_ascii_istarts(a, "/external:I") || cc_ascii_istarts(a, "-external:I")) &&
                   a[11] != '\0') {
            ext_i_dirs[ext_i_count++] = a + 11;
            norm_flags[flag_count++]  = a;
        } else if (!is_msvc && (strcmp(a, "-MD") == 0 || strcmp(a, "-MMD") == 0)) {
            wants_dep                = true;
            if (strcmp(a, "-MMD") == 0) {
                user_has_mmd = true;
            }
            norm_flags[flag_count++] = a;
        } else if (!is_msvc && strcmp(a, "-MF") == 0) {
            if (i + 1U >= parse_argc) { bail = true; break; }
            dep_file  = parse_argv[++i];
            wants_dep = true;
        } else if (!is_msvc && strncmp(a, "-MF", 3U) == 0 && a[3] != '\0') {
            dep_file  = a + 3;
            wants_dep = true;
        } else if (!is_msvc && (strcmp(a, "-MT") == 0 || strcmp(a, "-MQ") == 0)) {
            if (i + 1U >= parse_argc) { bail = true; break; }
            norm_flags[flag_count++] = a;
            norm_flags[flag_count++] = parse_argv[++i];
        } else if (a[0] == '-' || (a[0] == '/' && a[1] != '\0' && !fci_file_exists(a))) {
            norm_flags[flag_count++] = a;
        } else if (has_c_source_ext(a)) {
            if (src_file != NULL) {
                bail = true;
            } else {
                src_file = a;
            }
        } else {
            if (hook_env_present && positional_candidate == NULL) {
                positional_candidate = a;
            }
            norm_flags[flag_count++] = a;
        }
    }

    /* With an external dep hook configured, allow an otherwise unrecognised
     * source extension to flow into the hook-only cache path. If no hook
     * matches, the normal "no recognised source file" bail still applies. */
    if (!bail && hook_env_present && compile_only && src_file == NULL &&
        obj_file != NULL && positional_candidate != NULL &&
        !has_c_source_ext(positional_candidate) &&
        !link_input_ext(positional_candidate)) {
        src_file = positional_candidate;
        src_from_hook_candidate = true;
    }

    /* cl accepts /Fo<directory>\ and writes <directory>\<source>.obj. MSBuild's
     * ObjectFileName is commonly $(IntDir), i.e. a trailing-backslash
     * directory, so deriving the real object keeps Visual Studio projects
     * cacheable instead of treating the directory as an output artifact. */
    if (is_msvc && !bail && obj_file != NULL && obj_file[0] != '\0' &&
        src_file != NULL) {
        size_t olen = strlen(obj_file);
        if (olen > 0U && (obj_file[olen - 1U] == '\\' || obj_file[olen - 1U] == '/')) {
            const char *base = src_file;
            for (const char *p = src_file; *p != '\0'; ++p) {
                if (*p == '/' || *p == '\\') {
                    base = p + 1;
                }
            }
            size_t blen = strlen(base);
            size_t stem = 0U;
            for (size_t k = blen; k > 0U; --k) {
                if (base[k - 1U] == '.') {
                    stem = k - 1U;
                    break;
                }
            }
            if (stem == 0U) {
                stem = blen;
            }
            if (olen + 1U + stem + 5U <= sizeof(implicit_obj)) {
                memcpy(implicit_obj, obj_file, olen);
                memcpy(implicit_obj + olen, base, stem);
                memcpy(implicit_obj + olen + stem, ".obj", 5U);
                obj_file = implicit_obj;
            }
        }
    }

    /* Both gcc/clang and cl write the object into the current directory using
     * the source basename when -o is omitted. Derive it so the common
     * "cc -c foo.c" invocation is cacheable instead of falling back to
     * run_direct. The compiler itself is left untouched; only the expected
     * output path is recorded. */
    if (!bail && compile_only && obj_file == NULL && src_file != NULL) {
        const char *base = src_file;
        for (const char *p = src_file; *p != '\0'; ++p) {
            if (*p == '/' || *p == '\\') {
                base = p + 1;
            }
        }
        size_t blen = strlen(base);
        size_t stem = 0U;
        for (size_t k = blen; k > 0U; --k) {
            if (base[k - 1U] == '.') {
                stem = k - 1U;
                break;
            }
        }
        if (stem == 0U) {
            stem = blen; /* no extension or dotfile: keep the whole name */
        }
        const char *ext  = is_msvc ? ".obj" : ".o";
        size_t      elen = strlen(ext);
        if (stem + elen + 1U <= sizeof(implicit_obj)) {
            memcpy(implicit_obj, base, stem);
            memcpy(implicit_obj + stem, ext, elen + 1U);
            obj_file = implicit_obj;
        }
    }

    /* -MD/-MMD without -MF derives the dependency file from the object path:
     * out/foo.o -> out/foo.d (gcc/clang). This is a common Makefile spelling
     * and the compiler writes it implicitly. */
    if (!bail && wants_dep && dep_file == NULL && obj_file != NULL) {
        size_t olen = strlen(obj_file);
        size_t off  = 0U;
        for (size_t k = 0U; k < olen; ++k) {
            if (obj_file[k] == '/' || obj_file[k] == '\\') {
                off = k + 1U;
            }
        }
        size_t stem = olen;
        for (size_t k = olen; k > off; --k) {
            if (obj_file[k - 1U] == '.') {
                stem = k - 1U;
                break;
            }
        }
        if (stem + 3U <= sizeof(implicit_dep)) {
            memcpy(implicit_dep, obj_file, stem);
            memcpy(implicit_dep + stem, ".d", 3U);
            dep_file = implicit_dep;
        }
    }

    /* Link steps reach this wrapper through CMAKE_<LANG>_LINKER_LAUNCHER.
     * Cache them before the compile-only gate below falls back to run_direct.
     * Exclude mixed compile+link commands (src_file != NULL). */
    if (!compile_only && !bail && obj_file != NULL && src_file == NULL) {
        fci_status_t link_rc = FCI_OK;
        if (try_exec_link(opts, argv, argc, parse_argv, parse_argc, tname, is_msvc,
                          t_total, &st_local, &link_rc, err)) {
            free(heap_argbuf);
            rsp_vec_free(&rsp_expanded);
            if (stats_out != NULL) {
                *stats_out = st_local;
            }
            return link_rc;
        }
    }

    if (bail) {
        (void)snprintf(st_local.reason, sizeof(st_local.reason), "flag %s",
                       bail_arg != NULL ? bail_arg : "?");
    } else if (!compile_only) {
        (void)snprintf(st_local.reason, sizeof(st_local.reason), "%s",
                       src_file != NULL   ? "compile and link in one call"
                       : obj_file != NULL ? "link not cacheable"
                                          : "not a compile (no -c)");
        bail = true;
    } else if (src_file == NULL) {
        (void)snprintf(st_local.reason, sizeof(st_local.reason), "no recognised source file");
        bail = true;
    } else if (obj_file == NULL) {
        (void)snprintf(st_local.reason, sizeof(st_local.reason), "no -o output");
        bail = true;
    } else if (wants_dep && dep_file == NULL) {
        (void)snprintf(st_local.reason, sizeof(st_local.reason), "-MD without a depfile path");
        bail = true;
    } else if (is_msvc && cc_msvc_cl_env()) {
        (void)snprintf(st_local.reason, sizeof(st_local.reason),
                       "MSVC CL/_CL_ environment options");
        bail = true;
    } else if (!is_msvc && (cc_env_nonempty("DEPENDENCIES_OUTPUT") ||
                            cc_env_nonempty("SUNPRO_DEPENDENCIES"))) {
        (void)snprintf(st_local.reason, sizeof(st_local.reason),
                       "DEPENDENCIES_OUTPUT side dep file");
        bail = true;
    } else if (strncmp(tname, "clang", 5U) == 0 &&
               (cc_env_nonempty("CLANG_CONFIG_FILE_SYSTEM_DIR") ||
                cc_env_nonempty("CLANG_CONFIG_FILE_USER_DIR"))) {
        /* Clang loads implicit flags from <driver>.cfg in these directories;
         * the file contents are not in the key, so never cache blindly. */
        (void)snprintf(st_local.reason, sizeof(st_local.reason),
                       "Clang config file directory");
        bail = true;
    } else if (cc_any_header_map(i_dirs, i_count) ||
               cc_any_header_map(iquote_dirs, iquote_count) ||
               cc_any_header_map(isystem_dirs, isystem_count) ||
               cc_any_header_map(idirafter_dirs, idirafter_count)) {
        (void)snprintf(st_local.reason, sizeof(st_local.reason),
                       "Clang header map (.hmap) include path");
        bail = true;
    } else if (argv_uses_time_macros(parse_argv, parse_argc)) {
        /* The object would embed the compile time: a cached copy is a different object. */
        (void)snprintf(st_local.reason, sizeof(st_local.reason),
                       "arguments use __DATE__/__TIME__");
        bail = true;
    }

    if (bail) {
        goto bail_direct;
    }

    const char *cdir = resolve_cache_dir(opts);
    fci_cas_t   cas;
    fci_err_t   cerr;
    fci_err_clear(&cerr);
    if (fci_cas_open(&cas, cdir, 1U, &cerr) != FCI_OK) {
        (void)snprintf(st_local.reason, sizeof(st_local.reason), "cache unavailable: %s", cerr.msg);
        goto bail_direct;
    }

    /* Resolve the compiler executable path and stat ONCE for implicit incdirs,
     * toolchain identity, and GCC sub-tool resolution. */
    cc_compiler_info_t cinfo;
    cc_compiler_info_resolve(parse_argv[0], &cinfo);

    /* `-x c++` / `-x objective-c` override the source extension for both the
     * implicit include-directory probe and the language include-path env var. */
    cc_dialect_t dialect_eff = (has_x_dialect) ? x_dialect_override
                                               : cc_detect_dialect(src_file, cpp_driver);
    bool cpp_dialect_eff = (dialect_eff == CC_DIALECT_CPP || dialect_eff == CC_DIALECT_OBJCPP);

    /* Assemble compiler-ordered include search directories including env vars:
     *   GCC/Clang: -I -> CPATH -> -isystem -> lang C*_INCLUDE_PATH -> compiler
     *              defaults -> -idirafter
     *   MSVC:      /I -> INCLUDE (unless /X) -> /external:I -> EXTERNAL_INCLUDE (unless /X) */
    bool dirs_ok = true;
    for (size_t i = 0; i < i_count && dirs_ok; ++i) {
        dirs_ok = cc_dir_vec_push_ref(&scan_dirs, i_dirs[i]);
    }
    if (is_msvc) {
        if (dirs_ok && !no_std_inc) {
            dirs_ok = cc_dir_vec_append_env(&scan_dirs, "INCLUDE", ';', false, true);
        }
        for (size_t i = 0; i < ext_i_count && dirs_ok; ++i) {
            dirs_ok = cc_dir_vec_push_ref(&scan_dirs, ext_i_dirs[i]);
        }
        if (dirs_ok && !no_std_inc) {
            dirs_ok = cc_dir_vec_append_env(&scan_dirs, "EXTERNAL_INCLUDE", ';', false, true);
        }
    } else {
#if defined(FCI_OS_WINDOWS)
        const char posix_sep = ';';
#else
        const char posix_sep = ':';
#endif
        if (dirs_ok) {
            dirs_ok = cc_dir_vec_append_env(&scan_dirs, "CPATH", posix_sep, true, false);
        }
        for (size_t i = 0; i < isystem_count && dirs_ok; ++i) {
            dirs_ok = cc_dir_vec_push_ref(&scan_dirs, isystem_dirs[i]);
        }
        if (dirs_ok && !no_std_inc) {
            if (dialect_eff == CC_DIALECT_C) {
                dirs_ok = cc_dir_vec_append_env(&scan_dirs, "C_INCLUDE_PATH", posix_sep, true, false);
            } else if (dialect_eff == CC_DIALECT_CPP && !no_std_inc_pp) {
                dirs_ok = cc_dir_vec_append_env(&scan_dirs, "CPLUS_INCLUDE_PATH", posix_sep, true, false);
            } else if (dialect_eff == CC_DIALECT_OBJC) {
                dirs_ok = cc_dir_vec_append_env(&scan_dirs, "OBJC_INCLUDE_PATH", posix_sep, true, false);
            } else if (dialect_eff == CC_DIALECT_OBJCPP && !no_std_inc_pp) {
                dirs_ok = cc_dir_vec_append_env(&scan_dirs, "OBJCPLUS_INCLUDE_PATH", posix_sep, true, false);
            }
        }
        if (dirs_ok && !no_std_inc) {
            cc_pathvec_t implicit_dirs;
            memset(&implicit_dirs, 0, sizeof(implicit_dirs));
            if (cc_implicit_incdirs(parse_argv, parse_argc, dialect_eff,
                                    cdir, &cinfo, &implicit_dirs)) {
                for (size_t i = 0U; i < implicit_dirs.count && dirs_ok; ++i) {
                    dirs_ok = cc_dir_vec_push_copy(&scan_dirs, implicit_dirs.items[i],
                                                   strlen(implicit_dirs.items[i]));
                }
            }
            cc_pathvec_free(&implicit_dirs);
        }
        for (size_t i = 0; i < idirafter_count && dirs_ok; ++i) {
            dirs_ok = cc_dir_vec_push_ref(&scan_dirs, idirafter_dirs[i]);
        }
    }

    if (!dirs_ok) {
        (void)snprintf(st_local.reason, sizeof(st_local.reason), "include path list too large");
        goto bail_direct;
    }

    const cc_search_dirs_t sdirs = { iquote_dirs, iquote_count,
                                     scan_dirs.items, scan_dirs.count };
    uint64_t t_scan = fci_now_ns();
    char     cwd[FCI_MAX_PATH];
    if (fci_getcwd(cwd, sizeof(cwd), NULL) != FCI_OK) {
        cwd[0] = '\0';
    }

    fci_statcache_verify_t vmode = resolve_verify_mode(opts);

    fci_lang_t src_lang = (x_lang_override != FCI_LANG_AUTO)
                              ? x_lang_override
                              : fci_lang_detect_ext(src_file);
    bool src_lang_unknown = (src_lang == FCI_LANG_AUTO);
    if (src_lang == FCI_LANG_AUTO) {
        src_lang = FCI_LANG_C;
    }

    /* Optional external dependency scanner hook (ccache config via
     * FASTCI_HOOKS_FILE / FASTCI_DEP_HOOK or language auto-selection).
     * Any hook failure/cacheable=false verdict fails closed to direct exec. */
    bool          hook_selected = false;
    fci_digest_t  hook_digest;
    size_t        hook_dep_count = 0U;
    memset(&hook_digest, 0, sizeof(hook_digest));
    if (hook_env_present) {
        fci_err_t    herr;
        fci_err_clear(&herr);
        fci_status_t hst = fci_hook_eval_ccache(cwd,
                                                (const char *const *)argv, argc,
                                                tname, src_file, obj_file, NULL,
                                                &hook_digest, &hook_selected,
                                                &hook_dep_count, &herr);
        if (hst != FCI_OK) {
            (void)snprintf(st_local.reason, sizeof(st_local.reason),
                           "dep hook: %s",
                           herr.msg[0] != '\0' ? herr.msg : fci_status_str(hst));
            goto bail_direct;
        }
        if (!hook_selected && src_from_hook_candidate) {
            (void)snprintf(st_local.reason, sizeof(st_local.reason),
                           "no recognised source file");
            goto bail_direct;
        }
    }

    /* Compute the compiler + flags + env prefix hash ONCE up front. Its digest
     * keys the dependency manifest (v2), and extending it with output/depfile
     * metadata plus `combined_dep_digest` yields `obj_key`. */
    fci_blake3_t prefix_h;
    fci_blake3_init(&prefix_h);
    hash_str(&prefix_h, "fastci-cc-v7");
    hash_str(&prefix_h, fci_os_host_name());
    hash_str(&prefix_h, FCI_ARCH_NAME);
    hash_str(&prefix_h, fci_os_arch_name());
    hash_compiler_identity_ex(&prefix_h, parse_argv[0], cdir, tname, &cinfo);
    hash_toolchain_overrides(&prefix_h, parse_argv, parse_argc);
    /* Clang compiles with its integrated cc1/assembler by default: all codegen
     * lives in the driver binary already fingerprinted above. Probing
     * `-print-search-dirs` only to find GCC cc1/as/ld names costs a full driver
     * spawn on every cold cache just to hash unrelated/absent binaries.
     * `-fno-integrated-as`/`-no-integrated-as` bail to direct execution, and link
     * steps still perform the full toolset probe. */
    const bool clang_integrated_compile =
        (!is_msvc && compile_only && cc_is_clang_driver_name(tname));
    if (!is_msvc && strcmp(tname, "zig") != 0 && !clang_integrated_compile) {
        cc_toolset_t ts;
        memset(&ts, 0, sizeof(ts));
        if (cc_toolset_get(parse_argv, parse_argc, cdir, &cinfo, &ts)) {
            cc_toolset_hash(&prefix_h, &ts);
        }
    }
    for (size_t i = 0; i < flag_count; ++i) {
        hash_str(&prefix_h, norm_flags[i]);
    }
    /* The main source path is used verbatim by __FILE__, so keep its spelling:
     * `unit.c` and `./unit.c` produce different objects. */
    hash_str(&prefix_h, "source");
    hash_str(&prefix_h, src_file != NULL ? src_file : "");
    if (cc_debug_info_requested(parse_argv, parse_argc, is_msvc)) {
        /* Debug info embeds the working directory (DW_AT_comp_dir). */
        hash_str(&prefix_h, "debug_cwd");
        hash_str(&prefix_h, cwd);
    }
    if (cc_records_command_line(parse_argv, parse_argc, is_msvc)) {
        /* The object stores the command line, -o included, as passed. */
        hash_str(&prefix_h, "record_cmdline");
        hash_str(&prefix_h, obj_file != NULL ? obj_file : "");
        hash_str(&prefix_h, cwd);
    }
    /* Hash compiler environment include-path inputs (distinguishing unset vs set) */
    static const char *const k_inc_env[] = {
        "CPATH",
        "C_INCLUDE_PATH",
        "CPLUS_INCLUDE_PATH",
        "OBJC_INCLUDE_PATH",
        "OBJCPLUS_INCLUDE_PATH",
        "INCLUDE",
        "EXTERNAL_INCLUDE"
    };
    for (size_t i = 0; i < sizeof(k_inc_env) / sizeof(k_inc_env[0]); ++i) {
        const char *ev      = fci_getenv(k_inc_env[i]);
        uint8_t     present = (ev != NULL) ? 1U : 0U;
        hash_str(&prefix_h, k_inc_env[i]);
        fci_blake3_update(&prefix_h, &present, 1U);
        if (ev != NULL) {
            hash_str(&prefix_h, ev);
        }
    }
    cc_hash_diag_and_codegen_env(&prefix_h);
    if (hook_selected) {
        hash_str(&prefix_h, "dep_hook");
        fci_blake3_update(&prefix_h, hook_digest.bytes, 32U);
    }

    fci_digest_t prefix_digest;
    fci_blake3_final(&prefix_h, &prefix_digest);

    if (dep_file != NULL) {
        /* The cached depfile embeds the requested object target. */
        hash_str(&prefix_h, "with_dep");
        hash_str(&prefix_h, obj_file != NULL ? obj_file : "");
        hash_str(&prefix_h, dep_file);
    }
    if (mj_file != NULL) {
        /* Clang's -MJ JSON embeds the output and working directory. */
        hash_str(&prefix_h, "with_mj");
        hash_str(&prefix_h, obj_file != NULL ? obj_file : "");
        hash_str(&prefix_h, mj_file);
        hash_str(&prefix_h, cwd);
    }

    const char *cc_outs[3];
    size_t      cc_out_count = 0U;
    cc_outs[cc_out_count++] = obj_file;
    if (dep_file != NULL) {
        cc_outs[cc_out_count++] = dep_file;
    }
    if (mj_file != NULL) {
        cc_outs[cc_out_count++] = mj_file;
    }

    /* Hook-only cache path for unsupported source languages/tools: the hook
     * supplies the full dependency set (validated/hashed above) and the tool
     * writes the declared output(s) (-o / /Fo plus any requested depfile/MJ). */
    if (hook_selected && src_lang_unknown && src_file != NULL && obj_file != NULL) {
        fci_blake3_t hh = prefix_h;
        hash_str(&hh, "hook_lang");
        hash_str(&hh, src_file);
        fci_digest_t src_dig;
        fci_err_t    serr;
        fci_err_clear(&serr);
        fci_status_t sst = fci_blake3_file(src_file, &src_dig, NULL, &serr);
        if (sst != FCI_OK) {
            (void)snprintf(st_local.reason, sizeof(st_local.reason),
                           "dep hook source hash: %s",
                           serr.msg[0] != '\0' ? serr.msg : fci_status_str(sst));
            goto bail_direct;
        }
        fci_blake3_update(&hh, src_dig.bytes, 32U);
        fci_digest_t obj_key;
        fci_blake3_final(&hh, &obj_key);
        st_local.scan_ns        = fci_now_ns() - t_scan;
        st_local.headers_hashed = hook_dep_count;
        st_local.cacheable      = true;
        cc_dir_vec_free(&scan_dirs);
        free(heap_argbuf);
        rsp_vec_free(&rsp_expanded);
        fci_status_t hrc = exec_with_blob_cache(opts, argv, argc, "hook", src_file,
                                                cc_outs, cc_out_count, NULL, false, true,
                                                &obj_key, &cas, t_total, &st_local,
                                                err);
        if (stats_out != NULL) {
            *stats_out = st_local;
        }
        return hrc;
    }

    fci_digest_t man_key;
    char         man_path[FCI_MAX_PATH + 96U];
    man_path[0] = '\0';
    cc_dep_manifest_key(&prefix_digest, src_lang, is_msvc, no_std_inc, no_std_inc_pp,
                        cpp_dialect_eff, cwd, src_file,
                        iquote_dirs, iquote_count,
                        scan_dirs.items, scan_dirs.count,
                        forced_incs, forced_count,
                        &man_key);
    bool have_man_path = cc_dep_manifest_path(cdir, &man_key, man_path, sizeof(man_path));

    fci_digest_t combined_dep_digest;
    memset(&combined_dep_digest, 0, sizeof(combined_dep_digest));
    size_t         man_files = 0U;
    fci_str_list_t stale_files;
    memset(&stale_files, 0, sizeof(stale_files));
    bool manifest_hit = have_man_path &&
                        !fci_path_has_parent_ref(man_path) &&
                        cc_dep_manifest_try_hit(man_path, vmode,
                                                cc_outs, cc_out_count,
                                                &combined_dep_digest, &man_files,
                                                &stale_files);

    /* Path A: Local dependency manifest hit (<0.5 ms warm path). */
    if (manifest_hit) {
        fci_str_list_free(&stale_files);
        st_local.scan_ns        = fci_now_ns() - t_scan;
        st_local.headers_hashed = man_files;
        st_local.cacheable      = true;

        fci_blake3_update(&prefix_h, combined_dep_digest.bytes, 32U);
        fci_digest_t obj_key;
        fci_blake3_final(&prefix_h, &obj_key);

        cc_dir_vec_free(&scan_dirs);
        free(heap_argbuf);
        fci_status_t st = exec_with_blob_cache(opts, argv, argc, "cc", src_file,
                                               cc_outs, cc_out_count, NULL,
                                               show_includes, true, &obj_key,
                                               &cas, t_total, &st_local, err);
        rsp_vec_free(&rsp_expanded);
        if (stats_out != NULL) *stats_out = st_local;
        return st;
    }

    /* Path B: Assembly (.s/.S) and distributed pre-dispatch still need a pre-compile
     * dependency scan (GAS .include/.incbin is not emitted by -MD, and distributed
     * workers need obj_key before remote dispatch). */
    bool dist_enabled = (cc_out_count == 1U && !show_includes &&
                         cc_dist_is_configured(opts, parse_argv[0]));
    if (src_lang == FCI_LANG_ASM || dist_enabled) {
        fci_str_list_free(&stale_files);
        char scpath[FCI_MAX_PATH];
        if (fci_path_join(scpath, sizeof(scpath), cdir, "statcache.bin") == FCI_OK) {
            sc = fci_statcache_open(scpath);
            if (sc != NULL) {
                fci_statcache_set_verify(sc, vmode);
            }
        }
        fci_dep_scan_c_opts_t copts;
        memset(&copts, 0, sizeof(copts));
        copts.quote_dirs                = iquote_dirs;
        copts.quote_dir_count           = iquote_count;
        copts.forced_includes           = forced_incs;
        copts.forced_include_count      = forced_count;
        copts.use_env_includes          = false;
        copts.use_msvc_env              = false;
        copts.msvc_forced_include_order = is_msvc;
        copts.msvc_includer_dirs        = is_msvc;
        copts.no_std_inc                = no_std_inc;
        copts.no_std_inc_pp             = no_std_inc_pp;
        copts.force_cpp                 = cpp_dialect_eff;

        const char           *entries[1] = {src_file};
        fci_dep_scan_result_t dres;
        fci_err_clear(&cerr);
        fci_status_t dst = fci_dep_scan_ex(src_lang, cwd, entries, 1U,
                                           scan_dirs.items, scan_dirs.count,
                                           &copts, sc, have_man_path, &dres, &cerr);
        st_local.scan_ns        = fci_now_ns() - t_scan;
        st_local.headers_hashed = dres.files_scanned;

        if (dst != FCI_OK) {
            fci_dep_scan_result_free(&dres);
            if (src_lang != FCI_LANG_ASM) {
                goto path_c_compiler_exact;
            }
            (void)snprintf(st_local.reason, sizeof(st_local.reason), "dependency scan: %s", cerr.msg);
            goto bail_direct;
        }

        const char *bail_reason = NULL;
        if (src_lang == FCI_LANG_ASM && dres.unresolved_asm_include) {
            bail_reason = "unresolved assembly include";
        } else if (dres.has_opaque_dep) {
            bail_reason = "opaque dependency scan";
        } else if (dres.has_asm_file_directive) {
            bail_reason = "inline assembly reads files";
        } else if (is_msvc && dres.has_import_directive) {
            bail_reason = "MSVC #import side outputs";
        } else if (dres.has_time_macros) {
            bail_reason = "source or included header uses __DATE__/__TIME__";
        }
        if (bail_reason != NULL) {
            fci_dep_scan_result_free(&dres);
            (void)snprintf(st_local.reason, sizeof(st_local.reason), "%s", bail_reason);
            goto bail_direct;
        }

        if (dres.has_computed_include && src_lang != FCI_LANG_ASM) {
            /* Computed #include on a distributed build: fall through to local
             * compiler-exact depfile discovery rather than guessing macros. */
            fci_dep_scan_result_free(&dres);
            goto path_c_compiler_exact;
        }

        fci_remote_cas_t *rc_man = open_remote_cas_if_configured(opts);
        if (have_man_path && dres.resolved_files.count == dres.files_scanned) {
            bool man_saved = cc_dep_manifest_save_files(
                man_path, cwd, src_file, obj_file, dep_file,
                iquote_dirs, iquote_count,
                scan_dirs.items, scan_dirs.count,
                &dres.resolved_files, &dres.combined_digest,
                cc_outs, cc_out_count, sc);
            if (rc_man != NULL && man_saved) {
                cc_remote_push_manifest(rc_man, &cas, &man_key, man_path);
            }
        }
        fci_remote_cas_close(rc_man);
        if (sc != NULL) {
            (void)fci_statcache_flush(sc, NULL);
            fci_statcache_close(sc);
            sc = NULL;
        }
        combined_dep_digest = dres.combined_digest;
        fci_dep_scan_result_free(&dres);

        st_local.cacheable = true;
        fci_blake3_update(&prefix_h, combined_dep_digest.bytes, 32U);
        fci_digest_t obj_key;
        fci_blake3_final(&prefix_h, &obj_key);

        cc_dir_vec_free(&scan_dirs);
        free(heap_argbuf);
        fci_status_t st = exec_with_blob_cache(opts, argv, argc, "cc", src_file,
                                               cc_outs, cc_out_count, NULL,
                                               show_includes, true, &obj_key,
                                               &cas, t_total, &st_local, err);
        rsp_vec_free(&rsp_expanded);
        if (stats_out != NULL) *stats_out = st_local;
        return st;
    }

path_c_compiler_exact:;
    /* Path C: Compiler-exact dependency discovery for C/C++/ObjC/ObjC++.
     * Zero hand-rolled #include parsing on the cold compile path:
     *   1. When Remote CAS is configured, fetch & validate a remote manifest
     *      for 0-spawn remote cache hits on cold local caches.
     *   2. Otherwise run the real compiler ONCE (with -MD -MF on GCC/Clang or
     *      /showIncludes on MSVC), parse its exact dependency list, verify
     *      cached safety bits, store outputs + manifest into CAS. */
    fci_remote_cas_t *rc = open_remote_cas_if_configured(opts);
    if (sc == NULL) {
        char scpath[FCI_MAX_PATH];
        if (fci_path_join(scpath, sizeof(scpath), cdir, "statcache.bin") == FCI_OK) {
            sc = fci_statcache_open(scpath);
            if (sc != NULL) {
                fci_statcache_set_verify(sc, vmode);
            }
        }
    }

    /* Path A2 (Tier 2 local manifest content fallback): all watched dirs had no
     * shadow headers, only file metadata (mtime/inode) changed (e.g. git checkout,
     * cmake reconfigure, clean copytree). Re-hash listed files via BLAKE3-256 and
     * check local/remote CAS with zero compiler spawns. */
    const bool had_stale_files = (stale_files.count > 0U);
    if (stale_files.count > 0U) {
        fci_digest_t stale_comb;
        const char  *stale_bail = NULL;
        if (cc_hash_dep_files_and_check_safety(&stale_files, cwd, is_msvc, &sdirs, sc, 0U,
                                               &stale_comb, &stale_bail, NULL) &&
            stale_bail == NULL) {
            fci_blake3_t sh = prefix_h;
            fci_blake3_update(&sh, stale_comb.bytes, 32U);
            fci_digest_t stale_obj_key;
            fci_blake3_final(&sh, &stale_obj_key);

            st_local.scan_ns        = fci_now_ns() - t_scan;
            st_local.headers_hashed = stale_files.count;
            if (cc_try_cache_hit_only(opts, argv, argc, src_file,
                                      cc_outs, cc_out_count,
                                      show_includes, true, &stale_obj_key,
                                      &cas, rc, t_total, &st_local)) {
                if (have_man_path) {
                    (void)cc_dep_manifest_save_files(
                        man_path, cwd, src_file, obj_file, dep_file,
                        iquote_dirs, iquote_count,
                        scan_dirs.items, scan_dirs.count,
                        &stale_files, &stale_comb,
                        cc_outs, cc_out_count, sc);
                }
                fci_str_list_free(&stale_files);
                fci_remote_cas_close(rc);
                if (sc != NULL) {
                    (void)fci_statcache_flush(sc, NULL);
                    fci_statcache_close(sc);
                    sc = NULL;
                }
                cc_dir_vec_free(&scan_dirs);
                free(heap_argbuf);
                rsp_vec_free(&rsp_expanded);
                if (stats_out != NULL) *stats_out = st_local;
                return FCI_OK;
            }
        }
        fci_str_list_free(&stale_files);
    }

    if (rc != NULL) {
        uint8_t *rem_man     = NULL;
        size_t   rem_man_len = 0U;
        if (cc_remote_fetch_manifest(rc, &cas, &man_key, &rem_man, &rem_man_len)) {
            fci_str_list_t rem_files;
            memset(&rem_files, 0, sizeof(rem_files));
            fci_digest_t rem_comb;
            if (cc_dep_manifest_try_remote_hit(rem_man, rem_man_len, cwd, is_msvc,
                                               cc_outs, cc_out_count, &sdirs,
                                               sc, &rem_comb, &rem_files)) {
                fci_blake3_t rh = prefix_h;
                fci_blake3_update(&rh, rem_comb.bytes, 32U);
                fci_digest_t rem_obj_key;
                fci_blake3_final(&rh, &rem_obj_key);

                st_local.scan_ns        = fci_now_ns() - t_scan;
                st_local.headers_hashed = rem_files.count;
                if (cc_try_cache_hit_only(opts, argv, argc, src_file,
                                          cc_outs, cc_out_count,
                                          show_includes, true, &rem_obj_key,
                                          &cas, rc, t_total, &st_local)) {
                    if (have_man_path) {
                        (void)cc_dep_manifest_save_files(
                            man_path, cwd, src_file, obj_file, dep_file,
                            iquote_dirs, iquote_count,
                            scan_dirs.items, scan_dirs.count,
                            &rem_files, &rem_comb,
                            cc_outs, cc_out_count, sc);
                    }
                    fci_str_list_free(&rem_files);
                    free(rem_man);
                    fci_remote_cas_close(rc);
                    if (sc != NULL) {
                        (void)fci_statcache_flush(sc, NULL);
                        fci_statcache_close(sc);
                        sc = NULL;
                    }
                    cc_dir_vec_free(&scan_dirs);
                    free(heap_argbuf);
                    rsp_vec_free(&rsp_expanded);
                    if (stats_out != NULL) *stats_out = st_local;
                    return FCI_OK;
                }
            }
            fci_str_list_free(&rem_files);
            free(rem_man);
        }
    }

    /* Path A3: the local manifest exists but a watched directory changed (a header
     * was added, moved or deleted near the include path). The object for the new
     * state may well be cached already (the change did not affect this source, or
     * the tree went back to an earlier state). Ask the compiler for the exact
     * dependency list with a preprocess-only run, build the same key the compile
     * path would, and serve a hit without compiling. On a miss, compile below.
     * Skipped for -MMD (its list deliberately omits system headers, so the key
     * would never match), when no manifest existed (a true first build), and
     * after a Tier-2 stale-file miss: the exact old dependency list was already
     * rehashed with current contents and missed, so (for the common incremental
     * source edit) a second compiler spawn just to rediscover the same includes
     * only delays the compile. Skipping it is a pure miss-path optimization:
     * a cache hit is never fabricated, and the fresh compile stores the new
     * manifest for later edits. The list omits files that were looked for and
     * not found; the key covers those through the existence fingerprint of
     * __has_include/__has_embed operands, and the probe gives up when an operand
     * could not be read. */
    if (!had_stale_files && have_man_path && !user_has_mmd && fci_file_exists(man_path)) {
        char probe_tmp[FCI_MAX_PATH];
        fci_str_list_t pdeps;
        memset(&pdeps, 0, sizeof(pdeps));
        const int64_t probe_wall_ns = (int64_t)fci_wall_time_ms() * 1000000LL;
        int64_t       probe_skew_ns = 0;
        fci_stat_t    probe_st;
        if (src_file != NULL && fci_stat(src_file, &probe_st) == FCI_OK &&
            probe_st.exists && probe_st.mtime_ns > probe_wall_ns) {
            probe_skew_ns = probe_st.mtime_ns - probe_wall_ns;
        }
        if (cc_outs[0] != NULL) {
            memset(&probe_st, 0, sizeof(probe_st));
            if (fci_stat(cc_outs[0], &probe_st) == FCI_OK && probe_st.exists &&
                probe_st.mtime_ns > probe_wall_ns) {
                int64_t s = probe_st.mtime_ns - probe_wall_ns;
                if (s > probe_skew_ns) probe_skew_ns = s;
            }
        }
        if (probe_skew_ns < 0) probe_skew_ns = 0;
        if (probe_skew_ns > CC_MAX_CLOCK_SKEW_NS) probe_skew_ns = CC_MAX_CLOCK_SKEW_NS;
        const uint64_t t_probe_start =
            (uint64_t)probe_wall_ns + 1000000ULL + (uint64_t)probe_skew_ns;
        bool probe_ok = is_msvc
            ? cc_run_msvc_pp_probe(parse_argv, parse_argc,
                                   strcmp(tname, "clang-cl") == 0, cdir, cwd, &pdeps)
            : (cc_make_tmp_dep_path(cdir, probe_tmp, sizeof(probe_tmp)) &&
               cc_run_m_probe(parse_argv, parse_argc, probe_tmp, cwd, &pdeps));
        const char  *probe_bail  = NULL;
        const char  *probe_stage = NULL;
        fci_digest_t probe_comb;
        bool         probe_exist_complete = false;
        if (probe_ok) {
            probe_ok = cc_complete_dep_list(&pdeps, cwd, src_file, is_msvc,
                                            iquote_dirs, iquote_count,
                                            scan_dirs.items, scan_dirs.count,
                                            forced_incs, forced_count,
                                            &probe_bail, &probe_stage) &&
                       probe_bail == NULL &&
                       cc_hash_dep_files_and_check_safety(&pdeps, cwd, is_msvc, &sdirs, sc,
                                                          t_probe_start,
                                                          &probe_comb, &probe_bail,
                                                          &probe_exist_complete) &&
                       probe_bail == NULL && probe_exist_complete;
        }
        if (probe_ok) {
            fci_blake3_t ph = prefix_h;
            fci_blake3_update(&ph, probe_comb.bytes, 32U);
            fci_digest_t probe_obj_key;
            fci_blake3_final(&ph, &probe_obj_key);
            st_local.scan_ns        = fci_now_ns() - t_scan;
            st_local.headers_hashed = pdeps.count;
            if (cc_try_cache_hit_only(opts, argv, argc, src_file,
                                      cc_outs, cc_out_count,
                                      show_includes, true, &probe_obj_key,
                                      &cas, rc, t_total, &st_local)) {
                (void)cc_dep_manifest_save_files(
                    man_path, cwd, src_file, obj_file, dep_file,
                    iquote_dirs, iquote_count,
                    scan_dirs.items, scan_dirs.count,
                    &pdeps, &probe_comb,
                    cc_outs, cc_out_count, sc);
                fci_str_list_free(&pdeps);
                fci_remote_cas_close(rc);
                if (sc != NULL) {
                    (void)fci_statcache_flush(sc, NULL);
                    fci_statcache_close(sc);
                    sc = NULL;
                }
                cc_dir_vec_free(&scan_dirs);
                free(heap_argbuf);
                rsp_vec_free(&rsp_expanded);
                if (stats_out != NULL) *stats_out = st_local;
                return FCI_OK;
            }
        }
        fci_str_list_free(&pdeps);
    }

    /* Cold compile: execute the real compiler ONCE with compiler-exact dep emission. */
    const bool cc_colors   = !is_msvc;
    const int  color_mode  = cc_colors ? diagnostics_color_mode(argv, argc) : COLOR_UNSET;
    const bool stderr_tty  = cc_colors && fci_stderr_is_tty();
    const bool want_colors = cc_colors && color_mode == COLOR_UNSET && stderr_tty;

    bool inject_gcc_dep  = (!is_msvc && !wants_dep && dep_file == NULL);
    bool inject_msvc_inc = (is_msvc && !show_includes);
    char tmp_dep[FCI_MAX_PATH];
    tmp_dep[0] = '\0';
    if (inject_gcc_dep && !cc_make_tmp_dep_path(cdir, tmp_dep, sizeof(tmp_dep))) {
        inject_gcc_dep = false;
    }

    /* clang-cl's /showIncludes omits files read by #embed, while its GCC-style
     * depfile lists them: request both and merge. Caller /clang:-M* options would
     * fight over -MF, so such compiles stay uncached (see deps_ok below). */
    const bool is_clang_cl       = (strcmp(tname, "clang-cl") == 0);
    bool       user_clang_depopt = false;
    for (size_t i = 1U; is_clang_cl && i < parse_argc; ++i) {
        if (cc_ascii_istarts(parse_argv[i], "/clang:-M") ||
            cc_ascii_istarts(parse_argv[i], "-clang:-M")) {
            user_clang_depopt = true;
        }
    }
    bool inject_clangcl_dep = is_clang_cl && !user_clang_depopt &&
                              cc_make_tmp_dep_path(cdir, tmp_dep, sizeof(tmp_dep));
    char clangcl_mf[FCI_MAX_PATH + 16U];
    if (inject_clangcl_dep) {
        int mn = snprintf(clangcl_mf, sizeof(clangcl_mf), "/clang:-MF%s", tmp_dep);
        inject_clangcl_dep = (mn > 0 && (size_t)mn < sizeof(clangcl_mf));
    }

    size_t       extra_args = (want_colors ? 1U : 0U) +
                              (inject_gcc_dep ? 3U : 0U) +
                              (inject_msvc_inc ? 1U : 0U) +
                              (inject_clangcl_dep ? 2U : 0U);
    const char **exec_argv  = NULL;
    size_t       exec_argc  = argc;
    if (extra_args > 0U) {
        exec_argv = (const char **)calloc(argc + extra_args + 1U, sizeof(const char *));
        if (exec_argv != NULL) {
            size_t ins = argc;
            for (size_t i = 1U; i < argc; ++i) {
                if (strcmp(argv[i], "--") == 0) {
                    ins = i;
                    break;
                }
            }
            size_t w = 0U;
            for (size_t i = 0U; i < ins; ++i) {
                exec_argv[w++] = argv[i];
            }
            if (want_colors) {
                exec_argv[w++] = "-fdiagnostics-color=always";
            }
            if (inject_gcc_dep) {
                exec_argv[w++] = "-MD";
                exec_argv[w++] = "-MF";
                exec_argv[w++] = tmp_dep;
            }
            if (inject_msvc_inc) {
                exec_argv[w++] = "/showIncludes";
            }
            if (inject_clangcl_dep) {
                exec_argv[w++] = "/clang:-MD";
                exec_argv[w++] = clangcl_mf;
            }
            for (size_t i = ins; i < argc; ++i) {
                exec_argv[w++] = argv[i];
            }
            exec_argv[w] = NULL;
            exec_argc    = w;
        } else {
            inject_gcc_dep     = false;
            inject_msvc_inc    = false;
            inject_clangcl_dep = false;
        }
    }

    fci_proc_spec_t cspec;
    memset(&cspec, 0, sizeof(cspec));
    cspec.argv          = (exec_argv != NULL) ? (const char *const *)exec_argv : argv;
    cspec.argc          = exec_argc;
    cspec.inherit_stdio = false;
    fci_proc_result_t cres;
    memset(&cres, 0, sizeof(cres));
    fci_stat_t pre_src;
    memset(&pre_src, 0, sizeof(pre_src));
    const bool have_pre_src = (src_file != NULL && fci_stat(src_file, &pre_src) == FCI_OK &&
                               pre_src.exists);
    const int64_t wall_before_ns = (int64_t)fci_wall_time_ms() * 1000000LL;
    fci_status_t cst = fci_proc_run(&cspec, &cres, err);
    /* WSL file timestamps come from the Windows host and can run a few
     * milliseconds ahead of the Linux wall clock under load. Calibrate the
     * mid-compile guard with the newest filesystem timestamp we already own
     * (source and object) so a skewed but untouched input is not mistaken for
     * a concurrent write. Clamp the correction so a genuinely future-dated
     * input (the +1h regression) still bails. */
    int64_t clock_skew_ns = 0;
    if (have_pre_src && pre_src.mtime_ns > wall_before_ns) {
        clock_skew_ns = pre_src.mtime_ns - wall_before_ns;
    }
    const int64_t wall_after_ns = (int64_t)fci_wall_time_ms() * 1000000LL;
    if (cc_outs[0] != NULL) {
        fci_stat_t obj_st;
        memset(&obj_st, 0, sizeof(obj_st));
        if (fci_stat(cc_outs[0], &obj_st) == FCI_OK && obj_st.exists &&
            obj_st.mtime_ns > wall_after_ns) {
            int64_t s = obj_st.mtime_ns - wall_after_ns;
            if (s > clock_skew_ns) clock_skew_ns = s;
        }
    }
    if (clock_skew_ns < 0) clock_skew_ns = 0;
    /* The existing +1 h future-input regression still bails at this clamp. */
    if (clock_skew_ns > CC_MAX_CLOCK_SKEW_NS) clock_skew_ns = CC_MAX_CLOCK_SKEW_NS;
    /* Round the wall clock up to the next millisecond: fci_wall_time_ms is
     * floored, and a file created earlier in the same millisecond must not be
     * mistaken for a mid-compile write. */
    const uint64_t t_compile_start =
        (uint64_t)wall_before_ns + 1000000ULL + (uint64_t)clock_skew_ns;
    free(exec_argv);

    st_local.exit_code = cres.exit_code;
    st_local.exec_ns   = cres.duration_ns;

    fci_str_list_t deps;
    memset(&deps, 0, sizeof(deps));
    char  *clean_stdout     = NULL;
    size_t clean_stdout_len = 0U;
    bool   deps_ok          = true;
    const char *deps_stage  = "dependency file";

    if (is_msvc) {
        deps_ok = cc_parse_msvc_show_includes(cres.stdout_buf, cres.stdout_len,
                                              cwd, inject_msvc_inc, &deps,
                                              &clean_stdout, &clean_stdout_len);
        if (!deps_ok) deps_stage = "showIncludes";
        if (deps_ok && is_clang_cl) {
            /* Merge the depfile (adds #embed files); without it the list may be short. */
            deps_ok    = false;
            deps_stage = "clang-cl depfile";
            if (inject_clangcl_dep && cst == FCI_OK && cres.exit_code == 0) {
                uint8_t *dbuf = NULL;
                size_t   dlen = 0U;
                if (fci_read_file(tmp_dep, 16U * 1024U * 1024U, &dbuf, &dlen, NULL) == FCI_OK &&
                    dbuf != NULL) {
                    deps_ok = cc_parse_make_depfile(dbuf, dlen, cwd, &deps);
                    free(dbuf);
                }
            }
        }
        if (tmp_dep[0] != '\0') {
            (void)fci_remove_file(tmp_dep);
        }
        const char *out_s = inject_msvc_inc ? clean_stdout : cres.stdout_buf;
        size_t      out_n = inject_msvc_inc ? clean_stdout_len : cres.stdout_len;
        if (out_s != NULL && out_n > 0U) {
            (void)fwrite(out_s, 1U, out_n, stdout);
            (void)fflush(stdout);
        }
    } else {
        if (cres.stdout_buf != NULL && cres.stdout_len > 0U) {
            (void)fwrite(cres.stdout_buf, 1U, cres.stdout_len, stdout);
            (void)fflush(stdout);
        }
    }
    if (cres.stderr_buf != NULL && cres.stderr_len > 0U) {
        (void)fwrite(cres.stderr_buf, 1U, cres.stderr_len, stderr);
        (void)fflush(stderr);
    }

    if (cst != FCI_OK || cres.exit_code != 0 || cres.output_truncated) {
        if (cst == FCI_OK && cres.exit_code == 0 && cres.output_truncated) {
            (void)snprintf(st_local.reason, sizeof(st_local.reason),
                           "compiler output truncated");
        }
        if (tmp_dep[0] != '\0') {
            (void)fci_remove_file(tmp_dep);
        }
        free(clean_stdout);
        fci_str_list_free(&deps);
        fci_proc_result_free(&cres);
        fci_remote_cas_close(rc);
        if (sc != NULL) {
            (void)fci_statcache_flush(sc, NULL);
            fci_statcache_close(sc);
            sc = NULL;
        }
        cc_dir_vec_free(&scan_dirs);
        free(heap_argbuf);
        rsp_vec_free(&rsp_expanded);
        st_local.total_ns = fci_now_ns() - t_total;
        if (stats_out != NULL) *stats_out = st_local;
        return cst;
    }

    uint64_t t_post = fci_now_ns();
    if (!is_msvc) {
        const char *read_dep = inject_gcc_dep ? tmp_dep : dep_file;
        deps_ok = false;
        if (read_dep != NULL && read_dep[0] != '\0') {
            uint8_t *dbuf = NULL;
            size_t   dlen = 0U;
            if (fci_read_file(read_dep, 16U * 1024U * 1024U, &dbuf, &dlen, NULL) == FCI_OK &&
                dbuf != NULL) {
                deps_ok = cc_parse_make_depfile(dbuf, dlen, cwd, &deps);
                free(dbuf);
            }
        }
        if (!deps_ok) deps_stage = "depfile parse";
        if (tmp_dep[0] != '\0') {
            (void)fci_remove_file(tmp_dep);
        }
        bool need_m_probe = cc_gch_present_near(cwd, src_file,
                                                scan_dirs.items, scan_dirs.count,
                                                iquote_dirs, iquote_count,
                                                forced_incs, forced_count);
        if (deps_ok && user_has_mmd) {
            /* The user's -MMD/-Wp,-MMD depfile intentionally omits system
             * headers (implicit driver dirs, SDKs, CPATH, -isystem, ...).
             * Without a full -M probe those headers would be absent from the
             * object key and manifest, so editing a system header could serve
             * a stale object. The probe reuses the user depfile only as a
             * fallback; here we always generate the complete list. */
            need_m_probe = true;
        }
        if (deps_ok && need_m_probe) {
            char probe_dep[FCI_MAX_PATH];
            if (!cc_make_tmp_dep_path(cdir, probe_dep, sizeof(probe_dep)) ||
                !cc_run_m_probe(parse_argv, parse_argc, probe_dep, cwd, &deps)) {
                deps_ok = false;
                deps_stage = "M probe";
            }
        }
    }

    const char *bail_reason = NULL;
    if (deps_ok) {
        deps_ok = cc_complete_dep_list(&deps, cwd, src_file, is_msvc,
                                       iquote_dirs, iquote_count,
                                       scan_dirs.items, scan_dirs.count,
                                       forced_incs, forced_count,
                                       &bail_reason, &deps_stage);
    }

    if (deps_ok && bail_reason == NULL) {
        deps_ok = cc_hash_dep_files_and_check_safety(&deps, cwd, is_msvc, &sdirs, sc,
                                                     t_compile_start,
                                                     &combined_dep_digest, &bail_reason,
                                                     NULL);
        if (!deps_ok) deps_stage = "dependency hash";
    }
    st_local.scan_ns        = fci_now_ns() - t_post;
    st_local.headers_hashed = deps.count;

    if (!deps_ok) {
        st_local.cacheable = false;
        (void)snprintf(st_local.reason, sizeof(st_local.reason),
                       "compiler dependency list unavailable (%s)", deps_stage);
    } else if (bail_reason != NULL) {
        st_local.cacheable = false;
        (void)snprintf(st_local.reason, sizeof(st_local.reason), "%s", bail_reason);
    } else {
        fci_blake3_update(&prefix_h, combined_dep_digest.bytes, 32U);
        fci_digest_t obj_key;
        fci_blake3_final(&prefix_h, &obj_key);

        (void)snprintf(st_local.tool_kind, sizeof(st_local.tool_kind), "cc");
        fci_digest_to_hex(&obj_key, st_local.key_hex);
        st_local.cacheable = true;
        st_local.cache_hit = false;

        const char *store_s = (is_msvc && inject_msvc_inc) ? clean_stdout : cres.stdout_buf;
        size_t      store_n = (is_msvc && inject_msvc_inc) ? clean_stdout_len : cres.stdout_len;
        cc_store_cold_outputs(&cas, rc, &obj_key, cc_outs, cc_out_count,
                              show_includes, store_s, store_n,
                              true, cres.stderr_buf, cres.stderr_len);

        if (have_man_path) {
            bool man_saved = cc_dep_manifest_save_files(
                man_path, cwd, src_file, obj_file, dep_file,
                iquote_dirs, iquote_count,
                scan_dirs.items, scan_dirs.count,
                &deps, &combined_dep_digest,
                cc_outs, cc_out_count, sc);
            if (rc != NULL && man_saved) {
                cc_remote_push_manifest(rc, &cas, &man_key, man_path);
            }
        }
    }

    free(clean_stdout);
    fci_str_list_free(&deps);
    fci_proc_result_free(&cres);
    fci_remote_cas_close(rc);
    if (sc != NULL) {
        (void)fci_statcache_flush(sc, NULL);
        fci_statcache_close(sc);
        sc = NULL;
    }
    cc_dir_vec_free(&scan_dirs);
    free(heap_argbuf);
    rsp_vec_free(&rsp_expanded);
    st_local.total_ns = fci_now_ns() - t_total;
    if (opts != NULL && opts->verbose && st_local.cacheable) {
        fprintf(stderr, "[fastci cc] MISS %s (%zu files, %.2f ms) -> %s\n",
                src_file, st_local.headers_hashed, (double)st_local.total_ns / 1e6, obj_file);
    }
    if (stats_out != NULL) *stats_out = st_local;
    return FCI_OK;

bail_direct:
    if (sc != NULL) {
        (void)fci_statcache_flush(sc, NULL);
        fci_statcache_close(sc);
    }
    cc_dir_vec_free(&scan_dirs);
    free(heap_argbuf);
    rsp_vec_free(&rsp_expanded);
    st_local.cacheable = false;
    {
        fci_status_t dst_rc = run_direct(argv, argc, &st_local.exit_code, &st_local.exec_ns, err);
        st_local.total_ns = fci_now_ns() - t_total;
        if (stats_out != NULL) *stats_out = st_local;
        return dst_rc;
    }
}

/* ---- Statistics (`fastci stats`) ----
 * One tab-separated record per call is appended to <cache_dir>/stats.log:
 *   v1 <result> <tool_kind> <exec_ns> <total_ns> <reason>
 * result: hit | rhit | miss | direct | fail. Appends are single OS writes in append mode,
 * so parallel compiles never corrupt each other's records. */
#define FCI_STATS_FILE "stats.log"
#define FCI_STATS_MAX_BYTES (256U * 1024U * 1024U)

/* The cap is overridable for tests/operators; values outside [1 KiB, 256 MiB]
 * fall back to the default so a typo cannot disable the bound. */
static uint64_t stats_max_bytes(void) {
    const char *ev = fci_getenv("FASTCI_STATS_MAX_BYTES");
    if (ev != NULL && ev[0] != '\0') {
        char *end = NULL;
        unsigned long long v = strtoull(ev, &end, 10);
        if (end != ev && *end == '\0' && v >= 1024ULL && v <= FCI_STATS_MAX_BYTES) {
            return (uint64_t)v;
        }
    }
    return FCI_STATS_MAX_BYTES;
}

const char *fci_ccache_default_cache_dir(void) {
    return resolve_cache_dir(NULL);
}

static void stats_record(const fci_ccache_opts_t *opts, const fci_ccache_stats_t *s) {
    const char *ev = fci_getenv("FASTCI_STATS");
    if (ev != NULL && strcmp(ev, "0") == 0) {
        return;
    }
    const char *result = s->exit_code != 0 ? "fail"
                       : !s->cacheable     ? "direct"
                       : s->remote_hit     ? "rhit"
                       : s->cache_hit      ? "hit"
                                           : "miss";
    char reason[sizeof(s->reason)];
    (void)snprintf(reason, sizeof(reason), "%s",
                   (!s->cacheable && s->reason[0] == '\0') ? "unsupported invocation" : s->reason);
    for (char *p = reason; *p != '\0'; ++p) {
        if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' ';
    }
    char line[256];
    int  n = snprintf(line, sizeof(line), "v1\t%s\t%s\t%llu\t%llu\t%s\n", result,
                      s->tool_kind[0] != '\0' ? s->tool_kind : "direct",
                      (unsigned long long)s->exec_ns, (unsigned long long)s->total_ns, reason);
    if (n <= 0 || (size_t)n >= sizeof(line)) {
        return;
    }
    char path[FCI_MAX_PATH];
    if (fci_path_join(path, sizeof(path), resolve_cache_dir(opts), FCI_STATS_FILE) != FCI_OK) {
        return;
    }
    /* Never let the append-only log grow past the cap: the summary reads at
     * most stats_max_bytes() from the start, so older entries would also hide
     * every new call. Checking size on the open handle avoids an extra stat(). */
    fci_err_t e;
    fci_err_clear(&e);
    (void)fci_append_file_bounded(path, line, (size_t)n, stats_max_bytes(), &e); /* statistics never fail a build */
}

fci_status_t fci_ccache_exec(const fci_ccache_opts_t *opts,
                             const char *const *argv, size_t argc,
                             fci_ccache_stats_t *stats_out,
                             fci_err_t *err) {
    fci_ccache_stats_t s;
    memset(&s, 0, sizeof(s));
    fci_status_t st = ccache_exec_impl(opts, argv, argc, &s, err);
    if (st == FCI_OK) {
        stats_record(opts, &s);
    }
    if (stats_out != NULL) {
        *stats_out = s;
    }
    return st;
}

static uint64_t parse_u64(const char *p, const char *end) {
    uint64_t v = 0;
    for (; p < end && *p >= '0' && *p <= '9'; ++p) {
        v = v * 10U + (uint64_t)(*p - '0');
    }
    return v;
}

static void summary_count_reason(const char *r, size_t len,
                                 char (*names)[64], uint64_t *counts, size_t *used, size_t cap) {
    if (len == 0U) return;
    if (len >= 64U) len = 63U;
    for (size_t i = 0; i < *used; ++i) {
        if (strlen(names[i]) == len && memcmp(names[i], r, len) == 0) {
            counts[i]++;
            return;
        }
    }
    if (*used < cap) {
        memcpy(names[*used], r, len);
        names[*used][len] = '\0';
        counts[*used]     = 1U;
        (*used)++;
    }
}

static fci_ccache_tool_stats_t *summary_tool_entry(fci_ccache_summary_t *out,
                                                   const char *tool, size_t len) {
    if (tool == NULL || len == 0U) {
        tool = "direct";
        len  = 6U;
    }
    if (len >= sizeof(out->tools[0].tool)) {
        len = sizeof(out->tools[0].tool) - 1U;
    }
    for (size_t i = 0U; i < out->tool_count; ++i) {
        if (strlen(out->tools[i].tool) == len &&
            memcmp(out->tools[i].tool, tool, len) == 0) {
            return &out->tools[i];
        }
    }
    if (out->tool_count >= FCI_CCACHE_MAX_TOOLS) {
        return NULL;
    }
    fci_ccache_tool_stats_t *ts = &out->tools[out->tool_count++];
    memset(ts, 0, sizeof(*ts));
    memcpy(ts->tool, tool, len);
    ts->tool[len] = '\0';
    return ts;
}

fci_status_t fci_ccache_summary(const char *cache_dir, fci_ccache_summary_t *out, fci_err_t *err) {
    if (out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "invalid stats arguments");
    }
    memset(out, 0, sizeof(*out));
    char path[FCI_MAX_PATH];
    fci_status_t st = fci_path_join(path, sizeof(path),
                                    cache_dir != NULL ? cache_dir : resolve_cache_dir(NULL),
                                    FCI_STATS_FILE);
    if (st != FCI_OK) {
        return fci_err_set(err, st, "stats path too long");
    }
    if (!fci_file_exists(path)) {
        return FCI_OK; /* nothing recorded yet */
    }
    uint8_t *data = NULL;
    size_t   len  = 0;
    st = fci_read_file(path, (size_t)stats_max_bytes(), &data, &len, err);
    if (st != FCI_OK) {
        return st;
    }

    enum { REASON_CAP = 64 };
    char     names[REASON_CAP][64];
    uint64_t counts[REASON_CAP];
    size_t   used = 0;

    const char *p   = (const char *)data;
    const char *end = p + len;
    while (p < end) {
        const char *eol = memchr(p, '\n', (size_t)(end - p));
        if (eol == NULL) break; /* a record still being written */
        const char *f[6];
        const char *fe[6];
        size_t      nf = 0;
        const char *q  = p;
        while (nf < 6U && q <= eol) {
            const char *t = q;
            while (t < eol && *t != '\t') ++t;
            f[nf]  = q;
            fe[nf] = t;
            ++nf;
            q = t + 1;
            if (t == eol) break;
        }
        if (nf >= 5U && (size_t)(fe[0] - f[0]) == 2U && memcmp(f[0], "v1", 2U) == 0) {
            size_t      rl    = (size_t)(fe[1] - f[1]);
            uint64_t    exec  = parse_u64(f[3], fe[3]);
            uint64_t    total = parse_u64(f[4], fe[4]);
            out->calls++;
            fci_ccache_tool_stats_t *ts =
                summary_tool_entry(out, f[2], (size_t)(fe[2] - f[2]));
            if (ts != NULL) {
                ts->calls++;
            }
            if (rl == 3U && memcmp(f[1], "hit", 3U) == 0) {
                out->hits++;
                out->hit_total_ns += total;
                if (ts != NULL) {
                    ts->hits++;
                    ts->hit_total_ns += total;
                }
            } else if (rl == 4U && memcmp(f[1], "rhit", 4U) == 0) {
                out->remote_hits++;
                out->hit_total_ns += total;
                if (ts != NULL) {
                    ts->remote_hits++;
                    ts->hit_total_ns += total;
                }
            } else if (rl == 4U && memcmp(f[1], "miss", 4U) == 0) {
                out->misses++;
                out->miss_exec_ns += exec;
                if (ts != NULL) {
                    ts->misses++;
                    ts->miss_exec_ns += exec;
                }
            } else if (rl == 6U && memcmp(f[1], "direct", 6U) == 0) {
                out->uncacheable++;
                out->direct_exec_ns += exec;
                if (ts != NULL) {
                    ts->uncacheable++;
                    ts->direct_exec_ns += exec;
                }
                if (nf >= 6U) {
                    summary_count_reason(f[5], (size_t)(fe[5] - f[5]), names, counts,
                                         &used, REASON_CAP);
                }
            } else if (rl == 4U && memcmp(f[1], "fail", 4U) == 0) {
                out->failed++;
                if (ts != NULL) {
                    ts->failed++;
                }
            }
        }
        p = eol + 1;
    }
    free(data);

    /* Keep the most frequent reasons, highest first. */
    size_t keep = sizeof(out->top_reason_counts) / sizeof(out->top_reason_counts[0]);
    for (size_t k = 0; k < keep && k < used; ++k) {
        size_t best = k;
        for (size_t i = k + 1U; i < used; ++i) {
            if (counts[i] > counts[best]) best = i;
        }
        if (best != k) {
            char     tn[64];
            uint64_t tc = counts[k];
            memcpy(tn, names[k], sizeof(tn));
            memcpy(names[k], names[best], sizeof(tn));
            memcpy(names[best], tn, sizeof(tn));
            counts[k]    = counts[best];
            counts[best] = tc;
        }
        memcpy(out->top_reasons[k], names[k], sizeof(out->top_reasons[k]));
        out->top_reason_counts[k] = counts[k];
        out->top_reason_count     = k + 1U;
    }

    /* Deterministic per-tool order: calls descending, then tool name ascending. */
    for (size_t i = 1U; i < out->tool_count; ++i) {
        fci_ccache_tool_stats_t key = out->tools[i];
        size_t j = i;
        while (j > 0U &&
               (out->tools[j - 1U].calls < key.calls ||
                (out->tools[j - 1U].calls == key.calls &&
                 strcmp(out->tools[j - 1U].tool, key.tool) > 0))) {
            out->tools[j] = out->tools[j - 1U];
            --j;
        }
        out->tools[j] = key;
    }
    return FCI_OK;
}

fci_status_t fci_ccache_stats_zero(const char *cache_dir, fci_err_t *err) {
    char path[FCI_MAX_PATH];
    fci_status_t st = fci_path_join(path, sizeof(path),
                                    cache_dir != NULL ? cache_dir : resolve_cache_dir(NULL),
                                    FCI_STATS_FILE);
    if (st != FCI_OK) {
        return fci_err_set(err, st, "stats path too long");
    }
    if (fci_file_exists(path) && fci_remove_file(path) != FCI_OK) {
        return fci_err_set(err, FCI_ERR_IO, "cannot reset %s", path);
    }
    return FCI_OK;
}
