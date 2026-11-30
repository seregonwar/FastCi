; FastCi - Windows x64 MASM64 assembly kernels (MSVC / ml64.exe).
; Copyright (c) 2026 Seregon.
; SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
;
; Implements all 5 FastCi hot-path kernels natively under the Win64 ABI:
;   - fci_asm_blake3_rounds : Register-resident 7-round SSE2 BLAKE3 permutation
;   - fci_asm_blake3_hash4  : 4-way parallel SSE2 BLAKE3 multi-chunk compression
;   - fci_asm_crc32c_hw     : 4x-unrolled 64-bit SSE4.2 hardware Castagnoli CRC32C
;   - fci_asm_find_byte     : 2x-unrolled 32-byte/iter SSE2 SIMD byte scanner
;   - fci_asm_mix64         : 128-bit hardware multiply-fold hash
;
; All memory accesses are strictly bounded to caller-supplied ranges [buf, buf+len).

OPTION CASEMAP:NONE

PUBLIC fci_asm_blake3_rounds
PUBLIC fci_asm_blake3_hash4
PUBLIC fci_asm_crc32c_hw
PUBLIC fci_asm_find_byte
PUBLIC fci_asm_mix64

.code

; ============================================================================
; 1. void fci_asm_blake3_rounds(uint32_t state[16], const uint32_t msg[16])
;    Register-resident SSE2 7-round BLAKE3 permutation (xmm8..xmm11 = M0..M3).
;    rcx = state, rdx = msg
; ============================================================================
ALIGN 16
fci_asm_blake3_rounds PROC FRAME
    sub     rsp, 104
    .allocstack 104
    movdqa  xmmword ptr [rsp + 0], xmm6
    .savexmm128 xmm6, 0
    movdqa  xmmword ptr [rsp + 16], xmm7
    .savexmm128 xmm7, 16
    movdqa  xmmword ptr [rsp + 32], xmm8
    .savexmm128 xmm8, 32
    movdqa  xmmword ptr [rsp + 48], xmm9
    .savexmm128 xmm9, 48
    movdqa  xmmword ptr [rsp + 64], xmm10
    .savexmm128 xmm10, 64
    movdqa  xmmword ptr [rsp + 80], xmm11
    .savexmm128 xmm11, 80
    .endprolog

    movdqu  xmm0, xmmword ptr [rcx]
    movdqu  xmm1, xmmword ptr [rcx + 16]
    movdqu  xmm2, xmmword ptr [rcx + 32]
    movdqu  xmm3, xmmword ptr [rcx + 48]
    movdqu  xmm8, xmmword ptr [rdx]
    movdqu  xmm9, xmmword ptr [rdx + 16]
    movdqu  xmm10, xmmword ptr [rdx + 32]
    movdqu  xmm11, xmmword ptr [rdx + 48]
    ; ---- Round 0 ----
    movdqa  xmm4, xmm8
    shufps  xmm4, xmm9, 088h
    movdqa  xmm5, xmm8
    shufps  xmm5, xmm9, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 039h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 093h
    movdqa  xmm4, xmm10
    shufps  xmm4, xmm11, 088h
    movdqa  xmm5, xmm10
    shufps  xmm5, xmm11, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 093h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 039h
    movdqa    xmm4, xmm8
    punpckhdq xmm4, xmm9
    punpckldq xmm8, xmm9
    movdqa    xmm5, xmm10
    punpckldq xmm5, xmm11
    punpckhdq xmm10, xmm11
    movdqa    xmm9, xmm4
    shufps    xmm9, xmm10, 04Eh
    movdqa    xmm11, xmm4
    shufps    xmm11, xmm8, 04Bh
    movdqa    xmm6, xmm8
    shufps    xmm6, xmm5, 07Dh
    movdqa    xmm7, xmm8
    shufps    xmm7, xmm10, 0EEh
    shufps    xmm5, xmm10, 0D2h
    movdqa    xmm8, xmm4
    shufps    xmm8, xmm9, 084h
    movdqa    xmm9, xmm11
    shufps    xmm9, xmm6, 088h
    movdqa    xmm10, xmm7
    shufps    xmm10, xmm6, 078h
    pshufd    xmm11, xmm5, 078h
    ; ---- Round 1 ----
    movdqa  xmm4, xmm8
    shufps  xmm4, xmm9, 088h
    movdqa  xmm5, xmm8
    shufps  xmm5, xmm9, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 039h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 093h
    movdqa  xmm4, xmm10
    shufps  xmm4, xmm11, 088h
    movdqa  xmm5, xmm10
    shufps  xmm5, xmm11, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 093h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 039h
    movdqa    xmm4, xmm8
    punpckhdq xmm4, xmm9
    punpckldq xmm8, xmm9
    movdqa    xmm5, xmm10
    punpckldq xmm5, xmm11
    punpckhdq xmm10, xmm11
    movdqa    xmm9, xmm4
    shufps    xmm9, xmm10, 04Eh
    movdqa    xmm11, xmm4
    shufps    xmm11, xmm8, 04Bh
    movdqa    xmm6, xmm8
    shufps    xmm6, xmm5, 07Dh
    movdqa    xmm7, xmm8
    shufps    xmm7, xmm10, 0EEh
    shufps    xmm5, xmm10, 0D2h
    movdqa    xmm8, xmm4
    shufps    xmm8, xmm9, 084h
    movdqa    xmm9, xmm11
    shufps    xmm9, xmm6, 088h
    movdqa    xmm10, xmm7
    shufps    xmm10, xmm6, 078h
    pshufd    xmm11, xmm5, 078h
    ; ---- Round 2 ----
    movdqa  xmm4, xmm8
    shufps  xmm4, xmm9, 088h
    movdqa  xmm5, xmm8
    shufps  xmm5, xmm9, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 039h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 093h
    movdqa  xmm4, xmm10
    shufps  xmm4, xmm11, 088h
    movdqa  xmm5, xmm10
    shufps  xmm5, xmm11, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 093h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 039h
    movdqa    xmm4, xmm8
    punpckhdq xmm4, xmm9
    punpckldq xmm8, xmm9
    movdqa    xmm5, xmm10
    punpckldq xmm5, xmm11
    punpckhdq xmm10, xmm11
    movdqa    xmm9, xmm4
    shufps    xmm9, xmm10, 04Eh
    movdqa    xmm11, xmm4
    shufps    xmm11, xmm8, 04Bh
    movdqa    xmm6, xmm8
    shufps    xmm6, xmm5, 07Dh
    movdqa    xmm7, xmm8
    shufps    xmm7, xmm10, 0EEh
    shufps    xmm5, xmm10, 0D2h
    movdqa    xmm8, xmm4
    shufps    xmm8, xmm9, 084h
    movdqa    xmm9, xmm11
    shufps    xmm9, xmm6, 088h
    movdqa    xmm10, xmm7
    shufps    xmm10, xmm6, 078h
    pshufd    xmm11, xmm5, 078h
    ; ---- Round 3 ----
    movdqa  xmm4, xmm8
    shufps  xmm4, xmm9, 088h
    movdqa  xmm5, xmm8
    shufps  xmm5, xmm9, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 039h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 093h
    movdqa  xmm4, xmm10
    shufps  xmm4, xmm11, 088h
    movdqa  xmm5, xmm10
    shufps  xmm5, xmm11, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 093h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 039h
    movdqa    xmm4, xmm8
    punpckhdq xmm4, xmm9
    punpckldq xmm8, xmm9
    movdqa    xmm5, xmm10
    punpckldq xmm5, xmm11
    punpckhdq xmm10, xmm11
    movdqa    xmm9, xmm4
    shufps    xmm9, xmm10, 04Eh
    movdqa    xmm11, xmm4
    shufps    xmm11, xmm8, 04Bh
    movdqa    xmm6, xmm8
    shufps    xmm6, xmm5, 07Dh
    movdqa    xmm7, xmm8
    shufps    xmm7, xmm10, 0EEh
    shufps    xmm5, xmm10, 0D2h
    movdqa    xmm8, xmm4
    shufps    xmm8, xmm9, 084h
    movdqa    xmm9, xmm11
    shufps    xmm9, xmm6, 088h
    movdqa    xmm10, xmm7
    shufps    xmm10, xmm6, 078h
    pshufd    xmm11, xmm5, 078h
    ; ---- Round 4 ----
    movdqa  xmm4, xmm8
    shufps  xmm4, xmm9, 088h
    movdqa  xmm5, xmm8
    shufps  xmm5, xmm9, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 039h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 093h
    movdqa  xmm4, xmm10
    shufps  xmm4, xmm11, 088h
    movdqa  xmm5, xmm10
    shufps  xmm5, xmm11, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 093h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 039h
    movdqa    xmm4, xmm8
    punpckhdq xmm4, xmm9
    punpckldq xmm8, xmm9
    movdqa    xmm5, xmm10
    punpckldq xmm5, xmm11
    punpckhdq xmm10, xmm11
    movdqa    xmm9, xmm4
    shufps    xmm9, xmm10, 04Eh
    movdqa    xmm11, xmm4
    shufps    xmm11, xmm8, 04Bh
    movdqa    xmm6, xmm8
    shufps    xmm6, xmm5, 07Dh
    movdqa    xmm7, xmm8
    shufps    xmm7, xmm10, 0EEh
    shufps    xmm5, xmm10, 0D2h
    movdqa    xmm8, xmm4
    shufps    xmm8, xmm9, 084h
    movdqa    xmm9, xmm11
    shufps    xmm9, xmm6, 088h
    movdqa    xmm10, xmm7
    shufps    xmm10, xmm6, 078h
    pshufd    xmm11, xmm5, 078h
    ; ---- Round 5 ----
    movdqa  xmm4, xmm8
    shufps  xmm4, xmm9, 088h
    movdqa  xmm5, xmm8
    shufps  xmm5, xmm9, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 039h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 093h
    movdqa  xmm4, xmm10
    shufps  xmm4, xmm11, 088h
    movdqa  xmm5, xmm10
    shufps  xmm5, xmm11, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 093h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 039h
    movdqa    xmm4, xmm8
    punpckhdq xmm4, xmm9
    punpckldq xmm8, xmm9
    movdqa    xmm5, xmm10
    punpckldq xmm5, xmm11
    punpckhdq xmm10, xmm11
    movdqa    xmm9, xmm4
    shufps    xmm9, xmm10, 04Eh
    movdqa    xmm11, xmm4
    shufps    xmm11, xmm8, 04Bh
    movdqa    xmm6, xmm8
    shufps    xmm6, xmm5, 07Dh
    movdqa    xmm7, xmm8
    shufps    xmm7, xmm10, 0EEh
    shufps    xmm5, xmm10, 0D2h
    movdqa    xmm8, xmm4
    shufps    xmm8, xmm9, 084h
    movdqa    xmm9, xmm11
    shufps    xmm9, xmm6, 088h
    movdqa    xmm10, xmm7
    shufps    xmm10, xmm6, 078h
    pshufd    xmm11, xmm5, 078h
    ; ---- Round 6 ----
    movdqa  xmm4, xmm8
    shufps  xmm4, xmm9, 088h
    movdqa  xmm5, xmm8
    shufps  xmm5, xmm9, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 039h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 093h
    movdqa  xmm4, xmm10
    shufps  xmm4, xmm11, 088h
    movdqa  xmm5, xmm10
    shufps  xmm5, xmm11, 0DDh
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    pshuflw xmm3, xmm3, 0B1h
    pshufhw xmm3, xmm3, 0B1h
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 12
    pslld   xmm6, 20
    por     xmm1, xmm6
    paddd   xmm0, xmm1
    paddd   xmm0, xmm5
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 8
    pslld   xmm6, 24
    por     xmm3, xmm6
    paddd   xmm2, xmm3
    pxor    xmm1, xmm2
    movdqa  xmm6, xmm1
    psrld   xmm1, 7
    pslld   xmm6, 25
    por     xmm1, xmm6
    pshufd  xmm1, xmm1, 093h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 039h
    movdqu  xmmword ptr [rcx], xmm0
    movdqu  xmmword ptr [rcx + 16], xmm1
    movdqu  xmmword ptr [rcx + 32], xmm2
    movdqu  xmmword ptr [rcx + 48], xmm3

    movdqa  xmm6, xmmword ptr [rsp + 0]
    movdqa  xmm7, xmmword ptr [rsp + 16]
    movdqa  xmm8, xmmword ptr [rsp + 32]
    movdqa  xmm9, xmmword ptr [rsp + 48]
    movdqa  xmm10, xmmword ptr [rsp + 64]
    movdqa  xmm11, xmmword ptr [rsp + 80]
    add     rsp, 104
    ret
