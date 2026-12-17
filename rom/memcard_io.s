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
; @brief    NATOGA32 boot ROM: memory card commands, page-buffer DMA, block I/O and CRC-32 (13 3.4, 3.12)
;
; Included from memcard.s (see its file order). Card RAM is M only: MPRV = 0
; unless a routine says otherwise.

;----- mc_cmd(a0 = command, a1 = block): one card command, waited for (13 3.4, 3.12)
; Sleeps on HW_MEMCARD until the device is not busy (every wake is checked
; again), then reads the error code. The code is kept in CS_DEV_ERR, and an
; error leaves CS_MOUNTED = 0.
; returns a0 = 0, MC_ERR_CHANGED (device code 5, or 1: the card was removed)
; or MC_ERR_IO. Keeps a1-a7, uses t0-t2

mc_cmd:
    li t0, MC_REGS
    sw a1, MC_BLOCK(t0)
    sw a0, MC_COMMAND(t0)
mc_cmd_wait:
    lw t1, MC_STATUS(t0)
    andi t2, t1, MC_STATUS_BUSY
    beqz t2, mc_cmd_done
    li t2, HW_MEMCARD
    sleep.t t2, zero
    j mc_cmd_wait
mc_cmd_done:
    srli t1, t1, MC_STATUS_ERROR_SHIFT
    andi t1, t1, 0xFF
    li a0, 0
    beqz t1, mc_cmd_ret
    li t2, CR_CARD
    sw t1, CS_DEV_ERR(t2)
    sw zero, CS_MOUNTED(t2)                 ; a failed command leaves the card unmounted
    li t2, MC_DEV_ERR_CHANGED
    li a0, MC_ERR_CHANGED
    beq t1, t2, mc_cmd_ret
    li t2, MC_DEV_ERR_NO_CARD               ; a command is only sent on a mounted card:
    beq t1, t2, mc_cmd_ret                  ; no card now means it was removed (3.15)
    li a0, MC_ERR_IO
mc_cmd_ret:
    ret

;----- mc_dma(a0 = DMA_CTL, a1 = SRC, a2 = SRC_OFFSET, a3 = DST, a4 = LEN, a5 = game buffer)
; One transfer on channel 1 (the page buffer), started in M and waited for like
; dma_run. When a5 = 1 the memory side is a game buffer: MPRV = 1 with MPP = U
; only around the DMA_CTL start store, so the buffer is checked with U rights
; (14 3.9). A refused start on a game buffer (code 3 or 4) is fatal: the game
; passed a bad pointer (dma_refused, ADDR = that pointer).
; returns a0 = 0 or MC_ERR_IO (the code is kept in CS_DEV_ERR). Keeps a1-a5 (the fatal
; path does not return), uses t0-t3

mc_dma:
    li t0, DMA_CARD_REGS
mc_dma_idle:
    lw t1, DMA_STATUS(t0)
    andi t1, t1, DMA_STATUS_BUSY
    beqz t1, mc_dma_start
    li t2, HW_DMA1
    sleep.t t2, zero
    j mc_dma_idle
mc_dma_start:
    sw a1, DMA_SRC(t0)
    sw a2, DMA_SRC_OFFSET(t0)
    sw a3, DMA_DST(t0)
    sw a4, DMA_LEN(t0)
    beqz a5, mc_dma_go_m
    li t1, MSTATUS_MPP
    csrc CSR_MSTATUS, t1
    li t1, MSTATUS_MPRV
    csrs CSR_MSTATUS, t1
    sw a0, DMA_CTL(t0)
    csrc CSR_MSTATUS, t1
    j mc_dma_started
mc_dma_go_m:
    sw a0, DMA_CTL(t0)
mc_dma_started:
    lw t1, DMA_STATUS(t0)               ; the code is read right after the start
    srli t2, t1, DMA_STATUS_ERROR_SHIFT
    andi t2, t2, 0xFF
    bnez t2, mc_dma_error
mc_dma_wait:
    andi t1, t1, DMA_STATUS_BUSY
    beqz t1, mc_dma_ok
    li t2, HW_DMA1
    sleep.t t2, zero
    lw t1, DMA_STATUS(t0)
    j mc_dma_wait
mc_dma_ok:
    li a0, 0
    ret
mc_dma_error:
    li t3, CR_CARD
    sw t2, CS_DEV_ERR(t3)
    beqz a5, mc_dma_io
    li t3, DMA_ERR_SRC
    beq t2, t3, mc_dma_bad_ptr
    li t3, DMA_ERR_DST
    bne t2, t3, mc_dma_io
