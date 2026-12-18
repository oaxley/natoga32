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
; @brief    NATOGA32 boot ROM: memory card handles and streams: mc_create, mc_write, mc_open, mc_read, mc_close (13 3.15)
;
; Included from memcard.s (see its file order). Card RAM is M only: MPRV = 0
; unless a routine says otherwise. The 4 handles are in Card RAM (CR_HANDLES,
; HS_* in rom.inc), shared by all threads of the game.

;----- mc_handle(a0 = handle number, a1 = mode): the address of a handle
; The handle must be below MC_HANDLES and have the mode a1 (HM_WRITE, HM_READ).
; returns a0 = the address in the handle table (above 0), or MC_ERR_ARG.
; Uses a0, t0-t2

mc_handle:
    li t0, MC_HANDLES
    bgeu a0, t0, mc_handle_bad          ; unsigned: a huge number too
    slli t1, a0, MC_HANDLE_SHIFT
    li t0, CR_HANDLES
    add t1, t1, t0
    lw t2, HS_MODE(t1)
    bne t2, a1, mc_handle_bad
    mv a0, t1
    ret
mc_handle_bad:
    li a0, MC_ERR_ARG
    ret

;----- mc_handle_free: the lowest free handle
; returns a0 = its number, or MC_ERR_NO_HANDLE. Uses a0, t0-t2

mc_handle_free:
    li a0, 0
    li t0, CR_HANDLES
    li t1, MC_HANDLES
mc_handle_free_next:
    beq a0, t1, mc_handle_free_none
    lw t2, HS_MODE(t0)
    beqz t2, mc_handle_free_found
    addi a0, a0, 1
    addi t0, t0, MC_HANDLE_SIZE
    j mc_handle_free_next
mc_handle_free_none:
    li a0, MC_ERR_NO_HANDLE
mc_handle_free_found:
    ret

;----- mc_stale_all: a full mount, every open handle that is not stale is stale
; The caches are read again: what a stream marked in the FAT cache is lost, and
; the card may have changed. HS_STALE = MC_ERR_CHANGED. Uses t0-t2

mc_stale_all:
    li t0, CR_HANDLES
    li t1, CR_HANDLES + MC_HANDLES * MC_HANDLE_SIZE
mc_stale_all_next:
    bgeu t0, t1, mc_stale_all_end
    lw t2, HS_MODE(t0)
    beqz t2, mc_stale_all_skip
    lw t2, HS_STALE(t0)
    bnez t2, mc_stale_all_skip
    li t2, MC_ERR_CHANGED
    sw t2, HS_STALE(t0)
mc_stale_all_skip:
    addi t0, t0, MC_HANDLE_SIZE
    j mc_stale_all_next
mc_stale_all_end:
    ret

;----- mc_stale_slot(a0 = slot): the file of that slot is dropped (replaced or deleted)
; Every read handle open on the slot and not stale gets MC_ERR_STALE (spec 3.15).
; Called by mc_drop before it frees the entry. a0 is kept. Uses t0-t3

mc_stale_slot:
    li t0, CR_HANDLES
    li t1, CR_HANDLES + MC_HANDLES * MC_HANDLE_SIZE
mc_stale_slot_next:
    bgeu t0, t1, mc_stale_slot_end
    lw t2, HS_MODE(t0)
    li t3, HM_READ
    bne t2, t3, mc_stale_slot_skip
    lw t2, HS_SLOT(t0)
    bne t2, a0, mc_stale_slot_skip
    lw t2, HS_STALE(t0)
    bnez t2, mc_stale_slot_skip
    li t2, MC_ERR_STALE
    sw t2, HS_STALE(t0)
mc_stale_slot_skip:
    addi t0, t0, MC_HANDLE_SIZE
    j mc_stale_slot_next
mc_stale_slot_end:
    ret

;----- mc_create (0x105, 13 3.15): a0 = name, a1 = type
; Order: NO_ID (no lock), mutex, name (ARG), type (ARG), NO_HANDLE (no card
; access), then mount, WP, DIR_FULL. Step 1 of 3.13 is done here: the header is
; written with the dirty flag (mc_set_dirty); the card stays dirty until the
; last close. CS_MOUNTED stays 1: the header write changes neither cache. The
; lowest free slot is reserved: state ENT_WRITING in the directory cache only
; (not touched, not flushed). The handle: mode write, size 0, no block, CRC 0,
; the type and the name.
; Saved: s0 name -> handle address, s1 type, s2 handle number, s3 slot.
; Uses a0-a5, t0-t6
; returns the handle number (0-3) or an error

