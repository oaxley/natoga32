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
; @brief    SDK test harness: result block, check macros, trap handler (16 5.3)
;
; Test code, not SDK code. A test program starts with
;   .include "sdk_test.inc"
; then the SDK file under test (.include "n32sdk.inc" first when the test uses
; macros), and puts its entry label t_main in .text. tests/libvc/sdk_loader.h
; loads it straight into a Console: thread 0 in U at t_main, mtvec = t_trap.
;
; Every check macro changes only t4, t5 and t6 (t_call_keep also lets the
; routine change what the calling convention allows: a0-a7, t0-t6; it keeps
; s0-s11, sp and ra for the caller; t_no_yield also changes ra and what the
; routine changes; t_spin_start, not a check, changes t4-t6 and a0). Check ids
; should be 1 or more: T_FIRST = 0 means "no failure".

.ifndef T_SDK_TEST_INC
.define T_SDK_TEST_INC

.include "n32hw.inc"

; result block offsets (mirrored by tests/libvc/sdk_loader.h)
.equ T_MAGIC,       0           ; T_MAGIC_VALUE once the program started
.equ T_RUN,         4           ; checks run
.equ T_FAILED,      8           ; checks failed
.equ T_FIRST,       12          ; id of the first failed check (0 if none)
.equ T_DONE,        16          ; 1 when the program has finished
.equ T_CAUSE,       20          ; mcause of an unexpected trap (0 if none)
.equ T_EPC,         24          ; mepc of the unexpected trap
.equ T_ARMED,       28          ; resume address of an expected ebreak, 0 when not armed
.equ T_FAILS,       32          ; number of expected ebreaks caught
.equ T_MSG,         36          ; a0 at the last caught ebreak
.equ T_RA,          40          ; ra at the last caught ebreak
.equ T_SIZE,        44

.equ T_MAGIC_VALUE, 0x54444B53

.equ T__CSR_MSCRATCH,   0x340
.equ T__CSR_MEPC,       0x341
.equ T__CSR_MCAUSE,     0x342
.equ T__CAUSE_BREAK,    3
.equ T__PATTERN,        0xA5A5A5A5
.equ T__KEEP_BASE,      0x5E000000

.bss
.align 3
t_result:
    .space T_SIZE
.align 2
t__fails_saved:                 ; T_FAILS at the last t_expect_fail
    .space 4
t__keep:                        ; t_call_keep: s0-s11, ra, sp of the caller
    .space 56
t__spin_started:                ; 1 once t_spin_start has started t__spin
    .space 4
t__spin_count:                  ; turns of the spin thread
    .space 4
t__spin_before:                 ; t_no_yield: t__spin_count before the call
    .space 4

;----- internal: count one check, t4 = 0 when it passed. Changes t4-t6.
.macro t__count id
    la t6, t_result
    lw t5, T_RUN(t6)
    addi t5, t5, 1
    sw t5, T_RUN(t6)
    beqz t4, t__pass\@
    lw t5, T_FAILED(t6)
    addi t5, t5, 1
    sw t5, T_FAILED(t6)
    lw t5, T_FIRST(t6)
    bnez t5, t__pass\@
    li t5, \id
    sw t5, T_FIRST(t6)
t__pass\@:
.endm

;----- t_begin: stores the magic. Changes t5, t6.
.macro t_begin
    la t6, t_result
    li t5, T_MAGIC_VALUE
    sw t5, T_MAGIC(t6)
.endm

;----- t_end: sets done, then sleeps on the vblank forever. Changes t5, t6.
.macro t_end
    la t6, t_result
    li t5, 1
    sw t5, T_DONE(t6)
    li t6, HW_VBLANK
t__end\@:
    sleep.t t6, zero
    j t__end\@
.endm

;----- t_eq r1, r2, id: check r1 = r2. Changes t4-t6 (r1, r2 must not be t4-t6...
; t4 is fine as an operand: it is read before it is written).
.macro t_eq r1, r2, id
    sub t4, \r1, \r2
    t__count \id
.endm

;----- t_ne r1, r2, id: check r1 != r2. Changes t4-t6.
.macro t_ne r1, r2, id
    sub t4, \r1, \r2
    seqz t4, t4
    t__count \id
.endm

;----- t_eqi reg, imm, id: check reg = imm. Changes t4-t6 (reg must not be t6).
.macro t_eqi reg, imm, id
    li t6, \imm
    sub t4, \reg, t6
    t__count \id
.endm

;----- t_expect_fail resume: the next ebreak is expected; the trap handler
; resumes at `resume`. Saves T_FAILS for t_fail_is. Changes t4-t6.
.macro t_expect_fail resume
    la t6, t_result
    la t5, \resume
    sw t5, T_ARMED(t6)
    lw t5, T_FAILS(t6)
    la t4, t__fails_saved
    sw t5, 0(t4)
