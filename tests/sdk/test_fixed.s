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
; @brief    SDK fixed.s: fixed-point maths fx_* (16 3.16, 5.3 rows fixed, all)
;
; Check ids:
;   1-7     fx_mul: signs, floor, overflow keeps the low 32 bits, f 8, 0, 32
;   10-20   fx_mul16 / fx_mul12 / fx_mul8 macros, rd = ra, rd = rb
;   30-41   fx_div: signs, toward zero, saturation, b = 0, INT_MIN / 1, f 32
;   50-55   fx_sin at 0, 1/4, 1/2, 3/4 turn, index 1, high bits ignored;
;           51 is also the B4 check: the game's 3-byte .bss / .rodata / .data
;           come before fixed.s, and the table still reads right
;   56-58   fx_cos at 0, 1/4, 1/2 turn
;   59      table symmetry: fx_sin(a) = -fx_sin(-a) for the 1,024 entries
;   70-76   fx_isqrt: 0, 1, 2, 4, 0xFFFE0001, 0xFFFE0000, 0xFFFFFFFF
;   80-84   fx_from_int, fx_to_int (floor), fx_conv down, up, same
;   200-269 t_call_keep, 14 ids each, at 200, 220, 240, 260 (fx_mul, fx_div,
;           fx_sin, fx_isqrt)
;   300-304 t_no_yield on fx_mul, fx_div, fx_sin, fx_cos, fx_isqrt
;   400     checks run

.include "sdk_test.inc"
.include "n32sdk.inc"

; a game's own data before the SDK file (16 5.3 row all, B4): 3 bytes in each
; section, so fixed.s starts its sections at an odd address
.bss
.align 3
x_game_bss:
    .space 3

.rodata
.align 3
x_game_rodata:
    .byte 1, 2, 3

.data
.align 3
x_game_data:
    .byte 4, 5, 6

.text
.align 2

;----- x_mul a, b, f, expected, id: fx_mul(a, b, f) = expected
.macro x_mul a, b, f, expected, id
    li a0, \a
    li a1, \b
    li a2, \f
    call fx_mul
    t_eqi a0, \expected, \id
.endm

;----- x_div a, b, f, expected, id: fx_div(a, b, f) = expected
.macro x_div a, b, f, expected, id
    li a0, \a
    li a1, \b
    li a2, \f
    call fx_div
    t_eqi a0, \expected, \id
.endm

;----- x_one routine, v, expected, id: routine(v) = expected
.macro x_one routine, v, expected, id
    li a0, \v
    call \routine
    t_eqi a0, \expected, \id
.endm

.global t_main
t_main:
    t_begin

    ; ----- fx_mul (ids 1-7)
    x_mul 0x18000, 0x28000, 16, 0x3C000, 1
    x_mul -0x18000, 0x28000, 16, 0xFFFC4000, 2
    x_mul -1, 1, 16, 0xFFFFFFFF, 3
    x_mul 0x7FFF0000, 0x20000, 16, 0xFFFE0000, 4
    x_mul 0x100, 0x100, 8, 0x100, 5
    x_mul 3, 5, 0, 15, 6
    x_mul 3, 5, 32, 15, 7

    ; ----- macros (ids 10-20)
    li a0, 0x18000
    li a1, 0x28000
    fx_mul16 a2, a0, a1
    t_eqi a2, 0x3C000, 10
    li a0, -0x18000
    fx_mul16 a2, a0, a1
    t_eqi a2, 0xFFFC4000, 11
    li a0, -1
    li a1, 1
    fx_mul16 a2, a0, a1
    t_eqi a2, 0xFFFFFFFF, 12
    li a0, 0x7FFF0000
    li a1, 0x20000
    fx_mul16 a2, a0, a1
    t_eqi a2, 0xFFFE0000, 13
    li a0, 0x100
    li a1, 0x100
    fx_mul8 a2, a0, a1
    t_eqi a2, 0x100, 14
    li a0, 0x1800                   ; 1.5 x 2.5 in 4.12
    li a1, 0x2800
    fx_mul12 a2, a0, a1
    t_eqi a2, 0x3C00, 15
    li a0, -0x1800
    fx_mul12 a2, a0, a1
    t_eqi a2, 0xFFFFC400, 16
    li a0, 0x18000                  ; rd = ra
    li a1, 0x28000
    fx_mul16 a0, a0, a1
    t_eqi a0, 0x3C000, 17
    t_eqi a1, 0x28000, 18           ; rb kept
    li a0, 0x100                    ; rd = rb
    li a1, 0x100
    fx_mul8 a1, a0, a1
    t_eqi a1, 0x100, 19
    li a0, -0x1800                  ; rd = ra, f 12
    li a1, 0x2800
    fx_mul12 a0, a0, a1
    t_eqi a0, 0xFFFFC400, 20

    ; ----- fx_div (ids 30-41)
    x_div 0x10000, 0x30000, 16, 0x5555, 30
    x_div -0x10000, 0x30000, 16, 0xFFFFAAAB, 31
    x_div 7, 2, 0, 3, 32
    x_div -7, 2, 0, 0xFFFFFFFD, 33
    x_div 7, -2, 0, 0xFFFFFFFD, 34
    x_div 0x70000000, 0x100, 16, 0x7FFFFFFF, 35
    x_div -0x70000000, 0x100, 16, 0x80000000, 36
    x_div 5, 0, 16, 0x7FFFFFFF, 37
    x_div 0, 0, 16, 0x7FFFFFFF, 38
    x_div -5, 0, 16, 0x80000000, 39
    x_div 0x80000000, 1, 0, 0x80000000, 40
    x_div 7, 2, 32, 3, 41

    ; ----- fx_sin, fx_cos (ids 50-58)
    x_one fx_sin, 0, 0, 50
    x_one fx_sin, 0x4000, 4096, 51
    x_one fx_sin, 0x8000, 0, 52
    x_one fx_sin, 0xC000, -4096, 53
    x_one fx_sin, 0x40, 25, 54
    x_one fx_sin, 0x14000, 4096, 55
    x_one fx_cos, 0, 4096, 56
    x_one fx_cos, 0x4000, 0, 57
    x_one fx_cos, 0x8000, -4096, 58

    ; ----- symmetry (id 59): s1 = angle a, s2 = number of mismatches
    li s1, 0
    li s2, 0
