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
; @brief    NATOGA32 boot ROM: memory card consistency check and repair of a dirty card (13 3.14)
;
; Included from memcard.s (see its file order). Card RAM is M only: MPRV = 0
; unless a routine says otherwise.

;----- mc_chain(a0 = first block, a1 = size, a2 = mode): a file's chain (fs.go chain)
; mode 0: checks the chain: first 0 only for size 0; every block in
;   [data start, blocks); its FAT value neither free nor reserved; no more than
;   ceil(size / 4096) blocks (this also stops a loop; a chain longer than the
;   card is a loop too); FAT_END after exactly that many. returns a0 = 0 or 1.
; mode 1: a chain known valid: each block is marked in CR_SEEN1, or in
;   CR_SEEN2 when it already is in CR_SEEN1. returns a0 = 0.
; mode 2: a chain known valid: a0 = 1 when a block is in CR_SEEN2, else 0.
; Uses a0, a1, t0-t6 (keeps a2)

mc_chain:
    srli t0, a1, 12
    slli t1, a1, 20                     ; the bytes past a whole block
    snez t1, t1
    add t0, t0, t1                      ; blocks wanted
    bnez a0, mc_chain_first
    snez a0, t0                         ; no block: only for an empty file
    ret
mc_chain_first:
    bnez a2, mc_chain_mark
    beqz t0, mc_chain_bad               ; a block for an empty file
    li t1, CR_CARD
    lw t2, CS_DATA_START(t1)
    lw t3, CS_BLOCKS(t1)
    li t4, 0                            ; blocks followed
    li t5, CR_FAT
    mv t6, a0
mc_chain_step:
    bltu t6, t2, mc_chain_bad
    bgeu t6, t3, mc_chain_bad
    addi t4, t4, 1
    slli a1, t6, 1
    add a1, a1, t5
    lhu a1, 0(a1)                       ; the link
    beqz a1, mc_chain_bad               ; free
    li a0, FAT_RESERVED
    beq a1, a0, mc_chain_bad
    bltu t0, t4, mc_chain_bad           ; more than wanted
    bltu t3, t4, mc_chain_bad           ; more than the card has: a loop
    li a0, FAT_END
    beq a1, a0, mc_chain_end
    mv t6, a1
    j mc_chain_step
mc_chain_end:
    bne t4, t0, mc_chain_bad
    li a0, 0
    ret
mc_chain_bad:
    li a0, 1
    ret

    ; modes 1 and 2: t6 = the block, t1 / t3 = its word in CR_SEEN1 / CR_SEEN2, t0 = its bit
mc_chain_mark:
    li t5, CR_FAT
    mv t6, a0
mc_chain_mark_block:
    srli t0, t6, 5
    slli t0, t0, 2
    li t1, CR_SEEN1
    add t1, t1, t0
    andi t2, t6, 31
    li t0, 1
    sll t0, t0, t2
    li t3, CR_SEEN2 - CR_SEEN1
    add t3, t1, t3
    li t2, 2
    beq a2, t2, mc_chain_test
    lw t2, 0(t1)
    and t4, t2, t0
    beqz t4, mc_chain_first_sight
    lw t2, 0(t3)
    or t2, t2, t0
    sw t2, 0(t3)
    j mc_chain_link
mc_chain_first_sight:
    or t2, t2, t0
    sw t2, 0(t1)
    j mc_chain_link
mc_chain_test:
    lw t2, 0(t3)
    and t2, t2, t0
    bnez t2, mc_chain_bad
mc_chain_link:
    slli t1, t6, 1
    add t1, t1, t5
    lhu t1, 0(t1)
    li t2, FAT_END
    beq t1, t2, mc_chain_done
    mv t6, t1
    j mc_chain_mark_block
mc_chain_done:
    li a0, 0
    ret

;----- mc_check: check of a card whose dirty flag is set (13 3.12), in the caches
; The order of Check in n32card (fs.go), so that the card ends byte for byte as
; after `n32card check --fix`:
; 1. the FAT entries of the header and metadata blocks are reserved;
; 2. each entry in slot order: not free and not (state 2, type 1-4 or >= 0x80,
;    name 1-32 bytes, a 0 only followed by 0s, chain of mc_chain) -> freed;
;    the blocks of a good chain are marked in CR_SEEN1 / CR_SEEN2;
; 3. each entry with a block used twice -> freed (every one of them);
; 4. same owner and name: the higher sequence stays, the lower slot on a tie;
; 5. the data blocks no entry reaches -> free;
; 6. writable card: changed FAT and directory blocks, then the header (dirty
;    flag cleared, free count, highest sequence + 1), then FLUSH. Write-protected
;    card: nothing written, the caches keep the repair.
; CS_FREE is counted again. The caller holds the mutex.
; returns a0 = 0, MC_ERR_CHANGED or MC_ERR_IO. Uses a0-a5, t0-t6 (s0-s4 saved)

