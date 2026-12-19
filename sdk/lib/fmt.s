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
; @brief    NATOGA32 SDK number formatting: fmt_* (16 3.13)
;
; Every routine follows the SDK calling convention (16 3.2): it changes only
; a0-a7, t0-t6 and ra, uses at most 32 bytes of stack (sp stays 16-byte
; aligned), and runs to its end without giving the CPU away. The text ends
; with a 0; the returned length does not count it.

.ifndef SDK_FMT
.define SDK_FMT

.include "n32sdk.inc"

.text
.align 2

;----- fmt_udec(a0 = v, a1 = buf) -> a0 = length. v as unsigned decimal, 1-10
; digits, so buf holds 11 bytes (12 for fmt_dec). The digits come out low
; first (remu / divu by 10) into 16 bytes of stack, then are copied reversed
; into buf. Changes t0-t2, a1.
.global fmt_udec
fmt_udec:
    addi sp, sp, -16
    mv t0, sp                       ; t0 = next free digit slot
    li t2, 10
fmt__udec_digit:
    remu t1, a0, t2
    divu a0, a0, t2
    addi t1, t1, '0'
    sb t1, 0(t0)
    addi t0, t0, 1
    bnez a0, fmt__udec_digit
    sub a0, t0, sp
fmt__udec_copy:
    addi t0, t0, -1
    lbu t2, 0(t0)
    sb t2, 0(a1)
    addi a1, a1, 1
    bne t0, sp, fmt__udec_copy
    sb zero, 0(a1)
    addi sp, sp, 16
    ret

;----- fmt_dec(a0 = v, a1 = buf) -> a0 = length. v as signed decimal; a
; negative v gives '-' then 0 - v as unsigned, so INT_MIN gives -2147483648
; (11 characters, buf holds 12 bytes). Changes t0-t2, a1, ra.
.global fmt_dec
fmt_dec:
    bgez a0, fmt_udec
    li t0, '-'
    sb t0, 0(a1)
    addi a1, a1, 1
    sub a0, zero, a0
    addi sp, sp, -16
    sw ra, 0(sp)
    call fmt_udec
    lw ra, 0(sp)
    addi sp, sp, 16
    addi a0, a0, 1
    ret

;----- fmt_hex(a0 = v, a1 = buf, a2 = digits) -> a0 = length. v as upper-case
; hex, no 0x. digits = 0: as many as needed, at least 1; above 8: 8. When v has
; more digits than asked, only the low ones are written (as %0*X of v masked to
; digits nibbles). buf holds 9 bytes. Changes t0-t3, a1, a2.
.global fmt_hex
fmt_hex:
    li t0, 8
    bleu a2, t0, fmt__hex_width
    mv a2, t0
fmt__hex_width:
    bnez a2, fmt__hex_write
    mv t1, a0                       ; digits = 0: count the nibbles
fmt__hex_count:
    addi a2, a2, 1
    srli t1, t1, 4
    bnez t1, fmt__hex_count
fmt__hex_write:
    add t1, a1, a2                  ; written from the end, low nibble first
    sb zero, 0(t1)
fmt__hex_digit:
    addi t1, t1, -1
    andi t2, a0, 15
    addi t2, t2, '0'
    sltiu t3, t2, '9' + 1
    bnez t3, fmt__hex_store
    addi t2, t2, 'A' - '9' - 1
fmt__hex_store:
    sb t2, 0(t1)
    srli a0, a0, 4
    bne t1, a1, fmt__hex_digit
    mv a0, a2
    ret

.endif