fci_asm_blake3_rounds ENDP

; ============================================================================
; 1b. void fci_asm_blake3_hash4(uint32_t out_cvs[32], const uint8_t *chunks4, const uint32_t params[12])
;     4-way parallel SSE2 BLAKE3 multi-chunk compression (4096 B / call).
;     rcx = out_cvs, rdx = chunks4, r8 = params
;     Locals [rsp+0..255]=M[0..15], [rsp+256]=V[14], [rsp+272]=V[15], [rsp+288]=t_lo_vec.
;     Saved xmm6..xmm15 at [rsp+304..448].
; ============================================================================
ALIGN 16
fci_asm_blake3_hash4 PROC FRAME
    sub     rsp, 472
    .allocstack 472
    movdqa  xmmword ptr [rsp + 304], xmm6
    .savexmm128 xmm6, 304
    movdqa  xmmword ptr [rsp + 320], xmm7
    .savexmm128 xmm7, 320
    movdqa  xmmword ptr [rsp + 336], xmm8
    .savexmm128 xmm8, 336
    movdqa  xmmword ptr [rsp + 352], xmm9
    .savexmm128 xmm9, 352
    movdqa  xmmword ptr [rsp + 368], xmm10
    .savexmm128 xmm10, 368
    movdqa  xmmword ptr [rsp + 384], xmm11
    .savexmm128 xmm11, 384
    movdqa  xmmword ptr [rsp + 400], xmm12
    .savexmm128 xmm12, 400
    movdqa  xmmword ptr [rsp + 416], xmm13
    .savexmm128 xmm13, 416
    movdqa  xmmword ptr [rsp + 432], xmm14
    .savexmm128 xmm14, 432
    movdqa  xmmword ptr [rsp + 448], xmm15
    .savexmm128 xmm15, 448
    .endprolog

    mov     eax, dword ptr [r8 + 0]
    movd    xmm0, eax
    pshufd  xmm0, xmm0, 0
    mov     eax, dword ptr [r8 + 4]
    movd    xmm1, eax
    pshufd  xmm1, xmm1, 0
    mov     eax, dword ptr [r8 + 8]
    movd    xmm2, eax
    pshufd  xmm2, xmm2, 0
    mov     eax, dword ptr [r8 + 12]
    movd    xmm3, eax
    pshufd  xmm3, xmm3, 0
    mov     eax, dword ptr [r8 + 16]
    movd    xmm4, eax
    pshufd  xmm4, xmm4, 0
    mov     eax, dword ptr [r8 + 20]
    movd    xmm5, eax
    pshufd  xmm5, xmm5, 0
    mov     eax, dword ptr [r8 + 24]
    movd    xmm6, eax
    pshufd  xmm6, xmm6, 0
    mov     eax, dword ptr [r8 + 28]
    movd    xmm7, eax
    pshufd  xmm7, xmm7, 0
    mov     eax, dword ptr [r8 + 32]
    movd    xmm12, eax
    inc     eax
    movd    xmm13, eax
    punpckldq xmm12, xmm13
    inc     eax
    movd    xmm13, eax
    inc     eax
    movd    xmm14, eax
    punpckldq xmm13, xmm14
    punpcklqdq xmm12, xmm13
    movdqu  xmmword ptr [rsp + 288], xmm12
    mov     r10d, dword ptr [r8 + 36]
    mov     r11d, dword ptr [r8 + 40]
    xor     r9d, r9d

