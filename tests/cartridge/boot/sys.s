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
; @brief    Boot test game: syscalls (14 3.7, 3.9, 3.12)
;
; The test writes the selector (first .data word) before the game is entered.
;   0       sys_info into info, its a0 into result
;   1       every register set, sys_info, then x1-x31 stored below the sp
;   2-9     one ecall per slot (bad number or bad pointer): a crash screen
;   10      threads 1-3 created, thread 3 calls sys_info (info3, result3)
;   11      waits for go != 0 (set by the test), then as 0
; The ecall of slot n sits at ECALL_BASE + n * ECALL_STEP + ECALL_AT, so the
; test knows its address. Before it, ra = CRASH_RA and sp = CRASH_SP_VALUE.
; An unknown selector sleeps on the vblank forever.

.include "n32hw.inc"
.include "n32sys.inc"

.equ ECALL_BASE,     MMAP_CODE + 0x1000
.equ ECALL_STEP,     0x100
.equ ECALL_AT,       0x80                   ; the ecall, in its slot
.equ ECALL_COUNT,    8
.equ CRASH_RA,       0x13572468
.equ CRASH_SP_VALUE, MMAP_STACK_BASE + MMAP_STACK_SLOT_SIZE - MMAP_THREAD_STACK_SIZE    ; bottom of the stack of thread 0
.equ BAD_A0,         0x2468ACE0             ; a0 of a bad syscall number
.equ REGS_SP,        MMAP_STACK_BASE + MMAP_STACK_SLOT_SIZE - 0x100     ; sp of selector 1
.equ ROM_RAM_ADDR,   ROMRAM_STATE           ; M only: the ROM state
.equ GUARD_ADDR,     CRASH_SP_VALUE - 4     ; top word of the guard of thread 0

.data
selector:
    .word 0xFFFFFFFF
result:
    .word 0xFFFFFFFF
go:
    .word 0
result3:
    .word 0xFFFFFFFF

.bss
info:
    .space SYS_INFO_SIZE
info3:
    .space SYS_INFO_SIZE

.text
.global main
main:
    la t0, selector
    lw t1, 0(t0)
    beqz t1, info_call
    li t2, 1
    beq t1, t2, regs_call
    li t2, 10
    beq t1, t2, threads
    li t2, 11
    beq t1, t2, wait_go

    ; 2-9: the ecall slots
    addi t1, t1, -2
    li t2, ECALL_COUNT
    bgeu t1, t2, idle
    slli t0, t1, 8                          ; slot * ECALL_STEP
    li t1, ECALL_BASE
    add t0, t0, t1
    li ra, CRASH_RA
    li sp, CRASH_SP_VALUE
    jr t0

    ; 11: the test fills the kernel stack first, then sets go
wait_go:
    li a0, HW_VBLANK
    sleep.t a0, zero
    la t0, go
    lw t1, 0(t0)
    beqz t1, wait_go

    ; 0: sys_info, a0 into result
info_call:
    la a0, info
    li a7, SYS_NR_INFO
    ecall
    la t0, result
    sw a0, 0(t0)
    j idle

    ; 1: x1-x31 set to known values (sp stays a valid stack), sys_info, then
    ; every register stored at sp - 128 + 4 * n
