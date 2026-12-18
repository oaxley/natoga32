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
; @brief    NATOGA32 boot ROM: memory card syscalls that write: mc_save, mc_delete (13 3.13, 3.15)
;
; Included from memcard.s (see its file order). Card RAM is M only: MPRV = 0
; unless a routine says otherwise.

;----- mc_count_free: the zero FAT entries of the data range, from the FAT cache
; returns a0 = the count. Uses a0, t0-t4

mc_count_free:
    li t0, CR_CARD
    lw t1, CS_DATA_START(t0)
    lw t2, CS_BLOCKS(t0)
    li t3, CR_FAT
    slli t1, t1, 1
    add t1, t1, t3                      ; first data entry
    slli t2, t2, 1
    add t2, t2, t3                      ; end of the FAT entries
    li a0, 0
mc_count_free_next:
    bgeu t1, t2, mc_count_free_end
    lhu t4, 0(t1)
    bnez t4, mc_count_free_skip
    addi a0, a0, 1
mc_count_free_skip:
    addi t1, t1, 2
    j mc_count_free_next
mc_count_free_end:
    ret

;----- mc_find_free_block(a0 = first block to look at): the next free data block
; The lowest block >= a0 whose FAT entry is 0 (a0 >= CS_DATA_START).
; returns a0 = the block, 0 if there is none. Uses a0, t0-t4

mc_find_free_block:
    li t0, CR_CARD
    lw t1, CS_BLOCKS(t0)
    li t2, CR_FAT
    slli t3, a0, 1
    add t3, t3, t2
    slli t1, t1, 1
    add t1, t1, t2                      ; end of the FAT entries
mc_find_free_block_next:
    bgeu t3, t1, mc_find_free_block_none
    lhu t4, 0(t3)
    beqz t4, mc_find_free_block_found
    addi t3, t3, 2
    j mc_find_free_block_next
mc_find_free_block_found:
    sub a0, t3, t2
    srli a0, a0, 1
    ret
mc_find_free_block_none:
    li a0, 0
    ret

;----- mc_free_slot: the lowest free directory slot (state 0)
; returns a0 = the slot, -1 if the directory is full. Uses a0, t0-t2

mc_free_slot:
    li t0, CR_DIR
    li t1, CR_DIR + MC_DIR_ENTRIES * MC_ENT_SIZE_BYTES
mc_free_slot_next:
    bgeu t0, t1, mc_free_slot_none
    lbu t2, MC_ENT_STATE(t0)
    beqz t2, mc_free_slot_found
    addi t0, t0, MC_ENT_SIZE_BYTES
    j mc_free_slot_next
mc_free_slot_found:
    li a0, CR_DIR
    sub a0, t0, a0
    srli a0, a0, 6                      ; 64-byte entries
    ret
mc_free_slot_none:
    li a0, -1
    ret

;----- mc_max_seq: the highest sequence of the valid entries
; returns a0 = the sequence, 0 if there is no valid entry. Uses a0, t0-t3

mc_max_seq:
    li a0, 0
    li t0, CR_DIR
    li t1, CR_DIR + MC_DIR_ENTRIES * MC_ENT_SIZE_BYTES
    li t3, ENT_VALID
mc_max_seq_next:
    bgeu t0, t1, mc_max_seq_end
    lbu t2, MC_ENT_STATE(t0)
    bne t2, t3, mc_max_seq_skip
    lw t2, MC_ENT_SEQ(t0)
    bgeu a0, t2, mc_max_seq_skip
    mv a0, t2
mc_max_seq_skip:
    addi t0, t0, MC_ENT_SIZE_BYTES
    j mc_max_seq_next
mc_max_seq_end:
    ret

;----- mc_set_dirty: 13 3.13 step 1, the header written with the dirty flag set
; Nothing is written when the header cache already has the flag (fs.go setDirty).
; returns a0 = 0, MC_ERR_CHANGED or MC_ERR_IO. Uses a0-a5, t0-t3 (calls mc_write_header)