Lh4_blk:
    movdqu  xmm8, xmmword ptr [rdx + 0]
    movdqu  xmm9, xmmword ptr [rdx + 1024]
    movdqu  xmm10, xmmword ptr [rdx + 2048]
    movdqu  xmm11, xmmword ptr [rdx + 3072]
    movdqa    xmm12, xmm8
    punpckldq xmm12, xmm9
    punpckhdq xmm8, xmm9
    movdqa    xmm13, xmm10
    punpckldq xmm13, xmm11
    punpckhdq xmm10, xmm11
    movdqa    xmm14, xmm12
    punpcklqdq xmm14, xmm13
    punpckhqdq xmm12, xmm13
    movdqa    xmm15, xmm8
    punpcklqdq xmm15, xmm10
    punpckhqdq xmm8, xmm10
    movdqu  xmmword ptr [rsp + 0], xmm14
    movdqu  xmmword ptr [rsp + 16], xmm12
    movdqu  xmmword ptr [rsp + 32], xmm15
    movdqu  xmmword ptr [rsp + 48], xmm8
    movdqu  xmm8, xmmword ptr [rdx + 16]
    movdqu  xmm9, xmmword ptr [rdx + 1040]
    movdqu  xmm10, xmmword ptr [rdx + 2064]
    movdqu  xmm11, xmmword ptr [rdx + 3088]
    movdqa    xmm12, xmm8
    punpckldq xmm12, xmm9
    punpckhdq xmm8, xmm9
    movdqa    xmm13, xmm10
    punpckldq xmm13, xmm11
    punpckhdq xmm10, xmm11
    movdqa    xmm14, xmm12
    punpcklqdq xmm14, xmm13
    punpckhqdq xmm12, xmm13
    movdqa    xmm15, xmm8
    punpcklqdq xmm15, xmm10
    punpckhqdq xmm8, xmm10
    movdqu  xmmword ptr [rsp + 64], xmm14
    movdqu  xmmword ptr [rsp + 80], xmm12
    movdqu  xmmword ptr [rsp + 96], xmm15
    movdqu  xmmword ptr [rsp + 112], xmm8
    movdqu  xmm8, xmmword ptr [rdx + 32]
    movdqu  xmm9, xmmword ptr [rdx + 1056]
    movdqu  xmm10, xmmword ptr [rdx + 2080]
    movdqu  xmm11, xmmword ptr [rdx + 3104]
    movdqa    xmm12, xmm8
    punpckldq xmm12, xmm9
    punpckhdq xmm8, xmm9
    movdqa    xmm13, xmm10
    punpckldq xmm13, xmm11
    punpckhdq xmm10, xmm11
    movdqa    xmm14, xmm12
    punpcklqdq xmm14, xmm13
    punpckhqdq xmm12, xmm13
    movdqa    xmm15, xmm8
    punpcklqdq xmm15, xmm10
    punpckhqdq xmm8, xmm10
    movdqu  xmmword ptr [rsp + 128], xmm14
    movdqu  xmmword ptr [rsp + 144], xmm12
    movdqu  xmmword ptr [rsp + 160], xmm15
    movdqu  xmmword ptr [rsp + 176], xmm8
    movdqu  xmm8, xmmword ptr [rdx + 48]
    movdqu  xmm9, xmmword ptr [rdx + 1072]
    movdqu  xmm10, xmmword ptr [rdx + 2096]
    movdqu  xmm11, xmmword ptr [rdx + 3120]
    movdqa    xmm12, xmm8
    punpckldq xmm12, xmm9
    punpckhdq xmm8, xmm9
    movdqa    xmm13, xmm10
    punpckldq xmm13, xmm11
    punpckhdq xmm10, xmm11
    movdqa    xmm14, xmm12
    punpcklqdq xmm14, xmm13
    punpckhqdq xmm12, xmm13
    movdqa    xmm15, xmm8
    punpcklqdq xmm15, xmm10
    punpckhqdq xmm8, xmm10
    movdqu  xmmword ptr [rsp + 192], xmm14
    movdqu  xmmword ptr [rsp + 208], xmm12
    movdqu  xmmword ptr [rsp + 224], xmm15
    movdqu  xmmword ptr [rsp + 240], xmm8
    mov     eax, 06A09E667h
    movd    xmm8, eax
    pshufd  xmm8, xmm8, 0
    mov     eax, 0BB67AE85h
    movd    xmm9, eax
    pshufd  xmm9, xmm9, 0
    mov     eax, 03C6EF372h
    movd    xmm10, eax
    pshufd  xmm10, xmm10, 0
    mov     eax, 0A54FF53Ah
    movd    xmm11, eax
    pshufd  xmm11, xmm11, 0
    movdqu  xmm12, xmmword ptr [rsp + 288]
    movd    xmm13, r10d
    pshufd  xmm13, xmm13, 0
    mov     eax, 64
    movd    xmm14, eax
    pshufd  xmm14, xmm14, 0
    movdqu  xmmword ptr [rsp + 256], xmm14
    mov     eax, r11d
    test    r9d, r9d
    jnz     Lh4_ns
    or      eax, 1
