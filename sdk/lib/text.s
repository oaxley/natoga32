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
; @brief    NATOGA32 SDK text terminal: txt_* (16 3.10)
;
; The text layer is a grid of COLS x ROWS 16-bit cells (code | attribute) at
; VRAM_TEXT; buffer row b, column c is at VRAM_TEXT + (b * COLS + c) * 2. Screen
; row r shows buffer row (first + r) mod ROWS, first being the value written
; to TEXT_FIRST_ROW, so a scroll is one register write and one cleared row.
;
; Every routine follows the SDK calling convention (16 3.2): it changes only
; a0-a7, t0-t6 and ra, uses at most 64 bytes of stack (sp stays 16-byte
; aligned), and runs to its end without giving the CPU away. While COLS is 0
; (zero .bss: txt_init never run, or a reserved glyph size), every routine
; returns at once and writes nothing.

.ifndef SDK_TEXT
.define SDK_TEXT

.include "n32sdk.inc"
.include "fmt.s"

; video registers (page 0 of the video slot, U can load and store them)
.equ TXT__VREGS, IO_BASE + IO_SLOT_VIDEO * IO_SLOT_SIZE

.bss
.align 3
txt__cols:                          ; COLS, 0 = terminal off
    .space 4
txt__rows:                          ; ROWS
    .space 4
txt__col:                           ; cursor column, 0 to COLS - 1
    .space 4
txt__row:                           ; cursor screen row, 0 to ROWS - 1
    .space 4
txt__first:                         ; buffer row shown on screen row 0
    .space 4
txt__attr:                          ; attribute, cell bits 8-13
    .space 4

.rodata
.align 3
txt__modes:                         ; W, H of each VIDEO_MODE
    .word VIDEO_MODE0_W, VIDEO_MODE0_H
    .word VIDEO_MODE1_W, VIDEO_MODE1_H
    .word VIDEO_MODE2_W, VIDEO_MODE2_H
    .word VIDEO_MODE3_W, VIDEO_MODE3_H

.text
.align 2

;----- txt_init(). Reads VIDEO_MODE and the glyph size g of TEXT_CTRL (the
; game sets the font, size and enable): COLS = W / g, ROWS = H / g. The
; reserved size gives COLS = ROWS = 0 (terminal off) and nothing else is
; written. Otherwise as txt_clear. The attribute is kept. To call again after
; a mode or size change. Changes t0-t3, a0.
.global txt_init
txt_init:
    li t0, TXT__VREGS
    lw t1, TEXT_CTRL(t0)
    srli t1, t1, TEXT_CTRL_SIZE_SHIFT
    andi t1, t1, TEXT_CTRL_SIZE_MASK
    li t2, 3
    bne t1, t2, txt__init_size
    la t0, txt__cols
    sw zero, 0(t0)
    la t0, txt__rows
    sw zero, 0(t0)
    ret
txt__init_size:
    addi t1, t1, 3                  ; t1 = log2(g): 8, 16, 32
    lw t2, VIDEO_MODE(t0)
    andi t2, t2, VIDEO_MODE_MASK
    slli t2, t2, 3
    la t3, txt__modes
    add t3, t3, t2
    lw t2, 0(t3)
    srl t2, t2, t1
    la a0, txt__cols
    sw t2, 0(a0)
    lw t2, 4(t3)
    srl t2, t2, t1
    la a0, txt__rows
    sw t2, 0(a0)
    ; fall through

;----- txt_clear(). Clears the COLS x ROWS cells, cursor (0, 0), first row and
; TEXT_FIRST_ROW = 0. Changes t0-t2.
.global txt_clear
txt_clear:
    la t0, txt__cols
    lw t1, 0(t0)
    beqz t1, txt__clear_end
    la t0, txt__rows
    lw t2, 0(t0)
    mul t1, t1, t2
    slli t1, t1, 1
    li t0, VRAM_TEXT
    add t1, t1, t0                  ; t1 = end of the grid
