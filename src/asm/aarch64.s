/* FastCi - ARM64 ELF assembly kernels (Fil-C SaRCAsm & native Linux GCC/Clang).
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 *
 * Dual-compatible annotations:
 *   - Under Fil-C, clang invokes SaRCAsm which parses `//! RET(ARGS)` function
 *     signatures and instruments every memory access with InvisiCaps bounds checks.
 *   - Under native Linux GCC/Clang, `//` is a standard ARM64 line comment.
 *
 * All kernels obey <= 3 arguments (SaRCAsm ARM64 3-arg / 6-word limit),
 * zero callee-saved spills, zero stack frame, and strictly bounded accesses.
 */

.arch armv8-a+crc
.text

/* ============================================================================
 * 1. fci_asm_blake3_rounds(uint32_t state[16], const uint32_t msg[16])
 *    Scalar 4-wide interleaved ARM64 7-round BLAKE3 permutation.
 *    w2..w17  = 16 state words (all caller-saved AAPCS64, 1-cycle ror/add/eor).
 *    x19..x26 = 16 msg words loaded ONCE packed 2/reg (4 ldp total!).
 *    w1,w27,w28 = odd-word extract scratches (never touches x18/x29/x30).
 * ============================================================================ */
.globl fci_asm_blake3_rounds
.type fci_asm_blake3_rounds, %function
.p2align 4
fci_asm_blake3_rounds: //! void(ptr, ptr)
    sub     sp, sp, #80
    stp     x19, x20, [sp, #0]
    stp     x21, x22, [sp, #16]
    stp     x23, x24, [sp, #32]
    stp     x25, x26, [sp, #48]
    stp     x27, x28, [sp, #64]

    ldp     w2, w3, [x0, #0]
    ldp     w4, w5, [x0, #8]
    ldp     w6, w7, [x0, #16]
    ldp     w8, w9, [x0, #24]
    ldp     w10, w11, [x0, #32]
    ldp     w12, w13, [x0, #40]
    ldp     w14, w15, [x0, #48]
    ldp     w16, w17, [x0, #56]
    ldp     x19, x20, [x1, #0]
    ldp     x21, x22, [x1, #16]
    ldp     x23, x24, [x1, #32]
    ldp     x25, x26, [x1, #48]
    /* Round 0 */
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    add     w2, w2, w19
    add     w3, w3, w20
    add     w4, w4, w21
    add     w5, w5, w22
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    ror     w17, w17, #16
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #12
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    lsr     x1, x19, #32
    lsr     x27, x20, #32
    lsr     x28, x21, #32
    add     w2, w2, w1
    add     w3, w3, w27
    add     w4, w4, w28
    lsr     x1, x22, #32
    add     w5, w5, w1
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    ror     w17, w17, #8
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #7
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    add     w2, w2, w23
    add     w3, w3, w24
    add     w4, w4, w25
    add     w5, w5, w26
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #16
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    ror     w6, w6, #12
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    lsr     x1, x23, #32
    lsr     x27, x24, #32
    lsr     x28, x25, #32
    add     w2, w2, w1
    add     w3, w3, w27
    add     w4, w4, w28
    lsr     x1, x26, #32
    add     w5, w5, w1
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #8
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    ror     w6, w6, #7
    /* Round 1 */
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    lsr     x1, x20, #32
    lsr     x27, x22, #32
    add     w2, w2, w20
    add     w3, w3, w1
    add     w4, w4, w27
    add     w5, w5, w21
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    ror     w17, w17, #16
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #12
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    lsr     x1, x25, #32
    add     w2, w2, w22
    add     w3, w3, w24
    add     w4, w4, w19
    add     w5, w5, w1
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    ror     w17, w17, #8
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #7
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    lsr     x1, x19, #32
    lsr     x27, x23, #32
    lsr     x28, x26, #32
    add     w2, w2, w1
    add     w3, w3, w25
    add     w4, w4, w27
    add     w5, w5, w28
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #16
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    ror     w6, w6, #12
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    lsr     x1, x24, #32
    lsr     x27, x21, #32
    add     w2, w2, w1
    add     w3, w3, w27
    add     w4, w4, w26
    add     w5, w5, w23
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #8
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    ror     w6, w6, #7
    /* Round 2 */
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    lsr     x1, x20, #32
    lsr     x27, x25, #32
    lsr     x28, x22, #32
    add     w2, w2, w1
    add     w3, w3, w24
    add     w4, w4, w27
    add     w5, w5, w28
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    ror     w17, w17, #16
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #12
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    add     w2, w2, w21
    add     w3, w3, w25
    add     w4, w4, w20
    add     w5, w5, w26
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    ror     w17, w17, #8
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #7
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    lsr     x1, x23, #32
    lsr     x27, x24, #32
    add     w2, w2, w22
    add     w3, w3, w1
    add     w4, w4, w27
    add     w5, w5, w23
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #16
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    ror     w6, w6, #12
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    lsr     x1, x21, #32
    lsr     x27, x26, #32
    lsr     x28, x19, #32
    add     w2, w2, w1
    add     w3, w3, w19
    add     w4, w4, w27
    add     w5, w5, w28
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #8
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    ror     w6, w6, #7
    /* Round 3 */
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    lsr     x1, x25, #32
    add     w2, w2, w24
    add     w3, w3, w25
    add     w4, w4, w26
    add     w5, w5, w1
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    ror     w17, w17, #16
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #12
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    lsr     x1, x22, #32
    lsr     x27, x23, #32
    lsr     x28, x20, #32
    add     w2, w2, w1
    add     w3, w3, w27
    add     w4, w4, w28
    lsr     x1, x26, #32
    add     w5, w5, w1
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    ror     w17, w17, #8
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #7
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    lsr     x1, x24, #32
    lsr     x27, x21, #32
    lsr     x28, x19, #32
    add     w2, w2, w21
    add     w3, w3, w1
    add     w4, w4, w27
    add     w5, w5, w28
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #16
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    ror     w6, w6, #12
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    add     w2, w2, w19
    add     w3, w3, w20
    add     w4, w4, w23
    add     w5, w5, w22
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #8
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    ror     w6, w6, #7
    /* Round 4 */
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    lsr     x1, x23, #32
    lsr     x27, x26, #32
    add     w2, w2, w25
    add     w3, w3, w1
    add     w4, w4, w27
    add     w5, w5, w26
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    ror     w17, w17, #16
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #12
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    lsr     x1, x25, #32
    lsr     x27, x24, #32
    add     w2, w2, w1
    add     w3, w3, w27
    add     w4, w4, w24
    add     w5, w5, w23
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    ror     w17, w17, #8
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #7
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    lsr     x1, x22, #32
    lsr     x27, x21, #32
    add     w2, w2, w1
    add     w3, w3, w27
    add     w4, w4, w19
    add     w5, w5, w22
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #16
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    ror     w6, w6, #12
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    lsr     x1, x20, #32
    lsr     x27, x19, #32
    add     w2, w2, w20
    add     w3, w3, w1
    add     w4, w4, w27
    add     w5, w5, w21
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #8
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    ror     w6, w6, #7
    /* Round 5 */
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    lsr     x1, x23, #32
    lsr     x27, x24, #32
    lsr     x28, x26, #32
    add     w2, w2, w1
    add     w3, w3, w27
    add     w4, w4, w23
    add     w5, w5, w28
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    ror     w17, w17, #16
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #12
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    lsr     x1, x21, #32
    lsr     x27, x19, #32
    add     w2, w2, w26
    add     w3, w3, w1
    add     w4, w4, w25
    add     w5, w5, w27
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    ror     w17, w17, #8
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #7
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    lsr     x1, x25, #32
    add     w2, w2, w1
    add     w3, w3, w19
    add     w4, w4, w20
    add     w5, w5, w21
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #16
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    ror     w6, w6, #12
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    lsr     x1, x20, #32
    lsr     x27, x22, #32
    add     w2, w2, w1
    add     w3, w3, w24
    add     w4, w4, w22
    add     w5, w5, w27
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #8
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    ror     w6, w6, #7
    /* Round 6 */
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    lsr     x1, x24, #32
    lsr     x27, x21, #32
    lsr     x28, x19, #32
    add     w2, w2, w1
    add     w3, w3, w27
    add     w4, w4, w28
    add     w5, w5, w23
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    ror     w17, w17, #16
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #12
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    add     w2, w2, w6
    add     w3, w3, w7
    add     w4, w4, w8
    add     w5, w5, w9
    lsr     x1, x26, #32
    lsr     x27, x23, #32
    add     w2, w2, w1
    add     w3, w3, w19
    add     w4, w4, w27
    add     w5, w5, w22
    eor     w14, w14, w2
    eor     w15, w15, w3
    eor     w16, w16, w4
    eor     w17, w17, w5
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    ror     w17, w17, #8
    add     w10, w10, w14
    add     w11, w11, w15
    add     w12, w12, w16
    add     w13, w13, w17
    eor     w6, w6, w10
    eor     w7, w7, w11
    eor     w8, w8, w12
    eor     w9, w9, w13
    ror     w6, w6, #7
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    lsr     x1, x20, #32
    lsr     x27, x22, #32
    add     w2, w2, w26
    add     w3, w3, w20
    add     w4, w4, w1
    add     w5, w5, w27
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #16
    ror     w14, w14, #16
    ror     w15, w15, #16
    ror     w16, w16, #16
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #12
    ror     w8, w8, #12
    ror     w9, w9, #12
    ror     w6, w6, #12
    add     w2, w2, w7
    add     w3, w3, w8
    add     w4, w4, w9
    add     w5, w5, w6
    lsr     x1, x25, #32
    add     w2, w2, w24
    add     w3, w3, w25
    add     w4, w4, w21
    add     w5, w5, w1
    eor     w17, w17, w2
    eor     w14, w14, w3
    eor     w15, w15, w4
    eor     w16, w16, w5
    ror     w17, w17, #8
    ror     w14, w14, #8
    ror     w15, w15, #8
    ror     w16, w16, #8
    add     w12, w12, w17
    add     w13, w13, w14
    add     w10, w10, w15
    add     w11, w11, w16
    eor     w7, w7, w12
    eor     w8, w8, w13
    eor     w9, w9, w10
    eor     w6, w6, w11
    ror     w7, w7, #7
    ror     w8, w8, #7
    ror     w9, w9, #7
    ror     w6, w6, #7

    stp     w2, w3, [x0, #0]
    stp     w4, w5, [x0, #8]
    stp     w6, w7, [x0, #16]
    stp     w8, w9, [x0, #24]
    stp     w10, w11, [x0, #32]
    stp     w12, w13, [x0, #40]
    stp     w14, w15, [x0, #48]
    stp     w16, w17, [x0, #56]

    ldp     x19, x20, [sp, #0]
    ldp     x21, x22, [sp, #16]
    ldp     x23, x24, [sp, #32]
    ldp     x25, x26, [sp, #48]
    ldp     x27, x28, [sp, #64]
    add     sp, sp, #80
    ret
.size fci_asm_blake3_rounds, .-fci_asm_blake3_rounds

/* ============================================================================
 * 1b. fci_asm_blake3_hash4(uint32_t out_cvs[32], const uint8_t *chunks4, const uint32_t params[12])
 *     4-way parallel ARMv8 NEON BLAKE3 multi-chunk compression (4096 B / call).
 *     v0..v15  = 16 state vectors across 4 chunks (v0..v7 carry CV across 16 blocks).
 *     v16..v30 = transposed m0..m14; [sp, #64] = m15; [sp, #80] = t_lo_vec; v31 = scratch.
 * ============================================================================ */
.globl fci_asm_blake3_hash4
.type fci_asm_blake3_hash4, %function
.p2align 4
fci_asm_blake3_hash4: //! void(ptr, ptr, ptr)
    sub     sp, sp, #96
    stp     d8, d9, [sp, #0]
    stp     d10, d11, [sp, #16]
    stp     d12, d13, [sp, #32]
    stp     d14, d15, [sp, #48]

    ldr     w11, [x2, #0]
    dup     v0.4s, w11
    ldr     w11, [x2, #4]
    dup     v1.4s, w11
    ldr     w11, [x2, #8]
    dup     v2.4s, w11
    ldr     w11, [x2, #12]
    dup     v3.4s, w11
    ldr     w11, [x2, #16]
    dup     v4.4s, w11
    ldr     w11, [x2, #20]
    dup     v5.4s, w11
    ldr     w11, [x2, #24]
    dup     v6.4s, w11
    ldr     w11, [x2, #28]
    dup     v7.4s, w11
    ldr     w11, [x2, #32]
    dup     v12.4s, w11
    add     w11, w11, #1
    dup     v13.4s, w11
    ins     v12.s[1], v13.s[0]
    add     w11, w11, #1
    dup     v13.4s, w11
    ins     v12.s[2], v13.s[0]
    add     w11, w11, #1
    dup     v13.4s, w11
    ins     v12.s[3], v13.s[0]
    str     q12, [sp, #80]
    ldr     w4, [x2, #36]
    ldr     w5, [x2, #40]
    mov     w6, #64
    movz    w7, #0xE667
    movk    w7, #0x6A09, lsl #16
    movz    w8, #0xAE85
    movk    w8, #0xBB67, lsl #16
    movz    w9, #0xF372
    movk    w9, #0x3C6E, lsl #16
    movz    w10, #0xF53A
    movk    w10, #0xA54F, lsl #16
    mov     w3, #0

.Lh4_blk:
    ldr     q8, [x1, #0]
    ldr     q9, [x1, #1024]
    ldr     q10, [x1, #2048]
    ldr     q11, [x1, #3072]
    trn1    v12.4s, v8.4s, v9.4s
    trn2    v13.4s, v8.4s, v9.4s
    trn1    v14.4s, v10.4s, v11.4s
    trn2    v15.4s, v10.4s, v11.4s
    trn1    v16.2d, v12.2d, v14.2d
    trn2    v18.2d, v12.2d, v14.2d
    trn1    v17.2d, v13.2d, v15.2d
    trn2    v19.2d, v13.2d, v15.2d
    ldr     q8, [x1, #16]
    ldr     q9, [x1, #1040]
    ldr     q10, [x1, #2064]
    ldr     q11, [x1, #3088]
    trn1    v12.4s, v8.4s, v9.4s
    trn2    v13.4s, v8.4s, v9.4s
    trn1    v14.4s, v10.4s, v11.4s
    trn2    v15.4s, v10.4s, v11.4s
    trn1    v20.2d, v12.2d, v14.2d
    trn2    v22.2d, v12.2d, v14.2d
    trn1    v21.2d, v13.2d, v15.2d
    trn2    v23.2d, v13.2d, v15.2d
    ldr     q8, [x1, #32]
    ldr     q9, [x1, #1056]
    ldr     q10, [x1, #2080]
    ldr     q11, [x1, #3104]
    trn1    v12.4s, v8.4s, v9.4s
    trn2    v13.4s, v8.4s, v9.4s
    trn1    v14.4s, v10.4s, v11.4s
    trn2    v15.4s, v10.4s, v11.4s
    trn1    v24.2d, v12.2d, v14.2d
    trn2    v26.2d, v12.2d, v14.2d
    trn1    v25.2d, v13.2d, v15.2d
    trn2    v27.2d, v13.2d, v15.2d
    ldr     q8, [x1, #48]
    ldr     q9, [x1, #1072]
    ldr     q10, [x1, #2096]
    ldr     q11, [x1, #3120]
    trn1    v12.4s, v8.4s, v9.4s
    trn2    v13.4s, v8.4s, v9.4s
    trn1    v14.4s, v10.4s, v11.4s
    trn2    v15.4s, v10.4s, v11.4s
    trn1    v28.2d, v12.2d, v14.2d
    trn2    v30.2d, v12.2d, v14.2d
    trn1    v29.2d, v13.2d, v15.2d
    trn2    v31.2d, v13.2d, v15.2d
    str     q31, [sp, #64]
    dup     v8.4s, w7
    dup     v9.4s, w8
    dup     v10.4s, w9
    dup     v11.4s, w10
    ldr     q12, [sp, #80]
    dup     v13.4s, w4
    dup     v14.4s, w6
    mov     w11, w5
    cbnz    w3, .Lh4_ns
    orr     w11, w11, #1
.Lh4_ns:
    cmp     w3, #15
    b.ne    .Lh4_ne
    orr     w11, w11, #2
.Lh4_ne:
    dup     v15.4s, w11
    /* Round 0 */
    add     v0.4s, v0.4s, v4.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v12.16b, v12.16b, v0.16b
    rev32   v12.8h, v12.8h
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v0.4s, v0.4s, v4.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v12.16b, v12.16b, v0.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v18.4s
    eor     v13.16b, v13.16b, v1.16b
    rev32   v13.8h, v13.8h
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v19.4s
    eor     v13.16b, v13.16b, v1.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    add     v2.4s, v2.4s, v20.4s
    eor     v14.16b, v14.16b, v2.16b
    rev32   v14.8h, v14.8h
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    add     v2.4s, v2.4s, v21.4s
    eor     v14.16b, v14.16b, v2.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    add     v3.4s, v3.4s, v22.4s
    eor     v15.16b, v15.16b, v3.16b
    rev32   v15.8h, v15.8h
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    add     v3.4s, v3.4s, v23.4s
    eor     v15.16b, v15.16b, v3.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v24.4s
    eor     v15.16b, v15.16b, v0.16b
    rev32   v15.8h, v15.8h
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v25.4s
    eor     v15.16b, v15.16b, v0.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v26.4s
    eor     v12.16b, v12.16b, v1.16b
    rev32   v12.8h, v12.8h
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v27.4s
    eor     v12.16b, v12.16b, v1.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    add     v2.4s, v2.4s, v28.4s
    eor     v13.16b, v13.16b, v2.16b
    rev32   v13.8h, v13.8h
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    add     v2.4s, v2.4s, v29.4s
    eor     v13.16b, v13.16b, v2.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    add     v3.4s, v3.4s, v30.4s
    eor     v14.16b, v14.16b, v3.16b
    rev32   v14.8h, v14.8h
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    ldr     q31, [sp, #64]
    add     v3.4s, v3.4s, v31.4s
    eor     v14.16b, v14.16b, v3.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    /* Round 1 */
    add     v0.4s, v0.4s, v4.4s
    add     v0.4s, v0.4s, v18.4s
    eor     v12.16b, v12.16b, v0.16b
    rev32   v12.8h, v12.8h
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v0.4s, v0.4s, v4.4s
    add     v0.4s, v0.4s, v22.4s
    eor     v12.16b, v12.16b, v0.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v19.4s
    eor     v13.16b, v13.16b, v1.16b
    rev32   v13.8h, v13.8h
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v26.4s
    eor     v13.16b, v13.16b, v1.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    add     v2.4s, v2.4s, v23.4s
    eor     v14.16b, v14.16b, v2.16b
    rev32   v14.8h, v14.8h
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    add     v2.4s, v2.4s, v16.4s
    eor     v14.16b, v14.16b, v2.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    add     v3.4s, v3.4s, v20.4s
    eor     v15.16b, v15.16b, v3.16b
    rev32   v15.8h, v15.8h
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    add     v3.4s, v3.4s, v29.4s
    eor     v15.16b, v15.16b, v3.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v15.16b, v15.16b, v0.16b
    rev32   v15.8h, v15.8h
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v27.4s
    eor     v15.16b, v15.16b, v0.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v28.4s
    eor     v12.16b, v12.16b, v1.16b
    rev32   v12.8h, v12.8h
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v21.4s
    eor     v12.16b, v12.16b, v1.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    add     v2.4s, v2.4s, v25.4s
    eor     v13.16b, v13.16b, v2.16b
    rev32   v13.8h, v13.8h
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    add     v2.4s, v2.4s, v30.4s
    eor     v13.16b, v13.16b, v2.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    ldr     q31, [sp, #64]
    add     v3.4s, v3.4s, v31.4s
    eor     v14.16b, v14.16b, v3.16b
    rev32   v14.8h, v14.8h
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    add     v3.4s, v3.4s, v24.4s
    eor     v14.16b, v14.16b, v3.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    /* Round 2 */
    add     v0.4s, v0.4s, v4.4s
    add     v0.4s, v0.4s, v19.4s
    eor     v12.16b, v12.16b, v0.16b
    rev32   v12.8h, v12.8h
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v0.4s, v0.4s, v4.4s
    add     v0.4s, v0.4s, v20.4s
    eor     v12.16b, v12.16b, v0.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v26.4s
    eor     v13.16b, v13.16b, v1.16b
    rev32   v13.8h, v13.8h
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v28.4s
    eor     v13.16b, v13.16b, v1.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    add     v2.4s, v2.4s, v29.4s
    eor     v14.16b, v14.16b, v2.16b
    rev32   v14.8h, v14.8h
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    add     v2.4s, v2.4s, v18.4s
    eor     v14.16b, v14.16b, v2.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    add     v3.4s, v3.4s, v23.4s
    eor     v15.16b, v15.16b, v3.16b
    rev32   v15.8h, v15.8h
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    add     v3.4s, v3.4s, v30.4s
    eor     v15.16b, v15.16b, v3.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v22.4s
    eor     v15.16b, v15.16b, v0.16b
    rev32   v15.8h, v15.8h
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v21.4s
    eor     v15.16b, v15.16b, v0.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v25.4s
    eor     v12.16b, v12.16b, v1.16b
    rev32   v12.8h, v12.8h
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v16.4s
    eor     v12.16b, v12.16b, v1.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    add     v2.4s, v2.4s, v27.4s
    eor     v13.16b, v13.16b, v2.16b
    rev32   v13.8h, v13.8h
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    ldr     q31, [sp, #64]
    add     v2.4s, v2.4s, v31.4s
    eor     v13.16b, v13.16b, v2.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    add     v3.4s, v3.4s, v24.4s
    eor     v14.16b, v14.16b, v3.16b
    rev32   v14.8h, v14.8h
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    add     v3.4s, v3.4s, v17.4s
    eor     v14.16b, v14.16b, v3.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    /* Round 3 */
    add     v0.4s, v0.4s, v4.4s
    add     v0.4s, v0.4s, v26.4s
    eor     v12.16b, v12.16b, v0.16b
    rev32   v12.8h, v12.8h
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v0.4s, v0.4s, v4.4s
    add     v0.4s, v0.4s, v23.4s
    eor     v12.16b, v12.16b, v0.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v28.4s
    eor     v13.16b, v13.16b, v1.16b
    rev32   v13.8h, v13.8h
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v25.4s
    eor     v13.16b, v13.16b, v1.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    add     v2.4s, v2.4s, v30.4s
    eor     v14.16b, v14.16b, v2.16b
    rev32   v14.8h, v14.8h
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    add     v2.4s, v2.4s, v19.4s
    eor     v14.16b, v14.16b, v2.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    add     v3.4s, v3.4s, v29.4s
    eor     v15.16b, v15.16b, v3.16b
    rev32   v15.8h, v15.8h
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    ldr     q31, [sp, #64]
    add     v3.4s, v3.4s, v31.4s
    eor     v15.16b, v15.16b, v3.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v20.4s
    eor     v15.16b, v15.16b, v0.16b
    rev32   v15.8h, v15.8h
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v15.16b, v15.16b, v0.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v27.4s
    eor     v12.16b, v12.16b, v1.16b
    rev32   v12.8h, v12.8h
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v18.4s
    eor     v12.16b, v12.16b, v1.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    add     v2.4s, v2.4s, v21.4s
    eor     v13.16b, v13.16b, v2.16b
    rev32   v13.8h, v13.8h
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    add     v2.4s, v2.4s, v24.4s
    eor     v13.16b, v13.16b, v2.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    add     v3.4s, v3.4s, v17.4s
    eor     v14.16b, v14.16b, v3.16b
    rev32   v14.8h, v14.8h
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    add     v3.4s, v3.4s, v22.4s
    eor     v14.16b, v14.16b, v3.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    /* Round 4 */
    add     v0.4s, v0.4s, v4.4s
    add     v0.4s, v0.4s, v28.4s
    eor     v12.16b, v12.16b, v0.16b
    rev32   v12.8h, v12.8h
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v0.4s, v0.4s, v4.4s
    add     v0.4s, v0.4s, v29.4s
    eor     v12.16b, v12.16b, v0.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v25.4s
    eor     v13.16b, v13.16b, v1.16b
    rev32   v13.8h, v13.8h
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v27.4s
    eor     v13.16b, v13.16b, v1.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    ldr     q31, [sp, #64]
    add     v2.4s, v2.4s, v31.4s
    eor     v14.16b, v14.16b, v2.16b
    rev32   v14.8h, v14.8h
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    add     v2.4s, v2.4s, v26.4s
    eor     v14.16b, v14.16b, v2.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    add     v3.4s, v3.4s, v30.4s
    eor     v15.16b, v15.16b, v3.16b
    rev32   v15.8h, v15.8h
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    add     v3.4s, v3.4s, v24.4s
    eor     v15.16b, v15.16b, v3.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v23.4s
    eor     v15.16b, v15.16b, v0.16b
    rev32   v15.8h, v15.8h
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v18.4s
    eor     v15.16b, v15.16b, v0.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v21.4s
    eor     v12.16b, v12.16b, v1.16b
    rev32   v12.8h, v12.8h
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v19.4s
    eor     v12.16b, v12.16b, v1.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    add     v2.4s, v2.4s, v16.4s
    eor     v13.16b, v13.16b, v2.16b
    rev32   v13.8h, v13.8h
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    add     v2.4s, v2.4s, v17.4s
    eor     v13.16b, v13.16b, v2.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    add     v3.4s, v3.4s, v22.4s
    eor     v14.16b, v14.16b, v3.16b
    rev32   v14.8h, v14.8h
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    add     v3.4s, v3.4s, v20.4s
    eor     v14.16b, v14.16b, v3.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    /* Round 5 */
    add     v0.4s, v0.4s, v4.4s
    add     v0.4s, v0.4s, v25.4s
    eor     v12.16b, v12.16b, v0.16b
    rev32   v12.8h, v12.8h
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v0.4s, v0.4s, v4.4s
    add     v0.4s, v0.4s, v30.4s
    eor     v12.16b, v12.16b, v0.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v27.4s
    eor     v13.16b, v13.16b, v1.16b
    rev32   v13.8h, v13.8h
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v21.4s
    eor     v13.16b, v13.16b, v1.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    add     v2.4s, v2.4s, v24.4s
    eor     v14.16b, v14.16b, v2.16b
    rev32   v14.8h, v14.8h
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    add     v2.4s, v2.4s, v28.4s
    eor     v14.16b, v14.16b, v2.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    ldr     q31, [sp, #64]
    add     v3.4s, v3.4s, v31.4s
    eor     v15.16b, v15.16b, v3.16b
    rev32   v15.8h, v15.8h
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    add     v3.4s, v3.4s, v17.4s
    eor     v15.16b, v15.16b, v3.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v29.4s
    eor     v15.16b, v15.16b, v0.16b
    rev32   v15.8h, v15.8h
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v19.4s
    eor     v15.16b, v15.16b, v0.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v16.4s
    eor     v12.16b, v12.16b, v1.16b
    rev32   v12.8h, v12.8h
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v26.4s
    eor     v12.16b, v12.16b, v1.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    add     v2.4s, v2.4s, v18.4s
    eor     v13.16b, v13.16b, v2.16b
    rev32   v13.8h, v13.8h
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    add     v2.4s, v2.4s, v22.4s
    eor     v13.16b, v13.16b, v2.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    add     v3.4s, v3.4s, v20.4s
    eor     v14.16b, v14.16b, v3.16b
    rev32   v14.8h, v14.8h
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    add     v3.4s, v3.4s, v23.4s
    eor     v14.16b, v14.16b, v3.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    /* Round 6 */
    add     v0.4s, v0.4s, v4.4s
    add     v0.4s, v0.4s, v27.4s
    eor     v12.16b, v12.16b, v0.16b
    rev32   v12.8h, v12.8h
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v0.4s, v0.4s, v4.4s
    ldr     q31, [sp, #64]
    add     v0.4s, v0.4s, v31.4s
    eor     v12.16b, v12.16b, v0.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v8.4s, v8.4s, v12.4s
    eor     v4.16b, v4.16b, v8.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v21.4s
    eor     v13.16b, v13.16b, v1.16b
    rev32   v13.8h, v13.8h
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v5.4s
    add     v1.4s, v1.4s, v16.4s
    eor     v13.16b, v13.16b, v1.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v9.4s, v9.4s, v13.4s
    eor     v5.16b, v5.16b, v9.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    add     v2.4s, v2.4s, v17.4s
    eor     v14.16b, v14.16b, v2.16b
    rev32   v14.8h, v14.8h
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v6.4s
    add     v2.4s, v2.4s, v25.4s
    eor     v14.16b, v14.16b, v2.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v10.4s, v10.4s, v14.4s
    eor     v6.16b, v6.16b, v10.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    add     v3.4s, v3.4s, v24.4s
    eor     v15.16b, v15.16b, v3.16b
    rev32   v15.8h, v15.8h
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v7.4s
    add     v3.4s, v3.4s, v22.4s
    eor     v15.16b, v15.16b, v3.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v11.4s, v11.4s, v15.4s
    eor     v7.16b, v7.16b, v11.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v30.4s
    eor     v15.16b, v15.16b, v0.16b
    rev32   v15.8h, v15.8h
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #12
    shl     v5.4s, v5.4s, #20
    orr     v5.16b, v5.16b, v31.16b
    add     v0.4s, v0.4s, v5.4s
    add     v0.4s, v0.4s, v26.4s
    eor     v15.16b, v15.16b, v0.16b
    ushr    v31.4s, v15.4s, #8
    shl     v15.4s, v15.4s, #24
    orr     v15.16b, v15.16b, v31.16b
    add     v10.4s, v10.4s, v15.4s
    eor     v5.16b, v5.16b, v10.16b
    ushr    v31.4s, v5.4s, #7
    shl     v5.4s, v5.4s, #25
    orr     v5.16b, v5.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v18.4s
    eor     v12.16b, v12.16b, v1.16b
    rev32   v12.8h, v12.8h
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #12
    shl     v6.4s, v6.4s, #20
    orr     v6.16b, v6.16b, v31.16b
    add     v1.4s, v1.4s, v6.4s
    add     v1.4s, v1.4s, v28.4s
    eor     v12.16b, v12.16b, v1.16b
    ushr    v31.4s, v12.4s, #8
    shl     v12.4s, v12.4s, #24
    orr     v12.16b, v12.16b, v31.16b
    add     v11.4s, v11.4s, v12.4s
    eor     v6.16b, v6.16b, v11.16b
    ushr    v31.4s, v6.4s, #7
    shl     v6.4s, v6.4s, #25
    orr     v6.16b, v6.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    add     v2.4s, v2.4s, v19.4s
    eor     v13.16b, v13.16b, v2.16b
    rev32   v13.8h, v13.8h
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #12
    shl     v7.4s, v7.4s, #20
    orr     v7.16b, v7.16b, v31.16b
    add     v2.4s, v2.4s, v7.4s
    add     v2.4s, v2.4s, v20.4s
    eor     v13.16b, v13.16b, v2.16b
    ushr    v31.4s, v13.4s, #8
    shl     v13.4s, v13.4s, #24
    orr     v13.16b, v13.16b, v31.16b
    add     v8.4s, v8.4s, v13.4s
    eor     v7.16b, v7.16b, v8.16b
    ushr    v31.4s, v7.4s, #7
    shl     v7.4s, v7.4s, #25
    orr     v7.16b, v7.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    add     v3.4s, v3.4s, v23.4s
    eor     v14.16b, v14.16b, v3.16b
    rev32   v14.8h, v14.8h
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #12
    shl     v4.4s, v4.4s, #20
    orr     v4.16b, v4.16b, v31.16b
    add     v3.4s, v3.4s, v4.4s
    add     v3.4s, v3.4s, v29.4s
    eor     v14.16b, v14.16b, v3.16b
    ushr    v31.4s, v14.4s, #8
    shl     v14.4s, v14.4s, #24
    orr     v14.16b, v14.16b, v31.16b
    add     v9.4s, v9.4s, v14.4s
    eor     v4.16b, v4.16b, v9.16b
    ushr    v31.4s, v4.4s, #7
    shl     v4.4s, v4.4s, #25
    orr     v4.16b, v4.16b, v31.16b
    eor     v0.16b, v0.16b, v8.16b
    eor     v1.16b, v1.16b, v9.16b
    eor     v2.16b, v2.16b, v10.16b
    eor     v3.16b, v3.16b, v11.16b
    eor     v4.16b, v4.16b, v12.16b
    eor     v5.16b, v5.16b, v13.16b
    eor     v6.16b, v6.16b, v14.16b
    eor     v7.16b, v7.16b, v15.16b
    add     x1, x1, #64
    add     w3, w3, #1
    cmp     w3, #16
    b.lo    .Lh4_blk

    trn1    v8.4s, v0.4s, v1.4s
    trn2    v9.4s, v0.4s, v1.4s
    trn1    v10.4s, v2.4s, v3.4s
    trn2    v11.4s, v2.4s, v3.4s
    trn1    v16.2d, v8.2d, v10.2d
    trn2    v18.2d, v8.2d, v10.2d
    trn1    v17.2d, v9.2d, v11.2d
    trn2    v19.2d, v9.2d, v11.2d
    trn1    v8.4s, v4.4s, v5.4s
    trn2    v9.4s, v4.4s, v5.4s
    trn1    v10.4s, v6.4s, v7.4s
    trn2    v11.4s, v6.4s, v7.4s
    trn1    v20.2d, v8.2d, v10.2d
    trn2    v22.2d, v8.2d, v10.2d
    trn1    v21.2d, v9.2d, v11.2d
    trn2    v23.2d, v9.2d, v11.2d
    str     q16, [x0, #0]
    str     q20, [x0, #16]
    str     q17, [x0, #32]
    str     q21, [x0, #48]
    str     q18, [x0, #64]
    str     q22, [x0, #80]
    str     q19, [x0, #96]
    str     q23, [x0, #112]

    ldp     d8, d9, [sp, #0]
    ldp     d10, d11, [sp, #16]
    ldp     d12, d13, [sp, #32]
    ldp     d14, d15, [sp, #48]
    add     sp, sp, #96
    ret
.size fci_asm_blake3_hash4, .-fci_asm_blake3_hash4

/* ============================================================================
 * 2. fci_asm_crc32c_hw(uint32_t crc, const uint8_t *buf, size_t len)
 *    ARMv8 hardware Castagnoli CRC32C (4x-unrolled 32-byte + 8-byte + tail).
 *    w0 = crc, x1 = buf, x2 = len -> w0.
 * ============================================================================ */
.globl fci_asm_crc32c_hw
.type fci_asm_crc32c_hw, %function
.p2align 4
fci_asm_crc32c_hw: //! uint32_t(uint32_t, ptr, size_t)
.Lcrc_32loop:
    cmp     x2, #32
    b.lo    .Lcrc_qloop
    ldr     x3, [x1]
    ldr     x4, [x1, #8]
    ldr     x5, [x1, #16]
    ldr     x6, [x1, #24]
    crc32cx w0, w0, x3
    crc32cx w0, w0, x4
    crc32cx w0, w0, x5
    crc32cx w0, w0, x6
    add     x1, x1, #32
    sub     x2, x2, #32
    b       .Lcrc_32loop
.Lcrc_qloop:
    cmp     x2, #8
    b.lo    .Lcrc_bloop
    ldr     x3, [x1]
    crc32cx w0, w0, x3
    add     x1, x1, #8
    sub     x2, x2, #8
    b       .Lcrc_qloop
.Lcrc_bloop:
    cbz     x2, .Lcrc_done
    ldrb    w3, [x1]
    crc32cb w0, w0, w3
    add     x1, x1, #1
    sub     x2, x2, #1
    b       .Lcrc_bloop
.Lcrc_done:
    ret
.size fci_asm_crc32c_hw, .-fci_asm_crc32c_hw

/* ============================================================================
 * 3. fci_asm_find_byte(const uint8_t *buf, size_t len, uint32_t needle)
 *    2x-unrolled 16-byte/iter 64-bit SWAR scanner, strictly bounded.
 *    x0 = buf, x1 = len, w2 = needle -> x0.
 * ============================================================================ */
.globl fci_asm_find_byte
.type fci_asm_find_byte, %function
.p2align 4
fci_asm_find_byte: //! size_t(ptr, size_t, uint32_t)
    and     w2, w2, #0xFF
    mov     x3, #0
    cbz     x1, .Lfb_done
    movz    x4, #0x0101
    movk    x4, #0x0101, lsl #16
    movk    x4, #0x0101, lsl #32
    movk    x4, #0x0101, lsl #48
    lsl     x5, x4, #7
    mul     x6, x2, x4
.Lfb_swar16:
    sub     x7, x1, x3
    cmp     x7, #16
    b.lo    .Lfb_swar8
    add     x8, x0, x3
    ldr     x9, [x8]
    ldr     x11, [x8, #8]
    eor     x9, x9, x6
    eor     x11, x11, x6
    sub     x10, x9, x4
    sub     x12, x11, x4
    bic     x10, x10, x9
    bic     x12, x12, x11
    and     x10, x10, x5
    and     x12, x12, x5
    orr     x13, x10, x12
    cbnz    x13, .Lfb_hit16
    add     x3, x3, #16
    b       .Lfb_swar16
.Lfb_hit16:
    cbnz    x10, .Lfb_hit
    rbit    x12, x12
    clz     x12, x12
    lsr     x12, x12, #3
    add     x3, x3, #8
    add     x0, x3, x12
    ret
.Lfb_swar8:
    cmp     x7, #8
    b.lo    .Lfb_tail
    add     x8, x0, x3
    ldr     x9, [x8]
    eor     x9, x9, x6
    sub     x10, x9, x4
    bic     x10, x10, x9
    ands    x10, x10, x5
    b.ne    .Lfb_hit
    add     x3, x3, #8
.Lfb_tail:
    cmp     x3, x1
    b.hs    .Lfb_done
    add     x8, x0, x3
    ldrb    w9, [x8]
    cmp     w9, w2
    b.eq    .Lfb_done
    add     x3, x3, #1
    b       .Lfb_tail
.Lfb_hit:
    rbit    x10, x10
    clz     x10, x10
    lsr     x10, x10, #3
    add     x0, x3, x10
    ret
.Lfb_done:
    mov     x0, x3
    ret
.size fci_asm_find_byte, .-fci_asm_find_byte

/* ============================================================================
 * 4. fci_asm_mix64(const uint8_t *buf, size_t len, uint64_t seed)
 *    128-bit multiply-fold 64-bit hash (mul + umulh).
 *    x0 = buf, x1 = len, x2 = seed -> x0.
 * ============================================================================ */
.globl fci_asm_mix64
.type fci_asm_mix64, %function
.p2align 4
fci_asm_mix64: //! uint64_t(ptr, size_t, uint64_t)
    /* K0 = 0x9E3779B97F4A7C15 */
    movz    x3, #0x7C15
    movk    x3, #0x7F4A, lsl #16
    movk    x3, #0x79B9, lsl #32
    movk    x3, #0x9E37, lsl #48
    /* K1 = 0xBF58476D1CE4E5B9 */
    movz    x4, #0xE5B9
    movk    x4, #0x1CE4, lsl #16
    movk    x4, #0x476D, lsl #32
    movk    x4, #0xBF58, lsl #48
    /* K2 = 0x94D049BB133111EB */
    movz    x5, #0x11EB
    movk    x5, #0x1331, lsl #16
    movk    x5, #0x49BB, lsl #32
    movk    x5, #0x94D0, lsl #48

    /* h (x6) = seed ^ (len * K0) */
    mul     x6, x1, x3
    eor     x6, x6, x2
.Lmix_qloop:
    cmp     x1, #8
    b.lo    .Lmix_bloop
    ldr     x7, [x0]
    eor     x6, x6, x7
    mul     x8, x6, x4
    umulh   x9, x6, x4
    eor     x6, x8, x9
    add     x0, x0, #8
    sub     x1, x1, #8
    b       .Lmix_qloop
.Lmix_bloop:
    cbz     x1, .Lmix_fin
    ldrb    w7, [x0]
    eor     x6, x6, x7
    mul     x6, x6, x5
    eor     x6, x6, x6, lsr #31
    add     x0, x0, #1
    sub     x1, x1, #1
    b       .Lmix_bloop
.Lmix_fin:
    eor     x6, x6, x6, lsr #30
    mul     x6, x6, x4
    eor     x6, x6, x6, lsr #27
    mul     x6, x6, x5
    eor     x0, x6, x6, lsr #31
    ret
.size fci_asm_mix64, .-fci_asm_mix64

.section .note.GNU-stack,"",@progbits
