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
 * @brief	Tests - the DMA through the CPU: register page, rights, end event, idle skip, sleep.t (08)
 */

#include <catch2/catch_all.hpp>

#include "instruction_test.h"
#include "core/cpu/csr.h"
#include "core/dma/dma.h"
#include "core/cartridge/cartridge.h"
#include "cartridge_builder.h"
#include "vc/exceptions.h"
#include "vc/events.h"

using namespace vc;

namespace
{

constexpr u32 TRAP_HANDLER = 0x0000'0200;
constexpr u32 USER = MMAP_CODE + 0x400;

constexpr u32 LW_X3_X1      = 0x0000A183;       // lw x3, 0(x1)
constexpr u32 LB_X3_X1      = 0x00008183;       // lb x3, 0(x1)
constexpr u32 SW_X2_X1      = 0x0020A023;       // sw x2, 0(x1)
constexpr u32 SB_X2_X1      = 0x00208023;       // sb x2, 0(x1)
constexpr u32 MRET          = 0x3020'0073;
constexpr u32 NEW_T_X2_X3   = 0x0001810B;       // new.t x2, x3
constexpr u32 NEW_T_X2_X4   = 0x0002010B;       // new.t x2, x4
constexpr u32 NEW_T_X2_X5   = 0x0002810B;       // new.t x2, x5
constexpr u32 YIELD_T       = 0x0000100B;       // yield.t
constexpr u32 SLEEP_T_A0_A1 = 0x00B5400B;       // sleep.t a0, a1
constexpr u32 NOP           = 0x00000013;       // addi x0, x0, 0

constexpr u32 ENTRY_1 = MMAP_CODE + 0x100;
constexpr u32 ENTRY_2 = MMAP_CODE + 0x200;
constexpr u32 ENTRY_3 = MMAP_CODE + 0x300;

constexpr u32 SRC = MMAP_HEAP;
constexpr u32 DST = MMAP_HEAP + 0x1'0000;

u32 reg(u32 channel, u32 r)
{
    return IO_DMA + DMA_CH_BASE + channel * DMA_CH_SIZE + r;
}

struct DmaCpuTest : InstructionTest
{
    Dma dma;
    Cartridge no_cart;
    Cartridge cart;                                     // asset id 1: 0x1000 bytes

    DmaCpuTest()
    {
        cpu.setDma(&dma);
        sched.setDma(&dma);
        test::CartBuilder builder;
        builder.chunks.push_back({ "TILS", std::vector<u8>(0x1000, 0x3C), 0 });
        cart.insert(builder.build());
        cart.check();
        writeCsr(CSR_MTVEC, TRAP_HANDLER);
    }

    /// run one instruction on thread 0, in M or in U, with x1 = addr and x2 = x2_value
    void run(u32 instr, u32 addr, u32 x2_value = 0, bool user = false)
    {
        reset();
        getCtx().setMode(Mode::M);
        if (user) {
            writeCsr(CSR_MEPC, USER);
            writeCsr(CSR_MSTATUS, 0);
            loadInstruction(MRET);
            execute();
            REQUIRE(getCtx().getMode() == Mode::U);
            mem.write32(USER, instr);
        } else {
            loadInstruction(instr);
        }
        setReg(1, addr);
        setReg(2, x2_value);
        setReg(3, 0xAAAA);
        writeCsr(CSR_MCAUSE, 0);
        execute();
    }
    u32 cause() { return readCsr(CSR_MCAUSE); }

    /// fill channel 3 with a copy of `len` bytes from SRC to `dst` (registers set by the debug path)
    void fill(u32 dst, u32 len)
    {
        u32 event = 0;
        const DmaStart none{ Mode::M, Mode::M, 0, 0, mem, no_cart };
        REQUIRE(dma.writeRegister(reg(3, DMA_SRC) - IO_DMA, 4, SRC, none, event));
        REQUIRE(dma.writeRegister(reg(3, DMA_DST) - IO_DMA, 4, dst, none, event));
        REQUIRE(dma.writeRegister(reg(3, DMA_LEN) - IO_DMA, 4, len, none, event));
        for (u32 i = 0; i < len; ++i) {
            mem.write8(SRC + i, static_cast<u8>(0x40 + i));
        }
    }
};

} // namespace