mc_create:
    addi sp, sp, -32
    sw ra, 28(sp)
    sw s0, 24(sp)
    sw s1, 20(sp)
    sw s2, 16(sp)
    sw s3, 12(sp)
    mv s0, a0
    mv s1, a1
    li a0, 0
    call mc_owner
    li t0, MC_ERR_NO_ID
    beq a0, t0, mc_create_args
    call mc_lock
    mv a0, s0
    call mc_read_name
    bnez a0, mc_create_end
    mv a0, s1
    call mc_check_type
    bnez a0, mc_create_end
    call mc_handle_free
    bltz a0, mc_create_end              ; NO_HANDLE: the card is not read
    mv s2, a0
    call mc_mount
    bnez a0, mc_create_end
    li t0, CR_CARD
    lw t1, CS_WP(t0)
    li a0, MC_ERR_WP
    bnez t1, mc_create_end
    call mc_free_slot
    mv s3, a0
    li a0, MC_ERR_DIR_FULL
    bltz s3, mc_create_end
    call mc_set_dirty
    bnez a0, mc_create_end

    ; the slot is reserved, the handle is taken
    slli t0, s3, 6
    li t1, CR_DIR
    add t0, t0, t1
    li t1, ENT_WRITING
    sb t1, MC_ENT_STATE(t0)
    slli t0, s2, MC_HANDLE_SHIFT
    li t1, CR_HANDLES
    add s0, t0, t1
    li t1, HM_WRITE
    sw t1, HS_MODE(s0)
    sw zero, HS_STALE(s0)
    sw s3, HS_SLOT(s0)
    sw zero, HS_SIZE(s0)
    sw zero, HS_FIRST(s0)
    sw zero, HS_LAST(s0)
    sw zero, HS_CRC(s0)
    sw s1, HS_TYPE(s0)
    li a0, CR_NAME
    addi a1, s0, HS_NAME
    call mc_copy_name
    mv a0, s2

mc_create_end:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    addi sp, sp, 32
    j mc_return
mc_create_args:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    addi sp, sp, 32
    ret

;----- mc_write (0x106, 13 3.15): a0 = handle, a1 = buffer, a2 = length
; Order: mutex, handle number and mode write (ARG), mount, the handle's stale
; code, length 0 (0, the buffer is not read), FULL. All or nothing: need =
; ceil((size + length) / 4096) - ceil(size / 4096) new blocks, an overflow of
; size + length is FULL, need above CS_FREE is FULL and nothing is written.
; The header is already dirty (mc_create): it is not written here, and the FAT
; links stay in the cache. CS_MOUNTED stays 1.
; Each piece (channel 1 only) is what fits in the block of the first staged
; byte: staged = size & 0xFFF. When staged = 0 a new block is taken (the lowest
; free one after HS_LAST, else from the start of the data), END, linked from the
; previous one, CS_FREE - 1. Then staging -> page buffer [0, staged) (skipped
; when staged = 0), game buffer -> page buffer [staged, staged + n) (U rights),
; and either WRITE (the block is full: MC_CRC = HS_CRC before, HS_CRC = MC_CRC
; after) or page buffer [staged, staged + n) -> staging.
; An error from the card or the DMA leaves the card unmounted (mc_cmd, mc_dma);
; a game pointer refused by the DMA is fatal.
; Saved: s0 handle address, s1 buffer pointer, s2 bytes left, s3 staged bytes,
; s4 bytes of the piece, s5 new block, s6 staging block, s7 length.
; Uses a0-a5, t0-t6
; returns the length, or an error