.endm

;----- t_fail_is msg, id: right after the resume label. Checks id: T_FAILS grew
; by one; id + 1: T_ARMED is 0 again; id + 2: the string at T_MSG equals the
; one at `msg`. Changes t4-t6.
.macro t_fail_is msg, id
    la t6, t_result
    lw t4, T_FAILS(t6)
    la t5, t__fails_saved
    lw t5, 0(t5)
    addi t5, t5, 1
    sub t4, t4, t5
    t__count \id
    la t6, t_result
    lw t4, T_ARMED(t6)
    t__count (\id) + 1
    la t6, t_result
    lw t4, T_MSG(t6)
    la t5, \msg
    jal t6, t__streq
    t__count (\id) + 2
.endm

;----- t_call_keep routine, id: calls `routine` with a0-a7 as set by the
; caller, then checks the calling convention (16 3.2):
;   id .. id + 11: s0-s11 kept, id + 12: sp kept,
;   id + 13: the 256 bytes from sp - 512 to sp - 257 untouched: it detects
;   stores into the 256 bytes just below the allowed 256-byte area (sp - 1 to
;   sp - 256); a store deeper than sp - 512 is not seen.
; s0-s11 are set to T__KEEP_BASE + i before the call, so the macro saves them
; (and ra, sp) in t__keep and restores them after the checks: for the caller
; it changes only t4-t6, plus what the routine may change (a0-a7, t0-t6).
; a0 and a1, the routine's results, are kept.
.macro t_call_keep routine, id
    la t6, t__keep
    sw s0, 0(t6)
    sw s1, 4(t6)
    sw s2, 8(t6)
    sw s3, 12(t6)
    sw s4, 16(t6)
    sw s5, 20(t6)
    sw s6, 24(t6)
    sw s7, 28(t6)
    sw s8, 32(t6)
    sw s9, 36(t6)
    sw s10, 40(t6)
    sw s11, 44(t6)
    sw ra, 48(t6)
    sw sp, 52(t6)
    addi t4, sp, -512
    addi t5, sp, -256
    li t6, T__PATTERN
t__fill\@:
    sw t6, 0(t4)
    addi t4, t4, 4
    bltu t4, t5, t__fill\@
    li s0, T__KEEP_BASE + 0
    li s1, T__KEEP_BASE + 1
    li s2, T__KEEP_BASE + 2
    li s3, T__KEEP_BASE + 3
    li s4, T__KEEP_BASE + 4
    li s5, T__KEEP_BASE + 5
    li s6, T__KEEP_BASE + 6
    li s7, T__KEEP_BASE + 7
    li s8, T__KEEP_BASE + 8
    li s9, T__KEEP_BASE + 9
    li s10, T__KEEP_BASE + 10
    li s11, T__KEEP_BASE + 11
    call \routine
    t_eqi s0, T__KEEP_BASE + 0, (\id) + 0
    t_eqi s1, T__KEEP_BASE + 1, (\id) + 1
    t_eqi s2, T__KEEP_BASE + 2, (\id) + 2
    t_eqi s3, T__KEEP_BASE + 3, (\id) + 3
    t_eqi s4, T__KEEP_BASE + 4, (\id) + 4
    t_eqi s5, T__KEEP_BASE + 5, (\id) + 5
    t_eqi s6, T__KEEP_BASE + 6, (\id) + 6
    t_eqi s7, T__KEEP_BASE + 7, (\id) + 7
    t_eqi s8, T__KEEP_BASE + 8, (\id) + 8
    t_eqi s9, T__KEEP_BASE + 9, (\id) + 9
    t_eqi s10, T__KEEP_BASE + 10, (\id) + 10
    t_eqi s11, T__KEEP_BASE + 11, (\id) + 11
    la t6, t__keep
    lw t5, 52(t6)
    sub t4, sp, t5
    mv sp, t5                       ; the pattern check is relative to the saved sp
    t__count (\id) + 12
    addi t4, sp, -512
t__scan\@:
    lw t6, 0(t4)
    li t5, T__PATTERN
    bne t6, t5, t__bad\@
    addi t4, t4, 4
    addi t6, sp, -256
    bltu t4, t6, t__scan\@
    li t4, 0
    j t__scanned\@
t__bad\@:
    li t4, 1
