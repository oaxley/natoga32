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
; @brief    SDK text.s: the text terminal txt_* (16 3.10, 5.3 row text)
;
; Check ids:
;   1-4     not initialised: putc, puts, log, clear, goto write nothing
;   10-33   COLS x ROWS, modes 0-3 x glyph sizes 8 / 16 / 32 (2 ids each)
;   40-43   reserved glyph size: terminal off, nothing written
;   50-56   txt_init clears COLS x ROWS cells only, cursor (0, 0), first 0,
;           attr kept
;   60-67   txt_attr, putc cell value, wrap at COLS
;   70-79   \n, \r, tab
;   80-91   backspace, ignored codes, Latin-1
;   92-97   txt_goto clamps: past the grid to the last column / row,
;           negative to 0
;   100-125 scroll by TEXT_FIRST_ROW, txt_clear
;   130-141 txt_print_dec / udec / hex, txt_log, txt_puts
;   200-293 t_call_keep, 14 ids each, at 200, 220, 240, 260, 280
;   400     checks run
;
; The long checks use mode 1 with 8x8 glyphs: 40 x 24 cells (X_COLS, X_ROWS).
; Cells are read through x_cell (column, buffer row) or by cell index.

.include "sdk_test.inc"
.include "n32sdk.inc"

.equ X_VREGS,   IO_BASE + IO_SLOT_VIDEO * IO_SLOT_SIZE
.equ X_COLS,    40
.equ X_ROWS,    24
.equ X_CELLS,   X_COLS * X_ROWS
.equ X_SENT,    0x1234          ; sentinel cell value

.rodata
.align 3
x_s_ab:
    .string "ab"
x_s_m1234:
    .string "-1234"
x_s_umax:
    .string "4294967295"
x_s_00beef:
    .string "00BEEF"
x_s_hi:
    .string "hi"
x_s_tab:
    .string "ab\tc"
x_s_z:
    .string "Z"

.text
.align 2

;----- test helpers (test code). Each changes t0-t3 and a0-a3 only.

; x_cell(a0 = col, a1 = buffer row) -> a0 = the cell (mode 1, 8x8 grid)
x_cell:
    li t0, X_COLS
    mul t0, a1, t0
    add t0, t0, a0
    slli t0, t0, 1
    li t1, VRAM_TEXT
    add t0, t0, t1
    lhu a0, 0(t0)
    ret

; x_fill(a0 = first cell index, a1 = n, a2 = value): n cells set to value
x_fill:
    li t0, VRAM_TEXT
    slli a0, a0, 1
    add t0, t0, a0
    slli a1, a1, 1
    add t1, t0, a1
    beq t0, t1, x_fill_end
x_fill_loop:
    sh a2, 0(t0)
    addi t0, t0, 2
    bne t0, t1, x_fill_loop
x_fill_end:
    ret

; x_count(a0 = first cell index, a1 = n, a2 = value) -> a0 = number of cells
; among the n that differ from value
x_count:
    li t0, VRAM_TEXT
    slli a0, a0, 1
    add t0, t0, a0
    slli a1, a1, 1
    add t1, t0, a1
    li a0, 0
    beq t0, t1, x_count_end
x_count_loop:
    lhu t2, 0(t0)
    beq t2, a2, x_count_next
    addi a0, a0, 1
x_count_next:
    addi t0, t0, 2
    bne t0, t1, x_count_loop
x_count_end:
    ret

; x_text(a0 = string, a1 = first cell index) -> a0 = 0 when the cells from
; a1 hold the characters of the string (attribute 0), 1 otherwise
x_text:
    li t0, VRAM_TEXT
    slli a1, a1, 1
    add t0, t0, a1
x_text_loop:
    lbu t1, 0(a0)
    beqz t1, x_text_ok
    lhu t2, 0(t0)
    bne t1, t2, x_text_bad
    addi a0, a0, 1
    addi t0, t0, 2
    j x_text_loop
x_text_ok:
    li a0, 0
    ret
x_text_bad:
    li a0, 1
    ret

;----- x_setup mode, size: VIDEO_MODE = mode, TEXT_CTRL = enable + size,
; then txt_init. Changes t0, t1 and what txt_init changes.
.macro x_setup mode, size
    li t0, X_VREGS
    li t1, \mode
    sw t1, VIDEO_MODE(t0)
    li t1, (\size) * 8 + TEXT_CTRL_EN       ; size field at bit 3
    sw t1, TEXT_CTRL(t0)
    call txt_init
