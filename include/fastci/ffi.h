/* FastCi - C ABI for native FFI integrations.
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only
 *
 * The ABI exposes FastCi's in-process compiler cache and cache telemetry so a
 * host can drive builds through native calls instead of spawning the CLI.
 *
 * ABI contract (FASTCI_FFI_ABI_VERSION 1):
 *   - Existing exported symbols, struct layouts and JSON field names remain
 *     compatible within ABI v1; new symbols may be added.
 *   - All result memory is caller-owned (fixed structs or caller buffers) or
 *     explicitly handed over by the *_json helpers and released with
 *     fastci_ffi_free().
 *   - JSON is UTF-8 with full escaping of quotes, backslashes and control
 *     characters; invalid UTF-8 input bytes are escaped as \u00XX.
 *
 * Thread safety:
 *   The library keeps no per-call mutable global state; independent calls may
 *   run concurrently from multiple threads as long as each caller supplies its
 *   own output storage. Environment-derived defaults (e.g. FASTCI_CACHE_DIR)
 *   are read at call time; do not mutate the process environment concurrently
 *   with FFI calls. version()/status_str() return static strings;
 *   default_cache_dir() returns getenv()/static storage valid until the
 *   environment is modified.
 */
#ifndef FCI_FFI_H
#define FCI_FFI_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#  if defined(FASTCI_FFI_BUILD)
#    define FASTCI_FFI_API __declspec(dllexport)
#  else
#    define FASTCI_FFI_API __declspec(dllimport)
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define FASTCI_FFI_API __attribute__((visibility("default")))
#else
#  define FASTCI_FFI_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Reported by fastci_ffi_abi_version(). */
#define FASTCI_FFI_ABI_VERSION 1U

/* Hard upper bound accepted for argc (command lines are far smaller). */
#define FASTCI_FFI_MAX_ARGC 65536

/* Verification policy used when hashing cache inputs. */
typedef enum {
    FASTCI_FFI_VERIFY_DEFAULT = -1, /* keep FASTCI_VERIFY_INPUTS / default */
    FASTCI_FFI_VERIFY_FAST    =  0,
    FASTCI_FFI_VERIFY_SAMPLE  =  1,
    FASTCI_FFI_VERIFY_STRICT  =  2
} fastci_ffi_verify_t;

/* Options for fastci_ffi_ccache_exec_ex(). Initialize with
 * fastci_ffi_ccache_opts_init() (or zero-initialize and explicitly set
 * struct_size and verify_mode), then fill the desired fields. NULL string
 * fields (or empty strings) mean "unset/default". Note: a bare memset(0) leaves
 * verify_mode == 0 (FAST), so call the init helper to get the environment
 * default (-1). */
typedef struct {
    uint32_t    struct_size;
    const char *cache_dir;
    const char *remote_url;
    const char *remote_token;
    const char *remote_sign_key;
    int32_t     remote_read_only;
    int32_t     verify_mode; /* fastci_ffi_verify_t value (-1..2) */
    int32_t     verbose;
    int32_t     disabled;
} fastci_ffi_ccache_opts_t;

/* Initialize opts with defaults: struct_size set, verify_mode = DEFAULT. */
FASTCI_FFI_API void fastci_ffi_ccache_opts_init(fastci_ffi_ccache_opts_t *opts);

/* Fixed-layout result for fastci_ffi_ccache_exec_ex(). Caller-owned; all
 * character arrays are NUL-terminated UTF-8 (invalid bytes replaced/escaped
 * only in JSON, raw bytes in structs may be UTF-8). status mirrors the return
 * code; exit_code is the compiler's exit code (valid when status == 0). */
typedef struct {
    int32_t  status;
    int32_t  exit_code;
    uint8_t  cache_hit;
    uint8_t  remote_hit;
    uint8_t  distributed;
    uint8_t  cacheable;
    uint32_t reserved; /* always 0 */
    uint64_t headers_hashed;
    uint64_t total_ns;
    uint64_t scan_ns;
    uint64_t exec_ns;
    char     tool_kind[24];
    char     key_hex[65];
    char     reason[64];
    char     error[512];
    char     status_text[32];
} fastci_ffi_ccache_result_t;

/* One aggregated uncacheable reason counter. */
typedef struct {
    char     reason[64];
    uint64_t count;
} fastci_ffi_reason_count_t;

/* Fixed-layout result for fastci_ffi_ccache_summary_ex(). Caller-owned.
 * reason_count is clamped to 0..8 and indexes top_reasons. */
typedef struct {
    int32_t  status;
    uint32_t reason_count;
    uint64_t calls;
    uint64_t hits;
    uint64_t remote_hits;
    uint64_t misses;
    uint64_t uncacheable;
    uint64_t failed;
    uint64_t miss_exec_ns;
    uint64_t hit_total_ns;
    uint64_t direct_exec_ns;
    char     status_text[32];
    char     error[512];
    fastci_ffi_reason_count_t top_reasons[8];
} fastci_ffi_ccache_summary_t;