Lh4_ns:
    cmp     r9d, 15
    jne     Lh4_ne
    or      eax, 2
Lh4_ne:
    movd    xmm14, eax
    pshufd  xmm14, xmm14, 0
    movdqu  xmmword ptr [rsp + 272], xmm14
    ; Round 0
    movdqu  xmm14, xmmword ptr [rsp + 0]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 16]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 32]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 48]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 64]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 80]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 96]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 112]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 128]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 144]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 160]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 176]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 192]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 208]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 224]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 240]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    ; Round 1
    movdqu  xmm14, xmmword ptr [rsp + 32]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 96]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 48]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 160]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 112]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 0]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 64]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 208]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 16]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 176]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 192]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 80]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 144]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 224]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 240]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 128]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    ; Round 2
    movdqu  xmm14, xmmword ptr [rsp + 48]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 64]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 160]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 192]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 208]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 32]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 112]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 224]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 96]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 80]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 144]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 0]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 176]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 240]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 128]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 16]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    ; Round 3
    movdqu  xmm14, xmmword ptr [rsp + 160]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 112]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 192]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 144]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 224]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 48]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 208]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 240]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 64]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 0]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 176]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 32]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 80]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 128]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 16]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 96]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    ; Round 4
    movdqu  xmm14, xmmword ptr [rsp + 192]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 208]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 144]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 176]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 240]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 160]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 224]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 128]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 112]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 32]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 80]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 48]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 0]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 16]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 96]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 64]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    ; Round 5
    movdqu  xmm14, xmmword ptr [rsp + 144]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 224]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 176]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 80]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 128]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 192]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 240]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 16]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 208]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 48]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 0]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 160]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 32]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 96]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 64]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 112]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    ; Round 6
    movdqu  xmm14, xmmword ptr [rsp + 176]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 240]
    paddd   xmm0, xmm4
    paddd   xmm0, xmm14
    pxor    xmm12, xmm0
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm8, xmm12
    pxor    xmm4, xmm8
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 80]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 0]
    paddd   xmm1, xmm5
    paddd   xmm1, xmm14
    pxor    xmm13, xmm1
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm9, xmm13
    pxor    xmm5, xmm9
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 16]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 144]
    paddd   xmm2, xmm6
    paddd   xmm2, xmm15
    pxor    xmm14, xmm2
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm6, xmm10
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 128]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 96]
    paddd   xmm3, xmm7
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm11, xmm14
    pxor    xmm7, xmm11
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 272]
    movdqu  xmm15, xmmword ptr [rsp + 224]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 12
    pslld   xmm15, 20
    por     xmm5, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 160]
    paddd   xmm0, xmm5
    paddd   xmm0, xmm15
    pxor    xmm14, xmm0
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm10, xmm14
    pxor    xmm5, xmm10
    movdqa  xmm15, xmm5
    psrld   xmm5, 7
    pslld   xmm15, 25
    por     xmm5, xmm15
    movdqu  xmmword ptr [rsp + 272], xmm14
    movdqu  xmm14, xmmword ptr [rsp + 32]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    pshuflw xmm12, xmm12, 0B1h
    pshufhw xmm12, xmm12, 0B1h
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 12
    pslld   xmm15, 20
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 192]
    paddd   xmm1, xmm6
    paddd   xmm1, xmm14
    pxor    xmm12, xmm1
    movdqa  xmm15, xmm12
    psrld   xmm12, 8
    pslld   xmm15, 24
    por     xmm12, xmm15
    paddd   xmm11, xmm12
    pxor    xmm6, xmm11
    movdqa  xmm15, xmm6
    psrld   xmm6, 7
    pslld   xmm15, 25
    por     xmm6, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 48]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    pshuflw xmm13, xmm13, 0B1h
    pshufhw xmm13, xmm13, 0B1h
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 12
    pslld   xmm15, 20
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 64]
    paddd   xmm2, xmm7
    paddd   xmm2, xmm14
    pxor    xmm13, xmm2
    movdqa  xmm15, xmm13
    psrld   xmm13, 8
    pslld   xmm15, 24
    por     xmm13, xmm15
    paddd   xmm8, xmm13
    pxor    xmm7, xmm8
    movdqa  xmm15, xmm7
    psrld   xmm7, 7
    pslld   xmm15, 25
    por     xmm7, xmm15
    movdqu  xmm14, xmmword ptr [rsp + 256]
    movdqu  xmm15, xmmword ptr [rsp + 112]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    pshuflw xmm14, xmm14, 0B1h
    pshufhw xmm14, xmm14, 0B1h
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 12
    pslld   xmm15, 20
    por     xmm4, xmm15
    movdqu  xmm15, xmmword ptr [rsp + 208]
    paddd   xmm3, xmm4
    paddd   xmm3, xmm15
    pxor    xmm14, xmm3
    movdqa  xmm15, xmm14
    psrld   xmm14, 8
    pslld   xmm15, 24
    por     xmm14, xmm15
    paddd   xmm9, xmm14
    pxor    xmm4, xmm9
    movdqa  xmm15, xmm4
    psrld   xmm4, 7
    pslld   xmm15, 25
    por     xmm4, xmm15
    movdqu  xmmword ptr [rsp + 256], xmm14
    pxor    xmm0, xmm8
    pxor    xmm1, xmm9
    pxor    xmm2, xmm10
    pxor    xmm3, xmm11
    pxor    xmm4, xmm12
    pxor    xmm5, xmm13
    movdqu  xmm14, xmmword ptr [rsp + 256]
    pxor    xmm6, xmm14
    movdqu  xmm15, xmmword ptr [rsp + 272]
    pxor    xmm7, xmm15
    add     rdx, 64
    inc     r9d
    cmp     r9d, 16
    jb      Lh4_blk

    movdqa    xmm8, xmm0
    punpckldq xmm8, xmm1
    punpckhdq xmm0, xmm1
    movdqa    xmm9, xmm2
    punpckldq xmm9, xmm3
    punpckhdq xmm2, xmm3
    movdqa    xmm10, xmm8
    punpcklqdq xmm10, xmm9
    punpckhqdq xmm8, xmm9
    movdqa    xmm11, xmm0
    punpcklqdq xmm11, xmm2
    punpckhqdq xmm0, xmm2
    movdqu    xmmword ptr [rcx], xmm10
    movdqu    xmmword ptr [rcx + 32], xmm8
    movdqu    xmmword ptr [rcx + 64], xmm11
    movdqu    xmmword ptr [rcx + 96], xmm0
    movdqa    xmm8, xmm4
    punpckldq xmm8, xmm5
    punpckhdq xmm4, xmm5
    movdqa    xmm9, xmm6
    punpckldq xmm9, xmm7
    punpckhdq xmm6, xmm7
    movdqa    xmm10, xmm8
    punpcklqdq xmm10, xmm9
    punpckhqdq xmm8, xmm9
    movdqa    xmm11, xmm4
    punpcklqdq xmm11, xmm6
    punpckhqdq xmm4, xmm6
    movdqu    xmmword ptr [rcx + 16], xmm10
    movdqu    xmmword ptr [rcx + 48], xmm8
    movdqu    xmmword ptr [rcx + 80], xmm11
    movdqu    xmmword ptr [rcx + 112], xmm4

    movdqa  xmm6, xmmword ptr [rsp + 304]
    movdqa  xmm7, xmmword ptr [rsp + 320]
    movdqa  xmm8, xmmword ptr [rsp + 336]
    movdqa  xmm9, xmmword ptr [rsp + 352]
    movdqa  xmm10, xmmword ptr [rsp + 368]
    movdqa  xmm11, xmmword ptr [rsp + 384]
    movdqa  xmm12, xmmword ptr [rsp + 400]
    movdqa  xmm13, xmmword ptr [rsp + 416]
    movdqa  xmm14, xmmword ptr [rsp + 432]
    movdqa  xmm15, xmmword ptr [rsp + 448]
    add     rsp, 472
    ret
