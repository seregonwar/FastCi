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
#    Register-resident SSE2 7-round BLAKE3 permutation (zero stack frame).
#    xmm0..xmm3  = state rows V0..V3; xmm8..xmm11 = message rows M0..M3 (loaded ONCE).
#    xmm4..xmm7  = mx/my/scratch; 2-op rot16 via pshuflw+pshufhw; 13-op in-reg sigma.
#    %rdi = state, %rsi = msg.
# ============================================================================
.globl fci_asm_blake3_rounds
.type fci_asm_blake3_rounds, @function
.p2align 4
fci_asm_blake3_rounds: #! void(ptr, ptr)
    movdqu  0(%rdi), %xmm0
    movdqu  16(%rdi), %xmm1
    movdqu  32(%rdi), %xmm2
    movdqu  48(%rdi), %xmm3
    movdqu  0(%rsi), %xmm8
    movdqu  16(%rsi), %xmm9
    movdqu  32(%rsi), %xmm10
    movdqu  48(%rsi), %xmm11
    # ---- Round 0 ----
    movdqa  %xmm8, %xmm4
    shufps  $0x88, %xmm9, %xmm4
    movdqa  %xmm8, %xmm5
    shufps  $0xDD, %xmm9, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3
    movdqa  %xmm10, %xmm4
    shufps  $0x88, %xmm11, %xmm4
    movdqa  %xmm10, %xmm5
    shufps  $0xDD, %xmm11, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3
    # In-register BLAKE3 message permutation sigma(M0..M3)
    movdqa    %xmm8, %xmm4
    punpckhdq %xmm9, %xmm4
    punpckldq %xmm9, %xmm8
    movdqa    %xmm10, %xmm5
    punpckldq %xmm11, %xmm5
    punpckhdq %xmm11, %xmm10
    movdqa    %xmm4, %xmm9
    shufps    $0x4E, %xmm10, %xmm9
    movdqa    %xmm4, %xmm11
    shufps    $0x4B, %xmm8, %xmm11
    movdqa    %xmm8, %xmm6
    shufps    $0x7D, %xmm5, %xmm6
    movdqa    %xmm8, %xmm7
    shufps    $0xEE, %xmm10, %xmm7
    shufps    $0xD2, %xmm10, %xmm5
    movdqa    %xmm4, %xmm8
    shufps    $0x84, %xmm9, %xmm8
    movdqa    %xmm11, %xmm9
    shufps    $0x88, %xmm6, %xmm9
    movdqa    %xmm7, %xmm10
    shufps    $0x78, %xmm6, %xmm10
    pshufd    $0x78, %xmm5, %xmm11
    # ---- Round 1 ----
    movdqa  %xmm8, %xmm4
    shufps  $0x88, %xmm9, %xmm4
    movdqa  %xmm8, %xmm5
    shufps  $0xDD, %xmm9, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3
    movdqa  %xmm10, %xmm4
    shufps  $0x88, %xmm11, %xmm4
    movdqa  %xmm10, %xmm5
    shufps  $0xDD, %xmm11, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3
    # In-register BLAKE3 message permutation sigma(M0..M3)
    movdqa    %xmm8, %xmm4
    punpckhdq %xmm9, %xmm4
    punpckldq %xmm9, %xmm8
    movdqa    %xmm10, %xmm5
    punpckldq %xmm11, %xmm5
    punpckhdq %xmm11, %xmm10
    movdqa    %xmm4, %xmm9
    shufps    $0x4E, %xmm10, %xmm9
    movdqa    %xmm4, %xmm11
    shufps    $0x4B, %xmm8, %xmm11
    movdqa    %xmm8, %xmm6
    shufps    $0x7D, %xmm5, %xmm6
    movdqa    %xmm8, %xmm7
    shufps    $0xEE, %xmm10, %xmm7
    shufps    $0xD2, %xmm10, %xmm5
    movdqa    %xmm4, %xmm8
    shufps    $0x84, %xmm9, %xmm8
    movdqa    %xmm11, %xmm9
    shufps    $0x88, %xmm6, %xmm9
    movdqa    %xmm7, %xmm10
    shufps    $0x78, %xmm6, %xmm10
    pshufd    $0x78, %xmm5, %xmm11
    # ---- Round 2 ----
    movdqa  %xmm8, %xmm4
    shufps  $0x88, %xmm9, %xmm4
    movdqa  %xmm8, %xmm5
    shufps  $0xDD, %xmm9, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3
    movdqa  %xmm10, %xmm4
    shufps  $0x88, %xmm11, %xmm4
    movdqa  %xmm10, %xmm5
    shufps  $0xDD, %xmm11, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3
    # In-register BLAKE3 message permutation sigma(M0..M3)
    movdqa    %xmm8, %xmm4
    punpckhdq %xmm9, %xmm4
    punpckldq %xmm9, %xmm8
    movdqa    %xmm10, %xmm5
    punpckldq %xmm11, %xmm5
    punpckhdq %xmm11, %xmm10
    movdqa    %xmm4, %xmm9
    shufps    $0x4E, %xmm10, %xmm9
    movdqa    %xmm4, %xmm11
    shufps    $0x4B, %xmm8, %xmm11
    movdqa    %xmm8, %xmm6
    shufps    $0x7D, %xmm5, %xmm6
    movdqa    %xmm8, %xmm7
    shufps    $0xEE, %xmm10, %xmm7
    shufps    $0xD2, %xmm10, %xmm5
    movdqa    %xmm4, %xmm8
    shufps    $0x84, %xmm9, %xmm8
    movdqa    %xmm11, %xmm9
    shufps    $0x88, %xmm6, %xmm9
    movdqa    %xmm7, %xmm10
    shufps    $0x78, %xmm6, %xmm10
    pshufd    $0x78, %xmm5, %xmm11
    # ---- Round 3 ----
    movdqa  %xmm8, %xmm4
    shufps  $0x88, %xmm9, %xmm4
    movdqa  %xmm8, %xmm5
    shufps  $0xDD, %xmm9, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3
    movdqa  %xmm10, %xmm4
    shufps  $0x88, %xmm11, %xmm4
    movdqa  %xmm10, %xmm5
    shufps  $0xDD, %xmm11, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3
    # In-register BLAKE3 message permutation sigma(M0..M3)
    movdqa    %xmm8, %xmm4
    punpckhdq %xmm9, %xmm4
    punpckldq %xmm9, %xmm8
    movdqa    %xmm10, %xmm5
    punpckldq %xmm11, %xmm5
    punpckhdq %xmm11, %xmm10
    movdqa    %xmm4, %xmm9
    shufps    $0x4E, %xmm10, %xmm9
    movdqa    %xmm4, %xmm11
    shufps    $0x4B, %xmm8, %xmm11
    movdqa    %xmm8, %xmm6
    shufps    $0x7D, %xmm5, %xmm6
    movdqa    %xmm8, %xmm7
    shufps    $0xEE, %xmm10, %xmm7
    shufps    $0xD2, %xmm10, %xmm5
    movdqa    %xmm4, %xmm8
    shufps    $0x84, %xmm9, %xmm8
    movdqa    %xmm11, %xmm9
    shufps    $0x88, %xmm6, %xmm9
    movdqa    %xmm7, %xmm10
    shufps    $0x78, %xmm6, %xmm10
    pshufd    $0x78, %xmm5, %xmm11
    # ---- Round 4 ----
    movdqa  %xmm8, %xmm4
    shufps  $0x88, %xmm9, %xmm4
    movdqa  %xmm8, %xmm5
    shufps  $0xDD, %xmm9, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3
    movdqa  %xmm10, %xmm4
    shufps  $0x88, %xmm11, %xmm4
    movdqa  %xmm10, %xmm5
    shufps  $0xDD, %xmm11, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3
    # In-register BLAKE3 message permutation sigma(M0..M3)
    movdqa    %xmm8, %xmm4
    punpckhdq %xmm9, %xmm4
    punpckldq %xmm9, %xmm8
    movdqa    %xmm10, %xmm5
    punpckldq %xmm11, %xmm5
    punpckhdq %xmm11, %xmm10
    movdqa    %xmm4, %xmm9
    shufps    $0x4E, %xmm10, %xmm9
    movdqa    %xmm4, %xmm11
    shufps    $0x4B, %xmm8, %xmm11
    movdqa    %xmm8, %xmm6
    shufps    $0x7D, %xmm5, %xmm6
    movdqa    %xmm8, %xmm7
    shufps    $0xEE, %xmm10, %xmm7
    shufps    $0xD2, %xmm10, %xmm5
    movdqa    %xmm4, %xmm8
    shufps    $0x84, %xmm9, %xmm8
    movdqa    %xmm11, %xmm9
    shufps    $0x88, %xmm6, %xmm9
    movdqa    %xmm7, %xmm10
    shufps    $0x78, %xmm6, %xmm10
    pshufd    $0x78, %xmm5, %xmm11
    # ---- Round 5 ----
    movdqa  %xmm8, %xmm4
    shufps  $0x88, %xmm9, %xmm4
    movdqa  %xmm8, %xmm5
    shufps  $0xDD, %xmm9, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3
    movdqa  %xmm10, %xmm4
    shufps  $0x88, %xmm11, %xmm4
    movdqa  %xmm10, %xmm5
    shufps  $0xDD, %xmm11, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3
    # In-register BLAKE3 message permutation sigma(M0..M3)
    movdqa    %xmm8, %xmm4
    punpckhdq %xmm9, %xmm4
    punpckldq %xmm9, %xmm8
    movdqa    %xmm10, %xmm5
    punpckldq %xmm11, %xmm5
    punpckhdq %xmm11, %xmm10
    movdqa    %xmm4, %xmm9
    shufps    $0x4E, %xmm10, %xmm9
    movdqa    %xmm4, %xmm11
    shufps    $0x4B, %xmm8, %xmm11
    movdqa    %xmm8, %xmm6
    shufps    $0x7D, %xmm5, %xmm6
    movdqa    %xmm8, %xmm7
    shufps    $0xEE, %xmm10, %xmm7
    shufps    $0xD2, %xmm10, %xmm5
    movdqa    %xmm4, %xmm8
    shufps    $0x84, %xmm9, %xmm8
    movdqa    %xmm11, %xmm9
    shufps    $0x88, %xmm6, %xmm9
    movdqa    %xmm7, %xmm10
    shufps    $0x78, %xmm6, %xmm10
    pshufd    $0x78, %xmm5, %xmm11
    # ---- Round 6 ----
    movdqa  %xmm8, %xmm4
    shufps  $0x88, %xmm9, %xmm4
    movdqa  %xmm8, %xmm5
    shufps  $0xDD, %xmm9, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x93, %xmm3, %xmm3
    movdqa  %xmm10, %xmm4
    shufps  $0x88, %xmm11, %xmm4
    movdqa  %xmm10, %xmm5
    shufps  $0xDD, %xmm11, %xmm5
    paddd   %xmm1, %xmm0
    paddd   %xmm4, %xmm0
    pxor    %xmm0, %xmm3
    pshuflw $0xB1, %xmm3, %xmm3
    pshufhw $0xB1, %xmm3, %xmm3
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
    pshufd  $0x4E, %xmm2, %xmm2
    pshufd  $0x39, %xmm3, %xmm3
    movdqu  %xmm0, 0(%rdi)
    movdqu  %xmm1, 16(%rdi)
    movdqu  %xmm2, 32(%rdi)
    movdqu  %xmm3, 48(%rdi)
    ret
