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
; @brief    NATOGA32 boot ROM: trap handler

;----- Trap handler: red band, "SYSTEM ERROR" and mcause, then idle forever

trap_handler:
    li sp, ROM_STACK_TOP

    li a0, COLOR_ERROR
    li a1, 0
    li a2, 64
    call fill_rows

    la a0, msg_error
    li a1, 16
    li a2, 16
    li a3, COLOR_WHITE
    call draw_text

    ; mcause as 8 hex digits
    csrr t0, CSR_MCAUSE
    li t1, HEX_BUFFER
    addi t2, t1, 8
    li t3, 10
trap_hex_loop:
    srli t4, t0, 28
    slli t0, t0, 4
    addi t5, t4, '0'
    blt t4, t3, trap_hex_store
    addi t5, t4, 'A' - 10
trap_hex_store:
    sb t5, 0(t1)
    addi t1, t1, 1
    bne t1, t2, trap_hex_loop
    sb zero, 0(t1)

    li a0, HEX_BUFFER
    li a1, 16
    li a2, 40
    li a3, COLOR_WHITE
    call draw_text

trap_idle:
    call wait_vblank
    j trap_idle

msg_error:
    .string "SYSTEM ERROR"
