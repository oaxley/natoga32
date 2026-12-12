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
; @brief    Boot test game: the state at the game entry (14 3.6)
;
; The first instructions save x1-x31 as they are at the entry. Then the game
; reads a .data word, an untouched .bss word, CART_ASSET and the status of
; DMA channel 0. The test reads the results from the fixed .bss addresses.

.include "n32hw.inc"

.equ CART_REGS,     IO_BASE + IO_SLOT_CARTRIDGE * IO_SLOT_SIZE
.equ DMA_CH0_REGS,  IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE + DMA_CH_BASE + DMA_CH_CART * DMA_CH_SIZE

.data
data_word:
    .word 0xCAFEF00D

; .bss starts at MMAP_BSS: regs at +0x00, results at +0x80, untouched at +0x90
.bss
regs:
    .space 128                      ; xN at regs + 4 * N (the x0 slot stays 0)
results:
    .space 16                       ; .data word, untouched word, CART_ASSET, DMA channel 0 status
untouched:
    .space 4                        ; nothing writes it

.text
.global main
main:
    ; save x1-x31 below sp before anything changes them: xN at sp - 128 + 4 * N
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

    ; copy the saved words to the regs table
    la t0, regs + 4
    addi t1, sp, -124
    mv t2, sp
copy_loop:
    lw t3, 0(t1)
    sw t3, 0(t0)
    addi t0, t0, 4
    addi t1, t1, 4
    bne t1, t2, copy_loop

    ; the other values seen at the entry
    la t0, results
    la t1, data_word
    lw t2, 0(t1)
    sw t2, 0(t0)
    la t1, untouched
    lw t2, 0(t1)
    sw t2, 4(t0)
    li t1, CART_REGS
    lw t2, CART_ASSET(t1)
    sw t2, 8(t0)
    li t1, DMA_CH0_REGS
    lw t2, DMA_STATUS(t1)
    sw t2, 12(t0)

    ; then sleep on every vblank
    li a0, HW_VBLANK
loop:
    sleep.t a0, zero
    j loop
