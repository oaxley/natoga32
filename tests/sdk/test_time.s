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
; @brief    SDK time.s: time_now and the time_read macro (16 3.14, 5.3 row time)
;
; Check ids:
;   1-2     rdcycle before / 6 <= time_now low <= rdcycle after / 6 (unsigned)
;   3       time_now high = 0 at the test's start
;   4       two time_now around one frame: the second is larger by at least
;           CYCLES_PER_FRAME / 6 - 100
;   5       time_read with three registers: hi = 0 at the test's start
;   6       time_read: lo between the two time_now lows around it
;   200-213 t_call_keep time_now
;   300     t_no_yield time_now
;   400     checks run

.include "sdk_test.inc"
.include "n32sdk.inc"

.text
.align 2

.global t_main
t_main:
    t_begin

    ; ----- time_now between two rdcycle (ids 1-3)
    rdcycle s1
    call time_now
    mv s2, a0
    mv s3, a1
    rdcycle s4
    li t0, CYCLES_PER_TIME_TICK
    divu s1, s1, t0
    divu s4, s4, t0
    sltu t0, s2, s1                 ; 1 when now < before / 6
    t_eqi t0, 0, 1
    sltu t0, s4, s2                 ; 1 when after / 6 < now
    t_eqi t0, 0, 2
    t_eqi s3, 0, 3

    ; ----- one frame (id 4): raw sleep.t, thread.s is not included (R1)
    li t0, HW_VBLANK                ; line up on a frame start first: the
    sleep.t t0, zero                ; next wait is then one whole frame
    call time_now
    mv s1, a0
    li t0, HW_VBLANK
    sleep.t t0, zero
    call time_now
    sub t0, a0, s1
    li t1, CYCLES_PER_FRAME / CYCLES_PER_TIME_TICK - 100
    sltu t0, t0, t1                 ; 1 when the step is too small
    t_eqi t0, 0, 4

    ; ----- time_read (ids 5-6)
    call time_now
    mv s1, a0
    time_read s2, s3, s4
    call time_now
    mv s5, a0
    t_eqi s3, 0, 5
    sltu t0, s2, s1                 ; lo < first
    sltu t1, s5, s2                 ; second < lo
    or t0, t0, t1
    t_eqi t0, 0, 6

    ; ----- conventions (ids 200-213, 300)
    t_call_keep time_now, 200
    t_spin_start
    t_no_yield time_now, 300

    ; checks run: 6 + 14 + 1 = 21
    la t0, t_result
    lw t1, T_RUN(t0)
    t_eqi t1, 21, 400
    t_end

.include "time.s"
