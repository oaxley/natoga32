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
; 1. changed: ACK, mounted = 0 (the handle table is B2: nothing to mark yet).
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
    bnez t2, mc_mount_ack
    lw t2, CS_MOUNTED(s0)
    beqz t2, mc_mount_present
    li a0, 0
    j mc_mount_ret
mc_mount_ack:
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

;----- mc_info (0x100, 13 3.15): a0 = pointer to the 64-byte info struct
; The struct is built in the work block, then written with U rights.
; No card: flags 0. Not formatted: present (and write-protected), the rest 0.
; MC_ERR_CHANGED and MC_ERR_IO are returned as they are, the struct is not
; written. Mounted: every field. returns 0 (or CHANGED / IO).
; Uses a0-a5, t0-t6 (calls mc_mount, rom_store_u32_u; s0-s3 saved)

mc_info:
    addi sp, sp, -32
    sw ra, 28(sp)
    sw s0, 24(sp)
    sw s1, 20(sp)
    sw s2, 16(sp)
    sw s3, 12(sp)
    mv s0, a0                           ; the game's struct
    call mc_lock
    call mc_mount
    mv s1, a0                           ; the mount result

    ; the struct in the work block, all 0 (reserved too)
    li s2, CR_WORK
    mv t0, s2
    addi t1, s2, MC_INFO_SIZE
mc_info_clear:
    sw zero, 0(t0)
    addi t0, t0, 4
    bne t0, t1, mc_info_clear

    beqz s1, mc_info_mounted
    li t0, MC_ERR_NO_CARD
    beq s1, t0, mc_info_copy            ; flags 0
    li t0, MC_ERR_FORMAT
    bne s1, t0, mc_info_end             ; CHANGED, IO: as they are
    li t0, MC_REGS
    lw t1, MC_STATUS(t0)
    srli t1, t1, 1                      ; MC_STATUS_WP (bit 3) -> MC_INFO_WP (bit 2)
    andi t1, t1, MC_INFO_WP
    ori t1, t1, MC_INFO_PRESENT
    sw t1, MC_INFO_FLAGS(s2)
    j mc_info_copy

    ; mounted: header and card state
mc_info_mounted:
    li s3, CR_CARD
    lw t0, CS_WP(s3)
    slli t0, t0, 2
    ori t0, t0, MC_INFO_PRESENT | MC_INFO_FORMATTED
    sw t0, MC_INFO_FLAGS(s2)
    li t1, CR_HEADER
    lw t0, MH_SERIAL(t1)
    sw t0, MC_INFO_SERIAL(s2)
    lw t0, CS_BLOCKS(s3)
    sw t0, MC_INFO_BLOCKS(s2)
    lw t0, CS_FREE(s3)
    slli t0, t0, 12                     ; free data blocks * 4096
    sw t0, MC_INFO_FREE(s2)
    li t2, 0
mc_info_label:
    add t3, t1, t2
    lw t0, MH_LABEL(t3)
    add t3, s2, t2
    sw t0, MC_INFO_LABEL(t3)
    addi t2, t2, 4
    li t3, MC_NAME_MAX
    bne t2, t3, mc_info_label

    ; directory: own valid files (none without a game ID) and free entries
    li t0, CR_DIR
    li t1, CR_DIR + MC_DIR_ENTRIES * MC_ENT_SIZE_BYTES
    li t2, 0                            ; own files
    li t3, 0                            ; free entries
    li t4, CR_GAME
    lw t5, (GS_ID + 4)(t4)
    lw t4, GS_ID(t4)
mc_info_dir:
    bgeu t0, t1, mc_info_dir_done
    lbu t6, MC_ENT_STATE(t0)
    bnez t6, mc_info_dir_used
    addi t3, t3, 1
    j mc_info_dir_next
mc_info_dir_used:
    li a1, ENT_VALID
    bne t6, a1, mc_info_dir_next
    lw a1, MC_ENT_OWNER(t0)
    bne a1, t4, mc_info_dir_next
    lw a1, (MC_ENT_OWNER + 4)(t0)
    bne a1, t5, mc_info_dir_next
    addi t2, t2, 1
mc_info_dir_next:
    addi t0, t0, MC_ENT_SIZE_BYTES
    j mc_info_dir
mc_info_dir_done:
    or a1, t4, t5
    bnez a1, mc_info_dir_store
    li t2, 0
mc_info_dir_store:
    sw t2, MC_INFO_FILES(s2)
    sw t3, MC_INFO_FREE_ENTRIES(s2)

    ; the 64 bytes to the game, word by word
mc_info_copy:
    li s3, 0
mc_info_copy_word:
    add t0, s2, s3
    lw a1, 0(t0)
    add a0, s0, s3
    call rom_store_u32_u
    addi s3, s3, 4
    li t0, MC_INFO_SIZE
    bne s3, t0, mc_info_copy_word
    li s1, 0

