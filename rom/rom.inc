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
; @brief    NATOGA32 boot ROM: ROM-only names (14 3.13, 3.15)
;
; Addresses come from n32hw.inc, the software interface from n32sys.inc.

.ifndef ROM_INC
.define ROM_INC

;----- ROM header (14 3.14)

.equ ROM_VERSION_MAJOR, 1
.equ ROM_VERSION_MINOR, 0

.equ ROM_HDR_VERSION_MAJOR, 0x04        ; half
.equ ROM_HDR_VERSION_MINOR, 0x06        ; half
.equ ROM_HDR_JINGLE,    0x1C            ; word: the N32T jingle
.equ ROM_HDR_NAME,      0x20            ; 32 bytes, zero-padded, no 0 needed when full
.equ ROM_HDR_NAME_SIZE, 32
.equ ROM_HDR_RESERVED,  0x40            ; 192 bytes of 0

;----- CSRs

.equ CSR_MSTATUS,       0x300
.equ CSR_MTVEC,         0x305
.equ CSR_MSCRATCH,      0x340
.equ CSR_MEPC,          0x341
.equ CSR_MCAUSE,        0x342
.equ CSR_MTVAL,         0x343
.equ CSR_MHARTID,       0xF14

.equ MSTATUS_MPP,       0x1800          ; bits 11-12: mode before the trap, 0 = U
.equ MSTATUS_MPRV,      0x20000         ; bit 17: loads and stores in M use the rights of MPP

;----- I/O registers

.equ VIDEO_REGS,        IO_BASE + IO_SLOT_VIDEO * IO_SLOT_SIZE
.equ AUDIO_REGS,        IO_BASE + IO_SLOT_AUDIO * IO_SLOT_SIZE
.equ MPU_REGS,          IO_BASE + IO_SLOT_MPU * IO_SLOT_SIZE
.equ CART_REGS,         IO_BASE + IO_SLOT_CARTRIDGE * IO_SLOT_SIZE
.equ INPUT_REGS,        IO_BASE + IO_SLOT_INPUTS * IO_SLOT_SIZE
.equ DMA_REGS,          IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE
.equ DMA_CART_REGS,     DMA_REGS + DMA_CH_BASE + DMA_CH_CART * DMA_CH_SIZE     ; channel 0
.equ DMA_MPU_REGS,      DMA_REGS + DMA_CH_BASE + DMA_CH_MPU * DMA_CH_SIZE      ; channel 2
.equ DMA_MEM_REGS,      DMA_REGS + DMA_CH_BASE + DMA_CH_MEM * DMA_CH_SIZE      ; channel 3
.equ DMA_CARD_REGS,     DMA_REGS + DMA_CH_BASE + DMA_CH_CARD * DMA_CH_SIZE     ; channel 1
.equ MC_REGS,           IO_BASE + IO_SLOT_MEMCARD * IO_SLOT_SIZE + 0x1000      ; page 1 (M only)

;----- Jingle (14 3.2)

.equ TRACK_LENGTH,      0x1C            ; N32T: total length of the track (10 3.9)

;----- Cartridge header seen through CH (14 3.4)

.equ IHDR_MIN_ROM_MAJOR, MMAP_CART_HEADER + CH_IHDR + 0x02     ; byte
.equ IHDR_MIN_ROM_MINOR, MMAP_CART_HEADER + CH_IHDR + 0x03     ; byte
.equ IHDR_ENTRY,        MMAP_CART_HEADER + CH_IHDR + 0x0C       ; word: game entry address
.equ CART_STATUS_OK,    CART_STATUS_PRESENT + CART_STATUS_VALID

; INDX entry, 16 bytes; entry 0 is the game program (asset 0)
.equ INDX_TYPE,         0               ; 4 ASCII bytes
.equ INDX_FLAGS,        6               ; half: bit 0 = boot flag
.equ INDX_LENGTH,       12              ; data length
.equ INDX_ENTRY_SHIFT,  4               ; id << INDX_ENTRY_SHIFT = offset of its entry (16 bytes)
.equ INDX_BOOT,         0x1             ; boot flag (11 3.12)
.equ INDX_RSCV,         0x56435352      ; "RSCV" read as a little-endian word
.equ INDX_MPUC,         0x4355504D      ; "MPUC" read as a little-endian word
.equ INDX_CODE,         0x45444F43      ; "CODE" read as a little-endian word
.equ INDX_MCRD,         0x4452434D      ; "MCRD" read as a little-endian word (13 3.14)
.equ IHDR_GAME_ID,      MMAP_CART_HEADER + CH_IHDR + 0x38       ; 2 words: game ID, 0 = none (13 3.14)

;----- Game program: RSCV sections (14 3.4)

