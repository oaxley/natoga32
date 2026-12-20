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
; @brief    SDK asset.s: index, loads on DMA channel 0, payload / tile / sprite / font helpers (16 3.8, 5.3 row asset)
;
; The cartridge is built by "SDK asset" in tests/libvc/test_sdk.cpp:
;   0 RSCV (16 bytes), 1 TILS = header + 00..0F, 2 TMAP = header only,
;   3 TPAL = 4 bytes, 4 SPRS = header + 256 bytes i, 5 FNTS = header + 64
;   bytes 0xF0 ^ i, 6 TILS = header + 256 bytes i.
;
; Check ids:
;   1-6     asset_count, asset_type, asset_size; bad ids
;   10-12   asset_load of a known asset; guards around x_buf
;   20-22   DMA errors: past the end, bad id, length 0
;   30-35   asset_start while channel 0 is busy: the next start waits
;   40-48   asset_load_payload: 16 bytes; 8-byte asset; short asset; RSCV
;   50-56   asset_load_tiles: tile 515; tile 4096; 256 bytes past the end
;   60-64   asset_load_sprites: past the end; block 10
;   70-73   asset_load_font: font 3; font 4
;   100-299 t_call_keep on each routine (20 ids each)
;   400-402 t_no_yield on asset_count, asset_type, asset_size
;   500     number of checks run

.include "sdk_test.inc"
.include "n32sdk.inc"

.equ X_ID_RSCV,     0
.equ X_ID_TILS,     1
.equ X_ID_TMAP,     2
.equ X_ID_TPAL,     3
.equ X_ID_SPRS,     4
.equ X_ID_FNTS,     5
.equ X_ID_TILS_BIG, 6
.equ X_COUNT,       7

.equ X_DMA0_STATUS, IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE + DMA_CH_BASE + DMA_CH_CART * DMA_CH_SIZE + DMA_STATUS
.equ X_GUARD_VALUE, 0xDEADBEEF
.equ X_FILL,        0xCC
.equ X_TILE_515,    VRAM_BG_TILES + (2 * 256 + 3) * 128
.equ X_TILE_LAST,   VRAM_BG_TILES + 4095 * 128
.equ X_BLOCK_10,    VRAM_SPRITES + 10 * 64
.equ X_BLOCK_LAST,  VRAM_SPRITES + 8191 * 64
.equ X_FONT_3,      VRAM_FONTS + 3 * 65536

.bss
.align 3
x_pre:      .space 8                ; guard words before x_buf
x_buf:      .space 16
x_post:     .space 8                ; guard words after x_buf
x_big:      .space 256

.text
.align 2

;----- x_seq(a0 = addr, a1 = n, a2 = x) -> a0 = 0 when byte i is (i ^ x) & 0xFF
; for i in 0..n-1, else 1.
x_seq:
    li t0, 0
x__seq_loop:
    bgeu t0, a1, x__seq_ok
    add t1, a0, t0
    lbu t1, 0(t1)
    xor t2, t0, a2
    andi t2, t2, 0xFF
    bne t1, t2, x__seq_bad
    addi t0, t0, 1
    j x__seq_loop
x__seq_ok:
    li a0, 0
    ret
x__seq_bad:
    li a0, 1
    ret

;----- x_fill(a0 = addr, a1 = n, a2 = byte): n bytes of `byte`.
x_fill:
    add a1, a0, a1
x__fill_loop:
    bgeu a0, a1, x__fill_done
    sb a2, 0(a0)
    addi a0, a0, 1
    j x__fill_loop
x__fill_done:
    ret

;----- x_buf_filled() -> a0 = 0 when x_buf holds 16 bytes X_FILL.
x_buf_filled:
    la a0, x_buf
    li a1, 16
    li a2, X_FILL
    j x_seq_const

;----- x_seq_const(a0 = addr, a1 = n, a2 = byte) -> a0 = 0 when the n bytes
; are `byte`, else 1.
x_seq_const:
    add a1, a0, a1
x__const_loop:
    bgeu a0, a1, x__const_ok
    lbu t0, 0(a0)
    bne t0, a2, x__const_bad
    addi a0, a0, 1
    j x__const_loop
x__const_ok:
    li a0, 0
    ret
x__const_bad:
    li a0, 1
    ret

