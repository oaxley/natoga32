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
;   M mutes the sample voices (the music and the sample effects);
; - sound effects on the program's voices, over the music, as a game plays
;   them: Q coin (arpeggio macro), W laser (pitch and TL macros), J jump (the
;   code slides the note), T explosion (noise, fades out at the release),
;   Y engine (looped, while held), U pan sweep, I wah (VOICE_SET while held);
; - each frame, the player and chip registers in hex.
;
; Audio RAM: track at 0x0_0000, echo buffer at 0xE_0000 (64 KiB), FM patch at
; 0xF_0000, sound effects from 0xF_0100. A track larger than 0xE_0000 bytes is
; refused.
;
; Routines use a0-a7 and t0-t6 (load_effects saves ra on the stack), so main
; keeps its state in s0-s11.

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
.equ HELP_Y,            250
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
.equ VOICE_MASK,        0x007000E0      ; ours: FM 5, 6, 7 and sample voices 20, 21, 22

; sound effects (keys Q W J T Y U I): their voices and where they sit in Audio RAM
.equ SFX_LASER_VOICE,   5               ; FM: laser (W), wah (I)
.equ SFX_COIN_VOICE,    6               ; FM: coin (Q), jump (J)
.equ SFX_BOOM_VOICE,    20              ; sample: explosion (T)
.equ SFX_ENGINE_VOICE,  21              ; sample: engine (Y)
.equ SFX_PAN_VOICE,     22              ; sample: pan sweep (U)
.equ SFX_COIN_OFFSET,   0xF0100         ; FM patches with their macros
.equ SFX_LASER_OFFSET,  0xF0200
.equ SFX_JUMP_OFFSET,   0xF0300
.equ SFX_WAH_OFFSET,    0xF0400
.equ SFX_BOOM_OFFSET,   0xF1000         ; samples: N32S header, then frames made at start, then macros
.equ SFX_ENGINE_OFFSET, 0xF4000
.equ SFX_PAN_OFFSET,    0xF5000
.equ N32S_FRAMES,       0x20            ; the frames follow the 32-byte N32S header
.equ BOOM_FRAMES,       8000            ; noise, 0.5 s at 16 kHz
.equ WAVE_FRAMES,       32              ; one cycle of a saw (engine) or a square (pan)
.equ LFSR_TAPS,         0xB400          ; 16-bit Galois LFSR, maximal length
; the group of each effect voice, as an absolute address: the groups past voice 15 are out of
; reach of a sw immediate from the start of the audio page
.equ AUDIO_REGS,        IO_BASE + IO_SLOT_AUDIO * IO_SLOT_SIZE
.equ V_LASER,           AUDIO_REGS + AUDIO_VOICE_BASE + SFX_LASER_VOICE * AUDIO_VOICE_SIZE
.equ V_COIN,            AUDIO_REGS + AUDIO_VOICE_BASE + SFX_COIN_VOICE * AUDIO_VOICE_SIZE
.equ V_BOOM,            AUDIO_REGS + AUDIO_VOICE_BASE + SFX_BOOM_VOICE * AUDIO_VOICE_SIZE
.equ V_ENGINE,          AUDIO_REGS + AUDIO_VOICE_BASE + SFX_ENGINE_VOICE * AUDIO_VOICE_SIZE
.equ V_PAN,             AUDIO_REGS + AUDIO_VOICE_BASE + SFX_PAN_VOICE * AUDIO_VOICE_SIZE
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
.equ HID_I,             12
.equ HID_Q,             20
.equ HID_J,             13
.equ HID_T,             23
.equ HID_U,             24
.equ HID_W,             26
.equ HID_Y,             28
.equ SFX_KEYS,          (1 << HID_Q) | (1 << HID_W) | (1 << HID_J) | (1 << HID_T) | (1 << HID_Y) | (1 << HID_U) | (1 << HID_I)
.equ SFX_FM_KEYS,       (1 << HID_Q) | (1 << HID_W) | (1 << HID_J) | (1 << HID_I)
.equ SFX_SAMPLE_MASK,   0x00700000      ; sample voices 20-22, given to a track of 13-16 sample channels
.equ COIN_NOTE,         72              ; C-6
.equ LASER_NOTE,        84              ; C-7
.equ EFFECT_NOTE,       48              ; C-4: the samples at their own rate
.equ JUMP_NOTE,         48              ; C-4, slid up by the code
.equ JUMP_FRAMES,       15
.equ JUMP_STEP,         8               ; fine tune per frame, 1/128 semitone
.equ PAN_STEP,          4               ; 0 -> 256 in 64 frames
.equ WAH_NOTE,          45              ; A-3
.equ WAH_STEP,          2               ; TL of operator 2, 0 <-> WAH_TL_MAX
.equ WAH_TL_MAX,        60
.equ WAH_SET_TL2,       0x13 << 24      ; VOICE_SET id: operator 2, field 3 (TL)
; the state of the code-driven effects, one word each
.equ SFX_STATE,         MMAP_HEAP + 128
.equ JUMP_LEFT,         0               ; frames of slide left, 0 = none
.equ JUMP_FINE,         4
.equ PAN_ON,            8               ; 1 while the pan sweeps
.equ PAN_VALUE,         12
.equ WAH_ON,            16              ; 1 while I is held
.equ WAH_TL,            20
.equ WAH_DIR,           24
.equ KEY_MASK,          28              ; the effect keys that play: SFX_KEYS, or SFX_FM_KEYS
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
    li sp, STACK_TOP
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

    ; the FM patch of keys 1-8, word by word from the ROM
    la a0, fm_patch
    la a1, fm_patch_end
    li a2, MMAP_AUDIO_RAM + PATCH_OFFSET
    call copy_words

    call load_effects

    ; our voices: FM 7 for keys 1-8, the others for the sound effects (claimed once, as a game does)
    li t0, VOICE_MASK
    sw t0, AUDIO_CLAIM(s0)
    li t0, V_BOOM
    li t1, SFX_BOOM_OFFSET
    sw t1, VOICE_INSTR(t0)
    li t0, V_ENGINE
    li t1, SFX_ENGINE_OFFSET
    sw t1, VOICE_INSTR(t0)
    li t0, V_PAN
    li t1, SFX_PAN_OFFSET
    sw t1, VOICE_INSTR(t0)

    ; FM voice 7: the patch and the echo send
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
    li t0, SFX_STATE
    li t1, SFX_KEYS
    sw t1, KEY_MASK(t0)
    la s4, help_5                       ; the help line of the sample effects
    call play_from_start

    ; a track of 13-16 sample channels needs our sample voices: give them up, play again, and the
    ; sample effects stay off (their keys do nothing)
    lw t0, P0_STATUS(s0)
    srli t0, t0, 8
    andi t0, t0, 0xFF
    li t1, AUDIO_ERR_VOICES
    bne t0, t1, played
    li t0, SFX_SAMPLE_MASK
    sw t0, AUDIO_RELEASE(s0)
    li t0, SFX_STATE
    li t1, SFX_FM_KEYS
    sw t1, KEY_MASK(t0)
    la s4, help_5_off
    call play_from_start
