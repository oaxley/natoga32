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
; @brief    NATOGA32 SDK threads: thr_* and the mutex (16 3.14)
;
; Threads are cooperative (03): a thread keeps the CPU until yield.t,
; sleep.t or end.t. The macros thr_start, thr_start_l and thr_enter are in
; n32sdk.inc.
;
; Mutex: one word, 0 = free, else the owner's tid + 1. Zero .bss is a free
; mutex. A thread that waits for it sleeps with the mutex address as key (a
; RAM address has bit 31 = 0: a software key); thr_unlock wakes every
; waiter and each tests the word again. Test and store are never split: no
; other thread runs between them.
;
; Every routine follows the SDK calling convention (16 3.2) and uses no
; stack. thr_yield, thr_wait_frame, thr_wait_frames, thr_sleep, thr_wait and
; thr_lock give the CPU away; thr_signal and thr_unlock do not.

.ifndef SDK_THREAD
.define SDK_THREAD

.include "n32sdk.inc"
.include "debug.s"

.rodata
.align 3
thr__msg_held:
    .string "thr_lock: already held"
thr__msg_owner:
    .string "thr_unlock: not the owner"

.text
.align 2

;----- thr_yield(): yield.t; the other Ready threads run first. Changes
; nothing.
.global thr_yield
thr_yield:
    yield.t
    ret

;----- thr_wait_frame(): sleeps until the next vblank. Changes t0.
.global thr_wait_frame
thr_wait_frame:
    li t0, HW_VBLANK
    sleep.t t0, zero
    ret

;----- thr_wait_frames(a0 = n): sleeps until the n-th next vblank, unsigned.
; n = 0 returns at once, without giving the CPU away. Changes t0, a0.
.global thr_wait_frames
thr_wait_frames:
    beqz a0, thr__frames_ret
    li t0, HW_VBLANK
thr__frames_loop:
    sleep.t t0, zero
    addi a0, a0, -1
    bnez a0, thr__frames_loop
thr__frames_ret:
    ret

;----- thr_sleep(a0 = cycles): sleeps for a0 cycles, unsigned, counted from
; the sleep.t. 0 does nothing (as sleep.t). Changes nothing.
.global thr_sleep
thr_sleep:
    sleep.t zero, a0
    ret

;----- thr_signal(a0 = key): wake.t key: every thread sleeping on key
; becomes Ready. Does not give the CPU away. Changes nothing.
.global thr_signal
thr_signal:
    wake.t a0
    ret

;----- thr_wait(a0 = key): sleeps until a thr_signal (wake.t) with the same
; key. The key is used as given: a software key has bit 31 = 0 (a RAM address
; works). Key 0 does nothing (as sleep.t). Changes nothing.
.global thr_wait
thr_wait:
    sleep.t a0, zero
    ret

;----- thr_lock(a0 = m): takes the mutex at m (a 4-aligned word). While it
; is held by another thread, sleeps with key m and tests again. Then
; word = tid + 1. Already held by this thread: dbg_fail("thr_lock: already
; held"), no recursive lock. Changes t0, t1, a0, ra (ra only on failure).
.global thr_lock
thr_lock:
    id.t t0
    addi t0, t0, 1                  ; t0 = our word
    lw t1, 0(a0)
    beq t1, t0, thr__lock_held
thr__lock_test:
    beqz t1, thr__lock_take
    sleep.t a0, zero
    lw t1, 0(a0)
    j thr__lock_test
thr__lock_take:
    sw t0, 0(a0)
    ret
thr__lock_held:
    la a0, thr__msg_held
    call dbg_fail                   ; never returns

;----- thr_unlock(a0 = m): frees the mutex at m and wakes every thread that
; waits for it (wake.t m). Not held by this thread (free or held by another):
; dbg_fail("thr_unlock: not the owner"). Does not give the CPU away.
; Changes t0, t1, a0, ra (a0, ra only on failure).
.global thr_unlock
thr_unlock:
    id.t t0
    addi t0, t0, 1
    lw t1, 0(a0)
    bne t1, t0, thr__unlock_bad
    sw zero, 0(a0)
    wake.t a0
    ret
thr__unlock_bad:
    la a0, thr__msg_owner
    call dbg_fail                   ; never returns

.endif
