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
; @brief    NATOGA32 SDK constants, error codes and macros (16 3.1-3.3)
;
; Include it at the top of the game's main file. No code, no .bss.
;
; Calling convention (16 3.2): standard RISC-V ILP32.
;
; - Arguments a0-a7, result a0 (64-bit result: a0 low, a1 high).
;   Errors: negative a0, or 0 for a routine that returns a pointer.
; - ra, t0-t6, a0-a7 may be changed; s0-s11, sp, gp, tp are kept.
; - sp 16-byte aligned at each call. A routine uses at most 256 bytes
;   of stack (thread stacks are 64 KiB).
; - gp is never used by the SDK. tp belongs to the game: the SDK reserves
;   no part of the tp block; thr_enter only sets it.
; - Macros in this file say in their comment which registers they change.
;
; Giving the CPU away: threads are cooperative, so code that does not run
; yield.t, sleep.t or ecall cannot be interrupted by another thread. The
; shared SDK state (heap, text terminal, input state, random state) needs
; no lock, as long as the routines that touch it never give the CPU away.
; Only these give the CPU away:
;   asset_start, asset_wait, asset_load*, oam_flush, oam_flush_wait,
;   mem_dma_copy, thr_yield, thr_sleep, thr_wait, thr_wait_frame,
;   thr_wait_frames, thr_lock, and every syscall macro (the ROM sleeps on
;   DMA inside load_module, load_mpuc and the card calls).
; Every other SDK routine runs to its end without a thread switch.

.ifndef SDK_N32SDK_INC
.define SDK_N32SDK_INC

.include "n32hw.inc"
.include "n32sys.inc"

; Error codes (16 3.3). Syscall codes LD_ERR_* / MC_ERR_* (-1..-15) are passed
; through; a refused DMA start returns ASSET_ERR_DMA_BASE - code (-17..-26);
; SDK_ERR_* grow downward from -32.
.equ ASSET_ERR_DMA_BASE,    -16         ; minus the 08 3.4 DMA code 1-10
.equ SDK_ERR_ARG,           -32         ; bad argument
.equ SDK_ERR_ASSET,         -33         ; no valid cartridge, id >= count, or not an asset

; Time (16 3.14)
.equ TIME_TICKS_PER_MS,     TIMER_FREQUENCY_HZ / 1000   ; time CSR ticks per millisecond

.endif
