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
; @brief    NATOGA32 boot ROM: memory card FAT and directory caches, metadata write-back (13 3.11-3.13)
;
; Included from memcard.s (see its file order). Card RAM is M only: MPRV = 0
; unless a routine says otherwise.

;----- mc_fat(a0 = block): the FAT entry of a block, from the cache
; returns a0 = the entry. Uses a0, t0

mc_fat:
    slli t0, a0, 1
    li a0, CR_FAT
    add t0, t0, a0
    lhu a0, 0(t0)
    ret

;----- mc_set_fat(a0 = block, a1 = value): sets a FAT entry in the cache
; The FAT cache block that holds it is marked changed in CS_DIRTY_SET (bit
; block >> 11), unless the value is the same. Keeps a0, a1. Uses t0-t2

mc_set_fat:
    li t0, CR_FAT
    slli t1, a0, 1
    add t0, t0, t1
    lhu t2, 0(t0)
    beq t2, a1, mc_set_fat_end
    sh a1, 0(t0)
    srli t1, a0, 11                     ; 2048 entries per FAT block
    li t2, 1
    sll t2, t2, t1
    li t0, CR_CARD
    lw t1, CS_DIRTY_SET(t0)
    or t1, t1, t2
    sw t1, CS_DIRTY_SET(t0)
mc_set_fat_end:
    ret

;----- mc_dir_touch(a0 = slot): marks the directory block of a slot changed
; Bit 16 + (slot >> 6) of CS_DIRTY_SET (64 entries per block). Keeps a0. Uses t0-t2

mc_dir_touch:
    srli t1, a0, 6
    addi t1, t1, 16
    li t2, 1
    sll t2, t2, t1
    li t0, CR_CARD
    lw t1, CS_DIRTY_SET(t0)
    or t1, t1, t2
    sw t1, CS_DIRTY_SET(t0)
    ret

;----- mc_free_entry(a0 = slot): the 64 bytes of a directory entry set to 0
; In the cache, the block marked changed. Keeps a0. Uses t0-t2

mc_free_entry:
    slli t0, a0, 6
    li t1, CR_DIR
    add t0, t0, t1
    addi t1, t0, MC_ENT_SIZE_BYTES
mc_free_entry_zero:
    sw zero, 0(t0)
    addi t0, t0, 4
    bne t0, t1, mc_free_entry_zero
    j mc_dir_touch

;----- mc_flush_meta: writes the changed FAT and directory blocks (13 3.13)
; The FAT blocks first, then the directory blocks, ascending: the bits of
; CS_DIRTY_SET in order, each cleared once its block is written. Stops at the
; first error (its bit stays set).
; returns a0 = 0, MC_ERR_CHANGED or MC_ERR_IO. Uses a0-a5, t0-t4 (s0 saved)

mc_flush_meta:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s0, 8(sp)
    li s0, 0
mc_flush_meta_next:
    li t0, 32
    beq s0, t0, mc_flush_meta_ok
    li t0, CR_CARD
    lw t1, CS_DIRTY_SET(t0)
    srl t2, t1, s0
    andi t2, t2, 1
    beqz t2, mc_flush_meta_skip
    li t3, 16
    bgeu s0, t3, mc_flush_meta_dir

    ; FAT block s0 of the cache = card block 1 + s0
    slli a0, s0, 12
    li t3, CR_FAT
    add a0, a0, t3
    addi a1, s0, 1
    j mc_flush_meta_write

    ; directory block s0 - 16
mc_flush_meta_dir:
    addi t3, s0, -16
    slli a0, t3, 12
    li t4, CR_DIR
    add a0, a0, t4
    lw a1, CS_DIR_START(t0)
    add a1, a1, t3
mc_flush_meta_write:
    call mc_write_block
    bnez a0, mc_flush_meta_end
    li t0, CR_CARD
    lw t1, CS_DIRTY_SET(t0)
    li t2, 1
    sll t2, t2, s0
    not t2, t2
    and t1, t1, t2
    sw t1, CS_DIRTY_SET(t0)
mc_flush_meta_skip:
    addi s0, s0, 1
    j mc_flush_meta_next
mc_flush_meta_ok:
    li a0, 0
mc_flush_meta_end:
    lw ra, 12(sp)
    lw s0, 8(sp)
    addi sp, sp, 16
    ret

;----- mc_write_header(a0 = flags, a1 = free, a2 = next sequence): block 0 (13 3.13)
; Sets the fields in CR_HEADER, seals the header CRC, writes the block. The
; FLUSH is the caller's.
; returns a0 = 0, MC_ERR_CHANGED or MC_ERR_IO. Uses a0-a5, t0-t3 (calls crc32_sw)

mc_write_header:
    addi sp, sp, -16
    sw ra, 12(sp)
    li t0, CR_HEADER
    sh a0, MH_FLAGS(t0)
    sh a1, MH_FREE(t0)
    sw a2, MH_NEXT_SEQ(t0)
    mv a0, t0
    li a1, MH_CRC
    li a2, 0
    call crc32_sw
    li t0, CR_HEADER
    sw a0, MH_CRC(t0)
    li a0, CR_HEADER
    li a1, 0
    call mc_write_block
    lw ra, 12(sp)
    addi sp, sp, 16
    ret
