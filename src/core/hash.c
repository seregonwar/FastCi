/* FastCi - BLAKE3-256, CRC32C, Mix64, byte scanner, and CPU runtime dispatch.
 * Copyright (c) 2026 Seregon.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#if !defined(_WIN32) && !defined(_WIN64)
#  ifndef _GNU_SOURCE
#    define _GNU_SOURCE
#  endif
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#  if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#    define _DARWIN_C_SOURCE
#  endif
#endif
#include "fastci/asm_kernels.h"
#include "fastci/cpu.h"
#include "fastci/hash.h"
#include "fastci/os.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(FCI_OS_WINDOWS)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include "win_wide.h"
#else
#  include <errno.h>
#  include <fcntl.h>
#  include <pthread.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

#if defined(FCI_CC_MSVC) && defined(FCI_ARCH_X86_64)
#  include <intrin.h>
#endif

#if defined(FCI_OS_LINUX) && defined(FCI_ARCH_ARM64)
#  include <sys/auxv.h>
#  ifndef AT_HWCAP
#    define AT_HWCAP 16
#  endif
#  ifndef HWCAP_CRC32
#    define HWCAP_CRC32 (1UL << 7)
#  endif
#endif

/* ============================================================================
 * CPU & Runtime Capability Detection
 * ============================================================================ */

static fci_cpu_caps_t g_cpu_caps;
#if defined(FCI_OS_WINDOWS)
static INIT_ONCE      g_cpu_once = INIT_ONCE_STATIC_INIT;
#else
static pthread_once_t g_cpu_once = PTHREAD_ONCE_INIT;
#endif

static void detect_cpu_once(void) {
    fci_cpu_caps_t c;
    memset(&c, 0, sizeof(c));

    c.arch_name    = FCI_ARCH_NAME;
    c.filc_runtime = (FCI_FILC != 0);
#if FCI_HAS_ASM_KERNELS
    c.asm_compiled = true;
#else
    c.asm_compiled = false;
#endif

#if FCI_FILC
    c.compiler_name = "Fil-C (clang + SaRCAsm)";
#elif defined(FCI_CC_CLANG)
    c.compiler_name = "Clang";
#elif defined(FCI_CC_GCC)
    c.compiler_name = "GCC";
#elif defined(FCI_CC_MSVC)
#  if FCI_HAS_ASM_KERNELS
    c.compiler_name = "MSVC + MASM64";
#  else
    c.compiler_name = "MSVC";
#  endif
#else
    c.compiler_name = "Unknown C17";
#endif

#if defined(FCI_ARCH_X86_64)
    c.has_sse2 = true;
#  if defined(FCI_CC_CLANG) || defined(FCI_CC_GCC)
    uint32_t eax = 0, ebx = 0, ecx = 0, edx = 0;
    fci_x86_cpuid(0, 0, &eax, &ebx, &ecx, &edx);
    uint32_t max_leaf = eax;
    if (max_leaf >= 1U) {
        fci_x86_cpuid(1, 0, &eax, &ebx, &ecx, &edx);
        c.has_sse2  = (edx & (1U << 26)) != 0;
        c.has_sse42 = (ecx & (1U << 20)) != 0;
    }
    if (max_leaf >= 7U) {
        fci_x86_cpuid(7, 0, &eax, &ebx, &ecx, &edx);
        c.has_avx2 = (ebx & (1U << 5)) != 0;
    }
#  elif defined(FCI_CC_MSVC)
    int info[4] = {0, 0, 0, 0};
    __cpuid(info, 0);
    int max_leaf = info[0];
    if (max_leaf >= 1) {
        __cpuid(info, 1);
        c.has_sse2  = ((uint32_t)info[3] & (1U << 26)) != 0;
        c.has_sse42 = ((uint32_t)info[2] & (1U << 20)) != 0;
    }
    if (max_leaf >= 7) {
        __cpuidex(info, 7, 0);
        c.has_avx2 = ((uint32_t)info[1] & (1U << 5)) != 0;
    }
#  endif
#elif defined(FCI_ARCH_ARM64)
    c.has_neon = true;
#  if defined(FCI_OS_LINUX)
    unsigned long hwcap = getauxval(AT_HWCAP);
    c.has_arm_crc32 = (hwcap & HWCAP_CRC32) != 0;
#  elif defined(FCI_OS_MACOS)
    c.has_arm_crc32 = true; /* Mandatory on Apple Silicon ARM64 */
#  else
    c.has_arm_crc32 = false;
#  endif
#endif

    c.logical_cpus = fci_os_cpu_count();
    c.total_ram_mb = fci_os_total_ram_mb();

    g_cpu_caps = c;
}

