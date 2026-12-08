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
 * @brief	Tests - Console frame clock, vblank and framebuffer
 */

#include <catch2/catch_all.hpp>
#include <filesystem>
#include <fstream>
#include <vector>

#include "cartridge_builder.h"
#include "console.h"
#include "core/dma/dma.h"
#include "core/cartridge/cartridge.h"
#include "core/cpu/cpu.h"
#include "core/memory/memory.h"
#include "core/constants.h"
#include "core/cpu/csr.h"
#include "vc/events.h"
#include "vc/vc.h"

using namespace vc;

namespace
{

// 0x110-byte ROM: a loop sleeping until the vblank event
std::vector<u8> makeSleepLoopRom()
{
    std::vector<u8> rom(0x110, 0);
    const u32 code[] = {
        0x80000537,     // lui   a0, 0x80000
        0x00150513,     // addi  a0, a0, 1
        0x0005400B,     // sleep.t a0, zero
        0xFF5FF06F,     // jal   zero, -12
    };
    for (size_t i = 0; i < 4; ++i) {
        for (size_t b = 0; b < 4; ++b) {
            rom[0x100 + i * 4 + b] = static_cast<u8>(code[i] >> (8 * b));
        }
    }
    return rom;
}

// 0x110-byte ROM: a loop counting in a2 after each 1000-cycle timed sleep
std::vector<u8> makeTimedSleepRom()
{
    std::vector<u8> rom(0x110, 0);
    const u32 code[] = {
        0x3E800593,     // addi  a1, zero, 1000
        0x00B0400B,     // sleep.t zero, a1
        0x00160613,     // addi  a2, a2, 1
        0xFF5FF06F,     // jal   zero, -12
    };
    for (size_t i = 0; i < 4; ++i) {
        for (size_t b = 0; b < 4; ++b) {
            rom[0x100 + i * 4 + b] = static_cast<u8>(code[i] >> (8 * b));
        }
    }
    return rom;
}

// 0x164-byte ROM: thread 0 spawns 3 threads, each loop counts its wake-ups in s0
//   T0: sleeps on vblank          T1: timed sleep 1000 cycles
//   T2: timed sleep 777 cycles    T3: vblank or 2000 cycles, whichever comes first
std::vector<u8> makeMultiSleeperRom()
{
    const u32 code[] = {
        0x12C00293,     // 0x100 addi  t0, zero, 0x12C
        0x0002830B,     //       new.t t1, t0
        0x13C00293,     //       addi  t0, zero, 0x13C
        0x0002830B,     //       new.t t1, t0
        0x14C00293,     //       addi  t0, zero, 0x14C
        0x0002830B,     //       new.t t1, t0
        0x80000537,     // 0x118 lui   a0, 0x80000
        0x00150513,     //       addi  a0, a0, 1
        0x0005400B,     //       sleep.t a0, zero
        0x00140413,     //       addi  s0, s0, 1
        0xFF1FF06F,     //       j     0x118
        0x3E800593,     // 0x12C addi  a1, zero, 1000
        0x00B0400B,     //       sleep.t zero, a1
        0x00140413,     //       addi  s0, s0, 1
        0xFF5FF06F,     //       j     0x12C
        0x30900593,     // 0x13C addi  a1, zero, 777
        0x00B0400B,     //       sleep.t zero, a1
        0x00140413,     //       addi  s0, s0, 1
        0xFF5FF06F,     //       j     0x13C
        0x80000537,     // 0x14C lui   a0, 0x80000
        0x00150513,     //       addi  a0, a0, 1
        0x7D000593,     //       addi  a1, zero, 2000
        0x00B5400B,     //       sleep.t a0, a1
        0x00140413,     //       addi  s0, s0, 1
        0xFEDFF06F,     //       j     0x14C
    };
    std::vector<u8> rom(0x100 + sizeof(code), 0);
    for (size_t i = 0; i < std::size(code); ++i) {
        for (size_t b = 0; b < 4; ++b) {
            rom[0x100 + i * 4 + b] = static_cast<u8>(code[i] >> (8 * b));
        }
    }
    return rom;
}

// the two CPUs are in exactly the same state
// ROM: thread 0 loops on 4 KiB DMA copies (channel 3, heap to heap), sleeping on HW_DMA3; s1 counts the ends
std::vector<u8> makeDmaLoopRom()
{
    const u32 code[] = {
        0x08002437,     // 0x100 lui   s0, 0x08002          IO_DMA
        0x008002B7,     //       lui   t0, 0x00800          MMAP_HEAP
        0x08542023,     //       sw    t0, DMA3_SRC(s0)
        0x00810337,     //       lui   t1, 0x00810
        0x08642423,     //       sw    t1, DMA3_DST(s0)
        0x000013B7,     //       lui   t2, 0x1              4 KiB
        0x08742623,     //       sw    t2, DMA3_LEN(s0)
        0x80000537,     //       lui   a0, 0x80000
        0x01350513,     //       addi  a0, a0, 0x13         HW_DMA3
        0x00100E13,     //       addi  t3, zero, 1
        0x09C42823,     // 0x128 sw    t3, DMA3_CTL(s0)     start
        0x0005400B,     //       sleep.t a0, zero
        0x00148493,     //       addi  s1, s1, 1
        0xFF5FF06F,     //       jal   zero, 0x128
    };
    std::vector<u8> rom(0x100 + sizeof(code), 0);
    for (size_t i = 0; i < std::size(code); ++i) {
        for (size_t b = 0; b < 4; ++b) {
            rom[0x100 + i * 4 + b] = static_cast<u8>(code[i] >> (8 * b));
        }
    }
    return rom;
}

void requireSameCPU(CPU& f, CPU& s)
{
    REQUIRE(f.getTotalCycles() == s.getTotalCycles());
    REQUIRE(f.getState() == s.getState());
    REQUIRE(f.getCurrentThreadID() == s.getCurrentThreadID());
    for (int tid = 0; tid < THREADS_COUNT; ++tid) {
        CAPTURE(tid);
        REQUIRE(f.getThread(tid).getState() == s.getThread(tid).getState());
        REQUIRE(f.getThread(tid).getPC() == s.getThread(tid).getPC());
        REQUIRE(f.getThread(tid).getSleepUntil() == s.getThread(tid).getSleepUntil());
        REQUIRE(f.getThread(tid).getWaitKey() == s.getThread(tid).getWaitKey());
        REQUIRE(f.getThread(tid).getTotalCycles() == s.getThread(tid).getTotalCycles());
        REQUIRE(f.getThread(tid).getRegisters()[8] == s.getThread(tid).getRegisters()[8]);
    }
}

void startConsole(Console& c, const std::vector<u8>& rom)
{
    REQUIRE(c.initialize());
    REQUIRE(c.loadROM(rom.data(), rom.size()));
    c.reset();
    c.resume();
}

} // namespace


