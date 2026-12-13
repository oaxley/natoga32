; -*- coding: utf-8 -*-
;
; This source file is subject to the MIT License
; that is bundled with this package in the file LICENSE.txt.
;
; @brief    Boot test game: code module A (14 3.10)
;
; Entry 0 checks that its 16-byte .bss is zero, dirties it, then bump(1).

.include "modgame.inc"

.text
    j a_entry                           ; jump table entry 0

a_entry:
    addi sp, sp, -16
    sw ra, 12(sp)
    la t0, buffer
    li t2, 4
a_check:
    lw t1, 0(t0)
    bnez t1, a_bad
    li t1, 0xFFFFFFFF                   ; dirty it for module B's check
    sw t1, 0(t0)
    addi t0, t0, 4
    addi t2, t2, -1
    bnez t2, a_check
    li a0, 1
    li t0, bump                         ; call into the resident program
    jalr ra, 0(t0)
    j a_done
a_bad:
    li t1, 0xBAD0
    li t0, result
    sw t1, 0(t0)
a_done:
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

.bss
buffer:
    .space 16
