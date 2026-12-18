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
; @brief    NATOGA32 boot ROM: trap handler, crash path, syscall dispatch,
;           sys_info, game memory access and loader lock (14 3.7-3.9, 3.12)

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

    ; mcause 8 (ecall from U) is a syscall, any other cause is fatal
    csrr t1, CSR_MCAUSE
    li t2, CAUSE_ECALL_U
    beq t1, t2, syscall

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

    li t0, CRASH_SAVE
    lw t1, CRASH_THREAD(t0)

    ; inside a syscall: show the game's ecall PC, ra and sp
    ; (t0 = CRASH_SAVE, t1 = tid; also the end of rom_error)
crash_in_syscall:
    slli t2, t1, RS_THREAD_SHIFT        ; tid * RS_THREAD_SIZE
    li t3, ROMRAM_STATE + RS_THREADS
    add t2, t2, t3
    lw t3, RT_IN_SYSCALL(t2)
    beqz t3, crash
    lw t3, RT_EPC(t2)
    sw t3, CRASH_PC(t0)
    slli t2, t1, KSTACK_SHIFT           ; the thread's frame, at KSTACK_TOP(tid) - TRAP_FRAME_SIZE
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

    ; DMA: there is no cancel, so wait until channels 0-3 are idle; a copy of
    ; the game into framebuffer A would otherwise overwrite the crash screen
    li t0, DMA_REGS + DMA_CH_BASE
    li t2, DMA_REGS + DMA_CH_BASE + DMA_CHANNELS * DMA_CH_SIZE
crash_dma_loop:
    lw t1, DMA_STATUS(t0)
    andi t1, t1, DMA_STATUS_BUSY
    bnez t1, crash_dma_loop
    addi t0, t0, DMA_CH_SIZE
    bne t0, t2, crash_dma_loop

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

;----- Syscall dispatch (14 3.7, 3.9)
; Entered from the handler with sp = the frame at KSTACK_TOP(tid) - TRAP_FRAME_SIZE
; and a0-a7 as the game left them. The frame stays there during the whole call:
; the M crash path finds the game's ra and sp in it. Every register is restored
; from the frame on return, so the routines may use any of them.

.align 2
syscall:
    ; this thread's ROM state: ecall PC, call number, in-syscall
    csrr t0, CSR_MHARTID
    slli t0, t0, RS_THREAD_SHIFT
    li t1, ROMRAM_STATE + RS_THREADS
    add t0, t0, t1
    csrr t1, CSR_MEPC
    sw t1, RT_EPC(t0)
    sw a7, RT_CALL(t0)
    li t1, 1
    sw t1, RT_IN_SYSCALL(t0)

    ; a7: bits 12-31 = 0, bits 8-11 = group, bits 0-7 = index in the group
    srli t1, a7, 12
    bnez t1, syscall_bad
    srli t1, a7, 8
    li t2, SYS_GROUPS
    bgeu t1, t2, syscall_bad
    slli t1, t1, 3                      ; 8 bytes per group: count, routine list
    la t2, syscall_groups
    add t2, t2, t1
    lw t3, 0(t2)
    andi t1, a7, 0xFF
    bgeu t1, t3, syscall_bad
    lw t2, 4(t2)
    slli t1, t1, 2
    add t2, t2, t1
    lw t2, 0(t2)
    beqz t2, syscall_bad                ; empty slot
    jalr t2                             ; a0-a6 = the arguments, a0 = the result

    ; return to the game: in-syscall cleared, a0 = the result, mepc after the ecall
    csrr t0, CSR_MHARTID
    slli t1, t0, RS_THREAD_SHIFT
    li t2, ROMRAM_STATE + RS_THREADS
    add t1, t1, t2
    sw zero, RT_IN_SYSCALL(t1)
    sw a0, TF_A0(sp)
    csrr t1, CSR_MEPC
    addi t1, t1, 4
    csrw CSR_MEPC, t1
    li t1, MSTATUS_MPP + MSTATUS_MPRV   ; mret goes back to U, no MPRV left
    csrc CSR_MSTATUS, t1

    ; the thread runs in U again: mscratch = KSTACK_TOP(mhartid)
    slli t0, t0, KSTACK_SHIFT
    li t1, ROM_STACK_TOP
    add t0, t0, t1
    csrw CSR_MSCRATCH, t0

    lw x1, 4(sp)
    lw x3, 12(sp)
    lw x4, 16(sp)
    lw x5, 20(sp)
    lw x6, 24(sp)
    lw x7, 28(sp)
    lw x8, 32(sp)
    lw x9, 36(sp)
    lw x10, 40(sp)
    lw x11, 44(sp)
    lw x12, 48(sp)
    lw x13, 52(sp)
    lw x14, 56(sp)
    lw x15, 60(sp)
    lw x16, 64(sp)
    lw x17, 68(sp)
    lw x18, 72(sp)
    lw x19, 76(sp)
    lw x20, 80(sp)
    lw x21, 84(sp)
    lw x22, 88(sp)
    lw x23, 92(sp)
    lw x24, 96(sp)
    lw x25, 100(sp)
    lw x26, 104(sp)
    lw x27, 108(sp)
    lw x28, 112(sp)
    lw x29, 116(sp)
    lw x30, 120(sp)
    lw x31, 124(sp)
    lw sp, TF_SP(sp)                    ; the user sp, last
    mret

    ; unknown number: cause = a7, ADDR = a0 of the call
