# FastCi - x86_64 ELF assembly kernels (Fil-C SaRCAsm & native Linux GCC/Clang).
# Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
#
# Dual-compatible annotations:
#   - Under Fil-C, clang invokes SaRCAsm which parses function signature
#     annotations and instruments every memory access with InvisiCaps bounds checks.
#   - Under native Linux GCC/Clang, those annotations are standard line comments.
#
# All kernels are leaf functions with <= 3 arguments, zero callee-saved spills,
# zero stack allocations, and strictly bounded memory accesses.
#

.text

# ============================================================================
# 1. fci_asm_blake3_rounds(uint32_t state[16], const uint32_t msg[16])
#    Pure SSE2 7-round BLAKE3 permutation.
#    xmm0..xmm3 = 4x4 state rows; xmm4..xmm5 = mx/my; xmm6..xmm7 = scratch.
#    %rdi = state, %rsi = msg.
# ============================================================================
.globl fci_asm_blake3_rounds
.type fci_asm_blake3_rounds, @function
.p2align 4
fci_asm_blake3_rounds: #! void(ptr, ptr)
    movdqu  0(%rdi),  %xmm0
    movdqu  16(%rdi), %xmm1
    movdqu  32(%rdi), %xmm2
    movdqu  48(%rdi), %xmm3

    # ---- Round 0: [0,1,2,3,4,5,6,7 | 8,9,10,11,12,13,14,15] ----
    # Col mx=[0,2,4,6] my=[1,3,5,7]
    movl    0(%rsi),  %eax
    movl    8(%rsi),  %ecx
    movl    16(%rsi), %edx
    movl    24(%rsi), %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    4(%rsi),  %eax
    movl    12(%rsi), %ecx
    movl    20(%rsi), %edx
    movl    28(%rsi), %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    # Diagonalize
    pshufd  $0x39, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3

    # Diag mx=[8,10,12,14] my=[9,11,13,15]
    movl    32(%rsi), %eax
    movl    40(%rsi), %ecx
    movl    48(%rsi), %edx
    movl    56(%rsi), %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    36(%rsi), %eax
    movl    44(%rsi), %ecx
    movl    52(%rsi), %edx
    movl    60(%rsi), %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    # Undiagonalize
    pshufd  $0x93, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3

    # ---- Round 1: [2,6,3,10,7,0,4,13 | 1,11,12,5,9,14,15,8] ----
    # Col mx=[2,3,7,4] my=[6,10,0,13]
    movl    8(%rsi),  %eax
    movl    12(%rsi), %ecx
    movl    28(%rsi), %edx
    movl    16(%rsi), %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    24(%rsi), %eax
    movl    40(%rsi), %ecx
    movl    0(%rsi),  %edx
    movl    52(%rsi), %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    pshufd  $0x39, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3

    # Diag mx=[1,12,9,15] my=[11,5,14,8]
    movl    4(%rsi),  %eax
    movl    48(%rsi), %ecx
    movl    36(%rsi), %edx
    movl    60(%rsi), %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    44(%rsi), %eax
    movl    20(%rsi), %ecx
    movl    56(%rsi), %edx
    movl    32(%rsi), %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    pshufd  $0x93, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3

    # ---- Round 2: [3,4,10,12,13,2,7,14 | 6,5,9,0,11,15,8,1] ----
    # Col mx=[3,10,13,7] my=[4,12,2,14]
    movl    12(%rsi), %eax
    movl    40(%rsi), %ecx
    movl    52(%rsi), %edx
    movl    28(%rsi), %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    16(%rsi), %eax
    movl    48(%rsi), %ecx
    movl    8(%rsi),  %edx
    movl    56(%rsi), %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    pshufd  $0x39, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3

    # Diag mx=[6,9,11,8] my=[5,0,15,1]
    movl    24(%rsi), %eax
    movl    36(%rsi), %ecx
    movl    44(%rsi), %edx
    movl    32(%rsi), %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    20(%rsi), %eax
    movl    0(%rsi),  %ecx
    movl    60(%rsi), %edx
    movl    4(%rsi),  %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    pshufd  $0x93, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3

    # ---- Round 3: [10,7,12,9,14,3,13,15 | 4,0,11,2,5,8,1,6] ----
    # Col mx=[10,12,14,13] my=[7,9,3,15]
    movl    40(%rsi), %eax
    movl    48(%rsi), %ecx
    movl    56(%rsi), %edx
    movl    52(%rsi), %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    28(%rsi), %eax
    movl    36(%rsi), %ecx
    movl    12(%rsi), %edx
    movl    60(%rsi), %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    pshufd  $0x39, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3

    # Diag mx=[4,11,5,1] my=[0,2,8,6]
    movl    16(%rsi), %eax
    movl    44(%rsi), %ecx
    movl    20(%rsi), %edx
    movl    4(%rsi),  %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    0(%rsi),  %eax
    movl    8(%rsi),  %ecx
    movl    32(%rsi), %edx
    movl    24(%rsi), %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    pshufd  $0x93, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3

    # ---- Round 4: [12,13,9,11,15,10,14,8 | 7,2,5,3,0,1,6,4] ----
    # Col mx=[12,9,15,14] my=[13,11,10,8]
    movl    48(%rsi), %eax
    movl    36(%rsi), %ecx
    movl    60(%rsi), %edx
    movl    56(%rsi), %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    52(%rsi), %eax
    movl    44(%rsi), %ecx
    movl    40(%rsi), %edx
    movl    32(%rsi), %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    pshufd  $0x39, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3

    # Diag mx=[7,5,0,6] my=[2,3,1,4]
    movl    28(%rsi), %eax
    movl    20(%rsi), %ecx
    movl    0(%rsi),  %edx
    movl    24(%rsi), %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    8(%rsi),  %eax
    movl    12(%rsi), %ecx
    movl    4(%rsi),  %edx
    movl    16(%rsi), %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    pshufd  $0x93, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3

    # ---- Round 5: [9,14,11,5,8,12,15,1 | 13,3,0,10,2,6,4,7] ----
    # Col mx=[9,11,8,15] my=[14,5,12,1]
    movl    36(%rsi), %eax
    movl    44(%rsi), %ecx
    movl    32(%rsi), %edx
    movl    60(%rsi), %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    56(%rsi), %eax
    movl    20(%rsi), %ecx
    movl    48(%rsi), %edx
    movl    4(%rsi),  %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    pshufd  $0x39, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3

    # Diag mx=[13,0,2,4] my=[3,10,6,7]
    movl    52(%rsi), %eax
    movl    0(%rsi),  %ecx
    movl    8(%rsi),  %edx
    movl    16(%rsi), %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    12(%rsi), %eax
    movl    40(%rsi), %ecx
    movl    24(%rsi), %edx
    movl    28(%rsi), %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    pshufd  $0x93, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3

    # ---- Round 6: [11,15,5,0,1,9,8,6 | 14,10,2,12,3,4,7,13] ----
    # Col mx=[11,5,1,8] my=[15,0,9,6]
    movl    44(%rsi), %eax
    movl    20(%rsi), %ecx
    movl    4(%rsi),  %edx
    movl    32(%rsi), %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    60(%rsi), %eax
    movl    0(%rsi),  %ecx
    movl    36(%rsi), %edx
    movl    24(%rsi), %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    pshufd  $0x39, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3

    # Diag mx=[14,2,3,7] my=[10,12,4,13]
    movl    56(%rsi), %eax
    movl    8(%rsi),  %ecx
    movl    12(%rsi), %edx
    movl    28(%rsi), %r8d
    movd    %eax, %xmm4
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm4
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm4
    movl    40(%rsi), %eax
    movl    48(%rsi), %ecx
    movl    16(%rsi), %edx
    movl    52(%rsi), %r8d
    movd    %eax, %xmm5
    movd    %ecx, %xmm6
    punpckldq %xmm6, %xmm5
    movd    %edx, %xmm6
    movd    %r8d, %xmm7
    punpckldq %xmm7, %xmm6
    punpcklqdq %xmm6, %xmm5

    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $16, %xmm3
    pslld   $16, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $12, %xmm1
    pslld   $20, %xmm6
    por     %xmm6, %xmm1
    paddd   %xmm1, %xmm0
    paddd   %xmm5, %xmm0
    pxor    %xmm0, %xmm3
    movdqa  %xmm3, %xmm6
    psrld   $8, %xmm3
    pslld   $24, %xmm6
    por     %xmm6, %xmm3
    paddd   %xmm3, %xmm2
    pxor    %xmm2, %xmm1
    movdqa  %xmm1, %xmm6
    psrld   $7, %xmm1
    pslld   $25, %xmm6
    por     %xmm6, %xmm1

    pshufd  $0x93, %xmm1, %xmm1
    pshufd  $0x4e, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3

    movdqu  %xmm0, 0(%rdi)
    movdqu  %xmm1, 16(%rdi)
    movdqu  %xmm2, 32(%rdi)
    movdqu  %xmm3, 48(%rdi)
    ret