TEST_CASE("Console frame", "[console]") {
    Console c;
    REQUIRE(c.initialize());

    auto rom = makeSleepLoopRom();
    REQUIRE(c.loadROM(rom.data(), rom.size()));
    c.reset();
    c.resume();

    SECTION("constants") {
        REQUIRE(CPU_FREQUENCY_HZ == 18'000'000);
        REQUIRE(FRAMES_PER_SECOND == 60);
        REQUIRE(CYCLES_PER_FRAME == 300000);
        REQUIRE(VIDEO_WIDTH == 640);
        REQUIRE(VIDEO_HEIGHT == 384);
        REQUIRE(MMAP_FRAMEBUFFER_A == MMAP_VIDEO_RAM);
    }

    SECTION("a frame lasts CYCLES_PER_FRAME cycles and ends with vblank") {
        c.runFrame();

        REQUIRE(c.getCPU().getTotalCycles() == CYCLES_PER_FRAME);
        REQUIRE(c.getCPU().getThread(0).getState() != ThreadState::Sleeping);
    }

    SECTION("one frame is exactly 50,000 time ticks") {
        REQUIRE(TIMER_FREQUENCY_HZ == 3'000'000);
        REQUIRE(CYCLES_PER_TIME_TICK == 6);
        for (u32 frame = 1; frame <= 3; ++frame) {
            c.runFrame();
            REQUIRE(c.getCPU().peekCSR(CSR_TIME, 0) == 50'000 * frame);
            REQUIRE(c.getCPU().peekCSR(CSR_TIMEH, 0) == 0);
        }
    }

    SECTION("framebuffer maps the video RAM") {
        c.getMemory().write16(MMAP_VIDEO_RAM + 2 * (640 * 1 + 2), 0xABCD);

        REQUIRE(c.getFramebuffer() != nullptr);
        REQUIRE(c.getFramebuffer()[640 + 2] == 0xABCD);
    }

    SECTION("reset after a frame restarts at the reset address") {
        c.runFrame();
        c.reset();
        c.resume();

        REQUIRE(c.getCPU().getThread(0).getPC() == RESET_DEFAULT_ADDR);
        REQUIRE(c.getCPU().getState() == CPUState::Running);
    }
}


TEST_CASE("Console frame loop with the video chip (09 3.5)", "[console][video]") {
    Console c;
    auto rom = makeSleepLoopRom();
    startConsole(c, rom);

    SECTION("the composition takes no CPU cycle") {
        c.getVideo().writeRegister(VIDEO_CTRL, 4, VIDEO_CTRL_SP_EN | VIDEO_CTRL_GP_EN | VIDEO_CTRL_DB);
        c.getVideo().writeRegister(BG_GROUP_BASE + BG_CTRL, 4, BG_CTRL_EN);
        c.getVideo().writeRegister(TEXT_CTRL, 4, TEXT_CTRL_EN);
        for (u32 frame = 1; frame <= 3; ++frame) {
            c.runFrame();
            REQUIRE(c.getTotalCycles() == CYCLES_PER_FRAME * frame);
        }
        REQUIRE(c.getVideo().frameCounter() == 3);
    }

    SECTION("HW_VBLANK comes after the composition: the woken thread sees the new FRONT") {
        c.getVideo().writeRegister(VIDEO_CTRL, 4, VIDEO_CTRL_DB);
        c.runFrame();
        REQUIRE(c.getCPU().getThread(0).getState() != ThreadState::Sleeping);
        REQUIRE(c.getVideo().frontBuffer() == VRAM_FB_B);
    }

    SECTION("the framebuffer and the size follow FRONT and the mode") {
        REQUIRE(c.getVideoWidth() == 640);
        REQUIRE(c.getVideoHeight() == 384);

        c.getMemory().write16(VRAM_FB_B + 2 * (320 * 3 + 4), 0x4321);
        c.getVideo().writeRegister(VIDEO_CTRL, 4, VIDEO_CTRL_FB_SEL);
        c.getVideo().writeRegister(VIDEO_MODE, 4, 1);
        REQUIRE(c.getVideoWidth() == 640);                      // taken at the next vblank
        c.runFrame();
        REQUIRE(c.getVideoWidth() == 320);
        REQUIRE(c.getVideoHeight() == 192);
        REQUIRE(c.getFramebuffer()[320 * 3 + 4] == 0x4321);

        c.reset();
        REQUIRE(c.getVideoWidth() == 640);
        REQUIRE(c.getVideo().frontBuffer() == VRAM_FB_A);
    }

    SECTION("a paused console runs no frame and has no vblank") {
        c.pause();
        c.runFrame();
        REQUIRE(c.getTotalCycles() == 0);
        REQUIRE(c.getVideo().frameCounter() == 0);
        REQUIRE(c.getCPU().getThread(0).getState() == ThreadState::Running);
    }

    SECTION("vc_getVideoSize") {
        VC_Console_t* vc = vc_create();
        REQUIRE(vc != nullptr);
        uint32_t w = 1, h = 1;
        vc_getVideoSize(vc, &w, &h);
        REQUIRE(w == 0);                                        // not initialized
        REQUIRE(vc_initialize(vc));
        vc_reset(vc);
        vc_getVideoSize(vc, &w, &h);
        REQUIRE(w == 640);
        REQUIRE(h == 384);
        vc_getVideoSize(vc, nullptr, nullptr);
        vc_getVideoSize(nullptr, &w, &h);
        REQUIRE(w == 0);
        REQUIRE(h == 0);
        vc_destroy(vc);
    }
}


TEST_CASE("Console idle fast-forward matches cycle-by-cycle execution", "[console][idle]") {
    auto rom = makeTimedSleepRom();
    auto budget = GENERATE(as<u32>{}, 1u, 2u, 3u, 999u, 1000u, 1001u, 1002u, 1003u, 1004u, 5000u, 12345u, CYCLES_PER_FRAME);

    Console fast;
    Console slow;
    startConsole(fast, rom);
    startConsole(slow, rom);

    fast.run(budget);
    for (u32 i = 0; i < budget; ++i) {
        slow.tick();
    }

    CPU& f = fast.getCPU();
    CPU& s = slow.getCPU();
    REQUIRE(f.getTotalCycles() == budget);
    REQUIRE(f.getTotalCycles() == s.getTotalCycles());
    REQUIRE(f.getState() == s.getState());
    REQUIRE(f.getThread(0).getState() == s.getThread(0).getState());
    REQUIRE(f.getThread(0).getPC() == s.getThread(0).getPC());
    REQUIRE(f.getThread(0).getSleepUntil() == s.getThread(0).getSleepUntil());
    REQUIRE(f.getThread(0).getRegisters()[12] == s.getThread(0).getRegisters()[12]);
}

TEST_CASE("Console idle fast-forward matches cycle-by-cycle execution with several sleepers", "[console][idle]") {
    auto rom = makeMultiSleeperRom();
    // budgets around the wake-ups of T1 (1000), T2 (777) and T3 (2000)
    auto budget = GENERATE(as<u32>{}, 1u, 20u, 776u, 777u, 790u, 1000u, 1010u, 1554u, 1999u, 2000u, 2020u, 7777u, 12345u);

    Console fast;
    Console slow;
    startConsole(fast, rom);
    startConsole(slow, rom);

    // part of a frame, a vblank event (wakes T0 and T3), then the rest of the frame
    fast.run(budget);
    fast.triggerEvent(HW_VBLANK);
    fast.run(CYCLES_PER_FRAME - budget);
    for (u32 i = 0; i < budget; ++i) {
        slow.tick();
    }
    slow.triggerEvent(HW_VBLANK);
    for (u32 i = budget; i < CYCLES_PER_FRAME; ++i) {
        slow.tick();
    }

    REQUIRE(fast.getCPU().getTotalCycles() == CYCLES_PER_FRAME);
    REQUIRE(fast.getState() == ConsoleState::Running);
    requireSameCPU(fast.getCPU(), slow.getCPU());

    // every thread woke up at least once (T0 only when it slept before the vblank)
    for (int tid = (budget < 20 ? 1 : 0); tid < 4; ++tid) {
        CAPTURE(tid);
        REQUIRE(fast.getCPU().getThread(tid).getRegisters()[8] > 0);
    }
}

TEST_CASE("Console idle fast-forward stops at every DMA end (08 3.5)", "[console][idle][dma]") {
    auto rom = makeDmaLoopRom();
    auto budget = GENERATE(as<u32>{}, 1u, 15u, 1040u, 1041u, 1042u, 1043u, 5000u, CYCLES_PER_FRAME);

    Console fast;
    Console slow;
    startConsole(fast, rom);
    startConsole(slow, rom);
    for (u32 i = 0; i < 0x1000; ++i) {
        fast.getMemory().write8(MMAP_HEAP + i, static_cast<u8>(i * 7));
        slow.getMemory().write8(MMAP_HEAP + i, static_cast<u8>(i * 7));
    }

    fast.run(budget);
    for (u32 i = 0; i < budget; ++i) {
        slow.tick();
    }

    requireSameCPU(fast.getCPU(), slow.getCPU());
    REQUIRE(fast.getCPU().getThread(0).getRegisters()[9] == slow.getCPU().getThread(0).getRegisters()[9]);
    REQUIRE(fast.getDma().isBusy(3) == slow.getDma().isBusy(3));
    REQUIRE(fast.getMemory().read8(0x0081'0FFF) == slow.getMemory().read8(0x0081'0FFF));
    if (budget == CYCLES_PER_FRAME) {
        // one copy = 11 instructions the first time, then 4 per loop + 4 + 1024 cycles of DMA
        REQUIRE(fast.getCPU().getThread(0).getRegisters()[9] > 250);
        REQUIRE(fast.getMemory().read8(0x0081'0FFF) == static_cast<u8>(0xFFF * 7));
    }
}

TEST_CASE("A program takes the same cycles with or without DMA copies running (08 5)", "[console][dma]") {
    // the DMA loop ROM with sleep.t replaced by a nop: the loop starts channel 3 again and again while
    // copies run in the background. The same ROM with the stores aimed at a heap page copies nothing.
    auto with_dma = makeDmaLoopRom();
    auto without = makeDmaLoopRom();
    auto put = [](std::vector<u8>& rom, u32 off, u32 word) {
        for (u32 i = 0; i < 4; ++i) {
            rom[off + i] = static_cast<u8>(word >> (8 * i));
        }
    };
    put(with_dma, 0x12C, 0x00000013);                       // sleep.t -> nop
    put(without, 0x12C, 0x00000013);
    put(without, 0x100, 0x00900437);                        // lui s0, 0x08002 (IO_DMA) -> lui s0, 0x00900 (heap)

    Console a;
    Console b;
    startConsole(a, with_dma);
    startConsole(b, without);
    a.run(5000);
    b.run(5000);
    REQUIRE(a.getDma().nextEndCycle() != DMA_NO_END);       // copies did run alongside
    REQUIRE(b.getDma().nextEndCycle() == DMA_NO_END);
    REQUIRE(a.getCPU().getTotalCycles() == b.getCPU().getTotalCycles());
    REQUIRE(a.getCPU().getThread(0).getPC() == b.getCPU().getThread(0).getPC());
    REQUIRE(a.getCPU().getThread(0).getRegisters()[9] == b.getCPU().getThread(0).getRegisters()[9]);   // s1: loops
    REQUIRE(a.getCPU().getThread(0).getRegisters()[9] > 1000);
}

TEST_CASE("Console reset drops a DMA transfer in progress (08 3.9)", "[console][dma]") {
    auto rom = makeDmaLoopRom();
    Console c;
    startConsole(c, rom);
    for (u32 i = 0; i < 0x1000; ++i) {
        c.getMemory().write8(MMAP_HEAP + i, 0xA5);          // the bytes the first copy reads at its start
    }
    c.run(12);                                              // the first start is done, the copy is running
    REQUIRE(c.getDma().isBusy(3));
    const u64 old_end = c.getDma().endCycle(3);

    c.reset();                                              // clears the memory: the new copies move zeros
    REQUIRE_FALSE(c.getDma().isBusy(3));
    REQUIRE(c.getDma().nextEndCycle() == DMA_NO_END);
    c.resume();
    c.run(static_cast<u32>(old_end) + 2000);                // past the old end and a new end
    for (u32 i = 0; i < 0x1000; i += 0x100) {
        REQUIRE(c.getMemory().read8(0x0081'0000 + i) == 0); // the dropped copy never landed
    }
}

TEST_CASE("A DMA copy that ends in the frame is composed at its vblank (09 5, 08 3.6)", "[console][video][dma]") {
    Console c;
    auto rom = makeSleepLoopRom();
    startConsole(c, rom);
    c.getVideo().writeRegister(VIDEO_CTRL, 4, VIDEO_CTRL_GP_EN);

    // GP pixel (0, 0) receives 0x1234 from the heap by a 4-byte copy on channel 3 (ends 5 cycles after its start)
    c.getMemory().write16(MMAP_HEAP, 0x1234);
    c.getMemory().write16(MMAP_HEAP + 2, 0x1234);
    const u64 end = GENERATE(as<u64>{}, 1000u, CYCLES_PER_FRAME - 1, CYCLES_PER_FRAME);
    CAPTURE(end);
    Cartridge no_cart;
    const DmaStart start{ Mode::M, Mode::M, 0, end - DMA_SETUP_CYCLES - 1, c.getMemory(), no_cart };
    u32 event = 0;
    Dma& dma = c.getDma();
    const u32 ch3 = DMA_CH_BASE + 3 * DMA_CH_SIZE;
    REQUIRE(dma.writeRegister(ch3 + DMA_SRC, 4, MMAP_HEAP, start, event));
    REQUIRE(dma.writeRegister(ch3 + DMA_DST, 4, VRAM_GP, start, event));
    REQUIRE(dma.writeRegister(ch3 + DMA_LEN, 4, 4, start, event));
    REQUIRE(dma.writeRegister(ch3 + DMA_CTL, 4, DMA_CTL_START, start, event));
    REQUIRE(dma.endCycle(3) == end);

    c.runFrame();
    const u16 shown = c.getFramebuffer()[0];
    if (end < CYCLES_PER_FRAME) {
        // the last cycle of the frame is CYCLES_PER_FRAME - 1: the copy is in VRAM before the composition
        REQUIRE_FALSE(dma.isBusy(3));
        REQUIRE(shown == 0x1234);
    } else {
        // the first cycle of the next frame: not composed now, at the next vblank
        REQUIRE(dma.isBusy(3));
        REQUIRE(shown != 0x1234);
        c.runFrame();
        REQUIRE(c.getFramebuffer()[0] == 0x1234);
    }
}

// 0x11C-byte ROM: sleeps on vblank, then reads INPUT_FRAME into a2 and PAD0_BUTTONS into a3
std::vector<u8> makeInputReaderRom()
{
    std::vector<u8> rom(0x11C, 0);
    const u32 code[] = {
        0x80000537,     // lui   a0, 0x80000
        0x00150513,     // addi  a0, a0, 1          a0 = HW_VBLANK
        0x0800C437,     // lui   s0, 0x0800C        s0 = IO_INPUTS
        0x0005400B,     // sleep.t a0, zero
        0x00842603,     // lw    a2, 8(s0)          INPUT_FRAME
        0x04042683,     // lw    a3, 0x40(s0)       PAD0_BUTTONS
        0xFF5FF06F,     // jal   zero, -12
    };
    static_assert(IO_INPUTS == 0x0800'C000 && INPUT_FRAME == 8 && INPUT_PAD_BASE + PAD_BUTTONS == 0x40);
    for (size_t i = 0; i < std::size(code); ++i) {
        for (size_t b = 0; b < 4; ++b) {
            rom[0x100 + i * 4 + b] = static_cast<u8>(code[i] >> (8 * b));
        }
    }
    return rom;
}

TEST_CASE("Console frame loop with the input device (12 3.1, 3.7)", "[console][input]") {
    Console c;
    auto rom = makeInputReaderRom();
    startConsole(c, rom);
    Input& in = c.getInput();
    auto reg = [&c](u32 r) { return c.getCPU().getThread(0).getRegisters()[r]; };

    SECTION("each frame that runs latches once, before the woken thread reads") {
        in.setPadConnected(0, true, false);
        in.setPadState(0, PAD_A, 0, 0, 0);
        c.runFrame();
        REQUIRE(in.frame() == 1);
        in.setPadState(0, PAD_B, 0, 0, 0);          // between two latches: not seen in frame 2
        c.runFrame();
        REQUIRE(reg(12) == 1);
        REQUIRE(reg(13) == PAD_A);
        c.runFrame();
        REQUIRE(reg(12) == 2);
        REQUIRE(reg(13) == PAD_B);                  // A was seen at latch 1: released since, not kept
    }

    SECTION("a paused console latches nothing; the pending state goes on collecting (12 decision 17)") {
        in.setMouseConnected(true);
        c.runFrame();
        c.pause();
        in.addMouseMotion(5, 0, 0);
        in.setKeyboardConnected(true);
        in.queueKeyChar('k');
        c.runFrame();
        c.runFrame();
        REQUIRE(in.frame() == 1);
        REQUIRE(in.keyCount() == 0);
        c.resume();
        c.runFrame();
        REQUIRE(in.frame() == 2);
        REQUIRE(in.keyCount() == 1);
        u32 delta = 0;
        REQUIRE(in.readRegister(MOUSE_DELTA, 4, delta));
        REQUIRE(delta == 5);
    }

    SECTION("reset clears the registers; the devices come back at the first latch") {
        in.setPadConnected(2, true, true);
        c.runFrame();
        c.reset();
        u32 connected = 0xFF;
        REQUIRE(in.readRegister(INPUT_CONNECTED, 4, connected));
        REQUIRE(connected == 0);
        REQUIRE(in.frame() == 0);
        c.resume();
        c.runFrame();
        REQUIRE(in.readRegister(INPUT_CONNECTED, 4, connected));
        REQUIRE(connected == 0x4);
    }
}

// 0x128-byte ROM: at each vblank, a4 = 2 * a4 + PAD0_BUTTONS + KEY_CHAR (order-sensitive digest)
std::vector<u8> makeInputDigestRom()
{
    std::vector<u8> rom(0x128, 0);
    const u32 code[] = {
        0x80000537,     // lui   a0, 0x80000
        0x00150513,     // addi  a0, a0, 1          a0 = HW_VBLANK
        0x0800C437,     // lui   s0, 0x0800C        s0 = IO_INPUTS
        0x0005400B,     // loop: sleep.t a0, zero
        0x04042283,     // lw    t0, 0x40(s0)       PAD0_BUTTONS
        0x11042303,     // lw    t1, 0x110(s0)      KEY_CHAR
        0x00E70733,     // add   a4, a4, a4
        0x00570733,     // add   a4, a4, t0
        0x00670733,     // add   a4, a4, t1
        0xFE9FF06F,     // jal   zero, loop
    };
    static_assert(KEY_CHAR == 0x110);
    for (size_t i = 0; i < std::size(code); ++i) {
        for (size_t b = 0; b < 4; ++b) {
            rom[0x100 + i * 4 + b] = static_cast<u8>(code[i] >> (8 * b));
        }
    }
    return rom;
}

TEST_CASE("libvc input calls and replay (12 3.9, 3.1 replay rule)", "[console][input]") {
    auto rom = makeInputDigestRom();

    // the host's calls before each frame, as a replay recorder keeps them
    auto play = [](VC_Console_t* vc, u32 frame) {
        if (frame == 0) {
            vc_setPadConnected(vc, 0, true, true);
            vc_setKeyboardConnected(vc, true);
        }
        vc_setPadState(vc, 0, (frame * 7) & PAD_BUTTONS_MASK & ~(PAD_L2 | PAD_R2), 0, 0, 0);
        if (frame % 3 == 1) {
            vc_queueKeyChar(vc, 'a' + frame);
        }
    };
    auto runOne = [&](u32& digest, u64& cycles) {
        VC_Console_t* vc = vc_create();
        REQUIRE(vc_initialize(vc));
        REQUIRE(vc_loadRomData(vc, rom.data(), rom.size()));
        vc_reset(vc);
        vc_resume(vc);
        for (u32 f = 0; f < 20; ++f) {
            play(vc, f);
            vc_runFrame(vc);
        }
        digest = vc_getThreadRegister(vc, 0, 14);
        cycles = vc_getTotalCycles(vc);
        vc_destroy(vc);
    };

    u32 d1 = 0, d2 = 0;
    u64 c1 = 0, c2 = 0;
    runOne(d1, c1);
    runOne(d2, c2);
    REQUIRE(d1 != 0);
    REQUIRE(d1 == d2);
    REQUIRE(c1 == c2);
    REQUIRE(c1 == 20ull * CYCLES_PER_FRAME);

    SECTION("outputs and a missing console") {
        VC_Console_t* vc = vc_create();
        REQUIRE(vc_getPadRumble(vc, 0) == 0);                   // not initialized
        REQUIRE_FALSE(vc_getMouseCapture(vc));
        vc_setPadConnected(vc, 0, true, true);                  // ignored, no crash
        REQUIRE(vc_initialize(vc));
        vc_reset(vc);
        vc_setMouseConnected(vc, true);
        vc_setMouse(vc, 5, 6, true, false, MOUSE_BTN_RIGHT);
        vc_addMouseMotion(vc, 1, 2, 3);
        vc_setGunConnected(vc, 1, true);
        vc_setGun(vc, 1, 7, 8, GUN_A);
        vc_setKeyHeld(vc, 4, true);
        vc_setKeyMods(vc, KEY_MOD_ALT);
        REQUIRE(vc_getPadRumble(vc, 4) == 0);                   // out of range
        vc_setPadConnected(nullptr, 0, true, true);
        REQUIRE_FALSE(vc_getMouseCapture(nullptr));
        vc_destroy(vc);
    }
}

TEST_CASE("Console stops in error when the CPU traps without a handler", "[console]") {
    // the ROM executes an illegal instruction without setting mtvec
    std::vector<u8> rom(0x104, 0);

    Console c;
    startConsole(c, rom);
    c.runFrame();

    REQUIRE(c.getCPU().getState() == CPUState::Halted);
    REQUIRE(c.getState() == ConsoleState::Error);
    REQUIRE(c.getLastError() == "CPU halted due to exception");
    REQUIRE(c.getCPU().getTotalCycles() == 1);
}

TEST_CASE("Console total cycles is the CPU global counter", "[console]") {
    Console c;
    startConsole(c, makeTimedSleepRom());

    // the thread executes a few instructions then sleeps: idle cycles count too
    c.run(5000);

    REQUIRE(c.getCPU().getTotalCycles() == 5000);
    REQUIRE(c.getTotalCycles() == 5000);
}

TEST_CASE("Console timed sleeper frame", "[console][idle]") {
    Console c;
    startConsole(c, makeTimedSleepRom());

    c.runFrame();

    // a loop lasts 4 instructions + 999 idle cycles, the first increment lands on cycle 1002
    REQUIRE(c.getCPU().getTotalCycles() == CYCLES_PER_FRAME);
    REQUIRE(c.getCPU().getThread(0).getRegisters()[12] == (CYCLES_PER_FRAME + 1) / 1003);
}


TEST_CASE("Console cartridge", "[console][cartridge]") {
    Console c;
    REQUIRE(c.initialize());

    const std::vector<u8> file = test::CartBuilder{}.build();

    SECTION("a loaded cartridge is mapped at the next reset") {
        REQUIRE(c.loadCartridge(file.data(), file.size()));

        // nothing changes before the reset
        REQUIRE(c.getCartridgeStatus() == 0);
        REQUIRE(c.getCartridgeSize() == 0);

        c.reset();
        REQUIRE(c.getCartridgeStatus() == (CART_STATUS_PRESENT | CART_STATUS_VALID));
        REQUIRE(c.getCartridgeAssetCount() == 1);
        REQUIRE(c.readCartridge(0) == 0x7F);
        REQUIRE(c.getCartridgeSize() == file.size());
    }

    SECTION("an ejected cartridge disappears at the next reset") {
        REQUIRE(c.loadCartridge(file.data(), file.size()));
        c.reset();
        REQUIRE(c.getCartridgeStatus() == 3);

        c.ejectCartridge();
        REQUIRE(c.getCartridgeStatus() == 3);
        REQUIRE(c.readCartridge(0) == 0x7F);
        REQUIRE(c.getCartridgeSize() == file.size());

        c.reset();
        REQUIRE(c.getCartridgeStatus() == 0);
        REQUIRE(c.getCartridgeAssetCount() == 0);
        REQUIRE(c.readCartridge(0) == 0);
        REQUIRE(c.getCartridgeSize() == 0);
    }

    SECTION("a load after a reset is not seen until the next reset") {
        c.reset();
        REQUIRE(c.loadCartridge(file.data(), file.size()));
        REQUIRE(c.getCartridgeStatus() == 0);
        REQUIRE(c.getCartridgeAssetCount() == 0);
        REQUIRE(c.readCartridge(0) == 0);

        c.reset();
        REQUIRE(c.getCartridgeStatus() == 3);
        REQUIRE(c.getCartridgeAssetCount() == 1);
    }

    SECTION("replacing a cartridge keeps the old one until the next reset") {
        test::CartBuilder a;
        a.chunks[0].data[0] = 0xAA;
        test::CartBuilder b;
        b.chunks[0].data[0] = 0xBB;
        const std::vector<u8> file_a = a.build();
        const std::vector<u8> file_b = b.build();
        const u32 data_at = test::chunkOffset(file_a, 2) + 8;

        REQUIRE(c.loadCartridge(file_a.data(), file_a.size()));
        c.reset();
        REQUIRE(c.readCartridge(data_at) == 0xAA);

        REQUIRE(c.loadCartridge(file_b.data(), file_b.size()));
        REQUIRE(c.getCartridgeStatus() == 3);
        REQUIRE(c.readCartridge(data_at) == 0xAA);

        c.reset();
        REQUIRE(c.getCartridgeStatus() == 3);
        REQUIRE(c.readCartridge(data_at) == 0xBB);
    }

    SECTION("an invalid file is accepted and reported by the status register") {
        std::vector<u8> bad = file;
        bad[0] = 0;
        REQUIRE(c.loadCartridge(bad.data(), bad.size()));

        c.reset();
        const u32 code = static_cast<u32>(CartError::BadMagic);
        REQUIRE(c.getCartridgeStatus() == (CART_STATUS_PRESENT | (code << 8)));
        REQUIRE(c.getCartridgeAssetCount() == 0);
        REQUIRE(c.getCartridgeSize() == bad.size());
    }

    SECTION("loading a null buffer or a missing file fails") {
        REQUIRE_FALSE(c.loadCartridge(nullptr, 0));
        REQUIRE_FALSE(c.loadCartridge("/nonexistent/cartridge.n32"));
        REQUIRE(c.getLastError().starts_with("Failed to open cartridge file"));
    }

    SECTION("an empty file or a directory is refused with a clear message") {
        const auto dir = std::filesystem::temp_directory_path();
        const auto empty = dir / "vctests_empty_cartridge.n32";
        std::ofstream{empty, std::ios::binary};

        REQUIRE_FALSE(c.loadCartridge(empty.string()));
        REQUIRE(c.getLastError() == "Empty cartridge file: " + empty.string());
        REQUIRE_FALSE(c.loadROM(empty.string()));
        REQUIRE(c.getLastError() == "Empty ROM file: " + empty.string());
        std::filesystem::remove(empty);

        bool loaded = true;
        REQUIRE_NOTHROW(loaded = c.loadCartridge(dir.string()));
        REQUIRE_FALSE(loaded);
        REQUIRE_NOTHROW(loaded = c.loadROM(dir.string()));
        REQUIRE_FALSE(loaded);
    }

    SECTION("a console that is not initialized refuses cartridges") {
        Console other;
        REQUIRE_FALSE(other.loadCartridge(file.data(), file.size()));
        REQUIRE_FALSE(other.loadCartridge("/nonexistent/cartridge.n32"));
        other.ejectCartridge();
        REQUIRE(other.readCartridge(0) == 0);
        REQUIRE(other.getCartridgeSize() == 0);
    }

    SECTION("the C API loads and maps a cartridge") {
        VC_Console_t* vc = vc_create();
        REQUIRE(vc_initialize(vc));
        REQUIRE(vc_loadCartridgeData(vc, file.data(), file.size()));
        vc_reset(vc);
        REQUIRE(vc_getCartridgeStatus(vc) == 3);
        REQUIRE(vc_getCartridgeAssetCount(vc) == 1);
        REQUIRE(vc_cartridgeRead8(vc, 1) == 'N');
        REQUIRE(vc_getCartridgeSize(vc) == file.size());

        vc_ejectCartridge(vc);
        vc_reset(vc);
        REQUIRE(vc_getCartridgeStatus(vc) == 0);
        REQUIRE(vc_getCartridgeAssetCount(vc) == 0);
        REQUIRE(vc_getCartridgeSize(vc) == 0);

        REQUIRE_FALSE(vc_loadCartridgeData(vc, nullptr, 0));
        REQUIRE_FALSE(vc_loadCartridgeFile(vc, nullptr));
        REQUIRE_FALSE(vc_loadCartridgeFile(nullptr, "x"));
        REQUIRE(vc_cartridgeRead8(nullptr, 0) == 0);
        REQUIRE(vc_getCartridgeSize(nullptr) == 0);
        REQUIRE(vc_getCartridgeStatus(nullptr) == 0);
        REQUIRE(vc_getCartridgeAssetCount(nullptr) == 0);
        vc_ejectCartridge(nullptr);
        vc_destroy(vc);
    }
}

TEST_CASE("Console run steps the MPU in lockstep, idle skip included (11 3.1)", "[console][idle][mpu]") {
    using namespace vc::mpu;
    auto rom = makeTimedSleepRom();
    auto budget = GENERATE(as<u32>{}, 1u, 2u, 999u, 1000u, 1003u, 5000u, 50'003u, CYCLES_PER_FRAME);
    CAPTURE(budget);

    // do 50,000 { nop }; signal; halt: HW_MPU at MPU cycle 50,002
    const std::vector<u64> prog = { encodeL(OP_DO, 0, 0, 2, 50'000), encodeL(OP_NOP), encodeL(OP_SIGNAL), encodeL(OP_HALT) };
    Console fast;
    Console slow;
    for (Console* c : { &fast, &slow }) {
        startConsole(*c, rom);
        std::copy(prog.begin(), prog.end(), c->getMpu().p().begin());
        bool event = false;
        REQUIRE(c->getMpu().writeRegister(MPU_CTRL, 4, MPU_CTRL_START, event));
    }

    fast.run(budget);
    for (u32 i = 0; i < budget; ++i) {
        slow.tick();
    }
    REQUIRE(fast.getTotalCycles() == budget);
    REQUIRE(fast.getMpu().cycles() == slow.getMpu().cycles());
    REQUIRE(fast.getMpu().cycles() == std::min<u32>(budget - 1, 50'003));  // the start cycle runs nothing (11 3.1)
    REQUIRE(fast.getMpu().running() == slow.getMpu().running());
    REQUIRE(fast.getMpu().signalPending() == slow.getMpu().signalPending());
    REQUIRE(fast.getCPU().getThread(0).getRegisters()[12] == slow.getCPU().getThread(0).getRegisters()[12]);
}

TEST_CASE("Console reset stops the MPU and clears it (11 3.11)", "[console][mpu]") {
    auto rom = makeSleepLoopRom();
    Console c;
    startConsole(c, rom);
    Mpu& mpu = c.getMpu();
    mpu.p()[0] = mpu::encodeL(mpu::OP_JMP, 0, 0, 0, 0);
    mpu.x()[5] = 7;
    bool event = false;
    REQUIRE(mpu.writeRegister(MPU_PC, 4, 0, event));
    REQUIRE(mpu.writeRegister(MPU_IN0, 4, 9, event));
    REQUIRE(mpu.writeRegister(MPU_CTRL, 4, MPU_CTRL_START, event));
    c.run(100);
    REQUIRE(mpu.running());
    REQUIRE(mpu.cycles() == 99);                          // the start cycle runs nothing

    c.reset();
    REQUIRE_FALSE(mpu.running());
    REQUIRE(mpu.cycles() == 0);
    REQUIRE(mpu.p()[0] == 0);
    REQUIRE(mpu.x()[5] == 0);
    u32 v = 1;
    REQUIRE(mpu.readRegister(MPU_IN0, 4, v));
    REQUIRE(v == 0);
    REQUIRE(mpu.readRegister(MPU_STATUS, 4, v));
    REQUIRE(v == 0);
}

TEST_CASE("Console: DMA channel 2 reaches the MPU, also after a reset (11 3.9)", "[console][dma][mpu]") {
    auto rom = makeSleepLoopRom();
    Console c;
    startConsole(c, rom);
    c.reset();
    c.resume();
    c.getMemory().write32(MMAP_HEAP, 0x1234'5678);

    Dma& dma = c.getDma();
    const u32 group = DMA_CH_BASE + DMA_CH_MPU * DMA_CH_SIZE;
    Cartridge no_cart;
    const DmaStart start{ Mode::M, Mode::M, 0, c.getTotalCycles(), c.getMemory(), no_cart };
    u32 event = 0;
    REQUIRE(dma.writeRegister(group + DMA_SRC, 4, MMAP_HEAP, start, event));
    REQUIRE(dma.writeRegister(group + DMA_SRC_OFFSET, 4, MPU_DEV_Y + 8, start, event));
    REQUIRE(dma.writeRegister(group + DMA_LEN, 4, 4, start, event));
    REQUIRE(dma.writeRegister(group + DMA_CTL, 4, DMA_CTL_START | DMA_CTL_DIR, start, event));
    REQUIRE(event == 0);
    REQUIRE(dma.errorCode(DMA_CH_MPU) == 0);
    c.run(CYCLES_PER_FRAME);
    REQUIRE(c.getMpu().y()[2] == 0x1234'5678);
}

TEST_CASE("Console makes 800 audio frames per video frame, idle skip included (10 3.12)", "[console][idle][audio]") {
    auto rom = makeTimedSleepRom();
    auto budget = GENERATE(as<u32>{}, 1u, 374u, 375u, 376u, 1000u, 5000u, 12345u, CYCLES_PER_FRAME);
    CAPTURE(budget);

    Console fast;
    Console slow;
    startConsole(fast, rom);
    startConsole(slow, rom);
    fast.run(budget);
    for (u32 i = 0; i < budget; ++i) {
        slow.tick();
    }
    const u64 expected = (budget + CYCLES_PER_SAMPLE - 1) / CYCLES_PER_SAMPLE;
    REQUIRE(fast.getAudio().sampleCount() == expected);
    REQUIRE(slow.getAudio().sampleCount() == expected);
    REQUIRE(fast.getCPU().getThread(0).getRegisters()[12] == slow.getCPU().getThread(0).getRegisters()[12]);
}

TEST_CASE("Console reset resets the audio chip; vc_getAudioSamples (10 3.13, 3.14)", "[console][audio]") {
    auto rom = makeSleepLoopRom();
    VC_Console_t* vc = vc_create();
    std::vector<int16_t> out(2 * 2000, 0x55);
    REQUIRE(vc_getAudioSamples(vc, out.data(), 10) == 0);       // not initialized
    REQUIRE(vc_getAudioSamples(nullptr, out.data(), 10) == 0);
    REQUIRE(vc_initialize(vc));
    REQUIRE(vc_loadRomData(vc, rom.data(), rom.size()));
    vc_reset(vc);
    vc_resume(vc);
    vc_runFrame(vc);
    REQUIRE(vc_getAudioSamples(vc, nullptr, 10) == 0);
    REQUIRE(vc_getAudioSamples(vc, out.data(), 0) == 0);
    REQUIRE(vc_getAudioSamples(vc, out.data(), 2000) == CYCLES_PER_FRAME / CYCLES_PER_SAMPLE);
    for (u32 i = 0; i < 2 * CYCLES_PER_FRAME / CYCLES_PER_SAMPLE; i++) {
        REQUIRE(out[i] == 0);
    }
    vc_runFrame(vc);
    vc_reset(vc);
    REQUIRE(vc_getAudioSamples(vc, out.data(), 2000) == 0);
    vc_destroy(vc);

    Console c;
    startConsole(c, rom);
    Memory mem;
    u32 event = 0;
    REQUIRE(c.getAudio().writeRegister(AUDIO_MASTER, 4, 5, mem, event));
    c.run(1000);
    c.reset();
    u32 master = 0;
    REQUIRE(c.getAudio().readRegister(AUDIO_MASTER, 4, master));
    REQUIRE(master == AUDIO_MASTER_MAX);
    REQUIRE(c.getAudio().sampleCount() == 0);
}