mc_info_end:
    mv a0, s1
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    addi sp, sp, 32
    j mc_return

;----- mc_read_name(a0 = game pointer): the name of the call, in CR_NAME
; Reads at most 33 bytes of game memory (rom_load_u8_u): the name ends at the
; first 0, the 33rd byte must be 0. CR_NAME (64 bytes) is cleared first, so
; the name is zero-padded to 32; after MC_ERR_ARG it holds a partial name
; (per-call state, never used then). Used by mc_save, mc_load and mc_delete.
; returns a0 = 0, or MC_ERR_ARG (length 0 or more than MC_NAME_MAX).
; Uses a0-a2, t0-t1 (calls rom_load_u8_u; s0-s1 saved)

mc_read_name:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s0, 8(sp)
    sw s1, 4(sp)
    mv s0, a0                           ; the game's name
    li t0, CR_NAME
    addi t1, t0, 64
mc_read_name_clear:
    sw zero, 0(t0)
    addi t0, t0, 4
    bne t0, t1, mc_read_name_clear

    li s1, 0                            ; bytes read
mc_read_name_byte:
    add a0, s0, s1
    call rom_load_u8_u
    beqz a0, mc_read_name_end
    li t0, MC_NAME_MAX
    bgeu s1, t0, mc_read_name_bad       ; a 33rd byte that is not 0
    li t0, CR_NAME
    add t0, t0, s1
    sb a0, 0(t0)
    addi s1, s1, 1
    j mc_read_name_byte
mc_read_name_end:
    beqz s1, mc_read_name_bad           ; empty
    li a0, 0
    j mc_read_name_ret
mc_read_name_bad:
    li a0, MC_ERR_ARG
mc_read_name_ret:
    lw ra, 12(sp)
    lw s0, 8(sp)
    lw s1, 4(sp)
    addi sp, sp, 16
    ret

;----- mc_check_type(a0 = type): MC_TYPE_SAVE to MC_TYPE_USER, or 0x80-0xFF
; (game-defined types, 13 3.14)
; returns a0 = 0 or MC_ERR_ARG. Uses a0, t0-t2

mc_check_type:
    addi t0, a0, -MC_TYPE_SAVE
    addi t1, a0, -0x80
    li a0, 0
    li t2, MC_TYPE_USER - MC_TYPE_SAVE
    bleu t0, t2, mc_check_type_done
    li t2, 0x7F
    bleu t1, t2, mc_check_type_done
    li a0, MC_ERR_ARG
mc_check_type_done:
    ret

;----- mc_owner(a0 = src): the owner of the files the call works on (13 3.14)
; No game ID: MC_ERR_NO_ID (whatever src). src 0: the game's own ID. 1 to
; GS_MCRD_COUNT: entry src - 1 of the MCRD list. Else MC_ERR_REFUSED.
; Card RAM only: no card access, no mutex needed.
; returns a0 = 0 / MC_ERR_NO_ID / MC_ERR_REFUSED, a1 = owner low, a2 = owner high
; Uses a0-a2, t0-t1

mc_owner:
    li t0, CR_GAME
    lw a1, GS_ID(t0)
    lw a2, (GS_ID + 4)(t0)
    or t1, a1, a2
    beqz t1, mc_owner_no_id
    beqz a0, mc_owner_ok                ; src 0: own ID
    lw t1, GS_MCRD_COUNT(t0)
    bgtu a0, t1, mc_owner_refused       ; unsigned: a huge src is refused too
    addi a0, a0, -1
    slli a0, a0, 3
    add t0, t0, a0
    lw a1, GS_MCRD(t0)
    lw a2, (GS_MCRD + 4)(t0)
mc_owner_ok:
    li a0, 0
    ret
mc_owner_no_id:
    li a0, MC_ERR_NO_ID
    ret
mc_owner_refused:
    li a0, MC_ERR_REFUSED
    ret

;----- mc_list (0x104, 13 3.15): a0 = index, a1 = entry pointer, a2 = src
; Argument errors first (src: NO_ID, REFUSED), then the mount. The index-th
; valid entry of the owner, in slot order, is copied as it is (64 bytes, with
; rom_store_u32_u). Past the last one: MC_ERR_NOT_FOUND, nothing written.
; returns 0 or an error. Uses a0-a2, t0-t6 (s0-s4 saved)

mc_list:
    addi sp, sp, -32
    sw ra, 28(sp)
    sw s0, 24(sp)
    sw s1, 20(sp)
    sw s2, 16(sp)
    sw s3, 12(sp)
    sw s4, 8(sp)
    mv s0, a0                           ; index
    mv s1, a1                           ; the game's entry buffer
    mv a0, a2
    call mc_owner
    bnez a0, mc_list_args               ; no lock taken yet
    mv s2, a1                           ; owner low
    mv s3, a2                           ; owner high
    call mc_lock
    call mc_mount
    bnez a0, mc_list_end

    ; the index-th valid entry of the owner
    li s4, CR_DIR
    li t6, CR_DIR + MC_DIR_ENTRIES * MC_ENT_SIZE_BYTES