mc_write:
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
    mv s0, a0
    mv s1, a1
    mv s2, a2
    mv s7, a2
    call mc_lock
    mv a0, s0
    li a1, HM_WRITE
    call mc_handle
    bltz a0, mc_write_end
    mv s0, a0
    li t0, CR_HANDLES
    sub t0, s0, t0
    slli t0, t0, 12 - MC_HANDLE_SHIFT   ; the staging block of the handle
    li s6, CR_STAGE
    add s6, s6, t0
    call mc_mount
    bnez a0, mc_write_end
    lw a0, HS_STALE(s0)
    bnez a0, mc_write_end
    mv a0, s7
    beqz s2, mc_write_end               ; length 0: 0

    ; the room: new blocks needed, without overflow
    lw t0, HS_SIZE(s0)
    add t1, t0, s2                      ; the size after
    li a0, MC_ERR_FULL
    bltu t1, t0, mc_write_end
    srli t2, t1, 12
    slli t3, t1, 20                     ; the low 12 bits, in the top
    snez t3, t3
    add t2, t2, t3                      ; blocks after
    srli t4, t0, 12
    slli t3, t0, 20
    snez t3, t3
    add t4, t4, t3                      ; blocks now
    sub t2, t2, t4
    li t3, CR_CARD
    lw t3, CS_FREE(t3)
    bgtu t2, t3, mc_write_end

mc_write_piece:
    beqz s2, mc_write_done
    lw t0, HS_SIZE(s0)
    slli s3, t0, 20
    srli s3, s3, 20                     ; staged = size & 0xFFF
    li s4, MC_BLOCK_SIZE
    sub s4, s4, s3                      ; room in the block
    bleu s4, s2, mc_write_n
    mv s4, s2
mc_write_n:
    bnez s3, mc_write_stage_in

    ; a new block
    lw a0, HS_LAST(s0)
    beqz a0, mc_write_first
    addi a0, a0, 1
    call mc_find_free_block
    bnez a0, mc_write_take
mc_write_first:
    li t0, CR_CARD
    lw a0, CS_DATA_START(t0)
    call mc_find_free_block
    beqz a0, mc_write_no_block          ; the count said there was one
mc_write_take:
    mv s5, a0
    li a1, FAT_END
    call mc_set_fat
    lw a0, HS_LAST(s0)
    bnez a0, mc_write_link
    sw s5, HS_FIRST(s0)
    j mc_write_taken
mc_write_link:
    mv a1, s5
    call mc_set_fat                     ; the previous block points to it
mc_write_taken:
    sw s5, HS_LAST(s0)
    li t0, CR_CARD
    lw t1, CS_FREE(t0)
    addi t1, t1, -1
    sw t1, CS_FREE(t0)
    j mc_write_copy

mc_write_stage_in:
    li a0, DMA_CTL_START + DMA_CTL_DIR
    mv a1, s6
    li a2, 0
    li a3, 0
    mv a4, s3
    li a5, 0
    call mc_dma
    bnez a0, mc_write_end

mc_write_copy:
    li a0, DMA_CTL_START + DMA_CTL_DIR
    mv a1, s1
    mv a2, s3
    li a3, 0
    mv a4, s4
    li a5, 1                            ; game buffer
    call mc_dma
    bnez a0, mc_write_end
    add t0, s3, s4
    li t1, MC_BLOCK_SIZE
    bne t0, t1, mc_write_stage_out

    ; the block is full: WRITE, the CRC goes on
    li t0, MC_REGS
    lw t1, HS_CRC(s0)
    sw t1, MC_CRC(t0)
    li t1, MC_BLOCK_SIZE
    sw t1, MC_LENGTH(t0)
    li a0, MC_CMD_WRITE
    lw a1, HS_LAST(s0)
    call mc_cmd
    bnez a0, mc_write_end
    li t0, MC_REGS
    lw t1, MC_CRC(t0)
    sw t1, HS_CRC(s0)
    j mc_write_next

mc_write_stage_out:
    li a0, DMA_CTL_START
    li a1, 0
    mv a2, s3
    add a3, s6, s3
    mv a4, s4
    li a5, 0
    call mc_dma
    bnez a0, mc_write_end

mc_write_next:
    lw t0, HS_SIZE(s0)
    add t0, t0, s4
    sw t0, HS_SIZE(s0)
    add s1, s1, s4
    sub s2, s2, s4
    j mc_write_piece

mc_write_done:
    mv a0, s7
    j mc_write_end
