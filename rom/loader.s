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
; @brief    NATOGA32 boot ROM: game program checks and load, game entry,
;           MPU programs (14 3.4-3.6, 3.11)
;
; Included from boot.s. The game program is asset 0, an RSCV: a list of
; sections, each a 12-byte header then its data padded to a multiple of 4.
; The checks read it through the cartridge window, the load copies it with
; DMA channel 0, one transfer of at most 512 KiB per frame.
; An MPU program (MPUC) has the same section list after an 8-byte asset
; header. It goes through the 16 KiB staging buffer: channel 0 copies a block
; of the asset there, channel 2 copies it to the MPU memory.

;----- asset_word(a0 = offset in asset 0, a multiple of 4): a0 = the word
; Moves the cartridge window of the thread to the 4 KiB step of the offset.
; A word never crosses a step: the offset is a multiple of 4. Clobbers t5, t6

.align 2
asset_word:
    li t5, CART_REGS
    srli t6, a0, 12                     ; CART_WINDOW_STEP = 4 KiB
    sw t6, CART_WINDOW_POS(t5)
    slli a0, a0, 20                     ; offset in the 4 KiB step
    srli a0, a0, 20
    li t5, MMAP_CART_WINDOW
    add a0, a0, t5
    lw a0, 0(a0)
    ret

;----- check_rscv: checks of the game program, before any copy (14 3.4)
; returns a0 = STOP_NONE, STOP_NO_RSCV or STOP_BAD_RSCV. On success the load
; cursor is at the first section and asset 0 is in the window

check_rscv:
    addi sp, sp, -16
    sw ra, 12(sp)

    ; INDX entry 0 is the game program
    li t0, MMAP_CART_HEADER + CH_INDX
    lw t1, INDX_TYPE(t0)
    li t2, INDX_RSCV
    li a0, STOP_NO_RSCV
    bne t1, t2, check_rscv_done
    lw a2, INDX_LENGTH(t0)              ; a2 = asset length

    li t0, CART_REGS
    li t1, CART_ASSET_IN_USE            ; asset 0 in the window
    sw t1, CART_ASSET(t0)

    li a3, 0                            ; a3 = offset of the section header
    li a4, 0                            ; a4 = 1 once a .text is seen
check_rscv_section:
    beq a3, a2, check_rscv_end          ; the sections fill the asset exactly
    sub t0, a2, a3
    li t1, SEC_HEADER_SIZE
    bltu t0, t1, check_rscv_bad         ; no room for a header

    ; kind 1-4, flags and reserved 0
    addi a0, a3, SEC_KIND
    call asset_word
    srli t0, a0, 8
    bnez t0, check_rscv_bad
    addi a5, a0, -1                     ; a5 = kind - 1
    li t0, SEC_BSS
    bgeu a5, t0, check_rscv_bad
    li t0, SEC_TEXT - 1
    bne a5, t0, check_rscv_load
    li a4, 1

check_rscv_load:
    addi a0, a3, SEC_LOAD
    call asset_word
    mv a6, a0                           ; a6 = load address
    addi a0, a3, SEC_SIZE
    call asset_word
    mv a7, a0                           ; a7 = size

    ; [load, load + size) inside the window of the kind, no overflow
    add t0, a6, a7
    bltu t0, a6, check_rscv_bad
    la t1, section_windows
    slli t2, a5, 3
    add t1, t1, t2
    lw t2, 0(t1)
    lw t3, 4(t1)
    bltu a6, t2, check_rscv_bad
    bgtu t0, t3, check_rscv_bad

    ; next section: after the header, and the padded data (none for .bss)
    addi a3, a3, SEC_HEADER_SIZE
    li t0, SEC_BSS - 1
    beq a5, t0, check_rscv_section
    addi t0, a7, 3
    andi t0, t0, -4
    sub t1, a2, a3
    bgtu t0, t1, check_rscv_bad         ; data past the asset
    add a3, a3, t0
    j check_rscv_section