fci_asm_blake3_hash4 ENDP

; ============================================================================
; 2. uint32_t fci_asm_crc32c_hw(uint32_t crc, const uint8_t *buf, size_t len)
;    ecx = crc, rdx = buf, r8 = len -> eax
; ============================================================================
ALIGN 16
fci_asm_crc32c_hw PROC
    mov     eax, ecx
Lcrc_32loop:
    cmp     r8, 32
    jb      Lcrc_qloop
    crc32   rax, qword ptr [rdx]
    crc32   rax, qword ptr [rdx + 8]
    crc32   rax, qword ptr [rdx + 16]
    crc32   rax, qword ptr [rdx + 24]
    add     rdx, 32
    sub     r8, 32
    jmp     Lcrc_32loop
Lcrc_qloop:
    cmp     r8, 8
    jb      Lcrc_bloop
    crc32   rax, qword ptr [rdx]
    add     rdx, 8
    sub     r8, 8
    jmp     Lcrc_qloop
Lcrc_bloop:
    test    r8, r8
    jz      Lcrc_done
    crc32   eax, byte ptr [rdx]
    inc     rdx
    dec     r8
    jmp     Lcrc_bloop
Lcrc_done:
    ret
fci_asm_crc32c_hw ENDP

; ============================================================================
; 3. size_t fci_asm_find_byte(const uint8_t *buf, size_t len, uint32_t needle)
;    rcx = buf, rdx = len, r8d = needle -> rax
; ============================================================================
ALIGN 16
fci_asm_find_byte PROC
    xor     eax, eax
    and     r8d, 0FFh
    test    rdx, rdx
    jz      Lfb_done
    mov     r9d, r8d
    imul    r9d, r9d, 01010101h
    movd    xmm0, r9d
    pshufd  xmm0, xmm0, 0