played:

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
    mv a0, s4
    li a1, LABEL_X
    li a2, HELP_Y + 4 * LINE_STEP
    li a3, COLOR_HELP
    la t0, help_5
    beq s4, t0, help_5_colour
    li a3, COLOR_ERROR
help_5_colour:
    call draw_text
    la a0, help_6
    li a1, LABEL_X
    li a2, HELP_Y + 5 * LINE_STEP
    li a3, COLOR_HELP
    call draw_text

    li s5, NO_NOTE                      ; FM key held at the previous frame (0-7)
    li s6, 0                            ; keys held at the previous frame: bit 0 E, 1 M, 2 ENTER, 3 SPACE
    li s4, 0                            ; effect keys held at the previous frame (SFX_KEYS bits)
    li t0, SFX_STATE
    sw zero, JUMP_LEFT(t0)
    sw zero, PAN_ON(t0)
    sw zero, WAH_ON(t0)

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
    call sfx_keys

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
    ; the voices sounding: bit v = voice v
    li t1, 0
    li t2, 0
    addi t3, s0, AUDIO_VOICE_BASE
show_sounding:
    lw t4, VOICE_STATUS(t3)
    andi t4, t4, 1
    sll t4, t4, t2
    or t1, t1, t4
    addi t3, t3, AUDIO_VOICE_SIZE
    addi t2, t2, 1
    li t4, 24
    bltu t2, t4, show_sounding
    sw t1, 44(t0)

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

;----- sfx_keys: the sound effects, from the keys pressed and released since the last frame (s4)