TEST_CASE("DMA register page through the CPU, in M and in U (08 3.2)", "[dma][cpu]") {
    DmaCpuTest test;
    const bool user = GENERATE(false, true);
    CAPTURE(user);

    test.run(LW_X3_X1, IO_DMA + DMA_ID, 0, user);
    REQUIRE(test.cause() == 0);
    REQUIRE(test.getReg(3) == DMA_ID_VALUE);

    test.run(SW_X2_X1, reg(2, DMA_LEN), 0x1234, user);
    REQUIRE(test.cause() == 0);
    test.run(LW_X3_X1, reg(2, DMA_LEN), 0, user);
    REQUIRE(test.getReg(3) == 0x1234);

    test.run(SW_X2_X1, IO_DMA + DMA_ID, 0, user);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    test.run(SW_X2_X1, reg(0, DMA_STATUS), 0, user);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    test.run(LW_X3_X1, reg(1, 0x18), 0, user);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    REQUIRE(test.getReg(3) == 0xAAAA);
    test.run(LB_X3_X1, IO_DMA + DMA_ID, 0, user);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    test.run(SB_X2_X1, reg(0, DMA_LEN), 0, user);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    test.run(LW_X3_X1, IO_DMA + IO_PAGE_SIZE, 0, user);       // page 1 is empty
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
}

TEST_CASE("DMA start through the CPU: rights of the effective mode and timing (08 3.3, 3.5)", "[dma][cpu]") {
    DmaCpuTest test;

    SECTION("M: ROM RAM is a destination, the transfer ends at start + 4 + ceil(LEN / 4)") {
        test.fill(MMAP_ROM_RAM + 0x100, 6);
        test.run(SW_X2_X1, reg(3, DMA_CTL), DMA_CTL_START);
        REQUIRE(test.cause() == 0);
        REQUIRE(test.dma.isBusy(3));
        const u64 start = test.cpu.getTotalCycles();
        REQUIRE(test.dma.endCycle(3) == start + DMA_SETUP_CYCLES + 2);
    }

    SECTION("U: ROM RAM is refused, the store itself does not trap") {
        test.fill(MMAP_ROM_RAM + 0x100, 6);
        test.run(SW_X2_X1, reg(3, DMA_CTL), DMA_CTL_START, true);
        REQUIRE(test.cause() == 0);
        REQUIRE_FALSE(test.dma.isBusy(3));
        REQUIRE(test.dma.errorCode(3) == DMA_ERR_DST);
    }

    SECTION("M with MPRV = 1 and MPP = U: U rights") {
        test.fill(MMAP_ROM_RAM + 0x100, 6);
        test.reset();
        test.getCtx().setMode(Mode::M);
        test.writeCsr(CSR_MSTATUS, MSTATUS_MPRV);        // MPP = U
        test.loadInstruction(SW_X2_X1);
        test.setReg(1, reg(3, DMA_CTL));
        test.setReg(2, DMA_CTL_START);
        test.execute();
        REQUIRE(test.cause() == 0);
        REQUIRE(test.dma.errorCode(3) == DMA_ERR_DST);
    }

    SECTION("U: channel 1 is refused by the mode of the thread; M with MPRV = 1 may use it") {
        test.run(SW_X2_X1, reg(1, DMA_CTL), DMA_CTL_START, true);
        REQUIRE(test.dma.errorCode(1) == DMA_ERR_MODE);

        test.reset();
        test.getCtx().setMode(Mode::M);
        test.writeCsr(CSR_MSTATUS, MSTATUS_MPRV);
        test.loadInstruction(SW_X2_X1);
        test.setReg(1, reg(1, DMA_CTL));
        test.setReg(2, DMA_CTL_START);
        test.execute();
        REQUIRE(test.dma.errorCode(1) == DMA_ERR_NO_DEVICE);         // past check 1b
    }

    SECTION("no DMA attached: the page faults") {
        test.cpu.setDma(nullptr);
        test.sched.setDma(nullptr);
        test.run(LW_X3_X1, IO_DMA + DMA_ID);
        REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    }
}

