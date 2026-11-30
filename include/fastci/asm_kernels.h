/* FastCi - SaRCAsm / native assembly kernel declarations & C reference fallbacks.
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 *
 * Every assembly function obeys <= 3 arguments so it maps cleanly onto both
 * x86_64 System V / Fil-C SaRCAsm fast-CC AND ARM64 AAPCS64 / Fil-C SaRCAsm
 * (3-arg / 6-word limit). All memory reads/writes are strictly bounded to
 * caller-supplied buffers with zero over-reads (required by Fil-C InvisiCaps).
 */
#ifndef FCI_ASM_H
#define FCI_ASM_H

#include "fastci/types.h"

#if defined(FCI_USE_ASM) && (FCI_USE_ASM != 0)
#  define FCI_HAS_ASM_KERNELS 1
/* 7-round BLAKE3 permutation over 16x uint32 state in-place using 16x uint32 msg words.
 * Signature: void(ptr, ptr) */
extern void fci_asm_blake3_rounds(uint32_t state[16], const uint32_t msg[16]);

/* 4-way parallel SIMD BLAKE3 chunk compression over 4 contiguous 1024-byte chunks
 * (4096 bytes total), producing 4x 8-word (32-byte) chaining values in out_cvs[0..31].
 * params[0..7]  = key[0..7] (32-bit words)
 * params[8]     = base_counter low 32 bits (caller ensures params[8] <= 0xFFFFFFFCU)
 * params[9]     = base_counter high 32 bits
 * params[10]    = base flags (CHUNK_START/CHUNK_END applied per block internally)
 * params[11]    = reserved (0)
 * Signature: void(ptr, ptr, ptr) */
extern void fci_asm_blake3_hash4(uint32_t out_cvs[32],
                                 const uint8_t *chunks4,
                                 const uint32_t params[12]);

/* Hardware CRC32C (Castagnoli) over buf[0..len). Caller passes raw CRC state (~init)
 * and finalizes (~result). Must only be called when CPU supports SSE4.2 / ARMv8 CRC32.
 * Signature: uint32_t(uint32_t, ptr, size_t) */
extern uint32_t fci_asm_crc32c_hw(uint32_t crc, const uint8_t *buf, size_t len);

/* SIMD/SWAR byte scanner: returns first index i in [0, len) where buf[i] == (uint8_t)needle,
 * or len if not found. Strictly bounded to buf[0..len).
 * Signature: size_t(ptr, size_t, uint32_t) */
extern size_t fci_asm_find_byte(const uint8_t *buf, size_t len, uint32_t needle);

/* Fast 64-bit multiply-fold hash over buf[0..len) with seed.
 * Signature: uint64_t(ptr, size_t, uint64_t) */
extern uint64_t fci_asm_mix64(const uint8_t *buf, size_t len, uint64_t seed);
#else
#  define FCI_HAS_ASM_KERNELS 0
#endif

/* Bit-exact pure-C11 reference kernels (always compiled for fallback & differential tests) */
void     fci_c_blake3_rounds(uint32_t state[16], const uint32_t msg[16]);
void     fci_c_blake3_hash4(uint32_t out_cvs[32],
                            const uint8_t *chunks4,
                            const uint32_t params[12]);
uint32_t fci_c_crc32c(uint32_t crc, const uint8_t *buf, size_t len);
size_t   fci_c_find_byte(const uint8_t *buf, size_t len, uint32_t needle);
uint64_t fci_c_mix64(const uint8_t *buf, size_t len, uint64_t seed);

#endif /* FCI_ASM_H */