#if defined(FCI_OS_WINDOWS)
static BOOL CALLBACK detect_cpu_once_win(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    detect_cpu_once();
    return TRUE;
}
#endif

const fci_cpu_caps_t *fci_cpu_caps(void) {
#if defined(FCI_OS_WINDOWS)
    (void)InitOnceExecuteOnce(&g_cpu_once, detect_cpu_once_win, NULL, NULL);
#else
    (void)pthread_once(&g_cpu_once, detect_cpu_once);
#endif
    return &g_cpu_caps;
}

/* ============================================================================
 * Pure-C17 Reference Kernels (bit-identical to x86_64.s / aarch64.s)
 * ============================================================================ */

static const uint8_t k_b3_msg_schedule[7][16] = {
    { 0,  1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, 13, 14, 15},
    { 2,  6,  3, 10,  7,  0,  4, 13,  1, 11, 12,  5,  9, 14, 15,  8},
    { 3,  4, 10, 12, 13,  2,  7, 14,  6,  5,  9,  0, 11, 15,  8,  1},
    {10,  7, 12,  9, 14,  3, 13, 15,  4,  0, 11,  2,  5,  8,  1,  6},
    {12, 13,  9, 11, 15, 10, 14,  8,  7,  2,  5,  3,  0,  1,  6,  4},
    { 9, 14, 11,  5,  8, 12, 15,  1, 13,  3,  0, 10,  2,  6,  4,  7},
    {11, 15,  5,  0,  1,  9,  8,  6, 14, 10,  2, 12,  3,  4,  7, 13}
};

static inline void b3_g(uint32_t s[16], size_t a, size_t b, size_t c, size_t d,
                        uint32_t mx, uint32_t my) {
    s[a] = s[a] + s[b] + mx;
    s[d] = fci_rotr32_16(s[d] ^ s[a]);
    s[c] = s[c] + s[d];
    s[b] = fci_rotr32_12(s[b] ^ s[c]);
    s[a] = s[a] + s[b] + my;
    s[d] = fci_rotr32_8(s[d] ^ s[a]);
    s[c] = s[c] + s[d];
    s[b] = fci_rotr32_7(s[b] ^ s[c]);
}

void fci_c_blake3_rounds(uint32_t state[16], const uint32_t msg[16]) {
    for (size_t r = 0; r < 7U; ++r) {
        const uint8_t *sc = k_b3_msg_schedule[r];
        b3_g(state, 0, 4,  8, 12, msg[sc[0]],  msg[sc[1]]);
        b3_g(state, 1, 5,  9, 13, msg[sc[2]],  msg[sc[3]]);
        b3_g(state, 2, 6, 10, 14, msg[sc[4]],  msg[sc[5]]);
        b3_g(state, 3, 7, 11, 15, msg[sc[6]],  msg[sc[7]]);
        b3_g(state, 0, 5, 10, 15, msg[sc[8]],  msg[sc[9]]);
        b3_g(state, 1, 6, 11, 12, msg[sc[10]], msg[sc[11]]);
        b3_g(state, 2, 7,  8, 13, msg[sc[12]], msg[sc[13]]);
        b3_g(state, 3, 4,  9, 14, msg[sc[14]], msg[sc[15]]);
    }
}

/* Castagnoli polynomial 0x82F63B78 (reflected) lookup table, lazily built once */
static uint32_t       g_crc32c_tab[256];
#if defined(FCI_OS_WINDOWS)
static INIT_ONCE      g_crc32c_once = INIT_ONCE_STATIC_INIT;
#else
static pthread_once_t g_crc32c_once = PTHREAD_ONCE_INIT;
#endif