sfx_keys:
    lw t0, KEY_HELD0(s1)
    li t1, SFX_STATE
    lw t1, KEY_MASK(t1)
    and t0, t0, t1
    not t1, s4
    and t2, t0, t1                      ; t2 = pressed this frame
    not t1, t0
    and t3, s4, t1                      ; t3 = released this frame
    mv s4, t0

    ; Q: coin on FM 6 (a key on while it sounds starts it again)
    srli t4, t2, HID_Q
    andi t4, t4, 1
    beqz t4, sfx_w
    li t4, SFX_STATE
    sw zero, JUMP_LEFT(t4)              ; the coin takes FM 6 from a jump
    li t4, V_COIN
    li t5, SFX_COIN_OFFSET
    sw t5, VOICE_INSTR(t4)
    li t5, COIN_NOTE
    sw t5, VOICE_NOTE(t4)
    li t5, VOICE_KEY_ON
    sw t5, VOICE_KEY(t4)
sfx_w:
    ; W: laser on FM 5
    srli t4, t2, HID_W
    andi t4, t4, 1
    beqz t4, sfx_t
    li t4, SFX_STATE
    sw zero, WAH_ON(t4)                 ; the laser takes FM 5 from a wah
    li t4, V_LASER
    li t5, SFX_LASER_OFFSET
    sw t5, VOICE_INSTR(t4)
    li t5, LASER_NOTE
    sw t5, VOICE_NOTE(t4)
    li t5, VOICE_KEY_ON
    sw t5, VOICE_KEY(t4)
sfx_t:
    ; T: explosion on sample 20, key on at the press, key off at the release
    li t4, V_BOOM
    srli t5, t2, HID_T
    andi t5, t5, 1
    beqz t5, sfx_t_off
    li t5, EFFECT_NOTE
    sw t5, VOICE_NOTE(t4)
    li t5, VOICE_KEY_ON
    sw t5, VOICE_KEY(t4)
sfx_t_off:
    srli t5, t3, HID_T
    andi t5, t5, 1
    beqz t5, sfx_y
    li t5, VOICE_KEY_OFF
    sw t5, VOICE_KEY(t4)
sfx_y:
    ; Y: engine on sample 21, while held
    li t4, V_ENGINE
    srli t5, t2, HID_Y
    andi t5, t5, 1
    beqz t5, sfx_y_off
    li t5, EFFECT_NOTE
    sw t5, VOICE_NOTE(t4)
    li t5, VOICE_KEY_ON
    sw t5, VOICE_KEY(t4)
sfx_y_off:
    srli t5, t3, HID_Y
    andi t5, t5, 1
    beqz t5, sfx_j
    li t5, VOICE_KEY_OFF
    sw t5, VOICE_KEY(t4)
sfx_j:
    ; J: jump on FM 6, the note slides up for JUMP_FRAMES frames (below)
    li a0, SFX_STATE
    srli t5, t2, HID_J
    andi t5, t5, 1
    beqz t5, sfx_u
    li t4, V_COIN
    li t5, SFX_JUMP_OFFSET
    sw t5, VOICE_INSTR(t4)
    li t5, JUMP_NOTE
    sw t5, VOICE_NOTE(t4)
    li t5, VOICE_KEY_ON
    sw t5, VOICE_KEY(t4)
    li t5, JUMP_FRAMES
    sw t5, JUMP_LEFT(a0)
    sw zero, JUMP_FINE(a0)
sfx_u:
    ; U: pan sweep on sample 22, from the left (below)
    srli t5, t2, HID_U
    andi t5, t5, 1
    beqz t5, sfx_i
    li t4, V_PAN
    sw zero, VOICE_PAN(t4)
    li t5, EFFECT_NOTE
    sw t5, VOICE_NOTE(t4)
    li t5, VOICE_KEY_ON
    sw t5, VOICE_KEY(t4)
    li t5, 1
    sw t5, PAN_ON(a0)
    sw zero, PAN_VALUE(a0)
sfx_i:
    ; I: wah on FM 5 while held, the TL of its modulator swept (below)
    li t4, V_LASER
    srli t5, t2, HID_I
    andi t5, t5, 1
    beqz t5, sfx_i_off
    li t5, SFX_WAH_OFFSET
    sw t5, VOICE_INSTR(t4)
    li t5, WAH_NOTE
    sw t5, VOICE_NOTE(t4)
    li t5, VOICE_KEY_ON
    sw t5, VOICE_KEY(t4)
    li t5, 1
    sw t5, WAH_ON(a0)
    sw zero, WAH_TL(a0)
    li t5, WAH_STEP
    sw t5, WAH_DIR(a0)