check_rscv_end:
    beqz a4, check_rscv_bad             ; at least one .text
    li t0, ROMRAM_STATE
    sw zero, RS_LOAD_CURSOR(t0)
    sw zero, RS_LOAD_REMAIN(t0)
    sw zero, RS_LOAD_DST(t0)
    li a0, STOP_NONE
    j check_rscv_done

check_rscv_bad:
    li t0, CART_REGS                    ; nothing to load: no asset in the window
    sw zero, CART_WINDOW_POS(t0)
    sw zero, CART_ASSET(t0)
    li a0, STOP_BAD_RSCV
check_rscv_done:
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

;----- load_next(a0 = 1 to start a transfer): one step of the load (14 3.2, 3.4)
; Finds the next bytes to copy: the rest of a section, or the next section
; with data. With a0 = 1, starts one DMA channel 0 transfer of at most
; 512 KiB and does not wait for it (load_wait does, after the splash step:
; the copy runs while the logo is drawn, so the step fits its frame). With
; a0 = 0, only tells whether the load is done.
; returns a0 = STOP_NONE or STOP_BAD_RSCV (DMA refused), a1 = 1 once the load is done

load_next:
    addi sp, sp, -16
    sw ra, 12(sp)
    mv t4, a0                           ; t4 = 1: start a transfer
    li a2, MMAP_CART_HEADER + CH_INDX
    lw a2, INDX_LENGTH(a2)              ; a2 = asset length
    li a3, ROMRAM_STATE
    lw a4, RS_LOAD_CURSOR(a3)           ; a4 = offset in the asset
    lw a5, RS_LOAD_REMAIN(a3)           ; a5 = bytes left in the section
    lw a6, RS_LOAD_DST(a3)              ; a6 = destination

load_next_find:
    bnez a5, load_next_copy
    bne a4, a2, load_next_header
    li t0, CART_REGS                    ; the load is done: no asset in the window
    sw zero, CART_WINDOW_POS(t0)
    sw zero, CART_ASSET(t0)
    li a0, STOP_NONE
    li a1, 1
    j load_next_done
load_next_header:
    mv a0, a4
    call asset_word
    andi a7, a0, 0xFF                   ; a7 = kind
    addi a0, a4, SEC_LOAD
    call asset_word
    mv a6, a0
    addi a0, a4, SEC_SIZE
    call asset_word
    mv a5, a0
    addi a4, a4, SEC_HEADER_SIZE
    li t0, SEC_BSS
    bne a7, t0, load_next_find
    li a5, 0                            ; .bss: nothing to copy
    j load_next_find

load_next_copy:
    beqz t4, load_next_save             ; only looking
    mv t1, a5
    li t0, LOAD_STEP_MAX
    bleu t1, t0, load_next_start
    mv t1, t0                           ; t1 = length of this transfer
load_next_start:
    li t0, DMA_CART_REGS
    sw zero, DMA_SRC(t0)                ; asset 0
    sw a4, DMA_SRC_OFFSET(t0)
    sw a6, DMA_DST(t0)
    sw t1, DMA_LEN(t0)
    li t2, DMA_CTL_START
    sw t2, DMA_CTL(t0)
    lw t2, DMA_STATUS(t0)
    srli t3, t2, DMA_STATUS_ERROR_SHIFT
    andi t3, t3, 0xFF
    beqz t3, load_next_moved
    li t0, CART_REGS                    ; refused by the DMA: no asset in the window
    sw zero, CART_WINDOW_POS(t0)
    sw zero, CART_ASSET(t0)
    li a0, STOP_BAD_RSCV
    li a1, 0
    j load_next_done

    ; the cursor moves past the transfer now: the DMA reads the asset by
    ; its id, not through the window, so the next walk does not disturb it
load_next_moved:
    add a4, a4, t1
    add a6, a6, t1
    sub a5, a5, t1
    bnez a5, load_next_save
    addi a4, a4, 3                      ; end of the section: skip the padding
    andi a4, a4, -4

