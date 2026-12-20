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
; @brief    SDK input.s: edges over frames, driven from C++ (16 3.11, 5.3 row input)
;
; The C++ test ("SDK input" in tests/libvc/test_sdk.cpp) sets the pending
; inputs before each frame. The program waits for X_RECORDS vblanks (raw
; sleep.t: thread.s is not included); after each one it calls in_update and
; writes one record of X_REC bytes into x_log, then t_end. The C++ test reads
; x_log and checks the edges.
;
; Record layout (words; the C++ reader uses the same offsets):
;   0-44    snapshot A: the 45 words of in_state after the first in_update
;   45-89   snapshot B: in_state after a second in_update in the same frame
;   90-92   in_held(0), in_pressed(0), in_released(0)          (pad 0)
;   93-95   in_held(4), in_pressed(4), in_released(4)          (mouse)
;   96-98   in_held(6), in_pressed(6), in_released(6)          (gun 1)
;   99-101  in_key_held(4), in_key_pressed(4), in_key_released(4)
;   102-104 in_key_held(127), in_key_pressed(127), in_key_released(127)
;   105-108 in_held(7), in_pressed(7), in_released(7), in_held(0xFFFFFFFF)
;   109-112 in_key_held(128), in_key_pressed(128), in_key_released(128),
;           in_key_held(0xFFFFFFFF)
;   113-114 in_pressed(0), in_key_pressed(4) after the second in_update
;   115     spare (0)
; Words 90-112 are read after the first in_update.
;
; Check ids:
;   1-11    IN_* constants: IN_FRAME 0, IN_HELD 4, IN_PREV 48, IN_PRESSED 92,
;           IN_RELEASED 136, IN_SIZE 180, IN_KEYS 28, IN_DEV_PAD0 0,
;           IN_DEV_PAD3 3, IN_DEV_MOUSE 4, IN_DEV_GUN1 6
;   12      in_state is 8-aligned

.include "sdk_test.inc"
.include "n32sdk.inc"

.equ X_RECORDS, 12              ; records written
.equ X_WORDS,   116             ; words per record
.equ X_REC,     464             ; bytes per record
.equ X_SNAP_B,  180             ; byte offset of snapshot B
.equ X_RES,     360             ; byte offset of the routine results

.bss
.align 3
x_log:
    .space X_RECORDS * X_REC

;----- x_put routine, arg: a0 = arg, call routine, store a0 at s2, s2 += 4.
.macro x_put routine, arg
    li a0, \arg
    call \routine
    sw a0, 0(s2)
    addi s2, s2, 4
.endm

.text
.align 2

.global t_main
t_main:
    t_begin

    ; ----- constants (ids 1-12)
    li t0, IN_FRAME
    t_eqi t0, 0, 1
    li t0, IN_HELD
    t_eqi t0, 4, 2
    li t0, IN_PREV
    t_eqi t0, 48, 3
    li t0, IN_PRESSED
    t_eqi t0, 92, 4
    li t0, IN_RELEASED
    t_eqi t0, 136, 5
    li t0, IN_SIZE
    t_eqi t0, 180, 6
    li t0, IN_KEYS
    t_eqi t0, 28, 7
    li t0, IN_DEV_PAD0
    t_eqi t0, 0, 8
    li t0, IN_DEV_PAD3
    t_eqi t0, 3, 9
    li t0, IN_DEV_MOUSE
    t_eqi t0, 4, 10
    li t0, IN_DEV_GUN1
    t_eqi t0, 6, 11
    la t0, in_state
    andi t0, t0, 7
    t_eqi t0, 0, 12

    ; ----- one record per frame
    la s0, x_log
    li s1, X_RECORDS
x_loop:
    li t0, HW_VBLANK
    sleep.t t0, zero
    call in_update
    mv a0, s0
    call x_snap
    addi s2, s0, X_RES
    x_put in_held, 0
    x_put in_pressed, 0
    x_put in_released, 0
    x_put in_held, 4
    x_put in_pressed, 4
    x_put in_released, 4
    x_put in_held, 6
    x_put in_pressed, 6
    x_put in_released, 6
    x_put in_key_held, 4
    x_put in_key_pressed, 4
    x_put in_key_released, 4
    x_put in_key_held, 127
    x_put in_key_pressed, 127
    x_put in_key_released, 127
    x_put in_held, 7
    x_put in_pressed, 7
    x_put in_released, 7
    x_put in_held, 0xFFFFFFFF
    x_put in_key_held, 128
    x_put in_key_pressed, 128
    x_put in_key_released, 128
    x_put in_key_held, 0xFFFFFFFF
    ; same frame again: no edge twice
    call in_update
    addi a0, s0, X_SNAP_B
    call x_snap
    x_put in_pressed, 0
    x_put in_key_pressed, 4
    addi s0, s0, X_REC
    addi s1, s1, -1
    bnez s1, x_loop

    t_end

;----- x_snap(a0 = dst): copies the IN_SIZE bytes of in_state to dst.
; Changes t0-t2, a0.
x_snap:
    la t0, in_state
    addi t1, t0, IN_SIZE
x_snap_loop:
    lw t2, 0(t0)
    sw t2, 0(a0)
    addi t0, t0, 4
    addi a0, a0, 4
    bltu t0, t1, x_snap_loop
    ret

.include "input.s"
