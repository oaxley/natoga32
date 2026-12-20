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

; Asset chunk types (16 3.8): the 4 bytes of the type as a little-endian word,
; as asset_type returns them.
.equ ASSET_TYPE_TILS,       0x534C4954  ; "TILS" BG tiles
.equ ASSET_TYPE_TMAP,       0x50414D54  ; "TMAP" BG map
.equ ASSET_TYPE_TPAL,       0x4C415054  ; "TPAL" BG palette
.equ ASSET_TYPE_TMAT,       0x54414D54  ; "TMAT" BG affine matrices
.equ ASSET_TYPE_SPRS,       0x53525053  ; "SPRS" sprite pixels
.equ ASSET_TYPE_SOAM,       0x4D414F53  ; "SOAM" OAM entries
.equ ASSET_TYPE_SPAL,       0x4C415053  ; "SPAL" sprite palette
.equ ASSET_TYPE_SMAT,       0x54414D53  ; "SMAT" sprite affine matrices
.equ ASSET_TYPE_FNTS,       0x53544E46  ; "FNTS" font glyphs
.equ ASSET_TYPE_FPAL,       0x4C415046  ; "FPAL" font palette
.equ ASSET_TYPE_ATRK,       0x4B525441  ; "ATRK" audio track
.equ ASSET_TYPE_AIFM,       0x4D464941  ; "AIFM" FM patch
.equ ASSET_TYPE_APCM,       0x4D435041  ; "APCM" sample
.equ ASSET_TYPE_MPUC,       0x4355504D  ; "MPUC" MPU programs
.equ ASSET_TYPE_CODE,       0x45444F43  ; "CODE" code module
.equ ASSET_TYPE_RSCV,       0x56435352  ; "RSCV" game program (no asset header)
.equ ASSET_TYPE_DSYM,       0x4D595364  ; "dSYM" debug symbols (no asset header)
.equ ASSET_TYPE_MCRD,       0x4452434D  ; "MCRD" memory card read list (no asset header)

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
; Changes rd, t0. rd, ra and rb must not be t0; rd may equal ra or rb.
.macro fx__mulk rd, ra, rb, f
    mulh t0, \ra, \rb
    mul \rd, \ra, \rb
    srli \rd, \rd, \f
    slli t0, t0, 32 - (\f)
    or \rd, \rd, t0
.endm

;----- fx_mul16 rd, ra, rb: rd = (ra x rb) >> 16, as fx_mul. Changes rd, t0.
; rd, ra and rb must not be t0; rd may equal ra or rb.
.macro fx_mul16 rd, ra, rb
    fx__mulk \rd, \ra, \rb, 16
.endm

;----- fx_mul12 rd, ra, rb: rd = (ra x rb) >> 12, as fx_mul. Changes rd, t0.
; rd, ra and rb must not be t0; rd may equal ra or rb.
.macro fx_mul12 rd, ra, rb
    fx__mulk \rd, \ra, \rb, 12
.endm

;----- fx_mul8 rd, ra, rb: rd = (ra x rb) >> 8, as fx_mul. Changes rd, t0.
; rd, ra and rb must not be t0; rd may equal ra or rb.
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
