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
; @brief    NATOGA32 boot ROM: memory card layouts, header check and mount (13 3.9, 3.14)
;
; Included from memcard.s (see its file order). Card RAM is M only: MPRV = 0
; unless a routine says otherwise.

;----- Card layouts (13 3.9): per type 0-3 (16, 32, 64, 128 MiB), four halves:
; blocks, FAT blocks, directory start, data start

.align 2
mc_layouts:
    .half 4096, 2, 3, 19
    .half 8192, 4, 5, 21
    .half 16384, 8, 9, 25
    .half 32768, 16, 17, 33

;----- mc_check_header: is the block in CR_HEADER a valid header (13 3.9)?
; The rules of checkHeader in n32card: magic and version, type 0-3, layout
; fields of the type, reserved fields 0, header CRC, and MH_BLOCKS equal to the
; blocks of the card in the slot (the image size rule).
; returns a0 = 0 and a1 = the layout row of the type, or a0 = MC_ERR_FORMAT.
; Uses a0-a2, t0-t3 (calls crc32_sw)

mc_check_header:
    addi sp, sp, -16
    sw ra, 12(sp)
    li t0, CR_HEADER

    ; magic, version, type
    lw t1, MH_MAGIC(t0)
    li t2, MC_MAGIC
    bne t1, t2, mc_check_header_bad
    lbu t1, MH_VERSION(t0)
    li t2, MC_VERSION
    bne t1, t2, mc_check_header_bad
    lbu t1, MH_TYPE(t0)
    li t2, 3
    bgtu t1, t2, mc_check_header_bad

    ; layout fields = the row of the type
    slli t1, t1, 3
    la a1, mc_layouts
    add a1, a1, t1
    lhu t1, MH_BLOCKS(t0)
    lhu t2, 0(a1)
    bne t1, t2, mc_check_header_bad
    lhu t1, MH_FAT_START(t0)
    li t2, 1
    bne t1, t2, mc_check_header_bad
    lhu t1, MH_FAT_COUNT(t0)
    lhu t2, 2(a1)
    bne t1, t2, mc_check_header_bad
    lhu t1, MH_DIR_START(t0)
    lhu t2, 4(a1)
    bne t1, t2, mc_check_header_bad
    lhu t1, MH_DIR_COUNT(t0)
    li t2, MC_DIR_BLOCKS
    bne t1, t2, mc_check_header_bad
    lhu t1, MH_DATA_START(t0)
    lhu t2, 6(a1)
    bne t1, t2, mc_check_header_bad

    ; reserved fields: 0
    lhu t1, MH_RESERVED1(t0)
    bnez t1, mc_check_header_bad
    addi t1, t0, MH_RESERVED2
    addi t2, t0, MH_CRC
mc_check_header_reserved:
    lw t3, 0(t1)
    bnez t3, mc_check_header_bad
    addi t1, t1, 4
    bne t1, t2, mc_check_header_reserved

    ; the image size rule: the card has the blocks of its type
    li t1, MC_REGS
    lw t1, MC_BLOCKS(t1)
    lhu t2, MH_BLOCKS(t0)
    bne t1, t2, mc_check_header_bad

    ; header CRC over the bytes before it
    mv a0, t0
    li a1, MH_CRC
    li a2, 0
    call crc32_sw
    li t0, CR_HEADER
    lw t1, MH_CRC(t0)
    bne a0, t1, mc_check_header_bad

    ; a1 is lost by the CRC call: the row again
    lbu t1, MH_TYPE(t0)
    slli t1, t1, 3
    la a1, mc_layouts
    add a1, a1, t1
    li a0, 0
    j mc_check_header_end
mc_check_header_bad:
    li a0, MC_ERR_FORMAT
mc_check_header_end:
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

