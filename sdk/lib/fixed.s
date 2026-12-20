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
; @brief    NATOGA32 SDK fixed-point maths: fx_* (16 3.16)
;
; Signed two's complement numbers with f fraction bits: 16.16, 8.8, 4.12.
; Every routine follows the SDK calling convention (16 3.2): it changes only
; a0-a7, t0-t6 and ra, uses no stack, and runs to its end without giving the
; CPU away. The macros fx_mul16 / fx_mul12 / fx_mul8, fx_from_int, fx_to_int
; and fx_conv are in n32sdk.inc.

.ifndef SDK_FIXED
.define SDK_FIXED

.include "n32sdk.inc"

.rodata
.align 3
.include "fx_sin.inc"

.text
.align 2

;----- fx_mul(a0 = a, a1 = b, a2 = f) -> a0 = (a x b) >> f. The signed 64-bit
; product shifted right arithmetically (floor), low 32 bits kept: no
; saturation. f is taken mod 32; f = 0 gives the low word of the product.
; Changes t0, a0, a2.
.global fx_mul
fx_mul:
    andi a2, a2, 31
    mulh t0, a0, a1                 ; high word first: a0 is overwritten next
    mul a0, a0, a1
    beqz a2, fx__mul_ret            ; a shift by 32 - 0 would be a shift by 0
    srl a0, a0, a2
    neg a2, a2                      ; sll uses (-f) mod 32 = 32 - f
    sll t0, t0, a2
    or a0, a0, t0
fx__mul_ret:
    ret

;----- fx_div(a0 = a, a1 = b, a2 = f) -> a0 = (a << f) / b, rounded toward
; zero. The 64-bit dividend is divided by shift and subtract on the absolute
; values. b = 0 gives 0x7FFFFFFF when a >= 0, else 0x80000000; a quotient
; outside the signed 32-bit range saturates the same way, by the sign of the
; result. f is taken mod 32. Changes t0-t4, a0-a2.
.global fx_div
fx_div:
    andi a2, a2, 31
    beqz a1, fx__div_by_zero
    xor t0, a0, a1                  ; bit 31: sign of the result
    srai t1, a0, 31                 ; a0 = |a|, a1 = |b| (unsigned)
    xor a0, a0, t1
    sub a0, a0, t1
    srai t1, a1, 31
    xor a1, a1, t1
    sub a1, a1, t1
    li t1, 0                        ; t1:a0 = |a| << f on 64 bits
    beqz a2, fx__div_shifted
    neg t2, a2                      ; srl by (-f) mod 32 = 32 - f
    srl t1, a0, t2
    sll a0, a0, a2
fx__div_shifted:
    bgeu t1, a1, fx__div_sat        ; quotient >= 2^32
    li t3, 32
fx__div_bit:                        ; t1 = remainder, a0 = dividend / quotient
    srli t2, t1, 31                 ; bit shifted out of the remainder
    slli t1, t1, 1
    srli t4, a0, 31
    or t1, t1, t4
    slli a0, a0, 1
    bnez t2, fx__div_sub
    bltu t1, a1, fx__div_next
fx__div_sub:
    sub t1, t1, a1
    ori a0, a0, 1
fx__div_next:
    addi t3, t3, -1
    bnez t3, fx__div_bit
    bltz t0, fx__div_neg
    bltz a0, fx__div_sat            ; positive quotient >= 2^31
    ret
fx__div_neg:
    li t1, 0x80000000
    bgtu a0, t1, fx__div_sat        ; negative quotient below -2^31
    neg a0, a0
    ret
fx__div_by_zero:
    mv t0, a0                       ; saturate by the sign of a
fx__div_sat:
    li a0, 0x7FFFFFFF
    bgez t0, fx__div_ret
    li a0, 0x80000000
fx__div_ret:
    ret

;----- fx_sin(a0 = angle) -> a0 = sin in 4.12 (-4096 ... 4096). angle in
; 1 / 65,536 of a turn, bits 16-31 ignored; table entry (angle >> 6) & 1023,
; no interpolation. Changes t0, a0.
.global fx_sin
fx_sin:
    srli a0, a0, 6
    andi a0, a0, 1023
    slli a0, a0, 1
    la t0, fx__sin_table
    add t0, t0, a0
    lh a0, 0(t0)
    ret

;----- fx_cos(a0 = angle) -> a0 = cos in 4.12: fx_sin(angle + 0x4000).
; Changes t0, a0.
.global fx_cos
fx_cos:
    li t0, 0x4000
    add a0, a0, t0
    j fx_sin

;----- fx_isqrt(a0 = v) -> a0 = floor(sqrt(v)), v unsigned. One result bit
; per step, from bit 15 down. Changes t0-t2, a0.
.global fx_isqrt
fx_isqrt:
    li t0, 0                        ; t0 = result
    li t1, 0x40000000               ; t1 = bit, a power of 4
fx__isqrt_top:
    bleu t1, a0, fx__isqrt_step
    srli t1, t1, 2
    bnez t1, fx__isqrt_top
fx__isqrt_step:
    beqz t1, fx__isqrt_done
    add t2, t0, t1
    srli t0, t0, 1
    bltu a0, t2, fx__isqrt_next
    sub a0, a0, t2
    add t0, t0, t1
fx__isqrt_next:
    srli t1, t1, 2
    j fx__isqrt_step
fx__isqrt_done:
    mv a0, t0
    ret

.endif
