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
#include "vc/hw.h"

namespace vc
{

// the memory map, I/O, events and clock values are generated from sdk/n32hw.json (05 3.9)

// kernel stack top of a thread slot, in the ROM RAM (05 3.3)
constexpr u32 KSTACK_TOP(int slot) { return ROMRAM_KSTACKS + (static_cast<u32>(slot) + 1) * KSTACK_SIZE; }

// lowest address of the stack of thread n (the canary word) and its top (sp at start) (05 3.5)
constexpr u32 STACK_BOTTOM(int slot) { return MMAP_STACK_BASE + static_cast<u32>(slot) * MMAP_STACK_SLOT_SIZE + MMAP_STACK_GUARD_SIZE; }
constexpr u32 STACK_TOP(int slot) { return MMAP_STACK_BASE + (static_cast<u32>(slot) + 1) * MMAP_STACK_SLOT_SIZE; }

// page 0 of the video slot
constexpr u32 IO_VIDEO               = IO_BASE + IO_SLOT_VIDEO * IO_SLOT_SIZE;

// page 0 of the DMA slot
constexpr u32 IO_DMA                 = IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE;

// page 0 of the audio slot
constexpr u32 IO_AUDIO               = IO_BASE + IO_SLOT_AUDIO * IO_SLOT_SIZE;

// page 0 of the cartridge slot
constexpr u32 IO_CARTRIDGE           = IO_BASE + IO_SLOT_CARTRIDGE * IO_SLOT_SIZE;

// page 0 of the inputs slot
constexpr u32 IO_INPUTS              = IO_BASE + IO_SLOT_INPUTS * IO_SLOT_SIZE;

// page 0 of the MPU slot
constexpr u32 IO_MPU                 = IO_BASE + IO_SLOT_MPU * IO_SLOT_SIZE;

// page 0 of the memory card slot
constexpr u32 IO_MEMCARD             = IO_BASE + IO_SLOT_MEMCARD * IO_SLOT_SIZE;

// console default address on reset
constexpr u32 RESET_DEFAULT_ADDR     = MMAP_ROM_BOOT_LOADER + 0x100;

// framebuffer A: 640x384, RGB565 little-endian, row-major (1280 bytes per row)
constexpr u32 MMAP_FRAMEBUFFER_A     = VRAM_FB_A;
constexpr u32 VIDEO_WIDTH            = 640;
constexpr u32 VIDEO_HEIGHT           = 384;

// number of registers of a thread
constexpr int THREADS_REGISTERS = 32;

// the generated values must agree with each other
static_assert(MMAP_STACK_SLOT_SIZE == MMAP_STACK_GUARD_SIZE + MMAP_THREAD_STACK_SIZE, "a stack slot is a guard and a stack");
static_assert(MMAP_STACK_SIZE == THREADS_COUNT * MMAP_STACK_SLOT_SIZE, "one stack slot per thread");
static_assert(MMAP_STACK_BASE + MMAP_STACK_SIZE <= MMAP_RAM_SIZE, "the stacks must fit in the RAM");
static_assert(MMAP_ROM_RAM == ROMRAM_KSTACKS, "the kernel stacks start the ROM RAM");
static_assert(ROMRAM_KSTACKS_SIZE == THREADS_COUNT * KSTACK_SIZE, "one kernel stack per thread slot");
static_assert(ROMRAM_SCRATCH + ROMRAM_SCRATCH_SIZE <= MMAP_ROM_RAM + MMAP_ROM_RAM_SIZE, "the ROM RAM layout must fit");
static_assert(VRAM_FB_A == MMAP_VIDEO_RAM, "framebuffer A starts the Video RAM");
static_assert(VRAM_RASTER + VRAM_RASTER_SIZE <= MMAP_VIDEO_RAM + MMAP_VRAM_SIZE, "the VRAM layout must fit");
static_assert(VIDEO_WIDTH * VIDEO_HEIGHT * 2 <= VRAM_FB_A_SIZE, "framebuffer A must fit");
static_assert(IO_SIZE == IO_SLOTS * IO_SLOT_SIZE, "the I/O region holds 16 slots");
static_assert(IO_SLOT_SIZE == 2 * IO_PAGE_SIZE, "a slot holds two pages");
static_assert(CART_ID_VALUE == ((IO_SLOT_CARTRIDGE + 1) << 16 | 0x0100), "device code = slot + 1, version 1.0");
static_assert(INPUT_ID_VALUE == ((IO_SLOT_INPUTS + 1) << 16 | 0x0100), "device code = slot + 1, version 1.0");
static_assert(MPU_ID_VALUE == ((IO_SLOT_MPU + 1) << 16 | 0x0100), "device code = slot + 1, version 1.0");
static_assert(HW_MPU == HW_EVENT_FLAG + IO_SLOT_MPU * 0x10, "HW_MPU is the first event of the MPU slot");
static_assert(MC_ID_VALUE == ((IO_SLOT_MEMCARD + 1) << 16 | 0x0100), "device code = slot + 1, version 1.0");
static_assert(HW_MEMCARD == HW_EVENT_FLAG + IO_SLOT_MEMCARD * 0x10, "HW_MEMCARD is the first event of the memory card slot");
static_assert(MPU_DEV_P_SIZE == MPU_P_WORDS * 8 && MPU_DEV_X_SIZE == MPU_X_WORDS * 4 && MPU_DEV_Y_SIZE == MPU_Y_WORDS * 4, "the MPU device memories hold their words");
static_assert(MPU_DEV_P + MPU_DEV_P_SIZE <= MPU_DEV_X && MPU_DEV_X + MPU_DEV_X_SIZE <= MPU_DEV_Y, "the MPU device memories do not overlap");
static_assert(MPU_OUT0 == MPU_IN0 + MPU_MAILBOX * 4 && MPU_REGS_END == MPU_OUT0 + MPU_MAILBOX * 4, "the MPU mailboxes are 8 words each");
static_assert(INPUT_PAD_BASE + INPUT_PADS * INPUT_PAD_SIZE <= INPUT_KEYBOARD, "the pad groups end before the keyboard (0xC0-0xFF reserved)");
static_assert(INPUT_GUN_BASE + INPUT_GUNS * INPUT_GUN_SIZE == INPUT_REGS_END, "the gun groups end the registers");
static_assert(KEY_PENDING_MAX >= KEY_BUFFER_SIZE && KEY_BUFFER_SIZE <= KEY_STATUS_COUNT_MASK, "the count fits KEY_STATUS");
static_assert(CYCLES_PER_FRAME * FRAMES_PER_SECOND == CPU_FREQUENCY_HZ, "the frame must have a whole number of cycles");
static_assert(CYCLES_PER_TIME_TICK * TIMER_FREQUENCY_HZ == CPU_FREQUENCY_HZ, "a time tick must have a whole number of cycles");
static_assert(CYCLES_PER_FRAME % CYCLES_PER_TIME_TICK == 0, "a frame must have a whole number of time ticks");
static_assert(CYCLES_PER_SAMPLE * AUDIO_SAMPLE_RATE == CPU_FREQUENCY_HZ, "an audio sample must have a whole number of cycles");
static_assert(CYCLES_PER_FRAME % CYCLES_PER_SAMPLE == 0, "a frame must have a whole number of audio samples");
static_assert(AUDIO_RAM_SIZE == MMAP_ARAM_SIZE, "the chip sees the whole Audio RAM zone");
static_assert(AUDIO_ID_VALUE == ((IO_SLOT_AUDIO + 1) << 16 | 0x0100), "device code = slot + 1, version 1.0");
static_assert(HW_AUDIO0 == HW_EVENT_FLAG + IO_SLOT_AUDIO * 0x10 && HW_AUDIO3 == HW_AUDIO0 + AUDIO_PLAYERS - 1, "one event per player");
static_assert(AUDIO_VOICES == AUDIO_FM_VOICES + AUDIO_SAMPLE_VOICES && AUDIO_VOICE_MASK == (1u << AUDIO_VOICES) - 1, "the voice mask holds the 24 voices");
static_assert(AUDIO_PLAYER_BASE + AUDIO_PLAYERS * AUDIO_PLAYER_SIZE <= AUDIO_VOICE_BASE, "the player groups end before the voices");
static_assert(AUDIO_VOICE_BASE + AUDIO_VOICES * AUDIO_VOICE_SIZE == AUDIO_REGS_END && AUDIO_REGS_END <= IO_PAGE_SIZE, "the voice groups end the registers");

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