mc_write_no_block:
    li t0, CR_CARD                      ; CS_FREE was wrong: unmount, so the next mount
    sw zero, CS_MOUNTED(t0)             ; reloads the caches and stales the handle
    li a0, MC_ERR_IO
; A CHANGED or IO error leaves the handle unmarked here: the card is unmounted
; (the card change or the failed command did it), so the next call's full mount
; stales the handle (mc_stale_all) before the handle can be used.
mc_write_end:
    lw ra, 44(sp)
    lw s0, 40(sp)
    lw s1, 36(sp)
    lw s2, 32(sp)
    lw s3, 28(sp)
    lw s4, 24(sp)
    lw s5, 20(sp)
    lw s6, 16(sp)
    lw s7, 12(sp)
    addi sp, sp, 48
    j mc_return

;----- mc_open (0x107, 13 3.15): a0 = name, a1 = src
; Order, like mc_load: NO_ID (no lock), then under the mutex the name (ARG),
; src (REFUSED), NO_HANDLE (no card access), then the mount, the file
; (NOT_FOUND) and its chain (mc_chain mode 0: a broken chain is CORRUPT, so
; mc_read can follow the FAT without bounds checks). The CRC is not checked
; (design 16). The handle: mode read, not stale, the file's slot, size, first
; block and type. A file the game is writing is not valid, so not found.
; Saved: s0 name -> entry, s1 owner low, s2 owner high, s3 owner result, s4
; handle number -> handle address.
; Uses a0-a5, t0-t6
; returns the handle number (0-3) or an error

mc_open:
    addi sp, sp, -32
    sw ra, 28(sp)
    sw s0, 24(sp)
    sw s1, 20(sp)
    sw s2, 16(sp)
    sw s3, 12(sp)
    sw s4, 8(sp)
    mv s0, a0
    mv a0, a1
    call mc_owner
    mv s3, a0                           ; 0, NO_ID or REFUSED
    mv s1, a1
    mv s2, a2
    li t0, MC_ERR_NO_ID
    beq s3, t0, mc_open_args
    call mc_lock
    mv a0, s0
    call mc_read_name
    bnez a0, mc_open_end
    mv a0, s3                           ; REFUSED after the name
    bnez s3, mc_open_end
    call mc_handle_free
    bltz a0, mc_open_end                ; NO_HANDLE: the card is not read
    mv s4, a0
    call mc_mount
    bnez a0, mc_open_end
    mv a1, s1
    mv a2, s2
    call mc_find
    bgez a0, mc_open_found
    li a0, MC_ERR_NOT_FOUND
    j mc_open_end
mc_open_found:
    mv s3, a0                           ; the slot
    slli a0, a0, 6
    li t0, CR_DIR
    add s0, a0, t0                      ; the entry
    lhu a0, MC_ENT_FIRST(s0)
    lw a1, MC_ENT_SIZE(s0)
    li a2, 0
    call mc_chain
    bnez a0, mc_open_corrupt

    slli t0, s4, MC_HANDLE_SHIFT
    li t1, CR_HANDLES
    add t0, t0, t1
    li t1, HM_READ
    sw t1, HS_MODE(t0)
    sw zero, HS_STALE(t0)
    sw s3, HS_SLOT(t0)
    lw t1, MC_ENT_SIZE(s0)
    sw t1, HS_SIZE(t0)
    lhu t1, MC_ENT_FIRST(s0)
    sw t1, HS_FIRST(t0)
    sw zero, HS_LAST(t0)
    sw zero, HS_CRC(t0)
    lbu t1, MC_ENT_TYPE(s0)
    sw t1, HS_TYPE(t0)
    mv a0, s4
    j mc_open_end
mc_open_corrupt:
    li a0, MC_ERR_CORRUPT

mc_open_end:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    lw s4, 8(sp)
    addi sp, sp, 32
    j mc_return
mc_open_args:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    lw s4, 8(sp)
    addi sp, sp, 32
    ret

