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
; @brief    NATOGA32 boot ROM: screen routines (fill, logo, fade, text,
;           numbers, crash screen)
;
; Every routine only uses a0-a7 and t0-t6 (and sp, ra when it calls another).

;----- wait_vblank: sleep until the next vblank event (clobbers a0, a1)

wait_vblank:
    li a0, WAITKEY_VBLANK
    sleep.t a0, zero
    ret

;----- fill_rows(a0 = colour, a1 = first row, a2 = row count)

fill_rows:
    slli t0, a0, 16
    or t0, t0, a0                       ; two pixels per word
    li t1, VIDEO_ROW_BYTES
    mul t2, a1, t1
    li t3, VIDEO_RAM
    add t2, t2, t3                      ; first word
    mul t4, a2, t1
    add t4, t4, t2                      ; end (a row is 80 x 16 bytes)
fill_rows_loop:
    sw t0, 0(t2)
    sw t0, 4(t2)
    sw t0, 8(t2)
    sw t0, 12(t2)
    addi t2, t2, 16
    bltu t2, t4, fill_rows_loop
    ret

;----- build_fade_table(a0 = step 1..15)
; level v colour: R5 = 1 + 30*v*s/225, G6 = 2 + 61*v*s/225, B5 = 3 + 28*v*s/225
; then the pair table: for each logo byte, left pixel (high nibble) in the low
; halfword, right pixel (low nibble) in the high halfword

build_fade_table:
    li t0, 0                            ; v * s
    li t1, FADE_TABLE
    addi t2, t1, 32                     ; end of the 16 halfwords
    li t3, 225
fade_level_loop:
    li t4, 30
    mul t4, t4, t0
    divu t4, t4, t3
    addi t4, t4, 1
    slli t5, t4, 11                     ; R5

    li t4, 61
    mul t4, t4, t0
    divu t4, t4, t3
    addi t4, t4, 2
    slli t4, t4, 5
    or t5, t5, t4                       ; G6

    li t4, 28
    mul t4, t4, t0
    divu t4, t4, t3
    addi t4, t4, 3
    or t5, t5, t4                       ; B5

    sh t5, 0(t1)
    add t0, t0, a0
    addi t1, t1, 2
    bne t1, t2, fade_level_loop

    li t0, 0                            ; logo byte value
    li t1, FADE_TABLE
    li t2, PAIR_TABLE
    li t3, 256
fade_pair_loop:
    srli t4, t0, 4
    slli t4, t4, 1
    add t4, t4, t1
    lhu t4, 0(t4)                       ; left pixel
    andi t5, t0, 15
    slli t5, t5, 1
    add t5, t5, t1
    lhu t5, 0(t5)                       ; right pixel
    slli t5, t5, 16
    or t4, t4, t5
    sw t4, 0(t2)
    addi t2, t2, 4
    addi t0, t0, 1
    bne t0, t3, fade_pair_loop
    ret

;----- draw_logo(a0 = first row, a1 = row count, not 0): draw rows of the logo
; at (40, 60) with the current pair table. The whole logo takes more than one
; frame, so the splash draws it in two parts

draw_logo:
    mv a3, a1                           ; rows left
    li t0, VIDEO_ROW_BYTES
    mul t0, t0, a0
    li a1, LOGO_DEST
    add a1, a1, t0                      ; destination
    li t0, LOGO_ROW_BYTES
    mul t0, t0, a0
    la a0, logo
    add a0, a0, t0                      ; source
    li a2, PAIR_TABLE
draw_logo_row:
    addi a4, a0, LOGO_ROW_BYTES         ; end of the source row
draw_logo_loop:
    lbu t0, 0(a0)
    lbu t1, 1(a0)
    slli t0, t0, 2
    slli t1, t1, 2
    add t0, t0, a2
    add t1, t1, a2
    lw t0, 0(t0)
    lw t1, 0(t1)
    sw t0, 0(a1)
    sw t1, 4(a1)
    addi a0, a0, 2
    addi a1, a1, 8
    bne a0, a4, draw_logo_loop

    addi a1, a1, 160                    ; 1280 - 560 * 2
    addi a3, a3, -1
    bnez a3, draw_logo_row
    ret

;----- splash_step(a0 = splash frame, from 1): logo fade-in (14 3.2)
; frames 1-90: step s = (frame - 1) / 6 + 1 of 15 (FADE_FRAMES = 6); the first
; frame of a step builds its table and draws the top of the logo, the second
; the bottom, the other four nothing. Nothing to do after frame 90 (FADE_END)

