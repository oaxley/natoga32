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
; @brief    NATOGA32 SDK inputs: held, pressed and released buttons (16 3.11)
;
; The console latches the held state of every device at each frame end (12
; 3.1). in_update compares two latches: call it once per frame, after the
; frame end. in_state keeps four blocks of 11 words (devices 0-6, then the 4
; keyboard words); a game may read it with lw at the IN_* offsets. Zero .bss
; is a valid state: no latch seen, nothing held. No routine uses the stack or
; gives the CPU away.

.ifndef SDK_INPUT
.define SDK_INPUT

.include "n32sdk.inc"

; in_state layout (bytes)
.equ IN_FRAME,      0           ; INPUT_FRAME of the last new latch
.equ IN_HELD,       4           ; current block
.equ IN_PREV,       48          ; previous block
.equ IN_PRESSED,    92          ; pressed block: held & ~previous
.equ IN_RELEASED,   136         ; released block: previous & ~held
.equ IN_SIZE,       180
.equ IN_KEYS,       28          ; keyboard words 0-3 in a block

; devices: word 4 x dev of a block
.equ IN_DEV_PAD0,   0
.equ IN_DEV_PAD1,   1
.equ IN_DEV_PAD2,   2
.equ IN_DEV_PAD3,   3
.equ IN_DEV_MOUSE,  4
.equ IN_DEV_GUN0,   5
.equ IN_DEV_GUN1,   6

.equ IN__DEVS,      7           ; devices with a word of bits
.equ IN__BLOCK,     44          ; bytes in a block
.equ IN__REGS,      IO_BASE + IO_SLOT_INPUTS * IO_SLOT_SIZE
.equ IN__PAD0,      INPUT_PAD_BASE + 0 * INPUT_PAD_SIZE + PAD_BUTTONS
.equ IN__PAD1,      INPUT_PAD_BASE + 1 * INPUT_PAD_SIZE + PAD_BUTTONS
.equ IN__PAD2,      INPUT_PAD_BASE + 2 * INPUT_PAD_SIZE + PAD_BUTTONS
.equ IN__PAD3,      INPUT_PAD_BASE + 3 * INPUT_PAD_SIZE + PAD_BUTTONS
.equ IN__GUN0,      INPUT_GUN_BASE + 0 * INPUT_GUN_SIZE + GUN_BUTTONS
.equ IN__GUN1,      INPUT_GUN_BASE + 1 * INPUT_GUN_SIZE + GUN_BUTTONS
.equ IN__HELD_KEYS,     IN_HELD + IN_KEYS
.equ IN__PRESSED_KEYS,  IN_PRESSED + IN_KEYS
.equ IN__RELEASED_KEYS, IN_RELEASED + IN_KEYS
; from a word of the held block to the same word of the other blocks
.equ IN__TO_PREV,       IN_PREV - IN_HELD
.equ IN__TO_PRESSED,    IN_PRESSED - IN_HELD
.equ IN__TO_RELEASED,   IN_RELEASED - IN_HELD

.bss
.align 3
.global in_state
in_state:
    .space IN_SIZE
.align 2
in__temp:                       ; in_update: the registers of one latch
    .space IN__BLOCK

.text
.align 2

;----- in_update(): reads a new latch. Same INPUT_FRAME as the last update:
; pressed and released become 0, nothing else changes. Otherwise reads the
; device words into in__temp, starts over if INPUT_FRAME moved meanwhile, then
; previous = held, held = in__temp, pressed = held & ~previous,
; released = previous & ~held, IN_FRAME = the frame.
; Changes t0-t6, a0-a2.
.global in_update
in_update:
    li t0, IN__REGS
    la t1, in_state
    lw t2, INPUT_FRAME(t0)
    lw t3, IN_FRAME(t1)
    bne t2, t3, in__update_read
    addi t3, t1, IN_PRESSED         ; same latch: clear the edges only
    addi t4, t1, IN_SIZE
in__update_clear:
    sw zero, 0(t3)
    addi t3, t3, 4
    bltu t3, t4, in__update_clear
    ret
