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
; @brief    SDK oam.s: shadow OAM, oam_set / move / hide / show / clear, flush on DMA channel 3 (16 3.9, 5.3 row oam)
;
; Check ids:
;   1-4     zero .bss: entry 0 is 0; x_guard right after oam_shadow; oam_shadow 8-aligned
;   10-15   oam_set: negative X / Y, bits of lo below 21 dropped, hi stored; neighbours kept
;   20-23   oam_move: bits 0-20 only
;   30-35   oam_hide / oam_show: bit 21 only
;   40-43   oam_set(2047): last entry, guard kept
;   50-68   index 2048 -> dbg_fail "oam: bad index" (set, move, hide, show); nothing written
;   70-74   oam_flush / oam_flush_wait: VRAM = shadow; returns before the end; a change
;           after oam_flush returns does not reach the VRAM (m17)
;   80-84   channel 3 shared with a mem_dma_copy of another thread
;   90      oam_clear
;   100-233 t_call_keep on each routine
;   300-304 t_no_yield on oam_clear, oam_set, oam_move, oam_hide, oam_show
;   400     number of checks run

.include "sdk_test.inc"
.include "n32sdk.inc"

.equ X_DMA_REGS,    IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE + DMA_CH_BASE + DMA_CH_MEM * DMA_CH_SIZE
.equ X_COPY_SIZE,   65536
.equ X_GUARD_VALUE, 0xDEADBEEF
.equ X_E5,          5 * OAM_ENTRY_SIZE
.equ X_E5_HI,       5 * OAM_ENTRY_SIZE + 4
.equ X_E6,          6 * OAM_ENTRY_SIZE
.equ X_E6_HI,       6 * OAM_ENTRY_SIZE + 4
.equ X_E4,          4 * OAM_ENTRY_SIZE
.equ X_E4_HI,       4 * OAM_ENTRY_SIZE + 4
.equ X_E2047,       2047 * OAM_ENTRY_SIZE
.equ X_E2047_HI,    2047 * OAM_ENTRY_SIZE + 4

.rodata
.align 3
x_msg_index:
    .string "oam: bad index"

.bss
.align 3
x_src:      .space X_COPY_SIZE      ; source of the child's mem_dma_copy
x_buf:      .space X_COPY_SIZE      ; destination of the child's mem_dma_copy
x_done:     .space 4                ; x_copier: 1 once its copy returned

.text
.align 2

;----- x_copier: mem_dma_copy(x_buf, x_src, X_COPY_SIZE), x_done = 1, ends.
x_copier:
    thr_enter
    la a0, x_buf
    la a1, x_src
    li a2, X_COPY_SIZE
    call mem_dma_copy
    la t0, x_done
    li t1, 1
    sw t1, 0(t0)
    end.t

;----- x_or(a0 = addr, a1 = n bytes, multiple of 4) -> a0 = OR of every word.
x_or:
    add a1, a0, a1
    li t0, 0
x__or_loop:
    bgeu a0, a1, x__or_done
    lw t1, 0(a0)
    or t0, t0, t1
    addi a0, a0, 4
    j x__or_loop
x__or_done:
    mv a0, t0
    ret

;----- x_guard_ok() -> a0 = 0 when both guard words are X_GUARD_VALUE.
x_guard_ok:
    la t0, x_guard
    li t2, X_GUARD_VALUE
    lw t1, 0(t0)
    xor a0, t1, t2
    lw t1, 4(t0)
    xor t1, t1, t2
    or a0, a0, t1
    ret