mc_list_scan:
    li a0, MC_ERR_NOT_FOUND
    bgeu s4, t6, mc_list_end
    lbu t0, MC_ENT_STATE(s4)
    li t1, ENT_VALID
    bne t0, t1, mc_list_next
    lw t0, MC_ENT_OWNER(s4)
    bne t0, s2, mc_list_next
    lw t0, (MC_ENT_OWNER + 4)(s4)
    bne t0, s3, mc_list_next
    beqz s0, mc_list_found
    addi s0, s0, -1
mc_list_next:
    addi s4, s4, MC_ENT_SIZE_BYTES
    j mc_list_scan

    ; found: the 64 bytes to the game, word by word
mc_list_found:
    li s0, 0
mc_list_copy:
    add t0, s4, s0
    lw a1, 0(t0)
    add a0, s1, s0
    call rom_store_u32_u
    addi s0, s0, 4
    li t0, MC_ENT_SIZE_BYTES
    bne s0, t0, mc_list_copy
    li a0, 0

mc_list_end:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    lw s4, 8(sp)
    addi sp, sp, 32
    j mc_return
mc_list_args:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    lw s4, 8(sp)
    addi sp, sp, 32
    ret

;----- mc_find(a1 = owner low, a2 = owner high): a file by owner and name (CR_NAME)
; The first valid entry (slot order) of the owner whose 32-byte name is CR_NAME
; (zero-padded in both). Entries being written are never found. Card RAM only.
; returns a0 = the slot, or -1. Keeps a1, a2, uses t0-t6

mc_find:
    li t0, CR_DIR
    li t1, CR_DIR + MC_DIR_ENTRIES * MC_ENT_SIZE_BYTES
mc_find_next:
    bgeu t0, t1, mc_find_none
    lbu t2, MC_ENT_STATE(t0)
    li t3, ENT_VALID
    bne t2, t3, mc_find_skip
    lw t2, MC_ENT_OWNER(t0)
    bne t2, a1, mc_find_skip
    lw t2, (MC_ENT_OWNER + 4)(t0)
    bne t2, a2, mc_find_skip
    li t3, CR_NAME
    li t4, 0                            ; byte offset in the name
mc_find_name:
    add t5, t0, t4
    lw t5, MC_ENT_NAME(t5)
    add t6, t3, t4
    lw t6, 0(t6)
    bne t5, t6, mc_find_skip
    addi t4, t4, 4
    li t5, MC_NAME_MAX
    bne t4, t5, mc_find_name
    li a0, CR_DIR
    sub a0, t0, a0
    srli a0, a0, 6                      ; 64-byte entries
    ret
mc_find_skip:
    addi t0, t0, MC_ENT_SIZE_BYTES
    j mc_find_next
mc_find_none:
    li a0, -1
    ret

;----- mc_load (0x102, 13 3.15): a0 = name, a1 = buffer, a2 = max length, a3 = src
; Order: NO_ID (no lock), then under the mutex (CR_NAME is shared): name (ARG),
; src (REFUSED): none of them mounts. Then mount,
; file (NOT_FOUND), size > max (SMALL, nothing copied), chain (CORRUPT: checked
; with mc_chain before the first READ, so a broken chain of a clean card ends
; the call and no loop can run on it). Then for each block of the file:
; MC_LENGTH = the file's bytes in it (4096, fewer in the last one), READ, and
; DMA channel 1 page buffer -> buffer + offset (MPRV only around the DMA_CTL
; start). MC_CRC starts at 0 and runs over the file bytes only; it must equal
; the entry's CRC at the end, else CORRUPT (buffer undefined, design point 12).
; An empty file touches nothing. returns the size, or an error.
; Saved: s0 name -> entry, s1 buffer, s2 max -> bytes left, s3 src -> block,
; s4 owner low -> offset, s5 owner high -> entry CRC, s6 owner result -> size
; -> bytes of the current block. Uses a0-a5, t0-t6

mc_load:
    addi sp, sp, -32
    sw ra, 28(sp)
    sw s0, 24(sp)
    sw s1, 20(sp)
    sw s2, 16(sp)
    sw s3, 12(sp)
    sw s4, 8(sp)
    sw s5, 4(sp)
    sw s6, 0(sp)
    mv s0, a0
    mv s1, a1
    mv s2, a2
    mv a0, a3
    call mc_owner
    mv s6, a0                           ; 0, NO_ID or REFUSED
    mv s4, a1
    mv s5, a2
    li t0, MC_ERR_NO_ID
    beq s6, t0, mc_load_args
    call mc_lock                        ; CR_NAME is shared: the name is read under the mutex
    mv a0, s0
    call mc_read_name
    bnez a0, mc_load_end
    mv a0, s6                           ; REFUSED after the name
    bnez s6, mc_load_end

    call mc_mount
    bnez a0, mc_load_end
    mv a1, s4
    mv a2, s5
    call mc_find
    bgez a0, mc_load_found
    li a0, MC_ERR_NOT_FOUND
    j mc_load_end

