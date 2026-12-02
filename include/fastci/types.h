/* FastCi - Ultra-fast hardened C/Assembly CI/CD build infrastructure.
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 */
#ifndef FCI_TYPES_H
#define FCI_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define FCI_VERSION_MAJOR 0
#define FCI_VERSION_MINOR 2
#define FCI_VERSION_PATCH 0
#define FCI_VERSION_STRING "0.2.0"
#define FCI_VERSION_STR    FCI_VERSION_STRING

/* Compiler & Fil-C detection */
#if defined(__FILC__)
#  define FCI_FILC 1
#else
#  define FCI_FILC 0
#endif
#define FCI_IS_FILC FCI_FILC

#if defined(_MSC_VER)
#  define FCI_CC_MSVC 1
#elif defined(__clang__)
#  define FCI_CC_CLANG 1
#elif defined(__GNUC__)
#  define FCI_CC_GCC 1
#else
#  define FCI_CC_OTHER 1
#endif

/* OS detection */
#if defined(_WIN32) || defined(_WIN64)
#  define FCI_OS_WINDOWS 1
#elif defined(__APPLE__)
#  define FCI_OS_MACOS 1
#elif defined(__linux__)
#  define FCI_OS_LINUX 1
#else
#  define FCI_OS_POSIX 1
#endif

/* Architecture detection */
#if defined(__x86_64__) || defined(_M_X64)
#  define FCI_ARCH_X86_64 1
#  define FCI_ARCH_NAME "x86_64"
#elif defined(__aarch64__) || defined(_M_ARM64)
#  define FCI_ARCH_ARM64 1
#  define FCI_ARCH_NAME "aarch64"
#else
#  define FCI_ARCH_GENERIC 1
#  define FCI_ARCH_NAME "generic"
#endif

/* Compiler hints */
#if defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)
#  define FCI_INLINE     static inline __attribute__((always_inline))
#  define FCI_NOINLINE   __attribute__((noinline))
#  define FCI_LIKELY(x)  __builtin_expect(!!(x), 1)
#  define FCI_UNLIKELY(x) __builtin_expect(!!(x), 0)
#  define FCI_NODISCARD  __attribute__((warn_unused_result))
#  if defined(__MINGW32__)
/* MinGW builds use mingw-w64's C99 stdio (__USE_MINGW_ANSI_STDIO, see CMakeLists.txt);
 * plain `printf` would check against msvcrt's format rules and reject %zu. */
#    define FCI_PRINTF(f, a) __attribute__((format(gnu_printf, f, a)))
#  else
#    define FCI_PRINTF(f, a) __attribute__((format(printf, f, a)))
#  endif
#elif defined(FCI_CC_MSVC)
#  define FCI_INLINE     static __forceinline
#  define FCI_NOINLINE   __declspec(noinline)
#  define FCI_LIKELY(x)  (x)
#  define FCI_UNLIKELY(x) (x)
#  define FCI_NODISCARD  _Check_return_
#  define FCI_PRINTF(f, a)
#else
#  define FCI_INLINE     static inline
#  define FCI_NOINLINE
#  define FCI_LIKELY(x)  (x)
#  define FCI_UNLIKELY(x) (x)
#  define FCI_NODISCARD
#  define FCI_PRINTF(f, a)
#endif

/* Strict fixed-width compile-time invariants */
#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
_Static_assert(sizeof(uint8_t)  == 1, "uint8_t must be 1 byte");
_Static_assert(sizeof(uint16_t) == 2, "uint16_t must be 2 bytes");
_Static_assert(sizeof(uint32_t) == 4, "uint32_t must be 4 bytes");
_Static_assert(sizeof(uint64_t) == 8, "uint64_t must be 8 bytes");
_Static_assert(sizeof(int64_t)  == 8, "int64_t must be 8 bytes");
#endif

/* Hardened resource limits */
#define FCI_MAX_PATH           4096U
#define FCI_MAX_JOBS           1024U
#define FCI_MAX_DEPS_PER_JOB   64U
#define FCI_MAX_MATRIX_COMBOS  256U
#define FCI_MAX_MATRIX         FCI_MAX_MATRIX_COMBOS
#define FCI_MAX_ARGS           512U
#define FCI_MAX_ARGV           FCI_MAX_ARGS
#define FCI_MAX_ENV            128U
#define FCI_MAX_OUTPUTS        64U
#define FCI_MAX_INPUTS         128U
#define FCI_MAX_INCLUDE_DEPTH  64U
#define FCI_MAX_INCLUDE_FILES  16384U
#define FCI_MAX_LOG_BYTES      (16U * 1024U * 1024U)
#define FCI_MAX_MANIFEST_BYTES (8U * 1024U * 1024U)
#define FCI_MAX_ARCHIVE_BYTES  (2ULL * 1024ULL * 1024ULL * 1024ULL)
#define FCI_MAX_WORKERS        256U

/* Overflow-checked unsigned arithmetic */
FCI_INLINE bool fci_add_overflow_sz(size_t a, size_t b, size_t *out) {
#if (defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)) && !FCI_FILC
    return __builtin_add_overflow(a, b, out);
#else
    if (a > SIZE_MAX - b) {
        return true;
    }
    *out = a + b;
    return false;
#endif
}

FCI_INLINE bool fci_mul_overflow_sz(size_t a, size_t b, size_t *out) {
#if (defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)) && !FCI_FILC
    return __builtin_mul_overflow(a, b, out);
#else
    if (a != 0 && b > SIZE_MAX / a) {
        return true;
    }
    *out = a * b;
    return false;
#endif
}

FCI_INLINE bool fci_add_overflow_u64(uint64_t a, uint64_t b, uint64_t *out) {
    if (a > UINT64_MAX - b) {
        return true;
    }
    *out = a + b;
    return false;
}

/* Strict-aliasing-safe, alignment-safe little-endian loads & stores */
FCI_INLINE uint32_t fci_load_le32(const uint8_t *p) {
    return ((uint32_t)p[0])
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

FCI_INLINE uint64_t fci_load_le64(const uint8_t *p) {
    return ((uint64_t)p[0])
         | ((uint64_t)p[1] << 8)
         | ((uint64_t)p[2] << 16)
         | ((uint64_t)p[3] << 24)
         | ((uint64_t)p[4] << 32)
         | ((uint64_t)p[5] << 40)
         | ((uint64_t)p[6] << 48)
         | ((uint64_t)p[7] << 56);
}

FCI_INLINE void fci_store_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

FCI_INLINE void fci_store_le64(uint8_t *p, uint64_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
    p[4] = (uint8_t)((v >> 32) & 0xFFU);
    p[5] = (uint8_t)((v >> 40) & 0xFFU);
    p[6] = (uint8_t)((v >> 48) & 0xFFU);
    p[7] = (uint8_t)((v >> 56) & 0xFFU);
}

#endif /* FCI_TYPES_H */