.size fci_asm_blake3_rounds, .-fci_asm_blake3_rounds

# ============================================================================
# 2. fci_asm_crc32c_hw(uint32_t crc, const uint8_t *buf, size_t len)
#    SSE4.2 hardware Castagnoli CRC32C (4x-unrolled 32-byte + 8-byte + 1-byte).
#    %edi = crc, %rsi = buf, %rdx = len -> %eax.
# ============================================================================
.globl fci_asm_crc32c_hw
.type fci_asm_crc32c_hw, @function
.p2align 4
fci_asm_crc32c_hw: #! uint32_t(uint32_t, ptr, size_t)
    movl    %edi, %eax
.Lcrc_32loop:
    cmpq    $32, %rdx
    jb      .Lcrc_qloop
    crc32q  0(%rsi), %rax
    crc32q  8(%rsi), %rax
    crc32q  16(%rsi), %rax
    crc32q  24(%rsi), %rax
    addq    $32, %rsi
    subq    $32, %rdx
    jmp     .Lcrc_32loop
.Lcrc_qloop:
    cmpq    $8, %rdx
    jb      .Lcrc_bloop
    crc32q  (%rsi), %rax
    addq    $8, %rsi
    subq    $8, %rdx
    jmp     .Lcrc_qloop
.Lcrc_bloop:
    testq   %rdx, %rdx
    jz      .Lcrc_done
    crc32b  (%rsi), %eax
    incq    %rsi
    decq    %rdx
    jmp     .Lcrc_bloop