.endm

;----- x_size mode, size, cols, rows, id: id txt__cols, id + 1 txt__rows
.macro x_size mode, size, cols, rows, id
    x_setup \mode, \size
    la t0, txt__cols
    lw t1, 0(t0)
    t_eqi t1, \cols, \id
    la t0, txt__rows
    lw t1, 0(t0)
    t_eqi t1, \rows, (\id) + 1
.endm

;----- x_var name, value, id: the word at name equals value
.macro x_var name, value, id
    la t0, \name
    lw t1, 0(t0)
    t_eqi t1, \value, \id
.endm

;----- x_reg off, value, id: the video register at off equals value
.macro x_reg off, value, id
    li t0, X_VREGS
    lw t1, \off(t0)
    t_eqi t1, \value, \id
.endm

;----- x_at col, brow, value, id: the cell (col, buffer row) equals value
.macro x_at col, brow, value, id
    li a0, \col
    li a1, \brow
    call x_cell
    t_eqi a0, \value, \id
.endm

;----- x_none first, n, value, id: the n cells from first all equal value
.macro x_none first, n, value, id
    li a0, \first
    li a1, \n
    li a2, \value
    call x_count
    t_eqi a0, 0, \id
.endm

;----- x_cur col, row, id: id the cursor column, id + 1 its screen row
.macro x_cur col, row, id
    x_var txt__col, \col, \id
    x_var txt__row, \row, (\id) + 1
.endm

;----- x_goto col, row: txt_goto(col, row)
.macro x_goto col, row
    li a0, \col
    li a1, \row
    call txt_goto
.endm

;----- x_putc c: txt_putc(c)
.macro x_putc c
    li a0, \c
    call txt_putc
.endm

