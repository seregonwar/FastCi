; FastCi - Windows x64 MASM64 assembly kernels (MSVC / ml64.exe).
; Copyright (c) 2026 Seregon.
; SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-FastCi-Commercial
;
; Implements all 4 FastCi hot-path kernels natively under the Win64 ABI:
;   - fci_asm_blake3_rounds : 7-round SSE2 BLAKE3 permutation (preserves xmm6..xmm7)
;   - fci_asm_crc32c_hw     : 4x-unrolled 64-bit SSE4.2 hardware Castagnoli CRC32C
;   - fci_asm_find_byte     : 2x-unrolled 32-byte/iter SSE2 SIMD byte scanner
;   - fci_asm_mix64         : 128-bit hardware multiply-fold hash
;
; All memory accesses are strictly bounded to caller-supplied ranges [buf, buf+len).

OPTION CASEMAP:NONE

PUBLIC fci_asm_blake3_rounds
PUBLIC fci_asm_crc32c_hw
PUBLIC fci_asm_find_byte
PUBLIC fci_asm_mix64

B3_LOAD4 MACRO dst, m0, m1, m2, m3
    mov     eax, dword ptr [rdx + m0]
    mov     r8d, dword ptr [rdx + m1]
    mov     r9d, dword ptr [rdx + m2]
    mov     r10d, dword ptr [rdx + m3]
    movd    dst, eax
    movd    xmm6, r8d
    punpckldq dst, xmm6
    movd    xmm6, r9d
    movd    xmm7, r10d
    punpckldq xmm6, xmm7
    punpcklqdq dst, xmm6
ENDM

B3_G MACRO
    paddd   xmm0, xmm1
    paddd   xmm0, xmm4
    pxor    xmm3, xmm0
    movdqa  xmm6, xmm3
    psrld   xmm3, 16
    pslld   xmm6, 16
    por     xmm3, xmm6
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
ENDM

B3_ROUND MACRO c0,c1,c2,c3,c4,c5,c6,c7, d0,d1,d2,d3,d4,d5,d6,d7
    B3_LOAD4 xmm4, c0, c1, c2, c3
    B3_LOAD4 xmm5, c4, c5, c6, c7
    B3_G
    pshufd  xmm1, xmm1, 039h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 093h
    B3_LOAD4 xmm4, d0, d1, d2, d3
    B3_LOAD4 xmm5, d4, d5, d6, d7
    B3_G
    pshufd  xmm1, xmm1, 093h
    pshufd  xmm2, xmm2, 04Eh
    pshufd  xmm3, xmm3, 039h
ENDM

.code

; ============================================================================
; 1. void fci_asm_blake3_rounds(uint32_t state[16], const uint32_t msg[16])
;    rcx = state, rdx = msg
; ============================================================================
ALIGN 16
fci_asm_blake3_rounds PROC FRAME
    sub     rsp, 40
    .allocstack 40
    movdqu  xmmword ptr [rsp], xmm6
    .savexmm128 xmm6, 0
    movdqu  xmmword ptr [rsp + 16], xmm7
    .savexmm128 xmm7, 16
    .endprolog

    movdqu  xmm0, xmmword ptr [rcx]
    movdqu  xmm1, xmmword ptr [rcx + 16]
    movdqu  xmm2, xmmword ptr [rcx + 32]
    movdqu  xmm3, xmmword ptr [rcx + 48]

    ; Round 0: Col mx=[0,2,4,6] my=[1,3,5,7] | Diag mx=[8,10,12,14] my=[9,11,13,15]
    B3_ROUND  0,  8, 16, 24,   4, 12, 20, 28,   32, 40, 48, 56,  36, 44, 52, 60
    ; Round 1: Col mx=[2,3,7,4] my=[6,10,0,13] | Diag mx=[1,12,9,15] my=[11,5,14,8]
    B3_ROUND  8, 12, 28, 16,  24, 40,  0, 52,    4, 48, 36, 60,  44, 20, 56, 32
    ; Round 2: Col mx=[3,10,13,7] my=[4,12,2,14] | Diag mx=[6,9,11,8] my=[5,0,15,1]
    B3_ROUND 12, 40, 52, 28,  16, 48,  8, 56,   24, 36, 44, 32,  20,  0, 60,  4
    ; Round 3: Col mx=[10,12,14,13] my=[7,9,3,15] | Diag mx=[4,11,5,1] my=[0,2,8,6]
    B3_ROUND 40, 48, 56, 52,  28, 36, 12, 60,   16, 44, 20,  4,   0,  8, 32, 24
    ; Round 4: Col mx=[12,9,15,14] my=[13,11,10,8] | Diag mx=[7,5,0,6] my=[2,3,1,4]
    B3_ROUND 48, 36, 60, 56,  52, 44, 40, 32,   28, 20,  0, 24,   8, 12,  4, 16
    ; Round 5: Col mx=[9,11,8,15] my=[14,5,12,1] | Diag mx=[13,0,2,4] my=[3,10,6,7]
    B3_ROUND 36, 44, 32, 60,  56, 20, 48,  4,   52,  0,  8, 16,  12, 40, 24, 28
    ; Round 6: Col mx=[11,5,1,8] my=[15,0,9,6] | Diag mx=[14,2,3,7] my=[10,12,4,13]
    B3_ROUND 44, 20,  4, 32,  60,  0, 36, 24,   56,  8, 12, 28,  40, 48, 16, 52

    movdqu  xmmword ptr [rcx], xmm0
    movdqu  xmmword ptr [rcx + 16], xmm1
    movdqu  xmmword ptr [rcx + 32], xmm2
    movdqu  xmmword ptr [rcx + 48], xmm3

    movdqu  xmm6, xmmword ptr [rsp]
    movdqu  xmm7, xmmword ptr [rsp + 16]
    add     rsp, 40
    ret
fci_asm_blake3_rounds ENDP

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