mc_set_dirty:
    addi sp, sp, -16
    sw ra, 12(sp)
    li t0, CR_HEADER
    lhu a0, MH_FLAGS(t0)
    andi t1, a0, MH_DIRTY
    beqz t1, mc_set_dirty_write
    li a0, 0
    j mc_set_dirty_end
mc_set_dirty_write:
    ori a0, a0, MH_DIRTY
    lhu a1, MH_FREE(t0)
    lw a2, MH_NEXT_SEQ(t0)
    call mc_write_header
mc_set_dirty_end:
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

;----- mc_drop(a0 = slot): a file removed, entry first, then its blocks (fs.go drop)
; The entry is zeroed and written; the chain is freed in the FAT cache (it stops
; at anything that is not a data link, like freeChain) and written. The read
; handles open on the slot are made stale first (mc_stale_slot). Saved:
; s0 block, s1 steps left, s2 FAT entry.
; returns a0 = 0, MC_ERR_CHANGED or MC_ERR_IO. Uses a0-a5, t0-t4 (mc_stale_slot: t0-t3)

mc_drop:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s0, 8(sp)
    sw s1, 4(sp)
    sw s2, 0(sp)
    call mc_stale_slot                  ; a0 is kept
    slli t0, a0, 6
    li t1, CR_DIR
    add t0, t0, t1
    lhu s0, MC_ENT_FIRST(t0)
    call mc_free_entry
    call mc_flush_meta
    bnez a0, mc_drop_end
    li t0, CR_CARD
    lw s1, CS_BLOCKS(t0)                ; a chain has fewer links than the card has blocks
mc_drop_next:
    beqz s1, mc_drop_flush
    li t0, CR_CARD
    lw t1, CS_DATA_START(t0)
    bltu s0, t1, mc_drop_flush
    lw t1, CS_BLOCKS(t0)
    bgeu s0, t1, mc_drop_flush
    mv a0, s0
    call mc_fat
    mv s2, a0
    beqz s2, mc_drop_flush              ; free or reserved: not a data link
    li t0, FAT_RESERVED
    beq s2, t0, mc_drop_flush
    mv a0, s0
    li a1, FAT_FREE
    call mc_set_fat
    li t0, FAT_END
    beq s2, t0, mc_drop_flush
    mv s0, s2
    addi s1, s1, -1
    j mc_drop_next
mc_drop_flush:
    call mc_flush_meta
mc_drop_end:
    lw ra, 12(sp)
    lw s0, 8(sp)
    lw s1, 4(sp)
    lw s2, 0(sp)
    addi sp, sp, 16
    ret

;----- mc_next_seq: the sequence of the next entry
; The header's next sequence, or the highest valid sequence + 1 when that is more.
; returns a0 = the sequence. Uses a0, t0-t3 (calls mc_max_seq)

mc_next_seq:
    addi sp, sp, -16
    sw ra, 12(sp)
    call mc_max_seq
    addi a0, a0, 1                      ; highest sequence + 1
    li t0, CR_HEADER
    lw t1, MH_NEXT_SEQ(t0)
    bgeu t1, a0, mc_next_seq_end
    mv t1, a0
mc_next_seq_end:
    mv a0, t1
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

;----- mc_copy_name(a0 = from, a1 = to): a name, Card RAM to Card RAM
; Copies MC_NAME_MAX bytes, word by word (both addresses word aligned).
; Keeps a0-a5. Uses t0-t3

mc_copy_name:
    mv t0, a0
    mv t1, a1
    addi t2, t1, MC_NAME_MAX
mc_copy_name_next:
    lw t3, 0(t0)
    sw t3, 0(t1)
    addi t0, t0, 4
    addi t1, t1, 4
    bne t1, t2, mc_copy_name_next
    ret

;----- mc_put_entry(a0 = slot, a1 = type, a2 = first block, a3 = size, a4 = sequence, a5 = CRC)
; 13 3.13 step 4: the slot gets a valid entry of the game's own ID (date and
; reserved: 0) and the name in CR_NAME; its directory block is marked changed.
; Keeps a0-a5. Uses t0-t6 (calls mc_free_entry, mc_copy_name)