syscall_bad:
    mv a2, a0
    mv a0, a7
    la a1, msg_bad_syscall
    j rom_error

;----- dma_refused(a0 = DMA error code, a1 = game pointer): a DMA on a game
; buffer was refused, fatal (14 3.8, 3.9); never returns

dma_refused:
    mv a2, a1
    la a1, msg_dma_refused
    j rom_error

;----- rom_error(a0 = cause number, a1 = name, a2 = game pointer): crash raised
; by the ROM inside a syscall (14 3.8); never returns
; PC = the game's ecall PC, ADDR = the game pointer, RA / SP = the game's.

rom_error:
    csrw CSR_MTVEC, zero                ; a second fault now halts the CPU (14 3.8)
    li t0, CRASH_SAVE
    sw a0, CRASH_CAUSE(t0)
    sw a1, CRASH_NAME(t0)
    sw a2, CRASH_ADDR(t0)
    csrr t1, CSR_MHARTID
    sw t1, CRASH_THREAD(t0)
    li sp, CRASH_STACK_TOP
    j crash_in_syscall

;----- Game memory access with U rights (14 3.9)
; One access each, with mstatus.MPP = U and MPRV = 1, MPRV cleared right after.
; No range check: a refused access faults in M (cause 5 / 7, mtval = the
; address) and the M crash path shows the game's ecall PC. They use t0 only.

; rom_store_u32_u(a0 = game address, a1 = value)
rom_store_u32_u:
    li t0, MSTATUS_MPP
    csrc CSR_MSTATUS, t0
    li t0, MSTATUS_MPRV
    csrs CSR_MSTATUS, t0
    sw a1, 0(a0)
    csrc CSR_MSTATUS, t0
    ret

; rom_load_u32_u(a0 = game address): a0 = the word
rom_load_u32_u:
    li t0, MSTATUS_MPP
    csrc CSR_MSTATUS, t0
    li t0, MSTATUS_MPRV
    csrs CSR_MSTATUS, t0
    lw a0, 0(a0)
    csrc CSR_MSTATUS, t0
    ret

; rom_store_u8_u(a0 = game address, a1 = value)
rom_store_u8_u:
    li t0, MSTATUS_MPP
    csrc CSR_MSTATUS, t0
    li t0, MSTATUS_MPRV
    csrs CSR_MSTATUS, t0
    sb a1, 0(a0)
    csrc CSR_MSTATUS, t0
    ret

; rom_load_u8_u(a0 = game address): a0 = the byte
rom_load_u8_u:
    li t0, MSTATUS_MPP
    csrc CSR_MSTATUS, t0
    li t0, MSTATUS_MPRV
    csrs CSR_MSTATUS, t0
    lbu a0, 0(a0)
    csrc CSR_MSTATUS, t0
    ret