.size fci_asm_blake3_rounds, .-fci_asm_blake3_rounds

# ============================================================================
# 1b. fci_asm_blake3_hash4(uint32_t out_cvs[32], const uint8_t *chunks4, const uint32_t params[12])
#     4-way parallel SSE2 BLAKE3 multi-chunk compression (4096 B / call).
#     %rdi = out_cvs, %rsi = chunks4, %rdx = params.
#     Stack [0..255]=M[0..15], [256]=V[14], [272]=V[15], [288]=t_lo_vec.
# ============================================================================
.globl fci_asm_blake3_hash4
.type fci_asm_blake3_hash4, @function
.p2align 4
fci_asm_blake3_hash4: #! void(ptr, ptr, ptr)
    subq    $304, %rsp
    movl    0(%rdx), %eax
    movd    %eax, %xmm0
    pshufd  $0x00, %xmm0, %xmm0
    movl    4(%rdx), %eax
    movd    %eax, %xmm1
    pshufd  $0x00, %xmm1, %xmm1
    movl    8(%rdx), %eax
    movd    %eax, %xmm2
    pshufd  $0x00, %xmm2, %xmm2
    movl    12(%rdx), %eax
    movd    %eax, %xmm3
    pshufd  $0x00, %xmm3, %xmm3
    movl    16(%rdx), %eax
    movd    %eax, %xmm4
    pshufd  $0x00, %xmm4, %xmm4
    movl    20(%rdx), %eax
    movd    %eax, %xmm5
    pshufd  $0x00, %xmm5, %xmm5
    movl    24(%rdx), %eax
    movd    %eax, %xmm6
    pshufd  $0x00, %xmm6, %xmm6
    movl    28(%rdx), %eax
    movd    %eax, %xmm7
    pshufd  $0x00, %xmm7, %xmm7
    movl    32(%rdx), %eax
    movd    %eax, %xmm12
    incl    %eax
    movd    %eax, %xmm13
    punpckldq %xmm13, %xmm12
    incl    %eax
    movd    %eax, %xmm13
    incl    %eax
    movd    %eax, %xmm14
    punpckldq %xmm14, %xmm13
    punpcklqdq %xmm13, %xmm12
    movdqu  %xmm12, 288(%rsp)
    movl    36(%rdx), %r8d
    movl    40(%rdx), %r9d
    xorl    %ecx, %ecx

