; -*- coding: utf-8 -*-
;
; This source file is subject to the MIT License
; that is bundled with this package in the file LICENSE.txt.
;
; @brief    Boot test game: code module B (14 3.10)
;
; Entry 0 checks that its 16-byte .bss is zero (module A dirtied the same
; bytes), then bump(the .rodata value 10).

.include "modgame.inc"

.text
    j b_entry                           ; jump table entry 0

b_entry:
    addi sp, sp, -16
    sw ra, 12(sp)
    la t0, buffer
    li t2, 4
b_check:
    lw t1, 0(t0)
    bnez t1, b_bad
    addi t0, t0, 4
    addi t2, t2, -1
    bnez t2, b_check
    la t0, ten
    lw a0, 0(t0)
    li t0, bump                         ; call into the resident program
    jalr ra, 0(t0)
    j b_done
b_bad:
    li t1, 0xBAD0
    li t0, result
    sw t1, 0(t0)
b_done:
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

.rodata
ten:
    .word 10

.bss
buffer:
    .space 16
