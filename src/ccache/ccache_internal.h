/* FastCi - Internal interfaces shared between compiler-cache modules.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_CCACHE_INTERNAL_H
#define FCI_CCACHE_INTERNAL_H

#include "fastci/cas.h"
#include "fastci/ccache.h"
#include "fastci/dep_scan.h"
#include "fastci/hash.h"
#include "fastci/os.h"
#include "fastci/remote_cas.h"
#include "fastci/statcache.h"

#if defined(FCI_OS_WINDOWS)
#  include "../core/win_wide.h"
bool cc_win_find_pattern(const char *dir, const wchar_t *suffix,
                         fci_win_wstr_t *out);
#endif

/* Cache/config resolution (ccache_config.c). */
const char *ccache_resolve_cache_dir(const fci_ccache_opts_t *opts);
fci_statcache_verify_t ccache_resolve_verify_mode(const fci_ccache_opts_t *opts);
fci_remote_cas_t *ccache_open_remote_cas_if_configured(const fci_ccache_opts_t *opts);

/* Statistics log (ccache_stats.c). */
void ccache_stats_record(const fci_ccache_opts_t *opts, const fci_ccache_stats_t *s);

/* Response-file expansion (ccache_rsp.c). */
typedef struct {
    char **items;
    size_t count;
    size_t cap;
} rsp_vec_t;

void rsp_vec_free(rsp_vec_t *v);
bool has_rsp_arg(const char *const *argv, size_t argc);
bool expand_rsp_argv(const char *const *in_argv, size_t in_argc, rsp_vec_t *out);

/* Shared compile-cache helpers and types (ccache.c). */
typedef enum {
    CC_DIALECT_C = 0,
    CC_DIALECT_CPP,
    CC_DIALECT_OBJC,
    CC_DIALECT_OBJCPP
} cc_dialect_t;

typedef struct {
    bool       valid;
    bool       has_stat;
    char       path[FCI_MAX_PATH];
    fci_stat_t st;
} cc_compiler_info_t;

typedef struct {
    char  **items;
    size_t  count;
    size_t  cap;
    bool    tried;
    bool    ready;
} cc_pathvec_t;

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

bool cc_ascii_ieq(const char *a, const char *b);
bool cc_ascii_istarts(const char *s, const char *prefix);
bool cc_msvc_cl_env(void);
bool has_c_source_ext(const char *arg);
bool has_ext(const char *arg, const char *ext);
void tool_basename(const char *cmd, char *out, size_t out_cap);
bool resolve_compiler_path(const char *cmd, char *out, size_t out_cap);
bool cc_is_clang_driver_name(const char *tname);
bool cc_mem_contains(const uint8_t *p, size_t n, const char *needle);
void hash_str(fci_blake3_t *h, const char *s);
void hash_compiler_identity(fci_blake3_t *h, const char *cmd,
                            const char *cdir, const char *tname);
fci_status_t exec_with_blob_cache(const fci_ccache_opts_t *opts,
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
                                  fci_err_t *err);
void hash_toolchain_overrides(fci_blake3_t *h, const char *const *argv, size_t argc);
void cc_compiler_info_resolve(const char *cmd, cc_compiler_info_t *out);
bool cc_implicit_incdirs(const char *const *parse_argv, size_t parse_argc,
                         cc_dialect_t dialect, const char *cdir,
                         const cc_compiler_info_t *cinfo, cc_pathvec_t *out);
bool cc_toolset_get(const char *const *parse_argv, size_t parse_argc,
                    const char *cdir, const cc_compiler_info_t *cinfo,
                    cc_toolset_t *out);
void cc_toolset_hash(fci_blake3_t *h, const cc_toolset_t *ts);
bool cc_norm_abs_path(const char *cwd, const char *path, char *out, size_t cap);

/* Link cache shared path vector (ccache.c / ccache_link.c). */
void cc_pathvec_free(cc_pathvec_t *d);
bool cc_pathvec_push(cc_pathvec_t *d, const char *dir, size_t len);
bool cc_pathvec_save(const char *path, const cc_pathvec_t *v);
bool cc_pathvec_load(const char *path, cc_pathvec_t *v);
bool cc_is_abs_path(const char *p);

/* Link cache entry points (ccache_link.c). */
bool link_input_ext(const char *path);
bool try_exec_link(const fci_ccache_opts_t *opts,
                   const char *const *argv, size_t argc,
                   const char *const *parse_argv, size_t parse_argc,
                   const char *tname, bool is_msvc,
                   uint64_t t_total,
                   fci_ccache_stats_t *st_local,
                   fci_status_t *rc_out,
                   fci_err_t *err);
bool msvc_cl_args_look_like_link(const char *const *argv, size_t argc);
bool try_exec_msvc_link(const fci_ccache_opts_t *opts,
                        const char *const *argv, size_t argc,
                        const char *const *parse_argv, size_t parse_argc,
                        const char *tname, uint64_t t_total,
                        fci_ccache_stats_t *st_local,
                        fci_status_t *rc_out, fci_err_t *err);
bool try_exec_msvc_cl_link(const fci_ccache_opts_t *opts,
                           const char *const *argv, size_t argc,
                           const char *const *parse_argv, size_t parse_argc,
                           uint64_t t_total,
                           fci_ccache_stats_t *st_local,
                           fci_status_t *rc_out, fci_err_t *err);
void cc_hash_diag_and_codegen_env(fci_blake3_t *h);

/* Zig / Swift / esbuild entry point (ccache_lang.c). */
bool try_exec_simple_lang(const fci_ccache_opts_t *opts,
                          const char *const *argv, size_t argc,
                          const char *const *exec_argv, size_t exec_argc,
                          fci_lang_t lang, const char *tool_kind,
                          const char *src_ext, uint64_t t_total,
                          fci_ccache_stats_t *st_local,
                          fci_status_t *rc_out, fci_err_t *err);


/* Rust cache entry point (ccache_rust.c). */
bool try_exec_rustc(const fci_ccache_opts_t *opts,
                    const char *const *argv, size_t argc,
                    const char *const *exec_argv, size_t exec_argc,
                    uint64_t t_total,
                    fci_ccache_stats_t *st_local,
                    fci_status_t *rc_out,
                    fci_err_t *err);

#endif /* FCI_CCACHE_INTERNAL_H */
