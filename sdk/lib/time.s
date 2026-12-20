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
; @brief    NATOGA32 SDK time: time_now (16 3.14)
;
; The time CSR counts 3 MHz ticks since the reset (cycle / 6): one frame is
; 50,000 ticks, TIME_TICKS_PER_MS ticks a millisecond. The time_read macro is
; in n32sdk.inc. time_now follows the SDK calling convention (16 3.2), uses
; no stack and does not give the CPU away.

.ifndef SDK_TIME
.define SDK_TIME

.include "n32sdk.inc"

.text
.align 2

;----- time_now() -> a0 = time low, a1 = time high (3 MHz ticks), read by
; time_read. Changes t0, a0, a1.
.global time_now
time_now:
    time_read a0, a1, t0
    ret

.endif