sfx_i_off:
    srli t5, t3, HID_I
    andi t5, t5, 1
    beqz t5, sfx_jump_step
    lw t5, WAH_ON(a0)
    beqz t5, sfx_jump_step              ; the laser took the voice: leave it alone
    sw zero, WAH_ON(a0)
    li t5, VOICE_KEY_OFF
    sw t5, VOICE_KEY(t4)

    ; once per frame, the code-driven effects
sfx_jump_step:
    lw t5, JUMP_LEFT(a0)
    beqz t5, sfx_pan_step
    addi t5, t5, -1
    sw t5, JUMP_LEFT(a0)
    li t4, V_COIN
    bnez t5, sfx_jump_slide
    li t5, VOICE_KEY_OFF                ; end of the slide
    sw t5, VOICE_KEY(t4)
    j sfx_pan_step
sfx_jump_slide:
    lw t5, JUMP_FINE(a0)
    addi t5, t5, JUMP_STEP
    sw t5, JUMP_FINE(a0)
    slli t5, t5, 16                     ; fine tune bits 16-31
    ori t5, t5, JUMP_NOTE
    sw t5, VOICE_NOTE(t4)
sfx_pan_step:
    lw t5, PAN_ON(a0)
    beqz t5, sfx_wah_step
    li t4, V_PAN
    lw t5, PAN_VALUE(a0)
    addi t5, t5, PAN_STEP
    sw t5, PAN_VALUE(a0)
    sw t5, VOICE_PAN(t4)
    li t6, 256
    bltu t5, t6, sfx_wah_step
    sw zero, PAN_ON(a0)                 ; right side reached: done
    li t5, VOICE_KEY_OFF
    sw t5, VOICE_KEY(t4)
sfx_wah_step:
    lw t5, WAH_ON(a0)
    beqz t5, sfx_done
    li t4, V_LASER
    lw t5, WAH_TL(a0)
    lw t6, WAH_DIR(a0)
    add t5, t5, t6
    li t6, WAH_TL_MAX
    blt t5, t6, sfx_wah_low
    li t6, -WAH_STEP                    ; top: go down
    sw t6, WAH_DIR(a0)
sfx_wah_low:
    bgtz t5, sfx_wah_set
    li t6, WAH_STEP                     ; bottom: go up
    sw t6, WAH_DIR(a0)
sfx_wah_set:
    sw t5, WAH_TL(a0)
    li t6, WAH_SET_TL2
    or t6, t6, t5
    sw t6, VOICE_SET(t4)
sfx_done:
    ret

;----- copy_words(a0 = source, a1 = end, a2 = destination): word by word, a1 - a0 a multiple of 4

copy_words:
    lw t0, 0(a0)
    sw t0, 0(a2)
    addi a0, a0, 4
    addi a2, a2, 4
    bltu a0, a1, copy_words
    ret

;----- load_effects: the patches and samples of the sound effects into Audio RAM

load_effects:
    addi sp, sp, -4
    sw ra, 0(sp)

    ; FM patches, with their macros
    la a0, sfx_coin
    la a1, sfx_coin_end
    li a2, MMAP_AUDIO_RAM + SFX_COIN_OFFSET
    call copy_words
    la a0, sfx_laser
    la a1, sfx_laser_end
    li a2, MMAP_AUDIO_RAM + SFX_LASER_OFFSET
    call copy_words
    la a0, sfx_jump
    la a1, sfx_jump_end
    li a2, MMAP_AUDIO_RAM + SFX_JUMP_OFFSET
    call copy_words
    la a0, sfx_wah
    la a1, sfx_wah_end
    li a2, MMAP_AUDIO_RAM + SFX_WAH_OFFSET
    call copy_words

    ; explosion: header, BOOM_FRAMES of noise from the LFSR, then its volume macro
    la a0, sfx_boom
    la a1, sfx_boom_end
    li a2, MMAP_AUDIO_RAM + SFX_BOOM_OFFSET
    call copy_words
    li t1, MMAP_AUDIO_RAM + SFX_BOOM_OFFSET + N32S_FRAMES
    li t2, BOOM_FRAMES
    li t3, 1                            ; LFSR state, never 0
    li t4, LFSR_TAPS
load_noise:
    andi t5, t3, 1
    srli t3, t3, 1
    beqz t5, load_noise_store
    xor t3, t3, t4
