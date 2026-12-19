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
; @brief    NATOGA32 SDK debug: dbg_fail (16 3.15)
;
; The dbg_assert* macros that call dbg_fail are in n32sdk.inc.

.ifndef SDK_DEBUG
.define SDK_DEBUG

.include "n32sdk.inc"

.text
.align 2
;----- dbg_fail(a0 = msg): stops at an ebreak, for the debugger to show the
; message at a0. ra stays the caller's, as `call` set it. Never returns: if a
; debugger resumes, it breaks again.
.global dbg_fail
dbg_fail:
    ebreak
    j dbg_fail

.endif
