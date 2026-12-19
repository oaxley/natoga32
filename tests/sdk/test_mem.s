; -*- coding: utf-8 -*-
;
; This source file is subject to the MIT License
; that is bundled with this package in the file LICENSE.txt.
; It is also available through the Internet at this address:
; https://opensource.org/license/mit
;
; @author   Sebastien LEGRAND
; @license  MIT License
;
; @brief    SDK mem.s: mem_*, str_* and mem_dma_copy (16 3.12, 5.3 row mem)
;
; Check ids:
;   1-3     mem_copy: 4 dst offsets x 4 src offsets x n in m_ns (96 cases)
;   10-12   mem_move: 4 dst x 4 src offsets x 4 lengths, overlap both ways (64)
;   20-24   mem_set: 4 dst offsets x n in m_ns (24), then byte 0x1A5
;   30-37   mem_cmp
;   40-48   str_len, str_cmp
;   60-73   str_copy
;   80-87   str_chr
;   90-105  mem_dma_copy (refused: 94-96 and 98-100 by t_fail_is)
;   200-353 t_call_keep, 14 ids each, at 200, 220, ..., 340
;   400     checks run
;
; Destinations are in m_buf (M_BUF_SIZE bytes of 0xCC before each case), at
; m_buf + M_GUARD + offset; m_check also checks the 4 bytes on each side.

.include "sdk_test.inc"
.include "n32sdk.inc"

.equ M_BUF_SIZE,    160
.equ M_GUARD,       8
.equ M_PAT_SIZE,    128

.bss
.align 3
m_buf:
    .space M_BUF_SIZE
m_ref:
    .space M_BUF_SIZE
m_tmp:
    .space 64

.rodata
.align 3
m_pat:                              ; no 0x00, 0xCC, 0x5A, 0xA5 byte
    .byte 0x0B, 0x30, 0x55, 0x7A, 0x9F, 0xC4, 0xE9, 0x0E, 0x33, 0x58, 0x7D, 0xA2, 0xC7, 0xEC, 0x11, 0x36
    .byte 0x5B, 0x80, 0xA6, 0xCA, 0xEF, 0x14, 0x39, 0x5E, 0x83, 0xA8, 0xCD, 0xF2, 0x17, 0x3C, 0x61, 0x86
    .byte 0xAB, 0xD0, 0xF5, 0x1A, 0x3F, 0x64, 0x89, 0xAE, 0xD3, 0xF8, 0x1D, 0x42, 0x67, 0x8C, 0xB1, 0xD6
    .byte 0xFB, 0x20, 0x45, 0x6A, 0x8F, 0xB4, 0xD9, 0xFE, 0x23, 0x48, 0x6D, 0x92, 0xB7, 0xDC, 0x01, 0x26
    .byte 0x4B, 0x70, 0x95, 0xBA, 0xDF, 0x04, 0x29, 0x4E, 0x73, 0x98, 0xBD, 0xE2, 0x07, 0x2C, 0x51, 0x76
    .byte 0x9B, 0xC0, 0xE5, 0x0A, 0x2F, 0x54, 0x79, 0x9E, 0xC3, 0xE8, 0x0D, 0x32, 0x57, 0x7C, 0xA1, 0xC6
    .byte 0xEB, 0x10, 0x35, 0x5B, 0x7F, 0xA4, 0xC9, 0xEE, 0x13, 0x38, 0x5D, 0x82, 0xA7, 0xCD, 0xF1, 0x16
    .byte 0x3B, 0x60, 0x85, 0xAA, 0xCF, 0xF4, 0x19, 0x3E, 0x63, 0x88, 0xAD, 0xD2, 0xF7, 0x1C, 0x41, 0x66
m_fives:
    .byte 0x5A, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A
m_a5s:
    .byte 0xA5, 0xA5, 0xA5, 0xA5, 0xA5, 0xA5, 0xA5, 0xA5
m_ccs:
    .byte 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC
m_ns:                               ; copy and set lengths
    .byte 0, 1, 3, 4, 5, 17
m_mv_offs:                          ; move offsets
    .byte 0, 1, 4, 6
m_mv_ns:                            ; move lengths
    .byte 0, 5, 17, 40
