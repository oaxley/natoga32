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
; @brief    Audio test ROM: plays the first ATRK asset of the cartridge (10)
;
; Run it in place of the boot ROM:  vchost --rombios audio.sys music.n32
;
; - finds the first ATRK asset in the cartridge index, copies it into Audio RAM
;   at offset 0 with DMA channel 0 (without the 8-byte asset header) and plays
;   it on player 0;
; - claims FM voice 7 for itself: keys 1-8 of the number row play C-4 to C-5
;   on it while they are held (key positions, so any keyboard layout works);
; - the FM voice sends to the echo: E turns the echo output on and off
;   (the voices of a player cannot send to the echo, only the program's);
; - SPACE pauses and resumes, ENTER plays the track again from order 0,
;   M mutes the sample voices (the music) to hear the FM voice alone;
; - each frame, the player and chip registers in hex.
;
; Audio RAM: track at 0x0_0000, echo buffer at 0xE_0000 (64 KiB), FM patch at
; 0xF_0000. A track larger than 0xE_0000 bytes is refused.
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
.equ VALUES,            MMAP_HEAP + 16  ; one word per line of the value table

.equ COLOR_BACKGROUND,  0x0843
.equ COLOR_LABEL,       0xCE5A
.equ COLOR_VALUE,       0xFFFF
.equ COLOR_HELP,        0x07E0
.equ COLOR_ERROR,       0xF800

.equ LABEL_X,           8
.equ VALUE_X,           240
.equ VALUE_WIDTH,       128             ; 8 glyphs of 16 pixels
.equ LINE_STEP,         20
.equ FIRST_LINE_Y,      8
.equ HELP_Y,            290
.equ MESSAGE_Y,         8

; Audio RAM layout (offsets)
.equ TRACK_OFFSET,      0x00000
.equ ECHO_BUF_OFFSET,   0xE0000
.equ ECHO_BUF_LENGTH,   0x10000         ; 16,384 frames, about 0.34 s
.equ PATCH_OFFSET,      0xF0000
.equ TRACK_MAX,         0xE0000

.equ ECHO_FB_VALUE,     80              ; feedback 80 / 128
.equ ECHO_WET_VALUE,    160             ; wet 160 / 256

.equ FM_VOICE,          7
.equ FM_MASK,           0x80            ; 1 << FM_VOICE
.equ PLAY_VOLUME_SUM,   340             ; PLAY_VOLUME = 340 / channels: 85 for 4, 56 for 6, 42 for 8;
                                        ; a 4-channel MOD at 85 cannot clip, more channels get less each
.equ TRACK_FM_CHANNELS, 6               ; N32T header: FM channels, then sample channels (bytes)
.equ TRACK_SAMPLE_CHANNELS, 7
.equ FM_VOLUME_VALUE,   40              ; 0-64: room for the music
.equ NO_NOTE,           0xFF

.equ ATRK_TYPE,         0x4B525441      ; "ATRK" read as a little-endian word
.equ INDX_FIRST,        MMAP_CART_HEADER + 0x50
.equ INDX_ENTRY_SIZE,   16

; key positions (USB HID usage ids)
.equ HID_E,             8
.equ HID_M,             16
.equ HID_ENTER,         40
.equ HID_SPACE,         44

; register offsets used with a base register (n32asm takes names, not expressions, as offsets)
.equ P0_TRACK,          AUDIO_PLAYER_BASE + PLAY_TRACK
.equ P0_ORDER,          AUDIO_PLAYER_BASE + PLAY_ORDER
.equ P0_CTL,            AUDIO_PLAYER_BASE + PLAY_CTL
.equ P0_STATUS,         AUDIO_PLAYER_BASE + PLAY_STATUS
.equ P0_VOLUME,         AUDIO_PLAYER_BASE + PLAY_VOLUME
.equ P0_TEMPO,          AUDIO_PLAYER_BASE + PLAY_TEMPO
.equ P0_MARKER,         AUDIO_PLAYER_BASE + PLAY_MARKER
.equ P0_VOICES,         AUDIO_PLAYER_BASE + PLAY_VOICES
.equ FM_INSTR,          AUDIO_VOICE_BASE + FM_VOICE * AUDIO_VOICE_SIZE + VOICE_INSTR
.equ FM_NOTE,           AUDIO_VOICE_BASE + FM_VOICE * AUDIO_VOICE_SIZE + VOICE_NOTE
.equ FM_VOLUME,         AUDIO_VOICE_BASE + FM_VOICE * AUDIO_VOICE_SIZE + VOICE_VOLUME
.equ FM_FLAGS,          AUDIO_VOICE_BASE + FM_VOICE * AUDIO_VOICE_SIZE + VOICE_FLAGS
.equ FM_KEY,            AUDIO_VOICE_BASE + FM_VOICE * AUDIO_VOICE_SIZE + VOICE_KEY
.equ FM_STATUS,         AUDIO_VOICE_BASE + FM_VOICE * AUDIO_VOICE_SIZE + VOICE_STATUS
.equ DMA0_SRC,          DMA_CH_BASE + DMA_SRC
.equ DMA0_SRC_OFFSET,   DMA_CH_BASE + DMA_SRC_OFFSET
.equ DMA0_DST,          DMA_CH_BASE + DMA_DST
.equ DMA0_LEN,          DMA_CH_BASE + DMA_LEN
.equ DMA0_CTL,          DMA_CH_BASE + DMA_CTL
.equ DMA0_STATUS,       DMA_CH_BASE + DMA_STATUS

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

    li s0, IO_BASE + IO_SLOT_AUDIO * IO_SLOT_SIZE       ; audio registers
    li s1, IO_BASE + IO_SLOT_INPUTS * IO_SLOT_SIZE      ; input registers

    ; a valid cartridge
    li t0, IO_BASE + IO_SLOT_CARTRIDGE * IO_SLOT_SIZE
    lw t1, CART_STATUS(t0)
    andi t1, t1, CART_STATUS_VALID
    la a0, msg_no_cart
    beqz t1, fatal

    ; the first ATRK asset of the index: s2 = asset id, s3 = track length
    lw t1, CART_INDX_COUNT(t0)
    li t2, INDX_FIRST
    li s2, 0
    li t4, ATRK_TYPE
find_track:
    la a0, msg_no_track
    beq s2, t1, fatal
    lw t3, 0(t2)
    beq t3, t4, found_track
    addi t2, t2, INDX_ENTRY_SIZE
    addi s2, s2, 1
    j find_track
found_track:
    lw s3, 12(t2)                       ; chunk data length, asset header included
    addi s3, s3, -8
    la a0, msg_too_short
    blez s3, fatal
    li t0, TRACK_MAX
    la a0, msg_too_large
    bltu t0, s3, fatal

    ; copy it into Audio RAM with DMA channel 0, skipping the asset header
    li s4, IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE
    sw s2, DMA0_SRC(s4)
    li t0, 8
    sw t0, DMA0_SRC_OFFSET(s4)
    li t0, MMAP_AUDIO_RAM + TRACK_OFFSET
    sw t0, DMA0_DST(s4)
    sw s3, DMA0_LEN(s4)
    li t0, DMA_CTL_START
    sw t0, DMA0_CTL(s4)
wait_copy:
    lw t0, DMA0_STATUS(s4)
    andi t1, t0, DMA_STATUS_BUSY
    beqz t1, copied
    li a0, HW_DMA0
    sleep.t a0, zero
    j wait_copy
copied:
    srli t0, t0, DMA_STATUS_ERROR_SHIFT
    andi t0, t0, 0xFF
    la a0, msg_dma
    bnez t0, fatal

    ; the FM patch, word by word from the ROM
    la t0, fm_patch
    la t1, fm_patch_end
    li t2, MMAP_AUDIO_RAM + PATCH_OFFSET
copy_patch:
    lw t3, 0(t0)
    sw t3, 0(t2)
    addi t0, t0, 4
    addi t2, t2, 4
    bltu t0, t1, copy_patch

    ; FM voice 7: ours, with the patch and the echo send
    li t0, FM_MASK
    sw t0, AUDIO_CLAIM(s0)
    li t0, PATCH_OFFSET
    sw t0, FM_INSTR(s0)
    li t0, FM_VOLUME_VALUE
    sw t0, FM_VOLUME(s0)
    li t0, 1
    sw t0, FM_FLAGS(s0)

    ; the echo runs, its output muted until E is pressed
    li t0, ECHO_BUF_OFFSET
    sw t0, ECHO_OFFSET(s0)
    li t0, ECHO_BUF_LENGTH
    sw t0, ECHO_LENGTH(s0)
    li t0, ECHO_FB_VALUE
    sw t0, ECHO_FEEDBACK(s0)
    li t0, ECHO_WET_VALUE
    sw t0, ECHO_WET(s0)
    li t0, AUDIO_MUTE_ECHO
    sw t0, AUDIO_MUTE(s0)

    ; play from order 0, at 340 / channels: with the soft pan, a side of a 4-channel MOD gets 2 full and
    ; 2 half channels, so 85 cannot clip; 8 channels get half of that, as in a MOD tracker
    li t0, MMAP_AUDIO_RAM + TRACK_OFFSET
    lbu t1, TRACK_FM_CHANNELS(t0)
    lbu t2, TRACK_SAMPLE_CHANNELS(t0)
    add t1, t1, t2                      ; at least 1: the player refuses a track with no channel
    li t0, PLAY_VOLUME_SUM
    bnez t1, set_volume
    li t1, 1
set_volume:
    divu t0, t0, t1
    sw t0, P0_VOLUME(s0)
    li t0, TRACK_OFFSET
    sw t0, P0_TRACK(s0)
    call play_from_start

    ; help lines
    la a0, help_1
    li a1, LABEL_X
    li a2, HELP_Y
    li a3, COLOR_HELP
    call draw_text
    la a0, help_2
    li a1, LABEL_X
    li a2, HELP_Y + LINE_STEP
    li a3, COLOR_HELP
    call draw_text
    la a0, help_3
    li a1, LABEL_X
    li a2, HELP_Y + 2 * LINE_STEP
    li a3, COLOR_HELP
    call draw_text
    la a0, help_4
    li a1, LABEL_X
    li a2, HELP_Y + 3 * LINE_STEP
    li a3, COLOR_HELP
    call draw_text

    li s5, NO_NOTE                      ; FM key held at the previous frame (0-7)
    li s6, 0                            ; keys held at the previous frame: bit 0 E, 1 M, 2 ENTER, 3 SPACE

main_loop:
    li a0, HW_VBLANK
    sleep.t a0, zero

    ; held keys this frame: s7 = new presses of E, M, ENTER, SPACE
    lw t0, KEY_HELD0(s1)
    lw t1, KEY_HELD1(s1)
    li t2, 0
    srli t3, t0, HID_E
    andi t3, t3, 1
    or t2, t2, t3
    srli t3, t0, HID_M
    andi t3, t3, 1
    slli t3, t3, 1
    or t2, t2, t3
    srli t3, t1, HID_ENTER - 32
    andi t3, t3, 1
    slli t3, t3, 2
    or t2, t2, t3
    srli t3, t1, HID_SPACE - 32
    andi t3, t3, 1
    slli t3, t3, 3
    or t2, t2, t3
    not t3, s6
    and s7, t2, t3
    mv s6, t2

    ; E: echo output on / off
    andi t2, s7, 1
    beqz t2, key_m
    lw t2, AUDIO_MUTE(s0)
    xori t2, t2, AUDIO_MUTE_ECHO
    sw t2, AUDIO_MUTE(s0)
key_m:
    ; M: sample voices (the music) muted / heard
    andi t2, s7, 2
    beqz t2, key_enter
    lw t2, AUDIO_MUTE(s0)
    xori t2, t2, AUDIO_MUTE_SAMPLE
    sw t2, AUDIO_MUTE(s0)
key_enter:
    ; ENTER: play again from order 0
    andi t2, s7, 4
    beqz t2, key_space
    call play_from_start
key_space:
    ; SPACE: pause a playing track, resume a paused one, play a stopped one
    andi t2, s7, 8
    beqz t2, fm_keys
    lw t2, P0_STATUS(s0)
    andi t2, t2, 3
    li t3, 1
    beq t2, t3, space_pause
    li t3, 2
    beq t2, t3, space_resume
    call play_from_start
    j fm_keys
space_pause:
    li t2, PLAY_CTL_PAUSE
    sw t2, P0_CTL(s0)
    j fm_keys
space_resume:
    li t2, PLAY_CTL_RESUME
    sw t2, P0_CTL(s0)

    ; keys 1-8 (positions 30-37): the lowest one held plays on FM voice 7
fm_keys:
    lw t0, KEY_HELD0(s1)
    lw t1, KEY_HELD1(s1)
    srli t0, t0, 30
    slli t1, t1, 2
    or t0, t0, t1
    andi t0, t0, 0xFF                   ; bit k = key k + 1 held
    li t1, NO_NOTE
    beqz t0, fm_pick_done
    li t1, 0
fm_pick:
    andi t2, t0, 1
    bnez t2, fm_pick_done
    srli t0, t0, 1
    addi t1, t1, 1
    j fm_pick
fm_pick_done:
    beq t1, s5, show                    ; no change
    mv s5, t1
    li t2, NO_NOTE
    bne t1, t2, fm_note_on
    li t2, VOICE_KEY_OFF
    sw t2, FM_KEY(s0)
    j show
fm_note_on:
    la t2, fm_notes
    add t2, t2, t1
    lbu t2, 0(t2)
    sw t2, FM_NOTE(s0)
    li t2, VOICE_KEY_ON
    sw t2, FM_KEY(s0)

    ; the values of the table, then one line each: label, value in hex
show:
    li t0, VALUES
    lw t1, P0_STATUS(s0)
    sw t1, 0(t0)
    srli t2, t1, 16
    andi t2, t2, 0xFF
    sw t2, 4(t0)                        ; order
    srli t2, t1, 24
    sw t2, 8(t0)                        ; row
    lw t1, P0_TEMPO(s0)
    sw t1, 12(t0)
    lw t1, P0_MARKER(s0)
    sw t1, 16(t0)
    lw t1, P0_VOICES(s0)
    sw t1, 20(t0)
    lw t1, AUDIO_ERROR(s0)
    sw t1, 24(t0)
    lw t1, AUDIO_MUTE(s0)
    sw t1, 28(t0)
    lw t1, FM_STATUS(s0)
    sw t1, 32(t0)
    sw s2, 36(t0)                       ; asset id
    sw s3, 40(t0)                       ; track length

    la s8, labels
    la s9, labels_end
    li s10, VALUES
    li s11, FIRST_LINE_Y
show_loop:
    lw a0, 0(s8)
    li a1, LABEL_X
    mv a2, s11
    li a3, COLOR_LABEL
    call draw_text

    li a0, COLOR_BACKGROUND
    li a1, VALUE_X
    mv a2, s11
    li a3, VALUE_WIDTH
    li a4, 16
    call fill_rect

    lw a0, 0(s10)
    call to_hex
    li a0, HEX_BUFFER
    li a1, VALUE_X
    mv a2, s11
    li a3, COLOR_VALUE
    call draw_text

    addi s8, s8, 4
    addi s10, s10, 4
    addi s11, s11, LINE_STEP
    bne s8, s9, show_loop
    j main_loop

;----- play_from_start: player 0 plays its track from order 0 (uses t0)

play_from_start:
    sw zero, P0_ORDER(s0)
    li t0, PLAY_CTL_PLAY
    sw t0, P0_CTL(s0)
    ret

;----- fatal(a0 = message): the message in red, then idle forever

fatal:
    li a1, LABEL_X
    li a2, MESSAGE_Y
    li a3, COLOR_ERROR
    call draw_text
fatal_idle:
    li a0, HW_VBLANK
    sleep.t a0, zero
    j fatal_idle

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
; font8x8 glyphs 0x20-0x5F scaled x2, only the set pixels are drawn (x even)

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
    addi t0, t0, -0x20
    slli t0, t0, 3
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

; FM patch N32F (10 3.7): an electric piano, algorithm 6 (2->1, 4->3; 1 and 3 out)
.align 2
fm_patch:
    .ascii "N32F"
    .byte 1                             ; version
    .byte 6                             ; algorithm
    .byte 5                             ; feedback on operator 4
    .byte 4, 2, 0                       ; LFO speed, vibrato depth, tremolo depth
    .byte 0, 0                          ; macro count, reserved
    ; waveform, MUL, DT, TL, AR, D1R, D2R, D1L, RR, KS, AM, reserved
    .byte 0, 1, 0, 12, 31,  6, 2, 4, 6, 1, 0, 0     ; operator 1: carrier
    .byte 0, 14, 0, 40, 31, 12, 4, 8, 8, 1, 0, 0    ; operator 2: bell modulator
    .byte 0, 1, 0, 16, 31,  4, 2, 3, 6, 1, 0, 0     ; operator 3: carrier
    .byte 0, 1, 0, 28, 31, 10, 3, 6, 8, 1, 0, 0     ; operator 4: body modulator, feedback
fm_patch_end:

; keys 1-8: C-4 D-4 E-4 F-4 G-4 A-4 B-4 C-5
fm_notes:
    .byte 48, 50, 52, 53, 55, 57, 59, 60

.align 2
labels:
    .word lbl_status
    .word lbl_order
    .word lbl_row
    .word lbl_tempo
    .word lbl_marker
    .word lbl_voices
    .word lbl_error
    .word lbl_mute
    .word lbl_fm
    .word lbl_asset
    .word lbl_length
labels_end:

lbl_status:     .string "PLAY STATUS"
lbl_order:      .string "ORDER"
lbl_row:        .string "ROW"
lbl_tempo:      .string "TEMPO"
lbl_marker:     .string "MARKER"
lbl_voices:     .string "PLAY VOICES"
lbl_error:      .string "AUDIO ERROR"
lbl_mute:       .string "AUDIO MUTE"
lbl_fm:         .string "FM VOICE 7"
lbl_asset:      .string "ASSET ID"
lbl_length:     .string "TRACK BYTES"

help_1:         .string "SPACE PAUSE/RESUME  ENTER RESTART"
help_2:         .string "1-8 FM NOTES C-4 TO C-5"
help_3:         .string "E ECHO ON FM NOTES  M MUTE MUSIC"
help_4:         .string "ESC QUIT"

msg_no_cart:    .string "NO VALID CARTRIDGE"
msg_no_track:   .string "NO ATRK ASSET IN THE CARTRIDGE"
msg_too_short:  .string "ATRK ASSET IS EMPTY"
msg_too_large:  .string "TRACK LARGER THAN 896 KIB"
msg_dma:        .string "DMA COPY FAILED"

.align 4
font:
    .incbin "font.raw"
