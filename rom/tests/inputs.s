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
; @brief    Input test ROM: shows the input registers each frame (12)
;
; Run it in place of the boot ROM:  vchost --rombios inputs.sys
;
; - each frame, after the vblank, the input registers in hex (controller 0 in
;   full, controller 1 buttons, keyboard, mouse) and the last text entry;
; - the typed text on the bottom line (letters shown in capitals, characters
;   the font has no glyph for as '?'; Backspace erases, Enter clears);
; - a yellow square at the mouse position;
; - controller 0: A holds the heavy motor, B the light motor (PAD0_RUMBLE);
; - middle mouse button: toggles the capture request (MOUSE_CTRL).
;
; Every routine is a leaf that only uses a0-a7 and t0-t6, so main keeps its
; state in s0-s11 and no stack is needed.

;----- Constants

.include "n32hw.inc"

.equ CSR_MTVEC,         0x305
.equ CSR_MCAUSE,        0x342

.equ VIDEO_RAM,         VRAM_FB_A       ; framebuffer A, 640x384 RGB565
.equ VIDEO_ROW_BYTES,   1280
.equ STACK_TOP,         MMAP_STACK_BASE + MMAP_STACK_SLOT_SIZE

.equ HEX_BUFFER,        MMAP_HEAP       ; 8 hex digits + NUL
.equ TEXT_BUFFER,       MMAP_HEAP + 16  ; typed text + NUL
.equ TEXT_MAX,          36

.equ COLOR_BACKGROUND,  0x0843
.equ COLOR_LABEL,       0xCE5A
.equ COLOR_VALUE,       0xFFFF
.equ COLOR_CURSOR,      0xFFE0
.equ COLOR_ERROR,       0xF800

.equ LABEL_X,           8
.equ VALUE_X,           240
.equ VALUE_WIDTH,       128             ; 8 glyphs of 16 pixels
.equ LINE_STEP,         17
.equ FIRST_LINE_Y,      2
.equ LAST_KEY_Y,        325             ; FIRST_LINE_Y + 19 * LINE_STEP
.equ TEXT_Y,            352
.equ TEXT_X,            40
.equ CURSOR_SIZE,       8
.equ CURSOR_MAX_X,      632             ; 640 - CURSOR_SIZE
.equ CURSOR_MAX_Y,      376             ; 384 - CURSOR_SIZE

; register offsets used with a base register (n32asm takes names, not expressions, as offsets)
.equ PAD0_BUTTONS,      INPUT_PAD_BASE + PAD_BUTTONS
.equ PAD0_RUMBLE,       INPUT_PAD_BASE + PAD_RUMBLE

.rom

;----- Header

.org 0x000
    .ascii "N32R"
    .half 0, 1                          ; version major, minor
    .word 0x100                         ; entry point
    .word trap_handler
    .word 0
    .word 0                             ; no logo
    .word font

;----- Entry point

.org 0x100
_start:
    la t0, trap_handler
    csrw CSR_MTVEC, t0

    li a0, COLOR_BACKGROUND
    li a1, 0
    li a2, 0
    li a3, 640
    li a4, 384
    call fill_rect

    li s0, IO_BASE + IO_SLOT_INPUTS * IO_SLOT_SIZE  ; input registers
    li s4, 0                            ; length of the typed text
    li t0, TEXT_BUFFER
    sb zero, 0(t0)
    li s5, 0                            ; last text entry
    li s6, 0                            ; middle button at the previous frame
    li s7, 0                            ; capture request
    li s8, 0                            ; cursor x, y drawn at the previous frame
    li s9, 0

main_loop:
    li a0, HW_VBLANK
    sleep.t a0, zero

    ; erase the cursor of the previous frame
    li a0, COLOR_BACKGROUND
    mv a1, s8
    mv a2, s9
    li a3, CURSOR_SIZE
    li a4, CURSOR_SIZE
    call fill_rect

    ; one line per register of the table: label, then value in hex
    la s1, reg_table
    la s3, reg_table_end
    li s2, FIRST_LINE_Y
reg_loop:
    lw a0, 0(s1)
    li a1, LABEL_X
    mv a2, s2
    li a3, COLOR_LABEL
    call draw_text

    li a0, COLOR_BACKGROUND
    li a1, VALUE_X
    mv a2, s2
    li a3, VALUE_WIDTH
    li a4, 16
    call fill_rect

    lw t0, 4(s1)
    add t0, t0, s0
    lw a0, 0(t0)
    call to_hex
    li a0, HEX_BUFFER
    li a1, VALUE_X
    mv a2, s2
    li a3, COLOR_VALUE
    call draw_text

    addi s1, s1, 8
    addi s2, s2, LINE_STEP
    bne s1, s3, reg_loop

    ; text entries: read until KEY_CHAR gives 0