m_c1:
    .byte 1, 2, 3, 4, 5, 0x10, 7
m_c1b:
    .byte 1, 2, 3, 4, 5, 0x10, 7
m_c2:
    .byte 1, 2, 3, 4, 5, 0x90, 7
m_c3:
    .byte 1, 2, 3, 4, 5, 0x10, 0xFF
m_s_empty:
    .string ""
m_s_hello:
    .string "hello"
m_s_hell:
    .string "hell"
m_s_a:
    .string "a"
m_s_ab:
    .string "ab"
m_s_abc:
    .string "abc"
m_s_abd:
    .string "abd"
m_s_abe:                            ; "ab" + 0xE9: unsigned compare
    .byte 0x61, 0x62, 0xE9, 0
m_msg_refused:
    .string "mem_dma_copy: refused"

.text
.align 2

;----- test helpers (test code). Each changes t0-t3 and a0-a2 only.

; m_reset(a0 = buffer): M_BUF_SIZE bytes of 0xCC
m_reset:
    li t0, 0xCC
    addi t1, a0, M_BUF_SIZE
m_reset_loop:
    sb t0, 0(a0)
    addi a0, a0, 1
    bne a0, t1, m_reset_loop
    ret

; m_init(a0 = buffer): 0xCC, then m_pat at buffer + M_GUARD
m_init:
    li t0, 0
    li t1, 0xCC
m_init_cc:
    add t2, a0, t0
    sb t1, 0(t2)
    addi t0, t0, 1
    li t2, M_BUF_SIZE
    blt t0, t2, m_init_cc
    la t1, m_pat
    li t0, 0
m_init_pat:
    add t2, t1, t0
    lbu t2, 0(t2)
    add t3, a0, t0
    sb t2, M_GUARD(t3)
    addi t0, t0, 1
    li t2, M_PAT_SIZE
    blt t0, t2, m_init_pat
    ret

; m_bcopy(a0 = dst, a1 = src, a2 = n): plain forward byte copy, no overlap
m_bcopy:
    beqz a2, m_bcopy_done
    lbu t0, 0(a1)
    sb t0, 0(a0)
    addi a0, a0, 1
    addi a1, a1, 1
    addi a2, a2, -1
    j m_bcopy
m_bcopy_done:
    ret

; m_same(a0, a1, a2 = n): a0 = 0 when the n bytes are equal, else 1
m_same:
    beqz a2, m_same_eq
    lbu t0, 0(a0)
    lbu t1, 0(a1)
    bne t0, t1, m_same_ne
    addi a0, a0, 1
    addi a1, a1, 1
    addi a2, a2, -1
    j m_same
m_same_eq:
    li a0, 0
    ret
m_same_ne:
    li a0, 1
    ret

; m_check(a0 = dst, a1 = expected, a2 = n): a0 = 0 when the 4 bytes before dst
; and the 4 after dst + n are 0xCC and the n bytes at dst equal those at a1
m_check:
    li t3, 0xCC
    addi t0, a0, -4
m_check_lo:
    lbu t1, 0(t0)
    bne t1, t3, m_check_bad
    addi t0, t0, 1
    bne t0, a0, m_check_lo
    add a2, a0, a2
m_check_mid:
    beq t0, a2, m_check_end
    lbu t1, 0(t0)
    lbu t2, 0(a1)
    bne t1, t2, m_check_bad
    addi t0, t0, 1
    addi a1, a1, 1
    j m_check_mid
m_check_end:
    addi a2, a2, 4
m_check_hi:
    lbu t1, 0(t0)
    bne t1, t3, m_check_bad
    addi t0, t0, 1
    bne t0, a2, m_check_hi
    li a0, 0
    ret
m_check_bad:
    li a0, 1
    ret

; m_lb rd, table, index: rd = byte at table + index (changes t0)
.macro m_lb rd, table, index
    la t0, \table
    add t0, t0, \index
    lbu \rd, 0(t0)
.endm

