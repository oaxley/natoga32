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
; @brief    SDK debug with SDK_NDEBUG: dbg_assert* produce no code (16 3.15)

.define SDK_NDEBUG

.include "sdk_test.inc"
.include "n32sdk.inc"

.rodata
n_msg:
    .string "must not trap"

.text
.global t_main
t_main:
    t_begin

    ; false asserts: no code, so no trap and a0, ra are kept
    li a0, 0x1111
    li ra, 0x2222
    li a1, 1
    li a2, 2
n_before:
    dbg_assert zero, n_msg
    dbg_assert_eq a1, a2, n_msg
    dbg_assert_ne a1, a1, n_msg
    dbg_assert_ltu a2, a1, n_msg
n_after:
    t_eqi a0, 0x1111, 1
    t_eqi ra, 0x2222, 2
    la t0, n_before
    la t1, n_after
    t_eq t0, t1, 3                  ; not a single instruction between them

    la t0, t_result
    lw t1, T_FAILS(t0)
    t_eqi t1, 0, 4
    lw t1, T_RUN(t0)
    t_eqi t1, 4, 5
    t_end

.include "debug.s"
