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
uint32_t fci_c_crc32c(uint32_t crc, const uint8_t *buf, size_t len);
size_t   fci_c_find_byte(const uint8_t *buf, size_t len, uint32_t needle);
uint64_t fci_c_mix64(const uint8_t *buf, size_t len, uint64_t seed);

#endif /* FCI_ASM_H */
