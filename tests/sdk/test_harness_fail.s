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
; @brief    SDK test harness self-test: a failed check (id 42) and an
;           unexpected ecall must be seen by the C++ side (16 5.3)
;
; The failed check makes failed = 1; the trap handler adds one for the ecall.

.include "sdk_test.inc"

.text
.global t_main
t_main:
    t_begin
    li a0, 1
    t_eqi a0, 1, 41                 ; passes
    t_eqi a0, 2, 42                 ; fails: failed = 1, first = 42
    ecall                           ; unexpected: cause 8, done, failed = 2
    t_end