Lfb_vec32:
    mov     r10, rdx
    sub     r10, rax
    cmp     r10, 32
    jb      Lfb_vec16
    movdqu  xmm1, xmmword ptr [rcx + rax]
    movdqu  xmm2, xmmword ptr [rcx + rax + 16]
    pcmpeqb xmm1, xmm0
    pcmpeqb xmm2, xmm0
    movdqa  xmm3, xmm1
    por     xmm3, xmm2
    pmovmskb r9d, xmm3
    test    r9d, r9d
    jnz     Lfb_hit32
    add     rax, 32
    jmp     Lfb_vec32
Lfb_hit32:
    pmovmskb r9d, xmm1
    test    r9d, r9d
    jnz     Lfb_hit16
    pmovmskb r9d, xmm2
    bsf     r9d, r9d
    lea     rax, [rax + r9 + 16]
    ret
Lfb_vec16:
    cmp     r10, 16
    jb      Lfb_tail
    movdqu  xmm1, xmmword ptr [rcx + rax]
    pcmpeqb xmm1, xmm0
    pmovmskb r9d, xmm1
    test    r9d, r9d
    jnz     Lfb_hit16
    add     rax, 16
Lfb_tail:
    cmp     rax, rdx
    jae     Lfb_done
    movzx   r10d, byte ptr [rcx + rax]
    cmp     r10d, r8d
    je      Lfb_done
    inc     rax
    jmp     Lfb_tail
