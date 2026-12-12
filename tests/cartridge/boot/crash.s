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
; @brief    Boot test game: one fault in U per selector value (14 3.7, 3.8)
;
; The test writes the selector (first .data word) before the game is entered.
; Fault n sits at FAULT_BASE + n * FAULT_STEP + FAULT_AT, so the test knows
; its address. Before the fault, ra = CRASH_RA and sp = CRASH_SP_VALUE.
; An unknown selector sleeps on the vblank forever.
; Fault 9 first starts a long channel 3 copy into framebuffer A and stores
; its status in data_word: the crash screen must wait for it (14 3.8 step 5).

.include "n32hw.inc"

.equ FAULT_BASE,     MMAP_CODE + 0x1000
.equ FAULT_STEP,     0x100
.equ FAULT_AT,       0x80                   ; the faulting instruction, in its slot
.equ FAULT_COUNT,    10
.equ CRASH_RA,       0x13572468
.equ CRASH_SP_VALUE, MMAP_STACK_BASE + MMAP_STACK_SLOT_SIZE - MMAP_THREAD_STACK_SIZE    ; bottom of the stack of thread 0
.equ HEAP_ADDR,      MMAP_HEAP              ; no fetch in U
.equ ROM_RAM_ADDR,   MMAP_ROM_RAM           ; M only
.equ DMA3_REGS,      IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE + DMA_CH_BASE + DMA_CH_MEM * DMA_CH_SIZE
.equ DMA_LONG_LEN,   MMAP_VRAM_SIZE         ; 4 MiB, about 3.5 frames

.data
selector:
    .word 0xFFFFFFFF
data_word:
    .word 0

.bss
bss_word:
    .space 4

.text
.global main
main:
    la t0, selector
    lw a0, 0(t0)
    li t1, FAULT_COUNT
    bgeu a0, t1, idle
    slli t0, a0, 8                          ; a0 * FAULT_STEP
    li t1, FAULT_BASE
    add t0, t0, t1
    li ra, CRASH_RA
    li sp, CRASH_SP_VALUE
    jr t0

idle:
    li a0, HW_VBLANK
idle_loop:
    sleep.t a0, zero
    j idle_loop

; 0: misaligned jump, mtval = the target
.org FAULT_BASE + 0 * FAULT_STEP
    la t1, fault_0 + 6
    j fault_0
.org FAULT_BASE + 0 * FAULT_STEP + FAULT_AT
fault_0:
    jr t1

; 1: fetch fault in the heap, mepc = mtval = HEAP_ADDR
.org FAULT_BASE + 1 * FAULT_STEP
    li t1, HEAP_ADDR
    j fault_1
.org FAULT_BASE + 1 * FAULT_STEP + FAULT_AT
fault_1:
    jr t1

; 2: illegal instruction, mtval = 0
.org FAULT_BASE + 2 * FAULT_STEP
    j fault_2
.org FAULT_BASE + 2 * FAULT_STEP + FAULT_AT
fault_2:
    .word 0

; 3: breakpoint, mtval = its PC
.org FAULT_BASE + 3 * FAULT_STEP
    j fault_3
.org FAULT_BASE + 3 * FAULT_STEP + FAULT_AT
fault_3:
    ebreak

; 4: misaligned load
.org FAULT_BASE + 4 * FAULT_STEP
    la t1, data_word + 2
    j fault_4
.org FAULT_BASE + 4 * FAULT_STEP + FAULT_AT
fault_4:
    lw t2, 0(t1)

; 5: load fault in the ROM RAM (M only)
.org FAULT_BASE + 5 * FAULT_STEP
    li t1, ROM_RAM_ADDR
    j fault_5
.org FAULT_BASE + 5 * FAULT_STEP + FAULT_AT
fault_5:
    lw t2, 0(t1)

; 6: misaligned store
.org FAULT_BASE + 6 * FAULT_STEP
    la t1, bss_word + 2
    j fault_6
.org FAULT_BASE + 6 * FAULT_STEP + FAULT_AT
fault_6:
    sw zero, 0(t1)

; 7: store fault in .text (no store in U)
.org FAULT_BASE + 7 * FAULT_STEP
    la t1, main
    j fault_7
.org FAULT_BASE + 7 * FAULT_STEP + FAULT_AT
fault_7:
    sw zero, 0(t1)

; 8: store just below the stack: its guard (05 3.5)
.org FAULT_BASE + 8 * FAULT_STEP
    j fault_8
.org FAULT_BASE + 8 * FAULT_STEP + FAULT_AT
fault_8:
    sw zero, -4(sp)

; 9: breakpoint while a channel 3 copy (heap -> framebuffer A, 4 MiB) runs
.org FAULT_BASE + 9 * FAULT_STEP
    li t0, DMA3_REGS
    li t1, MMAP_HEAP
    sw t1, DMA_SRC(t0)
    sw zero, DMA_SRC_OFFSET(t0)
    li t1, VRAM_FB_A
    sw t1, DMA_DST(t0)
    li t1, DMA_LONG_LEN
    sw t1, DMA_LEN(t0)
    li t1, DMA_CTL_START
    sw t1, DMA_CTL(t0)
    lw t1, DMA_STATUS(t0)
    la t2, data_word
    sw t1, 0(t2)
    j fault_9
.org FAULT_BASE + 9 * FAULT_STEP + FAULT_AT
fault_9:
    ebreak