.global t_main
t_main:
    t_begin
    la t0, x_guard
    li t1, X_GUARD_VALUE
    sw t1, 0(t0)
    sw t1, 4(t0)
    la s0, oam_shadow

    ; ----- zero .bss, layout (ids 1-4)
    lw t0, 0(s0)
    t_eqi t0, 0, 1
    lw t0, 4(s0)
    t_eqi t0, 0, 2
    la t0, x_guard
    sub t0, t0, s0
    t_eqi t0, VRAM_OAM_SIZE, 3
    andi t0, s0, 7
    t_eqi t0, 0, 4

    ; ----- oam_set (ids 10-15)
    li a0, 5
    li a1, -1
    li a2, -2
    li a3, OAM_ENABLE | 0xFFFFF
    li a4, 0xABCD
    call oam_set
    lw t0, X_E5(s0)
    t_eqi t0, OAM_ENABLE | 0x7FF | (0x3FE << 11), 10
    lw t0, X_E5_HI(s0)
    t_eqi t0, 0xABCD, 11
    lw t0, X_E4(s0)
    lw t1, X_E4_HI(s0)
    or t0, t0, t1
    t_eqi t0, 0, 12
    li a0, 6
    li a1, 3
    li a2, 4
    li a3, 0xFFFFFFFF
    li a4, 0
    call oam_set
    lw t0, X_E6(s0)
    t_eqi t0, 0xFFE00000 | 3 | (4 << 11), 13
    lw t0, X_E6_HI(s0)
    t_eqi t0, 0, 14
    lw t0, X_E5(s0)
    t_eqi t0, OAM_ENABLE | 0x7FF | (0x3FE << 11), 15

    ; ----- oam_move (ids 20-23)
    li a0, 5
    li a1, 100
    li a2, -512
    call oam_move
    lw t0, X_E5(s0)
    t_eqi t0, OAM_ENABLE | 100 | (0x200 << 11), 20
    lw t0, X_E5_HI(s0)
    t_eqi t0, 0xABCD, 21
    li a0, 6
    li a1, -1024
    li a2, 511
    call oam_move
    lw t0, X_E6(s0)
    t_eqi t0, 0xFFE00000 | 0x400 | (0x1FF << 11), 22
    lw t0, X_E6_HI(s0)
    t_eqi t0, 0, 23

    ; ----- oam_hide / oam_show (ids 30-35)
    li a0, 5
    call oam_hide
    lw t0, X_E5(s0)
    t_eqi t0, 100 | (0x200 << 11), 30
    lw t0, X_E5_HI(s0)
    t_eqi t0, 0xABCD, 31
    li a0, 5
    call oam_show
    lw t0, X_E5(s0)
    t_eqi t0, OAM_ENABLE | 100 | (0x200 << 11), 32
    lw t0, X_E5_HI(s0)
    t_eqi t0, 0xABCD, 33
    li a0, 6
    call oam_hide
    lw t0, X_E6(s0)
    t_eqi t0, 0xFFC00000 | 0x400 | (0x1FF << 11), 34
    li a0, 6
    call oam_show
    lw t0, X_E6(s0)
    t_eqi t0, 0xFFE00000 | 0x400 | (0x1FF << 11), 35

    ; ----- oam_set(2047): last entry, guard kept (ids 40-43)
    li a0, 2047
    li a1, 7
    li a2, 8
    li a3, 0xFFFFFFFF
    li a4, 0x12345678
    call oam_set
    li t1, X_E2047
    add t1, s0, t1
    lw t0, 0(t1)
    t_eqi t0, 0xFFE00000 | 7 | (8 << 11), 40
    li t1, X_E2047_HI
    add t1, s0, t1
    lw t0, 0(t1)
    t_eqi t0, 0x12345678, 41
    call x_guard_ok
    t_eqi a0, 0, 42
    lw t0, 0(s0)
    t_eqi t0, 0, 43

    ; ----- index 2048 -> dbg_fail (ids 50-68)
    t_expect_fail x_fail_set
    li a0, 2048
    li a1, 1
    li a2, 1
    li a3, -1
    li a4, -1
    call oam_set
    t_eqi zero, 1, 50               ; skipped: dbg_fail never returns
x_fail_set:
    t_fail_is x_msg_index, 51
    t_expect_fail x_fail_move
    li a0, 2048
    li a1, 1
    li a2, 1
    call oam_move
    t_eqi zero, 1, 54
x_fail_move:
    t_fail_is x_msg_index, 55
    t_expect_fail x_fail_hide
    li a0, 2048
    call oam_hide
    t_eqi zero, 1, 58
x_fail_hide:
    t_fail_is x_msg_index, 59
    t_expect_fail x_fail_show
    li a0, 2048
    call oam_show
    t_eqi zero, 1, 62