static void crc32c_init_table(void) {
    for (uint32_t i = 0; i < 256U; ++i) {
        uint32_t c = i;
        for (int b = 0; b < 8; ++b) {
            c = (c & 1U) ? (0x82F63B78U ^ (c >> 1)) : (c >> 1);
        }
        g_crc32c_tab[i] = c;
    }
}

#if defined(FCI_OS_WINDOWS)
static BOOL CALLBACK crc32c_init_once_win(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    crc32c_init_table();
    return TRUE;
}
#endif

uint32_t fci_c_crc32c(uint32_t crc, const uint8_t *buf, size_t len) {
#if defined(FCI_OS_WINDOWS)
    (void)InitOnceExecuteOnce(&g_crc32c_once, crc32c_init_once_win, NULL, NULL);
#else
    (void)pthread_once(&g_crc32c_once, crc32c_init_table);
#endif
    for (size_t i = 0; i < len; ++i) {
        crc = g_crc32c_tab[(crc ^ buf[i]) & 0xFFU] ^ (crc >> 8);
    }
    return crc;
}

size_t fci_c_find_byte(const uint8_t *buf, size_t len, uint32_t needle) {
    uint8_t n = (uint8_t)(needle & 0xFFU);
    for (size_t i = 0; i < len; ++i) {
        if (buf[i] == n) {
            return i;
        }
    }
    return len;
}

static inline uint64_t mul128_fold(uint64_t a, uint64_t b) {
#if defined(__SIZEOF_INT128__)
    __uint128_t p = (__uint128_t)a * (__uint128_t)b;
    return (uint64_t)p ^ (uint64_t)(p >> 64);
#else
    uint64_t a_lo = (uint32_t)a;
    uint64_t a_hi = a >> 32;
    uint64_t b_lo = (uint32_t)b;
    uint64_t b_hi = b >> 32;
    uint64_t p0   = a_lo * b_lo;
    uint64_t p1   = a_lo * b_hi;
    uint64_t p2   = a_hi * b_lo;
    uint64_t p3   = a_hi * b_hi;
    uint64_t mid  = (p0 >> 32) + (uint32_t)p1 + (uint32_t)p2;
    uint64_t lo   = (p0 & 0xFFFFFFFFULL) | (mid << 32);
    uint64_t hi   = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
    return lo ^ hi;
#endif
}

uint64_t fci_c_mix64(const uint8_t *buf, size_t len, uint64_t seed) {
    const uint64_t k0 = 0x9E3779B97F4A7C15ULL;
    const uint64_t k1 = 0xBF58476D1CE4E5B9ULL;
    const uint64_t k2 = 0x94D049BB133111EBULL;

    uint64_t h = seed ^ ((uint64_t)len * k0);
    while (len >= 8U) {
        uint64_t w = fci_load_le64(buf);
        h ^= w;
        h = mul128_fold(h, k1);
        buf += 8;
        len -= 8;
    }
    while (len > 0) {
        h ^= (uint64_t)(*buf++);
        h *= k2;
        h ^= (h >> 31);
        len--;
    }
    h ^= (h >> 30);
    h *= k1;
    h ^= (h >> 27);
    h *= k2;
    h ^= (h >> 31);
    return h;
}

/* ============================================================================
 * Dispatched Public Primitives
 * ============================================================================ */

uint32_t fci_crc32c_update(uint32_t prev_crc, const void *data, size_t len) {
    const uint8_t *p   = (const uint8_t *)data;
    uint32_t       raw = ~prev_crc;
    if (len == 0 || p == NULL) {
        return prev_crc;
    }
#if FCI_HAS_ASM_KERNELS
    const fci_cpu_caps_t *caps = fci_cpu_caps();
#  if defined(FCI_ARCH_X86_64)
    if (FCI_LIKELY(caps->has_sse42)) {
        return ~fci_asm_crc32c_hw(raw, p, len);
    }
#  elif defined(FCI_ARCH_ARM64)
    if (FCI_LIKELY(caps->has_arm_crc32)) {
        return ~fci_asm_crc32c_hw(raw, p, len);
    }
#  endif
#endif
    return ~fci_c_crc32c(raw, p, len);
}

