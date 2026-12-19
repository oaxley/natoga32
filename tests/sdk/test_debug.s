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
; @brief    SDK debug: dbg_fail and the dbg_assert* macros (16 3.15)

.include "sdk_test.inc"
.include "n32sdk.inc"

.rodata
d_msg1:
    .string "assert false"
d_msg2:
    .string "second assert"
d_msg_eq:
    .string "eq false"
d_msg_ne:
    .string "ne false"
d_msg_ltu:
    .string "ltu false"
d_msg_fail:
    .string "direct dbg_fail"
d_msg_never:
    .string "never shown"

.text
; t2 = 1 when lo < ra <= hi (T_RA of the last caught ebreak), else 0.
; Changes t0-t3.
.macro d_ra_within lo, hi
    la t0, t_result
    lw t1, T_RA(t0)
    la t0, \lo
    sltu t2, t0, t1             ; lo < ra
    la t0, \hi
    sltu t3, t0, t1             ; hi < ra
    xori t3, t3, 1              ; ra <= hi
    and t2, t2, t3
.endm

.global t_main
t_main:
    t_begin

    ; ----- true asserts change nothing (ids 1-9)
    li a0, 0x0A0A
    li ra, 0x0B0B
    li a1, 1
    li a2, -1
    li a3, 0x80000000
    dbg_assert a1, d_msg_never
    dbg_assert a2, d_msg_never
    dbg_assert a3, d_msg_never
    dbg_assert_eq a1, a1, d_msg_never
    dbg_assert_ne a1, a2, d_msg_never
    dbg_assert_ltu a1, a2, d_msg_never     ; 1 < 0xFFFFFFFF unsigned
    dbg_assert_ltu zero, a1, d_msg_never
    t_eqi a0, 0x0A0A, 1
    t_eqi ra, 0x0B0B, 2
    t_eqi a1, 1, 3
    t_eqi a2, -1, 4
    la t0, t_result
    lw t1, T_FAILS(t0)
    t_eqi t1, 0, 5

    ; ----- dbg_assert false (ids 10-13)
    t_expect_fail d_r1
    li a1, 0
d_b1:
    dbg_assert a1, d_msg1
d_a1:
    t_eqi zero, 1, 9                ; skipped: dbg_fail never returns
d_r1:
    t_fail_is d_msg1, 10
    d_ra_within d_b1, d_a1
    t_eqi t2, 1, 13

    ; ----- two asserts in a row: distinct \@ labels (ids 20-28)
    li a1, 5
    t_expect_fail d_r2
    dbg_assert a1, d_msg_never      ; true: must jump to its own ok label
d_b2:
    dbg_assert zero, d_msg2         ; false
d_a2:
    t_eqi zero, 1, 19               ; skipped
d_r2:
    t_fail_is d_msg2, 20
    d_ra_within d_b2, d_a2
    t_eqi t2, 1, 23

    ; ----- dbg_assert_eq false (ids 30-33)
    li a1, 3
    li a2, 4
    t_expect_fail d_r3
d_b3:
    dbg_assert_eq a1, a2, d_msg_eq
d_a3:
    t_eqi zero, 1, 29
d_r3:
    t_fail_is d_msg_eq, 30
    d_ra_within d_b3, d_a3
    t_eqi t2, 1, 33

    ; ----- dbg_assert_ne false (ids 40-43)
    li a1, 7
    t_expect_fail d_r4
d_b4:
    dbg_assert_ne a1, a1, d_msg_ne
d_a4:
    t_eqi zero, 1, 39
d_r4:
    t_fail_is d_msg_ne, 40
    d_ra_within d_b4, d_a4
    t_eqi t2, 1, 43

    ; ----- dbg_assert_ltu false: equal, and greater unsigned (ids 50-58)
    li a1, 9
    t_expect_fail d_r5
d_b5:
    dbg_assert_ltu a1, a1, d_msg_ltu
d_a5:
    t_eqi zero, 1, 49
d_r5:
    t_fail_is d_msg_ltu, 50
    d_ra_within d_b5, d_a5
    t_eqi t2, 1, 53
    li a1, -1
    li a2, 1
    t_expect_fail d_r6
d_b6:
    dbg_assert_ltu a1, a2, d_msg_ltu   ; 0xFFFFFFFF < 1 is false unsigned
d_a6:
    t_eqi zero, 1, 54
d_r6:
    t_fail_is d_msg_ltu, 55
    d_ra_within d_b6, d_a6
    t_eqi t2, 1, 58

    ; ----- dbg_fail called directly: ra is the caller's (ids 60-64)
    t_expect_fail d_r7
    la a0, d_msg_fail
    call dbg_fail
d_ret7:
    t_eqi zero, 1, 59
d_r7:
    t_fail_is d_msg_fail, 60
    la t0, t_result
    lw t1, T_RA(t0)
    la t2, d_ret7
    t_eq t1, t2, 63
    lw t1, T_FAILS(t0)
    t_eqi t1, 7, 64

    ; checks run: 5 + 6 * (3 + 1) + 3 + 2 = 34
    la t0, t_result
    lw t1, T_RUN(t0)
    t_eqi t1, 34, 70
    t_end

.include "debug.s"