load_next_save:
    sw a4, RS_LOAD_CURSOR(a3)
    sw a5, RS_LOAD_REMAIN(a3)
    sw a6, RS_LOAD_DST(a3)
    li a0, STOP_NONE
    li a1, 0
load_next_done:
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

;----- load_wait: sleep until DMA channel 0 is idle (14 3.4)
; 512 KiB take about 131k cycles: the transfer ends inside its frame

load_wait:
    li t0, DMA_CART_REGS
    lw t1, DMA_STATUS(t0)
    andi t1, t1, DMA_STATUS_BUSY
    beqz t1, load_wait_done
    li a0, HW_DMA0
    sleep.t a0, zero
    j load_wait
load_wait_done:
    ret

;----- game_entry: start the game in U mode (14 3.1 step 10, 3.6); never returns

game_entry:
    li t0, ROMRAM_STATE
    li t1, BOOT_RUNNING
    sw t1, RS_BOOT_STATE(t0)

    ; jingle stopped, its bytes in Audio RAM cleared
    call jingle_clear

    ; video back to its reset state, framebuffer A black
    li t0, VIDEO_REGS
    sw zero, VIDEO_CTRL(t0)
    sw zero, VIDEO_MODE(t0)
    sw zero, VIDEO_BACKDROP(t0)
    li a0, 0
    li a1, 0
    li a2, VIDEO_MODE0_H
    call fill_rows

    ; thread 0 now runs in U: its kernel stack, then mret to the IHDR entry
    ; mscratch last: once it is set, a trap would be taken as coming from U
    li t0, MSTATUS_MPP
    csrc CSR_MSTATUS, t0
    li t0, IHDR_ENTRY
    lw t0, 0(t0)
    csrw CSR_MEPC, t0
    li t0, ROM_STACK_TOP
    csrw CSR_MSCRATCH, t0

    ; every register 0, except sp at the top of the stack of thread 0
    li ra, 0
    li sp, GAME_SP
    li gp, 0
    li tp, 0
    li t0, 0
    li t1, 0
    li t2, 0
    li s0, 0
    li s1, 0
    li a0, 0
    li a1, 0
    li a2, 0
    li a3, 0
    li a4, 0
    li a5, 0
    li a6, 0
    li a7, 0
    li s2, 0
    li s3, 0
    li s4, 0
    li s5, 0
    li s6, 0
    li s7, 0
    li s8, 0
    li s9, 0
    li s10, 0
    li s11, 0
    li t3, 0
    li t4, 0
    li t5, 0
    li t6, 0
    mret

;----- dma_run: one DMA transfer, started in M, waited for (14 3.10 step 4)
; a0 = channel registers, a1 = SRC, a2 = SRC_OFFSET, a3 = DST, a4 = LEN,
; a5 = DMA_CTL, a6 = HW_DMAn of the channel.
; The channel may be busy with a transfer of the game: sleep until it is idle
; first. The error code is read right after the start store: a later read may
; show the start of another thread. Then sleep until the transfer is done.
; Every wake is checked again (a wake may be spurious).
; returns a0 = 0, or the DMA error code of a refused start. Keeps a1-a6, uses t0, t1

dma_run:
    lw t0, DMA_STATUS(a0)
    andi t0, t0, DMA_STATUS_BUSY
    beqz t0, dma_run_start
    sleep.t a6, zero
    j dma_run
dma_run_start:
    sw a1, DMA_SRC(a0)
    sw a2, DMA_SRC_OFFSET(a0)
    sw a3, DMA_DST(a0)
    sw a4, DMA_LEN(a0)
    sw a5, DMA_CTL(a0)
    lw t0, DMA_STATUS(a0)
    srli t1, t0, DMA_STATUS_ERROR_SHIFT
    andi t1, t1, 0xFF
    bnez t1, dma_run_done
dma_run_wait:
    andi t0, t0, DMA_STATUS_BUSY
    beqz t0, dma_run_done               ; t1 = 0
    sleep.t a6, zero
    lw t0, DMA_STATUS(a0)
    j dma_run_wait
