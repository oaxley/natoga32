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
; @brief    NATOGA32 boot ROM: trap handler and crash path (14 3.7, 3.8)

;----- Trap handler (14 3.7)
; mscratch rule: a thread in U has mscratch = KSTACK_TOP(mhartid), a thread
; in M has mscratch = 0. So after the swap, sp = 0 means the trap came from M.

.align 4
trap_handler:
    csrrw sp, CSR_MSCRATCH, sp
    beqz sp, trap_from_m

    ; from U: save x1-x31 on the kernel stack, the user sp in the x2 slot
    addi sp, sp, -TRAP_FRAME_SIZE
    sw x1, 4(sp)
    sw x3, 12(sp)
    sw x4, 16(sp)
    sw x5, 20(sp)
    sw x6, 24(sp)
    sw x7, 28(sp)
    sw x8, 32(sp)
    sw x9, 36(sp)
    sw x10, 40(sp)
    sw x11, 44(sp)
    sw x12, 48(sp)
    sw x13, 52(sp)
    sw x14, 56(sp)
    sw x15, 60(sp)
    sw x16, 64(sp)
    sw x17, 68(sp)
    sw x18, 72(sp)
    sw x19, 76(sp)
    sw x20, 80(sp)
    sw x21, 84(sp)
    sw x22, 88(sp)
    sw x23, 92(sp)
    sw x24, 96(sp)
    sw x25, 100(sp)
    sw x26, 104(sp)
    sw x27, 108(sp)
    sw x28, 112(sp)
    sw x29, 116(sp)
    sw x30, 120(sp)
    sw x31, 124(sp)
    csrr t0, CSR_MSCRATCH
    sw t0, TF_SP(sp)
    csrw CSR_MSCRATCH, zero             ; the thread now runs in M

    ; mcause 8 (ecall from U) goes to the syscall dispatch (14 3.9, step 7);
    ; until it exists, an ecall crashes like any other U trap

    ; U crash path: the trapped ra and sp come from the frame
    csrw CSR_MTVEC, zero                ; a second fault now halts the CPU (14 3.8)
    li t0, CRASH_SAVE
    lw t1, TF_RA(sp)
    sw t1, CRASH_RA(t0)
    lw t1, TF_SP(sp)
    sw t1, CRASH_SP(t0)
    li sp, CRASH_STACK_TOP
    call crash_save_trap
    j crash

    ; M crash path: any trap taken in M is fatal
trap_from_m:
    csrrw sp, CSR_MSCRATCH, zero        ; sp = the trapped sp, mscratch = 0 again
    csrw CSR_MTVEC, zero                ; a second fault now halts the CPU (14 3.8)
    li t0, CRASH_SAVE
    sw ra, CRASH_RA(t0)
    sw sp, CRASH_SP(t0)
    li sp, CRASH_STACK_TOP
    call crash_save_trap

    ; inside a syscall: show the game's ecall PC, ra and sp
    li t0, CRASH_SAVE
    lw t1, CRASH_THREAD(t0)
    slli t2, t1, 5                      ; tid * RS_THREAD_SIZE
    li t3, ROMRAM_STATE + RS_THREADS
    add t2, t2, t3
    lw t3, RT_IN_SYSCALL(t2)
    beqz t3, crash
    lw t3, RT_EPC(t2)
    sw t3, CRASH_PC(t0)
    slli t2, t1, 12                     ; the thread's frame, at KSTACK_TOP(tid) - TRAP_FRAME_SIZE
    li t3, ROMRAM_KSTACKS + KSTACK_SIZE - TRAP_FRAME_SIZE
    add t2, t2, t3
    lw t3, TF_RA(t2)
    sw t3, CRASH_RA(t0)
    lw t3, TF_SP(t2)
    sw t3, CRASH_SP(t0)
    j crash

;----- crash_save_trap: mcause, its name, mhartid, mepc and mtval into CRASH_SAVE

crash_save_trap:
    li t0, CRASH_SAVE
    csrr a0, CSR_MCAUSE
    sw a0, CRASH_CAUSE(t0)
    csrr t1, CSR_MHARTID
    sw t1, CRASH_THREAD(t0)
    csrr t1, CSR_MEPC
    sw t1, CRASH_PC(t0)
    csrr t1, CSR_MTVAL
    sw t1, CRASH_ADDR(t0)

    ; name of the cause, UNKNOWN past the table (an interrupt bit too)
    la t1, msg_unknown
    li t2, CAUSE_NAME_COUNT
    bgeu a0, t2, crash_save_name
    slli t2, a0, 2
    la t1, cause_names
    add t1, t1, t2
    lw t1, 0(t1)
