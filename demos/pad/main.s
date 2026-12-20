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
; @brief    Demo: pad 0 moves a sprite (input.s, oam.s, fixed.s, rand.s,
;           thread.s, time.s, asset.s, text.s, mem.s)
;
; Mode 1 (320 x 192), text layer (8 x 8 glyphs, 40 x 24 cells) and one 8 x 8
; sprite.
;   row 0   title
;   row 1   help
;   row 2   buttons of pad 0 held, in hex
;   row 3   sprite position in pixels
;   row 5-  "pressed X" / "released X", one line per edge; back to row 5
;           after the last row
;
; The sprite position and velocity are 16.16 fixed point. The D-pad adds to
; the velocity, the friction multiplies it by 7/8 each frame. A places the
; sprite at a random position.
;
; Build (pad.json, font8x8.bin and font.pal in the current directory):
;   n32pack -inc assets.inc pad.json
;   n32asm main.s -I . -I sdk/include -I sdk/lib -f rscv -o pad.rscv --sym pad.sym
;   n32pack -o pad.n32 pad.json

.include "n32sdk.inc"
.include "assets.inc"

.equ VREGS,         IO_BASE + IO_SLOT_VIDEO * IO_SLOT_SIZE
.equ SPR_SIZE,      8                       ; 8 x 8 sprite
.equ BLOCK_SIZE,    64                      ; 8 x 8 pixels, 8bpp
.equ MAX_X,         VIDEO_MODE1_W - SPR_SIZE
.equ MAX_Y,         VIDEO_MODE1_H - SPR_SIZE
.equ START_X,       MAX_X / 2
.equ START_Y,       MAX_Y / 2
.equ ACCEL,         0x8000                  ; 0.5 pixel / frame per frame
.equ FRICTION,      0xE000                  ; 0.875: top speed 3.5 pixels / frame
.equ STILL,         0x100                   ; |v| below 1/256 pixel / frame: 0
.equ SPR_COLOUR,    0xFFE0                  ; yellow, RGB565
.equ BUTTONS,       17                      ; PAD_UP ... PAD_HOME, bits 0-16
.equ LOG_TOP,       5
.equ LAST_ROW,      23

.rodata
.align 3
s_title:    .asciz "NATOGA32 SDK - pad demo"
s_help:     .asciz "D-pad: move   A: random place"
s_held:     .asciz "held 0x"
s_x:        .asciz "x "
s_y:        .asciz "  y "
s_clear:    .asciz "    "
s_pressed:  .asciz "pressed "
s_released: .asciz "released "

; button names, PAD_* bit order
n_up:       .asciz "UP          "
n_down:     .asciz "DOWN        "
n_left:     .asciz "LEFT        "
n_right:    .asciz "RIGHT       "
n_a:        .asciz "A           "
n_b:        .asciz "B           "
n_x:        .asciz "X           "
n_y:        .asciz "Y           "
n_l1:       .asciz "L1          "
n_r1:       .asciz "R1          "
n_l2:       .asciz "L2          "
n_r2:       .asciz "R2          "
n_l3:       .asciz "L3          "
n_r3:       .asciz "R3          "
n_start:    .asciz "START       "
n_select:   .asciz "SELECT      "
n_home:     .asciz "HOME        "

.align 2
names:
    .word n_up, n_down, n_left, n_right, n_a, n_b, n_x, n_y
    .word n_l1, n_r1, n_l2, n_r2, n_l3, n_r3, n_start, n_select, n_home

.text
.align 2
.global main
main:
    ; font 0 and font palette 0 from the cartridge (each load waits for the
    ; end of its copy)
    li a0, ASSET_FONT
    li a1, 0
    call asset_load_font
    li a0, ASSET_FONT_PAL
    li a1, VRAM_FONT_PAL
    call asset_load_payload

    ; sprite block 0: 64 pixels of colour 1; sprite palette 0, colour 1
    li a0, VRAM_SPRITES
    li a1, 1
    li a2, BLOCK_SIZE
    call mem_set
    li t0, VRAM_SPRITE_PAL
    li t1, SPR_COLOUR
    sh t1, 2(t0)

    ; mode 1, text layer on (font 0, 8 x 8, 4bpp), sprites on
    li t0, VREGS
    li t1, 1
    sw t1, VIDEO_MODE(t0)
    li t1, TEXT_CTRL_EN
    sw t1, TEXT_CTRL(t0)
    li t1, VIDEO_CTRL_SP_EN
    sw t1, VIDEO_CTRL(t0)
    call txt_init

    la a0, s_title
    call txt_log
    la a0, s_help
    call txt_log

    ; random numbers seeded from the time
    call time_now
    call rand_seed

    ; OAM entry 0: 8 x 8 (shape 0, size 0), 8bpp, palette 0, group SP0, block 0
    li s0, START_X << 16                    ; x, 16.16
    li s1, START_Y << 16                    ; y, 16.16
    li s2, 0                                ; vx, 16.16
    li s3, 0                                ; vy, 16.16
    li s5, LOG_TOP                          ; screen row of the next edge line
    call oam_clear
    li a0, 0
    li a1, START_X
    li a2, START_Y
    li a3, OAM_ENABLE | (0 << OAM_SIZE_SHIFT) | (0 << OAM_SHAPE_SHIFT)
    li a4, 0 << (OAM_INDEX_SHIFT - 32)
    call oam_set
    call oam_flush