; m_strcopy off, src, max, len, exp, nexp, id: str_copy into m_buf + M_GUARD +
; off; id: returns len, id + 1: dst holds the nexp bytes at exp, guards kept
.macro m_strcopy off, src, max, len, exp, nexp, id
    la a0, m_buf
    call m_reset
    la s5, m_buf
    addi s5, s5, M_GUARD + \off
    mv a0, s5
    la a1, \src
    li a2, \max
    call str_copy
    t_eqi a0, \len, \id
    mv a0, s5
    la a1, \exp
    li a2, \nexp
    call m_check
    t_eqi a0, 0, (\id) + 1
.endm

; m_chr_at s, c, off, id: str_chr(s, c) = s + off
.macro m_chr_at s, c, off, id
    la a0, \s
    li a1, \c
    call str_chr
    la t0, \s
    addi t0, t0, \off
    t_eq a0, t0, \id
.endm

; m_chr_none s, c, id: str_chr(s, c) = 0
.macro m_chr_none s, c, id
    la a0, \s
    li a1, \c
    call str_chr
    t_eqi a0, 0, \id
.endm

.global t_main
t_main:
    t_begin

    ; ----- mem_copy (ids 1-3): s1 dst offset, s2 src offset, s3 index in m_ns
    li s7, 0
    li s1, 0
m_cp_d:
    li s2, 0
m_cp_s:
    li s3, 0
m_cp_n:
    la a0, m_buf
    call m_reset
    m_lb s4, m_ns, s3
    la s5, m_buf
    addi s5, s5, M_GUARD
    add s5, s5, s1
    la s6, m_pat
    add s6, s6, s2
    mv a0, s5
    mv a1, s6
    mv a2, s4
    call mem_copy
    t_eq a0, s5, 1
    mv a0, s5
    mv a1, s6
    mv a2, s4
    call m_check
    t_eqi a0, 0, 2
    addi s7, s7, 1
    addi s3, s3, 1
    li t0, 6
    blt s3, t0, m_cp_n
    addi s2, s2, 1
    li t0, 4
    blt s2, t0, m_cp_s
    addi s1, s1, 1
    blt s1, t0, m_cp_d
    t_eqi s7, 96, 3

    ; ----- mem_move (ids 10-12): m_buf and m_ref hold the same bytes; m_ref is
    ; moved through m_tmp, m_buf by mem_move; then the whole buffers match.
    ; s5 dst offset, s6 src offset, s4 n (offsets 0-6 < n: the ranges overlap)
    li s7, 0
    li s1, 0
m_mv_d:
    li s2, 0
m_mv_s:
    li s3, 0
m_mv_n:
    m_lb s5, m_mv_offs, s1
    m_lb s6, m_mv_offs, s2
    m_lb s4, m_mv_ns, s3
    la a0, m_buf
    call m_init
    la a0, m_ref
    call m_init
    la a0, m_tmp
    la a1, m_ref
    addi a1, a1, M_GUARD
    add a1, a1, s6
    mv a2, s4
    call m_bcopy
    la a0, m_ref
    addi a0, a0, M_GUARD
    add a0, a0, s5
    la a1, m_tmp
    mv a2, s4
    call m_bcopy
    la s8, m_buf
    addi s8, s8, M_GUARD
    add a1, s8, s6
    add s8, s8, s5
    mv a0, s8
    mv a2, s4
    call mem_move
    t_eq a0, s8, 10
    la a0, m_buf
    la a1, m_ref
    li a2, M_BUF_SIZE
    call m_same
    t_eqi a0, 0, 11
    addi s7, s7, 1
    li t0, 4
    addi s3, s3, 1
    blt s3, t0, m_mv_n
    addi s2, s2, 1
    blt s2, t0, m_mv_s
    addi s1, s1, 1
    blt s1, t0, m_mv_d
    t_eqi s7, 64, 12

    ; ----- mem_set (ids 20-24): s1 dst offset, s3 index in m_ns
    li s7, 0
    li s1, 0
m_set_d:
    li s3, 0