txt__clear_cell:
    sh zero, 0(t0)
    addi t0, t0, 2
    bne t0, t1, txt__clear_cell
    la t0, txt__col
    sw zero, 0(t0)
    la t0, txt__row
    sw zero, 0(t0)
    la t0, txt__first
    sw zero, 0(t0)
    li t0, TXT__VREGS
    sw zero, TEXT_FIRST_ROW(t0)
txt__clear_end:
    ret

;----- txt_goto(a0 = col, a1 = row): moves the cursor to (col, screen row).
; col and row are signed: a negative value is clamped to 0, a value past the
; grid to the last column / row (so txt_goto(col - 1, row) at column 0 stays
; at column 0). Changes t0, t1, a0, a1.
.global txt_goto
txt_goto:
    la t0, txt__cols
    lw t1, 0(t0)
    beqz t1, txt__goto_end
    bgez a0, txt__goto_col_max
    li a0, 0
txt__goto_col_max:
    blt a0, t1, txt__goto_col
    addi a0, t1, -1
txt__goto_col:
    la t0, txt__rows
    lw t1, 0(t0)
    bgez a1, txt__goto_row_max
    li a1, 0
txt__goto_row_max:
    blt a1, t1, txt__goto_row
    addi a1, t1, -1
txt__goto_row:
    la t0, txt__col
    sw a0, 0(t0)
    la t0, txt__row
    sw a1, 0(t0)
txt__goto_end:
    ret

;----- txt_attr(a0 = attr): attribute of the next cells, attr & 0x3F00 (cell
; bits 8-13: TEXT_CELL_PAL_*, TEXT_CELL_BLINK, TEXT_CELL_INVERSE). Changes t0,
; t1, a0.
.global txt_attr
txt_attr:
    la t0, txt__cols
    lw t1, 0(t0)
    beqz t1, txt__attr_end
    li t0, 0x3F00
    and a0, a0, t0
    la t0, txt__attr
    sw a0, 0(t0)
txt__attr_end:
    ret

;----- txt_putc(a0 = c). 32-126 and 160-255: writes the cell at the cursor
; (c | attribute), cursor + 1, next row at COLS. 10: column 0, next row. 13:
; column 0. 9: next column multiple of 8, next row when it reaches COLS. 8:
; column - 1, stops at 0, nothing erased. Other codes (any value above 255
; too): ignored. Going past the last row scrolls: first + 1 (mod ROWS) to
; TEXT_FIRST_ROW, the buffer row that becomes the last screen row is cleared,
; the cursor stays on the last row. Changes t0-t3, a0.
.global txt_putc
txt_putc:
    la t0, txt__cols
    lw t1, 0(t0)                    ; t1 = COLS
    beqz t1, txt__putc_end
    la t0, txt__col
    lw t2, 0(t0)                    ; t2 = column
    li t3, 10
    beq a0, t3, txt__putc_lf
    li t3, 13
    beq a0, t3, txt__putc_cr
    li t3, 9
    beq a0, t3, txt__putc_tab
    li t3, 8
    beq a0, t3, txt__putc_bs
    sltiu t3, a0, 32
    bnez t3, txt__putc_end
    sltiu t3, a0, 127
    bnez t3, txt__putc_cell
    sltiu t3, a0, 160
    bnez t3, txt__putc_end
    sltiu t3, a0, 256
    beqz t3, txt__putc_end
txt__putc_cell:
    la t3, txt__attr
    lw t3, 0(t3)
    or a0, a0, t3                   ; a0 = cell value
    la t3, txt__row
    lw t3, 0(t3)
    la t0, txt__first
    lw t0, 0(t0)
    add t3, t3, t0                  ; t3 = first + row, below 2 * ROWS
    la t0, txt__rows
    lw t0, 0(t0)
    bltu t3, t0, txt__putc_brow
    sub t3, t3, t0
txt__putc_brow:
    mul t3, t3, t1
    add t3, t3, t2
    slli t3, t3, 1
    li t0, VRAM_TEXT
    add t3, t3, t0
    sh a0, 0(t3)
    addi t2, t2, 1
    bltu t2, t1, txt__putc_col
txt__putc_lf:
    la t0, txt__col
    sw zero, 0(t0)
    la t0, txt__row
    lw t2, 0(t0)
    addi t2, t2, 1
    la t3, txt__rows
    lw t3, 0(t3)                    ; t3 = ROWS
    bgeu t2, t3, txt__putc_scroll
    sw t2, 0(t0)
    ret
