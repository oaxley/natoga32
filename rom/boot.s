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
; @brief    NATOGA32 boot ROM: logo fade-in and "insert a cartridge" message
;
; This file holds the header and the entry point; it includes the screen
; routines (screen.s) and the trap handler (trap.s). Every routine is a leaf
; that only uses a0-a7 and t0-t6, so main keeps its state in s0-s11.

;----- Constants

.include "n32hw.inc"                    ; hardware constants, generated from sdk/n32hw.json (05 3.9)
.include "n32sys.inc"                   ; ROM software interface (16 3.4)
.include "rom.inc"                      ; ROM-only names (14 3.15)

.rom

;----- Header (14 3.14)

.org 0x000
    .ascii "N32R"
    .half ROM_VERSION_MAJOR, ROM_VERSION_MINOR
    .word 0x100                         ; entry point
    .word trap_handler
    .word syscall_table
    .word logo
    .word font
    .word 0                             ; jingle (14 step 9)
.org ROM_HDR_NAME
.include "rom_name.inc"                 ; casual name, from ROM_NAME in rom/CMakeLists.txt
.org ROM_HDR_RESERVED                   ; reserved, 0 up to the entry point

;----- Entry point

.org 0x100
_start:
    la t0, trap_handler
    csrw CSR_MTVEC, t0
    csrw CSR_MSCRATCH, zero             ; thread 0 runs in M (14 3.7)
    li sp, ROM_STACK_TOP                ; KSTACK_TOP(0) (14 3.1)

    ; navy background
    li a0, COLOR_BACKGROUND
    li a1, 0
    li a2, 384
    call fill_rows

    ; "ROM <major>.<minor> <name>" at the bottom left (14 3.14)
    call build_version_text
    li a0, VERSION_TEXT
    li a1, VERSION_X
    li a2, VERSION_Y
    li a3, COLOR_MESSAGE
    call draw_text_small

    ; logo fade-in, FADE_FRAMES frames per step
    li s0, 1
    li s1, FADE_STEPS
fade_loop:
    mv a0, s0
    call build_fade_table
    call draw_logo
    li s2, FADE_FRAMES
fade_wait:
    call wait_vblank
    addi s2, s2, -1
    bnez s2, fade_wait
    addi s0, s0, 1
    ble s0, s1, fade_loop

    ; blinking message: 30 frames on, 30 frames off
blink_loop:
    la a0, msg_cartridge
    li a1, 48
    li a2, 310
    li a3, COLOR_MESSAGE
    call draw_text
    li s2, BLINK_FRAMES
blink_on:
    call wait_vblank
    addi s2, s2, -1
    bnez s2, blink_on

    la a0, msg_cartridge
    li a1, 48
    li a2, 310
    li a3, COLOR_BACKGROUND
    call draw_text
    li s2, BLINK_FRAMES
blink_off:
    call wait_vblank
    addi s2, s2, -1
    bnez s2, blink_off
    j blink_loop

;----- Routines

.include "screen.s"
.include "trap.s"

;----- Data

msg_cartridge:
    .string "INSERT A CARTRIDGE AND PRESS RESET"

.align 4
logo:
    .incbin "logo.raw"

.align 4
font:
    .incbin "font.raw"