m_set_n:
    la a0, m_buf
    call m_reset
    m_lb s4, m_ns, s3
    la s5, m_buf
    addi s5, s5, M_GUARD
    add s5, s5, s1
    mv a0, s5
    li a1, 0x5A
    mv a2, s4
    call mem_set
    t_eq a0, s5, 20
    mv a0, s5
    la a1, m_fives
    mv a2, s4
    call m_check
    t_eqi a0, 0, 21
    addi s7, s7, 1
    addi s3, s3, 1
    li t0, 6
    blt s3, t0, m_set_n
    addi s1, s1, 1
    li t0, 4
    blt s1, t0, m_set_d
    t_eqi s7, 24, 22
    ; only the low byte of the value is used (as C memset)
    la a0, m_buf
    call m_reset
    la s5, m_buf
    addi s5, s5, M_GUARD
    mv a0, s5
    li a1, 0x1A5
    li a2, 8
    call mem_set
    t_eq a0, s5, 23
    mv a0, s5
    la a1, m_a5s
    li a2, 8
    call m_check
    t_eqi a0, 0, 24

    ; ----- mem_cmp (ids 30-37): the difference of the first differing bytes
    la a0, m_c1
    la a1, m_c1b
    li a2, 7
    call mem_cmp
    t_eqi a0, 0, 30
    la a0, m_c1
    la a1, m_c2
    li a2, 7
    call mem_cmp
    t_eqi a0, -0x80, 31             ; 0x10 - 0x90
    la a0, m_c2
    la a1, m_c1
    li a2, 7
    call mem_cmp
    t_eqi a0, 0x80, 32              ; 0x90 >= 0x80: unsigned
    la a0, m_c1
    la a1, m_c2
    li a2, 5
    call mem_cmp
    t_eqi a0, 0, 33                 ; stops before the difference
    la a0, m_c1
    la a1, m_c2
    li a2, 0
    call mem_cmp
    t_eqi a0, 0, 34
    la a0, m_c1
    la a1, m_c3
    li a2, 7
    call mem_cmp
    t_eqi a0, -248, 35              ; 7 - 0xFF
    la a0, m_pat
    la a1, m_pat
    li a2, 17
    call mem_cmp
    t_eqi a0, 0, 36
    la a0, m_pat
    addi a0, a0, 1
    la a1, m_pat
    addi a1, a1, 2
    li a2, 17
    call mem_cmp
    t_eqi a0, -0x25, 37             ; 0x30 - 0x55

    ; ----- str_len, str_cmp (ids 40-48)
    la a0, m_s_empty
    call str_len
    t_eqi a0, 0, 40
    la a0, m_s_hello
    call str_len
    t_eqi a0, 5, 41
    la a0, m_s_empty
    la a1, m_s_empty
    call str_cmp
    t_eqi a0, 0, 42
    la a0, m_s_empty
    la a1, m_s_a
    call str_cmp
    sltz a0, a0
    t_eqi a0, 1, 43
    la a0, m_s_a
    la a1, m_s_empty
    call str_cmp
    sgtz a0, a0
    t_eqi a0, 1, 44
    la a0, m_s_abc
    la a1, m_s_abd
    call str_cmp
    sltz a0, a0
    t_eqi a0, 1, 45
    la a0, m_s_abe
    la a1, m_s_abc
    call str_cmp
    sgtz a0, a0
    t_eqi a0, 1, 46                 ; 0xE9 > 'c': unsigned
    la a0, m_s_abc
    la a1, m_s_ab
    call str_cmp
    sgtz a0, a0
    t_eqi a0, 1, 47
    la a0, m_s_hello
    la a1, m_s_hello
    call str_cmp
    t_eqi a0, 0, 48

    ; ----- str_copy (ids 60-73): returns the length of src
    m_strcopy 0, m_s_hello, 0, 5, m_s_hello, 0, 60     ; writes nothing
    m_strcopy 0, m_s_hello, 1, 5, m_s_empty, 1, 62     ; only the 0
    m_strcopy 0, m_s_hello, 5, 5, m_s_hell, 5, 64      ; max = length: cut
    m_strcopy 0, m_s_hello, 6, 5, m_s_hello, 6, 66
    m_strcopy 0, m_s_hello, 20, 5, m_s_hello, 6, 68    ; nothing after the 0
    m_strcopy 0, m_s_empty, 4, 0, m_s_empty, 1, 70
    m_strcopy 3, m_s_hello, 20, 5, m_s_hello, 6, 72

    ; ----- str_chr (ids 80-87)
    m_chr_at m_s_hello, 'l', 2, 80
    m_chr_none m_s_hello, 'z', 81
    m_chr_at m_s_hello, 0, 5, 82
    m_chr_none m_s_empty, 'a', 83
    m_chr_at m_s_empty, 0, 0, 84
    m_chr_at m_s_abe, 0xE9, 2, 85
    m_chr_at m_s_hello, 'o', 4, 86
    m_chr_at m_s_hello, 'h', 0, 87

    ; ----- mem_dma_copy (ids 90-109)
    ; 0 bytes: returns dst at once, nothing written
    la a0, m_buf
    call m_reset
    la s5, m_buf
    addi s5, s5, M_GUARD
    mv a0, s5
    la a1, m_pat
    li a2, 0
    call mem_dma_copy
    t_eq a0, s5, 90
    mv a0, s5
    la a1, m_ccs
    li a2, 16
    call m_check
    t_eqi a0, 0, 91
    ; refused source: the ROM is never a DMA source in U (dma.md)
    t_expect_fail m_dma_r1
    mv a0, s5
    li a1, 0
    li a2, 16
    call mem_dma_copy
    t_eqi zero, 1, 93               ; skipped: dbg_fail never returns