regs_call:
    li sp, REGS_SP
    li x1, 0x11111101
    li x3, 0x11111103
    li x4, 0x11111104
    li x5, 0x11111105
    li x6, 0x11111106
    li x7, 0x11111107
    li x8, 0x11111108
    li x9, 0x11111109
    la x10, info
    li x11, 0x11111111
    li x12, 0x11111112
    li x13, 0x11111113
    li x14, 0x11111114
    li x15, 0x11111115
    li x16, 0x11111116
    li x17, SYS_NR_INFO
    li x18, 0x11111118
    li x19, 0x11111119
    li x20, 0x11111120
    li x21, 0x11111121
    li x22, 0x11111122
    li x23, 0x11111123
    li x24, 0x11111124
    li x25, 0x11111125
    li x26, 0x11111126
    li x27, 0x11111127
    li x28, 0x11111128
    li x29, 0x11111129
    li x30, 0x11111130
    li x31, 0x11111131
    ecall
    sw x1, -124(sp)
    sw x2, -120(sp)
    sw x3, -116(sp)
    sw x4, -112(sp)
    sw x5, -108(sp)
    sw x6, -104(sp)
    sw x7, -100(sp)
    sw x8, -96(sp)
    sw x9, -92(sp)
    sw x10, -88(sp)
    sw x11, -84(sp)
    sw x12, -80(sp)
    sw x13, -76(sp)
    sw x14, -72(sp)
    sw x15, -68(sp)
    sw x16, -64(sp)
    sw x17, -60(sp)
    sw x18, -56(sp)
    sw x19, -52(sp)
    sw x20, -48(sp)
    sw x21, -44(sp)
    sw x22, -40(sp)
    sw x23, -36(sp)
    sw x24, -32(sp)
    sw x25, -28(sp)
    sw x26, -24(sp)
    sw x27, -20(sp)
    sw x28, -16(sp)
    sw x29, -12(sp)
    sw x30, -8(sp)
    sw x31, -4(sp)
    j idle

    ; 10: threads 1 and 2 sleep, thread 3 calls sys_info
threads:
    la t0, idle
    new.t t1, t0
    new.t t1, t0
    la t0, thread3
    new.t t1, t0
    j idle

thread3:
    la a0, info3
    li a7, SYS_NR_INFO
    ecall
    la t0, result3
    sw a0, 0(t0)

idle:
    li a0, HW_VBLANK
idle_loop:
    sleep.t a0, zero
    j idle_loop

; slots 0-4: bad numbers, a0 = BAD_A0
.org ECALL_BASE + 0 * ECALL_STEP
    li a7, SYS_NR_LOAD_MPUC + 1             ; 0x012: past the count of group 0
    li a0, BAD_A0
    j ecall_0
.org ECALL_BASE + 0 * ECALL_STEP + ECALL_AT
ecall_0:
    ecall

.org ECALL_BASE + 1 * ECALL_STEP
    li a7, 0x00F                            ; 0x00F: the last free slot
    li a0, BAD_A0
    j ecall_1
.org ECALL_BASE + 1 * ECALL_STEP + ECALL_AT
ecall_1:
    ecall

.org ECALL_BASE + 2 * ECALL_STEP
    li a7, 0x001                            ; 0x001: a free slot
    li a0, BAD_A0
    j ecall_2
.org ECALL_BASE + 2 * ECALL_STEP + ECALL_AT
ecall_2:
    ecall

.org ECALL_BASE + 3 * ECALL_STEP
    li a7, SYS_NR_MC_CLOSE + 1              ; 0x10A: past the count of group 1
    li a0, BAD_A0
    j ecall_3
.org ECALL_BASE + 3 * ECALL_STEP + ECALL_AT
ecall_3:
    ecall

.org ECALL_BASE + 4 * ECALL_STEP
    li a7, 0x1000                           ; bits 12-31 not 0
    li a0, BAD_A0
    j ecall_4
.org ECALL_BASE + 4 * ECALL_STEP + ECALL_AT
ecall_4:
    ecall

; slots 5-7: sys_info on a pointer U cannot write
.org ECALL_BASE + 5 * ECALL_STEP
    li a7, SYS_NR_INFO
    li a0, ROM_RAM_ADDR
    j ecall_5
.org ECALL_BASE + 5 * ECALL_STEP + ECALL_AT
ecall_5:
    ecall

.org ECALL_BASE + 6 * ECALL_STEP
    li a7, SYS_NR_INFO
    la a0, main                             ; .text: no store in U
    j ecall_6
.org ECALL_BASE + 6 * ECALL_STEP + ECALL_AT
ecall_6:
    ecall

.org ECALL_BASE + 7 * ECALL_STEP
    li a7, SYS_NR_INFO
    li a0, GUARD_ADDR
    j ecall_7
.org ECALL_BASE + 7 * ECALL_STEP + ECALL_AT
ecall_7:
    ecall
