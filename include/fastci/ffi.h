/* FastCi - C ABI for native FFI integrations.
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only
 *
 * The ABI exposes FastCi's in-process compiler cache and cache telemetry so a
 * host can drive builds through native calls instead of spawning the CLI.
 * Output strings are UTF-8 JSON written into caller-owned buffers.
 */
#ifndef FCI_FFI_H
#define FCI_FFI_H

#include <stddef.h>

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

/* FastCi version string, e.g. "0.4.2". */
FASTCI_FFI_API const char *fastci_ffi_version(void);

/* Default cache directory selected by FastCi (env/home based). */
FASTCI_FFI_API const char *fastci_ffi_default_cache_dir(void);

/* Human-readable text for a fci_status_t code. */
FASTCI_FFI_API const char *fastci_ffi_status_str(int status);

/* Run argv[0..argc) through the FastCi compiler cache (same engine as
 * `fastci wrap` / CMAKE_C_COMPILER_LAUNCHER / RUSTC_WRAPPER).
 *
 * verify_mode: -1 keeps the environment/default, 0=fast, 1=sample, 2=strict.
 * On return, result_json receives a JSON object with the status, any error
 * message and the fci_ccache_stats_t fields (cache_hit, key_hex, timings...).
 * Returns the fci_status_t code (0 = FCI_OK). */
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

/* Read the aggregated `fastci cache stats` counters into result_json. */
FASTCI_FFI_API int fastci_ffi_ccache_summary(
    const char *cache_dir,
    char *result_json,
    size_t result_cap);

#ifdef __cplusplus
}
#endif

#endif /* FCI_FFI_H */
