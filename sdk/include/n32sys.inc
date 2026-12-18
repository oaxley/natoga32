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

; Memory card syscalls (13 3.15): group 1
.equ SYS_NR_MC_INFO,        0x100       ; a0 = pointer to a 64-byte info struct
.equ SYS_NR_MC_SAVE,        0x101       ; a0 = name, a1 = type, a2 = buffer, a3 = length
.equ SYS_NR_MC_LOAD,        0x102       ; a0 = name, a1 = buffer, a2 = max length, a3 = src
.equ SYS_NR_MC_DELETE,      0x103       ; a0 = name
.equ SYS_NR_MC_LIST,        0x104       ; a0 = index, a1 = pointer to a 64-byte entry, a2 = src
.equ SYS_NR_MC_CREATE,      0x105       ; a0 = name, a1 = type                       -> handle 0-3
.equ SYS_NR_MC_WRITE,       0x106       ; a0 = handle, a1 = buffer, a2 = length      -> length
.equ SYS_NR_MC_OPEN,        0x107       ; a0 = name, a1 = src                        -> handle 0-3
.equ SYS_NR_MC_READ,        0x108       ; a0 = handle, a1 = offset, a2 = buffer, a3 = length -> bytes read
.equ SYS_NR_MC_CLOSE,       0x109       ; a0 = handle                                -> 0
.equ MC_HANDLES,            4           ; handles 0-3, shared by all threads of the game

; Cartridge loader errors (14 3.9): load_module, load_mpuc
.equ LD_ERR_NO_CART,        -1          ; no valid cartridge (CART_STATUS != 3)
.equ LD_ERR_ID,             -2          ; asset id >= CART_INDX_COUNT
.equ LD_ERR_TYPE,           -3          ; wrong asset type
.equ LD_ERR_FORMAT,         -4          ; bad section list
.equ LD_ERR_RANGE,          -5          ; a section is outside its window or MPU memory

; Memory card errors (13 3.15): the value a call returns, below 0
.equ MC_ERR_NO_CARD,        -1          ; no card
.equ MC_ERR_FORMAT,         -2          ; not formatted, bad header
.equ MC_ERR_NOT_FOUND,      -3          ; no such file
.equ MC_ERR_FULL,           -4          ; not enough free blocks
.equ MC_ERR_DIR_FULL,       -5          ; no free directory entry
.equ MC_ERR_CORRUPT,        -6          ; CRC mismatch (mc_load)
.equ MC_ERR_NO_HANDLE,      -7          ; no free handle
.equ MC_ERR_ARG,            -8          ; bad argument (name, type, handle, mode)
.equ MC_ERR_CHANGED,        -9          ; card changed
.equ MC_ERR_WP,             -10         ; card write-protected
.equ MC_ERR_NO_ID,          -11         ; the game has no game ID
.equ MC_ERR_REFUSED,        -12         ; src not allowed
.equ MC_ERR_SMALL,          -13         ; buffer too small (mc_load)
.equ MC_ERR_STALE,          -14         ; handle made stale by a replace or delete
.equ MC_ERR_IO,             -15         ; a card command failed

; mc_info struct (13 3.15)
.equ MC_INFO_FLAGS,         0x00        ; MC_INFO_* masks below
.equ MC_INFO_SERIAL,        0x04
.equ MC_INFO_BLOCKS,        0x08        ; blocks of the card
.equ MC_INFO_FREE,          0x0C        ; free bytes (free data blocks x 4096)
.equ MC_INFO_FILES,         0x10        ; valid files
.equ MC_INFO_FREE_ENTRIES,  0x14        ; free directory entries
.equ MC_INFO_LABEL,         0x18        ; 32 bytes, zero-padded
.equ MC_INFO_RESERVED,      0x38        ; 8 bytes, 0
.equ MC_INFO_SIZE,          64

.equ MC_INFO_PRESENT,       0x1         ; masks of MC_INFO_FLAGS
.equ MC_INFO_FORMATTED,     0x2
.equ MC_INFO_WP,            0x4

; mc_list entry (13 3.15, a directory entry copy)
.equ MC_ENT_STATE,          0x00
.equ MC_ENT_TYPE,           0x01
.equ MC_ENT_FIRST,          0x02
.equ MC_ENT_SIZE,           0x04
.equ MC_ENT_OWNER,          0x08        ; 8 bytes
.equ MC_ENT_SEQ,            0x10
.equ MC_ENT_CRC,            0x14
.equ MC_ENT_DATE,           0x18
.equ MC_ENT_NAME,           0x20        ; 32 bytes, zero-padded
.equ MC_ENT_SIZE_BYTES,     64

.equ MC_TYPE_SAVE,          1           ; file types
.equ MC_TYPE_REPLAY,        2
.equ MC_TYPE_SETTINGS,      3
.equ MC_TYPE_USER,          4

.equ MC_SRC_OWN,            0           ; src: the game's own files (1-16: entry src - 1 of its MCRD)
.equ MC_NAME_MAX,           32          ; bytes of a name, without the 0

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