dma_run_done:
    mv a0, t1
    ret

;----- asset_select(a0 = asset id): puts the asset in the window of the thread
; returns a2 = the asset length. Uses t0, t1

asset_select:
    li t0, CART_REGS
    li t1, CART_ASSET_IN_USE
    or t1, t1, a0
    sw t1, CART_ASSET(t0)
    slli t0, a0, INDX_ENTRY_SHIFT
    li t1, MMAP_CART_HEADER + CH_INDX
    add t0, t0, t1
    lw a2, INDX_LENGTH(t0)
    ret

;----- mpuc_check(a0 = id of an MPUC entry): checks of an MPU program, before
; any copy (14 3.5, 3.11). The asset is left in the window.
; returns a0 = 0, LD_ERR_FORMAT or LD_ERR_RANGE. Uses a2-a6 and t0-t6

mpuc_check:
    addi sp, sp, -16
    sw ra, 12(sp)
    call asset_select                    ; a2 = asset length

    ; the 8-byte asset header: all 0
    li t0, MPUC_HEADER_SIZE
    bltu a2, t0, mpuc_check_format
    li a0, 0
    call asset_word
    bnez a0, mpuc_check_format
    li a0, 4
    call asset_word
    bnez a0, mpuc_check_format

    li a3, MPUC_HEADER_SIZE             ; a3 = offset of the section header
mpuc_check_section:
    beq a3, a2, mpuc_check_ok           ; the sections fill the asset exactly
    sub t0, a2, a3
    li t1, SEC_HEADER_SIZE
    bltu t0, t1, mpuc_check_format      ; no room for a header

    ; kind 1-3, flags and reserved 0
    addi a0, a3, SEC_KIND
    call asset_word
    srli t0, a0, 8
    bnez t0, mpuc_check_format
    addi a5, a0, -1                     ; a5 = kind - 1
    li t0, MPUC_Y
    bgeu a5, t0, mpuc_check_format
    addi a0, a3, SEC_LOAD
    call asset_word
    mv a6, a0                           ; a6 = device offset
    addi a0, a3, SEC_SIZE
    call asset_word
    mv a4, a0                           ; a4 = size

    ; the padded data inside the asset
    addi a3, a3, SEC_HEADER_SIZE
    sub t1, a2, a3
    bgtu a4, t1, mpuc_check_format
    addi t0, a4, 3
    andi t0, t0, -4
    bgtu t0, t1, mpuc_check_format

    ; [offset, offset + size) inside the MPU memory of the kind, no overflow
    add t0, a6, a4
    bltu t0, a6, mpuc_check_range
    la t1, mpu_windows
    slli t2, a5, 3
    add t1, t1, t2
    lw t2, 0(t1)
    lw t3, 4(t1)
    bltu a6, t2, mpuc_check_range
    bgtu t0, t3, mpuc_check_range

    addi t0, a4, 3                      ; next section, after the padded data
    andi t0, t0, -4
    add a3, a3, t0
    j mpuc_check_section

mpuc_check_ok:
    li a0, 0
    j mpuc_check_done
mpuc_check_format:
    li a0, LD_ERR_FORMAT
    j mpuc_check_done
mpuc_check_range:
    li a0, LD_ERR_RANGE
mpuc_check_done:
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

;----- mpuc_copy(a0 = id of a checked MPUC entry): copies it to the MPU memory
; through the staging buffer, in blocks of at most 16 KiB (14 3.11 step 3).
; The asset is left in the window.
; returns a0 = 0, or the DMA error code of a refused start

mpuc_copy:
    addi sp, sp, -32
    sw ra, 28(sp)
    sw s0, 24(sp)
    sw s1, 20(sp)
    sw s2, 16(sp)
    sw s3, 12(sp)
    sw s4, 8(sp)
    sw s5, 4(sp)
    mv s0, a0                           ; s0 = asset id
    call asset_select
    mv s1, a2                           ; s1 = asset length
    li s5, MPUC_HEADER_SIZE             ; s5 = offset of the next section header