;----- mc_read (0x108, 13 3.15): a0 = handle, a1 = offset, a2 = buffer, a3 = length
; Order: mutex, handle number and mode read (ARG), mount, the handle's stale
; code, then offset at or past the size or length 0: 0 (the buffer is not
; touched). n = min(length, size - offset), no overflow. The block of offset is
; found by following the FAT from HS_FIRST (the chain was checked by mc_open).
; Per block: MC_LENGTH = 4096, READ, then DMA channel 1 page buffer
; [offset & 0xFFF, ...) -> the game buffer (U rights). No CRC (design 16);
; the READ changes MC_CRC, which mc_write restores from HS_CRC.
; Saved: s0 handle address, s1 offset, s2 buffer, s3 bytes left, s4 block,
; s5 n.
; Uses a0-a5, t0-t6
; returns the bytes read, or an error

mc_read:
    addi sp, sp, -32
    sw ra, 28(sp)
    sw s0, 24(sp)
    sw s1, 20(sp)
    sw s2, 16(sp)
    sw s3, 12(sp)
    sw s4, 8(sp)
    sw s5, 4(sp)
    mv s1, a1
    mv s2, a2
    mv s3, a3
    call mc_lock
    li a1, HM_READ
    call mc_handle
    bltz a0, mc_read_end
    mv s0, a0
    call mc_mount
    bnez a0, mc_read_end
    lw a0, HS_STALE(s0)
    bnez a0, mc_read_end
    li a0, 0
    lw t0, HS_SIZE(s0)
    bgeu s1, t0, mc_read_end            ; at or past the end
    beqz s3, mc_read_end
    sub t0, t0, s1                      ; bytes to the end
    bleu s3, t0, mc_read_n
    mv s3, t0
mc_read_n:
    mv s5, s3

    ; the block of the offset
    lw s4, HS_FIRST(s0)
    srli s0, s1, 12                     ; blocks to skip
mc_read_skip:
    beqz s0, mc_read_piece
    mv a0, s4
    call mc_fat
    mv s4, a0
    addi s0, s0, -1
    j mc_read_skip

mc_read_piece:
    li t0, MC_REGS
    li t1, MC_BLOCK_SIZE
    sw t1, MC_LENGTH(t0)
    li a0, MC_CMD_READ
    mv a1, s4
    call mc_cmd
    bnez a0, mc_read_end
    slli a2, s1, 20
    srli a2, a2, 20                     ; offset in the block
    li a4, MC_BLOCK_SIZE
    sub a4, a4, a2                      ; room in the block
    bleu a4, s3, mc_read_len
    mv a4, s3
mc_read_len:
    mv s0, a4                           ; bytes of the piece
    li a0, DMA_CTL_START
    li a1, 0
    mv a3, s2
    li a5, 1                            ; game buffer
    call mc_dma
    bnez a0, mc_read_end
    add s1, s1, s0
    add s2, s2, s0
    sub s3, s3, s0
    beqz s3, mc_read_done
    mv a0, s4
    call mc_fat
    mv s4, a0
    j mc_read_piece

mc_read_done:
    mv a0, s5
mc_read_end:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    lw s4, 8(sp)
    lw s5, 4(sp)
    addi sp, sp, 32
    j mc_return

;----- mc_close (0x109, 13 3.15): a0 = handle
; Order: mutex, handle number and mode not free (ARG; no card access). The
; handle is then always freed. A read handle, stale or not: 0, the card is not
; read. A write handle already stale: freed, its stale code (MC_ERR_CHANGED:
; the file was not saved), no mount. Else mount; if the handle became stale (a
; full mount stales every handle, so every mount error too): freed, MC_ERR_CHANGED,
; not the mount's own error. Else the commit, in the
; order of 3.13 (the handle is already free, so mc_finish does not count it):
; (1) header dirty; (2) the staged bytes (size & 0xFFF) -> page buffer, the rest
; of the page buffer from CR_ZERO, MC_CRC = HS_CRC, MC_LENGTH = the staged
; bytes, WRITE of the last block, its CRC (an empty or whole-block file: HS_CRC);
; (3) the FAT blocks the stream changed (the stream never changes a directory
; block, and the reservation of the slot is not flushed); (4) the name
; to CR_NAME, the valid own entry of that name (old, last close wins), the
; sequence, the entry in the reserved slot, written; (5) old dropped; (6) header
; and FLUSH (mc_finish). The blocks and the slot are already taken (mc_create,
; mc_write): the commit needs no free block and no free slot, only the card.
; CS_MOUNTED is 0 from step 1 to the end: an error (CHANGED, IO) leaves the card
; unmounted, the dirty card is repaired by the next mount.
; Saved: s0 handle address, s1 staged bytes, s2 CRC -> sequence, s3 old slot.
; Uses a0-a5, t0-t6
; returns 0 or an error

