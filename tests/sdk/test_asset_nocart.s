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
; @brief    SDK asset.s with no cartridge (16 3.8, 5.3 row asset)
;
; Check ids:
;   1-5     asset_count = 0; asset_type, asset_size, asset_load_payload ->
;           SDK_ERR_ASSET; asset_load -> bad asset id (-21)
;   10      x_buf unchanged
;   20      number of checks run

.include "sdk_test.inc"
.include "n32sdk.inc"

.bss
.align 3
x_buf:      .space 8

.text
.align 2

.global t_main
t_main:
    t_begin
    li t1, 0x5A5A5A5A
    la t0, x_buf
    sw t1, 0(t0)
    sw t1, 4(t0)

    call asset_count
    t_eqi a0, 0, 1
    li a0, 0
    call asset_type
    t_eqi a0, SDK_ERR_ASSET, 2
    li a0, 0
    call asset_size
    t_eqi a0, SDK_ERR_ASSET, 3
    li a0, 0
    li a1, 0
    li a2, 4
    la a3, x_buf
    call asset_load
    t_eqi a0, ASSET_ERR_DMA_BASE - DMA_ERR_ASSET, 4
    li a0, 0
    la a1, x_buf
    call asset_load_payload
    t_eqi a0, SDK_ERR_ASSET, 5

    la t0, x_buf
    lw t1, 0(t0)
    lw t2, 4(t0)
    xor t1, t1, t2
    li t3, 0x5A5A5A5A
    xor t2, t2, t3
    or t1, t1, t2
    t_eqi t1, 0, 10

    la t0, t_result
    lw t1, T_RUN(t0)
    t_eqi t1, 6, 20
    t_end

.include "asset.s"