mpuc_copy_section:
    li a0, 0
    beq s5, s1, mpuc_copy_done
    addi a0, s5, SEC_LOAD
    call asset_word
    mv s4, a0                           ; s4 = device offset of the next byte
    addi a0, s5, SEC_SIZE
    call asset_word
    mv s3, a0                           ; s3 = bytes left in the section
    addi s2, s5, SEC_HEADER_SIZE        ; s2 = offset of the next byte in the asset
    addi t0, s3, 3
    andi t0, t0, -4
    add s5, s2, t0

mpuc_copy_block:
    beqz s3, mpuc_copy_section          ; an empty section: nothing to copy
    mv a4, s3
    li t0, ROMRAM_STAGING_SIZE
    bleu a4, t0, mpuc_copy_start
    mv a4, t0                           ; a4 = length of this block
mpuc_copy_start:
    ; channel 0: asset -> staging buffer
    li a0, DMA_CART_REGS
    mv a1, s0
    mv a2, s2
    li a3, ROMRAM_STAGING
    li a5, DMA_CTL_START
    li a6, HW_DMA0
    call dma_run
    bnez a0, mpuc_copy_done

    ; channel 2: staging buffer -> MPU memory
    li a0, DMA_MPU_REGS
    li a1, ROMRAM_STAGING
    mv a2, s4
    li a3, 0
    li a5, DMA_CTL_START + DMA_CTL_DIR
    li a6, HW_DMA2
    call dma_run
    bnez a0, mpuc_copy_done

    add s2, s2, a4
    add s4, s4, a4
    sub s3, s3, a4
    j mpuc_copy_block

mpuc_copy_done:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    lw s4, 8(sp)
    lw s5, 4(sp)
    addi sp, sp, 32
    ret

;----- boot_mpuc: the boot MPU programs (14 3.5)
; Stops the MPU, then loads every INDX entry of type MPUC with the boot flag,
; in INDX order: a later one overwrites an earlier one. Every one is checked
; before the first copy. The MPU is left stopped, no asset in the window.
; returns a0 = STOP_NONE, or STOP_BAD_RSCV (a bad MPUC, or a DMA refused)

boot_mpuc:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s6, 8(sp)
    sw s7, 4(sp)
    li t0, MPU_REGS
    li t1, MPU_CTRL_STOP
    sw t1, MPU_CTRL(t0)

    li s7, 0                            ; s7 = pass: 0 checks, 1 copies
boot_mpuc_pass:
    li s6, 0                            ; s6 = asset id
boot_mpuc_entry:
    li t0, CART_REGS
    lw t0, CART_INDX_COUNT(t0)
    bgeu s6, t0, boot_mpuc_pass_end
    slli t0, s6, INDX_ENTRY_SHIFT
    li t1, MMAP_CART_HEADER + CH_INDX
    add t0, t0, t1
    lw t1, INDX_TYPE(t0)
    li t2, INDX_MPUC
    bne t1, t2, boot_mpuc_next
    lhu t1, INDX_FLAGS(t0)
    andi t1, t1, INDX_BOOT
    beqz t1, boot_mpuc_next
    mv a0, s6
    bnez s7, boot_mpuc_copy
    call mpuc_check
    bnez a0, boot_mpuc_bad
    j boot_mpuc_next
boot_mpuc_copy:
    call mpuc_copy
    bnez a0, boot_mpuc_bad              ; refused by the DMA: bad game program
boot_mpuc_next:
    addi s6, s6, 1
    j boot_mpuc_entry
boot_mpuc_pass_end:
    bnez s7, boot_mpuc_ok
    li s7, 1
    j boot_mpuc_pass

boot_mpuc_ok:
    li a0, STOP_NONE
    j boot_mpuc_done
boot_mpuc_bad:
    li a0, STOP_BAD_RSCV
