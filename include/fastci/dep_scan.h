/* FastCi - ASM-accelerated multi-language transitive dependency scanner.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_DEP_SCAN_H
#define FCI_DEP_SCAN_H

#include "fastci/err.h"
#include "fastci/hash.h"
#include "fastci/os.h"
#include "fastci/statcache.h"
#include "fastci/types.h"

typedef enum {
    FCI_LANG_AUTO = 0,
    FCI_LANG_C,       /* C, C++, Objective-C, CUDA (#include) */
    FCI_LANG_ASM,     /* GAS, NASM, MASM (.include / %include / INCLUDE) */
    FCI_LANG_RUST,    /* Rust (mod, include!, include_str!, include_bytes!) */
    FCI_LANG_GO,      /* Go (package siblings, local imports, //go:embed) */
    FCI_LANG_ZIG,     /* Zig (@import, @embedFile) */
    FCI_LANG_PYTHON,  /* Python (import, from ... import) */
    FCI_LANG_JS,      /* JS / TS / JSX / TSX (import, export from, require) */
    FCI_LANG_JAVA,    /* Java / Kotlin (import) */
    FCI_LANG_CSHARP,  /* C# / .NET (using, project sibling sources) */
    FCI_LANG_SWIFT    /* Swift (import, module sibling sources) */
} fci_lang_t;

typedef struct {
    fci_digest_t   combined_digest;  /* deterministic BLAKE3 over sorted paths + contents */
    size_t         files_scanned;
    uint64_t       bytes_scanned;
    size_t         unresolved_system_includes;
    bool           unresolved_asm_include; /* .include/.incbin operand the scanner could not resolve */
    bool           has_opaque_dep;        /* scanner found a language dependency form it cannot model statically */
    bool           has_asm_file_directive; /* C/C++ source or header contains inline .incbin/.include */
    bool           has_import_directive;  /* C/C++ source or header uses #import (MSVC .tlh/.tli side outputs) */
    bool           has_computed_include; /* true if #include/#import/#include_next used non-literal operand */
    bool           has_time_macros;      /* source/header mentions __DATE__, __TIME__ or __TIMESTAMP__ */
    /* Details for computed includes (C family): the macro names used as a bare `#include NAME`
     * operand, whether any operand was something else (opaque), and whether a scanned file
     * #defines one of those names. With no opaque operand and no definition anywhere (callers
     * also check -D), such includes cannot take effect in a successful compile. */
    fci_str_list_t computed_macros;
    bool           computed_opaque;
    bool           computed_macro_defined;
    /* Rust compile-time environment reads: env!("NAME") / option_env!("NAME").
     * Names are sorted and hashed by the caller; opaque means an env! operand or
     * include/include_str/include_bytes! path could not be read as a literal, so
     * the caller must not cache. */
    fci_str_list_t rust_env_names;
    bool           rust_env_opaque;
    fci_str_list_t resolved_files;   /* optional sorted list of resolved files (caller frees) */
} fci_dep_scan_result_t;

/* Language helpers */
fci_lang_t  fci_lang_from_name(const char *name);
fci_lang_t  fci_lang_detect_ext(const char *path);
const char *fci_lang_name(fci_lang_t lang);

/* Optional C/C++/ObjC include-resolution overrides (used by ccache and direct callers). */
typedef struct {
    const char *const *quote_dirs;        /* -iquote directories (quoted #include "..." only) */
    size_t             quote_dir_count;
    const char *const *forced_includes;   /* -include / -imacros / /FI headers */
    size_t             forced_include_count;
    bool               use_env_includes;  /* Append CPATH / C*_INCLUDE_PATH automatically */
    bool               use_msvc_env;      /* Append INCLUDE / EXTERNAL_INCLUDE (MSVC) */
    bool               msvc_forced_include_order; /* Search entry dir before search dirs (/FI) */
    bool               msvc_includer_dirs; /* MSVC/clang-cl: #include "..." also searches the dirs of
                                            * the open includers (parent, grandparent, ...) before /I */
    bool               no_std_inc;        /* Respect -nostdinc / /X */
    bool               no_std_inc_pp;     /* Respect -nostdinc++ */
    bool               force_cpp;         /* Treat entry as C++ (e.g. g++ / clang++ / zig c++) */
    bool               force_objc;        /* Treat entry as Objective-C */
    const char        *relative_base;     /* Optional cwd used by the compiler for relative -I dirs */
} fci_dep_scan_c_opts_t;

/* Generalized multi-language transitive dependency scanner using fci_find_byte()
 * (SSE2 / MASM64 / ARM64 SWAR) and optional persistent statcache.
 * Produces a deterministic combined BLAKE3-256 digest over all reachable local files. */
fci_status_t fci_dep_scan_ex(fci_lang_t lang,
                             const char *workspace_root,
                             const char *const *entry_files, size_t entry_count,
                             const char *const *search_dirs, size_t search_dir_count,
                             const fci_dep_scan_c_opts_t *c_opts,
                             fci_statcache_t *statcache,
                             bool record_paths,
                             fci_dep_scan_result_t *out,
                             fci_err_t *err);

fci_status_t fci_dep_scan(fci_lang_t lang,
                          const char *workspace_root,
                          const char *const *entry_files, size_t entry_count,
                          const char *const *search_dirs, size_t search_dir_count,
                          fci_statcache_t *statcache,
                          bool record_paths,
                          fci_dep_scan_result_t *out,
                          fci_err_t *err);

/* Backwards-compatible C/C++ #include scanner entry point. */
fci_status_t fci_dep_scan_c(const char *workspace_root,
                            const char *const *entry_files, size_t entry_count,
                            const char *const *include_dirs, size_t include_dir_count,
                            bool record_paths,
                            fci_dep_scan_result_t *out,
                            fci_err_t *err);

void fci_dep_scan_result_free(fci_dep_scan_result_t *res);

/* Lightweight SIMD safety scan of a single C/C++/ObjC buffer without resolving
 * any #include directives. Detects __DATE__/__TIME__/__TIMESTAMP__, inline-asm
 * .incbin/.include file directives, and #import directives. */
void fci_dep_check_c_safety(const uint8_t *buf, size_t len,
                            bool *has_time_macros,
                            bool *has_asm_file_directive,
                            bool *has_import_directive);

#endif /* FCI_DEP_SCAN_H */
