/* FastCi - Link cache (`fastci` as linker launcher, link.exe / lld-link / cl link mode).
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

/* ---- Link cache (`fastci` as CMAKE_<LANG>_LINKER_LAUNCHER) ---- */

bool link_input_ext(const char *path) {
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

void cc_pathvec_free(cc_pathvec_t *d) {
    for (size_t i = 0U; i < d->count; ++i) {
        free(d->items[i]);
    }
    free(d->items);
    memset(d, 0, sizeof(*d));
}

/* NUL-separated directory list used for the default include search path. */
bool cc_pathvec_push(cc_pathvec_t *d, const char *dir, size_t len);

bool cc_pathvec_save(const char *path, const cc_pathvec_t *v) {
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
bool cc_pathvec_load(const char *path, cc_pathvec_t *v) {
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

bool cc_is_abs_path(const char *p) {
#if defined(FCI_OS_WINDOWS)
    return p[0] == '/' || p[0] == '\\' ||
           (isalpha((unsigned char)p[0]) != 0 && p[1] == ':');
#else
    return p[0] == '/';
#endif
}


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

bool cc_pathvec_push(cc_pathvec_t *d, const char *dir, size_t len) {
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

bool try_exec_link(const fci_ccache_opts_t *opts,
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

    const char *cdir = ccache_resolve_cache_dir(opts);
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
            fci_statcache_set_verify(sc, ccache_resolve_verify_mode(opts));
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

bool msvc_cl_args_look_like_link(const char *const *argv, size_t argc) {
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
    const char *cdir = ccache_resolve_cache_dir(opts);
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
            if (sc != NULL) fci_statcache_set_verify(sc, ccache_resolve_verify_mode(opts));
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

bool try_exec_msvc_link(const fci_ccache_opts_t *opts,
                               const char *const *argv, size_t argc,
                               const char *const *parse_argv, size_t parse_argc,
                               const char *tname, uint64_t t_total,
                               fci_ccache_stats_t *st_local,
                               fci_status_t *rc_out, fci_err_t *err) {
    return try_exec_msvc_link_core(opts, argv, argc, parse_argv, parse_argc,
                                   tname, false, t_total, st_local, rc_out, err);
}

bool try_exec_msvc_cl_link(const fci_ccache_opts_t *opts,
                                  const char *const *argv, size_t argc,
                                  const char *const *parse_argv, size_t parse_argc,
                                  uint64_t t_total,
                                  fci_ccache_stats_t *st_local,
                                  fci_status_t *rc_out, fci_err_t *err) {
    return try_exec_msvc_link_core(opts, argv, argc, parse_argv, parse_argc,
                                   "cl", true, t_total, st_local, rc_out, err);
}

void cc_hash_diag_and_codegen_env(fci_blake3_t *h) {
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