splash_step:
    li t0, FADE_END
    bgtu a0, t0, splash_step_done
    addi sp, sp, -16
    sw ra, 12(sp)
    addi a0, a0, -1
    li t0, FADE_FRAMES
    divu t1, a0, t0                     ; step - 1
    remu t2, a0, t0                     ; frame in the step
    beqz t2, splash_step_top
    li t0, 1
    bne t2, t0, splash_step_end
    li a0, LOGO_TOP_ROWS
    li a1, LOGO_BOTTOM_ROWS
    call draw_logo
    j splash_step_end
splash_step_top:
    addi a0, t1, 1
    call build_fade_table
    li a0, 0
    li a1, LOGO_TOP_ROWS
    call draw_logo
splash_step_end:
    lw ra, 12(sp)
    addi sp, sp, 16
splash_step_done:
    ret

;----- jingle_start: copy the jingle to Audio RAM offset 0 with DMA channel 3,
; then play it on player 0 from order 0 (14 3.2). Called in M, before any
; game code runs, so channel 3 is idle. Uses a0-a6, t0, t1

jingle_start:
    addi sp, sp, -16
    sw ra, 12(sp)
    li a0, DMA_MEM_REGS
    lw a1, ROM_HDR_JINGLE(zero)         ; the track, word aligned in the ROM
    li a2, 0
    li a3, MMAP_AUDIO_RAM
    lw a4, TRACK_LENGTH(a1)
    li a5, DMA_CTL_START
    li a6, HW_DMA3
    call dma_run
    li t0, AUDIO_REGS + AUDIO_PLAYER_BASE
    sw zero, PLAY_TRACK(t0)
    sw zero, PLAY_ORDER(t0)
    li t1, PLAY_CTL_PLAY
    sw t1, PLAY_CTL(t0)
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

;----- jingle_stop: stop player 0 (harmless if the track has ended); its
; voices are cut and freed (14 3.2, 3.3). Uses t0, t1

jingle_stop:
    li t0, AUDIO_REGS + AUDIO_PLAYER_BASE
    li t1, PLAY_CTL_STOP
    sw t1, PLAY_CTL(t0)
    ret

;----- jingle_clear: stop the jingle, then clear the Audio RAM bytes it used,
; from the zero block, in 4 KiB steps with DMA channel 3 (14 3.1 step 10, 3.2).
; Uses a0-a6, t0, t1; keeps s6, s7

jingle_clear:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s6, 8(sp)
    sw s7, 4(sp)
    call jingle_stop
    lw t0, ROM_HDR_JINGLE(zero)
    lw s7, TRACK_LENGTH(t0)             ; s7 = bytes left to clear
    li s6, MMAP_AUDIO_RAM               ; s6 = next destination
    li a0, DMA_MEM_REGS
    li a1, ROMRAM_ZERO
    li a2, 0
    li a4, ROMRAM_ZERO_SIZE
    li a5, DMA_CTL_START
    li a6, HW_DMA3
jingle_clear_loop:
    blez s7, jingle_clear_done
    mv a3, s6
    call dma_run
    li a0, DMA_MEM_REGS                 ; dma_run returns its error code in a0
    li t0, ROMRAM_ZERO_SIZE
    add s6, s6, t0
    sub s7, s7, t0
    j jingle_clear_loop
jingle_clear_done:
    lw ra, 12(sp)
    lw s6, 8(sp)
    lw s7, 4(sp)
    addi sp, sp, 16
    ret

;----- draw_stop_screen(a0 = STOP_*, a1 = device error code): the jingle is
; stopped, the splash is cleared, then line 1 at (48, 310) and PRESS RESET at
; (48, 330) (14 3.3)

draw_stop_screen:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw a0, 8(sp)
    sw a1, 4(sp)

    call jingle_stop

    li a0, COLOR_BACKGROUND
    li a1, 0
    li a2, VIDEO_MODE0_H
    call fill_rows

    ; line 1: the message of the case, "CARTRIDGE ERROR nn" for the device
    lw t0, 8(sp)
    slli t0, t0, 2
    la t1, stop_messages
    add t0, t0, t1
    lw a0, 0(t0)
    li t0, STOP_DEVICE
    lw t1, 8(sp)
    bne t1, t0, draw_stop_line1
    li a1, LINE_BUFFER
    call str_copy
    mv a1, a0
    lw a0, 4(sp)
    li a2, 2
    call to_dec
    li a0, LINE_BUFFER
draw_stop_line1:
    li a1, STOP_TEXT_X
    li a2, STOP_LINE1_Y
    li a3, COLOR_MESSAGE
    call draw_text

    ; line 2, except on the insert screen, which says it in line 1
    lw t0, 8(sp)
    li t1, STOP_INSERT
    beq t0, t1, draw_stop_done
    la a0, msg_press_reset
    li a1, STOP_TEXT_X
    li a2, STOP_LINE2_Y
    li a3, COLOR_MESSAGE
    call draw_text

draw_stop_done:
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