m_dma_r1:
    t_fail_is m_msg_refused, 94
    mv a0, s5
    la a1, m_ccs
    li a2, 16
    call m_check
    t_eqi a0, 0, 97                 ; nothing copied
    ; refused destination: .rodata is a source only in U
    t_expect_fail m_dma_r2
    la a0, m_pat
    mv a1, s5
    li a2, 4
    call mem_dma_copy
    t_eqi zero, 1, 92
m_dma_r2:
    t_fail_is m_msg_refused, 98
    la t0, m_pat
    lbu t1, 0(t0)
    t_eqi t1, 0x0B, 101
    ; 64 bytes, after the refused starts
    la a0, m_buf
    call m_reset
    mv a0, s5
    la a1, m_pat
    li a2, 64
    call mem_dma_copy
    t_eq a0, s5, 102
    mv a0, s5
    la a1, m_pat
    li a2, 64
    call m_check
    t_eqi a0, 0, 103
    ; 17 bytes, misaligned on both sides
    la a0, m_buf
    call m_reset
    addi s5, s5, 1
    mv a0, s5
    la a1, m_pat
    addi a1, a1, 3
    li a2, 17
    call mem_dma_copy
    t_eq a0, s5, 104
    mv a0, s5
    la a1, m_pat
    addi a1, a1, 3
    li a2, 17
    call m_check
    t_eqi a0, 0, 105

    ; ----- t_call_keep on each public routine but mem_dma_copy (ids 200-353)
    la a0, m_buf
    addi a0, a0, M_GUARD
    la a1, m_pat
    li a2, 17
    t_call_keep mem_copy, 200
    la a0, m_buf
    addi a0, a0, M_GUARD + 1
    addi a1, a0, -1
    li a2, 17
    t_call_keep mem_move, 220
    la a0, m_buf
    addi a0, a0, M_GUARD
    li a1, 0x5A
    li a2, 17
    t_call_keep mem_set, 240
    la a0, m_c1
    la a1, m_c2
    li a2, 7
    t_call_keep mem_cmp, 260
    la a0, m_s_hello
    t_call_keep str_len, 280
    la a0, m_s_abc
    la a1, m_s_abd
    t_call_keep str_cmp, 300
    la a0, m_buf
    addi a0, a0, M_GUARD
    la a1, m_s_hello
    li a2, 20
    t_call_keep str_copy, 320
    la a0, m_s_hello
    li a1, 'o'
    t_call_keep str_chr, 340

    ; checks run: copy 193, move 129, set 51, cmp 8, str_len/cmp 9,
    ; str_copy 14, str_chr 8, dma 2 + 4 + 4 + 2 + 2 = 14, keep 8 * 14 = 112
    la t0, t_result
    lw t1, T_RUN(t0)
    t_eqi t1, 538, 400
    t_end

.include "mem.s"
