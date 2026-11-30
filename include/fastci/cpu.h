/* FastCi - CPU feature detection and Fil-C Memory Safe Inline Assembly primitives.
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 *
 * All inline assembly in this header obeys Fil-C's Memory Safe Inline Assembly rules:
 *   - No memory accesses and no control flow inside asm blocks.
 *   - AT&T dialect on x86_64 with exact register constraints and explicit "cc" clobbers.
 *   - Register-only ALU/bitmath, cpuid/xgetbv, and architectural fences.
 */
#ifndef FCI_CPU_H
#define FCI_CPU_H

#include "fastci/types.h"

typedef struct {
    bool        has_sse2;
    bool        has_sse42;
    bool        has_avx2;
    bool        has_neon;
    bool        has_arm_crc32;
    bool        asm_compiled;
    bool        filc_runtime;
    uint32_t    logical_cpus;
    uint64_t    total_ram_mb;
    const char *arch_name;
    const char *compiler_name;
} fci_cpu_caps_t;

/* Compiler barrier (supported natively by Fil-C inline asm) */
FCI_INLINE void fci_compiler_barrier(void) {
#if defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)
    __asm__ volatile("" ::: "memory");
#elif defined(FCI_CC_MSVC)
    _ReadWriteBarrier();
#endif
}

/* Full memory fence (Fil-C Memory Safe Inline Assembly verified on x86_64 & ARM64) */
FCI_INLINE void fci_mem_fence(void) {
#if (defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)) && defined(FCI_ARCH_X86_64)
    __asm__ volatile("mfence" ::: "memory");
#elif (defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)) && defined(FCI_ARCH_ARM64)
    __asm__ volatile("dmb ish" ::: "memory");
#else
    fci_compiler_barrier();
#endif
}

/* 32-bit rotate right by compile-time constant using safe register-only inline asm */
FCI_INLINE uint32_t fci_rotr32_c(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32U - n));
}

FCI_INLINE uint32_t fci_rotr32_16(uint32_t x) {
#if (defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)) && defined(FCI_ARCH_X86_64)
    __asm__("rorl $16, %0" : "+r"(x) :: "cc");
    return x;
#elif (defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)) && defined(FCI_ARCH_ARM64)
    uint32_t out;
    __asm__("ror %w0, %w1, #16" : "=r"(out) : "r"(x));
    return out;
#else
    return fci_rotr32_c(x, 16U);
#endif
}

FCI_INLINE uint32_t fci_rotr32_12(uint32_t x) {
#if (defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)) && defined(FCI_ARCH_X86_64)
    __asm__("rorl $12, %0" : "+r"(x) :: "cc");
    return x;
#elif (defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)) && defined(FCI_ARCH_ARM64)
    uint32_t out;
    __asm__("ror %w0, %w1, #12" : "=r"(out) : "r"(x));
    return out;
#else
    return fci_rotr32_c(x, 12U);
#endif
}

FCI_INLINE uint32_t fci_rotr32_8(uint32_t x) {
#if (defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)) && defined(FCI_ARCH_X86_64)
    __asm__("rorl $8, %0" : "+r"(x) :: "cc");
    return x;
#elif (defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)) && defined(FCI_ARCH_ARM64)
    uint32_t out;
    __asm__("ror %w0, %w1, #8" : "=r"(out) : "r"(x));
    return out;
#else
    return fci_rotr32_c(x, 8U);
#endif
}

FCI_INLINE uint32_t fci_rotr32_7(uint32_t x) {
#if (defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)) && defined(FCI_ARCH_X86_64)
    __asm__("rorl $7, %0" : "+r"(x) :: "cc");
    return x;
#elif (defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)) && defined(FCI_ARCH_ARM64)
    uint32_t out;
    __asm__("ror %w0, %w1, #7" : "=r"(out) : "r"(x));
    return out;
#else
    return fci_rotr32_c(x, 7U);
#endif
}

/* Fil-C-safe x86_64 CPUID leaf query (no memory access, exact register constraints) */
#if (defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)) && defined(FCI_ARCH_X86_64)
FCI_INLINE void fci_x86_cpuid(uint32_t leaf, uint32_t subleaf,
                              uint32_t *eax, uint32_t *ebx,
                              uint32_t *ecx, uint32_t *edx) {
    uint32_t a = leaf;
    uint32_t b = 0;
    uint32_t c = subleaf;
    uint32_t d = 0;
    __asm__ volatile("cpuid"
                     : "+a"(a), "=b"(b), "+c"(c), "=d"(d)
                     :
                     : "cc");
    *eax = a;
    *ebx = b;
    *ecx = c;
    *edx = d;
}
#endif

/* Detect and cache CPU/runtime capabilities (thread-safe, idempotent). */
const fci_cpu_caps_t *fci_cpu_caps(void);

#endif /* FCI_CPU_H */
