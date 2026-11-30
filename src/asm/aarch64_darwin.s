/* FastCi - ARM64 Mach-O assembly kernels for macOS Apple Silicon.
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
 *
 * Identical logic to src/asm/aarch64.s with Darwin Mach-O `_` symbol
 * prefixes and local labels (`L...`).
 */

.text

/* ============================================================================
 * 1. _fci_asm_blake3_rounds(uint32_t state[16], const uint32_t msg[16])
 * ============================================================================ */
.globl _fci_asm_blake3_rounds
.p2align 4
_fci_asm_blake3_rounds:
    ldr     q0, [x0, #0]
    ldr     q1, [x0, #16]
    ldr     q2, [x0, #32]
    ldr     q3, [x0, #48]

    ldr     q4, [x1, #0]
    ldr     q5, [x1, #16]
    ldr     q6, [x1, #32]
    ldr     q7, [x1, #48]

    /* Round 0 */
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

    /* Round 1 */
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

    /* Round 2 */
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

    /* Round 3 */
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

    /* Round 4 */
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

    /* Round 5 */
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

    /* Round 6 */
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

/* ============================================================================
 * 2. _fci_asm_crc32c_hw(uint32_t crc, const uint8_t *buf, size_t len)
 * ============================================================================ */
.globl _fci_asm_crc32c_hw
.p2align 4
_fci_asm_crc32c_hw:
Lcrc_32loop:
    cmp     x2, #32
    b.lo    Lcrc_qloop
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
    b       Lcrc_32loop
Lcrc_qloop:
    cmp     x2, #8
    b.lo    Lcrc_bloop
    ldr     x3, [x1]
    crc32cx w0, w0, x3
    add     x1, x1, #8
    sub     x2, x2, #8
    b       Lcrc_qloop
Lcrc_bloop:
    cbz     x2, Lcrc_done
    ldrb    w3, [x1]
    crc32cb w0, w0, w3
    add     x1, x1, #1
    sub     x2, x2, #1
    b       Lcrc_bloop
Lcrc_done:
    ret

/* ============================================================================
 * 3. _fci_asm_find_byte(const uint8_t *buf, size_t len, uint32_t needle)
 * ============================================================================ */
.globl _fci_asm_find_byte
.p2align 4
_fci_asm_find_byte:
    and     w2, w2, #0xFF
    mov     x3, #0
    cbz     x1, Lfb_done
    movz    x4, #0x0101
    movk    x4, #0x0101, lsl #16
    movk    x4, #0x0101, lsl #32
    movk    x4, #0x0101, lsl #48
    lsl     x5, x4, #7
    mul     x6, x2, x4
Lfb_swar16:
    sub     x7, x1, x3
    cmp     x7, #16
    b.lo    Lfb_swar8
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
    cbnz    x13, Lfb_hit16
    add     x3, x3, #16
    b       Lfb_swar16
Lfb_hit16:
    cbnz    x10, Lfb_hit
    rbit    x12, x12
    clz     x12, x12
    lsr     x12, x12, #3
    add     x3, x3, #8
    add     x0, x3, x12
    ret
Lfb_swar8:
    cmp     x7, #8
    b.lo    Lfb_tail
    add     x8, x0, x3
    ldr     x9, [x8]
    eor     x9, x9, x6
    sub     x10, x9, x4
    bic     x10, x10, x9
    ands    x10, x10, x5
    b.ne    Lfb_hit
    add     x3, x3, #8
Lfb_tail:
    cmp     x3, x1
    b.hs    Lfb_done
    add     x8, x0, x3
    ldrb    w9, [x8]
    cmp     w9, w2
    b.eq    Lfb_done
    add     x3, x3, #1
    b       Lfb_tail
Lfb_hit:
    rbit    x10, x10
    clz     x10, x10
    lsr     x10, x10, #3
    add     x0, x3, x10
    ret
Lfb_done:
    mov     x0, x3
    ret

/* ============================================================================
 * 4. _fci_asm_mix64(const uint8_t *buf, size_t len, uint64_t seed)
 * ============================================================================ */
.globl _fci_asm_mix64
.p2align 4
_fci_asm_mix64:
    movz    x3, #0x7C15
    movk    x3, #0x7F4A, lsl #16
    movk    x3, #0x79B9, lsl #32
    movk    x3, #0x9E37, lsl #48
    movz    x4, #0xE5B9
    movk    x4, #0x1CE4, lsl #16
    movk    x4, #0x476D, lsl #32
    movk    x4, #0xBF58, lsl #48
    movz    x5, #0x11EB
    movk    x5, #0x1331, lsl #16
    movk    x5, #0x49BB, lsl #32
    movk    x5, #0x94D0, lsl #48

    mul     x6, x1, x3
    eor     x6, x6, x2
Lmix_qloop:
    cmp     x1, #8
    b.lo    Lmix_bloop
    ldr     x7, [x0]
    eor     x6, x6, x7
    mul     x8, x6, x4
    umulh   x9, x6, x4
    eor     x6, x8, x9
    add     x0, x0, #8
    sub     x1, x1, #8
    b       Lmix_qloop
Lmix_bloop:
    cbz     x1, Lmix_fin
    ldrb    w7, [x0]
    eor     x6, x6, x7
    mul     x6, x6, x5
    eor     x6, x6, x6, lsr #31
    add     x0, x0, #1
    sub     x1, x1, #1
    b       Lmix_bloop
Lmix_fin:
    eor     x6, x6, x6, lsr #30
    mul     x6, x6, x4
    eor     x6, x6, x6, lsr #27
    mul     x6, x6, x5
    eor     x0, x6, x6, lsr #31
    ret