.align 4
stop_messages:                          ; indexed by STOP_*
    .word 0, msg_insert, msg_cart_error, msg_old_rom, msg_bad_rscv, msg_no_rscv

msg_insert:
    .string "INSERT A CARTRIDGE AND PRESS RESET"
msg_cart_error:
    .string "CARTRIDGE ERROR "
msg_old_rom:
    .string "THIS GAME NEEDS A NEWER BOOT ROM"
msg_bad_rscv:
    .string "BAD GAME PROGRAM"
msg_no_rscv:
    .string "NO GAME PROGRAM"
msg_press_reset:
    .string "PRESS RESET"

.align 4

;----- draw_text(a0 = string, a1 = x, a2 = y, a3 = colour)
; Latin-1 text, font 8x8 scaled x2, only the set pixels are drawn
; (x must be even so that two pixels fit a word)

draw_text:
    slli t6, a3, 16
    or t6, t6, a3                       ; two pixels per word
    li t0, VIDEO_ROW_BYTES
    mul a2, a2, t0
    slli a1, a1, 1
    add a1, a1, a2
    li t0, VIDEO_RAM
    add a1, a1, t0                      ; top-left of the current glyph
    la a4, font
draw_text_char:
    lbu t0, 0(a0)
    beqz t0, draw_text_done
    slli t0, t0, 3                      ; the font has a glyph for each of the 256 codes
    add t0, t0, a4                      ; glyph
    mv t1, a1                           ; destination row
    addi t2, t0, 8                      ; end of the glyph
draw_text_row:
    lbu t3, 0(t0)                       ; bit 0 = leftmost pixel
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
    addi t1, t1, VIDEO_ROW_BYTES        ; two framebuffer rows
    addi t1, t1, VIDEO_ROW_BYTES
    bne t0, t2, draw_text_row
    addi a0, a0, 1
    addi a1, a1, 32                     ; 16 pixels
    j draw_text_char
draw_text_done:
    ret

;----- draw_text_small(a0 = string, a1 = x, a2 = y, a3 = colour)
; Latin-1 text, font 8x8 at its own size, only the set pixels are drawn

draw_text_small:
    li t0, VIDEO_ROW_BYTES
    mul a2, a2, t0
    slli a1, a1, 1
    add a1, a1, a2
    li t0, VIDEO_RAM
    add a1, a1, t0                      ; top-left of the current glyph
    la a4, font
draw_small_char:
    lbu t0, 0(a0)
    beqz t0, draw_small_done
    slli t0, t0, 3
    add t0, t0, a4                      ; glyph
    mv t1, a1                           ; destination row
    addi t2, t0, 8                      ; end of the glyph
draw_small_row:
    lbu t3, 0(t0)                       ; bit 0 = leftmost pixel
    mv t4, t1
draw_small_pixel:
    andi t5, t3, 1
    beqz t5, draw_small_next
    sh a3, 0(t4)
draw_small_next:
    srli t3, t3, 1
    addi t4, t4, 2
    bnez t3, draw_small_pixel
    addi t0, t0, 1
    addi t1, t1, VIDEO_ROW_BYTES
    bne t0, t2, draw_small_row
    addi a0, a0, 1
    addi a1, a1, 16                     ; 8 pixels
    j draw_small_char
draw_small_done:
    ret

;----- str_copy(a0 = string, a1 = destination): copy with the NUL
; returns a0 = address of the NUL in the destination

str_copy:
    lbu t0, 0(a0)
    sb t0, 0(a1)
    beqz t0, str_copy_done
    addi a0, a0, 1
    addi a1, a1, 1
    j str_copy
str_copy_done:
    mv a0, a1
    ret

;----- to_hex(a0 = value, a1 = destination): 8 hex digits and a NUL
; returns a0 = address of the NUL

to_hex:
    addi t2, a1, 8
    li t3, 10
to_hex_loop:
    srli t4, a0, 28
    slli a0, a0, 4
    addi t5, t4, '0'
    blt t4, t3, to_hex_store
    addi t5, t4, 'A' - 10
to_hex_store:
    sb t5, 0(a1)
    addi a1, a1, 1
    bne a1, t2, to_hex_loop
    sb zero, 0(a1)
    mv a0, a1
    ret

;----- to_dec(a0 = value, a1 = destination, a2 = minimum digit count)
; unsigned decimal, zero-padded on the left, and a NUL
; returns a0 = address of the NUL

to_dec:
    li t3, 10
    mv t0, a0
    li t1, 0                            ; digit count
to_dec_count:
    divu t0, t0, t3
    addi t1, t1, 1
    bnez t0, to_dec_count
    bge t1, a2, to_dec_write
    mv t1, a2
to_dec_write:
    add a1, a1, t1
    sb zero, 0(a1)
    mv t2, a1