.Lh4_blk:
    movdqu  0(%rsi), %xmm8
    movdqu  1024(%rsi), %xmm9
    movdqu  2048(%rsi), %xmm10
    movdqu  3072(%rsi), %xmm11
    movdqa    %xmm8, %xmm12
    punpckldq %xmm9, %xmm12
    punpckhdq %xmm9, %xmm8
    movdqa    %xmm10, %xmm13
    punpckldq %xmm11, %xmm13
    punpckhdq %xmm11, %xmm10
    movdqa    %xmm12, %xmm14
    punpcklqdq %xmm13, %xmm14
    punpckhqdq %xmm13, %xmm12
    movdqa    %xmm8, %xmm15
    punpcklqdq %xmm10, %xmm15
    punpckhqdq %xmm10, %xmm8
    movdqu  %xmm14, 0(%rsp)
    movdqu  %xmm12, 16(%rsp)
    movdqu  %xmm15, 32(%rsp)
    movdqu  %xmm8, 48(%rsp)
    movdqu  16(%rsi), %xmm8
    movdqu  1040(%rsi), %xmm9
    movdqu  2064(%rsi), %xmm10
    movdqu  3088(%rsi), %xmm11
    movdqa    %xmm8, %xmm12
    punpckldq %xmm9, %xmm12
    punpckhdq %xmm9, %xmm8
    movdqa    %xmm10, %xmm13
    punpckldq %xmm11, %xmm13
    punpckhdq %xmm11, %xmm10
    movdqa    %xmm12, %xmm14
    punpcklqdq %xmm13, %xmm14
    punpckhqdq %xmm13, %xmm12
    movdqa    %xmm8, %xmm15
    punpcklqdq %xmm10, %xmm15
    punpckhqdq %xmm10, %xmm8
    movdqu  %xmm14, 64(%rsp)
    movdqu  %xmm12, 80(%rsp)
    movdqu  %xmm15, 96(%rsp)
    movdqu  %xmm8, 112(%rsp)
    movdqu  32(%rsi), %xmm8
    movdqu  1056(%rsi), %xmm9
    movdqu  2080(%rsi), %xmm10
    movdqu  3104(%rsi), %xmm11
    movdqa    %xmm8, %xmm12
    punpckldq %xmm9, %xmm12
    punpckhdq %xmm9, %xmm8
    movdqa    %xmm10, %xmm13
    punpckldq %xmm11, %xmm13
    punpckhdq %xmm11, %xmm10
    movdqa    %xmm12, %xmm14
    punpcklqdq %xmm13, %xmm14
    punpckhqdq %xmm13, %xmm12
    movdqa    %xmm8, %xmm15
    punpcklqdq %xmm10, %xmm15
    punpckhqdq %xmm10, %xmm8
    movdqu  %xmm14, 128(%rsp)
    movdqu  %xmm12, 144(%rsp)
    movdqu  %xmm15, 160(%rsp)
    movdqu  %xmm8, 176(%rsp)
    movdqu  48(%rsi), %xmm8
    movdqu  1072(%rsi), %xmm9
    movdqu  2096(%rsi), %xmm10
    movdqu  3120(%rsi), %xmm11
    movdqa    %xmm8, %xmm12
    punpckldq %xmm9, %xmm12
    punpckhdq %xmm9, %xmm8
    movdqa    %xmm10, %xmm13
    punpckldq %xmm11, %xmm13
    punpckhdq %xmm11, %xmm10
    movdqa    %xmm12, %xmm14
    punpcklqdq %xmm13, %xmm14
    punpckhqdq %xmm13, %xmm12
    movdqa    %xmm8, %xmm15
    punpcklqdq %xmm10, %xmm15
    punpckhqdq %xmm10, %xmm8
    movdqu  %xmm14, 192(%rsp)
    movdqu  %xmm12, 208(%rsp)
    movdqu  %xmm15, 224(%rsp)
    movdqu  %xmm8, 240(%rsp)
    movl    $0x6A09E667, %eax
    movd    %eax, %xmm8
    pshufd  $0x00, %xmm8, %xmm8
    movl    $0xBB67AE85, %eax
    movd    %eax, %xmm9
    pshufd  $0x00, %xmm9, %xmm9
    movl    $0x3C6EF372, %eax
    movd    %eax, %xmm10
    pshufd  $0x00, %xmm10, %xmm10
    movl    $0xA54FF53A, %eax
    movd    %eax, %xmm11
    pshufd  $0x00, %xmm11, %xmm11
    movdqu  288(%rsp), %xmm12
    movd    %r8d, %xmm13
    pshufd  $0x00, %xmm13, %xmm13
    movl    $64, %eax
    movd    %eax, %xmm14
    pshufd  $0x00, %xmm14, %xmm14
    movdqu  %xmm14, 256(%rsp)
    movl    %r9d, %eax
    testl   %ecx, %ecx
    jnz     .Lh4_ns
    orl     $1, %eax