frame:
    call thr_wait_frame
    call in_update

    ; ---- update
    li a0, IN_DEV_PAD0
    call in_held
    mv s4, a0
    li a0, IN_DEV_PAD0
    call in_pressed
    mv s9, a0
    li a0, IN_DEV_PAD0
    call in_released
    mv s10, a0

    andi t0, s9, PAD_A
    beqz t0, move
    li a0, MAX_X + 1
    call rand_range
    slli s0, a0, 16
    li a0, MAX_Y + 1
    call rand_range
    slli s1, a0, 16
    li s2, 0
    li s3, 0

move:
    li t1, ACCEL
    andi t0, s4, PAD_RIGHT
    beqz t0, move__1
    add s2, s2, t1
move__1:
    andi t0, s4, PAD_LEFT
    beqz t0, move__2
    sub s2, s2, t1
move__2:
    andi t0, s4, PAD_DOWN
    beqz t0, move__3
    add s3, s3, t1
move__3:
    andi t0, s4, PAD_UP
    beqz t0, move__4
    sub s3, s3, t1
move__4:
    li t1, FRICTION
    fx_mul16 s2, s2, t1
    fx_mul16 s3, s3, t1
    ; the product rounds down: a small negative speed would never reach 0
    li t1, STILL
    li t2, -STILL
    blt s2, t2, move__5
    bge s2, t1, move__5
    li s2, 0
move__5:
    blt s3, t2, move__6
    bge s3, t1, move__6
    li s3, 0
move__6:
    add s0, s0, s2
    add s1, s1, s3

    ; keep the sprite on the screen: stop at the edges
    bgez s0, move__7
    li s0, 0
    li s2, 0
move__7:
    li t1, MAX_X << 16
    ble s0, t1, move__8
    mv s0, t1
    li s2, 0
move__8:
    bgez s1, move__9
    li s1, 0
    li s3, 0
move__9:
    li t1, MAX_Y << 16
    ble s1, t1, move__10
    mv s1, t1
    li s3, 0
move__10:

    ; ---- draw
    li a0, 0
    srai a1, s0, 16
    srai a2, s1, 16
    call oam_move
    call oam_flush

    li a0, 0
    li a1, 2
    call txt_goto
    la a0, s_held
    call txt_puts
    mv a0, s4
    li a1, 5
    call txt_print_hex

    li a0, 0
    li a1, 3
    call txt_goto
    la a0, s_x
    call txt_puts
    srai a0, s0, 16
    call txt_print_udec
    la a0, s_y
    call txt_puts
    srai a0, s1, 16
    call txt_print_udec
    la a0, s_clear
    call txt_puts

    mv s6, s9
    la s7, s_pressed
    call edges
    mv s6, s10
    la s7, s_released
    call edges
    j frame

;----- edges: one line "<s7><name>" for each bit of s6 (PAD_* order), from
; screen row s5, back to LOG_TOP after LAST_ROW. Changes s5-s8, t0-t4,
; a0-a2, ra (saved on the stack).
edges:
    addi sp, sp, -16
    sw ra, 0(sp)
    li s8, 0                                ; bit number
edges__bit:
    srl t0, s6, s8
    andi t0, t0, 1
    beqz t0, edges__next
    li a0, 0
    mv a1, s5
    call txt_goto
    mv a0, s7
    call txt_puts
    la t0, names
    slli t1, s8, 2
    add t0, t0, t1
    lw a0, 0(t0)
    call txt_puts
    addi s5, s5, 1
    li t0, LAST_ROW
    ble s5, t0, edges__next
    li s5, LOG_TOP
edges__next:
    addi s8, s8, 1
    li t0, BUTTONS
    blt s8, t0, edges__bit
    lw ra, 0(sp)
    addi sp, sp, 16
    ret

.include "text.s"
.include "asset.s"
.include "input.s"
.include "oam.s"
.include "fixed.s"
.include "rand.s"
.include "thread.s"
.include "time.s"
.include "mem.s"
