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
; @brief    NATOGA32 SDK memory and strings: mem_*, str_* (16 3.12)
;
; Every routine follows the SDK calling convention (16 3.2): it changes only
; a0-a7, t0-t6 and ra, uses no stack, and runs to its end without giving the
; CPU away, except mem_dma_copy (it sleeps on HW_DMA3).

.ifndef SDK_MEM
.define SDK_MEM

.include "n32sdk.inc"
.include "debug.s"

; registers of DMA channel 3 (memory to memory)
.equ MEM__DMA_REGS, IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE + DMA_CH_BASE + DMA_CH_MEM * DMA_CH_SIZE

.rodata
.align 3
mem__msg_refused:
    .string "mem_dma_copy: refused"

.text
.align 2

;----- mem_copy(a0 = dst, a1 = src, a2 = n) -> a0 = dst. The ranges must not
; overlap (mem_move does). Words while dst and src are 4-aligned and 4 bytes
; or more are left, then bytes; bytes only when either one is misaligned (a
; misaligned word access faults). Changes t0, t1, a1, a2.
.global mem_copy
mem_copy:
    mv t0, a0
    or t1, a0, a1
    andi t1, t1, 3
    bnez t1, mem__copy_bytes
mem__copy_words:
    sltiu t1, a2, 4
    bnez t1, mem__copy_bytes
    lw t1, 0(a1)
    sw t1, 0(t0)
    addi a1, a1, 4
    addi t0, t0, 4
    addi a2, a2, -4
    j mem__copy_words
mem__copy_bytes:
    beqz a2, mem__copy_done
    lbu t1, 0(a1)
    sb t1, 0(t0)
    addi a1, a1, 1
    addi t0, t0, 1
    addi a2, a2, -1
    j mem__copy_bytes
mem__copy_done:
    ret

;----- mem_move(a0 = dst, a1 = src, a2 = n) -> a0 = dst. The ranges may
; overlap: forward (mem_copy) when dst <= src, else backward from the end.
; Backward, with dst and src 4-aligned: the n mod 4 last bytes first, then
; words; else bytes only. Changes t0, t1, a1, a2.
.global mem_move
mem_move:
    bleu a0, a1, mem_copy
    or t1, a0, a1
    andi t1, t1, 3
    add t0, a0, a2                  ; t0, a1: one past the end
    add a1, a1, a2
    bnez t1, mem__move_bytes
mem__move_tail:
    andi t1, a2, 3
    beqz t1, mem__move_words
    addi a1, a1, -1
    addi t0, t0, -1
    lbu t1, 0(a1)
    sb t1, 0(t0)
    addi a2, a2, -1
    j mem__move_tail
mem__move_words:
    beqz a2, mem__move_done
    addi a1, a1, -4
    addi t0, t0, -4
    lw t1, 0(a1)
    sw t1, 0(t0)
    addi a2, a2, -4
    j mem__move_words
mem__move_bytes:
    beqz a2, mem__move_done
    addi a1, a1, -1
    addi t0, t0, -1
    lbu t1, 0(a1)
    sb t1, 0(t0)
    addi a2, a2, -1
    j mem__move_bytes
mem__move_done:
    ret

;----- mem_set(a0 = dst, a1 = byte, a2 = n) -> a0 = dst. Only the low byte of
; a1 is used. Words while dst is 4-aligned and 4 bytes or more are left, then
; bytes. Changes t0, t1, a1, a2.
.global mem_set
mem_set:
    mv t0, a0
    andi a1, a1, 0xFF
    andi t1, a0, 3
    bnez t1, mem__set_bytes
    slli t1, a1, 8                  ; the byte in the 4 bytes of a word
    or t1, t1, a1
    slli a1, t1, 16
    or a1, a1, t1
mem__set_words:
    sltiu t1, a2, 4
    bnez t1, mem__set_bytes
    sw a1, 0(t0)
    addi t0, t0, 4
    addi a2, a2, -4
    j mem__set_words
mem__set_bytes:
    beqz a2, mem__set_done
    sb a1, 0(t0)
    addi t0, t0, 1
    addi a2, a2, -1
    j mem__set_bytes
mem__set_done:
    ret

;----- mem_cmp(a0 = a, a1 = b, a2 = n) -> a0 = 0 when the n bytes are equal,
; else a[i] - b[i] at the first difference (unsigned bytes: < 0 or > 0).
; Changes t0, t1, a1, a2.
.global mem_cmp
mem_cmp:
    beqz a2, mem__cmp_equal
    lbu t0, 0(a0)
    lbu t1, 0(a1)
    bne t0, t1, mem__cmp_differ
    addi a0, a0, 1
    addi a1, a1, 1
    addi a2, a2, -1
    j mem_cmp
