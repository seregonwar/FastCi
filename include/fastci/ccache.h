/* FastCi - Ultra-fast content-addressed multi-language compiler cache wrapper
 * (`fastci cc` / `fastci wrap`, compatible with `RUSTC_WRAPPER`).
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_CCACHE_H
#define FCI_CCACHE_H

#include "fastci/err.h"
#include "fastci/statcache.h"
#include "fastci/types.h"

typedef struct {
    const char            *cache_dir;
    const char            *remote_url;
    const char            *remote_token;
    const char            *remote_sign_key;
    bool                   remote_read_only;
    /* Optional distributed compilation. Empty/unset disables it. */
    const char            *dist_url;
    const char            *dist_token;
    const char            *dist_cas_url;
    const char            *dist_cas_token;
    const char            *dist_compiler_id;
    uint32_t               dist_timeout_ms;
    bool                   has_verify_inputs;
    fci_statcache_verify_t verify_inputs;
    bool                   verbose;
    bool                   disabled;
} fci_ccache_opts_t;

typedef struct {
    bool     cache_hit;
    bool     remote_hit;
    bool     distributed;
    bool     cacheable;
    int      exit_code;
    uint64_t total_ns;
    uint64_t scan_ns;
    uint64_t exec_ns;
    size_t   headers_hashed;
    char     tool_kind[24];
    char     key_hex[65];
    char     reason[64];   /* why the call ran uncached ("" when it was cacheable) */
} fci_ccache_stats_t;

#define FCI_CCACHE_MAX_TOOLS 16U

/* Per-tool counters derived from the tool_kind column of stats.log. */
typedef struct {
    char     tool[24];
    uint64_t calls;
    uint64_t hits;
    uint64_t remote_hits;
    uint64_t misses;
    uint64_t uncacheable;
    uint64_t failed;
    uint64_t miss_exec_ns;
    uint64_t hit_total_ns;
    uint64_t direct_exec_ns;
} fci_ccache_tool_stats_t;

/* Aggregated `fastci stats` counters read from <cache_dir>/stats.log. */
typedef struct {
    uint64_t calls;
    uint64_t hits;
    uint64_t remote_hits;
    uint64_t misses;
    uint64_t uncacheable;
    uint64_t failed;          /* the tool exited non-zero (never stored) */
    uint64_t miss_exec_ns;    /* compiler time spent on misses */
    uint64_t hit_total_ns;    /* wall time of hits (restore included) */
    uint64_t direct_exec_ns;  /* compiler time spent on uncacheable calls */
    char     top_reasons[8][64];
    uint64_t top_reason_counts[8];
    size_t   top_reason_count;
    /* Up to FCI_CCACHE_MAX_TOOLS tools, sorted by calls desc then name asc.
     * Overall totals above always include every record, even if more than
     * FCI_CCACHE_MAX_TOOLS distinct tool names appear. */
    fci_ccache_tool_stats_t tools[FCI_CCACHE_MAX_TOOLS];
    size_t                  tool_count;
} fci_ccache_summary_t;

/* Execute compiler/build command argv[0..argc) transparently through FastCi's CAS.
 * Supports:
 *   - C / C++ / ObjC / CUDA / ASM (gcc, clang, cl, clang-cl, zig cc/c++, nasm, ml64)
 *   - Rust (`rustc`, including Cargo `RUSTC_WRAPPER="fastci wrap"`)
 *   - Zig (`zig build-obj/build-lib/build-exe` with `-femit-bin=`)
 *   - Swift (`swiftc` single-target emit)
 *   - JS/TS bundlers (`esbuild` with `--outfile=`)
 *   - Final GCC/Clang link commands (used as CMAKE_<LANG>_LINKER_LAUNCHER),
 *     including MinGW `--out-implib` side outputs
 * Falls back transparently to direct execution for unsupported invocations. */
fci_status_t fci_ccache_exec(const fci_ccache_opts_t *opts,
                             const char *const *argv, size_t argc,
                             fci_ccache_stats_t *stats_out,
                             fci_err_t *err);

/* Every fci_ccache_exec call appends one record to <cache_dir>/stats.log (unless
 * FASTCI_STATS=0). These read and reset that log for `fastci stats`. */
fci_status_t fci_ccache_summary(const char *cache_dir, fci_ccache_summary_t *out, fci_err_t *err);
fci_status_t fci_ccache_stats_zero(const char *cache_dir, fci_err_t *err);
const char  *fci_ccache_default_cache_dir(void);
/* Default statcache verification for compiler-cache calls when neither
 * opts->has_verify_inputs nor FASTCI_VERIFY_INPUTS overrides it. */
fci_statcache_verify_t fci_ccache_default_verify_mode(void);

#endif /* FCI_CCACHE_H */