x_fail_show:
    t_fail_is x_msg_index, 63
    la s0, oam_shadow               ; t_fail_is resumes with the registers of the trap
    call x_guard_ok
    t_eqi a0, 0, 66
    lw t0, 0(s0)
    t_eqi t0, 0, 67
    lw t0, 4(s0)
    t_eqi t0, 0, 68

    ; ----- oam_flush / oam_flush_wait (ids 70-74)
    call oam_flush
    call oam_flush_wait
    li a0, VRAM_OAM
    mv a1, s0
    li a2, VRAM_OAM_SIZE
    call mem_cmp
    t_eqi a0, 0, 70
    lw s1, X_E5(s0)                 ; value at the start of the next flush
    call oam_flush
    li t0, X_DMA_REGS               ; returned before the end of the copy
    lw t0, DMA_STATUS(t0)
    andi t0, t0, DMA_STATUS_BUSY
    t_eqi t0, 1, 71
    li t0, 0x11111111               ; change the shadow right after (m17)
    sw t0, X_E5(s0)
    call oam_flush_wait
    li t0, X_DMA_REGS
    lw t0, DMA_STATUS(t0)
    andi t0, t0, DMA_STATUS_BUSY
    t_eqi t0, 0, 72
    li t1, VRAM_OAM + X_E5
    lw t0, 0(t1)
    t_eq t0, s1, 73
    sw s1, X_E5(s0)
    li a0, VRAM_OAM
    mv a1, s0
    li a2, VRAM_OAM_SIZE
    call mem_cmp
    t_eqi a0, 0, 74

    ; ----- channel 3 shared with another thread's mem_dma_copy (ids 80-84)
    la t0, x_src
    li t1, X_COPY_SIZE
    add t1, t0, t1
    li t2, 0x9E3779B9
    li t3, 0x13579BDF
x_fill:
    sw t3, 0(t0)
    add t3, t3, t2
    addi t0, t0, 4
    bltu t0, t1, x_fill
    li a0, 9
    li a1, 33
    li a2, 44
    li a3, OAM_ENABLE
    li a4, 0x5555
    call oam_set
    thr_start_l x_copier, zero
    call thr_yield                  ; the child starts its copy and sleeps
    li t0, X_DMA_REGS
    lw t0, DMA_STATUS(t0)
    andi t0, t0, DMA_STATUS_BUSY
    t_eqi t0, 1, 80
    call oam_flush                  ; waits for the child's copy, then starts
    call oam_flush_wait
    li a0, VRAM_OAM
    mv a1, s0
    li a2, VRAM_OAM_SIZE
    call mem_cmp
    t_eqi a0, 0, 81
x_wait_child:
    la t0, x_done
    lw t0, 0(t0)
    bnez t0, x_child_done
    call thr_yield
    j x_wait_child
x_child_done:
    la a0, x_buf
    la a1, x_src
    li a2, X_COPY_SIZE
    call mem_cmp
    t_eqi a0, 0, 82
    li t1, VRAM_OAM + 9 * OAM_ENTRY_SIZE
    lw t0, 0(t1)
    t_eqi t0, OAM_ENABLE | 33 | (44 << 11), 83
    call x_guard_ok
    t_eqi a0, 0, 84

    ; ----- oam_clear (id 90)
    call oam_clear
    mv a0, s0
    li a1, VRAM_OAM_SIZE
    call x_or
    t_eqi a0, 0, 90

    ; ----- t_call_keep (ids 100-233)
    t_call_keep oam_clear, 100
    li a0, 12
    li a1, -3
    li a2, 9
    li a3, OAM_ENABLE
    li a4, 0x77
    t_call_keep oam_set, 120
    li a0, 12
    li a1, 4
    li a2, -5
    t_call_keep oam_move, 140
    li a0, 12
    t_call_keep oam_hide, 160
    li a0, 12
    t_call_keep oam_show, 180
    t_call_keep oam_flush, 200
    t_call_keep oam_flush_wait, 220

    ; ----- t_no_yield (ids 300-304)
    t_spin_start
    t_no_yield oam_clear, 300
    li a0, 12
    li a1, -3
    li a2, 9
    li a3, OAM_ENABLE
    li a4, 0x77
    t_no_yield oam_set, 301
    li a0, 12
    li a1, 4
    li a2, -5
    t_no_yield oam_move, 302
    li a0, 12
    t_no_yield oam_hide, 303
    li a0, 12
    t_no_yield oam_show, 304

    ; checks run: 4 + 6 + 4 + 6 + 4 + 4 * 3 + 3 + 5 + 5 + 1 + 7 * 14 + 5 = 153
    la t0, t_result
    lw t1, T_RUN(t0)
    t_eqi t1, 153, 400
    t_end

.include "oam.s"

; right after oam_shadow: oam_set(2047) and index 2048 must not touch it
.bss
.align 3
x_guard:    .space 8

.text
.align 2
.include "mem.s"
.include "thread.s"