mem__cmp_differ:
    sub a0, t0, t1
    ret
mem__cmp_equal:
    li a0, 0
    ret

;----- mem_dma_copy(a0 = dst, a1 = src, a2 = n) -> a0 = dst. Copies with DMA
; channel 3, memmove-like (08 3.6). Gives the CPU away: sleeps on HW_DMA3 while
; the channel is busy (shared with oam_flush, other threads and the ROM), then
; until its own copy ends. n = 0 returns at once. A refused start (a range the
; thread may not read or write, 08 3.4) calls dbg_fail("mem_dma_copy: refused"):
; the error code is read right after the start store, as a later read may show
; another thread's start. SRC_OFFSET is set to 0 (channel 3 requires it).
; Changes t0-t2.
.global mem_dma_copy
mem_dma_copy:
    beqz a2, mem__dma_done
    li t0, MEM__DMA_REGS
    li t2, HW_DMA3
mem__dma_idle:
    lw t1, DMA_STATUS(t0)
    andi t1, t1, DMA_STATUS_BUSY
    beqz t1, mem__dma_start
    sleep.t t2, zero                ; a wake may be spurious: check again
    j mem__dma_idle
mem__dma_start:
    sw a1, DMA_SRC(t0)
    sw zero, DMA_SRC_OFFSET(t0)
    sw a0, DMA_DST(t0)
    sw a2, DMA_LEN(t0)
    li t1, DMA_CTL_START
    sw t1, DMA_CTL(t0)
    lw t1, DMA_STATUS(t0)
    srli t1, t1, DMA_STATUS_ERROR_SHIFT
    andi t1, t1, 0xFF
    bnez t1, mem__dma_refused
mem__dma_wait:
    lw t1, DMA_STATUS(t0)
    andi t1, t1, DMA_STATUS_BUSY
    beqz t1, mem__dma_done
    sleep.t t2, zero
    j mem__dma_wait
mem__dma_done:
    ret
mem__dma_refused:
    la a0, mem__msg_refused
    call dbg_fail                   ; never returns

;----- str_len(a0 = s) -> a0 = number of bytes before the 0. Changes t0, t1.
.global str_len
str_len:
    mv t0, a0
str__len_loop:
    lbu t1, 0(t0)
    beqz t1, str__len_done
    addi t0, t0, 1
    j str__len_loop
str__len_done:
    sub a0, t0, a0
    ret

;----- str_cmp(a0 = a, a1 = b) -> a0 = 0 when equal, else a[i] - b[i] at the
; first difference (unsigned bytes: < 0 or > 0). Changes t0, t1, a1.
.global str_cmp
str_cmp:
    lbu t0, 0(a0)
    lbu t1, 0(a1)
    bne t0, t1, str__cmp_differ
    beqz t0, str__cmp_equal
    addi a0, a0, 1
    addi a1, a1, 1
    j str_cmp
str__cmp_differ:
    sub a0, t0, t1
    ret
str__cmp_equal:
    li a0, 0
    ret

;----- str_copy(a0 = dst, a1 = src, a2 = max) -> a0 = length of src. Copies at
; most max - 1 bytes and always ends dst with a 0; max = 0 writes nothing.
; Changes t0-t2, a2.
.global str_copy
str_copy:
    li t0, 0                        ; t0 = index
    beqz a2, str__copy_count
    addi a2, a2, -1                 ; a2 = bytes that may be copied
str__copy_loop:
    beq t0, a2, str__copy_cut
    add t1, a1, t0
    lbu t2, 0(t1)
    add t1, a0, t0
    sb t2, 0(t1)
    beqz t2, str__copy_done         ; the 0 is copied: t0 = length
    addi t0, t0, 1
    j str__copy_loop
str__copy_cut:
    add t1, a0, t0
    sb zero, 0(t1)
str__copy_count:                    ; the rest of src, for the length
    add t1, a1, t0
    lbu t2, 0(t1)
    beqz t2, str__copy_done
    addi t0, t0, 1
    j str__copy_count
str__copy_done:
    mv a0, t0
    ret

;----- str_chr(a0 = s, a1 = c) -> a0 = address of the first byte c in s, or 0
; when there is none. c = 0 finds the terminating 0 (as in C). Only the low
; byte of a1 is used. Changes t0, a1.
.global str_chr
str_chr:
    andi a1, a1, 0xFF
str__chr_loop:
    lbu t0, 0(a0)
    beq t0, a1, str__chr_found
    beqz t0, str__chr_none
    addi a0, a0, 1
    j str__chr_loop
str__chr_none:
    li a0, 0
str__chr_found:
    ret

.endif