text_loop:
    lw t0, KEY_CHAR(s0)
    beqz t0, text_done
    mv s5, t0
    andi t1, t0, 0xFF
    li t2, 8
    beq t1, t2, text_backspace
    li t2, 13
    beq t1, t2, text_enter
    li t2, 'a'
    bltu t1, t2, text_range
    li t2, 'z'
    bltu t2, t1, text_range
    addi t1, t1, -32                    ; the font has capitals only
text_range:
    li t2, 0x20
    bltu t1, t2, text_unknown
    li t2, 0x60
    bltu t1, t2, text_store
text_unknown:
    li t1, '?'
text_store:
    li t2, TEXT_MAX
    bgeu s4, t2, text_loop
    li t3, TEXT_BUFFER
    add t3, t3, s4
    sb t1, 0(t3)
    sb zero, 1(t3)
    addi s4, s4, 1
    j text_loop
text_backspace:
    beqz s4, text_loop
    addi s4, s4, -1
    li t3, TEXT_BUFFER
    add t3, t3, s4
    sb zero, 0(t3)
    j text_loop
text_enter:
    li s4, 0
    li t3, TEXT_BUFFER
    sb zero, 0(t3)
    j text_loop
text_done:

    ; last text entry
    la a0, lbl_last_key
    li a1, LABEL_X
    li a2, LAST_KEY_Y
    li a3, COLOR_LABEL
    call draw_text
    li a0, COLOR_BACKGROUND
    li a1, VALUE_X
    li a2, LAST_KEY_Y
    li a3, VALUE_WIDTH
    li a4, 16
    call fill_rect
    mv a0, s5
    call to_hex
    li a0, HEX_BUFFER
    li a1, VALUE_X
    li a2, LAST_KEY_Y
    li a3, COLOR_VALUE
    call draw_text

    ; typed text
    li a0, COLOR_BACKGROUND
    li a1, 0
    li a2, TEXT_Y
    li a3, 640
    li a4, 16
    call fill_rect
    la a0, lbl_prompt
    li a1, LABEL_X
    li a2, TEXT_Y
    li a3, COLOR_LABEL
    call draw_text
    li a0, TEXT_BUFFER
    li a1, TEXT_X
    li a2, TEXT_Y
    li a3, COLOR_VALUE
    call draw_text

    ; rumble: A heavy motor, B light motor
    lw t0, PAD0_BUTTONS(s0)
    li t1, 0
    andi t2, t0, PAD_A
    beqz t2, rumble_b
    ori t1, t1, 0xFF
rumble_b:
    andi t2, t0, PAD_B
    beqz t2, rumble_store
    li t3, 0xFF00
    or t1, t1, t3
rumble_store:
    sw t1, PAD0_RUMBLE(s0)

    ; middle button pressed: toggle the capture request
    lw t0, MOUSE_BUTTONS(s0)
    andi t0, t0, MOUSE_BTN_MIDDLE
    beqz t0, capture_done
    bnez s6, capture_done
    xori s7, s7, MOUSE_CTRL_CAPTURE
    sw s7, MOUSE_CTRL(s0)
capture_done:
    mv s6, t0

    ; cursor at the mouse position
    lw t0, MOUSE_STATUS(s0)
    andi t0, t0, MOUSE_STATUS_CONNECTED
    beqz t0, main_loop
    lw t0, MOUSE_POS(s0)
    li t1, 0xFFFF
    and a1, t0, t1
    srli a2, t0, 16
    andi a1, a1, -2                     ; even x: two pixels per word
    li t1, CURSOR_MAX_X
    bltu a1, t1, cursor_y
    mv a1, t1
cursor_y:
    li t1, CURSOR_MAX_Y
    bltu a2, t1, cursor_draw
    mv a2, t1
cursor_draw:
    mv s8, a1
    mv s9, a2
    li a0, COLOR_CURSOR
    li a3, CURSOR_SIZE
    li a4, CURSOR_SIZE
    call fill_rect
    j main_loop

;----- fill_rect(a0 = colour, a1 = x, a2 = y, a3 = width, a4 = height)
; x and width even

fill_rect:
    slli t6, a0, 16
    or t6, t6, a0                       ; two pixels per word
    li t0, VIDEO_ROW_BYTES
    mul t0, a2, t0
    slli t1, a1, 1
    add t0, t0, t1
    li t1, VIDEO_RAM
    add t0, t0, t1                      ; first word of the first row
    slli a3, a3, 1                      ; row width in bytes
fill_rect_row:
    mv t1, t0
    add t2, t0, a3
fill_rect_word:
    sw t6, 0(t1)
    addi t1, t1, 4
    bltu t1, t2, fill_rect_word
    addi t0, t0, VIDEO_ROW_BYTES
    addi a4, a4, -1
    bnez a4, fill_rect_row
    ret

;----- to_hex(a0 = value): 8 hex digits and a NUL at HEX_BUFFER

to_hex:
    li t1, HEX_BUFFER
    addi t2, t1, 8
    li t3, 10
