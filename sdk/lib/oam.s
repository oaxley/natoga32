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
; @brief    NATOGA32 SDK shadow OAM: oam_* (16 3.9)
;
; The game writes sprites into oam_shadow, a copy of the OAM in RAM, and
; copies it to the VRAM with oam_flush (DMA channel 3). Every routine follows
; the SDK calling convention (16 3.2): it changes only a0-a7, t0-t6 and ra,
; uses no stack, and runs to its end without giving the CPU away, except
; oam_flush and oam_flush_wait (they sleep on HW_DMA3).
;
; An index outside 0-2047 is a programming error: dbg_fail("oam: bad index").
; With SDK_NDEBUG the check is gone and the routines use index mod 2048.

.ifndef SDK_OAM
.define SDK_OAM

.include "debug.s"

; registers of DMA channel 3 (memory to memory)
.equ OAM__DMA_REGS, IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE + DMA_CH_BASE + DMA_CH_MEM * DMA_CH_SIZE
.equ OAM__COUNT,    VRAM_OAM_SIZE / OAM_ENTRY_SIZE                  ; 2,048 entries
.equ OAM__XY_MASK,  (OAM_Y_MASK << OAM_Y_SHIFT) | (OAM_X_MASK << OAM_X_SHIFT)   ; bits 0-20

.rodata
.align 3
oam__msg_index:
    .string "oam: bad index"
oam__msg_refused:
    .string "oam_flush: refused"

.bss
.align 3
;----- oam_shadow: 2,048 entries of 8 bytes (low word, then high word), as
; the OAM. Zero = every sprite disabled.
.global oam_shadow
oam_shadow:
    .space VRAM_OAM_SIZE

.text
.align 2

;----- oam__entry: internal. a0 = index -> t0 = address of its entry in
; oam_shadow. Checks the index (dbg_fail), then takes it mod 2048.
; Changes a0, t0.
.macro oam__entry
    li t0, OAM__COUNT
    dbg_assert_ltu a0, t0, oam__msg_index
    andi a0, a0, OAM__COUNT - 1
    slli a0, a0, 3
    la t0, oam_shadow
    add t0, t0, a0
.endm

;----- oam_clear(): every entry 0 (every sprite disabled). Changes t0, t1.
.global oam_clear
oam_clear:
    la t0, oam_shadow
    li t1, VRAM_OAM_SIZE
    add t1, t0, t1
oam__clear_loop:
    sw zero, 0(t0)
    sw zero, 4(t0)
    addi t0, t0, OAM_ENTRY_SIZE
    bltu t0, t1, oam__clear_loop
    ret

;----- oam_set(a0 = index, a1 = x, a2 = y, a3 = lo, a4 = hi): entry index =
; low word lo with bits 0-20 replaced by x (11 bits, signed) and y (10 bits,
; signed), high word hi. Changes a0-a3, t0, t1.
.global oam_set
oam_set:
    oam__entry
    andi a1, a1, OAM_X_MASK
    andi a2, a2, OAM_Y_MASK
    slli a2, a2, OAM_Y_SHIFT
    li t1, ~OAM__XY_MASK
    and a3, a3, t1
    or a3, a3, a1
    or a3, a3, a2
    sw a3, 0(t0)
    sw a4, 4(t0)
    ret

;----- oam_move(a0 = index, a1 = x, a2 = y): rewrites bits 0-20 of entry
; index (x, y as oam_set); the other bits are kept. Changes a0-a2, t0-t2.
.global oam_move
oam_move:
    oam__entry
    andi a1, a1, OAM_X_MASK
    andi a2, a2, OAM_Y_MASK
    slli a2, a2, OAM_Y_SHIFT
    lw t1, 0(t0)
    li t2, ~OAM__XY_MASK
    and t1, t1, t2
    or t1, t1, a1
    or t1, t1, a2
    sw t1, 0(t0)
    ret

;----- oam_hide(a0 = index): clears OAM_ENABLE (bit 21) of entry index.
; Changes a0, t0-t2.
.global oam_hide
oam_hide:
    oam__entry
    lw t1, 0(t0)
    li t2, ~OAM_ENABLE
    and t1, t1, t2
    sw t1, 0(t0)
    ret

;----- oam_show(a0 = index): sets OAM_ENABLE (bit 21) of entry index.
; Changes a0, t0-t2.
.global oam_show
oam_show:
    oam__entry
    lw t1, 0(t0)
    li t2, OAM_ENABLE
    or t1, t1, t2
    sw t1, 0(t0)
    ret

;----- oam_flush(): copies oam_shadow to the OAM with DMA channel 3. Gives the
; CPU away: sleeps on HW_DMA3 while the channel is busy (shared with
; mem_dma_copy, other threads and the ROM), starts the copy and returns
; without waiting for its end (oam_flush_wait does). The DMA reads the source
; at the start, so the game may change oam_shadow as soon as it returns. A
; refused start calls dbg_fail("oam_flush: refused"): the error code is read
; right after the start store. Changes t0-t2.
.global oam_flush
oam_flush:
    li t0, OAM__DMA_REGS
    li t2, HW_DMA3
oam__flush_idle:
    lw t1, DMA_STATUS(t0)
    andi t1, t1, DMA_STATUS_BUSY
    beqz t1, oam__flush_start
    sleep.t t2, zero                ; a wake may be spurious: check again
    j oam__flush_idle
oam__flush_start:
    la t1, oam_shadow
    sw t1, DMA_SRC(t0)
    sw zero, DMA_SRC_OFFSET(t0)
    li t1, VRAM_OAM
    sw t1, DMA_DST(t0)
    li t1, VRAM_OAM_SIZE
    sw t1, DMA_LEN(t0)
    li t1, DMA_CTL_START
    sw t1, DMA_CTL(t0)
    lw t1, DMA_STATUS(t0)
    srli t1, t1, DMA_STATUS_ERROR_SHIFT
    andi t1, t1, 0xFF
    bnez t1, oam__flush_refused
    ret
oam__flush_refused:
    la a0, oam__msg_refused
    call dbg_fail                   ; never returns

;----- oam_flush_wait(): gives the CPU away until DMA channel 3 is idle (the
; end of the last oam_flush, or of any other copy on channel 3).
; Changes t0-t2.
.global oam_flush_wait
oam_flush_wait:
    li t0, OAM__DMA_REGS
    li t2, HW_DMA3
oam__wait_loop:
    lw t1, DMA_STATUS(t0)
    andi t1, t1, DMA_STATUS_BUSY
    beqz t1, oam__wait_done
    sleep.t t2, zero                ; a wake may be spurious: check again
    j oam__wait_loop
oam__wait_done:
    ret

.endif
