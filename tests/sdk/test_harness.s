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
; @brief    SDK test harness self-test: passing checks, an expected ebreak,
;           t_call_keep of a routine that keeps the rules, t_no_yield (16 5.3)

.include "sdk_test.inc"
.include "n32sdk.inc"

.rodata
h_msg:
    .string "expected failure"

.text
; keeps the rules: uses 256 bytes of stack and t0-t6/a2-a7, returns a0 + a1 in
; a0 and 0x1234 in a1
h_routine:
    addi sp, sp, -256
    sw s0, 0(sp)
    sw ra, 252(sp)
    li s0, 99
    add a0, a0, a1
    li a1, 0x1234
    li t0, 7
    li a2, 8
    lw ra, 252(sp)
    lw s0, 0(sp)
    addi sp, sp, 256
    ret

; does not give the CPU away: returns a0 + 1
x_plain:
    addi a0, a0, 1
    ret

; gives the CPU away once
x_yields:
    yield.t
    ret

.global t_main
t_main:
    t_begin

    ; two-register and immediate checks
    li a0, 5
    li a1, 5
    li a2, 6
    t_eq a0, a1, 1
    t_ne a0, a2, 2
    t_eqi a2, 6, 3
    t_eqi a0, -1 + 6, 4
    li a3, 0x12345678
    t_eqi a3, 0x12345678, 5

    ; an expected ebreak with its message
    t_expect_fail h_resume
    la a0, h_msg
    li ra, 0x0BADC0DE
    ebreak
    t_eqi zero, 1, 6                ; skipped: the trap resumes at h_resume
h_resume:
    t_fail_is h_msg, 10
    la t0, t_result
    lw t1, T_RA(t0)
    t_eqi t1, 0x0BADC0DE, 13
    lw t1, T_FAILS(t0)
    t_eqi t1, 1, 14

    ; t_call_keep: a0, a1 are the results
    li a0, 40
    li a1, 2
    li s3, 0x33
    t_call_keep h_routine, 20
    t_eqi a0, 42, 34
    t_eqi a1, 0x1234, 35
    t_eqi s3, 0x33, 36              ; the caller's s3 is back

    ; t_no_yield: a routine that keeps the CPU, its a0 is kept
    t_spin_start
    li a0, 5
    t_no_yield x_plain, 60
    t_eqi a0, 6, 61

    ; a routine that yields: the spin thread ran
    t_spin_start                    ; second use: no second spin thread
    la t0, t__spin_count
    lw t1, 0(t0)
    call x_yields
    la t0, t__spin_count
    lw t2, 0(t0)
    t_ne t1, t2, 62
    sub t2, t2, t1
    t_eqi t2, 1, 63                 ; one spin thread: one turn per yield

    ; checks counted: 5 + 3 (t_fail_is) + 2 + 14 (t_call_keep) + 3 + 4 = 31
    la t0, t_result
    lw t1, T_RUN(t0)
    t_eqi t1, 31, 37
    t_end
