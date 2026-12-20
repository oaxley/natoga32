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
; @brief    SDK rand.s: random numbers rand_* (16 3.17, 5.3 row rand)
;
; Check ids:
;   1-4     zero .bss: the first rand_next / rand_range draws use seed 1
;   10-17   seed 0: state s0..s3, first 4 rand_next_s
;   20-27   seed 1: state, first 4 outputs
;   30-37   seed 0xDEADBEEF: state, first 4 outputs
;   40-47   seed 1: rand_range_s(state, 6) x 8
;   50-53   seed 1: rand_range_s(state, 0x80000001) x 4 (rejection)
;   60-62   rand_range(1) = 0 three times
;   63-64   rand_range(0) = 0 and no step
;   65-68   rand_seed / rand_next (default state) give the seed-1 row
;   69      rand_range(10) x 1,000: every result < 10
;   70      rand_range_s on an all-zero state: seeded with 1 first
;   200-313 t_call_keep, 14 ids each, at 200, 220, ... 300 (6 routines)
;   330-335 t_no_yield on the 6 routines
;   400     checks run

.include "sdk_test.inc"
.include "n32sdk.inc"

.bss
.align 3
x_state:
    .space 16
x_zero:
    .space 16

.text
.align 2

;----- x_seed seed: rand_seed_s(x_state, seed)
.macro x_seed seed
    la a0, x_state
    li a1, \seed
    call rand_seed_s
.endm

;----- x_word off, expected, id: word at x_state + off = expected
.macro x_word off, expected, id
    la t0, x_state
    lw t1, \off(t0)
    t_eqi t1, \expected, \id
.endm

;----- x_next expected, id: rand_next_s(x_state) = expected
.macro x_next expected, id
    la a0, x_state
    call rand_next_s
    t_eqi a0, \expected, \id
.endm

;----- x_range n, expected, id: rand_range_s(x_state, n) = expected
.macro x_range n, expected, id
    la a0, x_state
    li a1, \n
    call rand_range_s
    t_eqi a0, \expected, \id
.endm

;----- x_row seed, s0, s1, s2, s3, id: state after seeding (ids id..id+3)
.macro x_row seed, w0, w1, w2, w3, id
    x_seed \seed
    x_word 0, \w0, (\id) + 0
    x_word 4, \w1, (\id) + 1
    x_word 8, \w2, (\id) + 2
    x_word 12, \w3, (\id) + 3
.endm

.global t_main
t_main:
    t_begin

    ; ----- zero .bss (ids 1-4): rand__state never seeded
    call rand_next
    t_eqi a0, 0x9190299E, 1
    li a0, 0x80000001               ; the seed-1 stream goes on (two draws rejected)
    call rand_range
    t_eqi a0, 0x3EB8FD82, 2
    call rand_next
    t_eqi a0, 0x787816C2, 3
    call rand_next
    t_eqi a0, 0xFBBE0C00, 4

    ; ----- reference rows (ids 10-37)
    x_row 0, 0x92CA2F0E, 0x3CD6E3F3, 0x1B147DCC, 0x4C081DBF, 10
    x_next 0xE308DC58, 14
    x_next 0x4392D0E4, 15
    x_next 0x03318F97, 16
    x_next 0xAC593A63, 17
    x_row 1, 0x96A0F96B, 0x12BC8390, 0x971E9964, 0x79ADC7E7, 20
    x_next 0x9190299E, 24
    x_next 0xC1017B27, 25
    x_next 0xE3AF522F, 26
    x_next 0x7D71FB05, 27
    x_row 0xDEADBEEF, 0xD3CE9097, 0x62117CED, 0xF2C80841, 0xA4884171, 30
    x_next 0x897AD89D, 34
    x_next 0x998F30DF, 35
    x_next 0x4A8BBA06, 36
    x_next 0xA0E20CE0, 37

    ; ----- rand_range_s (ids 40-53)
    x_seed 1
    x_range 6, 3, 40
    x_range 6, 4, 41
    x_range 6, 5, 42
    x_range 6, 2, 43
    x_range 6, 2, 44
    x_range 6, 5, 45
    x_range 6, 2, 46
    x_range 6, 3, 47
    x_seed 1
    x_range 0x80000001, 0x48C814CF, 50
    x_range 0x80000001, 0x3EB8FD82, 51
    x_range 0x80000001, 0x7DDF0600, 52
    x_range 0x80000001, 0x2B111AF1, 53

    ; ----- default state (ids 60-69)
    li a0, 1
    call rand_range
    t_eqi a0, 0, 60
    li a0, 1
    call rand_range
    t_eqi a0, 0, 61
    li a0, 1
    call rand_range
    t_eqi a0, 0, 62
    li a0, 1
    call rand_seed
    li a0, 0
    call rand_range
    t_eqi a0, 0, 63
    call rand_next                  ; no step: still the first seed-1 output
    t_eqi a0, 0x9190299E, 64
    li a0, 1
    call rand_seed
    call rand_next
    t_eqi a0, 0x9190299E, 65
    call rand_next
    t_eqi a0, 0xC1017B27, 66
    call rand_next
    t_eqi a0, 0xE3AF522F, 67
    call rand_next
    t_eqi a0, 0x7D71FB05, 68
    li s1, 1000                     ; s1 = draws left, s2 = results >= 10
    li s2, 0
x_ten:
    li a0, 10
    call rand_range
    sltiu t0, a0, 10
    seqz t0, t0
    add s2, s2, t0
    addi s1, s1, -1
    bnez s1, x_ten
    t_eqi s2, 0, 69

    ; ----- rand_range_s on an all-zero state (id 70): seed 1, first output
    ; 0x9190299E, so rand_range_s(state, 0x80000001) = 0x48C814CF
    la a0, x_zero
    li a1, 0x80000001
    call rand_range_s
    t_eqi a0, 0x48C814CF, 70

    ; ----- t_call_keep (ids 200-319)
    li a0, 7
    t_call_keep rand_seed, 200
    t_call_keep rand_next, 220
    li a0, 6
    t_call_keep rand_range, 240
    la a0, x_state
    li a1, 7
    t_call_keep rand_seed_s, 260
    la a0, x_state
    t_call_keep rand_next_s, 280
    la a0, x_state
    li a1, 0x80000001
    t_call_keep rand_range_s, 300

    ; ----- t_no_yield (ids 330-335)
    t_spin_start
    li a0, 7
    t_no_yield rand_seed, 330
    t_no_yield rand_next, 331
    li a0, 6
    t_no_yield rand_range, 332
    la a0, x_state
    li a1, 7
    t_no_yield rand_seed_s, 333
    la a0, x_state
    t_no_yield rand_next_s, 334
    la a0, x_state
    li a1, 0x80000001
    t_no_yield rand_range_s, 335

    ; checks run: 4 + 3 * 8 + 8 + 4 + 10 + 1 + 6 * 14 + 6 = 141
    la t0, t_result
    lw t1, T_RUN(t0)
    t_eqi t1, 141, 400
    t_end

.include "rand.s"