; section header, then its data padded with zeros to a multiple of 4 (none for .bss)
.equ SEC_HEADER_SIZE,   12
.equ SEC_KIND,          0               ; byte, then flags (byte) and reserved (half): 0
.equ SEC_LOAD,          4               ; load address
.equ SEC_SIZE,          8               ; size in bytes

.equ SEC_TEXT,          1
.equ SEC_DATA,          2
.equ SEC_RODATA,        3
.equ SEC_BSS,           4

; window of each kind: [start, end)
.equ SEC_TEXT_START,    MMAP_CODE                       ; 0x01A0_0000
.equ SEC_TEXT_END,      MMAP_CODE + MMAP_CODE_SIZE      ; 0x0200_0000
.equ SEC_DATA_START,    MMAP_DATA                       ; 0x0140_0000
.equ SEC_DATA_END,      MMAP_DATA + MMAP_DATA_SIZE      ; 0x01A0_0000
.equ SEC_RODATA_START,  MMAP_RODATA                     ; 0x0120_0000
.equ SEC_RODATA_END,    MMAP_RODATA + MMAP_RODATA_SIZE  ; 0x0140_0000
.equ SEC_BSS_START,     MMAP_BSS                        ; 0x0100_0000
.equ SEC_BSS_END,       MMAP_BSS + MMAP_BSS_SIZE        ; 0x0120_0000

.equ LOAD_STEP_MAX,     0x80000         ; at most 512 KiB copied per frame (14 3.2)

;----- MPU programs: MPUC assets (14 3.5, 3.11)

; 8-byte asset header (all 0), then sections in the RSCV format, kinds 1-3
.equ MPUC_HEADER_SIZE,  8
.equ MPUC_P,            1               ; program memory
.equ MPUC_X,            2               ; X data memory
.equ MPUC_Y,            3               ; Y data memory

;----- Game entry (14 3.6)

.equ GAME_SP,           MMAP_STACK_BASE + MMAP_STACK_SLOT_SIZE  ; top of the stack of thread 0

;----- Stop screens (14 3.3)

.equ STOP_NONE,         0               ; a game: no stop screen
.equ STOP_INSERT,       1               ; no cartridge
.equ STOP_DEVICE,       2               ; refused by the device, with its error code
.equ STOP_OLD_ROM,      3               ; boot ROM too old
.equ STOP_BAD_RSCV,     4               ; bad RSCV (14 step 6)
.equ STOP_NO_RSCV,      5               ; no RSCV (14 step 6)

;----- Skip inputs (14 3.2)

.equ SKIP_PAD_MASK,     PAD_START + PAD_A               ; buttons 14 and 4
.equ SKIP_KEY_MASK,     0x1100          ; KEY_HELD1: usage 40 (Enter) = bit 8, usage 44 (Space) = bit 12

;----- Trap frame on the kernel stack (14 3.7): x1-x31 at 4 * n, x2 = the user sp

.equ TRAP_FRAME_SIZE,   128
.equ TF_RA,             4
.equ TF_SP,             8
.equ TF_A0,             40              ; x10: the syscall result is written here

.equ CAUSE_ECALL_U,     8

; kernel stack of thread n: [ROMRAM_KSTACKS + n * KSTACK_SIZE, KSTACK_TOP(n))
.equ KSTACK_SHIFT,      12              ; tid << KSTACK_SHIFT = tid * KSTACK_SIZE

;----- ROM state block at ROMRAM_STATE (14 3.13)

.equ RS_BOOT_STATE,     0x00            ; 0 booting, 1 running, 2 stopped
.equ RS_SKIP,           0x04            ; skip flag
.equ RS_FRAMES,         0x08            ; splash frame count
.equ RS_LOADER_LOCK,    0x0C            ; loader lock (14 3.9): 0 free, 1 taken
.equ RS_LOAD_CURSOR,    0x10            ; load cursor: offset in the RSCV of the next section or byte
.equ RS_LOAD_REMAIN,    0x14            ; load remaining: bytes left in the current section
.equ RS_LOAD_DST,       0x18            ; load destination of the next byte

.equ BOOT_BOOTING,      0
.equ BOOT_RUNNING,      1
.equ BOOT_STOPPED,      2

; per-thread syscall state: ROMRAM_STATE + RS_THREADS + tid * RS_THREAD_SIZE
.equ RS_THREADS,        0x100
.equ RS_THREAD_SIZE,    32
.equ RS_THREAD_SHIFT,   5               ; tid << RS_THREAD_SHIFT = tid * RS_THREAD_SIZE
.equ RT_IN_SYSCALL,     0               ; in-syscall flag
.equ RT_CALL,           4               ; call number
.equ RT_EPC,            8               ; game ecall PC
.equ RT_CART_ASSET,     12              ; saved CART_ASSET
.equ RT_CART_WINDOW,    16              ; saved CART_WINDOW_POS