t__scanned\@:
    t__count (\id) + 13
    la t6, t__keep
    lw s0, 0(t6)
    lw s1, 4(t6)
    lw s2, 8(t6)
    lw s3, 12(t6)
    lw s4, 16(t6)
    lw s5, 20(t6)
    lw s6, 24(t6)
    lw s7, 28(t6)
    lw s8, 32(t6)
    lw s9, 36(t6)
    lw s10, 40(t6)
    lw s11, 44(t6)
    lw ra, 48(t6)
.endm

;----- t_spin_start: starts the spin thread t__spin once (new.t). It loops
; forever: t__spin_count += 1, yield.t. A second use does nothing.
; Changes t4-t6, a0.
.macro t_spin_start
    la t6, t__spin_started
    lw t5, 0(t6)
    bnez t5, t__spun\@
    li t5, 1
    sw t5, 0(t6)
    la t4, t__spin
    new.t a0, t4
t__spun\@:
.endm

;----- t_no_yield routine, id: calls `routine` with a0-a7 as set by the
; caller and checks it did not give the CPU away: t__spin_count is unchanged
; (one check, id). Needs t_spin_start first, else the check always passes.
; a0 and a1, the routine's results, are kept. Changes t4-t6, ra, and what
; the routine changes.
.macro t_no_yield routine, id
    la t6, t__spin_count
    lw t5, 0(t6)
    la t6, t__spin_before
    sw t5, 0(t6)
    call \routine
    la t6, t__spin_count
    lw t4, 0(t6)
    la t6, t__spin_before
    lw t5, 0(t6)
    sub t4, t4, t5
    t__count \id
.endm

.text

;----- t__spin: the spin thread of t_spin_start. Counts its turns in
; t__spin_count, never touches t_result.
.align 2
t__spin:
    la t0, t__spin_count
t__spin_loop:
    lw t1, 0(t0)
    addi t1, t1, 1
    sw t1, 0(t0)
    yield.t
    j t__spin_loop

;----- t__streq: compares the zero-terminated strings at t4 and t5.
; Called with `jal t6, t__streq`. Returns t4 = 0 when equal, 1 otherwise
; (also 1 when t4 is 0). Changes t4, t5; t0, t1 are kept in the 8 bytes
; below sp.
.align 2
t__streq:
    sw t0, -4(sp)
    sw t1, -8(sp)
    beqz t4, t__streq_ne
t__streq_loop:
    lbu t0, 0(t4)
    lbu t1, 0(t5)
    bne t0, t1, t__streq_ne
    beqz t0, t__streq_eq
    addi t4, t4, 1
    addi t5, t5, 1
    j t__streq_loop
t__streq_eq:
    li t4, 0
    j t__streq_ret
t__streq_ne:
    li t4, 1
t__streq_ret:
    lw t0, -4(sp)
    lw t1, -8(sp)
    jr t6

;----- t_trap: trap handler, mtvec = t_trap (set by the loader). Runs in M.
; An armed ebreak (mcause 3, T_ARMED != 0) is counted and resumed at T_ARMED.
; Any other trap is a failure: T_CAUSE (0xFFFF for mcause 0), T_EPC, T_FAILED++,
; T_DONE = 1, then the thread sleeps on the vblank forever in M.
.align 2
t_trap:
    ; test code only: a trap from M (mscratch = 0) is not handled
    csrrw sp, T__CSR_MSCRATCH, sp   ; sp = kernel stack, mscratch = user sp
    addi sp, sp, -16
    sw t0, 0(sp)
    sw t1, 4(sp)
    sw t2, 8(sp)
    csrr t0, T__CSR_MCAUSE
    li t1, T__CAUSE_BREAK
    bne t0, t1, t__trap_bad
    la t1, t_result
    lw t2, T_ARMED(t1)
    beqz t2, t__trap_bad
    csrw T__CSR_MEPC, t2
    sw zero, T_ARMED(t1)
    lw t2, T_FAILS(t1)
    addi t2, t2, 1
    sw t2, T_FAILS(t1)
    sw a0, T_MSG(t1)
    sw ra, T_RA(t1)
    lw t0, 0(sp)
    lw t1, 4(sp)
    lw t2, 8(sp)
    addi sp, sp, 16
    csrrw sp, T__CSR_MSCRATCH, sp   ; back to the user sp
    mret
t__trap_bad:
    la t1, t_result
    bnez t0, t__trap_cause
    li t0, 0xFFFF
t__trap_cause:
    sw t0, T_CAUSE(t1)
    csrr t0, T__CSR_MEPC
    sw t0, T_EPC(t1)
    lw t0, T_FAILED(t1)
    addi t0, t0, 1
    sw t0, T_FAILED(t1)
    li t0, 1
    sw t0, T_DONE(t1)
    li t0, HW_VBLANK
t__trap_sleep:
    sleep.t t0, zero
    j t__trap_sleep

.endif