;----- x_guard_ok() -> a0 = 0 when the four guard words are X_GUARD_VALUE.
x_guard_ok:
    li t2, X_GUARD_VALUE
    li a0, 0
    la t0, x_pre
    lw t1, 0(t0)
    xor t1, t1, t2
    or a0, a0, t1
    lw t1, 4(t0)
    xor t1, t1, t2
    or a0, a0, t1
    la t0, x_post
    lw t1, 0(t0)
    xor t1, t1, t2
    or a0, a0, t1
    lw t1, 4(t0)
    xor t1, t1, t2
    or a0, a0, t1
    ret

;----- x_clear_buf(): x_buf = 16 bytes X_FILL.
x_clear_buf:
    la a0, x_buf
    li a1, 16
    li a2, X_FILL
    j x_fill

.global t_main
t_main:
    t_begin
    li t1, X_GUARD_VALUE
    la t0, x_pre
    sw t1, 0(t0)
    sw t1, 4(t0)
    la t0, x_post
    sw t1, 0(t0)
    sw t1, 4(t0)

    ; ----- index (ids 1-6)
    call asset_count
    t_eqi a0, X_COUNT, 1
    li a0, X_ID_RSCV
    call asset_type
    t_eqi a0, ASSET_TYPE_RSCV, 2
    li a0, X_ID_TILS
    call asset_type
    t_eqi a0, ASSET_TYPE_TILS, 3
    li a0, X_ID_TILS
    call asset_size
    t_eqi a0, 24, 4
    li a0, X_COUNT
    call asset_type
    t_eqi a0, SDK_ERR_ASSET, 5
    li a0, 0xFFFFFFFF
    call asset_size
    t_eqi a0, SDK_ERR_ASSET, 6

    ; ----- asset_load of a known asset (ids 10-12)
    call x_clear_buf
    li a0, X_ID_TILS
    li a1, 8
    li a2, 16
    la a3, x_buf
    call asset_load
    t_eqi a0, 0, 10
    la a0, x_buf
    li a1, 16
    li a2, 0
    call x_seq
    t_eqi a0, 0, 11
    call x_guard_ok
    t_eqi a0, 0, 12

    ; ----- DMA errors (ids 20-22)
    li a0, X_ID_TILS
    li a1, 20
    li a2, 8
    la a3, x_buf
    call asset_load
    t_eqi a0, ASSET_ERR_DMA_BASE - DMA_ERR_ASSET_END, 20
    li a0, 9
    li a1, 0
    li a2, 4
    la a3, x_buf
    call asset_load
    t_eqi a0, ASSET_ERR_DMA_BASE - DMA_ERR_ASSET, 21
    li a0, X_ID_TILS
    li a1, 0
    li a2, 0
    la a3, x_buf
    call asset_load
    t_eqi a0, ASSET_ERR_DMA_BASE - DMA_ERR_ZERO_LEN, 22

    ; ----- asset_start while channel 0 is busy (ids 30-35)
    call x_clear_buf
    li a0, X_ID_SPRS
    li a1, 8
    li a2, 256
    la a3, x_big
    call asset_start
    t_eqi a0, 0, 30
    li t0, X_DMA0_STATUS
    lw t0, 0(t0)
    andi t0, t0, DMA_STATUS_BUSY
    t_eqi t0, 1, 31                 ; returned before the end of the copy
    li a0, X_ID_TILS
    li a1, 8
    li a2, 16
    la a3, x_buf
    call asset_load                 ; its start waits for the first copy
    t_eqi a0, 0, 32
    call asset_wait
    la a0, x_big
    li a1, 256
    li a2, 0
    call x_seq
    t_eqi a0, 0, 33
    la a0, x_buf
    li a1, 16
    li a2, 0
    call x_seq
    t_eqi a0, 0, 34
    call x_guard_ok
    t_eqi a0, 0, 35

    ; ----- asset_load_payload (ids 40-48)
    call x_clear_buf
    li a0, X_ID_TILS
    la a1, x_buf
    call asset_load_payload
    t_eqi a0, 0, 40
    la a0, x_buf
    li a1, 16
    li a2, 0
    call x_seq
    t_eqi a0, 0, 41
    call x_clear_buf
    li a0, X_ID_TMAP
    la a1, x_buf
    call asset_load_payload
    t_eqi a0, 0, 42                 ; 8-byte asset: 0, nothing copied
    call x_buf_filled
    t_eqi a0, 0, 43
    li a0, X_ID_TPAL
    la a1, x_buf
    call asset_load_payload
    t_eqi a0, SDK_ERR_ASSET, 44     ; shorter than the asset header
    li a0, X_ID_RSCV
    la a1, x_buf
    call asset_load_payload
    t_eqi a0, SDK_ERR_ASSET, 45     ; no asset header
    li a0, X_COUNT
    la a1, x_buf
    call asset_load_payload
    t_eqi a0, SDK_ERR_ASSET, 46     ; bad id
    call x_buf_filled
    t_eqi a0, 0, 47
    call x_guard_ok
    t_eqi a0, 0, 48

    ; ----- asset_load_tiles (ids 50-56)
    li a0, X_ID_TILS
    li a1, 2
    li a2, 3
    call asset_load_tiles
    t_eqi a0, 0, 50
    li a0, X_TILE_515
    li a1, 16
    li a2, 0
    call x_seq
    t_eqi a0, 0, 51
    li a0, X_ID_TILS
    li a1, 16
    li a2, 0
    call asset_load_tiles
    t_eqi a0, SDK_ERR_ARG, 52       ; tile 4096
    li a0, X_ID_TILS
    li a1, 0
    li a2, 4096
    call asset_load_tiles
    t_eqi a0, SDK_ERR_ARG, 53       ; tile 4096 from sheet 0
    li a0, X_ID_TILS_BIG
    li a1, 15
    li a2, 255
    call asset_load_tiles
    t_eqi a0, SDK_ERR_ARG, 54       ; 256 bytes into the last tile (128)
    li a0, X_TILE_LAST
    li a1, 128
    li a2, 0
    call x_seq_const
    t_eqi a0, 0, 55                 ; nothing written
    li a0, X_ID_TPAL
    li a1, 0
    li a2, 0
    call asset_load_tiles
    t_eqi a0, SDK_ERR_ASSET, 56

    ; ----- asset_load_sprites (ids 60-64)
    li a0, X_ID_SPRS
    li a1, 8191
    call asset_load_sprites
    t_eqi a0, SDK_ERR_ARG, 60       ; 256 bytes from the last block (64)
    li a0, X_BLOCK_LAST
    li a1, 64
    li a2, 0
    call x_seq_const
    t_eqi a0, 0, 61                 ; nothing written
    li a0, X_ID_SPRS
    li a1, 10
    call asset_load_sprites
    t_eqi a0, 0, 62
    li a0, X_BLOCK_10
    li a1, 256
    li a2, 0
    call x_seq
    t_eqi a0, 0, 63
    li a0, X_ID_SPRS
    li a1, 8192
    call asset_load_sprites
    t_eqi a0, SDK_ERR_ARG, 64

    ; ----- asset_load_font (ids 70-73)
    li a0, X_ID_FNTS
    li a1, 3
    call asset_load_font
    t_eqi a0, 0, 70
    li a0, X_FONT_3
    li a1, 64
    li a2, 0xF0
    call x_seq
    t_eqi a0, 0, 71
    li a0, X_ID_FNTS
    li a1, 4
    call asset_load_font
    t_eqi a0, SDK_ERR_ARG, 72
    li a0, X_ID_FNTS
    li a1, 0xFFFFFFFF
    call asset_load_font
    t_eqi a0, SDK_ERR_ARG, 73

    ; ----- t_call_keep (ids 100-299)
    t_call_keep asset_count, 100
    li a0, X_ID_TILS
    t_call_keep asset_type, 120
    li a0, X_ID_TILS
    t_call_keep asset_size, 140
    li a0, X_ID_TILS
    li a1, 8
    li a2, 16
    la a3, x_buf
    t_call_keep asset_start, 160
    t_call_keep asset_wait, 180
    li a0, X_ID_TILS
    li a1, 8
    li a2, 16
    la a3, x_buf
    t_call_keep asset_load, 200
    li a0, X_ID_TILS
    la a1, x_buf
    t_call_keep asset_load_payload, 220
    li a0, X_ID_TILS
    li a1, 2
    li a2, 3
    t_call_keep asset_load_tiles, 240
    li a0, X_ID_SPRS
    li a1, 10
    t_call_keep asset_load_sprites, 260
    li a0, X_ID_FNTS
    li a1, 3
    t_call_keep asset_load_font, 280

    ; ----- t_no_yield (ids 400-402)
    t_spin_start
    t_no_yield asset_count, 400
    li a0, X_ID_TILS
    t_no_yield asset_type, 401
    li a0, X_ID_TILS
    t_no_yield asset_size, 402

    ; checks run: 6 + 3 + 3 + 6 + 9 + 7 + 5 + 4 + 10 * 14 + 3 = 186
    la t0, t_result
    lw t1, T_RUN(t0)
    t_eqi t1, 186, 500
    t_end

.include "asset.s"