to_dec_digit:
    remu t4, a0, t3
    divu a0, a0, t3
    addi t4, t4, '0'
    addi t2, t2, -1
    sb t4, 0(t2)
    addi t1, t1, -1
    bnez t1, to_dec_digit
    mv a0, a1
    ret

;----- build_version_text: "ROM <major>.<minor> <name>" at VERSION_TEXT
; from the ROM header (14 3.14); calls str_copy and to_dec

build_version_text:
    addi sp, sp, -16
    sw ra, 12(sp)
    la a0, msg_rom
    li a1, VERSION_TEXT
    call str_copy
    mv a1, a0
    lhu a0, ROM_HDR_VERSION_MAJOR(zero)
    li a2, 1
    call to_dec
    li t0, '.'
    sb t0, 0(a0)
    addi a1, a0, 1
    lhu a0, ROM_HDR_VERSION_MINOR(zero)
    li a2, 1
    call to_dec
    li t0, ' '
    sb t0, 0(a0)
    addi t0, a0, 1
    li t2, ROM_HDR_NAME                 ; the name: up to 32 bytes, stops at a 0
    addi t3, t2, ROM_HDR_NAME_SIZE
build_version_name:
    lbu t1, 0(t2)
    beqz t1, build_version_end
    sb t1, 0(t0)
    addi t0, t0, 1
    addi t2, t2, 1
    bne t2, t3, build_version_name
build_version_end:
    sb zero, 0(t0)
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

msg_rom:
    .string "ROM "

.align 4

;----- draw_crash_screen: red screen and the 7 lines of CRASH_SAVE (14 3.8)
;   SYSTEM ERROR / CAUSE  nn  <NAME> / THREAD n / PC / ADDR / RA / SP

draw_crash_screen:
    addi sp, sp, -16
    sw ra, 12(sp)

    li a0, COLOR_ERROR
    li a1, 0
    li a2, VIDEO_MODE0_H
    call fill_rows

    la a0, msg_system_error
    li a1, 0
    call draw_crash_line

    ; CAUSE  nn  <NAME>
    la a0, msg_crash_cause
    li a1, LINE_BUFFER
    call str_copy
    mv a1, a0
    li t0, CRASH_SAVE
    lw a0, CRASH_CAUSE(t0)
    li a2, 2
    call to_dec
    li t0, ' '
    sb t0, 0(a0)
    sb t0, 1(a0)
    addi a1, a0, 2
    li t0, CRASH_SAVE
    lw a0, CRASH_NAME(t0)
    call str_copy
    li a0, LINE_BUFFER
    li a1, 1
    call draw_crash_line

    ; THREAD n
    la a0, msg_crash_thread
    li a1, LINE_BUFFER
    call str_copy
    mv a1, a0
    li t0, CRASH_SAVE
    lw a0, CRASH_THREAD(t0)
    li a2, 1
    call to_dec
    li a0, LINE_BUFFER
    li a1, 2
    call draw_crash_line

    la a0, msg_crash_pc
    li t0, CRASH_SAVE
    lw a1, CRASH_PC(t0)
    li a2, 3
    call draw_crash_hex
    la a0, msg_crash_addr
    li t0, CRASH_SAVE
    lw a1, CRASH_ADDR(t0)
    li a2, 4
    call draw_crash_hex
    la a0, msg_crash_ra
    li t0, CRASH_SAVE
    lw a1, CRASH_RA(t0)
    li a2, 5
    call draw_crash_hex
    la a0, msg_crash_sp
    li t0, CRASH_SAVE
    lw a1, CRASH_SP(t0)
    li a2, 6
    call draw_crash_hex

    lw ra, 12(sp)
    addi sp, sp, 16
    ret

;----- draw_crash_hex(a0 = label, a1 = value, a2 = line): label then 8 hex digits

draw_crash_hex:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw a1, 8(sp)
    sw a2, 4(sp)
    li a1, LINE_BUFFER
    call str_copy
    mv a1, a0
    lw a0, 8(sp)
    call to_hex
    li a0, LINE_BUFFER
    lw a1, 4(sp)
    lw ra, 12(sp)
    addi sp, sp, 16
    j draw_crash_line

;----- draw_crash_line(a0 = string, a1 = line): white text at (16, 16 + 20 * line)

draw_crash_line:
    li t0, CRASH_LINE_STEP
    mul a2, a1, t0
    addi a2, a2, CRASH_TEXT_Y
    li a1, CRASH_TEXT_X
    li a3, COLOR_WHITE
    j draw_text

msg_system_error:
    .string "SYSTEM ERROR"
msg_crash_cause:
    .string "CAUSE  "
msg_crash_thread:
    .string "THREAD "
msg_crash_pc:
    .string "PC     "
msg_crash_addr:
    .string "ADDR   "
msg_crash_ra:
    .string "RA     "
msg_crash_sp:
    .string "SP     "