TEST_CASE("DMA end: written before the instruction of its cycle, waiters woken (08 3.6)", "[dma][cpu]") {
    DmaCpuTest test;

    // thread 0: start channel 3 (4 bytes, ends 5 cycles later), then sleep.t HW_DMA3 / another event
    // (HW_VBLANK: sleep.t on an idle channel does not sleep, 08 3.10, and channels 1-2 cannot be busy yet)
    const u32 key = GENERATE(HW_DMA3, HW_VBLANK);
    CAPTURE(key);
    test.fill(DST, 4);
    test.setReg(1, reg(3, DMA_CTL));
    test.setReg(2, DMA_CTL_START);
    test.setReg(10, key);
    test.setReg(11, 0);
    test.loadInstruction(SW_X2_X1);
    test.loadInstruction(SLEEP_T_A0_A1);
    test.execute(2);
    REQUIRE(test.cpu.getState() == CPUState::Idle);
    const u64 end = test.dma.endCycle(3);
    REQUIRE(end == 1 + DMA_SETUP_CYCLES + 1);

    while (test.cpu.getTotalCycles() < end) {
        REQUIRE(test.mem.read32(DST) == 0);
        test.execute();
    }
    REQUIRE(test.mem.read32(DST) == 0);                     // the cycle has come, not its tick yet
    test.execute();
    REQUIRE(test.mem.read32(DST) == 0x4342'4140);
    REQUIRE_FALSE(test.dma.isBusy(3));
    if (key == HW_DMA3) {
        REQUIRE(test.getCtx(0).getState() == ThreadState::Running);
    } else {
        REQUIRE(test.getCtx(0).getState() == ThreadState::Sleeping);
        REQUIRE(test.cpu.getState() == CPUState::Idle);
    }
}

// thread 1 sleeps on `waitkey` while channel 3 runs a long copy; thread 0 then stores `x2` to `addr`
// (sleep.t needs a busy channel to sleep, so the waitkey is set on the thread directly)
static void storeWithWaiter(DmaCpuTest& test, u32 waitkey, u32 addr, u32 x2)
{
    test.fill(DST, 0x1000);
    const DmaStart start{ Mode::M, Mode::M, 0, 0, test.mem, test.no_cart };
    u32 event = 0;
    REQUIRE(test.dma.writeRegister(DMA_CH_BASE + 3 * DMA_CH_SIZE + DMA_CTL, 4, DMA_CTL_START, start, event));

    test.setReg(3, ENTRY_1);
    test.loadInstruction(NEW_T_X2_X3);
    test.loadInstruction(YIELD_T);
    test.loadInstruction(SW_X2_X1);
    test.loadInstruction(SLEEP_T_A0_A1, 0x100, 1);
    test.execute(2);
    REQUIRE(test.cpu.getCurrentThreadID() == 1);
    test.setReg(10, HW_DMA3, 1);
    test.execute();
    REQUIRE(test.getCtx(1).getState() == ThreadState::Sleeping);
    test.getCtx(1).sleep(test.cpu.getTotalCycles(), waitkey, 0);

    test.setReg(1, addr);
    test.setReg(2, x2);
    test.execute();
}

TEST_CASE("A refused start raises HW_DMAn at once, except code 1 (08 3.3)", "[dma][cpu]") {
    DmaCpuTest test;

    SECTION("code 1 (busy): no event, the waiter of the running copy sleeps on") {
        storeWithWaiter(test, HW_DMA3, reg(3, DMA_CTL), DMA_CTL_START);
        REQUIRE(test.dma.errorCode(3) == DMA_ERR_BUSY);
        REQUIRE(test.dma.isBusy(3));
        REQUIRE(test.getCtx(1).getState() == ThreadState::Sleeping);
    }

    SECTION("another code (2, zero length): the store raises the event") {
        storeWithWaiter(test, HW_DMA0, reg(0, DMA_CTL), DMA_CTL_START);
        REQUIRE(test.dma.errorCode(0) == DMA_ERR_ZERO_LEN);
        REQUIRE(test.getCtx(1).getState() == ThreadState::Ready);
    }
}

TEST_CASE("The idle skip stops at a DMA end (08 3.5)", "[dma][cpu][idle]") {
    DmaCpuTest test;

    test.fill(DST, 0x100);
    test.setReg(1, reg(3, DMA_CTL));
    test.setReg(2, DMA_CTL_START);
    test.setReg(10, HW_DMA3);
    test.setReg(11, 0);
    test.loadInstruction(SW_X2_X1);
    test.loadInstruction(SLEEP_T_A0_A1);
    test.execute(2);
    REQUIRE(test.cpu.getState() == CPUState::Idle);
    const u64 end = test.dma.endCycle(3);

    const u64 skipped = test.cpu.skipIdle(1'000'000);
    REQUIRE(test.cpu.getTotalCycles() == end);
    REQUIRE(skipped == end - 2);
    REQUIRE(test.cpu.getState() == CPUState::Idle);

    // the next call applies the end and leaves Idle at once, without skipping
    REQUIRE(test.cpu.skipIdle(1'000'000) == 0);
    REQUIRE(test.cpu.getState() == CPUState::Running);
    REQUIRE(test.mem.read8(DST + 0xFF) == static_cast<u8>(0x40 + 0xFF));
}

TEST_CASE("sleep.t on a finished DMA transfer acts as yield.t (08 3.10, 03 3.6)", "[dma][cpu][threads]") {
    DmaCpuTest test;

    // thread 1 runs NOPs; thread 0 sleeps on HW_DMA3
    test.setReg(3, ENTRY_1);
    test.loadInstruction(NEW_T_X2_X3);
    test.loadInstruction(SLEEP_T_A0_A1);
    test.loadInstruction(NOP);
    test.loadInstruction(NOP, 0x100, 1);
    test.loadInstruction(YIELD_T, 0x100, 1);
    test.execute();
    test.setReg(10, HW_DMA3);
    test.setReg(11, 0);
    const u32 sleep_pc = test.getPC();

    SECTION("channel not busy: no sleep, the other thread runs first, then it continues") {
        test.execute();
        REQUIRE(test.getCtx(0).getState() == ThreadState::Ready);
        REQUIRE(test.getCtx(0).getWaitKey() == 0);
        REQUIRE(test.cpu.getCurrentThreadID() == 1);
        REQUIRE(test.getPC(0) == sleep_pc + 4);
        test.execute(2);                                    // NOP, yield.t
        REQUIRE(test.cpu.getCurrentThreadID() == 0);
        REQUIRE(test.getCtx(0).getState() == ThreadState::Running);
    }

    SECTION("with a cycle count too: no sleep either") {
        test.setReg(11, 1000);
        test.execute();
        REQUIRE(test.getCtx(0).getState() == ThreadState::Ready);
        REQUIRE(test.getCtx(0).getSleepUntil() == 0);
    }

    SECTION("channel busy: sleeps until the end") {
        test.fill(DST, 4);
        const DmaStart start{ Mode::M, Mode::M, 0, test.cpu.getTotalCycles(), test.mem, test.no_cart };
        u32 event = 0;
        REQUIRE(test.dma.writeRegister(DMA_CH_BASE + 3 * DMA_CH_SIZE + DMA_CTL, 4, DMA_CTL_START, start, event));
        REQUIRE(test.dma.isBusy(3));
        test.execute();
        REQUIRE(test.getCtx(0).getState() == ThreadState::Sleeping);
        REQUIRE(test.getCtx(0).getWaitKey() == HW_DMA3);
    }

    SECTION("a recurring event always sleeps") {
        test.setReg(10, HW_VBLANK);
        test.execute();
        REQUIRE(test.getCtx(0).getState() == ThreadState::Sleeping);
    }

    SECTION("no DMA attached: HW_DMAn sleeps as before") {
        test.cpu.setDma(nullptr);
        test.sched.setDma(nullptr);
        test.execute();
        REQUIRE(test.getCtx(0).getState() == ThreadState::Sleeping);
    }
}

TEST_CASE("Lost wake-up: sleep.t after a copy ended does not sleep (08 3.10, 5)", "[dma][cpu][threads]") {
    DmaCpuTest test;

    // thread 0: start a 4-byte copy (ends 5 cycles after the start), run past its end, then sleep.t HW_DMA3
    test.fill(DST, 4);
    test.setReg(3, ENTRY_1);
    test.setReg(1, reg(3, DMA_CTL));
    test.setReg(2, DMA_CTL_START);
    test.setReg(10, HW_DMA3);
    test.setReg(11, 0);
    test.loadInstruction(NEW_T_X2_X3);
    test.loadInstruction(SW_X2_X1);
    for (int i = 0; i < 8; ++i) {
        test.loadInstruction(NOP);
    }
    test.loadInstruction(SLEEP_T_A0_A1);
    test.loadInstruction(NOP);
    test.loadInstruction(NOP, 0x100, 1);
    test.loadInstruction(YIELD_T, 0x100, 1);

    test.execute(2);
    REQUIRE(test.dma.isBusy(3));
    test.execute(8);
    REQUIRE_FALSE(test.dma.isBusy(3));                      // ended while nobody slept on HW_DMA3
    REQUIRE(test.mem.read32(DST) == 0x4342'4140);

    const u32 sleep_pc = test.getPC();
    test.execute();                                         // sleep.t: acts as yield.t
    REQUIRE(test.getCtx(0).getState() == ThreadState::Ready);
    REQUIRE(test.cpu.getCurrentThreadID() == 1);
    test.execute(2);                                        // thread 1: NOP, yield.t
    REQUIRE(test.cpu.getCurrentThreadID() == 0);
    REQUIRE(test.getPC(0) == sleep_pc + 4);
}

TEST_CASE("sleep.t on a finished copy checks the canary before it yields (08 3.10)", "[dma][cpu][threads][canary]") {
    DmaCpuTest test;

    test.setReg(3, ENTRY_1);
    test.loadInstruction(NEW_T_X2_X3);
    test.loadInstruction(SLEEP_T_A0_A1);
    test.loadInstruction(NOP, 0x100, 1);
    test.execute();
    test.setReg(10, HW_DMA3);
    test.setReg(11, 0);
    test.mem.write32(STACK_BOTTOM(0), 0);                   // break the canary of thread 0
    test.execute();

    REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_THREAD_STACK_OVERFLOW_ERROR);
    REQUIRE(test.cpu.getCurrentThreadID() == 0);
    REQUIRE(test.getPC(0) == TRAP_HANDLER);
    REQUIRE(test.getCtx(1).getState() == ThreadState::Dead);
}

TEST_CASE("Two channels ending on the same cycle wake only their own waiters (08 3.6)", "[dma][cpu][threads]") {
    DmaCpuTest test;
    test.cpu.setCartridge(&test.cart);

    // thread 0 starts threads 1, 2, 3 and runs NOPs; they wait on HW_DMA3, HW_DMA0 and HW_DMA1
    test.setReg(3, ENTRY_1);
    test.setReg(4, ENTRY_2);
    test.setReg(5, ENTRY_3);
    test.loadInstruction(NEW_T_X2_X3);
    test.loadInstruction(NEW_T_X2_X4);
    test.loadInstruction(NEW_T_X2_X5);
    for (int i = 0; i < 32; ++i) {
        test.loadInstruction(NOP);
    }
    test.execute(3);
    test.getCtx(1).sleep(test.cpu.getTotalCycles(), HW_DMA3, 0);
    test.getCtx(2).sleep(test.cpu.getTotalCycles(), HW_DMA0, 0);
    test.getCtx(3).sleep(test.cpu.getTotalCycles(), HW_DMA1, 0);

    // channel 3: 16 bytes heap -> DST; channel 0: 16 bytes of asset 1 -> DST + 0x100; same start, same end
    test.fill(DST, 16);
    const DmaStart start{ Mode::M, Mode::M, 0, test.cpu.getTotalCycles(), test.mem, test.cart };
    u32 event = 0;
    REQUIRE(test.dma.writeRegister(DMA_CH_BASE + DMA_SRC, 4, 1, start, event));
    REQUIRE(test.dma.writeRegister(DMA_CH_BASE + DMA_DST, 4, DST + 0x100, start, event));
    REQUIRE(test.dma.writeRegister(DMA_CH_BASE + DMA_LEN, 4, 16, start, event));
    REQUIRE(test.dma.writeRegister(DMA_CH_BASE + DMA_CTL, 4, DMA_CTL_START, start, event));
    REQUIRE(test.dma.writeRegister(DMA_CH_BASE + 3 * DMA_CH_SIZE + DMA_CTL, 4, DMA_CTL_START, start, event));
    const u64 end = test.dma.endCycle(3);
    REQUIRE(test.dma.endCycle(0) == end);

    while (test.cpu.getTotalCycles() < end) {
        REQUIRE(test.getCtx(1).getState() == ThreadState::Sleeping);
        REQUIRE(test.getCtx(2).getState() == ThreadState::Sleeping);
        test.execute();
    }
    test.execute();                                         // the tick of the end cycle
    REQUIRE(test.getCtx(1).getState() == ThreadState::Ready);
    REQUIRE(test.getCtx(2).getState() == ThreadState::Ready);
    REQUIRE(test.getCtx(3).getState() == ThreadState::Sleeping);   // another channel's end does not wake it
    REQUIRE(test.mem.read8(DST + 0x100) == 0x3C);
    REQUIRE(test.mem.read8(DST + 15) == 0x4F);
}
