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
 *    Pure ARMv8 NEON 7-round BLAKE3 permutation.
 *    v0..v3  = 4x4 state rows
 *    v4..v7  = 16 message words [m0..m3, m4..m7, m8..m11, m12..m15]
 *    v16,v17 = mx, my; v18 = rotate scratch (all caller-saved AAPCS64).
 *    x0 = state, x1 = msg.
 * ============================================================================ */
.globl fci_asm_blake3_rounds
.type fci_asm_blake3_rounds, %function
.p2align 4
fci_asm_blake3_rounds: //! void(ptr, ptr)
    ldr     q0, [x0, #0]
    ldr     q1, [x0, #16]
    ldr     q2, [x0, #32]
    ldr     q3, [x0, #48]

    ldr     q4, [x1, #0]
    ldr     q5, [x1, #16]
    ldr     q6, [x1, #32]
    ldr     q7, [x1, #48]

    /* ---- Round 0: [0,1,2,3,4,5,6,7 | 8,9,10,11,12,13,14,15] ---- */
    /* Col mx=[0,2,4,6] my=[1,3,5,7] */
    ins     v16.s[0], v4.s[0]
    ins     v16.s[1], v4.s[2]
    ins     v16.s[2], v5.s[0]
    ins     v16.s[3], v5.s[2]
    ins     v17.s[0], v4.s[1]
    ins     v17.s[1], v4.s[3]
    ins     v17.s[2], v5.s[1]
    ins     v17.s[3], v5.s[3]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #4
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #12

    /* Diag mx=[8,10,12,14] my=[9,11,13,15] */
    ins     v16.s[0], v6.s[0]
    ins     v16.s[1], v6.s[2]
    ins     v16.s[2], v7.s[0]
    ins     v16.s[3], v7.s[2]
    ins     v17.s[0], v6.s[1]
    ins     v17.s[1], v6.s[3]
    ins     v17.s[2], v7.s[1]
    ins     v17.s[3], v7.s[3]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #12
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #4

    /* ---- Round 1: [2,6,3,10,7,0,4,13 | 1,11,12,5,9,14,15,8] ---- */
    /* Col mx=[2,3,7,4] my=[6,10,0,13] */
    ins     v16.s[0], v4.s[2]
    ins     v16.s[1], v4.s[3]
    ins     v16.s[2], v5.s[3]
    ins     v16.s[3], v5.s[0]
    ins     v17.s[0], v5.s[2]
    ins     v17.s[1], v6.s[2]
    ins     v17.s[2], v4.s[0]
    ins     v17.s[3], v7.s[1]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #4
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #12

    /* Diag mx=[1,12,9,15] my=[11,5,14,8] */
    ins     v16.s[0], v4.s[1]
    ins     v16.s[1], v7.s[0]
    ins     v16.s[2], v6.s[1]
    ins     v16.s[3], v7.s[3]
    ins     v17.s[0], v6.s[3]
    ins     v17.s[1], v5.s[1]
    ins     v17.s[2], v7.s[2]
    ins     v17.s[3], v6.s[0]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #12
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #4

    /* ---- Round 2: [3,4,10,12,13,2,7,14 | 6,5,9,0,11,15,8,1] ---- */
    /* Col mx=[3,10,13,7] my=[4,12,2,14] */
    ins     v16.s[0], v4.s[3]
    ins     v16.s[1], v6.s[2]
    ins     v16.s[2], v7.s[1]
    ins     v16.s[3], v5.s[3]
    ins     v17.s[0], v5.s[0]
    ins     v17.s[1], v7.s[0]
    ins     v17.s[2], v4.s[2]
    ins     v17.s[3], v7.s[2]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #4
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #12

    /* Diag mx=[6,9,11,8] my=[5,0,15,1] */
    ins     v16.s[0], v5.s[2]
    ins     v16.s[1], v6.s[1]
    ins     v16.s[2], v6.s[3]
    ins     v16.s[3], v6.s[0]
    ins     v17.s[0], v5.s[1]
    ins     v17.s[1], v4.s[0]
    ins     v17.s[2], v7.s[3]
    ins     v17.s[3], v4.s[1]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #12
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #4

    /* ---- Round 3: [10,7,12,9,14,3,13,15 | 4,0,11,2,5,8,1,6] ---- */
    /* Col mx=[10,12,14,13] my=[7,9,3,15] */
    ins     v16.s[0], v6.s[2]
    ins     v16.s[1], v7.s[0]
    ins     v16.s[2], v7.s[2]
    ins     v16.s[3], v7.s[1]
    ins     v17.s[0], v5.s[3]
    ins     v17.s[1], v6.s[1]
    ins     v17.s[2], v4.s[3]
    ins     v17.s[3], v7.s[3]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #4
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #12

    /* Diag mx=[4,11,5,1] my=[0,2,8,6] */
    ins     v16.s[0], v5.s[0]
    ins     v16.s[1], v6.s[3]
    ins     v16.s[2], v5.s[1]
    ins     v16.s[3], v4.s[1]
    ins     v17.s[0], v4.s[0]
    ins     v17.s[1], v4.s[2]
    ins     v17.s[2], v6.s[0]
    ins     v17.s[3], v5.s[2]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #12
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #4

    /* ---- Round 4: [12,13,9,11,15,10,14,8 | 7,2,5,3,0,1,6,4] ---- */
    /* Col mx=[12,9,15,14] my=[13,11,10,8] */
    ins     v16.s[0], v7.s[0]
    ins     v16.s[1], v6.s[1]
    ins     v16.s[2], v7.s[3]
    ins     v16.s[3], v7.s[2]
    ins     v17.s[0], v7.s[1]
    ins     v17.s[1], v6.s[3]
    ins     v17.s[2], v6.s[2]
    ins     v17.s[3], v6.s[0]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #4
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #12

    /* Diag mx=[7,5,0,6] my=[2,3,1,4] */
    ins     v16.s[0], v5.s[3]
    ins     v16.s[1], v5.s[1]
    ins     v16.s[2], v4.s[0]
    ins     v16.s[3], v5.s[2]
    ins     v17.s[0], v4.s[2]
    ins     v17.s[1], v4.s[3]
    ins     v17.s[2], v4.s[1]
    ins     v17.s[3], v5.s[0]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #12
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #4

    /* ---- Round 5: [9,14,11,5,8,12,15,1 | 13,3,0,10,2,6,4,7] ---- */
    /* Col mx=[9,11,8,15] my=[14,5,12,1] */
    ins     v16.s[0], v6.s[1]
    ins     v16.s[1], v6.s[3]
    ins     v16.s[2], v6.s[0]
    ins     v16.s[3], v7.s[3]
    ins     v17.s[0], v7.s[2]
    ins     v17.s[1], v5.s[1]
    ins     v17.s[2], v7.s[0]
    ins     v17.s[3], v4.s[1]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #4
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #12

    /* Diag mx=[13,0,2,4] my=[3,10,6,7] */
    ins     v16.s[0], v7.s[1]
    ins     v16.s[1], v4.s[0]
    ins     v16.s[2], v4.s[2]
    ins     v16.s[3], v5.s[0]
    ins     v17.s[0], v4.s[3]
    ins     v17.s[1], v6.s[2]
    ins     v17.s[2], v5.s[2]
    ins     v17.s[3], v5.s[3]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #12
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #4

    /* ---- Round 6: [11,15,5,0,1,9,8,6 | 14,10,2,12,3,4,7,13] ---- */
    /* Col mx=[11,5,1,8] my=[15,0,9,6] */
    ins     v16.s[0], v6.s[3]
    ins     v16.s[1], v5.s[1]
    ins     v16.s[2], v4.s[1]
    ins     v16.s[3], v6.s[0]
    ins     v17.s[0], v7.s[3]
    ins     v17.s[1], v4.s[0]
    ins     v17.s[2], v6.s[1]
    ins     v17.s[3], v5.s[2]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #4
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #12

    /* Diag mx=[14,2,3,7] my=[10,12,4,13] */
    ins     v16.s[0], v7.s[2]
    ins     v16.s[1], v4.s[2]
    ins     v16.s[2], v4.s[3]
    ins     v16.s[3], v5.s[3]
    ins     v17.s[0], v6.s[2]
    ins     v17.s[1], v7.s[0]
    ins     v17.s[2], v5.s[0]
    ins     v17.s[3], v7.s[1]

    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v16.4s
    eor     v3.16b, v3.16b, v0.16b
    rev32   v3.8h, v3.8h
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #12
    shl     v1.4s, v1.4s, #20
    orr     v1.16b, v1.16b, v18.16b
    add     v0.4s, v0.4s, v1.4s
    add     v0.4s, v0.4s, v17.4s
    eor     v3.16b, v3.16b, v0.16b
    ushr    v18.4s, v3.4s, #8
    shl     v3.4s, v3.4s, #24
    orr     v3.16b, v3.16b, v18.16b
    add     v2.4s, v2.4s, v3.4s
    eor     v1.16b, v1.16b, v2.16b
    ushr    v18.4s, v1.4s, #7
    shl     v1.4s, v1.4s, #25
    orr     v1.16b, v1.16b, v18.16b

    ext     v1.16b, v1.16b, v1.16b, #12
    ext     v2.16b, v2.16b, v2.16b, #8
    ext     v3.16b, v3.16b, v3.16b, #4

    str     q0, [x0, #0]
    str     q1, [x0, #16]
    str     q2, [x0, #32]
    str     q3, [x0, #48]
    ret
.size fci_asm_blake3_rounds, .-fci_asm_blake3_rounds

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