.Lh4_ns:
    cmpl    $15, %ecx
    jne     .Lh4_ne
    orl     $2, %eax
.Lh4_ne:
    movd    %eax, %xmm14
    pshufd  $0x00, %xmm14, %xmm14
    movdqu  %xmm14, 272(%rsp)
    # Round 0
    movdqu  0(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  16(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  32(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  48(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  256(%rsp), %xmm14
    movdqu  64(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  80(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  %xmm14, 256(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  96(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  112(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  %xmm14, 272(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  128(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  144(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  %xmm14, 272(%rsp)
    movdqu  160(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  176(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  192(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  208(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  256(%rsp), %xmm14
    movdqu  224(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  240(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  %xmm14, 256(%rsp)
    # Round 1
    movdqu  32(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  96(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  48(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  160(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  256(%rsp), %xmm14
    movdqu  112(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  0(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  %xmm14, 256(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  64(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  208(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  %xmm14, 272(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  16(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  176(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  %xmm14, 272(%rsp)
    movdqu  192(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  80(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  144(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  224(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  256(%rsp), %xmm14
    movdqu  240(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  128(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  %xmm14, 256(%rsp)
    # Round 2
    movdqu  48(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  64(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  160(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  192(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  256(%rsp), %xmm14
    movdqu  208(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  32(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  %xmm14, 256(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  112(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  224(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  %xmm14, 272(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  96(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  80(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  %xmm14, 272(%rsp)
    movdqu  144(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  0(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  176(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  240(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  256(%rsp), %xmm14
    movdqu  128(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  16(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  %xmm14, 256(%rsp)
    # Round 3
    movdqu  160(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  112(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  192(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  144(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  256(%rsp), %xmm14
    movdqu  224(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  48(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  %xmm14, 256(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  208(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  240(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  %xmm14, 272(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  64(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  0(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  %xmm14, 272(%rsp)
    movdqu  176(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  32(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  80(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  128(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  256(%rsp), %xmm14
    movdqu  16(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  96(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  %xmm14, 256(%rsp)
    # Round 4
    movdqu  192(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  208(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  144(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  176(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  256(%rsp), %xmm14
    movdqu  240(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  160(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  %xmm14, 256(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  224(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  128(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  %xmm14, 272(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  112(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  32(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  %xmm14, 272(%rsp)
    movdqu  80(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  48(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  0(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  16(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  256(%rsp), %xmm14
    movdqu  96(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  64(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  %xmm14, 256(%rsp)
    # Round 5
    movdqu  144(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  224(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  176(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  80(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  256(%rsp), %xmm14
    movdqu  128(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  192(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  %xmm14, 256(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  240(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  16(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  %xmm14, 272(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  208(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  48(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  %xmm14, 272(%rsp)
    movdqu  0(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  160(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  32(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  96(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  256(%rsp), %xmm14
    movdqu  64(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  112(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  %xmm14, 256(%rsp)
    # Round 6
    movdqu  176(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  240(%rsp), %xmm14
    paddd   %xmm4, %xmm0
    paddd   %xmm14, %xmm0
    pxor    %xmm0, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm8
    pxor    %xmm8, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  80(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  0(%rsp), %xmm14
    paddd   %xmm5, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm9
    pxor    %xmm9, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  256(%rsp), %xmm14
    movdqu  16(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  144(%rsp), %xmm15
    paddd   %xmm6, %xmm2
    paddd   %xmm15, %xmm2
    pxor    %xmm2, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  %xmm14, 256(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  128(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  96(%rsp), %xmm15
    paddd   %xmm7, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm11
    pxor    %xmm11, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  %xmm14, 272(%rsp)
    movdqu  272(%rsp), %xmm14
    movdqu  224(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $12, %xmm5
    pslld   $20, %xmm15
    por     %xmm15, %xmm5
    movdqu  160(%rsp), %xmm15
    paddd   %xmm5, %xmm0
    paddd   %xmm15, %xmm0
    pxor    %xmm0, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm10
    pxor    %xmm10, %xmm5
    movdqa  %xmm5, %xmm15
    psrld   $7, %xmm5
    pslld   $25, %xmm15
    por     %xmm15, %xmm5
    movdqu  %xmm14, 272(%rsp)
    movdqu  32(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    pshuflw $0xB1, %xmm12, %xmm12
    pshufhw $0xB1, %xmm12, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $12, %xmm6
    pslld   $20, %xmm15
    por     %xmm15, %xmm6
    movdqu  192(%rsp), %xmm14
    paddd   %xmm6, %xmm1
    paddd   %xmm14, %xmm1
    pxor    %xmm1, %xmm12
    movdqa  %xmm12, %xmm15
    psrld   $8, %xmm12
    pslld   $24, %xmm15
    por     %xmm15, %xmm12
    paddd   %xmm12, %xmm11
    pxor    %xmm11, %xmm6
    movdqa  %xmm6, %xmm15
    psrld   $7, %xmm6
    pslld   $25, %xmm15
    por     %xmm15, %xmm6
    movdqu  48(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    pshuflw $0xB1, %xmm13, %xmm13
    pshufhw $0xB1, %xmm13, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $12, %xmm7
    pslld   $20, %xmm15
    por     %xmm15, %xmm7
    movdqu  64(%rsp), %xmm14
    paddd   %xmm7, %xmm2
    paddd   %xmm14, %xmm2
    pxor    %xmm2, %xmm13
    movdqa  %xmm13, %xmm15
    psrld   $8, %xmm13
    pslld   $24, %xmm15
    por     %xmm15, %xmm13
    paddd   %xmm13, %xmm8
    pxor    %xmm8, %xmm7
    movdqa  %xmm7, %xmm15
    psrld   $7, %xmm7
    pslld   $25, %xmm15
    por     %xmm15, %xmm7
    movdqu  256(%rsp), %xmm14
    movdqu  112(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    pshuflw $0xB1, %xmm14, %xmm14
    pshufhw $0xB1, %xmm14, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $12, %xmm4
    pslld   $20, %xmm15
    por     %xmm15, %xmm4
    movdqu  208(%rsp), %xmm15
    paddd   %xmm4, %xmm3
    paddd   %xmm15, %xmm3
    pxor    %xmm3, %xmm14
    movdqa  %xmm14, %xmm15
    psrld   $8, %xmm14
    pslld   $24, %xmm15
    por     %xmm15, %xmm14
    paddd   %xmm14, %xmm9
    pxor    %xmm9, %xmm4
    movdqa  %xmm4, %xmm15
    psrld   $7, %xmm4
    pslld   $25, %xmm15
    por     %xmm15, %xmm4
    movdqu  %xmm14, 256(%rsp)
    pxor    %xmm8, %xmm0
    pxor    %xmm9, %xmm1
    pxor    %xmm10, %xmm2
    pxor    %xmm11, %xmm3
    pxor    %xmm12, %xmm4
    pxor    %xmm13, %xmm5
    movdqu  256(%rsp), %xmm14
    pxor    %xmm14, %xmm6
    movdqu  272(%rsp), %xmm15
    pxor    %xmm15, %xmm7
    addq    $64, %rsi
    incl    %ecx
    cmpl    $16, %ecx
    jb      .Lh4_blk

    movdqa    %xmm0, %xmm8
    punpckldq %xmm1, %xmm8
    punpckhdq %xmm1, %xmm0
    movdqa    %xmm2, %xmm9
    punpckldq %xmm3, %xmm9
    punpckhdq %xmm3, %xmm2
    movdqa    %xmm8, %xmm10
    punpcklqdq %xmm9, %xmm10
    punpckhqdq %xmm9, %xmm8
    movdqa    %xmm0, %xmm11
    punpcklqdq %xmm2, %xmm11
    punpckhqdq %xmm2, %xmm0
    movdqu    %xmm10, 0(%rdi)
    movdqu    %xmm8, 32(%rdi)
    movdqu    %xmm11, 64(%rdi)
    movdqu    %xmm0, 96(%rdi)
    movdqa    %xmm4, %xmm8
    punpckldq %xmm5, %xmm8
    punpckhdq %xmm5, %xmm4
    movdqa    %xmm6, %xmm9
    punpckldq %xmm7, %xmm9
    punpckhdq %xmm7, %xmm6
    movdqa    %xmm8, %xmm10
    punpcklqdq %xmm9, %xmm10
    punpckhqdq %xmm9, %xmm8
    movdqa    %xmm4, %xmm11
    punpcklqdq %xmm6, %xmm11
    punpckhqdq %xmm6, %xmm4
    movdqu    %xmm10, 16(%rdi)
    movdqu    %xmm8, 48(%rdi)
    movdqu    %xmm11, 80(%rdi)
    movdqu    %xmm4, 112(%rdi)
    addq    $304, %rsp
    ret
.size fci_asm_blake3_hash4, .-fci_asm_blake3_hash4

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