x_sym:
    mv a0, s1
    call fx_sin
    mv s3, a0
    neg a0, s1
    call fx_sin
    add s3, s3, a0
    snez s3, s3
    add s2, s2, s3
    addi s1, s1, 0x40
    li t0, 0x10000
    bltu s1, t0, x_sym
    t_eqi s2, 0, 59

    ; ----- fx_isqrt (ids 70-76)
    x_one fx_isqrt, 0, 0, 70
    x_one fx_isqrt, 1, 1, 71
    x_one fx_isqrt, 2, 1, 72
    x_one fx_isqrt, 4, 2, 73
    x_one fx_isqrt, 0xFFFE0001, 65535, 74
    x_one fx_isqrt, 0xFFFE0000, 65534, 75
    x_one fx_isqrt, 0xFFFFFFFF, 65535, 76

    ; ----- conversions (ids 80-84)
    li a0, 3
    fx_from_int a1, a0, 16
    t_eqi a1, 0x30000, 80
    li a0, -0x18000
    fx_to_int a1, a0, 16
    t_eqi a1, -2, 81
    li a0, 0x18000
    fx_conv a1, a0, 16, 8
    t_eqi a1, 0x180, 82
    li a0, 0x180
    fx_conv a1, a0, 8, 16
    t_eqi a1, 0x18000, 83
    li a0, 0x1234
    fx_conv a1, a0, 12, 12
    t_eqi a1, 0x1234, 84

    ; ----- t_call_keep (ids 200-269)
    li a0, -0x18000
    li a1, 0x28000
    li a2, 16
    t_call_keep fx_mul, 200
    li a0, -0x10000
    li a1, 0x30000
    li a2, 16
    t_call_keep fx_div, 220
    li a0, 0xC000
    t_call_keep fx_sin, 240
    li a0, 0xFFFFFFFF
    t_call_keep fx_isqrt, 260

    ; ----- t_no_yield (ids 300-304)
    t_spin_start
    li a0, 0x18000
    li a1, 0x28000
    li a2, 16
    t_no_yield fx_mul, 300
    li a0, -0x10000
    li a1, 0x30000
    li a2, 16
    t_no_yield fx_div, 301
    li a0, 0x4000
    t_no_yield fx_sin, 302
    li a0, 0x4000
    t_no_yield fx_cos, 303
    li a0, 0xFFFFFFFF
    t_no_yield fx_isqrt, 304

    ; checks run: 7 + 11 + 12 + 9 + 1 + 7 + 5 + 4 * 14 + 5 = 113
    la t0, t_result
    lw t1, T_RUN(t0)
    t_eqi t1, 113, 400
    t_end

.include "fixed.s"