uint32_t fci_crc32c(const void *data, size_t len) {
    return fci_crc32c_update(0U, data, len);
}

uint64_t fci_mix64(const void *data, size_t len, uint64_t seed) {
    const uint8_t *p = (const uint8_t *)data;
    if (p == NULL) {
        len = 0;
    }
#if FCI_HAS_ASM_KERNELS
    return fci_asm_mix64(p, len, seed);
#else
    return fci_c_mix64(p, len, seed);
#endif
}

size_t fci_find_byte(const uint8_t *buf, size_t len, uint8_t needle) {
    if (buf == NULL || len == 0) {
        return 0;
    }
#if FCI_HAS_ASM_KERNELS
    return fci_asm_find_byte(buf, len, (uint32_t)needle);
#else
    return fci_c_find_byte(buf, len, (uint32_t)needle);
#endif
}

/* ============================================================================
 * Spec-Compliant Streaming BLAKE3-256 (Merkle Tree)
 * ============================================================================ */

enum {
    B3_FLAG_CHUNK_START = 1U << 0,
    B3_FLAG_CHUNK_END   = 1U << 1,
    B3_FLAG_PARENT      = 1U << 2,
    B3_FLAG_ROOT        = 1U << 3,
    B3_FLAG_KEYED_HASH  = 1U << 4
};

static const uint32_t k_b3_iv[8] = {
    0x6A09E667U, 0xBB67AE85U, 0x3C6EF372U, 0xA54FF53AU,
    0x510E527FU, 0x9B05688CU, 0x1F83D9ABU, 0x5BE0CD19U
};

typedef struct {
    uint32_t input_cv[8];
    uint8_t  block[FCI_BLAKE3_BLOCK_LEN];
    uint8_t  block_len;
    uint64_t counter;
    uint8_t  flags;
} b3_output_t;

static void b3_compress(const uint32_t cv[8], const uint8_t block[64],
                        uint8_t block_len, uint64_t counter, uint8_t flags,
                        uint32_t out[16]) {
    uint32_t msg[16];
    for (size_t i = 0; i < 16U; ++i) {
        msg[i] = fci_load_le32(block + i * 4U);
    }

    uint32_t state[16];
    for (size_t i = 0; i < 8U; ++i) {
        state[i] = cv[i];
    }
    state[8]  = k_b3_iv[0];
    state[9]  = k_b3_iv[1];
    state[10] = k_b3_iv[2];
    state[11] = k_b3_iv[3];
    state[12] = (uint32_t)(counter & 0xFFFFFFFFULL);
    state[13] = (uint32_t)(counter >> 32);
    state[14] = (uint32_t)block_len;
    state[15] = (uint32_t)flags;

#if FCI_HAS_ASM_KERNELS
    fci_asm_blake3_rounds(state, msg);
#else
    fci_c_blake3_rounds(state, msg);
#endif

    for (size_t i = 0; i < 8U; ++i) {
        out[i]      = state[i] ^ state[i + 8U];
        out[i + 8U] = state[i + 8U] ^ cv[i];
    }
}

static void b3_output_cv(const b3_output_t *o, uint32_t cv_out[8]) {
    uint32_t words[16];
    b3_compress(o->input_cv, o->block, o->block_len, o->counter, o->flags, words);
    memcpy(cv_out, words, 8U * sizeof(uint32_t));
}

static void b3_output_root_bytes(const b3_output_t *o, uint8_t out[32]) {
    uint32_t words[16];
    b3_compress(o->input_cv, o->block, o->block_len, o->counter,
                (uint8_t)(o->flags | B3_FLAG_ROOT), words);
    for (size_t i = 0; i < 8U; ++i) {
        fci_store_le32(out + i * 4U, words[i]);
    }
}

static void b3_chunk_init(fci_b3_chunk_state_t *cs, const uint32_t key[8],
                          uint64_t chunk_counter, uint8_t flags) {
    memcpy(cs->cv, key, 8U * sizeof(uint32_t));
    cs->chunk_counter     = chunk_counter;
    memset(cs->buf, 0, sizeof(cs->buf));
    cs->buf_len           = 0;
    cs->blocks_compressed = 0;
    cs->flags             = flags;
}