txt__putc_scroll:
    ; the buffer row leaving the top (old first) becomes the last screen row
    la t0, txt__first
    lw t2, 0(t0)                    ; t2 = old first
    addi a0, t2, 1
    bltu a0, t3, txt__putc_first
    li a0, 0
txt__putc_first:
    sw a0, 0(t0)
    li t0, TXT__VREGS
    sw a0, TEXT_FIRST_ROW(t0)
    mul t2, t2, t1
    slli t2, t2, 1
    li t0, VRAM_TEXT
    add t0, t0, t2                  ; t0 = start of the row
    slli t1, t1, 1
    add t1, t1, t0                  ; t1 = its end
txt__putc_clear:
    sh zero, 0(t0)
    addi t0, t0, 2
    bne t0, t1, txt__putc_clear
    ret                             ; the cursor row stays ROWS - 1
txt__putc_tab:
    addi t2, t2, 8
    andi t2, t2, -8
    bgeu t2, t1, txt__putc_lf
    j txt__putc_col
txt__putc_bs:
    beqz t2, txt__putc_end
    addi t2, t2, -1
    j txt__putc_col
txt__putc_cr:
    li t2, 0
txt__putc_col:
    la t0, txt__col
    sw t2, 0(t0)
txt__putc_end:
    ret

;----- txt_puts(a0 = s): txt_putc of each byte of the zero-terminated
; (Latin-1) string s. Changes t0-t3, a0, ra; s0 is saved.
.global txt_puts
txt_puts:
    la t0, txt__cols
    lw t1, 0(t0)
    beqz t1, txt__puts_end
    addi sp, sp, -16
    sw ra, 0(sp)
    sw s0, 4(sp)
    mv s0, a0
txt__puts_loop:
    lbu a0, 0(s0)
    beqz a0, txt__puts_done
    call txt_putc
    addi s0, s0, 1
    j txt__puts_loop
txt__puts_done:
    lw s0, 4(sp)
    lw ra, 0(sp)
    addi sp, sp, 16
txt__puts_end:
    ret

;----- txt_log(a0 = s): txt_puts(s), then a new line (the debug log).
; Changes t0-t3, a0, ra.
.global txt_log
txt_log:
    la t0, txt__cols
    lw t1, 0(t0)
    beqz t1, txt__log_end
    addi sp, sp, -16
    sw ra, 0(sp)
    call txt_puts
    li a0, 10
    call txt_putc
    lw ra, 0(sp)
    addi sp, sp, 16
txt__log_end:
    ret

;----- txt__print: internal tail of txt_print_*. Runs fmt routine t4 on a0
; (a2 = digits for fmt_hex) into a 16-byte stack buffer (12 bytes used), then
; txt_puts of it. Changes t0-t4, a0-a2, ra.
txt__print:
    la t0, txt__cols
    lw t1, 0(t0)
    beqz t1, txt__print_end
    addi sp, sp, -32
    sw ra, 16(sp)
    mv a1, sp
    jalr ra, 0(t4)
    mv a0, sp
    call txt_puts
    lw ra, 16(sp)
    addi sp, sp, 32
txt__print_end:
    ret

;----- txt_print_dec(a0 = v): v as signed decimal (fmt_dec) at the cursor.
; Changes t0-t4, a0-a2, ra.
.global txt_print_dec
txt_print_dec:
    la t4, fmt_dec
    j txt__print

;----- txt_print_udec(a0 = v): v as unsigned decimal (fmt_udec) at the
; cursor. Changes t0-t4, a0-a2, ra.
.global txt_print_udec
txt_print_udec:
    la t4, fmt_udec
    j txt__print

;----- txt_print_hex(a0 = v, a1 = digits): v as upper-case hex, no 0x, as
; fmt_hex(v, buf, digits) at the cursor. Changes t0-t4, a0-a2, ra.
.global txt_print_hex
txt_print_hex:
    mv a2, a1
    la t4, fmt_hex
    j txt__print

.endif
