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
; @brief    SDK thread.s: thr_* routines and macros, mutex (16 3.14, 5.3 row thread)
;
; Check ids:
;   1-3     thr_start_l x_child, s1 = 0x1234: the child's tp and a0 are 0x1234,
;           the tid returned is 1-7
;   10-11   thr_wait / thr_signal: the child sleeps (flag 0), then wakes (flag 1)
;   20      thr_wait_frames(3) moves INPUT_FRAME by 3
;   21-22   thr_sleep(CYCLES_PER_FRAME) takes between 1 and 2 frames of rdcycle
;   30-32   mutex: B waits while thread 0 holds m across 2 frames (got 0),
;           then gets it after thr_unlock (got 1, word 0)
;   40-42   two waiters, each gives the CPU away inside the section: both get
;           it once, never two inside at once, word 0 at the end
;   50-52   recursive thr_lock -> dbg_fail "thr_lock: already held"
;   55-57   thr_unlock of a free mutex -> dbg_fail "thr_unlock: not the owner"
;   60-64   thr_unlock of a mutex held by a sleeping child -> same message;
;           the word is the child's tid + 1, then 0 once the child unlocked
;   200-353 t_call_keep, 14 ids each, at 200, 220, ... 340 (8 routines)
;   360-364 t_no_yield: thr_signal, thr_wait_frames(0) (and INPUT_FRAME
;           unchanged), thr_unlock, thr_sleep(0)
;   400     checks run

.include "sdk_test.inc"
.include "n32sdk.inc"

.equ X_INPUTS,  IO_BASE + IO_SLOT_INPUTS * IO_SLOT_SIZE
.equ X_KEY,     0x10000123          ; software key of the wait / signal test
.equ X_KEY2,    0x10000124          ; software key of the t_call_keep thr_wait
.equ X_KEY3,    0x10000125          ; the key x_holder sleeps on

.rodata
.align 3
x_msg_held:
    .string "thr_lock: already held"
x_msg_owner:
    .string "thr_unlock: not the owner"

.bss
.align 3
x_tp:       .space 4                ; x_child: its tp
x_a0:       .space 4                ; x_child: its a0
x_flag:     .space 4                ; x_waiter: 1 once woken
x_got:      .space 4                ; x_lockb: 1 once it held x_m
x_inside:   .space 4                ; x_excl: threads inside the section
x_maxin:    .space 4                ; x_excl: largest x_inside seen
x_count:    .space 4                ; x_excl: sections done
x_m:        .space 4                ; mutexes
x_m2:       .space 4
x_m3:       .space 4
x_m4:       .space 4
x_m5:       .space 4

.text
.align 2

;----- x_child: thr_enter, stores tp and a0, ends.
x_child:
    thr_enter
    la t0, x_tp
    sw tp, 0(t0)
    la t0, x_a0
    sw a0, 0(t0)
    end.t

;----- x_waiter: thr_wait(X_KEY), x_flag = 1, ends.
x_waiter:
    li a0, X_KEY
    call thr_wait
    la t0, x_flag
    li t1, 1
    sw t1, 0(t0)
    end.t

;----- x_lockb: thr_lock(x_m), x_got = 1, thr_unlock(x_m), ends.
x_lockb:
    la a0, x_m
    call thr_lock
    la t0, x_got
    li t1, 1
    sw t1, 0(t0)
    la a0, x_m
    call thr_unlock
    end.t

;----- x_excl: thr_lock(x_m5), x_inside += 1 (max kept in x_maxin),
; thr_yield inside the section, x_inside -= 1, x_count += 1,
; thr_unlock(x_m5), ends.
x_excl:
    la a0, x_m5
    call thr_lock
    la t0, x_inside
    lw t1, 0(t0)
    addi t1, t1, 1
    sw t1, 0(t0)
    la t0, x_maxin
    lw t2, 0(t0)
    bgeu t2, t1, x_excl_max
    sw t1, 0(t0)
x_excl_max:
    call thr_yield
    la t0, x_inside
    lw t1, 0(t0)
    addi t1, t1, -1
    sw t1, 0(t0)
    la t0, x_count
    lw t1, 0(t0)
    addi t1, t1, 1
    sw t1, 0(t0)
    la a0, x_m5
    call thr_unlock
    end.t

;----- x_holder: thr_lock(x_m2), thr_wait(X_KEY3), thr_unlock(x_m2), ends.
x_holder:
    la a0, x_m2
    call thr_lock
    li a0, X_KEY3
    call thr_wait
    la a0, x_m2
    call thr_unlock
    end.t

;----- x_signaller: thr_signal(X_KEY2), ends.
x_signaller:
    li a0, X_KEY2
    call thr_signal
    end.t