/* ABI version implemented by this library (currently FASTCI_FFI_ABI_VERSION). */
FASTCI_FFI_API uint32_t fastci_ffi_abi_version(void);

/* FastCi version string, e.g. "0.4.2". Static storage. */
FASTCI_FFI_API const char *fastci_ffi_version(void);

/* Default cache directory selected by FastCi (CLI equivalent). */
FASTCI_FFI_API const char *fastci_ffi_default_cache_dir(void);

/* Human-readable text for a fci_status_t code ("unknown error" if unknown). */
FASTCI_FFI_API const char *fastci_ffi_status_str(int status);

/* Release memory returned by the *_json helpers. Passing NULL is a no-op.
 * Always free with this function from the same loaded library. */
FASTCI_FFI_API void fastci_ffi_free(void *ptr);

/* Run argv[0..argc) through the FastCi compiler cache (same engine as
 * `fastci wrap` / CMAKE_C_COMPILER_LAUNCHER / RUSTC_WRAPPER).
 *
 * opts may be NULL for defaults. If non-NULL, opts->struct_size must be at
 * least sizeof(fastci_ffi_ccache_opts_t) and verify_mode must be -1..2.
 * argc must be 1..FASTCI_FFI_MAX_ARGC, argv must be non-NULL and every
 * argv[i] must be non-NULL. Invalid inputs never spawn a command: result is
 * zeroed and filled with an FCI_ERR_INVAL error, which is also returned.
 *
 * result must be non-NULL and is zero-initialized before use. Returns the
 * fci_status_t code (0 = FCI_OK). A non-zero compiler exit code is still
 * FCI_OK with result->exit_code set; see result->cacheable/cache_hit. */
FASTCI_FFI_API int fastci_ffi_ccache_exec_ex(
    const fastci_ffi_ccache_opts_t *opts,
    int argc,
    const char *const *argv,
    fastci_ffi_ccache_result_t *result);

/* Read the aggregated `fastci cache stats` counters into caller-owned result.
 * cache_dir NULL/empty selects the default cache directory. Returns the
 * fci_status_t code; result->status mirrors it. */
FASTCI_FFI_API int fastci_ffi_ccache_summary_ex(
    const char *cache_dir,
    fastci_ffi_ccache_summary_t *result);

/* Legacy flat-argument JSON APIs (ABI v1, retained for compatibility).
 *
 * verify_mode: -1 keeps the environment/default, 0=fast, 1=sample, 2=strict.
 * result_json must be non-NULL and result_cap > 0, otherwise FCI_ERR_INVAL is
 * returned without spawning a command.
 *
 * If the complete JSON does not fit in result_cap, result_json receives a
 * minimal valid error JSON with "truncated":true when it fits (otherwise an
 * empty string) and the function returns FCI_ERR_LIMIT. A partial document is
 * never left in the buffer. On success/error status the JSON shape matches the
 * corresponding *_json helper. */
FASTCI_FFI_API int fastci_ffi_ccache_exec(
    const char *cache_dir,
    const char *remote_url,
    const char *remote_token,
    const char *remote_sign_key,
    int remote_read_only,
    int verify_mode,
    int verbose,
    int disabled,
    int argc,
    const char *const *argv,
    char *result_json,
    size_t result_cap);

/* Legacy summary JSON API. Same buffer/truncation contract as above. */
FASTCI_FFI_API int fastci_ffi_ccache_summary(
    const char *cache_dir,
    char *result_json,
    size_t result_cap);

/* Heap-allocated JSON variants recommended for language bindings.
 *
 * result_json must be non-NULL. At entry *result_json is set to NULL (and
 * *result_len to 0 when non-NULL). On return, except when status is
 * FCI_ERR_NOMEM or result_json is NULL, *result_json points to a complete,
 * NUL-terminated UTF-8 JSON document owned by the caller and must be freed
 * with fastci_ffi_free(); *result_len (optional) receives the byte length
 * excluding the terminator. Invalid command arguments are reported in the
 * JSON document and return code, not by failing to produce output.
 *
 * The exec helper has the same flat arguments/verify_mode rules as the legacy
 * function. */
FASTCI_FFI_API int fastci_ffi_ccache_exec_json(
    const char *cache_dir,
    const char *remote_url,
    const char *remote_token,
    const char *remote_sign_key,
    int remote_read_only,
    int verify_mode,
    int verbose,
    int disabled,
    int argc,
    const char *const *argv,
    char **result_json,
    size_t *result_len);

FASTCI_FFI_API int fastci_ffi_ccache_summary_json(
    const char *cache_dir,
    char **result_json,
    size_t *result_len);

#ifdef __cplusplus
}
#endif

#endif /* FCI_FFI_H */