static size_t b3_chunk_len(const fci_b3_chunk_state_t *cs) {
    return (size_t)FCI_BLAKE3_BLOCK_LEN * (size_t)cs->blocks_compressed + (size_t)cs->buf_len;
}

static void b3_chunk_update(fci_b3_chunk_state_t *cs, const uint8_t *in, size_t len) {
    while (len > 0) {
        if (cs->buf_len == FCI_BLAKE3_BLOCK_LEN) {
            uint8_t start_flag = (cs->blocks_compressed == 0) ? (uint8_t)B3_FLAG_CHUNK_START : 0U;
            uint32_t words[16];
            b3_compress(cs->cv, cs->buf, FCI_BLAKE3_BLOCK_LEN, cs->chunk_counter,
                        (uint8_t)(cs->flags | start_flag), words);
            memcpy(cs->cv, words, 8U * sizeof(uint32_t));
            cs->blocks_compressed++;
            cs->buf_len = 0;
        }
        /* Fast path: compress full 64-byte blocks directly from caller input without
         * copying through cs->buf (strictly > BLOCK_LEN leaves the final block in cs->buf). */
        while (cs->buf_len == 0U && len > FCI_BLAKE3_BLOCK_LEN) {
            uint8_t start_flag = (cs->blocks_compressed == 0) ? (uint8_t)B3_FLAG_CHUNK_START : 0U;
            uint32_t words[16];
            b3_compress(cs->cv, in, FCI_BLAKE3_BLOCK_LEN, cs->chunk_counter,
                        (uint8_t)(cs->flags | start_flag), words);
            memcpy(cs->cv, words, 8U * sizeof(uint32_t));
            cs->blocks_compressed++;
            in  += FCI_BLAKE3_BLOCK_LEN;
            len -= FCI_BLAKE3_BLOCK_LEN;
        }
        size_t want = FCI_BLAKE3_BLOCK_LEN - (size_t)cs->buf_len;
        size_t take = (len < want) ? len : want;
        memcpy(cs->buf + cs->buf_len, in, take);
        cs->buf_len = (uint8_t)(cs->buf_len + take);
        in += take;
        len -= take;
    }
}

static b3_output_t b3_chunk_output(const fci_b3_chunk_state_t *cs) {
    b3_output_t o;
    memcpy(o.input_cv, cs->cv, sizeof(o.input_cv));
    memcpy(o.block, cs->buf, sizeof(o.block));
    if (cs->buf_len < FCI_BLAKE3_BLOCK_LEN) {
        memset(o.block + cs->buf_len, 0, FCI_BLAKE3_BLOCK_LEN - cs->buf_len);
    }
    o.block_len = cs->buf_len;
    o.counter   = cs->chunk_counter;
    uint8_t start_flag = (cs->blocks_compressed == 0) ? (uint8_t)B3_FLAG_CHUNK_START : 0U;
    o.flags = (uint8_t)(cs->flags | start_flag | B3_FLAG_CHUNK_END);
    return o;
}

static b3_output_t b3_parent_output(const uint8_t left_cv[32], const uint8_t right_cv[32],
                                    const uint32_t key[8], uint8_t flags) {
    b3_output_t o;
    memcpy(o.input_cv, key, sizeof(o.input_cv));
    memcpy(o.block, left_cv, 32U);
    memcpy(o.block + 32U, right_cv, 32U);
    o.block_len = FCI_BLAKE3_BLOCK_LEN;
    o.counter   = 0;
    o.flags     = (uint8_t)(flags | B3_FLAG_PARENT);
    return o;
}

static void b3_cv_to_bytes(const uint32_t cv[8], uint8_t out[32]) {
    for (size_t i = 0; i < 8U; ++i) {
        fci_store_le32(out + i * 4U, cv[i]);
    }
}