mc_put_entry:
    addi sp, sp, -16
    sw ra, 12(sp)
    call mc_free_entry
    slli t0, a0, 6
    li t1, CR_DIR
    add t0, t0, t1
    li t1, ENT_VALID
    sb t1, MC_ENT_STATE(t0)
    sb a1, MC_ENT_TYPE(t0)
    sh a2, MC_ENT_FIRST(t0)
    sw a3, MC_ENT_SIZE(t0)
    li t1, CR_GAME
    lw t2, GS_ID(t1)
    sw t2, MC_ENT_OWNER(t0)
    lw t2, (GS_ID + 4)(t1)
    sw t2, (MC_ENT_OWNER + 4)(t0)
    sw a4, MC_ENT_SEQ(t0)
    sw a5, MC_ENT_CRC(t0)
    mv t5, a0
    mv t6, a1
    li a0, CR_NAME
    addi a1, t0, MC_ENT_NAME
    call mc_copy_name
    mv a0, t5
    mv a1, t6
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

;----- mc_writers: the open write handles that are not stale
; returns a0 = their number. Uses a0, t0-t3

mc_writers:
    li a0, 0
    li t0, CR_HANDLES
    li t1, CR_HANDLES + MC_HANDLES * MC_HANDLE_SIZE
mc_writers_next:
    bgeu t0, t1, mc_writers_end
    lw t2, HS_MODE(t0)
    li t3, HM_WRITE
    bne t2, t3, mc_writers_skip
    lw t2, HS_STALE(t0)
    bnez t2, mc_writers_skip
    addi a0, a0, 1
mc_writers_skip:
    addi t0, t0, MC_HANDLE_SIZE
    j mc_writers_next
mc_writers_end:
    ret

;----- mc_finish(a0 = next sequence): 13 3.13 step 6, the header, then FLUSH
; CS_FREE is counted again from the FAT cache. The header gets the free count,
; the next sequence and the dirty flag as it was at the start (CS_WAS_DIRTY), or
; set while a write handle is open (mc_writers): the FAT links of a stream are
; in the cache, and the blocks they take are orphans on the card until its close.
; The card is mounted again: the writes are done.
; returns a0 = 0, MC_ERR_CHANGED or MC_ERR_IO. Uses a0-a5, t0-t4 (s0 saved)

mc_finish:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s0, 8(sp)
    mv s0, a0
    call mc_count_free
    li t0, CR_CARD
    sw a0, CS_FREE(t0)
    mv a1, a0
    call mc_writers                     ; keeps a1
    li t0, CR_CARD
    lw t4, CS_WAS_DIRTY(t0)
    or t4, t4, a0
    li t1, CR_HEADER
    lhu a0, MH_FLAGS(t1)
    li t2, MH_DIRTY
    not t2, t2
    and a0, a0, t2
    beqz t4, mc_finish_header
    ori a0, a0, MH_DIRTY
mc_finish_header:
    mv a2, s0
    call mc_write_header
    bnez a0, mc_finish_end
    li a0, MC_CMD_FLUSH
    li a1, 0
    call mc_cmd
    bnez a0, mc_finish_end
    li t0, CR_CARD
    li t1, 1
    sw t1, CS_MOUNTED(t0)
mc_finish_end:
    lw ra, 12(sp)
    lw s0, 8(sp)
    addi sp, sp, 16
    ret