load_noise_store:
    sb t3, 0(t1)
    addi t1, t1, 1
    addi t2, t2, -1
    bnez t2, load_noise
    la a0, sfx_boom_macros
    la a1, sfx_boom_macros_end
    li a2, MMAP_AUDIO_RAM + SFX_BOOM_OFFSET + N32S_FRAMES + BOOM_FRAMES
    call copy_words

    ; engine: header, one saw cycle (-128 to 120 by 8)
    la a0, sfx_engine
    la a1, sfx_engine_end
    li a2, MMAP_AUDIO_RAM + SFX_ENGINE_OFFSET
    call copy_words
    li t1, MMAP_AUDIO_RAM + SFX_ENGINE_OFFSET + N32S_FRAMES
    li t2, 0
    li t3, WAVE_FRAMES
load_saw:
    slli t4, t2, 3
    addi t4, t4, -128
    add t5, t1, t2
    sb t4, 0(t5)
    addi t2, t2, 1
    bltu t2, t3, load_saw

    ; pan sweep: header, one square cycle (+96 then -96)
    la a0, sfx_pan
    la a1, sfx_pan_end
    li a2, MMAP_AUDIO_RAM + SFX_PAN_OFFSET
    call copy_words
    li t1, MMAP_AUDIO_RAM + SFX_PAN_OFFSET + N32S_FRAMES
    li t2, 0
    li t3, WAVE_FRAMES
load_square:
    li t4, 96
    srli t5, t3, 1
    bltu t2, t5, load_square_store
    li t4, -96
load_square_store:
    add t5, t1, t2
    sb t4, 0(t5)
    addi t2, t2, 1
    bltu t2, t3, load_square

    lw ra, 0(sp)
    addi sp, sp, 4
    ret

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

; Sound effects (keys Q W J T Y U I). Macros (10 3.9): target (0 volume, 1 arpeggio, 2 pitch,
; 3-6 TL of operator 1-4), length, loop point, release point (255 = none), values; padded to 4 bytes

; coin (Q, FM 6): a bright bell, arpeggio 0 -> +7 -> +12 and a volume fall to silence
.align 2
sfx_coin:
    .ascii "N32F"
    .byte 1, 6, 0                       ; version, algorithm 6 (2->1, 4->3; 1 and 3 out), feedback
    .byte 0, 0, 0                       ; LFO speed, vibrato depth, tremolo depth
    .byte 2, 0                          ; 2 macros, reserved
    ; waveform, MUL, DT, TL, AR, D1R, D2R, D1L, RR, KS, AM, reserved
    .byte 0, 2, 0, 0, 31, 6, 4, 4, 10, 1, 0, 0      ; operator 1: carrier
    .byte 0, 6, 0, 36, 31, 10, 6, 8, 10, 1, 0, 0    ; operator 2: modulator, the shine
    .byte 0, 4, 0, 18, 31, 8, 6, 6, 10, 1, 0, 0     ; operator 3: carrier, an octave up
    .byte 0, 1, 0, 127, 31, 0, 0, 0, 15, 0, 0, 0    ; operator 4: off
    .byte 1, 6, 255, 255, 0, 0, 7, 7, 12, 12, 0, 0  ; arpeggio: 2 steps each, holds +12
    .byte 0, 16, 255, 255                           ; volume: falls to 0 in 0.32 s, holds
    .byte 64, 60, 56, 52, 48, 44, 40, 36, 32, 28, 24, 18, 12, 8, 4, 0
sfx_coin_end:

; laser (W, FM 5): pitch macro diving 24 semitones, the modulator fading out (TL macro), then silence
.align 2
sfx_laser:
    .ascii "N32F"
    .byte 1, 6, 0
    .byte 0, 0, 0
    .byte 3, 0
    .byte 3, 1, 0, 0, 31, 2, 2, 2, 12, 0, 0, 0      ; operator 1: carrier, saw
    .byte 0, 3, 0, 20, 31, 0, 0, 0, 12, 0, 0, 0     ; operator 2: modulator, TL from the macro
    .byte 0, 1, 0, 127, 31, 0, 0, 0, 15, 0, 0, 0    ; operator 3: off
    .byte 0, 1, 0, 127, 31, 0, 0, 0, 15, 0, 0, 0    ; operator 4: off
    .byte 2, 17, 255, 255                           ; pitch: -1.5 semitones a step, 16 steps, then stays
    .byte -24, -24, -24, -24, -24, -24, -24, -24, -24, -24, -24, -24, -24, -24, -24, -24, 0
    .byte 0, 0, 0
    .byte 4, 16, 255, 255                           ; TL of operator 2: 20 -> 80
    .byte 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60, 64, 68, 72, 76, 80
    .byte 0, 18, 255, 255                           ; volume: falls to 0 in 0.36 s, holds
    .byte 64, 64, 60, 56, 52, 48, 44, 40, 36, 32, 28, 24, 20, 16, 12, 8, 4, 0
    .byte 0, 0
