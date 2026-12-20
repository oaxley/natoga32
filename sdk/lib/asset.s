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
; @brief    NATOGA32 SDK cartridge assets: asset_* (16 3.8)
;
; Reads the cartridge index (CH mirror) and copies assets with DMA channel 0.
; Every routine follows the SDK calling convention (16 3.2): it changes only
; a0-a7, t0-t6 and ra and uses no stack. asset_count, asset_type and
; asset_size run to their end; asset_start, asset_wait and asset_load* give
; the CPU away (they sleep on HW_DMA0).
;
; A refused DMA start returns ASSET_ERR_DMA_BASE - code (-17..-26). The
; destination of a copy keeps its old content until the end of the copy: use
; it only after asset_wait (asset_load and the helpers wait for you).

.ifndef SDK_ASSET
.define SDK_ASSET

.include "n32sdk.inc"

; registers of the cartridge and of DMA channel 0 (cartridge to memory)
.equ ASSET__CART_REGS,    IO_BASE + IO_SLOT_CARTRIDGE * IO_SLOT_SIZE
.equ ASSET__DMA_REGS,     IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE + DMA_CH_BASE + DMA_CH_CART * DMA_CH_SIZE
.equ ASSET__INDX,         MMAP_CART_HEADER + CH_INDX     ; entry of id at + id * 16
.equ ASSET__ENTRY_SHIFT,  4                               ; 16 bytes per entry
.equ ASSET__E_TYPE,       0                               ; entry: chunk type
.equ ASSET__E_LENGTH,     12                              ; entry: chunk data length
.equ ASSET__HEADER,       8                               ; asset header, never copied

; VRAM zones of the helpers
.equ ASSET__TILE_SHIFT,   7                               ; 128 bytes per BG tile
.equ ASSET__SHEET_SHIFT,  8                               ; 256 tiles per sheet
.equ ASSET__TILES,        VRAM_BG_TILES_SIZE >> ASSET__TILE_SHIFT     ; 4,096
.equ ASSET__SHEETS,       ASSET__TILES >> ASSET__SHEET_SHIFT          ; 16
.equ ASSET__BLOCK_SHIFT,  6                               ; 64 bytes per sprite block
.equ ASSET__BLOCKS,       VRAM_SPRITES_SIZE >> ASSET__BLOCK_SHIFT     ; 8,192
.equ ASSET__FONT_SHIFT,   16                              ; 64 KiB per font
.equ ASSET__FONTS,        VRAM_FONTS_SIZE >> ASSET__FONT_SHIFT        ; 4

.text
.align 2

;----- asset_count() -> a0 = number of assets (CART_INDX_COUNT), 0 with no
; valid cartridge. Changes a0, t0.
.global asset_count
asset_count:
    li t0, ASSET__CART_REGS
    lw a0, CART_INDX_COUNT(t0)
    ret

;----- asset_type(a0 = id) -> a0 = chunk type of asset id, as a little-endian
; word (ASSET_TYPE_*), or SDK_ERR_ASSET when id >= asset_count() (unsigned).
; Changes t0, t1.
.global asset_type
asset_type:
    li t0, ASSET__CART_REGS
    lw t1, CART_INDX_COUNT(t0)
    bgeu a0, t1, asset__err_asset
    slli a0, a0, ASSET__ENTRY_SHIFT
    li t0, ASSET__INDX
    add t0, t0, a0
    lw a0, ASSET__E_TYPE(t0)
    ret

;----- asset_size(a0 = id) -> a0 = length of the chunk data of asset id, or
; SDK_ERR_ASSET when id >= asset_count() (unsigned). Changes t0, t1.
.global asset_size
asset_size:
    li t0, ASSET__CART_REGS
    lw t1, CART_INDX_COUNT(t0)
    bgeu a0, t1, asset__err_asset
    slli a0, a0, ASSET__ENTRY_SHIFT
    li t0, ASSET__INDX
    add t0, t0, a0
    lw a0, ASSET__E_LENGTH(t0)
    ret