mc_close:
    addi sp, sp, -32
    sw ra, 28(sp)
    sw s0, 24(sp)
    sw s1, 20(sp)
    sw s2, 16(sp)
    sw s3, 12(sp)
    mv s0, a0
    call mc_lock
    li t0, MC_HANDLES
    li a0, MC_ERR_ARG
    bgeu s0, t0, mc_close_end           ; unsigned: a huge number too
    slli t1, s0, MC_HANDLE_SHIFT
    li t0, CR_HANDLES
    add s0, t1, t0
    lw t2, HS_MODE(s0)
    beqz t2, mc_close_end               ; free
    li t1, HM_WRITE
    bne t2, t1, mc_close_free           ; a read handle: 0, stale or not
    lw t1, HS_STALE(s0)
    bnez t1, mc_close_stale
    call mc_mount
    lw t1, HS_STALE(s0)
    bnez t1, mc_close_stale             ; a full mount staled it: its code, whatever the mount said

    ; the commit: the handle is freed first
    sw zero, HS_MODE(s0)
    li t0, CR_CARD
    sw zero, CS_MOUNTED(t0)
    call mc_set_dirty                   ; step 1
    bnez a0, mc_close_end

    ; step 2: the last block
    lw t0, HS_SIZE(s0)
    slli s1, t0, 20
    srli s1, s1, 20                     ; staged = size & 0xFFF
    lw s2, HS_CRC(s0)
    beqz s1, mc_close_meta
    li t0, CR_HANDLES
    sub t0, s0, t0
    slli t0, t0, 12 - MC_HANDLE_SHIFT   ; the staging block of the handle
    li a1, CR_STAGE
    add a1, a1, t0
    li a0, DMA_CTL_START + DMA_CTL_DIR
    li a2, 0
    li a3, 0
    mv a4, s1
    li a5, 0
    call mc_dma
    bnez a0, mc_close_end
    li a0, DMA_CTL_START + DMA_CTL_DIR  ; the rest of the page buffer: zeros
    li a1, CR_ZERO
    mv a2, s1
    li a3, 0
    li a4, MC_BLOCK_SIZE
    sub a4, a4, s1
    li a5, 0
    call mc_dma
    bnez a0, mc_close_end
    li t0, MC_REGS
    sw s2, MC_CRC(t0)
    sw s1, MC_LENGTH(t0)
    li a0, MC_CMD_WRITE
    lw a1, HS_LAST(s0)
    call mc_cmd
    bnez a0, mc_close_end
    li t0, MC_REGS
    lw s2, MC_CRC(t0)

    ; step 3: the FAT blocks
mc_close_meta:
    call mc_flush_meta
    bnez a0, mc_close_end

    ; step 4: the entry in the reserved slot; the file it replaces
    addi a0, s0, HS_NAME
    li a1, CR_NAME
    call mc_copy_name
    li a0, 0
    call mc_owner
    call mc_find
    mv s3, a0                           ; old slot or -1
    call mc_next_seq
    mv a4, a0
    mv s1, a0                           ; the sequence
    lw a0, HS_SLOT(s0)
    lw a1, HS_TYPE(s0)
    lw a2, HS_FIRST(s0)
    lw a3, HS_SIZE(s0)
    mv a5, s2
    call mc_put_entry
    call mc_flush_meta
    bnez a0, mc_close_end

    ; step 5: the old file
    bltz s3, mc_close_finish
    mv a0, s3
    call mc_drop
    bnez a0, mc_close_end

    ; step 6
mc_close_finish:
    addi a0, s1, 1
    call mc_finish
    j mc_close_end

mc_close_stale:
    mv a0, t1                           ; MC_ERR_CHANGED: the file was not saved
    sw zero, HS_MODE(s0)
    j mc_close_end
mc_close_free:
    li a0, 0
    sw zero, HS_MODE(s0)
mc_close_end:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    addi sp, sp, 32
    j mc_return