mc_check:
    addi sp, sp, -32
    sw ra, 28(sp)
    sw s0, 24(sp)
    sw s1, 20(sp)
    sw s2, 16(sp)
    sw s3, 12(sp)
    sw s4, 8(sp)
    li s0, CR_CARD

    ; CR_SEEN1 and CR_SEEN2 (contiguous): all 0
    li t0, CR_SEEN1
    li t1, CR_SEEN2 + MC_BLOCK_SIZE
mc_check_clear:
    sw zero, 0(t0)
    addi t0, t0, 4
    bne t0, t1, mc_check_clear

    ; 1: blocks 0 .. data start - 1
    li s1, 0
    lw s2, CS_DATA_START(s0)
mc_check_reserved:
    bgeu s1, s2, mc_check_entries
    mv a0, s1
    call mc_fat
    li t0, FAT_RESERVED
    beq a0, t0, mc_check_reserved_next
    mv a0, s1
    li a1, FAT_RESERVED
    call mc_set_fat
mc_check_reserved_next:
    addi s1, s1, 1
    j mc_check_reserved

    ; 2: s1 = slot, s2 = its entry
mc_check_entries:
    li s1, 0
mc_check_entry:
    li t0, MC_DIR_ENTRIES
    bgeu s1, t0, mc_check_shared
    slli s2, s1, 6
    li t0, CR_DIR
    add s2, s2, t0
    lbu t0, MC_ENT_STATE(s2)
    beqz t0, mc_check_entry_next
    li t1, ENT_VALID
    bne t0, t1, mc_check_entry_free

    ; type: 1-4 or 0x80-0xFF
    lbu t0, MC_ENT_TYPE(s2)
    addi t1, t0, -1
    li t2, 3
    bleu t1, t2, mc_check_type_ok
    li t2, 0x80
    bltu t0, t2, mc_check_entry_free
mc_check_type_ok:

    ; name: no 0 first, then only 0s after a 0
    li t0, 0
    li t1, 0                            ; a 0 was met
mc_check_name:
    li t2, 32
    beq t0, t2, mc_check_name_ok
    add t2, s2, t0
    lbu t3, MC_ENT_NAME(t2)
    bnez t3, mc_check_name_byte
    beqz t0, mc_check_entry_free
    li t1, 1
    j mc_check_name_next
mc_check_name_byte:
    bnez t1, mc_check_entry_free
mc_check_name_next:
    addi t0, t0, 1
    j mc_check_name
mc_check_name_ok:

    ; chain: checked, then marked
    lhu a0, MC_ENT_FIRST(s2)
    lw a1, MC_ENT_SIZE(s2)
    li a2, 0
    call mc_chain
    bnez a0, mc_check_entry_free
    lhu a0, MC_ENT_FIRST(s2)
    lw a1, MC_ENT_SIZE(s2)
    li a2, 1
    call mc_chain
    j mc_check_entry_next
mc_check_entry_free:
    mv a0, s1
    call mc_free_entry
mc_check_entry_next:
    addi s1, s1, 1
    j mc_check_entry

    ; 3: an entry left (state 2) with a block in CR_SEEN2
mc_check_shared:
    li s1, 0
mc_check_shared_entry:
    li t0, MC_DIR_ENTRIES
    bgeu s1, t0, mc_check_dups
    slli s2, s1, 6
    li t0, CR_DIR
    add s2, s2, t0
    lbu t0, MC_ENT_STATE(s2)
    beqz t0, mc_check_shared_next
    lhu a0, MC_ENT_FIRST(s2)
    lw a1, MC_ENT_SIZE(s2)
    li a2, 2
    call mc_chain
    beqz a0, mc_check_shared_next
    mv a0, s1
    call mc_free_entry
mc_check_shared_next:
    addi s1, s1, 1
    j mc_check_shared_entry

    ; 4: s1 / s2 = the slot and its entry, s3 / s4 = the other slot and its entry.
    ; Each pair is looked at once, the first slot first: the loser is freed.
mc_check_dups:
    li s1, 0
mc_check_dup:
    li t0, MC_DIR_ENTRIES
    bgeu s1, t0, mc_check_orphans
    slli s2, s1, 6
    li t0, CR_DIR
    add s2, s2, t0
    lbu t0, MC_ENT_STATE(s2)
    beqz t0, mc_check_dup_next
    addi s3, s1, 1