;----- mc_mount: the card is mounted, or mounts it (13 3.12 Mount)
; 0. mounted and not changed: nothing to do.
; 1. changed: every open handle is stale (mc_stale_all, also for any full
;    mount), ACK, mounted = 0.
; 2. no card: MC_ERR_NO_CARD.
; 3. READ block 0 into CR_HEADER, valid header or MC_ERR_FORMAT; write-protect
;    flag from the status.
; 4. FAT and directory caches, card state fields, free blocks counted from the
;    FAT cache (mc_check rebuilds the count when it runs).
; 5. dirty flag set: mc_check.
; 6. mounted = 1.
; Any error leaves CS_MOUNTED = 0. The caller holds the mutex.
; returns a0 = 0, MC_ERR_NO_CARD, MC_ERR_FORMAT, MC_ERR_CHANGED or MC_ERR_IO.
; Uses a0-a5, t0-t6

mc_mount:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s0, 8(sp)
    li s0, CR_CARD

    ; steps 0 and 1
    li t0, MC_REGS
    lw t1, MC_STATUS(t0)
    andi t2, t1, MC_STATUS_CHANGED
    bnez t2, mc_mount_full
    lw t2, CS_MOUNTED(s0)
    beqz t2, mc_mount_full
    li a0, 0
    j mc_mount_ret

    ; a full mount: every open handle is stale (the caches are read again)
mc_mount_full:
    call mc_stale_all
    li t0, MC_REGS
    lw t1, MC_STATUS(t0)
    andi t2, t1, MC_STATUS_CHANGED
    beqz t2, mc_mount_present
    li t2, MC_CMD_ACK
    sw t2, MC_COMMAND(t0)
    sw zero, CS_MOUNTED(s0)

    ; step 2: the status after the ACK is the one of the card to mount
mc_mount_present:
    li t0, MC_REGS
    lw t1, MC_STATUS(t0)
    andi t2, t1, MC_STATUS_PRESENT
    beqz t2, mc_mount_no_card
    srli t2, t1, 3                      ; MC_STATUS_WP is bit 3
    andi t2, t2, 1
    sw t2, CS_WP(s0)

    ; step 3: header
    li a0, 0
    li a1, CR_HEADER
    call mc_read_block
    bnez a0, mc_mount_fail
    call mc_check_header
    bnez a0, mc_mount_fail

    ; step 4: card state, FAT and directory caches
    lhu t0, 0(a1)
    sw t0, CS_BLOCKS(s0)
    lhu t0, 2(a1)
    sw t0, CS_FAT_BLOCKS(s0)
    lhu t0, 4(a1)
    sw t0, CS_DIR_START(s0)
    lhu t0, 6(a1)
    sw t0, CS_DATA_START(s0)
    sw zero, CS_DIRTY_SET(s0)
    li t1, CR_HEADER
    lbu t0, MH_FLAGS(t1)
    andi t0, t0, MH_DIRTY
    sw t0, CS_WAS_DIRTY(s0)
    li a0, 1
    lw a1, CS_FAT_BLOCKS(s0)
    li a2, CR_FAT
    call mc_read_blocks
    bnez a0, mc_mount_fail
    lw a0, CS_DIR_START(s0)
    li a1, MC_DIR_BLOCKS
    li a2, CR_DIR
    call mc_read_blocks
    bnez a0, mc_mount_fail

    ; free blocks: the zero FAT entries of the data range
    call mc_count_free
    sw a0, CS_FREE(s0)

    ; step 5: a card left dirty is checked
    lw t0, CS_WAS_DIRTY(s0)
    beqz t0, mc_mount_done
    call mc_check
    bnez a0, mc_mount_fail

    ; step 6
mc_mount_done:
    li t0, 1
    sw t0, CS_MOUNTED(s0)
    li a0, 0
    j mc_mount_ret

mc_mount_no_card:
    li a0, MC_ERR_NO_CARD
mc_mount_fail:
    sw zero, CS_MOUNTED(s0)
mc_mount_ret:
    lw ra, 12(sp)
    lw s0, 8(sp)
    addi sp, sp, 16
    ret