.global t_main
t_main:
    t_begin

    ; ----- thr_start_l / thr_enter (ids 1-3)
    li s1, 0x1234
    thr_start_l x_child, s1
    mv s2, a0
    call thr_yield
    la t0, x_tp
    lw t1, 0(t0)
    t_eqi t1, 0x1234, 1
    la t0, x_a0
    lw t1, 0(t0)
    t_eqi t1, 0x1234, 2
    addi t0, s2, -1
    sltiu t0, t0, 7                 ; 1 when the tid is 1-7
    t_eqi t0, 1, 3

    ; ----- thr_wait / thr_signal (ids 10-11)
    thr_start_l x_waiter, zero
    call thr_yield                  ; the child runs and sleeps on X_KEY
    la t0, x_flag
    lw t1, 0(t0)
    t_eqi t1, 0, 10
    li a0, X_KEY
    call thr_signal
    call thr_yield
    la t0, x_flag
    lw t1, 0(t0)
    t_eqi t1, 1, 11

    ; ----- thr_wait_frames(3) (id 20)
    li s3, X_INPUTS
    lw s1, INPUT_FRAME(s3)
    li a0, 3
    call thr_wait_frames
    lw t0, INPUT_FRAME(s3)
    sub t0, t0, s1
    t_eqi t0, 3, 20

    ; ----- thr_sleep(CYCLES_PER_FRAME) (ids 21-22)
    rdcycle s1
    li a0, CYCLES_PER_FRAME
    call thr_sleep
    rdcycle t0
    sub s1, t0, s1
    li t0, CYCLES_PER_FRAME
    sltu t1, s1, t0                 ; 1 when shorter than a frame
    t_eqi t1, 0, 21
    li t0, 2 * CYCLES_PER_FRAME
    sltu t1, s1, t0                 ; 1 when shorter than 2 frames
    t_eqi t1, 1, 22

    ; ----- mutex held across frames (ids 30-32)
    la a0, x_m
    call thr_lock
    thr_start_l x_lockb, zero
    li a0, 2
    call thr_wait_frames            ; B runs and waits on x_m
    la t0, x_got
    lw t1, 0(t0)
    t_eqi t1, 0, 30
    la a0, x_m
    call thr_unlock
    call thr_yield                  ; B takes x_m, unlocks it, ends
    la t0, x_got
    lw t1, 0(t0)
    t_eqi t1, 1, 31
    la t0, x_m
    lw t1, 0(t0)
    t_eqi t1, 0, 32

    ; ----- two waiters (ids 40-42)
    thr_start_l x_excl, zero
    thr_start_l x_excl, zero
    li a0, 2
    call thr_wait_frames
    la t0, x_count
    lw t1, 0(t0)
    t_eqi t1, 2, 40
    la t0, x_maxin
    lw t1, 0(t0)
    t_eqi t1, 1, 41
    la t0, x_m5
    lw t1, 0(t0)
    t_eqi t1, 0, 42

    ; ----- recursive lock (ids 50-52)
    la a0, x_m3
    call thr_lock
    t_expect_fail x_rec_resume
    la a0, x_m3
    call thr_lock
    t_eqi zero, 1, 50               ; skipped: dbg_fail never returns
x_rec_resume:
    t_fail_is x_msg_held, 50
    la a0, x_m3
    call thr_unlock

    ; ----- unlock of a free mutex (ids 55-57)
    t_expect_fail x_free_resume
    la a0, x_m3
    call thr_unlock
    t_eqi zero, 1, 55
x_free_resume:
    t_fail_is x_msg_owner, 55

    ; ----- unlock of another thread's mutex (ids 60-64)
    thr_start_l x_holder, zero
    mv s2, a0
    call thr_yield                  ; the child locks x_m2, sleeps on X_KEY3
    t_expect_fail x_other_resume
    la a0, x_m2
    call thr_unlock
    t_eqi zero, 1, 60
x_other_resume:
    t_fail_is x_msg_owner, 60
    la t0, x_m2
    lw t1, 0(t0)
    addi t2, s2, 1
    t_eq t1, t2, 63
    li a0, X_KEY3
    call thr_signal
    call thr_yield                  ; the child unlocks x_m2, ends
    la t0, x_m2
    lw t1, 0(t0)
    t_eqi t1, 0, 64

    ; ----- t_call_keep (ids 200-353)
    t_call_keep thr_yield, 200
    t_call_keep thr_wait_frame, 220
    li a0, 1
    t_call_keep thr_wait_frames, 240
    li a0, 1000
    t_call_keep thr_sleep, 260
    li a0, X_KEY2
    t_call_keep thr_signal, 280
    thr_start_l x_signaller, zero
    li a0, X_KEY2
    t_call_keep thr_wait, 300       ; x_signaller wakes thread 0
    la a0, x_m4
    t_call_keep thr_lock, 320
    la a0, x_m4
    t_call_keep thr_unlock, 340

    ; ----- t_no_yield (ids 360-364)
    t_spin_start
    li a0, X_KEY2
    t_no_yield thr_signal, 360
    li s3, X_INPUTS
    lw s1, INPUT_FRAME(s3)
    li a0, 0
    t_no_yield thr_wait_frames, 361
    lw t0, INPUT_FRAME(s3)
    sub t0, t0, s1
    t_eqi t0, 0, 362
    la a0, x_m4
    call thr_lock
    la a0, x_m4
    t_no_yield thr_unlock, 363
    li a0, 0
    t_no_yield thr_sleep, 364

    ; checks run: 3 + 2 + 1 + 2 + 3 + 3 + 3 + 3 + 5 + 8 * 14 + 5 = 142
    la t0, t_result
    lw t1, T_RUN(t0)
    t_eqi t1, 142, 400
    t_end

.include "thread.s"