; loader lock: sleep.t / wake.t key is the address of the lock word
.equ LOADER_LOCK_KEY,   ROMRAM_STATE + RS_LOADER_LOCK

;----- Crash and screen scratch at ROMRAM_SCRATCH (14 3.13)

.equ FADE_TABLE,        ROMRAM_SCRATCH + 0x000      ; 16 halfwords: colour of each level
.equ PAIR_TABLE,        ROMRAM_SCRATCH + 0x040      ; 256 words: colours of a logo byte
.equ VERSION_TEXT,      ROMRAM_SCRATCH + 0x460      ; "ROM x.y " + name + NUL (up to 49 bytes)
.equ CRASH_SAVE,        ROMRAM_SCRATCH + 0x4A0      ; saved crash registers (below)
.equ LINE_BUFFER,       ROMRAM_SCRATCH + 0x4C0      ; one text line of a screen + NUL (64 bytes)

; crash registers, from CRASH_SAVE (14 3.8)
.equ CRASH_CAUSE,       0               ; mcause, or the number of a ROM error
.equ CRASH_THREAD,      4               ; mhartid
.equ CRASH_NAME,        8               ; address of the name of the cause
.equ CRASH_PC,          12              ; mepc, or the game ecall PC
.equ CRASH_ADDR,        16              ; mtval, or the game pointer of a ROM error
.equ CRASH_RA,          20              ; ra of the trapped thread
.equ CRASH_SP,          24              ; sp of the trapped thread

;----- Syscall table (14 3.9)

.equ SYS_GROUPS,        2               ; group 0 system / cartridge, group 1 memory card
.equ SYS_GROUP0_COUNT,  SYS_NR_LOAD_MPUC + 1    ; 0x000-0x011
.equ SYS_GROUP1_COUNT,  SYS_NR_MC_CLOSE - SYS_NR_MC_INFO + 1  ; 0x100-0x109

;----- Card RAM (13 3.11), at MMAP_CARD_RAM: M only, 192 KiB

.equ CARD_RAM,          MMAP_CARD_RAM
.equ CR_FAT,            CARD_RAM + 0x00000      ; 64 KiB: FAT cache (32768 entries of 2 bytes)
.equ CR_DIR,            CARD_RAM + 0x10000      ; 64 KiB: directory cache (16 blocks)
.equ CR_ZERO,           CARD_RAM + 0x20000      ; 4 KiB, always 0
.equ CR_WORK,           CARD_RAM + 0x21000      ; 4 KiB: work block
.equ CR_CARD,           CARD_RAM + 0x22000      ; 256 bytes: card state (CS_*)
.equ CR_GAME,           CARD_RAM + 0x22100      ; 256 bytes: game state (GS_*)
.equ CR_HANDLES,        CARD_RAM + 0x22200      ; 256 bytes: handle table, cleared at boot
.equ CR_MUTEX,          CARD_RAM + 0x22300      ; word: 0 free, 1 taken; its address is the sleep.t / wake.t key
.equ CR_NAME,           CARD_RAM + 0x22400      ; 64 bytes: name of the current call, zero-padded to 32
.equ CR_HEADER,         CARD_RAM + 0x23000      ; 4 KiB: header block cache (128 header bytes, rest 0)
.equ CR_SEEN1,          CARD_RAM + 0x24000      ; 4 KiB: check, blocks used once (1 bit per block)
.equ CR_SEEN2,          CARD_RAM + 0x25000      ; 4 KiB: check, blocks used more than once
.equ CR_STAGE,          CARD_RAM + 0x28000      ; 16 KiB: staging blocks of the write handles (4 x 4 KiB)
.equ MC_MUTEX_KEY,      CR_MUTEX

; card state, from CR_CARD
.equ CS_MOUNTED,        0x00                    ; 1 once the card is mounted
.equ CS_WP,             0x04                    ; 1 = write-protected at mount
.equ CS_BLOCKS,         0x08                    ; blocks of the card
.equ CS_FAT_BLOCKS,     0x0C
.equ CS_DIR_START,      0x10
.equ CS_DATA_START,     0x14
.equ CS_FREE,           0x18                    ; free data blocks, counted from the FAT cache
.equ CS_DIRTY_SET,      0x1C                    ; bit i = FAT block 1 + i changed, bit 16 + i = directory block i changed
.equ CS_WAS_DIRTY,      0x20
.equ CS_DEV_ERR,        0x24                    ; last device or DMA error code, for the debugger

