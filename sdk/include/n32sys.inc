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
; @brief    NATOGA32 boot ROM software interface: syscall numbers, error codes
;           and struct offsets (14 3.9-3.12, 16 3.4)
;
; Shared by the ROM and the SDK. No macros, no code, no .bss.

.ifndef N32SYS_INC
.define N32SYS_INC

; Syscall numbers (14 3.9): a7 bits 8-11 = group, bits 0-7 = index
.equ SYS_NR_INFO,           0x000       ; a0 = pointer to a 64-byte info struct
.equ SYS_NR_LOAD_MODULE,    0x010       ; a0 = asset id
.equ SYS_NR_LOAD_MPUC,      0x011       ; a0 = asset id

; Cartridge loader errors (14 3.9): load_module, load_mpuc
.equ LD_ERR_NO_CART,        -1          ; no valid cartridge (CART_STATUS != 3)
.equ LD_ERR_ID,             -2          ; asset id >= CART_INDX_COUNT
.equ LD_ERR_TYPE,           -3          ; wrong asset type
.equ LD_ERR_FORMAT,         -4          ; bad section list
.equ LD_ERR_RANGE,          -5          ; a section is outside its window or MPU memory

; sys_info struct (14 3.12)
.equ SYS_INFO_VER_MAJOR,    0x00        ; u16, ROM version major
.equ SYS_INFO_VER_MINOR,    0x02        ; u16, ROM version minor
.equ SYS_INFO_FEATURES,     0x04        ; SYS_FEAT_* masks
.equ SYS_INFO_NAME,         0x08        ; 32 bytes, casual name, zero-padded
.equ SYS_INFO_MAX_SYS,      0x28        ; highest system / cartridge syscall number
.equ SYS_INFO_MAX_MC,       0x2C        ; highest memory card syscall number
.equ SYS_INFO_RESERVED,     0x30        ; 16 bytes, 0
.equ SYS_INFO_SIZE,         64

; sys_info features: masks of bit 0, 1 and 2 of SYS_INFO_FEATURES (not bit numbers)
.equ SYS_FEAT_MODULES,      0x1         ; bit 0: code modules (load_module)
.equ SYS_FEAT_MPUC,         0x2         ; bit 1: load_mpuc
.equ SYS_FEAT_MC,           0x4         ; bit 2: memory card syscalls

.endif