void fci_c_blake3_hash4(uint32_t out_cvs[32],
                        const uint8_t *chunks4,
                        const uint32_t params[12]) {
    uint64_t base_counter = ((uint64_t)params[9] << 32) | (uint64_t)params[8];
    uint8_t  base_flags   = (uint8_t)(params[10] & 0xFFU);
    for (size_t ch = 0; ch < 4U; ++ch) {
        uint32_t cv[8];
        memcpy(cv, params, 8U * sizeof(uint32_t));
        const uint8_t *chunk = chunks4 + ch * FCI_BLAKE3_CHUNK_LEN;
        uint64_t       ctr   = base_counter + (uint64_t)ch;
        for (size_t blk = 0; blk < 16U; ++blk) {
            uint8_t fl = base_flags;
            if (blk == 0U) {
                fl = (uint8_t)(fl | B3_FLAG_CHUNK_START);
            }
            if (blk == 15U) {
                fl = (uint8_t)(fl | B3_FLAG_CHUNK_END);
            }
            uint32_t words[16];
            b3_compress(cv, chunk + blk * FCI_BLAKE3_BLOCK_LEN,
                        FCI_BLAKE3_BLOCK_LEN, ctr, fl, words);
            memcpy(cv, words, 8U * sizeof(uint32_t));
        }
        memcpy(out_cvs + ch * 8U, cv, 8U * sizeof(uint32_t));
    }
}

static void b3_push_cv(fci_blake3_t *self, const uint8_t cv[32]) {
    memcpy(&self->cv_stack[(size_t)self->cv_stack_len * 32U], cv, 32U);
    self->cv_stack_len++;
}

static void b3_pop_cv(fci_blake3_t *self, uint8_t out[32]) {
    self->cv_stack_len--;
    memcpy(out, &self->cv_stack[(size_t)self->cv_stack_len * 32U], 32U);
}

static void b3_add_chunk_cv(fci_blake3_t *self, uint8_t new_cv[32], uint64_t total_chunks) {
    while ((total_chunks & 1ULL) == 0ULL) {
        uint8_t left_cv[32];
        b3_pop_cv(self, left_cv);
        b3_output_t parent = b3_parent_output(left_cv, new_cv, self->key, self->chunk.flags);
        uint32_t    pcv[8];
        b3_output_cv(&parent, pcv);
        b3_cv_to_bytes(pcv, new_cv);
        total_chunks >>= 1;
    }
    b3_push_cv(self, new_cv);
}

void fci_blake3_init(fci_blake3_t *self) {
    if (self == NULL) {
        return;
    }
    memcpy(self->key, k_b3_iv, sizeof(self->key));
    b3_chunk_init(&self->chunk, self->key, 0, 0);
    self->cv_stack_len = 0;
}

void fci_blake3_init_keyed(fci_blake3_t *self, const uint8_t key[FCI_BLAKE3_OUT_LEN]) {
    if (self == NULL || key == NULL) {
        return;
    }
    for (size_t i = 0U; i < 8U; ++i) {
        self->key[i] = fci_load_le32(key + i * 4U);
    }
    b3_chunk_init(&self->chunk, self->key, 0, (uint8_t)B3_FLAG_KEYED_HASH);
    self->cv_stack_len = 0;
}

