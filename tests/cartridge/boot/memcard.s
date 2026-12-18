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
; @brief    Boot test game: memory card syscalls through two mailboxes (13 3.15)
;
; No scenario logic: the test writes a call into a mailbox and sets its go
; word; a worker thread (0 and 1) makes the ecall on the next vblank, stores
; the result, counts the call and clears go. nr = 0xFFFFFFFF is not a call:
; the worker stores 0, counts it, clears go and ends its thread (thread 1
; only). Mailbox n is at MAILBOX + n * 0x20, eight words: go, nr (a7), a0, a1,
; a2, a3, result, done count. The buffers of the calls are the 2 MiB of .bss
; (0x0100_0000-0x011F_FFFF).

.include "n32hw.inc"
.include "n32sys.inc"

.data
mailbox0:
    .word 0, 0, 0, 0, 0, 0, 0xFFFFFFFF, 0
mailbox1:
    .word 0, 0, 0, 0, 0, 0, 0xFFFFFFFF, 0

.bss
buffers:
    .space 0x200000

.text
.global main
main:
    la t0, worker1
    new.t t1, t0
    la s0, mailbox0

    ; one worker: s0 = its mailbox
worker:
    li a0, HW_VBLANK
    sleep.t a0, zero
    lw t0, 0(s0)
    beqz t0, worker
    lw a7, 4(s0)
    li t1, -1
    beq a7, t1, worker_end
    lw a0, 8(s0)
    lw a1, 12(s0)
    lw a2, 16(s0)
    lw a3, 20(s0)
    ecall
    sw a0, 24(s0)
    lw t0, 28(s0)
    addi t0, t0, 1
    sw t0, 28(s0)
    sw zero, 0(s0)
    j worker

    ; nr = 0xFFFFFFFF: result 0, counted, go cleared, then the thread ends (thread 1 only)
worker_end:
    sw zero, 24(s0)
    lw t0, 28(s0)
    addi t0, t0, 1
    sw t0, 28(s0)
    sw zero, 0(s0)
    end.t

worker1:
    la s0, mailbox1
    j worker
