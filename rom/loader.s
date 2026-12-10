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
; @brief    NATOGA32 boot ROM: game program checks and load, game entry
;           (14 3.4, 3.6)
;
; Included from boot.s. The game program is asset 0, an RSCV: a list of
; sections, each a 12-byte header then its data padded to a multiple of 4.
; The checks read it through the cartridge window, the load copies it with
; DMA channel 0, one transfer of at most 512 KiB per frame.

;----- asset_word(a0 = offset in asset 0, a multiple of 4): a0 = the word
; Moves the cartridge window of the thread to the 4 KiB step of the offset.
; A word never crosses a step: the offset is a multiple of 4. Clobbers t5, t6

asset_word:
    li t5, CART_REGS
    srli t6, a0, 12                     ; CART_WINDOW_STEP = 4 KiB
    sw t6, CART_WINDOW_POS(t5)
    slli a0, a0, 20                     ; offset in the 4 KiB step
    srli a0, a0, 20
    li t5, MMAP_CART_WINDOW
    add a0, a0, t5
    lw a0, 0(a0)
    ret

;----- check_rscv: checks of the game program, before any copy (14 3.4)
; returns a0 = STOP_NONE, STOP_NO_RSCV or STOP_BAD_RSCV. On success the load
; cursor is at the first section and asset 0 is in the window

check_rscv:
    addi sp, sp, -16
    sw ra, 12(sp)

    ; INDX entry 0 is the game program
    li t0, MMAP_CART_HEADER + CH_INDX
    lw t1, INDX_TYPE(t0)
    li t2, INDX_RSCV
    li a0, STOP_NO_RSCV
    bne t1, t2, check_rscv_done
    lw a2, INDX_LENGTH(t0)              ; a2 = asset length

    li t0, CART_REGS
    li t1, CART_ASSET_IN_USE            ; asset 0 in the window
    sw t1, CART_ASSET(t0)

    li a3, 0                            ; a3 = offset of the section header
    li a4, 0                            ; a4 = 1 once a .text is seen
check_rscv_section:
    beq a3, a2, check_rscv_end          ; the sections fill the asset exactly
    sub t0, a2, a3
    li t1, SEC_HEADER_SIZE
    bltu t0, t1, check_rscv_bad         ; no room for a header

    ; kind 1-4, flags and reserved 0
    addi a0, a3, SEC_KIND
    call asset_word
    srli t0, a0, 8
    bnez t0, check_rscv_bad
    addi a5, a0, -1                     ; a5 = kind - 1
    li t0, SEC_BSS
    bgeu a5, t0, check_rscv_bad
    li t0, SEC_TEXT - 1
    bne a5, t0, check_rscv_load
    li a4, 1

check_rscv_load:
    addi a0, a3, SEC_LOAD
    call asset_word
    mv a6, a0                           ; a6 = load address
    addi a0, a3, SEC_SIZE
    call asset_word
    mv a7, a0                           ; a7 = size

    ; [load, load + size) inside the window of the kind, no overflow
    add t0, a6, a7
    bltu t0, a6, check_rscv_bad
    la t1, section_windows
    slli t2, a5, 3
    add t1, t1, t2
    lw t2, 0(t1)
    lw t3, 4(t1)
    bltu a6, t2, check_rscv_bad
    bgtu t0, t3, check_rscv_bad

    ; next section: after the header, and the padded data (none for .bss)
    addi a3, a3, SEC_HEADER_SIZE
    li t0, SEC_BSS - 1
    beq a5, t0, check_rscv_section
    addi t0, a7, 3
    andi t0, t0, -4
    sub t1, a2, a3
    bgtu t0, t1, check_rscv_bad         ; data past the asset
    add a3, a3, t0
    j check_rscv_section

check_rscv_end:
    beqz a4, check_rscv_bad             ; at least one .text
    li t0, ROMRAM_STATE
    sw zero, RS_LOAD_CURSOR(t0)
    sw zero, RS_LOAD_REMAIN(t0)
    sw zero, RS_LOAD_DST(t0)
    li a0, STOP_NONE
    j check_rscv_done

check_rscv_bad:
    li t0, CART_REGS                    ; nothing to load: no asset in the window
    sw zero, CART_WINDOW_POS(t0)
    sw zero, CART_ASSET(t0)
    li a0, STOP_BAD_RSCV
check_rscv_done:
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

;----- load_next(a0 = 1 to start a transfer): one step of the load (14 3.2, 3.4)
; Finds the next bytes to copy: the rest of a section, or the next section
; with data. With a0 = 1, starts one DMA channel 0 transfer of at most
; 512 KiB and does not wait for it (load_wait does, after the splash step:
; the copy runs while the logo is drawn, so the step fits its frame). With
; a0 = 0, only tells whether the load is done.
; returns a0 = STOP_NONE or STOP_BAD_RSCV (DMA refused), a1 = 1 once the load is done

load_next:
    addi sp, sp, -16
    sw ra, 12(sp)
    mv t4, a0                           ; t4 = 1: start a transfer
    li a2, MMAP_CART_HEADER + CH_INDX
    lw a2, INDX_LENGTH(a2)              ; a2 = asset length
    li a3, ROMRAM_STATE
    lw a4, RS_LOAD_CURSOR(a3)           ; a4 = offset in the asset
    lw a5, RS_LOAD_REMAIN(a3)           ; a5 = bytes left in the section
    lw a6, RS_LOAD_DST(a3)              ; a6 = destination