;----- Loader lock (14 3.9): load_module and load_mpuc share the staging buffer
; Threads are cooperative: nothing runs between the test and the set. A thread
; that finds the lock taken sleeps on the lock word's address, then tests again
; (a wake may be spurious). They use t0 and t1 only.

loader_lock:
    li t0, LOADER_LOCK_KEY
loader_lock_try:
    lw t1, 0(t0)
    beqz t1, loader_lock_take
    sleep.t t0, zero
    j loader_lock_try
loader_lock_take:
    li t1, 1
    sw t1, 0(t0)
    ret

loader_unlock:
    li t0, LOADER_LOCK_KEY
    sw zero, 0(t0)
    wake.t t0
    ret

;----- sys_info (0x000, 14 3.12): a0 = pointer to the 64-byte info struct
; every field is written with U rights; returns 0

sys_info:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s0, 8(sp)
    sw s1, 4(sp)
    mv s0, a0

    ; version major and minor, from the ROM header
    lhu t1, ROM_HDR_VERSION_MAJOR(zero)
    lhu t2, ROM_HDR_VERSION_MINOR(zero)
    slli t2, t2, 16
    or a1, t1, t2
    addi a0, s0, SYS_INFO_VER_MAJOR
    call rom_store_u32_u

    addi a0, s0, SYS_INFO_FEATURES
    li a1, SYS_FEAT_MODULES | SYS_FEAT_MPUC | SYS_FEAT_MC
    call rom_store_u32_u

    ; casual name: the 32 bytes of the ROM header, zero-padded there
    li s1, 0
sys_info_name:
    lw a1, ROM_HDR_NAME(s1)
    add a0, s0, s1
    addi a0, a0, SYS_INFO_NAME
    call rom_store_u32_u
    addi s1, s1, 4
    li t1, ROM_HDR_NAME_SIZE
    bne s1, t1, sys_info_name

    addi a0, s0, SYS_INFO_MAX_SYS
    li a1, SYS_NR_LOAD_MPUC
    call rom_store_u32_u
    addi a0, s0, SYS_INFO_MAX_MC
    li a1, SYS_NR_MC_CLOSE
    call rom_store_u32_u

    ; reserved: 0
    li s1, SYS_INFO_RESERVED
sys_info_reserved:
    add a0, s0, s1
    li a1, 0
    call rom_store_u32_u
    addi s1, s1, 4
    li t1, SYS_INFO_SIZE
    bne s1, t1, sys_info_reserved

    li a0, 0
    lw ra, 12(sp)
    lw s0, 8(sp)
    lw s1, 4(sp)
    addi sp, sp, 16
    ret

;----- Syscall table (14 3.9), pointed to by the ROM header +0x10
; the group count, then per group: its call count and its routine list.
; An index >= the count or an empty slot (0) is a BAD SYSCALL.

.align 4
syscall_table:
    .word SYS_GROUPS
syscall_groups:
    .word SYS_GROUP0_COUNT, syscall_group0
    .word SYS_GROUP1_COUNT, syscall_group1

; group 0: system and cartridge
syscall_group0:
    .word sys_info                      ; 0x000
    .word 0, 0, 0, 0, 0, 0, 0, 0        ; 0x001-0x008: free
    .word 0, 0, 0, 0, 0, 0, 0           ; 0x009-0x00F: free
    .word load_module                   ; 0x010
    .word load_mpuc                     ; 0x011

; group 1: memory card
syscall_group1:
    .word mc_info                       ; 0x100
    .word mc_save                       ; 0x101
    .word mc_load                       ; 0x102
    .word mc_delete                     ; 0x103
    .word mc_list                       ; 0x104
    .word mc_create                     ; 0x105
    .word mc_write                      ; 0x106
    .word mc_stub                       ; 0x107 mc_open
    .word mc_stub                       ; 0x108 mc_read
    .word mc_close                      ; 0x109 mc_close

msg_bad_syscall:
    .string "BAD SYSCALL"
msg_dma_refused:
    .string "DMA REFUSED"
