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
; @brief    NATOGA32 SDK random numbers: rand_* (16 3.17)
;
; Generator xoshiro128** (Blackman and Vigna), seeded by splitmix32. A state
; is 16 bytes, 4-aligned: the words s0, s1, s2, s3. The rand_* routines use
; the default state rand__state; the rand_*_s routines take a state, for a
; game that wants several streams. An all-zero state (zero .bss, never
; seeded) is seeded with 1 on the first rand_next* / rand_range*.
;
; Every routine follows the SDK calling convention (16 3.2): it changes only
; a0-a7, t0-t6 and ra, uses no stack, and runs to its end without giving the
; CPU away.

.ifndef SDK_RAND
.define SDK_RAND

.include "n32sdk.inc"

.bss
.align 3
rand__state:                        ; the default state s0..s3
    .space 16

.text
.align 2

;----- rand_seed_s(a0 = state, a1 = seed): fills the state by splitmix32:
; z = seed; 4 times: z += 0x9E3779B9; w = (z ^ (z >> 16)) x 0x85EBCA6B;
; w = (w ^ (w >> 13)) x 0xC2B2AE35; w ^= w >> 16; next word = w. If the 4
; words are 0, s0 = 1. a0 is kept. Changes t0-t5, a1.
.global rand_seed_s
rand_seed_s:
    li t2, 0x9E3779B9
    li t3, 0x85EBCA6B
    li t4, 0xC2B2AE35
    mv t5, a0                       ; t5 = next word
rand__seed_word:
    add a1, a1, t2                  ; a1 = z
    srli t0, a1, 16
    xor t0, t0, a1
    mul t0, t0, t3
    srli t1, t0, 13
    xor t0, t0, t1
    mul t0, t0, t4
    srli t1, t0, 16
    xor t0, t0, t1
    sw t0, 0(t5)
    addi t5, t5, 4
    addi t1, a0, 16
    bne t5, t1, rand__seed_word
    lw t0, 0(a0)
    lw t1, 4(a0)
    lw t2, 8(a0)
    lw t3, 12(a0)
    or t0, t0, t1
    or t0, t0, t2
    or t0, t0, t3
    bnez t0, rand__seed_ret
    li t0, 1
    sw t0, 0(a0)
rand__seed_ret:
    ret

;----- rand_seed(a0 = seed): rand_seed_s on the default state.
; Changes t0-t5, a0, a1.
.global rand_seed
rand_seed:
    mv a1, a0
    la a0, rand__state
    j rand_seed_s

;----- rand_next_s(a0 = state) -> a0 = 32 random bits. One xoshiro128**
; step: result = rotl(s1 x 5, 7) x 9; t = s1 << 9; s2 ^= s0; s3 ^= s1;
; s1 ^= s2; s0 ^= s3; s2 ^= t; s3 = rotl(s3, 11). An all-zero state is
; first seeded with 1. Changes t0-t6, a0, a1.
.global rand_next_s
rand_next_s:
    lw t0, 0(a0)
    lw t1, 4(a0)
    lw t2, 8(a0)
    lw t3, 12(a0)
    or t4, t0, t1
    or t4, t4, t2
    or t4, t4, t3
    beqz t4, rand__next_zero
    slli t4, t1, 2                  ; t4 = s1 x 5
    add t4, t4, t1
    rori t4, t4, 32 - 7
    slli t5, t4, 3                  ; t4 = t4 x 9
    add t4, t5, t4
    slli t5, t1, 9
    xor t2, t2, t0
    xor t3, t3, t1
    xor t1, t1, t2
    xor t0, t0, t3
    xor t2, t2, t5
    rori t3, t3, 32 - 11
    sw t0, 0(a0)
    sw t1, 4(a0)
    sw t2, 8(a0)
    sw t3, 12(a0)
    mv a0, t4
    ret
rand__next_zero:                    ; never seeded: seed 1, then step
    mv t6, ra
    li a1, 1
    call rand_seed_s                ; keeps a0 and t6
    mv ra, t6
    j rand_next_s

;----- rand_next() -> a0 = 32 random bits from the default state.
; Changes t0-t6, a0, a1.
.global rand_next
rand_next:
    la a0, rand__state
    j rand_next_s

;----- rand_range_s(a0 = state, a1 = n) -> a0 = uniform in [0, n), n
; unsigned. n = 0 gives 0 and does no step. Lemire's method: x = next,
; m = x x n on 64 bits (low word l); if l < n, t = (0 - n) remu n and the
; draws with l < t are rejected. Result = high word of m.
; Changes t0-t6, a0, a1, a3-a5, ra.
.global rand_range_s
rand_range_s:
    beqz a1, rand__range_zero
    mv a3, ra
    mv a4, a0                       ; a4 = state
    mv a5, a1                       ; a5 = n
rand__range_draw:
    mv a0, a4
    call rand_next_s
    mul t0, a0, a5                  ; t0 = l
    bgeu t0, a5, rand__range_ok     ; l >= n >= t: no bias
    neg t1, a5
    remu t1, t1, a5                 ; t1 = 2^32 mod n
    bltu t0, t1, rand__range_draw
rand__range_ok:
    mulhu a0, a0, a5
    mv ra, a3
    ret
rand__range_zero:
    li a0, 0
    ret

;----- rand_range(a0 = n) -> a0 = uniform in [0, n) from the default state;
; n = 0 gives 0 and does no step. Changes t0-t6, a0, a1, a3-a5, ra.
.global rand_range
rand_range:
    mv a1, a0
    la a0, rand__state
    j rand_range_s

.endif