;----- asset_start(a0 = id, a1 = offset, a2 = length, a3 = dst) -> a0 = 0, or
; ASSET_ERR_DMA_BASE - code when the DMA refuses the start. Copies length
; bytes from offset in the chunk data of asset id to dst with DMA channel 0
; and returns without waiting for the end. Waits first while channel 0 is
; busy (gives the CPU away). No check of its own: a bad id gives -21, past
; the end of the asset -22, length 0 -18. Changes a0, t0-t2.
.global asset_start
asset_start:
    li t0, ASSET__DMA_REGS
    li t2, HW_DMA0
asset__start_idle:
    lw t1, DMA_STATUS(t0)
    andi t1, t1, DMA_STATUS_BUSY
    beqz t1, asset__start_go
    sleep.t t2, zero                ; a wake may be spurious, or another
    j asset__start_idle             ; thread may have started a copy: check again
asset__start_go:
    sw a0, DMA_SRC(t0)
    sw a1, DMA_SRC_OFFSET(t0)
    sw a3, DMA_DST(t0)
    sw a2, DMA_LEN(t0)
    li t1, DMA_CTL_START
    sw t1, DMA_CTL(t0)
    lw t1, DMA_STATUS(t0)           ; right after: a later read may show another start
    srli t1, t1, DMA_STATUS_ERROR_SHIFT
    andi t1, t1, 0xFF
    li a0, 0
    beqz t1, asset__start_done
    li a0, ASSET_ERR_DMA_BASE
    sub a0, a0, t1
asset__start_done:
    ret

;----- asset_wait(): gives the CPU away until DMA channel 0 is idle (the end
; of the last asset_start, or of a later copy of another thread).
; Changes t0-t2.
.global asset_wait
asset_wait:
    li t0, ASSET__DMA_REGS
    li t2, HW_DMA0
asset__wait_loop:
    lw t1, DMA_STATUS(t0)
    andi t1, t1, DMA_STATUS_BUSY
    beqz t1, asset__wait_done
    sleep.t t2, zero                ; a wake may be spurious: check again
    j asset__wait_loop
asset__wait_done:
    ret

;----- asset_load(a0 = id, a1 = offset, a2 = length, a3 = dst) -> a0 = 0 or
; the error of asset_start: asset_start, then asset_wait when it started.
; Changes a0, t0-t3.
.global asset_load
asset_load:
    mv t3, ra
    jal asset_start
    mv ra, t3
    bnez a0, asset__load_done
    j asset_wait                    ; a0 stays 0
asset__load_done:
    ret

;----- asset_load_payload(a0 = id, a1 = dst) -> a0 = 0 or an error: copies the
; payload of asset id (its data after the 8-byte asset header) to dst and
; waits for the end. SDK_ERR_ASSET: bad id, a chunk with no asset header
; (RSCV, dSYM, MCRD) or data shorter than 8 bytes. Data of 8 bytes: 0,
; nothing copied. Changes a0-a3, t0-t3, t5.
.global asset_load_payload
asset_load_payload:
    jal t5, asset__check
    bnez t1, asset__ret_t1
    beqz t3, asset__ret_zero
    mv a3, a1
    mv a2, t3
    li a1, ASSET__HEADER
    j asset_load

;----- asset_load_tiles(a0 = id, a1 = sheet, a2 = tile) -> a0 = 0 or an error:
; the payload of asset id into the BG tile array from tile sheet * 256 + tile
; (128 bytes per tile), then waits for the end. Errors as asset_load_payload;
; SDK_ERR_ARG when the tile index is >= 4,096 (unsigned) or the payload
; passes the end of VRAM_BG_TILES (nothing written). Changes a0-a3, t0-t3, t5.
.global asset_load_tiles
asset_load_tiles:
    jal t5, asset__check
    bnez t1, asset__ret_t1
    li t0, ASSET__SHEETS
    bgeu a1, t0, asset__err_arg
    li t0, ASSET__TILES
    bgeu a2, t0, asset__err_arg
    slli a1, a1, ASSET__SHEET_SHIFT
    add a1, a1, a2
    bgeu a1, t0, asset__err_arg
    slli a1, a1, ASSET__TILE_SHIFT
    li a3, VRAM_BG_TILES
    add a3, a3, a1
    li t2, VRAM_BG_TILES + VRAM_BG_TILES_SIZE
    j asset__to_zone