boot_mpuc_done:
    li t0, CART_REGS                    ; no asset in the window
    sw zero, CART_WINDOW_POS(t0)
    sw zero, CART_ASSET(t0)
    lw ra, 12(sp)
    lw s6, 8(sp)
    lw s7, 4(sp)
    addi sp, sp, 16
    ret

;----- load_mpuc (0x011, 14 3.11): a0 = asset id
; Copies an MPUC asset to the MPU memory. Never stops or starts the MPU.
; The cartridge window of the thread is saved in its ROM state and restored.
; returns 0, or LD_ERR_*: nothing is copied then. A DMA refused is fatal.

load_mpuc:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s0, 8(sp)
    sw s1, 4(sp)
    mv s0, a0                           ; s0 = asset id
    call loader_lock

    ; s1 = this thread's ROM state: its window is saved there
    csrr t0, CSR_MHARTID
    slli t0, t0, RS_THREAD_SHIFT
    li t1, ROMRAM_STATE + RS_THREADS
    add s1, t0, t1
    li t0, CART_REGS
    lw t1, CART_ASSET(t0)
    sw t1, RT_CART_ASSET(s1)
    lw t1, CART_WINDOW_POS(t0)
    sw t1, RT_CART_WINDOW(s1)

    ; a valid cartridge, an existing id, an MPUC entry
    li a0, LD_ERR_NO_CART
    lw t1, CART_STATUS(t0)
    li t2, CART_STATUS_OK
    bne t1, t2, load_mpuc_end
    li a0, LD_ERR_ID
    lw t1, CART_INDX_COUNT(t0)
    bgeu s0, t1, load_mpuc_end
    li a0, LD_ERR_TYPE
    slli t1, s0, INDX_ENTRY_SHIFT
    li t2, MMAP_CART_HEADER + CH_INDX
    add t1, t1, t2
    lw t1, INDX_TYPE(t1)
    li t2, INDX_MPUC
    bne t1, t2, load_mpuc_end

    mv a0, s0
    call mpuc_check
    bnez a0, load_mpuc_end
    mv a0, s0
    call mpuc_copy
    beqz a0, load_mpuc_end
    mv a1, s0                           ; a0 = DMA error code, ADDR = the asset id
    j dma_refused

    ; the window back: the asset first, its selection moves the window to 0
load_mpuc_end:
    li t0, CART_REGS
    lw t1, RT_CART_ASSET(s1)
    sw t1, CART_ASSET(t0)
    lw t1, RT_CART_WINDOW(s1)
    sw t1, CART_WINDOW_POS(t0)
    mv s0, a0
    call loader_unlock
    mv a0, s0
    lw ra, 12(sp)
    lw s0, 8(sp)
    lw s1, 4(sp)
    addi sp, sp, 16
    ret

;----- module_check(a0 = id): checks of a code module, before any copy (14 3.10)
; The asset is left in the window (asset_select puts it there). Every section is
; checked before the first copy of the call.
; returns a0 = 0, LD_ERR_FORMAT or LD_ERR_RANGE. Uses a2-a7 and t0-t6

module_check:
    addi sp, sp, -16
    sw ra, 12(sp)
    call asset_select                    ; a2 = asset length

    ; the 8-byte asset header: all 0
    li t0, MPUC_HEADER_SIZE
    bltu a2, t0, module_check_format
    li a0, 0
    call asset_word
    bnez a0, module_check_format
    li a0, 4
    call asset_word
    bnez a0, module_check_format

    li a3, MPUC_HEADER_SIZE             ; a3 = offset of the section header
