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

;----- time_read lo, hi, tmp: the 64-bit time CSR (3 MHz ticks) in hi:lo.
; rdtimeh hi, rdtime lo, rdtimeh tmp; again while tmp != hi. Three distinct
; registers. Changes lo, hi, tmp.
.macro time_read lo, hi, tmp
time__read\@:
    rdtimeh \hi
    rdtime \lo
    rdtimeh \tmp
    bne \tmp, \hi, time__read\@
.endm

; Threads (16 3.14). Routines in lib/thread.s.

;----- thr_start entry, data: new.t a0, entry, data (registers). The new
; thread starts at entry with a0 = data; a0 = its tid (1-7). No free slot is
; a fatal trap (mcause 25). Changes a0.
.macro thr_start entry, data
    new.t a0, \entry, \data
.endm

;----- thr_start_l label, data: thr_start with an entry label. data is a
; register, not t0. Changes a0, t0.
.macro thr_start_l label, data
    la t0, \label
    new.t a0, t0, \data
.endm

;----- thr_enter: first line of a thread entry: tp = a0 (the data given to
; thr_start). Changes tp.
.macro thr_enter
    mv tp, a0
.endm

; Debug asserts (16 3.15). On failure they call dbg_fail (lib/debug.s) with
; a0 = msg, so the game must include debug.s. With .define SDK_NDEBUG (before
; the include of this file) they produce no code.
; Each changes nothing when true; a0, ra on failure (no return).

;----- dbg_assert reg, msg: fails when reg = 0.
.macro dbg_assert reg, msg
.ifndef SDK_NDEBUG
    bnez \reg, dbg__ok\@
    la a0, \msg
    call dbg_fail
dbg__ok\@:
.endif
.endm

;----- dbg_assert_eq a, b, msg: fails when a != b.
.macro dbg_assert_eq a, b, msg
.ifndef SDK_NDEBUG
    beq \a, \b, dbg__ok\@
    la a0, \msg
    call dbg_fail
dbg__ok\@:
.endif
.endm

;----- dbg_assert_ne a, b, msg: fails when a = b.
.macro dbg_assert_ne a, b, msg
.ifndef SDK_NDEBUG
    bne \a, \b, dbg__ok\@
    la a0, \msg
    call dbg_fail
dbg__ok\@:
.endif
.endm

;----- dbg_assert_ltu a, b, msg: fails unless a < b (unsigned).
.macro dbg_assert_ltu a, b, msg
.ifndef SDK_NDEBUG
    bltu \a, \b, dbg__ok\@
    la a0, \msg
    call dbg_fail
dbg__ok\@:
.endif
.endm

; Fixed-point maths (16 3.16). Routines in lib/fixed.s. Operands are
; registers, except the shift counts, which are numbers.

;----- fx__mulk rd, ra, rb, f: internal, fx_mul with f fixed (1-31).
; Changes rd, t0. ra / rb must not be t0; rd may equal ra or rb.
.macro fx__mulk rd, ra, rb, f
    mulh t0, \ra, \rb
    mul \rd, \ra, \rb
    srli \rd, \rd, \f
    slli t0, t0, 32 - (\f)
    or \rd, \rd, t0
.endm

;----- fx_mul16 rd, ra, rb: rd = (ra x rb) >> 16, as fx_mul. Changes rd, t0.
; ra / rb must not be t0; rd may equal ra or rb.
.macro fx_mul16 rd, ra, rb
    fx__mulk \rd, \ra, \rb, 16
.endm

;----- fx_mul12 rd, ra, rb: rd = (ra x rb) >> 12, as fx_mul. Changes rd, t0.
; ra / rb must not be t0; rd may equal ra or rb.
.macro fx_mul12 rd, ra, rb
    fx__mulk \rd, \ra, \rb, 12
.endm

;----- fx_mul8 rd, ra, rb: rd = (ra x rb) >> 8, as fx_mul. Changes rd, t0.
; ra / rb must not be t0; rd may equal ra or rb.
.macro fx_mul8 rd, ra, rb
    fx__mulk \rd, \ra, \rb, 8
.endm

;----- fx_from_int rd, rs, f: rd = rs << f (integer to f fraction bits).
; Changes rd.
.macro fx_from_int rd, rs, f
    slli \rd, \rs, \f
.endm

;----- fx_to_int rd, rs, f: rd = rs >> f, arithmetic (floor). Changes rd.
.macro fx_to_int rd, rs, f
    srai \rd, \rs, \f
.endm

;----- fx_conv rd, rs, from, to: rs with `from` fraction bits to `to`
; fraction bits: slli when to > from, srai (floor) when from > to, mv when
; equal. Changes rd.
.macro fx_conv rd, rs, from, to
.if (\to) > (\from)
    slli \rd, \rs, (\to) - (\from)
.else
.if (\from) > (\to)
    srai \rd, \rs, (\from) - (\to)
.else
    mv \rd, \rs
.endif
.endif
.endm

.endif