crash_save_name:
    sw t1, CRASH_NAME(t0)
    ret

;----- crash: the crash screen from CRASH_SAVE, then a busy loop forever (14 3.8)
; Entered with mtvec = 0 and sp on the crash stack. Never calls sleep.t or
; yield.t, so the crashing thread keeps the CPU.

crash:
    ; audio: master volume 0, every player stopped, every game voice freed
    li t0, AUDIO_REGS
    sw zero, AUDIO_MASTER(t0)
    li t1, PLAY_CTL_STOP
    addi t2, t0, AUDIO_PLAYER_BASE
    addi t3, t0, AUDIO_PLAYER_BASE + AUDIO_PLAYERS * AUDIO_PLAYER_SIZE
crash_player_loop:
    sw t1, PLAY_CTL(t2)
    addi t2, t2, AUDIO_PLAYER_SIZE
    bne t2, t3, crash_player_loop
    lw t1, AUDIO_CLAIM(t0)              ; voices of the game
    sw t1, AUDIO_RELEASE(t0)

    ; MPU stopped
    li t0, MPU_REGS
    li t1, MPU_CTRL_STOP
    sw t1, MPU_CTRL(t0)

    ; video registers back to their reset values: every layer off, mode 0,
    ; no double buffering, framebuffer A shown (09 3.3)
    li t0, VIDEO_REGS
    sw zero, VIDEO_CTRL(t0)
    sw zero, VIDEO_MODE(t0)
    sw zero, VIDEO_BACKDROP(t0)
    li t1, GP_KEY_RESET
    sw t1, GP_KEY(t0)
    sw zero, VIEW_POS(t0)
    sw zero, VIEW_SIZE(t0)
    sw zero, TEXT_CTRL(t0)
    sw zero, TEXT_FIRST_ROW(t0)
    sw zero, RASTER_CTRL(t0)
    sw zero, AFFINE_CTRL(t0)
    addi t1, t0, BG_GROUP_BASE
    addi t2, t0, BG_GROUP_BASE + 4 * BG_GROUP_SIZE
crash_bg_loop:
    sw zero, BG_CTRL(t1)
    sw zero, BG_DX(t1)
    sw zero, BG_DY(t1)
    sw zero, BG_TILEMAP(t1)
    sw zero, BG_AFFINE(t1)
    sw zero, BG_CENTER(t1)
    addi t1, t1, BG_GROUP_SIZE
    bne t1, t2, crash_bg_loop

    call draw_crash_screen
crash_idle:
    j crash_idle

;----- Names of the causes (14 3.8), indexed by mcause

.equ CAUSE_NAME_COUNT, 28

.align 4
cause_names:
    .word msg_cause_0, msg_cause_1, msg_cause_2, msg_cause_3
    .word msg_cause_4, msg_cause_5, msg_cause_6, msg_cause_7
    .word msg_unknown, msg_unknown, msg_unknown, msg_unknown        ; 8-11
    .word msg_unknown, msg_unknown, msg_unknown, msg_unknown        ; 12-15
    .word msg_unknown, msg_unknown, msg_unknown, msg_unknown        ; 16-19
    .word msg_unknown, msg_unknown, msg_unknown, msg_unknown        ; 20-23
    .word msg_cause_24, msg_cause_25, msg_cause_26, msg_cause_27

msg_cause_0:
    .string "MISALIGNED JUMP"
msg_cause_1:
    .string "FETCH FAULT"
msg_cause_2:
    .string "ILLEGAL INSTRUCTION"
msg_cause_3:
    .string "BREAKPOINT"
msg_cause_4:
    .string "MISALIGNED LOAD"
msg_cause_5:
    .string "LOAD FAULT"
msg_cause_6:
    .string "MISALIGNED STORE"
msg_cause_7:
    .string "STORE FAULT"
msg_cause_24:
    .string "MAIN THREAD EXIT"
msg_cause_25:
    .string "THREAD SPAWN ERROR"
msg_cause_26:
    .string "STACK OVERFLOW"
msg_cause_27:
    .string "DEADLOCK"
msg_unknown:
    .string "UNKNOWN"

;----- Syscall table (14 3.9), pointed to by the ROM header +0x10
; one entry per group: count, then the address of the group's routine list.
; Empty until the dispatch is built (14 step 7).

.align 4
syscall_table:
    .word 0                             ; group count