module_check_section:
    beq a3, a2, module_check_ok         ; the sections fill the asset exactly
    sub t0, a2, a3
    li t1, SEC_HEADER_SIZE
    bltu t0, t1, module_check_format    ; no room for a header

    ; kind 1-4, flags and reserved 0
    addi a0, a3, SEC_KIND
    call asset_word
    srli t0, a0, 8
    bnez t0, module_check_format
    addi a5, a0, -1                     ; a5 = kind - 1
    li t0, SEC_BSS
    bgeu a5, t0, module_check_format
    addi a0, a3, SEC_LOAD
    call asset_word
    mv a6, a0                           ; a6 = load address
    addi a0, a3, SEC_SIZE
    call asset_word
    mv a7, a0                           ; a7 = size

    ; [load, load + size) inside the window of the kind, no overflow
    add t0, a6, a7
    bltu t0, a6, module_check_range
    la t1, section_windows
    slli t2, a5, 3
    add t1, t1, t2
    lw t2, 0(t1)
    lw t3, 4(t1)
    bltu a6, t2, module_check_range
    bgtu t0, t3, module_check_range

    ; next section: after the header, and the padded data (none for .bss)
    addi a3, a3, SEC_HEADER_SIZE
    li t0, SEC_BSS - 1
    bne a5, t0, module_check_data
    andi t0, a6, 3                      ; .bss is zeroed by words: load 4-aligned
    bnez t0, module_check_format
    j module_check_section
module_check_data:
    addi t0, a7, 3
    andi t0, t0, -4
    sub t1, a2, a3
    bgtu t0, t1, module_check_format    ; data past the asset
    add a3, a3, t0
    j module_check_section

module_check_ok:
    li a0, 0
    j module_check_done
module_check_format:
    li a0, LD_ERR_FORMAT
    j module_check_done
module_check_range:
    li a0, LD_ERR_RANGE
module_check_done:
    lw ra, 12(sp)
    addi sp, sp, 16
    ret

;----- module_copy(a0 = id): copies a checked code module (14 3.10 step 3)
; Kinds 1-3: one DMA channel 0 per section; SRC = id, SRC_OFFSET = data offset
; in the asset (8 + header offset), DST = load, LEN = size.
; Kind 4 (.bss): sw zero per 4 bytes, for (size + 3)/4 words, MPRV off
; (MPRV is 0 on the syscall path: trap.s clears it after every MPRV access).
; A size-0 section is skipped (DMA LEN 0 is refused).
; The asset is left in the window.
; returns a0 = 0, or the DMA error code of a refused start

module_copy:
    addi sp, sp, -32
    sw ra, 28(sp)
    sw s0, 24(sp)
    sw s1, 20(sp)
    sw s2, 16(sp)
    sw s3, 12(sp)
    sw s4, 8(sp)
    sw s5, 4(sp)
    mv s0, a0                           ; s0 = asset id
    call asset_select                    ; a2 = asset length
    mv s1, a2                           ; s1 = asset length
    li s5, MPUC_HEADER_SIZE             ; s5 = offset of the next section header

module_copy_section:
    li a0, 0
    beq s5, s1, module_copy_done
    addi a0, s5, SEC_LOAD
    call asset_word
    mv s4, a0                           ; s4 = load address
    addi a0, s5, SEC_SIZE
    call asset_word
    mv s3, a0                           ; s3 = size (preserved: the zero loop uses t3)
    addi s2, s5, SEC_HEADER_SIZE        ; s2 = offset of the next byte in the asset

    addi a0, s5, SEC_KIND
    call asset_word
    andi t0, a0, 0xFF                   ; t0 = kind
    li t1, SEC_BSS
    bne t0, t1, module_copy_dma         ; kind != .bss: DMA

    ; kind == .bss: zero it, one sw per 4 bytes for (size + 3)/4 words, MPRV off
    beqz s3, module_copy_zero_done      ; size 0: skip
    li t0, MSTATUS_MPRV
    csrc CSR_MSTATUS, t0                ; MPRV = 0: defensive, the syscall path already has it
    addi t2, s3, 3
    andi t2, t2, -4
    add t2, t2, s4                      ; t2 = end, load + size rounded up to a word
    mv a0, s4                           ; load is 4-aligned (module_check)
module_copy_zero:
    sw zero, 0(a0)
    addi a0, a0, 4
    bltu a0, t2, module_copy_zero
module_copy_zero_done:
    mv s5, s2                           ; .bss: header only, no data in the asset
    j module_copy_section