mc_load_found:
    slli a0, a0, 6
    li t0, CR_DIR
    add s0, a0, t0                      ; the entry
    lw s6, MC_ENT_SIZE(s0)
    li a0, MC_ERR_SMALL
    bgtu s6, s2, mc_load_end
    lhu s3, MC_ENT_FIRST(s0)
    lw s5, MC_ENT_CRC(s0)
    mv a0, s3
    mv a1, s6
    li a2, 0
    call mc_chain
    bnez a0, mc_load_corrupt
    mv s2, s6                           ; bytes left
    li s4, 0                            ; offset in the buffer
    li t0, MC_REGS
    sw zero, MC_CRC(t0)

mc_load_block:
    beqz s2, mc_load_crc
    li t1, MC_BLOCK_SIZE
    mv s6, s2
    bleu s2, t1, mc_load_len
    mv s6, t1
mc_load_len:
    li t0, MC_REGS
    sw s6, MC_LENGTH(t0)
    li a0, MC_CMD_READ
    mv a1, s3
    call mc_cmd
    bnez a0, mc_load_end
    li a0, DMA_CTL_START
    li a1, 0
    li a2, 0
    add a3, s1, s4
    mv a4, s6
    li a5, 1                            ; game buffer
    call mc_dma
    bnez a0, mc_load_end
    sub s2, s2, s6
    add s4, s4, s6
    beqz s2, mc_load_crc
    mv a0, s3
    call mc_fat                         ; the chain is known valid
    mv s3, a0
    j mc_load_block

mc_load_crc:
    li t0, MC_REGS
    lw t1, MC_CRC(t0)
    bne t1, s5, mc_load_corrupt
    mv a0, s4                           ; the size
    j mc_load_end
mc_load_corrupt:
    li a0, MC_ERR_CORRUPT

mc_load_end:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    lw s4, 8(sp)
    lw s5, 4(sp)
    lw s6, 0(sp)
    addi sp, sp, 32
    j mc_return
mc_load_args:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    lw s4, 8(sp)
    lw s5, 4(sp)
    lw s6, 0(sp)
    addi sp, sp, 32
    ret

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
; at anything that is not a data link, like freeChain) and written. Saved:
; s0 block, s1 steps left, s2 FAT entry.
; returns a0 = 0, MC_ERR_CHANGED or MC_ERR_IO. Uses a0-a5, t0-t4

mc_drop:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s0, 8(sp)
    sw s1, 4(sp)
    sw s2, 0(sp)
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

;----- mc_finish(a0 = next sequence): 13 3.13 step 6, the header, then FLUSH
; CS_FREE is counted again from the FAT cache. The header gets the free count,
; the next sequence and the dirty flag as it was at the start (CS_WAS_DIRTY).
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
    li t1, CR_HEADER
    lhu a0, MH_FLAGS(t1)
    li t2, MH_DIRTY
    not t2, t2
    and a0, a0, t2
    lw t3, CS_WAS_DIRTY(t0)
    beqz t3, mc_finish_header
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
    call mc_max_seq
    addi a0, a0, 1                      ; highest sequence + 1
    li t0, CR_HEADER
    lw s5, MH_NEXT_SEQ(t0)
    bgeu s5, a0, mc_save_seq_ok
    mv s5, a0
mc_save_seq_ok:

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
    call mc_free_entry
    li a0, 0
    call mc_owner
    slli t0, s4, 6
    li t1, CR_DIR
    add t0, t0, t1
    li t1, ENT_VALID
    sb t1, MC_ENT_STATE(t0)
    sb s2, MC_ENT_TYPE(t0)
    sh s7, MC_ENT_FIRST(t0)
    sw s9, MC_ENT_SIZE(t0)
    sw a1, MC_ENT_OWNER(t0)
    sw a2, (MC_ENT_OWNER + 4)(t0)
    sw s5, MC_ENT_SEQ(t0)
    sw s8, MC_ENT_CRC(t0)               ; date and reserved: 0
    li t1, CR_NAME
    addi t2, t0, MC_ENT_NAME
    addi t3, t2, MC_NAME_MAX
mc_save_name:
    lw t4, 0(t1)
    sw t4, 0(t2)
    addi t1, t1, 4
    addi t2, t2, 4
    bne t2, t3, mc_save_name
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