mc_check_dup_other:
    li t0, MC_DIR_ENTRIES
    bgeu s3, t0, mc_check_dup_next
    slli s4, s3, 6
    li t0, CR_DIR
    add s4, s4, t0
    lbu t0, MC_ENT_STATE(s4)
    beqz t0, mc_check_dup_other_next
    lw t0, MC_ENT_OWNER(s2)
    lw t1, MC_ENT_OWNER(s4)
    bne t0, t1, mc_check_dup_other_next
    lw t0, (MC_ENT_OWNER + 4)(s2)
    lw t1, (MC_ENT_OWNER + 4)(s4)
    bne t0, t1, mc_check_dup_other_next
    li t2, 0
mc_check_dup_name:
    add t3, s2, t2
    lw t0, MC_ENT_NAME(t3)
    add t3, s4, t2
    lw t1, MC_ENT_NAME(t3)
    bne t0, t1, mc_check_dup_other_next
    addi t2, t2, 4
    li t3, MC_NAME_MAX
    bne t2, t3, mc_check_dup_name

    ; same key: the slot loses when the other has a higher sequence, else the other loses
    lw t0, MC_ENT_SEQ(s2)
    lw t1, MC_ENT_SEQ(s4)
    bltu t0, t1, mc_check_dup_first_loses
    mv a0, s3
    call mc_free_entry
    j mc_check_dup_other_next
mc_check_dup_first_loses:
    mv a0, s1
    call mc_free_entry
    j mc_check_dup_next
mc_check_dup_other_next:
    addi s3, s3, 1
    j mc_check_dup_other
mc_check_dup_next:
    addi s1, s1, 1
    j mc_check_dup

    ; 5: CR_SEEN1 again, from the entries left; s3 = highest sequence
mc_check_orphans:
    li t0, CR_SEEN1
    li t1, CR_SEEN1 + MC_BLOCK_SIZE
mc_check_orphans_clear:
    sw zero, 0(t0)
    addi t0, t0, 4
    bne t0, t1, mc_check_orphans_clear
    li s3, 0
    li s1, 0
mc_check_reach:
    li t0, MC_DIR_ENTRIES
    bgeu s1, t0, mc_check_blocks
    slli s2, s1, 6
    li t0, CR_DIR
    add s2, s2, t0
    lbu t0, MC_ENT_STATE(s2)
    beqz t0, mc_check_reach_next
    lw t0, MC_ENT_SEQ(s2)
    bgeu s3, t0, mc_check_reach_mark
    mv s3, t0
mc_check_reach_mark:
    lhu a0, MC_ENT_FIRST(s2)
    lw a1, MC_ENT_SIZE(s2)
    li a2, 1
    call mc_chain
mc_check_reach_next:
    addi s1, s1, 1
    j mc_check_reach

    ; a data block not free and not reached: free. s1 = block, s2 = blocks
mc_check_blocks:
    lw s1, CS_DATA_START(s0)
    lw s2, CS_BLOCKS(s0)
mc_check_block:
    bgeu s1, s2, mc_check_count
    mv a0, s1
    call mc_fat
    beqz a0, mc_check_block_next
    srli t0, s1, 5
    slli t0, t0, 2
    li t1, CR_SEEN1
    add t0, t0, t1
    lw t0, 0(t0)
    srl t0, t0, s1
    andi t0, t0, 1
    bnez t0, mc_check_block_next
    mv a0, s1
    li a1, FAT_FREE
    call mc_set_fat
mc_check_block_next:
    addi s1, s1, 1
    j mc_check_block

    ; the free count: s4
mc_check_count:
    li s4, 0
    lw s1, CS_DATA_START(s0)
    li t2, CR_FAT
    slli t3, s1, 1
    add t3, t3, t2
    slli t4, s2, 1
    add t4, t4, t2
mc_check_count_block:
    bgeu t3, t4, mc_check_write
    lhu t0, 0(t3)
    bnez t0, mc_check_count_next
    addi s4, s4, 1
mc_check_count_next:
    addi t3, t3, 2
    j mc_check_count_block

    ; 6
mc_check_write:
    sw s4, CS_FREE(s0)
    li a0, 0
    lw t0, CS_WP(s0)
    bnez t0, mc_check_end
    call mc_flush_meta
    bnez a0, mc_check_end
    li t0, CR_HEADER
    lhu a0, MH_FLAGS(t0)
    li t1, MH_DIRTY
    not t1, t1
    and a0, a0, t1
    mv a1, s4
    addi a2, s3, 1
    call mc_write_header
    bnez a0, mc_check_end
    li a0, MC_CMD_FLUSH
    li a1, 0
    call mc_cmd
    bnez a0, mc_check_end
    sw zero, CS_WAS_DIRTY(s0)
mc_check_end:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    lw s4, 8(sp)
    addi sp, sp, 32
    ret
