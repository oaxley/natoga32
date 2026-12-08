/* -*- coding: utf-8 -*-
 * vim: filetype=cpp
 *
 * This source file is subject to the MIT License
 * that is bundled with this package in the file LICENSE.txt.
 * It is also available through the Internet at this address:
 * https://opensource.org/license/mit
 *
 * @author	Sebastien LEGRAND
 * @license	MIT License
 *
 * @brief	Zone table and access check of the CPU (02 3.5, 05 3.2)
 *
 * The rows follow the 64 MiB map of 05 3.2.
 */

#pragma once

//----- includes
#include <array>

#include "vc/types.h"
#include "core/constants.h"
#include "core/cpu/cpu_thread.h"


namespace vc::zones
{

// kind of access, also used as a right bit
enum class Access : u8
{
    Load  = 1,
    Store = 2,
    Fetch = 4
};

constexpr u8 NONE = 0;
constexpr u8 R    = static_cast<u8>(Access::Load);
constexpr u8 W    = static_cast<u8>(Access::Store);
constexpr u8 X    = static_cast<u8>(Access::Fetch);
constexpr u8 ALL  = R | W | X;

// who answers an allowed access (I/O rule 6: device zones hold no memory)
enum class Device : u8
{
    Ram,            // console memory
    CartHeader,     // CH, read through the cartridge (07 3.3)
    CartWindow,     // CW, read through the cartridge with the asset of the thread (07 3.5)
    Io              // I/O region, routed to the device of the slot (05 3.6)
};

struct Zone
{
    u32 start;          // first byte
    u32 end;            // last byte + 1
    u8 u_rights;
    u8 m_rights;
    bool own_stack;     // stack area: guards unmapped, U reaches only the stack of the running thread (05 3.5)
    Device device = Device::Ram;
};

// zones in address order; an address outside every row is unmapped (fault in both modes)
// a store to the ROM faults in both modes (02 decision 14)
constexpr std::array<Zone, 14> TABLE = {{
    { MMAP_ROM_BOOT_LOADER, MMAP_ROM_BOOT_LOADER + MMAP_ROM_SIZE,            NONE,  R | X,     false },  // ROM
    { MMAP_ROM_RAM,         MMAP_ROM_RAM + MMAP_ROM_RAM_SIZE,                NONE,  R | W,     false },  // ROM RAM
    { MMAP_CART_HEADER,     MMAP_CART_HEADER + MMAP_CART_HEADER_SIZE,        R,     R,         false, Device::CartHeader },  // CH
    { MMAP_CART_WINDOW,     MMAP_CART_WINDOW + MMAP_CART_WINDOW_SIZE,        R,     R,         false, Device::CartWindow },  // CW
    { MMAP_CARD_RAM,        MMAP_CARD_RAM + MMAP_CARD_RAM_SIZE,              NONE,  R | W,     false },  // Card RAM
    { MMAP_AUDIO_RAM,       MMAP_AUDIO_RAM + MMAP_ARAM_SIZE,                 R | W, R | W,     false },  // Audio RAM
    { MMAP_VIDEO_RAM,       MMAP_VIDEO_RAM + MMAP_VRAM_SIZE,                 R | W, R | W,     false },  // Video RAM
    { MMAP_HEAP,            MMAP_HEAP + MMAP_HEAP_SIZE,                      R | W, ALL,       false },  // heap
    { MMAP_BSS,             MMAP_BSS + MMAP_BSS_SIZE,                        R | W, ALL,       false },  // .bss
    { MMAP_RODATA,          MMAP_RODATA + MMAP_RODATA_SIZE,                  R,     ALL,       false },  // .rodata
    { MMAP_DATA,            MMAP_DATA + MMAP_DATA_SIZE,                      R | W, ALL,       false },  // .data
    { MMAP_CODE,            MMAP_CODE + MMAP_CODE_SIZE,                      R | X, ALL,       false },  // .text
    { MMAP_STACK_BASE,      MMAP_STACK_BASE + MMAP_STACK_SIZE,               R | W, ALL,       true  },  // thread stacks and their guards
    { IO_BASE,              IO_BASE + IO_SIZE,                               R | W, R | W,     false, Device::Io },  // I/O region: the device checks the page, offset and size
}};

// zone of an address, nullptr when unmapped
constexpr const Zone* find(u32 addr)
{
    for (const Zone& zone : TABLE) {
        if (addr >= zone.start && addr < zone.end) {
            return &zone;
        }
    }
    return nullptr;
}

// true when the access is allowed. The caller checks the alignment first, so the access
// lies in the zone of its first byte (every zone edge is a multiple of 4 KiB, 05 3.2)
constexpr bool allowed(u32 addr, Access kind, Mode mode, int tid)
{
    const Zone* zone = find(addr);
    if (zone == nullptr) {
        return false;
    }

    u8 rights = (mode == Mode::M) ? zone->m_rights : zone->u_rights;
    if ((rights & static_cast<u8>(kind)) == 0) {
        return false;
    }

    if (zone->own_stack) {
        // each slot is a guard (unmapped in both modes) followed by a stack
        u32 offset = addr - zone->start;
        if (offset % MMAP_STACK_SLOT_SIZE < MMAP_STACK_GUARD_SIZE) {
            return false;
        }
        // own stack only in U
        if (mode == Mode::U) {
            return offset / MMAP_STACK_SLOT_SIZE == static_cast<u32>(tid);
        }
    }
    return true;
}

// zone edges must be multiples of 4 KiB and in increasing order
constexpr bool tableIsValid()
{
    u32 previous_end = 0;
    for (const Zone& zone : TABLE) {
        if (zone.start % 0x1000 != 0 || zone.end % 0x1000 != 0 || zone.start < previous_end || zone.end <= zone.start) {
            return false;
        }
        previous_end = zone.end;
    }
    return true;
}
static_assert(tableIsValid(), "zone table: edges must be 4 KiB aligned and in order");

} // namespace vc::zones
