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
; @brief    SDK fmt.s: fmt_udec, fmt_dec, fmt_hex (16 3.13, 5.3 row fmt)
;
; Check ids (each case uses 2: id the returned length, id + 1 the text):
;   1-12    fmt_dec: 0, 7, -1, 10, INT_MAX, INT_MIN
;   20-27   fmt_udec: 0xFFFFFFFF, 0, 7, 1000000000
;   40-63   fmt_hex: 0x1A2B widths 0, 2, 4, 6, 8, 9; 0 widths 0, 4;
;           0xFFFFFFFF, 0x80000000 width 0; 0xDEADBEEF width 3; 5 width 1
;   200-253 t_call_keep, 14 ids each, at 200, 220, 240
;   400     checks run
;
; The text is written at f_buf (F_BUF_SIZE bytes of 0xCC before each case);
; f_check compares it, its 0 included, and checks the byte after the 0.

.include "sdk_test.inc"
.include "n32sdk.inc"

.equ F_BUF_SIZE,    16

.bss
.align 3
f_buf:
    .space F_BUF_SIZE

.rodata
.align 3
f_s_0:
    .string "0"
f_s_7:
    .string "7"
f_s_m1:
    .string "-1"
f_s_10:
    .string "10"
f_s_max:
    .string "2147483647"
f_s_min:
    .string "-2147483648"
f_s_umax:
    .string "4294967295"
f_s_1e9:
    .string "1000000000"
f_s_1a2b:
    .string "1A2B"
f_s_2b:
    .string "2B"
f_s_001a2b:
    .string "001A2B"
f_s_00001a2b:
    .string "00001A2B"
f_s_0000:
    .string "0000"
f_s_ffffffff:
    .string "FFFFFFFF"
f_s_80000000:
    .string "80000000"
f_s_eef:
    .string "EEF"
f_s_5:
    .string "5"

.text
.align 2

;----- test helpers (test code). Each changes t0-t3 and a0-a2 only.

; f_reset(): F_BUF_SIZE bytes of 0xCC at f_buf
f_reset:
    la t0, f_buf
    li t1, 0xCC
    addi t2, t0, F_BUF_SIZE
f_reset_loop:
    sb t1, 0(t0)
    addi t0, t0, 1
    bne t0, t2, f_reset_loop
    ret

; f_check(a0 = expected, a1 = length): a0 = 0 when the length + 1 bytes at
; f_buf equal those at expected (its 0 included) and the next byte is 0xCC
f_check:
    la t0, f_buf
    addi a1, a1, 1
    add a2, t0, a1
f_check_loop:
    lbu t1, 0(t0)
    lbu t2, 0(a0)
    bne t1, t2, f_check_bad
    addi t0, t0, 1
    addi a0, a0, 1
    bne t0, a2, f_check_loop
    lbu t1, 0(t0)
    li t3, 0xCC
    bne t1, t3, f_check_bad
    li a0, 0
    ret
f_check_bad:
    li a0, 1
    ret

; f_case routine, v, digits, exp, len, id: routine(v, f_buf, digits); id: it
; returns len, id + 1: f_buf holds exp and its 0, the next byte is unchanged
.macro f_case routine, v, digits, exp, len, id
    call f_reset
    li a0, \v
    la a1, f_buf
    li a2, \digits
    call \routine
    t_eqi a0, \len, \id
    la a0, \exp
    li a1, \len
    call f_check
    t_eqi a0, 0, (\id) + 1
.endm

.global t_main
t_main:
    t_begin

    ; ----- fmt_dec (ids 1-12)
    f_case fmt_dec, 0, 0, f_s_0, 1, 1
    f_case fmt_dec, 7, 0, f_s_7, 1, 3
    f_case fmt_dec, -1, 0, f_s_m1, 2, 5
    f_case fmt_dec, 10, 0, f_s_10, 2, 7
    f_case fmt_dec, 2147483647, 0, f_s_max, 10, 9
    f_case fmt_dec, 0x80000000, 0, f_s_min, 11, 11

    ; ----- fmt_udec (ids 20-27)
    f_case fmt_udec, 0xFFFFFFFF, 0, f_s_umax, 10, 20
    f_case fmt_udec, 0, 0, f_s_0, 1, 22
    f_case fmt_udec, 7, 0, f_s_7, 1, 24
    f_case fmt_udec, 1000000000, 0, f_s_1e9, 10, 26

    ; ----- fmt_hex (ids 40-63)
    f_case fmt_hex, 0x1A2B, 0, f_s_1a2b, 4, 40
    f_case fmt_hex, 0x1A2B, 2, f_s_2b, 2, 42         ; low digits only
    f_case fmt_hex, 0x1A2B, 4, f_s_1a2b, 4, 44
    f_case fmt_hex, 0x1A2B, 6, f_s_001a2b, 6, 46
    f_case fmt_hex, 0x1A2B, 8, f_s_00001a2b, 8, 48
    f_case fmt_hex, 0x1A2B, 9, f_s_00001a2b, 8, 50   ; above 8: 8
    f_case fmt_hex, 0, 0, f_s_0, 1, 52               ; at least 1 digit
    f_case fmt_hex, 0, 4, f_s_0000, 4, 54
    f_case fmt_hex, 0xFFFFFFFF, 0, f_s_ffffffff, 8, 56
    f_case fmt_hex, 0x80000000, 0, f_s_80000000, 8, 58
    f_case fmt_hex, 0xDEADBEEF, 3, f_s_eef, 3, 60
    f_case fmt_hex, 5, 1, f_s_5, 1, 62

    ; ----- t_call_keep on each public routine (ids 200-253)
    li a0, 0x80000000
    la a1, f_buf
    t_call_keep fmt_dec, 200
    li a0, 0xFFFFFFFF
    la a1, f_buf
    t_call_keep fmt_udec, 220
    li a0, 0xDEADBEEF
    la a1, f_buf
    li a2, 0
    t_call_keep fmt_hex, 240

    ; checks run: dec 12, udec 8, hex 24, keep 3 * 14 = 42
    la t0, t_result
    lw t1, T_RUN(t0)
    t_eqi t1, 86, 400
    t_end

.include "fmt.s"
