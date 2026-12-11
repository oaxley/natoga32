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
; @brief    Boot test game: load_mpuc (14 3.11)
;
; The test builds the cartridge around this game program, with its MPUC
; assets, and writes the selector and the asset ids (first .data words)
; before the game is entered.
;   0       asset CART_ASSET_IN_USE + 0 and window 1 selected, load_mpuc(id),
;           its a0 into result, then CART_ASSET and CART_WINDOW_POS read back
;   1       every register set, load_mpuc(id), then x1-x31 stored below the sp
;   2       the MPU started at 0, then load_mpuc(id), as 0
;   3       waits for go != 0, then thread 1 calls load_mpuc(id2) (result2)
;           while thread 0 calls load_mpuc(id) (result)
;   4       waits for go != 0 (set by the test), then as 0
; The ecall of selector 0 is at CALL_PC, so the test knows its address.
; An unknown selector sleeps on the vblank forever.

.include "n32hw.inc"
.include "n32sys.inc"

.equ CART_REGS,     IO_BASE + IO_SLOT_CARTRIDGE * IO_SLOT_SIZE
.equ MPU_REGS,      IO_BASE + IO_SLOT_MPU * IO_SLOT_SIZE
.equ CALL_PC,       MMAP_CODE + 0x1000      ; the ecall of selector 0
.equ REGS_SP,       MMAP_STACK_BASE + MMAP_STACK_SLOT_SIZE - 0x100     ; sp of selector 1

.data
selector:
    .word 0xFFFFFFFF
id:
    .word 0
id2:
    .word 0
result:
    .word 0x12345678
result2:
    .word 0x12345678
asset_after:
    .word 0x12345678
window_after:
    .word 0x12345678
go:
    .word 0

.text
.global main
main:
    la t0, selector
    lw t1, 0(t0)
    beqz t1, select_call
    li t2, 1
    beq t1, t2, regs_call
    li t2, 2
    beq t1, t2, mpu_call
    li t2, 3
    beq t1, t2, wait_go
    li t2, 4
    beq t1, t2, wait_go
    j idle

    ; 3, 4: the test changes the console first, then sets go
wait_go:
    li a0, HW_VBLANK
    sleep.t a0, zero
    la t0, go
    lw t1, 0(t0)
    beqz t1, wait_go
    la t0, selector
    lw t1, 0(t0)
    li t2, 3
    beq t1, t2, threads

    ; 0: a window of the game, kept across the call
select_call:
    li t0, CART_REGS
    li t1, CART_ASSET_IN_USE
    sw t1, CART_ASSET(t0)
    li t1, 1
    sw t1, CART_WINDOW_POS(t0)
    la t0, id
    lw a0, 0(t0)
    li a7, SYS_NR_LOAD_MPUC
    j call_0

    ; 2: the MPU runs during the call
mpu_call:
    li t0, MPU_REGS
    sw zero, MPU_PC(t0)
    li t1, MPU_CTRL_START
    sw t1, MPU_CTRL(t0)
    la t0, id
    lw a0, 0(t0)
    li a7, SYS_NR_LOAD_MPUC
    ecall
    la t0, result
    sw a0, 0(t0)
    j idle

    ; 1: x1-x31 set to known values (sp stays a valid stack), load_mpuc, then
    ; every register stored at sp - 128 + 4 * n
regs_call:
    la t0, id
    lw x10, 0(t0)
    li sp, REGS_SP
    li x1, 0x11111101
    li x3, 0x11111103
    li x4, 0x11111104
    li x5, 0x11111105
    li x6, 0x11111106
    li x7, 0x11111107
    li x8, 0x11111108
    li x9, 0x11111109
    li x11, 0x11111111
    li x12, 0x11111112
    li x13, 0x11111113
    li x14, 0x11111114
    li x15, 0x11111115
    li x16, 0x11111116
    li x17, SYS_NR_LOAD_MPUC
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

    ; 3: thread 1 is created first, but runs only when thread 0 sleeps in its
    ; own call: it finds the loader lock taken
threads:
    la t0, thread1
    new.t t1, t0
    la t0, id
    lw a0, 0(t0)
    li a7, SYS_NR_LOAD_MPUC
    ecall
    la t0, result
    sw a0, 0(t0)
    j idle

thread1:
    la t0, id2
    lw a0, 0(t0)
    li a7, SYS_NR_LOAD_MPUC
    ecall
    la t0, result2
    sw a0, 0(t0)

idle:
    li a0, HW_VBLANK
idle_loop:
    sleep.t a0, zero
    j idle_loop

; selector 0: the call, then the window read back
.org CALL_PC
call_0:
    ecall
    la t0, result
    sw a0, 0(t0)
    li t0, CART_REGS
    lw t1, CART_ASSET(t0)
    la t2, asset_after
    sw t1, 0(t2)
    lw t1, CART_WINDOW_POS(t0)
    la t2, window_after
    sw t1, 0(t2)
    j idle
