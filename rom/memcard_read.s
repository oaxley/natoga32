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
; @brief    NATOGA32 boot ROM: memory card syscalls that read: mc_info, mc_list, mc_load (13 3.15)
;
; Included from memcard.s (see its file order). Card RAM is M only: MPRV = 0
; unless a routine says otherwise.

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