sfx_laser_end:

; jump (J, FM 6): a plain square; the code slides the note up
.align 2
sfx_jump:
    .ascii "N32F"
    .byte 1, 12, 0                      ; algorithm 12: every operator out
    .byte 0, 0, 0
    .byte 0, 0
    .byte 1, 1, 0, 16, 31, 0, 0, 0, 12, 0, 0, 0     ; operator 1: square
    .byte 0, 1, 0, 127, 31, 0, 0, 0, 15, 0, 0, 0    ; operators 2-4: off
    .byte 0, 1, 0, 127, 31, 0, 0, 0, 15, 0, 0, 0
    .byte 0, 1, 0, 127, 31, 0, 0, 0, 15, 0, 0, 0
sfx_jump_end:

; wah (I, FM 5): a held tone; the code sweeps the TL of operator 2 with VOICE_SET
.align 2
sfx_wah:
    .ascii "N32F"
    .byte 1, 6, 0
    .byte 0, 0, 0
    .byte 0, 0
    .byte 0, 1, 0, 0, 31, 0, 0, 0, 8, 0, 0, 0       ; operator 1: carrier, held
    .byte 0, 1, 0, 60, 31, 0, 0, 0, 8, 0, 0, 0      ; operator 2: modulator, swept 0-60
    .byte 0, 1, 0, 127, 31, 0, 0, 0, 15, 0, 0, 0    ; operators 3-4: off
    .byte 0, 1, 0, 127, 31, 0, 0, 0, 15, 0, 0, 0
sfx_wah_end:

; explosion (T, sample 20): looped noise, held at volume 60; the key off fades it out
.align 2
sfx_boom:
    .ascii "N32S"
    .byte 1, 0, 64, 48                  ; version, signed 8-bit, volume, base note C-4
    .word 16000, BOOM_FRAMES            ; rate at the base note, length
    .word 0, BOOM_FRAMES                ; loop: the whole sample
    .byte 1, 0, 0, 0, 0, 0, 0, 0        ; 1 macro, finetune, reserved
sfx_boom_end:
sfx_boom_macros:
    .byte 0, 17, 255, 1                 ; volume: 64, then 60 while held (release point 1), then 56 -> 0
    .byte 64, 60, 56, 52, 48, 44, 40, 36, 32, 28, 24, 20, 16, 12, 8, 4, 0
    .byte 0, 0, 0
sfx_boom_macros_end:

; engine (Y, sample 21): a looped saw cycle, C-4 at its base note; no macro, so a key off cuts it
.align 2
sfx_engine:
    .ascii "N32S"
    .byte 1, 0, 48, 48
    .word 8372, WAVE_FRAMES             ; 32 frames x 261.6 Hz
    .word 0, WAVE_FRAMES
    .byte 0, 0, 0, 0, 0, 0, 0, 0
sfx_engine_end:

; pan sweep (U, sample 22): a looped square cycle
.align 2
sfx_pan:
    .ascii "N32S"
    .byte 1, 0, 48, 48
    .word 8372, WAVE_FRAMES
    .word 0, WAVE_FRAMES
    .byte 0, 0, 0, 0, 0, 0, 0, 0
sfx_pan_end:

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
    .word lbl_sounding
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
lbl_sounding:   .string "SOUNDING"

help_1:         .string "SPACE PAUSE/RESUME  ENTER RESTART"
help_2:         .string "1-8 FM NOTES C-4 TO C-5"
help_3:         .string "E ECHO ON FM NOTES  M MUTE SAMPLES"
help_4:         .string "Q COIN  W LASER  J JUMP  I WAH"
help_5:         .string "T BOOM  Y ENGINE  U PAN SWEEP"
help_5_off:     .string "T Y U OFF: THE TRACK USES 13+ SAMPLES"
help_6:         .string "ESC QUIT"

msg_no_cart:    .string "NO VALID CARTRIDGE"
msg_no_track:   .string "NO ATRK ASSET IN THE CARTRIDGE"
msg_too_short:  .string "ATRK ASSET IS EMPTY"
msg_too_large:  .string "TRACK LARGER THAN 896 KIB"
msg_dma:        .string "DMA COPY FAILED"

.align 4
font:
    .incbin "font.raw"
