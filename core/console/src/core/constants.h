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
 * @brief	Virtual Console - Constants
 */
#pragma once

// standard library includes
#include <cstring>

// program-specific includes
#include "vc/types.h"

namespace vc
{

// memory map segments
constexpr u32 MMAP_ROM_BOOT_LOADER   = 0x0000'0000;
constexpr u32 MMAP_ROM_RAM           = 0x0020'0000;     // M only: kernel stacks, ROM variables (05 3.3)
constexpr u32 MMAP_CART_HEADER       = 0x0022'0000;     // CH: header, IHDR, INDX, a device view (07 3.3)
constexpr u32 MMAP_CART_WINDOW       = 0x0023'0000;     // CW: 256 KiB inside the asset of the thread (07 3.5)
constexpr u32 MMAP_CARD_RAM          = 0x0027'0000;     // M only: memory card buffers (13 3.11)
constexpr u32 MMAP_AUDIO_RAM         = 0x0030'0000;
constexpr u32 MMAP_VIDEO_RAM         = 0x0040'0000;
constexpr u32 MMAP_HEAP              = 0x0080'0000;
constexpr u32 MMAP_BSS               = 0x0100'0000;
constexpr u32 MMAP_RODATA            = 0x0120'0000;
constexpr u32 MMAP_DATA              = 0x0140'0000;
constexpr u32 MMAP_CODE              = 0x01A0'0000;
constexpr u32 MMAP_STACK_BASE        = 0x0200'0000;     // thread stacks, each with a guard below it (05 3.5)

// segments size
constexpr size_t MMAP_ROM_SIZE          = 2 * 1024 * 1024;
constexpr size_t MMAP_ROM_RAM_SIZE      = 128 * 1024;

// kernel stacks: one 4 KiB stack per thread slot at the start of the ROM RAM (05 3.3)
constexpr u32 KSTACK_SIZE            = 0x1000;
constexpr u32 KSTACK_TOP(int slot) { return MMAP_ROM_RAM + (static_cast<u32>(slot) + 1) * KSTACK_SIZE; }
constexpr size_t MMAP_CART_HEADER_SIZE  = 64 * 1024;
constexpr size_t MMAP_CART_WINDOW_SIZE  = 256 * 1024;
constexpr size_t MMAP_CARD_RAM_SIZE     = 192 * 1024;
constexpr size_t MMAP_ARAM_SIZE         = 1024 * 1024;
constexpr size_t MMAP_VRAM_SIZE         = 4 * 1024 * 1024;
constexpr size_t MMAP_HEAP_SIZE         = 8 * 1024 * 1024;
constexpr size_t MMAP_BSS_SIZE          = 2 * 1024 * 1024;
constexpr size_t MMAP_RODATA_SIZE       = 2 * 1024 * 1024;
constexpr size_t MMAP_DATA_SIZE         = 6 * 1024 * 1024;
constexpr size_t MMAP_CODE_SIZE         = 6 * 1024 * 1024;

// thread stacks (05 3.5): slot n = 64 KiB unmapped guard, then the 64 KiB stack of thread n
constexpr size_t MMAP_STACK_GUARD_SIZE  = 64 * 1024;
constexpr size_t MMAP_THREAD_STACK_SIZE = 64 * 1024;
constexpr size_t MMAP_STACK_SLOT_SIZE   = MMAP_STACK_GUARD_SIZE + MMAP_THREAD_STACK_SIZE;
constexpr size_t MMAP_STACK_SIZE        = 8 * MMAP_STACK_SLOT_SIZE;     // the whole area, guards included

// lowest address of the stack of thread n (the canary word) and its top (sp at start)
constexpr u32 STACK_BOTTOM(int slot) { return MMAP_STACK_BASE + static_cast<u32>(slot) * MMAP_STACK_SLOT_SIZE + MMAP_STACK_GUARD_SIZE; }
constexpr u32 STACK_TOP(int slot) { return MMAP_STACK_BASE + (static_cast<u32>(slot) + 1) * MMAP_STACK_SLOT_SIZE; }

// I/O region (05 3.6): 16 slots of 8 KiB, page 0 (U) and page 1 (M only) of 4 KiB each.
// It holds no memory: every access goes to the device of the slot (I/O rule 6)
constexpr u32 IO_BASE                = 0x0800'0000;
constexpr u32 IO_SLOT_SIZE           = 0x2000;
constexpr u32 IO_PAGE_SIZE           = 0x1000;
constexpr u32 IO_SLOTS               = 16;
constexpr u32 IO_SIZE                = IO_SLOTS * IO_SLOT_SIZE;
constexpr u32 IO_SLOT_CARTRIDGE      = 5;
constexpr u32 IO_CARTRIDGE           = IO_BASE + IO_SLOT_CARTRIDGE * IO_SLOT_SIZE;     // page 0

// total ram size
constexpr size_t MMAP_RAM_SIZE          = 64 * 1024 * 1024;

// console default address on reset
constexpr u32 RESET_DEFAULT_ADDR     = MMAP_ROM_BOOT_LOADER + 0x100;

// framebuffer A: 640x384, RGB565 little-endian, row-major (1280 bytes per row)
constexpr u32 MMAP_FRAMEBUFFER_A     = MMAP_VIDEO_RAM;
constexpr u32 VIDEO_WIDTH            = 640;
constexpr u32 VIDEO_HEIGHT           = 384;

// console clock: 18 MHz CPU, 60 frames per second (01 3.5: divides exactly by the frame rates, timer, audio and video)
constexpr u32 CPU_FREQUENCY_HZ       = 18'000'000;
constexpr u32 FRAMES_PER_SECOND      = 60;
constexpr u32 CYCLES_PER_FRAME       = CPU_FREQUENCY_HZ / FRAMES_PER_SECOND;
static_assert(CPU_FREQUENCY_HZ % FRAMES_PER_SECOND == 0, "the frame must have a whole number of cycles");

// timebase read by the time / timeh CSRs: 3 MHz, one tick every 6 cycles (06 3.1)
constexpr u32 TIMER_FREQUENCY_HZ     = 3'000'000;
constexpr u32 CYCLES_PER_TIME_TICK   = CPU_FREQUENCY_HZ / TIMER_FREQUENCY_HZ;
static_assert(CPU_FREQUENCY_HZ % TIMER_FREQUENCY_HZ == 0, "a time tick must have a whole number of cycles");
static_assert(CYCLES_PER_FRAME % CYCLES_PER_TIME_TICK == 0, "a frame must have a whole number of time ticks");

// threads count + number of registers
constexpr int THREADS_COUNT = 8;
constexpr int THREADS_REGISTERS = 32;

static_assert(MMAP_STACK_SIZE == THREADS_COUNT * MMAP_STACK_SLOT_SIZE, "one stack slot per thread");
static_assert(MMAP_STACK_BASE + MMAP_STACK_SIZE <= MMAP_RAM_SIZE, "the stacks must fit in the RAM");
static_assert(KSTACK_TOP(THREADS_COUNT - 1) <= MMAP_ROM_RAM + MMAP_ROM_RAM_SIZE, "kernel stacks must fit in the ROM RAM");

// stack canary value
constexpr u32 STACK_CANARY_VALUE = 0xBAADF00D;

// RISC-V Opcodes
constexpr u32 OP_LOAD   = 0b000'0011;       // 0x03
constexpr u32 OP_MISC_MEM = 0b000'1111;     // 0x0F
constexpr u32 OP_STORE  = 0b010'0011;       // 0x23
constexpr u32 OP_BRANCH = 0b110'0011;       // 0x63

constexpr u32 OP_AUIPC  = 0b001'0111;       // 0x17
constexpr u32 OP_LUI    = 0b011'0111;       // 0x37
constexpr u32 OP_JALR   = 0b110'0111;       // 0x67
constexpr u32 OP_JAL    = 0b110'1111;       // 0x6F

constexpr u32 OP_OP_IMM = 0b001'0011;       // 0x13
constexpr u32 OP_OP     = 0b011'0011;       // 0x33

constexpr u32 OP_SYSTEM = 0b111'0011;       // 0x73
constexpr u32 OP_CUSTOM = 0b000'1011;       // 0x0B


} // namespace vc