void fci_blake3_update(fci_blake3_t *self, const void *input, size_t input_len) {
    if (self == NULL || input == NULL || input_len == 0) {
        return;
    }
    const uint8_t *in = (const uint8_t *)input;
    while (input_len > 0) {
        if (b3_chunk_len(&self->chunk) == FCI_BLAKE3_CHUNK_LEN) {
            b3_output_t chunk_out = b3_chunk_output(&self->chunk);
            uint32_t    cv_words[8];
            uint8_t     cv_bytes[32];
            b3_output_cv(&chunk_out, cv_words);
            b3_cv_to_bytes(cv_words, cv_bytes);
            uint64_t total_chunks = self->chunk.chunk_counter + 1ULL;
            b3_add_chunk_cv(self, cv_bytes, total_chunks);
            b3_chunk_init(&self->chunk, self->key, total_chunks, self->chunk.flags);
        }
#if FCI_HAS_ASM_KERNELS
        /* 4-way SIMD batch path: when at a clean chunk boundary and strictly more than
         * 4 full chunks remain (guaranteeing at least 1 trailing byte so none of these
         * 4 chunks can be the sole root chunk), compress 4 chunks (4096 B) in parallel.
         * The vector kernel requires an aligned input pointer; arbitrary callers may
         * hash a slice starting mid-buffer, so fall back to the scalar path for those. */
        while (b3_chunk_len(&self->chunk) == 0U &&
               input_len > 4U * FCI_BLAKE3_CHUNK_LEN &&
               ((uintptr_t)in & 7U) == 0U &&
               (uint32_t)(self->chunk.chunk_counter & 0xFFFFFFFFULL) <= 0xFFFFFFFCU) {
            uint32_t params[12];
            uint32_t cvs[32];
            memcpy(params, self->key, 8U * sizeof(uint32_t));
            params[8]  = (uint32_t)(self->chunk.chunk_counter & 0xFFFFFFFFULL);
            params[9]  = (uint32_t)(self->chunk.chunk_counter >> 32);
            params[10] = (uint32_t)self->chunk.flags;
            params[11] = 0U;

            fci_asm_blake3_hash4(cvs, in, params);

            uint64_t base_ctr = self->chunk.chunk_counter;
            for (size_t ch = 0; ch < 4U; ++ch) {
                uint8_t cv_bytes[32];
                b3_cv_to_bytes(&cvs[ch * 8U], cv_bytes);
                b3_add_chunk_cv(self, cv_bytes, base_ctr + (uint64_t)ch + 1ULL);
            }
            b3_chunk_init(&self->chunk, self->key, base_ctr + 4ULL, self->chunk.flags);
            in        += 4U * FCI_BLAKE3_CHUNK_LEN;
            input_len -= 4U * FCI_BLAKE3_CHUNK_LEN;
        }
#endif
        size_t want = FCI_BLAKE3_CHUNK_LEN - b3_chunk_len(&self->chunk);
        size_t take = (input_len < want) ? input_len : want;
        b3_chunk_update(&self->chunk, in, take);
        in += take;
        input_len -= take;
    }
}

void fci_blake3_final(const fci_blake3_t *self, fci_digest_t *out) {
    if (self == NULL || out == NULL) {
        return;
    }
    b3_output_t output = b3_chunk_output(&self->chunk);
    size_t      rem    = (size_t)self->cv_stack_len;
    while (rem > 0) {
        rem--;
        uint32_t right_words[8];
        uint8_t  right_bytes[32];
        b3_output_cv(&output, right_words);
        b3_cv_to_bytes(right_words, right_bytes);
        output = b3_parent_output(&self->cv_stack[rem * 32U], right_bytes,
                                  self->key, self->chunk.flags);
    }
    b3_output_root_bytes(&output, out->bytes);
}

void fci_blake3_hash(const void *input, size_t input_len, fci_digest_t *out) {
    fci_blake3_t ctx;
    fci_blake3_init(&ctx);
    fci_blake3_update(&ctx, input, input_len);
    fci_blake3_final(&ctx, out);
}

void fci_blake3_keyed(const uint8_t key[FCI_BLAKE3_OUT_LEN],
                      const void *input, size_t input_len, fci_digest_t *out) {
    if (key == NULL || out == NULL) {
        return;
    }
    fci_blake3_t ctx;
    fci_blake3_init_keyed(&ctx, key);
    fci_blake3_update(&ctx, input, input_len);
    fci_blake3_final(&ctx, out);
}

fci_status_t fci_blake3_file(const char *path, fci_digest_t *out, uint64_t *bytes_out, fci_err_t *err) {
    if (path == NULL || out == NULL) {
        return fci_err_set(err, FCI_ERR_INVAL, "null path or digest output");
    }

    /* 64 KiB stack buffer: avoids glibc/musl 256 KiB mmap/munmap churn and stdio
     * FILE buffering overhead on every hashed header and object file. */
    uint8_t buf[65536];

    fci_blake3_t ctx;
    fci_blake3_init(&ctx);
    uint64_t total = 0;

#if defined(FCI_OS_WINDOWS)
    HANDLE h = fci_win_open_file(path, GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN);
    if (h == INVALID_HANDLE_VALUE) {
        return fci_err_set(err, FCI_ERR_IO, "cannot open file for hashing: %s", path);
    }
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(h, buf, (DWORD)sizeof(buf), &got, NULL)) {
            CloseHandle(h);
            return fci_err_set(err, FCI_ERR_IO, "read error while hashing: %s", path);
        }
        if (got == 0) {
            break;
        }
        fci_blake3_update(&ctx, buf, (size_t)got);
        total += (uint64_t)got;
    }
    CloseHandle(h);
