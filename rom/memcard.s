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
; @brief    NATOGA32 boot ROM: memory card filesystem (13 3.11-3.15)
;
; Included from boot.s. Card RAM (CR_*, rom.inc) is M only: the routines
; here run in M with MPRV = 0, except where a routine says otherwise.

;----- mc_boot_init: game state in Card RAM, at the end of the splash (13 3.14)
; Reads the game ID (IHDR +0x38) and the game IDs of the first MCRD chunk
; (1-16 IDs, 8 bytes each) into the game state, empties the card state and
; the handle table, releases the mutex, then sets GS_INIT. An MCRD chunk
; whose length is not a multiple of 8, 0 or more than 128 bytes counts as no
; MCRD. The card is not read here: it is mounted by the first call.
; Uses a0-a7, t0-t6 (calls dma_run)

mc_boot_init:
    addi sp, sp, -16
    sw ra, 12(sp)

    ; the zero block must be all 0: Card RAM is not guaranteed 0 after a reset
    li t0, CR_ZERO
    li t1, CR_ZERO + MC_BLOCK_SIZE
mc_boot_init_zero:
    sw zero, 0(t0)
    addi t0, t0, 4
    bne t0, t1, mc_boot_init_zero

    ; card state: not mounted, mutex free, handle table empty
    li t0, CR_CARD
    sw zero, CS_MOUNTED(t0)
    li t1, CR_MUTEX
    sw zero, 0(t1)
    li t0, CR_HANDLES
    addi t1, t0, 256
mc_boot_init_handles:
    sw zero, 0(t0)
    addi t0, t0, 4
    bne t0, t1, mc_boot_init_handles

    ; game ID: 0 = none
    li t0, IHDR_GAME_ID
    lw t1, 0(t0)
    lw t2, 4(t0)
    li t3, CR_GAME
    sw t1, GS_ID(t3)
    sw t2, (GS_ID + 4)(t3)
    sw zero, GS_MCRD_COUNT(t3)

    ; first MCRD entry of INDX: a1 = its asset id, a4 = its length
    li t0, CART_REGS
    lw t0, CART_INDX_COUNT(t0)
    li a1, 0
mc_boot_init_find:
    bgeu a1, t0, mc_boot_init_done      ; no MCRD
    slli t1, a1, INDX_ENTRY_SHIFT
    li t2, MMAP_CART_HEADER + CH_INDX
    add t1, t1, t2
    lw t2, INDX_TYPE(t1)
    li t3, INDX_MCRD
    beq t2, t3, mc_boot_init_found
    addi a1, a1, 1
    j mc_boot_init_find

    ; 8 to 128 bytes, a multiple of 8: copied to GS_MCRD by channel 0
mc_boot_init_found:
    lw a4, INDX_LENGTH(t1)
    beqz a4, mc_boot_init_done
    andi t2, a4, 7
    bnez t2, mc_boot_init_done
    li t2, MCRD_MAX_BYTES
    bgtu a4, t2, mc_boot_init_done
    li a0, DMA_CART_REGS
    li a2, 0
    li a3, CR_GAME + GS_MCRD
    li a5, DMA_CTL_START
    li a6, HW_DMA0
    call dma_run
    bnez a0, mc_boot_init_done          ; refused: no MCRD
    srli a4, a4, 3                      ; dma_run keeps a4
    li t3, CR_GAME
    sw a4, GS_MCRD_COUNT(t3)

mc_boot_init_done:
    li t3, CR_GAME
    li t0, 1
    sw t0, GS_INIT(t3)
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

;----- Mutex (13 3.12): every card syscall holds it from its start to its return
; Threads are cooperative: nothing runs between the test and the set. A thread
; that finds the mutex taken sleeps on the mutex word's address, then tests
; again (a wake may be spurious). They use t0 and t1 only.

mc_lock:
    li t0, MC_MUTEX_KEY
mc_lock_try:
    lw t1, 0(t0)
    beqz t1, mc_lock_take
    sleep.t t0, zero
    j mc_lock_try
mc_lock_take:
    li t1, 1
    sw t1, 0(t0)
    ret

mc_unlock:
    li t0, MC_MUTEX_KEY
    sw zero, 0(t0)
    wake.t t0
    ret

;----- mc_return(a0 = result): the end of every card syscall
; Jumped to once the routine has restored its registers and its stack: unlocks,
; then returns to the dispatcher with a0. Uses t0, t1

mc_return:
    j mc_unlock

; The other parts, in this order (the order of the ROM image):
.include "memcard_cache.s"              ; FAT and directory caches, metadata write-back
.include "memcard_check.s"              ; check and repair of a dirty card
.include "memcard_io.s"                 ; card commands, DMA, block I/O, CRC-32
.include "memcard_mount.s"              ; card layouts, header check, mount
.include "memcard_read.s"               ; mc_info, mc_list, mc_load
.include "memcard_write.s"              ; mc_save, mc_delete
.include "memcard_handle.s"             ; handles, mc_create, mc_write, mc_close