load_next_find:
    bnez a5, load_next_copy
    bne a4, a2, load_next_header
    li t0, CART_REGS                    ; the load is done: no asset in the window
    sw zero, CART_WINDOW_POS(t0)
    sw zero, CART_ASSET(t0)
    li a0, STOP_NONE
    li a1, 1
    j load_next_done
load_next_header:
    mv a0, a4
    call asset_word
    andi a7, a0, 0xFF                   ; a7 = kind
    addi a0, a4, SEC_LOAD
    call asset_word
    mv a6, a0
    addi a0, a4, SEC_SIZE
    call asset_word
    mv a5, a0
    addi a4, a4, SEC_HEADER_SIZE
    li t0, SEC_BSS
    bne a7, t0, load_next_find
    li a5, 0                            ; .bss: nothing to copy
    j load_next_find

load_next_copy:
    beqz t4, load_next_save             ; only looking
    mv t1, a5
    li t0, LOAD_STEP_MAX
    bleu t1, t0, load_next_start
    mv t1, t0                           ; t1 = length of this transfer
load_next_start:
    li t0, DMA_CART_REGS
    sw zero, DMA_SRC(t0)                ; asset 0
    sw a4, DMA_SRC_OFFSET(t0)
    sw a6, DMA_DST(t0)
    sw t1, DMA_LEN(t0)
    li t2, DMA_CTL_START
    sw t2, DMA_CTL(t0)
    lw t2, DMA_STATUS(t0)
    srli t3, t2, DMA_STATUS_ERROR_SHIFT
    andi t3, t3, 0xFF
    beqz t3, load_next_moved
    li t0, CART_REGS                    ; refused by the DMA: no asset in the window
    sw zero, CART_WINDOW_POS(t0)
    sw zero, CART_ASSET(t0)
    li a0, STOP_BAD_RSCV
    li a1, 0
    j load_next_done

    ; the cursor moves past the transfer now: the DMA reads the asset by
    ; its id, not through the window, so the next walk does not disturb it
load_next_moved:
    add a4, a4, t1
    add a6, a6, t1
    sub a5, a5, t1
    bnez a5, load_next_save
    addi a4, a4, 3                      ; end of the section: skip the padding
    andi a4, a4, -4

load_next_save:
    sw a4, RS_LOAD_CURSOR(a3)
    sw a5, RS_LOAD_REMAIN(a3)
    sw a6, RS_LOAD_DST(a3)
    li a0, STOP_NONE
    li a1, 0
load_next_done:
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

;----- load_wait: sleep until DMA channel 0 is idle (14 3.4)
; 512 KiB take about 131k cycles: the transfer ends inside its frame

load_wait:
    li t0, DMA_CART_REGS
    lw t1, DMA_STATUS(t0)
    andi t1, t1, DMA_STATUS_BUSY
    beqz t1, load_wait_done
    li a0, HW_DMA0
    sleep.t a0, zero
    j load_wait
load_wait_done:
    ret

;----- game_entry: start the game in U mode (14 3.1 step 10, 3.6); never returns

game_entry:
    li t0, ROMRAM_STATE
    li t1, BOOT_RUNNING
    sw t1, RS_BOOT_STATE(t0)

    ; video back to its reset state, framebuffer A black
    li t0, VIDEO_REGS
    sw zero, VIDEO_CTRL(t0)
    sw zero, VIDEO_MODE(t0)
    sw zero, VIDEO_BACKDROP(t0)
    li a0, 0
    li a1, 0
    li a2, VIDEO_MODE0_H
    call fill_rows

    ; thread 0 now runs in U: its kernel stack, then mret to the IHDR entry
    li t0, ROM_STACK_TOP
    csrw CSR_MSCRATCH, t0
    li t0, MSTATUS_MPP
    csrc CSR_MSTATUS, t0
    li t0, IHDR_ENTRY
    lw t0, 0(t0)
    csrw CSR_MEPC, t0

    ; every register 0, except sp at the top of the stack of thread 0
    li ra, 0
    li sp, GAME_SP
    li gp, 0
    li tp, 0
    li t0, 0
    li t1, 0
    li t2, 0
    li s0, 0
    li s1, 0
    li a0, 0
    li a1, 0
    li a2, 0
    li a3, 0
    li a4, 0
    li a5, 0
    li a6, 0
    li a7, 0
    li s2, 0
    li s3, 0
    li s4, 0
    li s5, 0
    li s6, 0
    li s7, 0
    li s8, 0
    li s9, 0
    li s10, 0
    li s11, 0
    li t3, 0
    li t4, 0
    li t5, 0
    li t6, 0
    mret

.align 4
section_windows:                        ; [start, end) of kinds 1-4
    .word SEC_TEXT_START, SEC_TEXT_END
    .word SEC_DATA_START, SEC_DATA_END
    .word SEC_RODATA_START, SEC_RODATA_END
    .word SEC_BSS_START, SEC_BSS_END
