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
; @brief    NATOGA32 boot ROM: boot sequence, splash loop and stop screens
;
; This file holds the header and the entry point; it includes the screen
; routines (screen.s), the trap handler (trap.s), the loader (loader.s) and
; the memory card routines (memcard.s, which includes its memcard_*.s parts).
; Every routine main calls uses a0-a7 and t0-t6 (and sp, ra when it calls
; another), and saves any s-register it uses: jingle_clear and boot_mpuc
; (s6, s7), mpuc_copy (s0-s5); the syscalls load_mpuc and sys_info save s0, s1.
; mc_boot_init uses no s-register.
; So main keeps its state in s0-s11.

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
    .word jingle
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

    ; main keeps: s0 = splash frame, s1 = stop screen (STOP_*), s2 = device
    ; error code, s4 = ROM state block, s5 = 1 once the game is loaded
    li s4, ROMRAM_STATE
    li t0, BOOT_BOOTING
    sw t0, RS_BOOT_STATE(s4)

    ; frame 0: navy background
    li a0, COLOR_BACKGROUND
    li a1, 0
    li a2, VIDEO_MODE0_H
    call fill_rows

    ; "ROM <major>.<minor> <name>" at the bottom left (14 3.14)
    call build_version_text
    li a0, VERSION_TEXT
    li a1, VERSION_X
    li a2, VERSION_Y
    li a3, COLOR_MESSAGE
    call draw_text_small

    ; the jingle, on player 0 of the audio chip (14 3.1 step 4)
    call jingle_start

    ; cartridge status and ROM checks (14 3.1 steps 5-6)
    call check_cartridge
    mv s1, a0
    mv s2, a1

    ; game program checks, before any copy (14 3.4)
    bnez s1, splash_start
    call check_rscv
    mv s1, a0

splash_start:
    li s5, 0

    ; splash loop: one step per frame, on the vblank (14 3.2)
    li s0, 0
splash_loop:
    call wait_vblank
    addi s0, s0, 1
    sw s0, RS_FRAMES(s4)

    ; 3a. load step, while a game is being loaded: start one transfer first,
    ; so it runs while the logo is drawn
    bnez s1, splash_draw
    bnez s5, splash_draw
    li a0, 1
    call load_next
    mv s1, a0
    mv s5, a1

    ; 1. splash step: logo fade-in
splash_draw:
    mv a0, s0
    call splash_step

    ; 2. skip inputs, read after the first vblank only; a press is remembered
    call read_skip
    beqz a0, splash_load
    li t0, 1
    sw t0, RS_SKIP(s4)

    ; 3b. end of the load step: wait for the transfer, then is the load done?
splash_load:
    bnez s1, splash_check_end           ; no game, or DMA refused: bad game program
    bnez s5, splash_check_end
    call load_wait
    li a0, 0
    call load_next
    mv s5, a1
    beqz s5, splash_loop                ; a skip waits for the end of the load

    ; end of the splash: frame 180, or earlier on a skip, once the load is done
splash_check_end:
    lw t0, RS_SKIP(s4)
    bnez t0, splash_end
    li t0, SPLASH_FRAMES
    blt s0, t0, splash_loop

    ; a loaded game starts, after its boot MPU programs (14 3.5); anything
    ; else shows its stop screen
splash_end:
    bnez s1, splash_stop
    call boot_mpuc
    mv s1, a0
    bnez s1, splash_stop
    call mc_boot_init                   ; game ID and MCRD in Card RAM (13 3.14)
    j game_entry                        ; too far for a branch

    ; stop screen, until reset (14 3.3)
splash_stop:
    li t0, BOOT_STOPPED
    sw t0, RS_BOOT_STATE(s4)
    mv a0, s1
    mv a1, s2
    call draw_stop_screen
    li t0, STOP_INSERT
    beq s1, t0, blink_loop
stop_loop:
    call wait_vblank
    j stop_loop

    ; the insert screen blinks its message: 30 frames on, 30 frames off
blink_loop:
    li s3, BLINK_FRAMES
blink_on:
    call wait_vblank
    addi s3, s3, -1
    bnez s3, blink_on

    la a0, msg_insert
    li a1, STOP_TEXT_X
    li a2, STOP_LINE1_Y
    li a3, COLOR_BACKGROUND
    call draw_text
    li s3, BLINK_FRAMES
blink_off:
    call wait_vblank
    addi s3, s3, -1
    bnez s3, blink_off

    la a0, msg_insert
    li a1, STOP_TEXT_X
    li a2, STOP_LINE1_Y
    li a3, COLOR_MESSAGE
    call draw_text
    j blink_loop

;----- check_cartridge: CART_STATUS, then the minimum boot ROM version (14 3.4)
; returns a0 = stop screen (STOP_NONE for a game), a1 = device error code

check_cartridge:
    li t0, CART_REGS
    lw t0, CART_STATUS(t0)
    li a1, 0
    li a0, STOP_INSERT
    beqz t0, check_cartridge_done       ; no cartridge
    li t1, CART_STATUS_OK
    beq t0, t1, check_cartridge_version
    srli a1, t0, CART_STATUS_ERROR_SHIFT
    andi a1, a1, 0xFF
    li a0, STOP_DEVICE                  ; refused by the device
    ret

check_cartridge_version:
    ; the game needs (IHDR +0x02, +0x03); refused if greater than this ROM
    li t0, IHDR_MIN_ROM_MAJOR
    lbu t1, 0(t0)
    li t0, IHDR_MIN_ROM_MINOR
    lbu t2, 0(t0)
    lhu t3, ROM_HDR_VERSION_MAJOR(zero)
    lhu t4, ROM_HDR_VERSION_MINOR(zero)
    li a0, STOP_OLD_ROM
    bgtu t1, t3, check_cartridge_done
    bltu t1, t3, check_cartridge_ok
    bgtu t2, t4, check_cartridge_done
check_cartridge_ok:
    li a0, STOP_NONE
check_cartridge_done:
    ret

;----- read_skip: a0 = 1 when Start or A is held on a pad, or Enter or Space
; on the keyboard (14 3.2), else 0

read_skip:
    li t0, INPUT_REGS + INPUT_PAD_BASE + PAD_BUTTONS
    li t4, INPUT_PAD_BASE + INPUT_PADS * INPUT_PAD_SIZE + PAD_BUTTONS
    li t1, 0
    li t3, INPUT_REGS
    add t4, t4, t3                      ; end of the pads
read_skip_pad:
    lw t2, 0(t0)
    or t1, t1, t2
    addi t0, t0, INPUT_PAD_SIZE
    bne t0, t4, read_skip_pad
    li t0, INPUT_REGS
    li t2, SKIP_PAD_MASK
    and t1, t1, t2
    lw t3, KEY_HELD1(t0)
    li t2, SKIP_KEY_MASK
    and t3, t3, t2
    or t1, t1, t3
    snez a0, t1
    ret

;----- Routines

.include "screen.s"
.include "trap.s"
.include "loader.s"
.include "memcard.s"

.align 4
logo:
    .incbin "logo.raw"

.align 4
font:
    .incbin "font.raw"

.align 4
jingle:
    .incbin "jingle.n32t"               ; rom/assets/jingle.n32t (14 3.2)
