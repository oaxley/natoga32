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
; @brief    Demo: the SDK text terminal (text.s, fmt.s, asset.s, thread.s)
;
; Mode 1 (320 x 192), 8 x 8 glyphs: 40 x 24 cells.
;   row 0   title
;   row 1   attributes: normal, inverse, blink, palettes 1 and 2
;   row 2   frame counter, decimal and hex, redrawn every frame
;   row 4-  a log line every 30 frames; at the bottom the whole screen scrolls
;
; The SDK font and its palette are cartridge assets (FNTS, FPAL in text.json),
; loaded by DMA with asset.s.
;
; Build (text.json, font8x8.bin and font.pal in the current directory):
;   n32pack -inc assets.inc text.json
;   n32asm main.s -I . -I sdk/include -I sdk/lib -f rscv -o text.rscv --sym text.sym
;   n32pack -o text.n32 text.json

.include "n32sdk.inc"
.include "assets.inc"

.equ VREGS,         IO_BASE + IO_SLOT_VIDEO * IO_SLOT_SIZE
.equ PAL_SIZE,      32                      ; 16 colours, RGB565
.equ LOG_TOP,       4                       ; first log row
.equ LOG_EVERY,     30                      ; frames between log lines
.equ LAST_ROW,      23

.equ ATTR_PAL1,     1 << TEXT_CELL_PAL_SHIFT
.equ ATTR_PAL2,     2 << TEXT_CELL_PAL_SHIFT

.rodata
.align 3
s_title:    .asciz "NATOGA32 SDK - text demo"
s_normal:   .asciz "normal "
s_inverse:  .asciz "inverse"
s_blink:    .asciz "blink"
s_pal1:     .asciz "yellow"
s_pal2:     .asciz "cyan"
s_space:    .asciz " "
s_frame:    .asciz "frame "
s_hex:      .asciz "  0x"
s_log:      .asciz "log line "
s_at:       .asciz " at frame "
s_empty:    .asciz ""

.text
.global main
main:
    ; font 0 and font palette 0 from the cartridge (each load waits for the
    ; end of its copy), palettes 1 and 2: index 1 yellow and cyan (RGB565)
    li a0, ASSET_FONT
    li a1, 0
    call asset_load_font
    li a0, ASSET_FONT_PAL
    li a1, VRAM_FONT_PAL
    call asset_load_payload
    li t0, VRAM_FONT_PAL + PAL_SIZE
    li t1, 0xFFE0
    sh t1, 2(t0)                            ; palette 1, index 1
    li t1, 0x07FF
    sh t1, 34(t0)                           ; palette 2, index 1

    ; mode 1, text layer on: font 0, 8 x 8, 4bpp
    li t0, VREGS
    li t1, 1
    sw t1, VIDEO_MODE(t0)
    li t1, TEXT_CTRL_EN
    sw t1, TEXT_CTRL(t0)
    call txt_init

    ; row 0: title
    la a0, s_title
    call txt_log

    ; row 1: attributes
    la a0, s_normal
    call txt_puts
    li a0, TEXT_CELL_INVERSE
    call txt_attr
    la a0, s_inverse
    call txt_puts
    li a0, 0
    call txt_attr
    la a0, s_space
    call txt_puts
    li a0, TEXT_CELL_BLINK
    call txt_attr
    la a0, s_blink
    call txt_puts
    li a0, 0
    call txt_attr
    la a0, s_space
    call txt_puts
    li a0, ATTR_PAL1
    call txt_attr
    la a0, s_pal1
    call txt_puts
    li a0, 0
    call txt_attr
    la a0, s_space
    call txt_puts
    li a0, ATTR_PAL2
    call txt_attr
    la a0, s_pal2
    call txt_puts
    li a0, 0
    call txt_attr

    li s0, 0                                ; frame number
    li s1, LOG_TOP                          ; screen row of the next log line
    li s2, 0                                ; log lines written
    li s3, LOG_EVERY                        ; frames to the next log line

frame:
    ; row 2: the counter (the cursor is not kept: each write starts with txt_goto)
    li a0, 0
    li a1, 2
    call txt_goto
    la a0, s_frame
    call txt_puts
    mv a0, s0
    call txt_print_udec
    la a0, s_hex
    call txt_puts
    mv a0, s0
    li a1, 8
    call txt_print_hex

    addi s3, s3, -1
    bnez s3, wait
    li s3, LOG_EVERY
    mv a0, zero
    mv a1, s1
    call txt_goto
    la a0, s_log
    call txt_puts
    mv a0, s2
    call txt_print_udec
    la a0, s_at
    call txt_puts
    mv a0, s0
    call txt_print_udec
    la a0, s_empty
    call txt_log                            ; new line: scrolls on the last row
    addi s2, s2, 1
    li t0, LAST_ROW
    bge s1, t0, wait
    addi s1, s1, 1

wait:
    call thr_wait_frame
    addi s0, s0, 1
    j frame

.include "text.s"
.include "asset.s"
.include "thread.s"