;----- mc_save (0x101, 13 3.13, 3.15): a0 = name, a1 = type, a2 = buffer, a3 = length
; Order: NO_ID (no lock), then the mutex (CR_NAME is per call, the other
; thread must not read a name in it while this call waits for the card), name
; (ARG), type (ARG): none of them mounts. Then mount, WP, the old file, FULL
; (the old file's blocks stay used until step 5), DIR_FULL, the sequence.
; Writes in the order of 3.13: (1) header dirty; (2) data blocks ascending, each
; DMA game buffer -> page buffer (the rest of a last block from CR_ZERO), then
; WRITE with MC_LENGTH = the file bytes in it, MC_CRC = 0 before the first;
; the FAT links are set in the cache only; (3) FAT blocks; (4) the entry
; (state 2) in the lowest free slot; (5) the old entry, then its chain; (6)
; header, FLUSH (mc_finish). CS_MOUNTED is 0 from step 2 to the end: any error
; (CHANGED, IO) leaves the card unmounted, and so does a game pointer refused
; by the DMA (fatal).
; Saved: s0 buffer pointer, s1 bytes left, s2 type, s3 name pointer -> old slot,
; s4 new slot, s5 sequence, s6 current block, s7 first block, s8 bytes of the
; current block -> data CRC, s9 length. Uses a0-a5, t0-t6
; returns 0 or an error

mc_save:
    addi sp, sp, -48
    sw ra, 44(sp)
    sw s0, 40(sp)
    sw s1, 36(sp)
    sw s2, 32(sp)
    sw s3, 28(sp)
    sw s4, 24(sp)
    sw s5, 20(sp)
    sw s6, 16(sp)
    sw s7, 12(sp)
    sw s8, 8(sp)
    sw s9, 4(sp)
    mv s3, a0
    mv s2, a1
    mv s0, a2
    mv s9, a3
    li a0, 0
    call mc_owner
    li t0, MC_ERR_NO_ID
    beq a0, t0, mc_save_args
    call mc_lock
    mv a0, s3
    call mc_read_name
    bnez a0, mc_save_end
    mv a0, s2
    call mc_check_type
    bnez a0, mc_save_end
    call mc_mount
    bnez a0, mc_save_end
    li t0, CR_CARD
    lw t1, CS_WP(t0)
    li a0, MC_ERR_WP
    bnez t1, mc_save_end

    ; the old file, the room: need = ceil(length / 4096), without overflow
    li a0, 0
    call mc_owner
    call mc_find
    mv s3, a0                           ; old slot or -1
    srli t0, s9, 12
    slli t1, s9, 20                     ; the low 12 bits, in the top
    snez t1, t1
    add t0, t0, t1
    li t1, CR_CARD
    lw t2, CS_FREE(t1)
    li a0, MC_ERR_FULL
    bgtu t0, t2, mc_save_end
    call mc_free_slot
    mv s4, a0
    li a0, MC_ERR_DIR_FULL
    bltz s4, mc_save_end
    call mc_next_seq
    mv s5, a0

    ; step 1 (unmounted from here: an error leaves the caches unreliable)
    li t0, CR_CARD
    sw zero, CS_MOUNTED(t0)
    call mc_set_dirty
    bnez a0, mc_save_end
    li t0, MC_REGS
    sw zero, MC_CRC(t0)
    li s6, 0
    li s7, 0
    mv s1, s9

    ; step 2: the blocks
mc_save_block:
    beqz s1, mc_save_data_done
    bnez s6, mc_save_after_prev
    li t0, CR_CARD
    lw a0, CS_DATA_START(t0)
    j mc_save_alloc
mc_save_after_prev:
    addi a0, s6, 1
mc_save_alloc:
    call mc_find_free_block
    li t0, MC_ERR_IO
    beqz a0, mc_save_fail               ; the count said there was one
    mv s8, a0                           ; the new block, taken in the cache
    li a1, FAT_END
    call mc_set_fat
    bnez s6, mc_save_link
    mv s7, s8                           ; the first block of the file
    j mc_save_chunk
mc_save_link:
    mv a0, s6
    mv a1, s8
    call mc_set_fat                     ; the previous block points to it
mc_save_chunk:
    mv s6, s8
    li s8, MC_BLOCK_SIZE
    bgtu s1, s8, mc_save_dma
    mv s8, s1                           ; the last block: the bytes left
mc_save_dma:
    li a0, DMA_CTL_START + DMA_CTL_DIR
    mv a1, s0
    li a2, 0
    li a3, 0
    mv a4, s8
    li a5, 1                            ; game buffer
    call mc_dma
    bnez a0, mc_save_end
    li t0, MC_BLOCK_SIZE
    beq s8, t0, mc_save_write
    li a0, DMA_CTL_START + DMA_CTL_DIR  ; the rest of the page buffer: zeros
    li a1, CR_ZERO
    mv a2, s8
    li a3, 0
    sub a4, t0, s8
    li a5, 0
    call mc_dma
    bnez a0, mc_save_end
mc_save_write:
    li t0, MC_REGS
    sw s8, MC_LENGTH(t0)
    li a0, MC_CMD_WRITE
    mv a1, s6
    call mc_cmd
    bnez a0, mc_save_end
    add s0, s0, s8
    sub s1, s1, s8
    j mc_save_block

    ; step 3: the FAT blocks
mc_save_data_done:
    li t0, MC_REGS
    lw s8, MC_CRC(t0)                   ; 0 for an empty file
    call mc_flush_meta
    bnez a0, mc_save_end

    ; step 4: the new entry
    mv a0, s4
    mv a1, s2
    mv a2, s7
    mv a3, s9
    mv a4, s5
    mv a5, s8
    call mc_put_entry
    call mc_flush_meta
    bnez a0, mc_save_end

    ; step 5: the old file
    bltz s3, mc_save_finish
    mv a0, s3
    call mc_drop
    bnez a0, mc_save_end

    ; step 6
mc_save_finish:
    addi a0, s5, 1
    call mc_finish
    j mc_save_end

mc_save_fail:
    mv a0, t0
mc_save_end:
    lw ra, 44(sp)
    lw s0, 40(sp)
    lw s1, 36(sp)
    lw s2, 32(sp)
    lw s3, 28(sp)
    lw s4, 24(sp)
    lw s5, 20(sp)
    lw s6, 16(sp)
    lw s7, 12(sp)
    lw s8, 8(sp)
    lw s9, 4(sp)
    addi sp, sp, 48
    j mc_return
mc_save_args:
    lw ra, 44(sp)
    lw s0, 40(sp)
    lw s1, 36(sp)
    lw s2, 32(sp)
    lw s3, 28(sp)
    lw s4, 24(sp)
    lw s5, 20(sp)
    lw s6, 16(sp)
    lw s7, 12(sp)
    lw s8, 8(sp)
    lw s9, 4(sp)
    addi sp, sp, 48
    ret

;----- mc_delete (0x103, 13 3.13, 3.15): a0 = name
; Order: NO_ID (no lock), mutex, name (ARG), mount, WP, NOT_FOUND. Then in the
; order of 3.13: header dirty, the entry zeroed and written, the chain freed and
; written, the header (next sequence unchanged), FLUSH. CS_MOUNTED is 0 from the
; first write to the end. There is no shared-chain test: a dirty card is checked
; at mount (the check removes shared chains) and a clean card is trusted.
; Saved: s0 name pointer -> slot. Uses a0-a5, t0-t6
; returns 0 or an error

mc_delete:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s0, 8(sp)
    mv s0, a0
    li a0, 0
    call mc_owner
    li t0, MC_ERR_NO_ID
    beq a0, t0, mc_delete_args
    call mc_lock
    mv a0, s0
    call mc_read_name
    bnez a0, mc_delete_end
    call mc_mount
    bnez a0, mc_delete_end
    li t0, CR_CARD
    lw t1, CS_WP(t0)
    li a0, MC_ERR_WP
    bnez t1, mc_delete_end
    li a0, 0
    call mc_owner
    call mc_find
    mv s0, a0
    li a0, MC_ERR_NOT_FOUND
    bltz s0, mc_delete_end
    li t0, CR_CARD
    sw zero, CS_MOUNTED(t0)             ; unmounted from the first write
    call mc_set_dirty
    bnez a0, mc_delete_end
    mv a0, s0
    call mc_drop
    bnez a0, mc_delete_end
    li t0, CR_HEADER
    lw a0, MH_NEXT_SEQ(t0)
    call mc_finish
mc_delete_end:
    lw ra, 12(sp)
    lw s0, 8(sp)
    addi sp, sp, 16
    j mc_return
mc_delete_args:
    lw ra, 12(sp)
    lw s0, 8(sp)
    addi sp, sp, 16
    ret