.global t_main
t_main:
    t_begin

    ; ----- not initialised (ids 1-4): zero .bss, cols = 0
    li a0, 0
    li a1, 2
    li a2, X_SENT
    call x_fill
    li t0, X_VREGS
    li t1, 5
    sw t1, TEXT_FIRST_ROW(t0)
    x_putc 'A'
    la a0, x_s_ab
    call txt_puts
    la a0, x_s_ab
    call txt_log
    li a0, -1
    call txt_print_dec
    call txt_clear
    x_goto 3, 3
    x_none 0, 2, X_SENT, 1                  ; the first cells keep the sentinel
    x_reg TEXT_FIRST_ROW, 5, 2
    x_var txt__cols, 0, 3
    x_var txt__row, 0, 4

    ; ----- COLS x ROWS (ids 10-33)
    x_size 0, 0, 80, 48, 10
    x_size 0, 1, 40, 24, 12
    x_size 0, 2, 20, 12, 14
    x_size 1, 0, 40, 24, 16
    x_size 1, 1, 20, 12, 18
    x_size 1, 2, 10, 6, 20
    x_size 2, 0, 60, 36, 22
    x_size 2, 1, 30, 18, 24
    x_size 2, 2, 15, 9, 26
    x_size 3, 0, 100, 60, 28
    x_size 3, 1, 50, 30, 30
    x_size 3, 2, 25, 15, 32

    ; ----- reserved glyph size (ids 40-43): after a valid init, size 3 -> off
    x_setup 1, 0
    li a0, 0
    li a1, X_COLS + 2
    li a2, X_SENT
    call x_fill
    li t0, X_VREGS
    li t1, 5
    sw t1, TEXT_FIRST_ROW(t0)
    x_setup 1, 3
    x_var txt__cols, 0, 40
    x_var txt__rows, 0, 41
    x_putc 'A'
    x_goto 1, 1
    x_putc 'B'
    x_putc 10
    x_none 0, X_COLS + 2, X_SENT, 42        ; no clear, no cell written
    x_reg TEXT_FIRST_ROW, 5, 43             ; register not written

    ; ----- txt_init (ids 50-56): clears X_CELLS cells only
    x_setup 1, 0
    x_goto 5, 6
    li a0, 0x0100
    call txt_attr
    li a0, 0
    li a1, X_CELLS + 1
    li a2, 0xFFFF
    call x_fill
    li t0, X_VREGS
    li t1, 7
    sw t1, TEXT_FIRST_ROW(t0)
    x_setup 1, 0
    x_none 0, X_CELLS, 0, 50
    x_none X_CELLS, 1, 0xFFFF, 51           ; the cell after the grid is kept
    x_reg TEXT_FIRST_ROW, 0, 52
    x_var txt__first, 0, 53
    x_cur 0, 0, 54
    x_var txt__attr, 0x0100, 56
    li a0, X_CELLS
    li a1, 1
    li a2, 0
    call x_fill

    ; ----- txt_attr, putc, wrap (ids 60-67)
    li a0, 0x2F41
    call txt_attr
    x_var txt__attr, 0x2F00, 60             ; bits 8-13 only
    x_putc 'A'
    x_at 0, 0, 0x2F41, 61
    x_var txt__col, 1, 62
    li a0, 0
    call txt_attr
    x_goto 38, 0
    x_putc 'x'
    x_putc 'y'
    x_putc 'z'
    x_at 38, 0, 'x', 63
    x_at 39, 0, 'y', 64
    x_at 0, 1, 'z', 65
    x_cur 1, 1, 66

    ; ----- \n, \r, tab (ids 70-79)
    x_goto 5, 2
    x_putc 10
    x_cur 0, 3, 70
    x_goto 5, 2
    x_putc 13
    x_cur 0, 2, 72
    x_goto 3, 0
    x_putc 9
    x_var txt__col, 8, 74
    x_putc 9
    x_var txt__col, 16, 75
    x_goto 0, 0
    x_putc 9
    x_var txt__col, 8, 76
    x_goto 36, 0                            ; tab to COLS wraps to the next row
    x_putc 9
    x_cur 0, 1, 77
    x_none X_COLS * 2, X_COLS, 0, 79        ; \n, \r write no cell (row 2)

    ; ----- backspace, ignored codes, Latin-1 (ids 80-91)
    x_goto 0, 4
    x_putc 'a'
    x_putc 'b'
    x_putc 8
    x_var txt__col, 1, 80
    x_at 1, 4, 'b', 81                      ; nothing erased
    x_putc 8
    x_putc 8
    x_cur 0, 4, 82                          ; stops at column 0
    x_at 0, 4, 'a', 84
    x_goto 0, 5
    x_putc 1
    x_putc 0x7F
    x_putc 0x9F
    x_putc 0
    x_cur 0, 5, 85
    x_none X_COLS * 5, X_COLS, 0, 87
    x_putc 0xE9
    x_at 0, 5, 0xE9, 88
    x_var txt__col, 1, 89
    x_putc 0xA0
    x_at 1, 5, 0xA0, 90
    x_putc 0x20
    x_at 2, 5, 0x20, 91

    ; ----- txt_goto clamps (ids 92-97)
    x_goto 100, 100
    x_cur X_COLS - 1, X_ROWS - 1, 92
    x_goto -1, 3                            ; signed: negative col -> 0
    x_cur 0, 3, 94
    x_goto 5, -1                            ; negative row -> 0
    x_cur 5, 0, 96

    ; ----- scroll (ids 100-125)
    call txt_clear
    x_none 0, X_CELLS, 0, 100
    ; row r gets X_COLS - 1 cells 'A' + r; rows 0-22 end with \n
    li s0, 0                                ; s0 = row
x_fill_rows:
    li s1, 0                                ; s1 = column
x_fill_row:
    addi a0, s0, 'A'
    call txt_putc
    addi s1, s1, 1
    li t0, X_COLS - 1
    bne s1, t0, x_fill_row
    addi s0, s0, 1
    li t0, X_ROWS
    beq s0, t0, x_fill_done
    x_putc 10
    j x_fill_rows
x_fill_done:
    x_cur X_COLS - 1, X_ROWS - 1, 101
    x_reg TEXT_FIRST_ROW, 0, 103
    x_putc 10                               ; one line more: scroll
    x_reg TEXT_FIRST_ROW, 1, 104
    x_var txt__first, 1, 105
    x_cur 0, X_ROWS - 1, 106
    x_none 0, X_COLS, 0, 108                ; buffer row 0 cleared
    ; buffer rows 1-23 kept: X_COLS - 1 cells 'A' + r, then 0
    li s0, 1
    li s2, 0                                ; s2 = mismatches
