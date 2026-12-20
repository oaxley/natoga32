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
; @brief    SDK input.s: a latch inside in_update never mixes two frames (16 3.11, 5.3 row input)
;
; The C++ test ("SDK input race" in tests/libvc/test_sdk.cpp) sets, before
; each frame f, pad 0 buttons = key word 0 = pattern(f) (bits 0-9, changes
; every frame). The program calls in_update in a tight loop, with no sleep,
; until IN_FRAME reaches X_LAST. Before each call it sets IN_FRAME to -1, so
; every call takes the read path (not only the first one after a latch): the
; latches fall anywhere in the loop, many of them between two device reads
; (the C++ test counts them from the PC). After each call: held(pad 0) must
; equal held(key word 0) & 0x3FF.
;
; Check ids:
;   1       no mismatch between pad 0 and key word 0 after any in_update
;   2       more than 1,000 loop turns
;   200-333 t_call_keep, 14 ids each, at 200, 220, ... 320 (7 routines)
;   330-336 t_no_yield on the 7 public routines
;   400     checks run

.include "sdk_test.inc"
.include "n32sdk.inc"

.equ X_LAST,    120             ; IN_FRAME that ends the loop
.equ X_HELD_K0, IN_HELD + IN_KEYS   ; key word 0 in the held block
.equ X_HELD_P0, IN_HELD             ; pad 0 in the held block

.bss
.align 3
x_mismatch:     .space 4        ; mismatches seen
x_loops:        .space 4        ; loop turns

.text
.align 2

.global t_main
t_main:
    t_begin

    ; ----- race (ids 1-2): s0 = mismatches, s1 = turns
    li s0, 0
    li s1, 0
    la s2, in_state
x_loop:
    li t0, -1                       ; never a real frame: in_update reads again
    sw t0, IN_FRAME(s2)
    call in_update
    addi s1, s1, 1
    lw t0, X_HELD_P0(s2)
    lw t1, X_HELD_K0(s2)
    andi t1, t1, 0x3FF
    beq t0, t1, x_same
    addi s0, s0, 1
x_same:
    lw t0, IN_FRAME(s2)
    li t1, X_LAST
    bltu t0, t1, x_loop
    la t0, x_mismatch
    sw s0, 0(t0)
    la t0, x_loops
    sw s1, 0(t0)
    t_eqi s0, 0, 1
    li t0, 1000
    sltu t0, t0, s1                 ; 1 when turns > 1,000
    t_eqi t0, 1, 2

    ; ----- calling convention (ids 200-333)
    t_call_keep in_update, 200
    li a0, 0
    t_call_keep in_held, 220
    li a0, 7
    t_call_keep in_pressed, 240
    li a0, 4
    t_call_keep in_released, 260
    li a0, 127
    t_call_keep in_key_held, 280
    li a0, 128
    t_call_keep in_key_pressed, 300
    li a0, 4
    t_call_keep in_key_released, 320

    ; ----- no routine gives the CPU away (ids 330-336); the spin thread
    ; starts only now, so it did not change the race's timing
    t_spin_start
    t_no_yield in_update, 330
    li a0, 0
    t_no_yield in_held, 331
    li a0, 6
    t_no_yield in_pressed, 332
    li a0, 4
    t_no_yield in_released, 333
    li a0, 127
    t_no_yield in_key_held, 334
    li a0, 4
    t_no_yield in_key_pressed, 335
    li a0, 0
    t_no_yield in_key_released, 336

    ; ----- checks run (id 400): 2 + 7 x 14 + 7 before this one
    la t0, t_result
    lw t0, T_RUN(t0)
    t_eqi t0, 107, 400

    t_end

.include "input.s"