in__update_read:                    ; t2 = the frame the words must come from
    la t3, in__temp
    lw t4, IN__PAD0(t0)
    sw t4, 0(t3)
    lw t4, IN__PAD1(t0)
    sw t4, 4(t3)
    lw t4, IN__PAD2(t0)
    sw t4, 8(t3)
    lw t4, IN__PAD3(t0)
    sw t4, 12(t3)
    lw t4, MOUSE_BUTTONS(t0)
    andi t4, t4, MOUSE_BTN_MASK
    sw t4, 16(t3)
    lw t4, IN__GUN0(t0)
    andi t4, t4, GUN_BTN_MASK
    sw t4, 20(t3)
    lw t4, IN__GUN1(t0)
    andi t4, t4, GUN_BTN_MASK
    sw t4, 24(t3)
    lw t4, KEY_HELD0(t0)
    sw t4, 28(t3)
    lw t4, KEY_HELD1(t0)
    sw t4, 32(t3)
    lw t4, KEY_HELD2(t0)
    sw t4, 36(t3)
    lw t4, KEY_HELD3(t0)
    sw t4, 40(t3)
    lw t4, INPUT_FRAME(t0)
    beq t4, t2, in__update_new
    mv t2, t4                       ; a latch fell in the middle: again
    j in__update_read
in__update_new:
    addi t4, t1, IN_HELD            ; t3 = in__temp word, t4 = held word
    addi t5, t3, IN__BLOCK
in__update_word:
    lw a0, 0(t3)                    ; new
    lw a1, 0(t4)                    ; old
    sw a1, IN__TO_PREV(t4)
    sw a0, 0(t4)
    andn a2, a0, a1
    sw a2, IN__TO_PRESSED(t4)
    andn a2, a1, a0
    sw a2, IN__TO_RELEASED(t4)
    addi t3, t3, 4
    addi t4, t4, 4
    bltu t3, t5, in__update_word
    sw t2, IN_FRAME(t1)
    ret

;----- in_held(a0 = dev) -> a0 = held bits of device dev (0-6); 0 when
; dev >= 7 (unsigned). Changes t0, a0.
.global in_held
in_held:
    li t0, IN__DEVS
    bgeu a0, t0, in__zero
    slli a0, a0, 2
    la t0, in_state
    add t0, t0, a0
    lw a0, IN_HELD(t0)
    ret

;----- in_pressed(a0 = dev) -> a0 = bits pressed at the last new latch; 0
; when dev >= 7 (unsigned). Changes t0, a0.
.global in_pressed
in_pressed:
    li t0, IN__DEVS
    bgeu a0, t0, in__zero
    slli a0, a0, 2
    la t0, in_state
    add t0, t0, a0
    lw a0, IN_PRESSED(t0)
    ret

;----- in_released(a0 = dev) -> a0 = bits released at the last new latch; 0
; when dev >= 7 (unsigned). Changes t0, a0.
.global in_released
in_released:
    li t0, IN__DEVS
    bgeu a0, t0, in__zero
    slli a0, a0, 2
    la t0, in_state
    add t0, t0, a0
    lw a0, IN_RELEASED(t0)
    ret

;----- in_key_held(a0 = k) -> a0 = 1 when key position k (0-127) is held,
; else 0; 0 when k >= 128 (unsigned). Changes t0, t1, a0.
.global in_key_held
in_key_held:
    li t0, KEY_POSITIONS
    bgeu a0, t0, in__zero
    srli t0, a0, 5
    slli t0, t0, 2
    la t1, in_state
    add t1, t1, t0
    lw t1, IN__HELD_KEYS(t1)
    srl a0, t1, a0                  ; shifts by k mod 32
    andi a0, a0, 1
    ret

;----- in_key_pressed(a0 = k) -> a0 = 1 when key k was pressed at the last
; new latch, else 0; 0 when k >= 128 (unsigned). Changes t0, t1, a0.
.global in_key_pressed
in_key_pressed:
    li t0, KEY_POSITIONS
    bgeu a0, t0, in__zero
    srli t0, a0, 5
    slli t0, t0, 2
    la t1, in_state
    add t1, t1, t0
    lw t1, IN__PRESSED_KEYS(t1)
    srl a0, t1, a0
    andi a0, a0, 1
    ret

;----- in_key_released(a0 = k) -> a0 = 1 when key k was released at the last
; new latch, else 0; 0 when k >= 128 (unsigned). Changes t0, t1, a0.
.global in_key_released
in_key_released:
    li t0, KEY_POSITIONS
    bgeu a0, t0, in__zero
    srli t0, a0, 5
    slli t0, t0, 2
    la t1, in_state
    add t1, t1, t0
    lw t1, IN__RELEASED_KEYS(t1)
    srl a0, t1, a0
    andi a0, a0, 1
    ret

in__zero:
    li a0, 0
    ret

.endif