Lfb_hit16:
    bsf     r9d, r9d
    add     rax, r9
Lfb_done:
    ret
fci_asm_find_byte ENDP

; ============================================================================
; 4. uint64_t fci_asm_mix64(const uint8_t *buf, size_t len, uint64_t seed)
;    rcx = buf, rdx = len, r8 = seed -> rax
; ============================================================================
ALIGN 16
fci_asm_mix64 PROC
    mov     r9, rdx
    mov     r10, 09E3779B97F4A7C15h
    mov     rax, r9
    imul    rax, r10
    xor     rax, r8
    mov     r10, 0BF58476D1CE4E5B9h
    mov     r11, 094D049BB133111EBh
Lmix_qloop:
    cmp     r9, 8
    jb      Lmix_bloop
    xor     rax, qword ptr [rcx]
    mul     r10
    xor     rax, rdx
    add     rcx, 8
    sub     r9, 8
    jmp     Lmix_qloop
Lmix_bloop:
    test    r9, r9
    jz      Lmix_fin
    movzx   r8, byte ptr [rcx]
    xor     rax, r8
    imul    rax, r11
    mov     r8, rax
    shr     r8, 31
    xor     rax, r8
    inc     rcx
    dec     r9
    jmp     Lmix_bloop
Lmix_fin:
    mov     r8, rax
    shr     r8, 30
    xor     rax, r8
    imul    rax, r10
    mov     r8, rax
    shr     r8, 27
    xor     rax, r8
    imul    rax, r11
    mov     r8, rax
    shr     r8, 31
    xor     rax, r8
    ret
fci_asm_mix64 ENDP

END