.Lcrc_done:
    ret
.size fci_asm_crc32c_hw, .-fci_asm_crc32c_hw

# ============================================================================
# 3. fci_asm_find_byte(const uint8_t *buf, size_t len, uint32_t needle)
#    SSE2 2x-unrolled 32-byte/iter SIMD byte scanner, strictly bounded.
#    %rdi = buf, %rsi = len, %edx = needle -> %rax.
# ============================================================================
.globl fci_asm_find_byte
.type fci_asm_find_byte, @function
.p2align 4
fci_asm_find_byte: #! size_t(ptr, size_t, uint32_t)
    xorl    %eax, %eax
    andl    $0xFF, %edx
    testq   %rsi, %rsi
    jz      .Lfb_done
    movl    %edx, %ecx
    imull   $0x01010101, %ecx, %ecx
    movd    %ecx, %xmm0
    pshufd  $0x00, %xmm0, %xmm0
.Lfb_vec32:
    movq    %rsi, %r8
    subq    %rax, %r8
    cmpq    $32, %r8
    jb      .Lfb_vec16
    movdqu  0(%rdi,%rax,1), %xmm1
    movdqu  16(%rdi,%rax,1), %xmm2
    pcmpeqb %xmm0, %xmm1
    pcmpeqb %xmm0, %xmm2
    movdqa  %xmm1, %xmm3
    por     %xmm2, %xmm3
    pmovmskb %xmm3, %ecx
    testl   %ecx, %ecx
    jnz     .Lfb_hit32
    addq    $32, %rax
    jmp     .Lfb_vec32
.Lfb_hit32:
    pmovmskb %xmm1, %ecx
    testl   %ecx, %ecx
    jnz     .Lfb_hit
    pmovmskb %xmm2, %ecx
    bsfl    %ecx, %ecx
    leaq    16(%rax,%rcx,1), %rax
    ret
.Lfb_vec16:
    cmpq    $16, %r8
    jb      .Lfb_tail
    movdqu  (%rdi,%rax,1), %xmm1
    pcmpeqb %xmm0, %xmm1
    pmovmskb %xmm1, %ecx
    testl   %ecx, %ecx
    jnz     .Lfb_hit
    addq    $16, %rax
.Lfb_tail:
    cmpq    %rsi, %rax
    jae     .Lfb_done
    movzbl  (%rdi,%rax,1), %r8d
    cmpl    %edx, %r8d
    je      .Lfb_done
    incq    %rax
    jmp     .Lfb_tail
.Lfb_hit:
    bsfl    %ecx, %ecx
    addq    %rcx, %rax
.Lfb_done:
    ret
.size fci_asm_find_byte, .-fci_asm_find_byte

# ============================================================================
# 4. fci_asm_mix64(const uint8_t *buf, size_t len, uint64_t seed)
#    128-bit multiply-fold 64-bit hash.
#    %rdi = buf, %rsi = len, %rdx = seed -> %rax.
# ============================================================================
.globl fci_asm_mix64
.type fci_asm_mix64, @function
.p2align 4
fci_asm_mix64: #! uint64_t(ptr, size_t, uint64_t)
    movabsq $0x9E3779B97F4A7C15, %r8
    movabsq $0xBF58476D1CE4E5B9, %r9
    movabsq $0x94D049BB133111EB, %r10
    movq    %rsi, %rax
    imulq   %r8, %rax
    xorq    %rdx, %rax
.Lmix_qloop:
    cmpq    $8, %rsi
    jb      .Lmix_bloop
    xorq    (%rdi), %rax
    mulq    %r9
    xorq    %rdx, %rax
    addq    $8, %rdi
    subq    $8, %rsi
    jmp     .Lmix_qloop
.Lmix_bloop:
    testq   %rsi, %rsi
    jz      .Lmix_fin
    movzbq  (%rdi), %rcx
    xorq    %rcx, %rax
    imulq   %r10, %rax
    movq    %rax, %rcx
    shrq    $31, %rcx
    xorq    %rcx, %rax
    incq    %rdi
    decq    %rsi
    jmp     .Lmix_bloop
.Lmix_fin:
    movq    %rax, %rcx
    shrq    $30, %rcx
    xorq    %rcx, %rax
    imulq   %r9, %rax
    movq    %rax, %rcx
    shrq    $27, %rcx
    xorq    %rcx, %rax
    imulq   %r10, %rax
    movq    %rax, %rcx
    shrq    $31, %rcx
    xorq    %rcx, %rax
    ret
.size fci_asm_mix64, .-fci_asm_mix64

.section .note.GNU-stack,"",@progbits