; handles, from CR_HANDLES + h * MC_HANDLE_SIZE (13 3.15, B2 plan)
.equ MC_HANDLE_SIZE,    64
.equ MC_HANDLE_SHIFT,   6
.equ HS_MODE,           0x00                    ; HM_*
.equ HS_STALE,          0x04                    ; 0, MC_ERR_CHANGED or MC_ERR_STALE
.equ HS_SLOT,           0x08                    ; write: the reserved slot; read: the file's slot
.equ HS_SIZE,           0x0C                    ; write: bytes written; read: file size
.equ HS_FIRST,          0x10                    ; first block
.equ HS_LAST,           0x14                    ; write: last block taken, 0 = none
.equ HS_CRC,            0x18                    ; write: MC_CRC after the last full block written
.equ HS_TYPE,           0x1C
.equ HS_NAME,           0x20                    ; 32 bytes, write only
.equ HM_FREE,           0
.equ HM_WRITE,          1
.equ HM_READ,           2

; game state, from CR_GAME
.equ GS_ID,             0x00                    ; 8 bytes: game ID, 0 = none
.equ GS_MCRD_COUNT,     0x08                    ; game IDs of the MCRD chunk, 0-16
.equ GS_INIT,           0x0C                    ; 1 once mc_boot_init ran
.equ GS_MCRD,           0x10                    ; 16 IDs of 8 bytes
.equ MCRD_MAX,          16
.equ MCRD_MAX_BYTES,    MCRD_MAX * 8

; card header block (13 3.8)
.equ MH_MAGIC,          0x00
.equ MH_VERSION,        0x04
.equ MH_TYPE,           0x05
.equ MH_FLAGS,          0x06
.equ MH_SERIAL,         0x08
.equ MH_BLOCKS,         0x0C
.equ MH_FREE,           0x0E
.equ MH_FAT_START,      0x10
.equ MH_FAT_COUNT,      0x12
.equ MH_DIR_START,      0x14
.equ MH_DIR_COUNT,      0x16
.equ MH_DATA_START,     0x18
.equ MH_RESERVED1,      0x1A
.equ MH_NEXT_SEQ,       0x1C
.equ MH_DATE,           0x20
.equ MH_LABEL,          0x24
.equ MH_RESERVED2,      0x44
.equ MH_CRC,            0x7C

.equ MC_MAGIC,          0x4D32334E              ; "N32M"
.equ MC_VERSION,        0x10
.equ MH_DIRTY,          0x1                     ; bit of MH_FLAGS

; FAT values, entry states, directory size
.equ FAT_FREE,          0
.equ FAT_END,           0xFFFF
.equ FAT_RESERVED,      0xFFFE
.equ ENT_FREE,          0
.equ ENT_WRITING,       1
.equ ENT_VALID,         2
.equ MC_DIR_BLOCKS,     16
.equ MC_DIR_ENTRIES,    1024

;----- Stacks

.equ ROM_STACK_TOP,     ROMRAM_KSTACKS + KSTACK_SIZE    ; KSTACK_TOP(0) (14 3.1)
.equ CRASH_STACK_TOP,   ROMRAM_CRASH_STACK + ROMRAM_CRASH_STACK_SIZE    ; (14 3.7)

;----- Colours

.equ COLOR_BACKGROUND,  0x0843
.equ COLOR_MESSAGE,     0xCE5A
.equ COLOR_ERROR,       0xF800
.equ COLOR_WHITE,       0xFFFF

;----- Screen geometry

.equ VIDEO_RAM,         VRAM_FB_A       ; framebuffer A, 640x384 RGB565
.equ VIDEO_ROW_BYTES,   1280

.equ LOGO_ROW_BYTES,    280             ; 560 pixels at 4 bpp
.equ LOGO_HEIGHT,       205
.equ LOGO_DEST,         VIDEO_RAM + 60 * 1280 + 40 * 2

.equ VERSION_X,         8               ; version line, 8x8 text (14 3.14)
.equ VERSION_Y,         368

.equ STOP_TEXT_X,       48              ; stop screens: line 1, then PRESS RESET (14 3.3)
.equ STOP_LINE1_Y,      310
.equ STOP_LINE2_Y,      330

.equ CRASH_TEXT_X,      16              ; crash screen: line n at y = 16 + 20 * n (14 3.8)
.equ CRASH_TEXT_Y,      16
.equ CRASH_LINE_STEP,   20

;----- Splash timing

.equ FADE_STEPS,        15
.equ FADE_FRAMES,       6               ; frames per fade step: top half, bottom half, rest
.equ FADE_END,          FADE_STEPS * FADE_FRAMES        ; last fade frame (90, 1.5 s)
.equ SPLASH_FRAMES,     180             ; splash length without a skip (3 s)
.equ LOGO_TOP_ROWS,     103             ; logo rows drawn in the first frame of a fade step
.equ LOGO_BOTTOM_ROWS,  LOGO_HEIGHT - LOGO_TOP_ROWS     ; the rest, in the second frame
.equ BLINK_FRAMES,      30
.equ WAITKEY_VBLANK,    HW_VBLANK

.endif