;----- asset_load_sprites(a0 = id, a1 = block) -> a0 = 0 or an error: the
; payload of asset id into the sprite array from block `block` (64 bytes per
; block), then waits for the end. Errors as asset_load_payload; SDK_ERR_ARG
; when block >= 8,192 (unsigned) or the payload passes the end of
; VRAM_SPRITES (nothing written). Changes a0-a3, t0-t3, t5.
.global asset_load_sprites
asset_load_sprites:
    jal t5, asset__check
    bnez t1, asset__ret_t1
    li t0, ASSET__BLOCKS
    bgeu a1, t0, asset__err_arg
    slli a1, a1, ASSET__BLOCK_SHIFT
    li a3, VRAM_SPRITES
    add a3, a3, a1
    li t2, VRAM_SPRITES + VRAM_SPRITES_SIZE
    j asset__to_zone

;----- asset_load_font(a0 = id, a1 = font) -> a0 = 0 or an error: the payload
; of asset id into font `font` of the fonts array (64 KiB per font), then
; waits for the end. Errors as asset_load_payload; SDK_ERR_ARG when font >= 4
; (unsigned) or the payload passes the end of VRAM_FONTS (nothing written).
; Changes a0-a3, t0-t3, t5.
.global asset_load_font
asset_load_font:
    jal t5, asset__check
    bnez t1, asset__ret_t1
    li t0, ASSET__FONTS
    bgeu a1, t0, asset__err_arg
    slli a1, a1, ASSET__FONT_SHIFT
    li a3, VRAM_FONTS
    add a3, a3, a1
    li t2, VRAM_FONTS + VRAM_FONTS_SIZE
    j asset__to_zone

;----- asset__check: internal, called with jal t5. a0 = id -> t1 = 0 and
; t3 = payload length (data length - 8), or t1 = SDK_ERR_ASSET (bad id, no
; asset header, data shorter than 8 bytes). Changes t0, t1, t3.
asset__check:
    li t0, ASSET__CART_REGS
    lw t1, CART_INDX_COUNT(t0)
    bgeu a0, t1, asset__check_bad
    slli t0, a0, ASSET__ENTRY_SHIFT
    li t1, ASSET__INDX
    add t0, t0, t1
    lw t1, ASSET__E_TYPE(t0)
    li t3, ASSET_TYPE_RSCV
    beq t1, t3, asset__check_bad
    li t3, ASSET_TYPE_DSYM
    beq t1, t3, asset__check_bad
    li t3, ASSET_TYPE_MCRD
    beq t1, t3, asset__check_bad
    lw t3, ASSET__E_LENGTH(t0)
    li t1, ASSET__HEADER
    bltu t3, t1, asset__check_bad
    addi t3, t3, -ASSET__HEADER
    li t1, 0
    jr t5
asset__check_bad:
    li t1, SDK_ERR_ASSET
    jr t5

;----- asset__to_zone: internal, reached by j from a helper (ra = the
; caller's). a0 = id, a3 = start in VRAM, t2 = end of the zone, t3 = payload
; length: SDK_ERR_ARG when start + length passes t2, 0 when length is 0,
; else asset_load(id, 8, length, start).
asset__to_zone:
    sub t0, t2, a3
    bltu t0, t3, asset__err_arg
    beqz t3, asset__ret_zero
    mv a2, t3
    li a1, ASSET__HEADER
    j asset_load

; shared returns
asset__ret_t1:
    mv a0, t1
    ret
asset__ret_zero:
    li a0, 0
    ret
asset__err_arg:
    li a0, SDK_ERR_ARG
    ret
asset__err_asset:
    li a0, SDK_ERR_ASSET
    ret

.endif
