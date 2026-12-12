; -*- coding: utf-8 -*-
;
; This source file is subject to the MIT License
; that is bundled with this package in the file LICENSE.txt.
;
; @brief    Boot test game: load_module (14 3.10)
;
; The test writes the selector (first .data word) before the game is entered.
;   0       select asset 0 with window 1, load_module(id), store the result,
;           read back CART_ASSET / CART_WINDOW_POS
;   1       every register set, load_module(id), then x1-x31 stored below sp
;   2       start a 4 KiB channel 0 copy (asset id2 -> .bss), store its status
;           in busy_ok, then load_module(id);
;           the ROM waits for the transfer, then loads and returns 0
;   3       load_module(id), then call jump table entry 0 at OVERLAY_TEXT
;           (li + jalr); the module writes the marker word and returns
;   4       load_module(id2), then load_module(id); the test reads the
;           overlay back
;   5       wait until the test writes go, then as selector 0
;   6       load_module(id2), wait until the test writes go, then load_module(id)
; Every selector but 1 stores the load_module result in `result`.
; An unknown selector sleeps on the vblank forever.

.include "n32hw.inc"
.include "n32sys.inc"

.equ OVERLAY_TEXT,   MMAP_CODE + 0x0010_0000   ; overlay start of .text
.equ OVERLAY_DATA,   MMAP_DATA + 0x0010_0000   ; overlay start of .data
.equ REGS_SP,        MMAP_STACK_BASE + MMAP_STACK_SLOT_SIZE - 0x100   ; sp of selector 1
.equ CART_REGS,      IO_BASE + IO_SLOT_CARTRIDGE * IO_SLOT_SIZE
.equ DMA_CH0,        IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE + DMA_CH_BASE + DMA_CH_CART * DMA_CH_SIZE
.equ CH0_BUSY,       IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE + DMA_CH_BASE + DMA_CH_CART * DMA_CH_SIZE + DMA_STATUS

; .data word keeps the asset id for selector 0
.data
selector:
    .word 0xFFFFFFFF
module_id:
    .word 0
module_id2:
    .word 0
result:
    .word 0x12345678
asset_after:
    .word 0x12345678
window_after:
    .word 0x12345678
go:
    .word 0
marker:
    .word 0x12345678

; .bss at MMAP_BSS: bss_fill at +0x00 (filled 0xAA, then .bss zeroed),
; busy_data at +0x10 (4 KiB channel 0 destination), busy_ok after it
.bss
bss_fill:
    .space 16
busy_data:
    .space 4096
busy_ok:
    .space 4

.text
.global main
main:
    la t0, selector
    lw t1, 0(t0)
    beqz t1, select_call
    li t2, 1
    beq t1, t2, regs_call
    li t2, 2
    beq t1, t2, busy_call
    li t2, 3
    beq t1, t2, jump_call
    li t2, 4
    beq t1, t2, replace_call
    li t2, 5
    beq t1, t2, wait_go
    li t2, 6
    beq t1, t2, replace_wait

    ; unknown selector: sleep on the vblank forever
    li a0, HW_VBLANK
    j idle_loop

; 6: load_module(id2), wait for go, load_module(id)
replace_wait:
    la t0, module_id2
    lw a0, 0(t0)
    li a7, SYS_NR_LOAD_MODULE
    ecall
    la t0, result
    sw a0, 0(t0)
replace_wait_go:
    li a0, HW_VBLANK
    sleep.t a0, zero
    la t0, go
    lw t1, 0(t0)
    beqz t1, replace_wait_go
    la t0, module_id
    lw a0, 0(t0)
    li a7, SYS_NR_LOAD_MODULE
    ecall
    la t0, result
    sw a0, 0(t0)
    j idle_loop

; 5: sleep on the vblank until the test writes go, then as selector 0
wait_go:
    li a0, HW_VBLANK
    sleep.t a0, zero
    la t0, go
    lw t1, 0(t0)
    beqz t1, wait_go

; 0: basic load, window kept
select_call:
    li t0, CART_REGS
    li t1, CART_ASSET_IN_USE      ; asset 0 in the window
    sw t1, CART_ASSET(t0)
    li t1, 1                      ; window 1 selected
    sw t1, CART_WINDOW_POS(t0)
    la t0, module_id
    lw a0, 0(t0)
    li a7, SYS_NR_LOAD_MODULE
    ecall
    la t0, result
    sw a0, 0(t0)
    la t0, CART_REGS
    lw t1, CART_ASSET(t0)
    la t2, asset_after
    sw t1, 0(t2)
    lw t1, CART_WINDOW_POS(t0)
    la t2, window_after
    sw t1, 0(t2)
    j idle_loop

; 1: every register set, then load_module preserves them
regs_call:
    la t0, module_id
    lw x10, 0(t0)
    li sp, REGS_SP
    li x1,  0x11111101
    li x3,  0x11111103
    li x4,  0x11111104
    li x5,  0x11111105
    li x6,  0x11111106
    li x7,  0x11111107
    li x8,  0x11111108
    li x9,  0x11111109
    li x11, 0x11111111
    li x12, 0x11111112
    li x13, 0x11111113
    li x14, 0x11111114
    li x15, 0x11111115
    li x16, 0x11111116
    li x17, SYS_NR_LOAD_MODULE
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
    ; store registers below sp: xN at sp - 128 + 4*N
    sw x1,  -124(sp)
    sw x2,  -120(sp)
    sw x3,  -116(sp)
    sw x4,  -112(sp)
    sw x5,  -108(sp)
    sw x6,  -104(sp)
    sw x7,  -100(sp)
    sw x8,  -96(sp)
    sw x9,  -92(sp)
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
    j idle_loop

; 2: channel 0 busy when called
busy_call:
    ; start channel 0: 4 KiB of asset id2 -> busy_data
    la t1, module_id2
    lw t1, 0(t1)
    li t0, DMA_CH0
    sw t1, DMA_SRC(t0)            ; SRC = asset id2
    sw zero, DMA_SRC_OFFSET(t0)   ; SRC_OFFSET = 0
    la t1, busy_data
    sw t1, DMA_DST(t0)
    li t2, 4096
    sw t2, DMA_LEN(t0)
    li t2, DMA_CTL_START
    sw t2, DMA_CTL(t0)
    ; the status right after the start: busy expected
    lw t1, DMA_STATUS(t0)
    la t2, busy_ok
    sw t1, 0(t2)
    ; the ROM finds channel 0 busy and waits
    la t0, module_id
    lw a0, 0(t0)
    li a7, SYS_NR_LOAD_MODULE
    ecall
    la t0, result
    sw a0, 0(t0)
    j idle_loop

; 3: call through the jump table entry 0
jump_call:
    la t0, module_id
    lw a0, 0(t0)
    li a7, SYS_NR_LOAD_MODULE
    ecall
    la t0, result
    sw a0, 0(t0)
    li t0, OVERLAY_TEXT
    jalr ra, 0(t0)                ; module entry writes marker, returns
    j idle_loop

; 4: replace module A by module B at the same overlay .data address
replace_call:
    la t0, module_id2
    lw a0, 0(t0)
    li a7, SYS_NR_LOAD_MODULE
    ecall
    la t0, module_id
    lw a0, 0(t0)
    li a7, SYS_NR_LOAD_MODULE
    ecall
    la t0, result
    sw a0, 0(t0)
    j idle_loop

idle_loop:
    li a0, HW_VBLANK
    sleep.t a0, zero
    j idle_loop

; end of the image
