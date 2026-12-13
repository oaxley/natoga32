; -*- coding: utf-8 -*-
;
; This source file is subject to the MIT License
; that is bundled with this package in the file LICENSE.txt.
;
; @brief    Boot test game: code modules end to end (14 3.10)
;
; The main program loads module A (asset 1) and calls its jump table entry 0,
; then loads module B (asset 2) over it and calls its entry 0. Both modules
; call back `bump`, which adds a0 to `counter`. Expected: result = 11, done = 1.
; The asset ids follow the manifest order (modgame.json: MOD_A, then MOD_B):
; the main program is assembled before n32pack writes its asset ids.
; The global labels are exported to modgame.inc (n32asm --export) for the modules.

.include "n32hw.inc"
.include "n32sys.inc"

.equ OVERLAY_TEXT,   MMAP_CODE + 0x0010_0000   ; overlay start of .text (modgame.json)
.equ MOD_A,          1
.equ MOD_B,          2

.data
.global counter
counter:
    .word 0
.global result
result:
    .word 0
done:
    .word 0

.text
.global main
main:
    li a0, MOD_A
    li a7, SYS_NR_LOAD_MODULE
    ecall
    bnez a0, fail
    li t0, OVERLAY_TEXT                 ; entry 0 (jal cannot reach the overlay)
    jalr ra, 0(t0)

    li a0, MOD_B
    li a7, SYS_NR_LOAD_MODULE
    ecall
    bnez a0, fail
    li t0, OVERLAY_TEXT
    jalr ra, 0(t0)

    ; result = counter, unless a module reported an error there
    la t0, result
    lw t1, 0(t0)
    bnez t1, finish
    la t1, counter
    lw t1, 0(t1)
    sw t1, 0(t0)
    j finish

fail:
    li t1, 0xBAD1
    la t0, result
    sw t1, 0(t0)
finish:
    li t1, 1
    la t0, done
    sw t1, 0(t0)
idle:
    li a0, HW_VBLANK
    sleep.t a0, zero
    j idle

; bump(a0): counter += a0
.global bump
bump:
    la t0, counter
    lw t1, 0(t0)
    add t1, t1, a0
    sw t1, 0(t0)
    ret
