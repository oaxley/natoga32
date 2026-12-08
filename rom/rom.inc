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
.equ ROM_HDR_NAME,      0x20            ; 32 bytes, zero-padded, no 0 needed when full
.equ ROM_HDR_NAME_SIZE, 32
.equ ROM_HDR_RESERVED,  0x40            ; 192 bytes of 0

;----- CSRs

.equ CSR_MTVEC,         0x305
.equ CSR_MCAUSE,        0x342

;----- ROM state block at ROMRAM_STATE (14 3.13)

.equ RS_BOOT_STATE,     0x00            ; 0 booting, 1 running, 2 stopped
.equ RS_SKIP,           0x04            ; skip flag
.equ RS_FRAMES,         0x08            ; splash frame count
.equ RS_LOCK,           0x0C            ; loader lock (14 3.9)
.equ RS_LOAD_CURSOR,    0x10            ; load cursor: current section
.equ RS_LOAD_REMAIN,    0x14            ; load remaining

.equ BOOT_BOOTING,      0
.equ BOOT_RUNNING,      1
.equ BOOT_STOPPED,      2

; per-thread syscall state: ROMRAM_STATE + RS_THREADS + tid * RS_THREAD_SIZE
.equ RS_THREADS,        0x100
.equ RS_THREAD_SIZE,    32
.equ RT_IN_SYSCALL,     0               ; in-syscall flag
.equ RT_CALL,           4               ; call number
.equ RT_EPC,            8               ; game ecall PC
.equ RT_CART_ASSET,     12              ; saved CART_ASSET
.equ RT_CART_WINDOW,    16              ; saved CART_WINDOW_POS

; loader lock: sleep.t / wake.t key is the address of the lock word
.equ LOADER_LOCK_KEY,   ROMRAM_STATE + RS_LOCK

;----- Crash and screen scratch at ROMRAM_SCRATCH (14 3.13)

.equ FADE_TABLE,        ROMRAM_SCRATCH + 0x000      ; 16 halfwords: colour of each level
.equ PAIR_TABLE,        ROMRAM_SCRATCH + 0x040      ; 256 words: colours of a logo byte
.equ HEX_BUFFER,        ROMRAM_SCRATCH + 0x440      ; 8 hex digits + NUL
.equ VERSION_TEXT,      ROMRAM_SCRATCH + 0x460      ; "ROM x.y " + name + NUL (41 bytes)

;----- Stack

.equ ROM_STACK_TOP,     ROMRAM_KSTACKS + KSTACK_SIZE    ; KSTACK_TOP(0) (14 3.1)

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

;----- Splash timing

.equ FADE_STEPS,        15
.equ FADE_FRAMES,       3               ; frames shown per fade step
.equ BLINK_FRAMES,      30
.equ WAITKEY_VBLANK,    HW_VBLANK

.endif
