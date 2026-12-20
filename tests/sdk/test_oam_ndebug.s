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
; @brief    SDK oam.s with SDK_NDEBUG: an index outside 0-2047 is taken mod 2048 (16 3.9)
;
; Check ids:
;   1-3     oam_set(2048 + 3): entry 3 written, entry 2048 + 3 (the guard) kept
;   4-5     oam_move(-1): entry 2047 written
;   6       no dbg_fail caught
;   10      number of checks run

.define SDK_NDEBUG

.include "sdk_test.inc"
.include "n32sdk.inc"

.equ X_GUARD_VALUE, 0xDEADBEEF
.equ X_E3,          3 * OAM_ENTRY_SIZE
.equ X_E3_HI,       3 * OAM_ENTRY_SIZE + 4

.text
.align 2
.global t_main
t_main:
    t_begin
    la t0, x_guard
    li t1, X_GUARD_VALUE
    sw t1, 0(t0)
    sw t1, 4(t0)
    la s0, oam_shadow

    li a0, 2048 + 3
    li a1, 10
    li a2, 20
    li a3, OAM_ENABLE
    li a4, 0x3333
    call oam_set
    lw t0, X_E3(s0)
    t_eqi t0, OAM_ENABLE | 10 | (20 << 11), 1
    lw t0, X_E3_HI(s0)
    t_eqi t0, 0x3333, 2
    la t0, x_guard
    lw t1, 0(t0)
    lw t2, 4(t0)
    xor t1, t1, t2                  ; both still X_GUARD_VALUE
    t_eqi t1, 0, 3

    li a0, -1
    li a1, -2
    li a2, -3
    call oam_move
    li t1, 2047 * OAM_ENTRY_SIZE
    add t1, s0, t1
    lw t0, 0(t1)
    t_eqi t0, 0x7FE | (0x3FD << 11), 4
    la t0, x_guard
    lw t1, 0(t0)
    t_eqi t1, X_GUARD_VALUE, 5

    la t0, t_result
    lw t1, T_FAILS(t0)
    t_eqi t1, 0, 6

    la t0, t_result
    lw t1, T_RUN(t0)
    t_eqi t1, 6, 10
    t_end

.include "oam.s"

; right after oam_shadow
.bss
.align 3
x_guard:    .space 8

.text
.align 2