mc_dma_bad_ptr:
    andi t3, a0, DMA_CTL_DIR            ; the game pointer is SRC to the device, DST from it
    bnez t3, mc_dma_fatal
    mv a1, a3
mc_dma_fatal:
    mv a0, t2
    j dma_refused
mc_dma_io:
    li t3, CR_CARD
    sw zero, CS_MOUNTED(t3)                 ; like mc_cmd: a failed transfer unmounts
    li a0, MC_ERR_IO
    ret

;----- mc_read_block(a0 = block, a1 = Card RAM destination): one card block
; READ, then channel 1 page buffer -> Card RAM (4096 bytes)
; returns a0 = 0, MC_ERR_CHANGED or MC_ERR_IO. Uses a0-a5, t0-t3

mc_read_block:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s0, 8(sp)
    mv s0, a1
    li t0, MC_REGS
    li t1, MC_BLOCK_SIZE
    sw t1, MC_LENGTH(t0)
    mv a1, a0
    li a0, MC_CMD_READ
    call mc_cmd
    bnez a0, mc_read_block_end
    li a0, DMA_CTL_START
    li a1, 0
    li a2, 0
    mv a3, s0
    li a4, MC_BLOCK_SIZE
    li a5, 0
    call mc_dma
mc_read_block_end:
    lw ra, 12(sp)
    lw s0, 8(sp)
    addi sp, sp, 16
    ret

;----- mc_write_block(a0 = Card RAM source, a1 = block): one card block
; channel 1 Card RAM -> page buffer, then WRITE (4096 bytes)
; returns a0 = 0, MC_ERR_CHANGED or MC_ERR_IO. Uses a0-a5, t0-t3

mc_write_block:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s0, 8(sp)
    mv s0, a1
    mv a1, a0
    li a0, DMA_CTL_START + DMA_CTL_DIR
    li a2, 0
    li a3, 0
    li a4, MC_BLOCK_SIZE
    li a5, 0
    call mc_dma
    bnez a0, mc_write_block_end
    li t0, MC_REGS
    li t1, MC_BLOCK_SIZE
    sw t1, MC_LENGTH(t0)
    li a0, MC_CMD_WRITE
    mv a1, s0
    call mc_cmd
mc_write_block_end:
    lw ra, 12(sp)
    lw s0, 8(sp)
    addi sp, sp, 16
    ret

;----- mc_read_blocks(a0 = first block, a1 = count, a2 = Card RAM destination)
; count blocks one after the other; stops at the first error
; returns a0 = 0 or the error of mc_read_block. Uses a0-a5, t0-t3

mc_read_blocks:
    addi sp, sp, -32
    sw ra, 28(sp)
    sw s0, 24(sp)
    sw s1, 20(sp)
    sw s2, 16(sp)
    mv s0, a0
    mv s1, a1
    mv s2, a2
    li a0, 0
mc_read_blocks_next:
    beqz s1, mc_read_blocks_end
    mv a0, s0
    mv a1, s2
    call mc_read_block
    bnez a0, mc_read_blocks_end
    addi s0, s0, 1
    addi s1, s1, -1
    li t0, MC_BLOCK_SIZE
    add s2, s2, t0
    j mc_read_blocks_next
mc_read_blocks_end:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    addi sp, sp, 32
    ret

;----- crc32_sw(a0 = address, a1 = length, a2 = crc): CRC-32 in software
; Bitwise, zlib form (polynomial 0xEDB88320, crc 0 to start): for the 124
; bytes of a header only, the file CRCs come from the CRC unit (13 3.6).
; returns a0 = the CRC (a0, a1 and a2 are changed). Uses a0-a2, t0-t3

crc32_sw:
    not a2, a2
    add a1, a0, a1                      ; end
    li t3, 0xEDB88320
crc32_sw_byte:
    beq a0, a1, crc32_sw_end
    lbu t0, 0(a0)
    addi a0, a0, 1
    xor a2, a2, t0
    li t1, 8
crc32_sw_bit:
    andi t2, a2, 1
    srli a2, a2, 1
    beqz t2, crc32_sw_next
    xor a2, a2, t3
crc32_sw_next:
    addi t1, t1, -1
    bnez t1, crc32_sw_bit
    j crc32_sw_byte
crc32_sw_end:
    not a0, a2
    ret