module_copy_dma:
    ; size 0: skip (DMA LEN 0 is refused)
    beqz s3, module_copy_next
    ; a1 = SRC = id, a2 = SRC_OFFSET = s2, a3 = DST = s4, a4 = LEN = s3
    li a0, DMA_CART_REGS
    mv a1, s0
    mv a2, s2
    mv a3, s4
    mv a4, s3
    li a5, DMA_CTL_START
    li a6, HW_DMA0
    call dma_run
    bnez a0, module_copy_done

module_copy_next:
    addi t0, s3, 3                      ; padded size of this section's data
    andi t0, t0, -4
    add s5, s2, t0                      ; advance past the header + padded data
    j module_copy_section

module_copy_done:
    lw ra, 28(sp)
    lw s0, 24(sp)
    lw s1, 20(sp)
    lw s2, 16(sp)
    lw s3, 12(sp)
    lw s4, 8(sp)
    lw s5, 4(sp)
    addi sp, sp, 32
    ret

;----- load_module (0x010, 14 3.10): a0 = asset id
; Copies a code module (asset of type CODE) into the section windows.
; The cartridge window of the thread is saved in its ROM state and restored.
; returns 0, or LD_ERR_*: nothing is copied then. A DMA refused is fatal.

load_module:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s0, 8(sp)
    sw s1, 4(sp)
    mv s0, a0                           ; s0 = asset id
    call loader_lock

    ; s1 = this thread's ROM state: its window is saved there
    csrr t0, CSR_MHARTID
    slli t0, t0, RS_THREAD_SHIFT
    li t1, ROMRAM_STATE + RS_THREADS
    add s1, t0, t1
    li t0, CART_REGS
    lw t1, CART_ASSET(t0)
    sw t1, RT_CART_ASSET(s1)
    lw t1, CART_WINDOW_POS(t0)
    sw t1, RT_CART_WINDOW(s1)

    ; a valid cartridge, an existing id, a CODE entry
    li a0, LD_ERR_NO_CART
    lw t1, CART_STATUS(t0)
    li t2, CART_STATUS_OK
    bne t1, t2, load_module_end
    li a0, LD_ERR_ID
    lw t1, CART_INDX_COUNT(t0)
    bgeu s0, t1, load_module_end
    li a0, LD_ERR_TYPE
    slli t1, s0, INDX_ENTRY_SHIFT
    li t2, MMAP_CART_HEADER + CH_INDX
    add t1, t1, t2
    lw t1, INDX_TYPE(t1)
    li t2, INDX_CODE
    bne t1, t2, load_module_end

    mv a0, s0
    call module_check
    bnez a0, load_module_end
    mv a0, s0
    call module_copy
    beqz a0, load_module_end
    mv a1, s0                           ; a0 = DMA error code, ADDR = the asset id
    j dma_refused

    ; the window back: the asset first, its selection moves the window to 0
load_module_end:
    li t0, CART_REGS
    lw t1, RT_CART_ASSET(s1)
    sw t1, CART_ASSET(t0)
    lw t1, RT_CART_WINDOW(s1)
    sw t1, CART_WINDOW_POS(t0)
    mv s0, a0
    call loader_unlock
    mv a0, s0
    lw ra, 12(sp)
    lw s0, 8(sp)
    lw s1, 4(sp)
    addi sp, sp, 16
    ret

.align 4
mpu_windows:                            ; [start, end) of kinds 1-3, device offsets
    .word MPU_DEV_P, MPU_DEV_P + MPU_DEV_P_SIZE
    .word MPU_DEV_X, MPU_DEV_X + MPU_DEV_X_SIZE
    .word MPU_DEV_Y, MPU_DEV_Y + MPU_DEV_Y_SIZE

.align 4
section_windows:                        ; [start, end) of kinds 1-4
    .word SEC_TEXT_START, SEC_TEXT_END
    .word SEC_DATA_START, SEC_DATA_END
    .word SEC_RODATA_START, SEC_RODATA_END
    .word SEC_BSS_START, SEC_BSS_END