#else
    /* Open non-blocking first so FIFOs cannot stall the hasher, then require a
     * regular file (following symlinks) before streaming any bytes. */
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        return fci_err_set(err, FCI_ERR_IO, "cannot open file for hashing: %s", path);
    }
    struct stat sb;
    if (fstat(fd, &sb) != 0 || !S_ISREG(sb.st_mode)) {
        (void)close(fd);
        return fci_err_set(err, FCI_ERR_INVAL, "not a regular file: %s", path);
    }
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n > 0) {
            fci_blake3_update(&ctx, buf, (size_t)n);
            total += (uint64_t)n;
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            (void)close(fd);
            return fci_err_set(err, FCI_ERR_IO, "read error while hashing: %s", path);
        }
    }
    (void)close(fd);
#endif

    fci_blake3_final(&ctx, out);
    if (bytes_out != NULL) {
        *bytes_out = total;
    }
    return FCI_OK;
}

void fci_blake3_update_u64(fci_blake3_t *self, uint64_t v) {
    uint8_t buf[8];
    fci_store_le64(buf, v);
    fci_blake3_update(self, buf, sizeof(buf));
}

void fci_blake3_update_bytes(fci_blake3_t *self, const void *data, size_t len) {
    fci_blake3_update_u64(self, (uint64_t)len);
    if (len > 0 && data != NULL) {
        fci_blake3_update(self, data, len);
    }
}

void fci_blake3_update_str(fci_blake3_t *self, const char *s) {
    if (s == NULL) {
        fci_blake3_update_u64(self, UINT64_MAX);
        return;
    }
    fci_blake3_update_bytes(self, s, strlen(s));
}

void fci_digest_to_hex(const fci_digest_t *d, char out_hex[FCI_BLAKE3_HEX_LEN + 1]) {
    static const char k_hex[] = "0123456789abcdef";
    for (size_t i = 0; i < FCI_BLAKE3_OUT_LEN; ++i) {
        out_hex[i * 2U]      = k_hex[(d->bytes[i] >> 4) & 0x0FU];
        out_hex[i * 2U + 1U] = k_hex[d->bytes[i] & 0x0FU];
    }
    out_hex[FCI_BLAKE3_HEX_LEN] = '\0';
}

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool fci_digest_from_hex(const char *hex, fci_digest_t *out) {
    if (hex == NULL || out == NULL || strlen(hex) != FCI_BLAKE3_HEX_LEN) {
        return false;
    }
    for (size_t i = 0; i < FCI_BLAKE3_OUT_LEN; ++i) {
        int hi = hex_nibble(hex[i * 2U]);
        int lo = hex_nibble(hex[i * 2U + 1U]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out->bytes[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

bool fci_digest_eq(const fci_digest_t *a, const fci_digest_t *b) {
    if (a == NULL || b == NULL) {
        return false;
    }
    uint8_t diff = 0;
    for (size_t i = 0; i < FCI_BLAKE3_OUT_LEN; ++i) {
        diff |= (uint8_t)(a->bytes[i] ^ b->bytes[i]);
    }
    return diff == 0;
}

bool fci_is_hex64(const char *s) {
    if (s == NULL) {
        return false;
    }
    for (size_t i = 0U; i < FCI_BLAKE3_HEX_LEN; ++i) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return s[FCI_BLAKE3_HEX_LEN] == '\0';
}

bool fci_ct_str_eq(const char *a, const char *b) {
    if (a == NULL || b == NULL) {
        return false;
    }
    size_t  la   = strlen(a);
    size_t  lb   = strlen(b);
    size_t  n    = (la > lb) ? la : lb;
    uint8_t diff = (uint8_t)(la != lb);
    for (size_t i = 0U; i < n; ++i) {
        uint8_t ca = (i < la) ? (uint8_t)a[i] : 0U;
        uint8_t cb = (i < lb) ? (uint8_t)b[i] : 0U;
        diff |= (uint8_t)(ca ^ cb);
    }
    return diff == 0U;
}