x_kept_row:
    li a0, X_COLS
    mul a0, a0, s0
    li a1, X_COLS - 1
    addi a2, s0, 'A'
    call x_count
    add s2, s2, a0
    li a0, X_COLS
    mul a0, a0, s0
    addi a0, a0, X_COLS - 1
    li a1, 1
    li a2, 0
    call x_count
    add s2, s2, a0
    addi s0, s0, 1
    li t0, X_ROWS
    bne s0, t0, x_kept_row
    t_eqi s2, 0, 109
    la a0, x_s_z
    call txt_puts
    x_at 0, 0, 'Z', 110                     ; last screen row = buffer row 0
    x_putc 10                               ; second scroll
    x_reg TEXT_FIRST_ROW, 2, 111
    x_none X_COLS, X_COLS, 0, 112           ; buffer row 1 cleared
    x_at 0, 0, 'Z', 113
    ; X_COLS cells: the wrap after the last one scrolls
    li s0, 0
x_wrap_row:
    x_putc 'w'
    addi s0, s0, 1
    li t0, X_COLS
    bne s0, t0, x_wrap_row
    x_reg TEXT_FIRST_ROW, 3, 114
    x_cur 0, X_ROWS - 1, 115
    x_none X_COLS * 2, X_COLS, 0, 117       ; buffer row 2 cleared
    x_none X_COLS, X_COLS, 'w', 118         ; buffer row 1 full of 'w'
    x_goto 0, 0                             ; screen row 0 = buffer row 3
    x_putc 'q'
    x_at 0, 3, 'q', 119
    ; 21 more scrolls: first = 24 mod 24 = 0
    x_goto 0, X_ROWS - 1
    li s0, 0
x_wrap_first:
    x_putc 10
    addi s0, s0, 1
    li t0, 21
    bne s0, t0, x_wrap_first
    x_reg TEXT_FIRST_ROW, 0, 120
    x_var txt__first, 0, 121
    ; txt_clear after scrolls
    x_goto 7, 7
    x_putc 10
    x_goto 3, X_ROWS - 1
    x_putc 10                               ; first = 1 again
    call txt_clear
    x_none 0, X_CELLS, 0, 122
    x_reg TEXT_FIRST_ROW, 0, 123
    x_cur 0, 0, 124

    ; ----- print, log, puts (ids 130-141)
    li a0, -1234
    call txt_print_dec
    la a0, x_s_m1234
    li a1, 0
    call x_text
    t_eqi a0, 0, 130
    x_var txt__col, 5, 131
    x_goto 0, 1
    li a0, 0xFFFFFFFF
    call txt_print_udec
    la a0, x_s_umax
    li a1, X_COLS
    call x_text
    t_eqi a0, 0, 132
    x_goto 0, 2
    li a0, 0xBEEF
    li a1, 6
    call txt_print_hex
    la a0, x_s_00beef
    li a1, X_COLS * 2
    call x_text
    t_eqi a0, 0, 133
    x_var txt__col, 6, 134
    x_goto 0, 3
    la a0, x_s_hi
    call txt_log
    la a0, x_s_hi
    li a1, X_COLS * 3
    call x_text
    t_eqi a0, 0, 135
    x_cur 0, 4, 136
    x_goto 0, 5
    la a0, x_s_tab
    call txt_puts
    x_at 0, 5, 'a', 138
    x_at 1, 5, 'b', 139
    x_at 8, 5, 'c', 140
    x_none X_COLS * 5 + 2, 6, 0, 141

    ; ----- t_call_keep (ids 200-293)
    li a0, 'k'
    t_call_keep txt_putc, 200
    la a0, x_s_ab
    t_call_keep txt_puts, 220
    li a0, 0x80000000
    t_call_keep txt_print_dec, 240
    li a0, 0xDEADBEEF
    li a1, 8
    t_call_keep txt_print_hex, 260
    t_call_keep txt_init, 280

    ; checks run: 4 + 24 + 4 + 7 + 8 + 10 + 12 + 6 + 26 + 12 + 5 * 14 = 183
    la t0, t_result
    lw t1, T_RUN(t0)
    t_eqi t1, 183, 400
    t_end

.include "text.s"