to_hex_loop:
    srli t4, a0, 28
    slli a0, a0, 4
    addi t5, t4, '0'
    blt t4, t3, to_hex_store
    addi t5, t4, 'A' - 10
to_hex_store:
    sb t5, 0(t1)
    addi t1, t1, 1
    bne t1, t2, to_hex_loop
    sb zero, 0(t1)
    ret

;----- draw_text(a0 = string, a1 = x, a2 = y, a3 = colour)
; Latin-1 text, font 8x8 scaled x2, only the set pixels are drawn (x even)

draw_text:
    slli t6, a3, 16
    or t6, t6, a3
    li t0, VIDEO_ROW_BYTES
    mul a2, a2, t0
    slli a1, a1, 1
    add a1, a1, a2
    li t0, VIDEO_RAM
    add a1, a1, t0
    la a4, font
draw_text_char:
    lbu t0, 0(a0)
    beqz t0, draw_text_done
    slli t0, t0, 3                      ; the font has a glyph for each of the 256 codes
    add t0, t0, a4
    mv t1, a1
    addi t2, t0, 8
draw_text_row:
    lbu t3, 0(t0)
    mv t4, t1
draw_text_pixel:
    andi t5, t3, 1
    beqz t5, draw_text_next
    sw t6, 0(t4)
    sw t6, VIDEO_ROW_BYTES(t4)
draw_text_next:
    srli t3, t3, 1
    addi t4, t4, 4
    bnez t3, draw_text_pixel
    addi t0, t0, 1
    addi t1, t1, VIDEO_ROW_BYTES
    addi t1, t1, VIDEO_ROW_BYTES
    bne t0, t2, draw_text_row
    addi a0, a0, 1
    addi a1, a1, 32
    j draw_text_char
draw_text_done:
    ret

;----- Trap handler: red band and mcause, then idle forever

trap_handler:
    li sp, STACK_TOP
    li a0, COLOR_ERROR
    li a1, 0
    li a2, 0
    li a3, 640
    li a4, 40
    call fill_rect
    csrr a0, CSR_MCAUSE
    call to_hex
    li a0, HEX_BUFFER
    li a1, 16
    li a2, 12
    li a3, COLOR_VALUE
    call draw_text
trap_idle:
    li a0, HW_VBLANK
    sleep.t a0, zero
    j trap_idle

;----- Data

.align 2
reg_table:
    .word lbl_frame,      INPUT_FRAME
    .word lbl_connected,  INPUT_CONNECTED
    .word lbl_p0_buttons, INPUT_PAD_BASE + PAD_BUTTONS
    .word lbl_p0_stick_l, INPUT_PAD_BASE + PAD_STICK_L
    .word lbl_p0_stick_r, INPUT_PAD_BASE + PAD_STICK_R
    .word lbl_p0_trig,    INPUT_PAD_BASE + PAD_TRIGGERS
    .word lbl_p0_status,  INPUT_PAD_BASE + PAD_STATUS
    .word lbl_p0_rumble,  INPUT_PAD_BASE + PAD_RUMBLE
    .word lbl_p1_buttons, INPUT_PAD_BASE + INPUT_PAD_SIZE + PAD_BUTTONS
    .word lbl_held0,      KEY_HELD0
    .word lbl_held1,      KEY_HELD1
    .word lbl_held2,      KEY_HELD2
    .word lbl_held3,      KEY_HELD3
    .word lbl_mods,       KEY_MODS
    .word lbl_key_status, KEY_STATUS
    .word lbl_m_pos,      MOUSE_POS
    .word lbl_m_delta,    MOUSE_DELTA
    .word lbl_m_buttons,  MOUSE_BUTTONS
    .word lbl_m_status,   MOUSE_STATUS
reg_table_end:

lbl_frame:      .string "FRAME"
lbl_connected:  .string "CONNECTED"
lbl_p0_buttons: .string "PAD0 BUTTONS"
lbl_p0_stick_l: .string "PAD0 STICK L"
lbl_p0_stick_r: .string "PAD0 STICK R"
lbl_p0_trig:    .string "PAD0 TRIGGER"
lbl_p0_status:  .string "PAD0 STATUS"
lbl_p0_rumble:  .string "PAD0 RUMBLE"
lbl_p1_buttons: .string "PAD1 BUTTONS"
lbl_held0:      .string "KEY HELD 0"
lbl_held1:      .string "KEY HELD 1"
lbl_held2:      .string "KEY HELD 2"
lbl_held3:      .string "KEY HELD 3"
lbl_mods:       .string "KEY MODS"
lbl_key_status: .string "KEY STATUS"
lbl_m_pos:      .string "MOUSE POS"
lbl_m_delta:    .string "MOUSE DELTA"
lbl_m_buttons:  .string "MOUSE BUTTONS"
lbl_m_status:   .string "MOUSE STATUS"
lbl_last_key:   .string "LAST KEY"
lbl_prompt:     .string ">"

.align 4
font:
    .incbin "font.raw"
