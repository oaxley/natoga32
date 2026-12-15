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
 * @brief	Tests - the MPU through the CPU: register page, lockstep timing, HW_MPU, sleep.t, idle skip (11)
 */

#include <catch2/catch_all.hpp>

#include <vector>

#include "instruction_test.h"
#include "core/cpu/csr.h"
#include "core/mpu/mpu.h"
#include "core/dma/dma.h"
#include "core/cartridge/cartridge.h"
#include "vc/exceptions.h"
#include "vc/events.h"

using namespace vc;
using namespace vc::mpu;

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
constexpr u32 YIELD_T       = 0x0000100B;       // yield.t
constexpr u32 SLEEP_T_A0_A1 = 0x00B5400B;       // sleep.t a0, a1
constexpr u32 NOP           = 0x00000013;       // addi x0, x0, 0

constexpr u32 ENTRY_1 = MMAP_CODE + 0x100;

const u64 MPU_NOP = encodeL(OP_NOP);
const u64 MPU_HALT = encodeL(OP_HALT);

struct MpuCpuTest : InstructionTest
{
    Mpu mpu;

    MpuCpuTest()
    {
        cpu.setMpu(&mpu);
        writeCsr(CSR_MTVEC, TRAP_HANDLER);
    }

    void program(const std::vector<u64>& words)
    {
        for (size_t i = 0; i < words.size(); ++i) {
            mpu.p()[i] = words[i];
        }
    }

    /// run one instruction on thread 0, in M or in U, with x1 = addr and x2 = x2_value
    void run(u32 instr, u32 addr, u32 x2_value = 0, bool user = false)
    {
        reset();
        getCtx().setMode(vc::Mode::M);
        if (user) {
            writeCsr(CSR_MEPC, USER);
            writeCsr(CSR_MSTATUS, 0);
            loadInstruction(MRET);
            execute();
            REQUIRE(getCtx().getMode() == vc::Mode::U);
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

    /// thread 0: sw x2 -> MPU_CTRL (start) at cycle 0, then sleep.t HW_MPU at cycle 1
    void startAndSleep()
    {
        setReg(1, IO_MPU + MPU_CTRL);
        setReg(2, MPU_CTRL_START);
        setReg(10, HW_MPU);
        setReg(11, 0);
        loadInstruction(SW_X2_X1);
        loadInstruction(SLEEP_T_A0_A1);
        loadInstruction(NOP);
        execute(2);
    }
};

} // namespace


TEST_CASE("MPU register page through the CPU, in M and in U (11 3.6, 3.10)", "[mpu][cpu]") {
    MpuCpuTest test;
    const bool user = GENERATE(false, true);
    CAPTURE(user);

    test.run(LW_X3_X1, IO_MPU + MPU_ID, 0, user);
    REQUIRE(test.cause() == 0);
    REQUIRE(test.getReg(3) == MPU_ID_VALUE);

    test.run(SW_X2_X1, IO_MPU + MPU_PC, 0x123, user);
    REQUIRE(test.cause() == 0);
    test.run(LW_X3_X1, IO_MPU + MPU_PC, 0, user);
    REQUIRE(test.getReg(3) == 0x123);

    test.run(SW_X2_X1, IO_MPU + MPU_IN0 + 8, 77, user);
    REQUIRE(test.mpu.reg(REG_IN0 + 2) == 77);

    test.run(SW_X2_X1, IO_MPU + MPU_STATUS, 0, user);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    test.run(SW_X2_X1, IO_MPU + MPU_OUT0, 0, user);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    test.run(LW_X3_X1, IO_MPU + 0x018, 0, user);              // reserved
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    REQUIRE(test.getReg(3) == 0xAAAA);
    test.run(LB_X3_X1, IO_MPU + MPU_ID, 0, user);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    test.run(SB_X2_X1, IO_MPU + MPU_PC, 0, user);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    test.run(LW_X3_X1, IO_MPU + IO_PAGE_SIZE, 0, user);       // page 1 is empty
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
}

TEST_CASE("MPU slot 3 routing: page 0 only, the slots around it fault (11 step 10, 05 3.6)", "[mpu][cpu]") {
    MpuCpuTest test;
    const bool user = GENERATE(false, true);
    CAPTURE(user);

    test.run(LW_X3_X1, IO_MPU + MPU_REGS_END, 0, user);        // first reserved word after the registers
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    test.run(LW_X3_X1, IO_MPU + IO_PAGE_SIZE - 4, 0, user);    // last word of page 0
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    test.run(SW_X2_X1, IO_MPU + IO_PAGE_SIZE + MPU_PC, 5, user);   // page 1: no MPU_PC there
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    REQUIRE(test.mpu.pc() == 0);
    test.run(LW_X3_X1, IO_MPU + IO_SLOT_SIZE - 4, 0, user);    // end of page 1
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);

    // slots 2 (audio) and 4 (memory card) are not built: the MPU does not answer there
    for (u32 slot : { IO_SLOT_AUDIO, IO_SLOT_MEMCARD }) {
        CAPTURE(slot);
        test.run(LW_X3_X1, IO_BASE + slot * IO_SLOT_SIZE, 0, user);
        REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
        test.run(SW_X2_X1, IO_BASE + slot * IO_SLOT_SIZE + MPU_PC, 5, user);
        REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    }
    REQUIRE(test.mpu.pc() == 0);
}

TEST_CASE("No MPU attached: its page faults", "[mpu][cpu]") {
    MpuCpuTest test;
    test.cpu.setMpu(nullptr);
    test.run(LW_X3_X1, IO_MPU + MPU_ID);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
}

TEST_CASE("MPU in lockstep: a start at cycle c runs its first instruction at c + 1 (11 3.1)", "[mpu][cpu]") {
    MpuCpuTest test;
    test.program({ MPU_NOP, MPU_NOP, MPU_HALT });
    test.setReg(1, IO_MPU + MPU_CTRL);
    test.setReg(2, MPU_CTRL_START);
    test.loadInstruction(SW_X2_X1);
    for (int i = 0; i < 8; ++i) {
        test.loadInstruction(NOP);
    }

    test.execute();                                         // cycle 0: start
    REQUIRE(test.mpu.running());
    REQUIRE(test.mpu.cycles() == 0);
    test.execute();                                         // cycle 1: first MPU instruction
    REQUIRE(test.mpu.cycles() == 1);
    test.execute(2);                                        // cycles 2, 3: nop, halt
    REQUIRE_FALSE(test.mpu.running());
    REQUIRE(test.mpu.errorCode() == MPU_ERR_OK);
    REQUIRE(test.mpu.cycles() == 3);
}

TEST_CASE("A CPU store at cycle c is seen by the MPU instruction of cycle c (11 3.1)", "[mpu][cpu]") {
    MpuCpuTest test;

    SECTION("mailbox") {
        // MPU: out0 = in0 at cycle 1, halt. CPU: start at 0, in0 = 42 at 1
        test.program({ encodeR(OP_MOV, REG_OUT0, REG_IN0), MPU_HALT });
        test.setReg(1, IO_MPU + MPU_CTRL);
        test.setReg(2, MPU_CTRL_START);
        test.setReg(4, IO_MPU + MPU_IN0);
        test.setReg(5, 42);
        test.loadInstruction(SW_X2_X1);
        test.loadInstruction(0x00522023);                   // sw x5, 0(x4)
        test.loadInstruction(NOP);
        test.execute(3);
        REQUIRE_FALSE(test.mpu.running());
        REQUIRE(test.mpu.reg(REG_OUT0) == 42);
    }

    SECTION("doorbell") {
        // MPU: wait (cycle 1, not rung), the doorbell at cycle 2 ends it, halt at 3
        test.program({ encodeL(OP_WAIT), MPU_HALT });
        test.setReg(1, IO_MPU + MPU_CTRL);
        test.setReg(2, MPU_CTRL_START);
        test.setReg(5, MPU_CTRL_DOORBELL);
        test.loadInstruction(SW_X2_X1);
        test.loadInstruction(NOP);
        test.loadInstruction(0x0050A023);                   // sw x5, 0(x1)
        test.loadInstruction(NOP);
        test.loadInstruction(NOP);
        test.execute(2);
        REQUIRE(test.mpu.waiting());
        test.execute();
        REQUIRE_FALSE(test.mpu.waiting());
        REQUIRE(test.mpu.running());
        test.execute();
        REQUIRE_FALSE(test.mpu.running());
        REQUIRE(test.mpu.cycles() == 3);
    }

    SECTION("stop: takes effect before the MPU instruction of its cycle") {
        test.program({ MPU_NOP, MPU_NOP, MPU_NOP, MPU_HALT });
        test.setReg(1, IO_MPU + MPU_CTRL);
        test.setReg(2, MPU_CTRL_START);
        test.setReg(5, MPU_CTRL_STOP);
        test.loadInstruction(SW_X2_X1);
        test.loadInstruction(NOP);
        test.loadInstruction(0x0050A023);                   // sw x5, 0(x1)
        test.execute(3);
        REQUIRE_FALSE(test.mpu.running());
        REQUIRE(test.mpu.errorCode() == MPU_ERR_STOPPED);
        REQUIRE(test.mpu.errorPc() == 1);                   // only the nop of cycle 1 ran
    }
}

TEST_CASE("HW_MPU at the halt wakes the sleeper at its cycle (11 3.7)", "[mpu][cpu][threads]") {
    MpuCpuTest test;
    test.program({ MPU_NOP, MPU_NOP, MPU_NOP, MPU_NOP, MPU_NOP, MPU_HALT });   // halt at cycle 6
    test.startAndSleep();
    REQUIRE(test.getCtx(0).getState() == ThreadState::Sleeping);
    REQUIRE(test.cpu.getState() == CPUState::Idle);

    const bool skip = GENERATE(false, true);
    CAPTURE(skip);
    if (skip) {
        REQUIRE(test.cpu.skipIdle(1'000'000) == 5);
    } else {
        for (int i = 0; i < 100 && test.cpu.getState() == CPUState::Idle; ++i) {
            test.execute();
        }
    }
    REQUIRE(test.cpu.getTotalCycles() == 7);
    REQUIRE(test.mpu.cycles() == 6);
    REQUIRE_FALSE(test.mpu.running());
    REQUIRE(test.getCtx(0).getState() == ThreadState::Running);
}

TEST_CASE("A store to MPU_CTRL that raises HW_MPU wakes its waiters at once (11 3.7)", "[mpu][cpu][threads]") {
    MpuCpuTest test;
    // thread 1 sleeps on HW_MPU (waitkey set directly); thread 0 then stores a refused start
    test.setReg(3, ENTRY_1);
    test.loadInstruction(NEW_T_X2_X3);
    test.loadInstruction(SW_X2_X1);
    test.loadInstruction(NOP, 0x100, 1);
    test.execute();
    test.getCtx(1).sleep(test.cpu.getTotalCycles(), HW_MPU, 0);
    test.setReg(1, IO_MPU + MPU_CTRL);
    test.setReg(2, MPU_CTRL_START | 0x10);
    test.execute();
    REQUIRE(test.mpu.errorCode() == MPU_ERR_CTRL);
    REQUIRE(test.getCtx(1).getState() == ThreadState::Ready);
}

TEST_CASE("sleep.t HW_MPU: done when not running or a signal is pending (11 3.7, 03 3.6)", "[mpu][cpu][threads]") {
    MpuCpuTest test;
    // thread 1 runs NOPs; thread 0 sleeps on HW_MPU
    test.setReg(3, ENTRY_1);
    test.loadInstruction(NEW_T_X2_X3);
    test.loadInstruction(SLEEP_T_A0_A1);
    test.loadInstruction(NOP);
    test.loadInstruction(NOP, 0x100, 1);
    test.loadInstruction(YIELD_T, 0x100, 1);
    test.execute();
    test.setReg(10, HW_MPU);
    test.setReg(11, 0);

    SECTION("routine already halted: acts as yield.t") {
        test.execute();
        REQUIRE(test.getCtx(0).getState() == ThreadState::Ready);
        REQUIRE(test.cpu.getCurrentThreadID() == 1);
    }

    SECTION("still running: sleeps") {
        test.program({ encodeL(OP_JMP, 0, 0, 0, 0) });
        bool event = false;
        REQUIRE(test.mpu.writeRegister(MPU_CTRL, 4, MPU_CTRL_START, event));
        test.execute();
        REQUIRE(test.getCtx(0).getState() == ThreadState::Sleeping);
        REQUIRE(test.getCtx(0).getWaitKey() == HW_MPU);
    }

    SECTION("running with a signal pending: does not sleep") {
        test.program({ encodeL(OP_SIGNAL), encodeL(OP_JMP, 0, 0, 1, 1) });
        bool event = false;
        REQUIRE(test.mpu.writeRegister(MPU_CTRL, 4, MPU_CTRL_START, event));
        test.mpu.step();
        REQUIRE(test.mpu.step());                           // signal
        REQUIRE(test.mpu.running());
        test.execute();
        REQUIRE(test.getCtx(0).getState() == ThreadState::Ready);
    }

    SECTION("no MPU attached: HW_MPU sleeps as before") {
        test.cpu.setMpu(nullptr);
        test.execute();
        REQUIRE(test.getCtx(0).getState() == ThreadState::Sleeping);
    }
}

TEST_CASE("Idle skip: a 100,000-cycle routine raises HW_MPU at the same cycle (11 5)", "[mpu][cpu][idle]") {
    // MPU: do 100,000 { nop }; signal; halt. The sleeper wakes at the signal
    const std::vector<u64> prog = { encodeL(OP_DO, 0, 0, 2, 100'000), MPU_NOP, encodeL(OP_SIGNAL), MPU_HALT };
    MpuCpuTest fast;
    MpuCpuTest slow;
    fast.program(prog);
    slow.program(prog);
    fast.startAndSleep();
    slow.startAndSleep();

    for (int i = 0; i < 10 && fast.cpu.getState() == CPUState::Idle; ++i) {
        REQUIRE(fast.cpu.skipIdle(1'000'000) > 0);
    }
    for (int i = 0; i < 200'000 && slow.cpu.getState() == CPUState::Idle; ++i) {
        slow.execute();
    }
    REQUIRE(fast.cpu.getTotalCycles() == slow.cpu.getTotalCycles());
    REQUIRE(fast.mpu.cycles() == slow.mpu.cycles());
    REQUIRE(fast.mpu.cycles() == 100'002);                  // do + 100,000 passes + signal
    REQUIRE(fast.mpu.signalPending());
    REQUIRE(fast.getCtx(0).getState() == ThreadState::Running);
}

TEST_CASE("Idle skip with the MPU waiting: the skip is not cut, the cycles keep counting", "[mpu][cpu][idle]") {
    MpuCpuTest test;
    test.program({ encodeL(OP_WAIT), MPU_HALT });
    test.startAndSleep();
    REQUIRE(test.cpu.getState() == CPUState::Idle);
    REQUIRE(test.cpu.skipIdle(50'000) == 50'000);
    REQUIRE(test.mpu.waiting());
    REQUIRE(test.mpu.cycles() == 50'001);
    REQUIRE(test.cpu.getTotalCycles() == 50'002);
}


namespace
{

// the CPU with both the DMA and the MPU, channel 2 wired (11 3.9)
struct DmaMpuCpuTest : MpuCpuTest
{
    Dma dma;

    DmaMpuCpuTest()
    {
        cpu.setDma(&dma);
        sched.setDma(&dma);
        dma.setMpu(&mpu);
    }

    // CPU program: fill DMA channel 2 (x1 = DMA2 group base), then start it at the last store
    void dmaStart(u32 src, u32 src_offset, u32 dst, u32 len, u32 ctl)
    {
        const u32 group = IO_DMA + DMA_CH_BASE + DMA_CH_MPU * DMA_CH_SIZE;
        bool ok = true;
        u32 event = 0;
        const DmaStart none{ vc::Mode::M, vc::Mode::M, 0, 0, mem, cart };
        ok &= dma.writeRegister(group - IO_DMA + DMA_SRC, 4, src, none, event);
        ok &= dma.writeRegister(group - IO_DMA + DMA_SRC_OFFSET, 4, src_offset, none, event);
        ok &= dma.writeRegister(group - IO_DMA + DMA_DST, 4, dst, none, event);
        ok &= dma.writeRegister(group - IO_DMA + DMA_LEN, 4, len, none, event);
        REQUIRE(ok);
        setReg(6, group + DMA_CTL);
        setReg(7, ctl);
        loadInstruction(0x00732023);                        // sw x7, 0(x6)
    }

    Cartridge cart;
};

} // namespace


TEST_CASE("DMA into X ends before the MPU instruction of its end cycle (11 3.9)", "[mpu][cpu][dma]") {
    DmaMpuCpuTest test;
    // MPU: i0 = X[0] at every cycle of the test (a run of loads)
    test.program(std::vector<u64>(100, encodeL(OP_LOAD_X, REG_I0, 0, 0, 0)));
    bool event = false;
    REQUIRE(test.mpu.writeRegister(MPU_CTRL, 4, MPU_CTRL_START, event));
    test.mem.write32(MMAP_HEAP, 0xCAFE'F00D);

    // cycle 0: the start, 4 bytes end at 1 + 4 + 1 = 6
    test.dmaStart(MMAP_HEAP, MPU_DEV_X, 0, 4, DMA_CTL_START | DMA_CTL_DIR);
    for (int i = 0; i < 16; ++i) {
        test.loadInstruction(NOP);
    }
    test.execute();
    REQUIRE(test.dma.isBusy(DMA_CH_MPU));
    const u64 end = test.dma.endCycle(DMA_CH_MPU);
    REQUIRE(end == 6);
    while (test.cpu.getTotalCycles() < end) {
        test.execute();
        REQUIRE(test.mpu.x()[0] == 0);
    }
    REQUIRE(test.mpu.reg(REG_I0) == 0);
    // cycle `end`: the DMA end comes first, the MPU loads the new word at the same cycle
    test.execute();
    REQUIRE(test.mpu.x()[0] == 0xCAFE'F00D);
    REQUIRE(test.mpu.reg(REG_I0) == 0xCAFE'F00D);
}

TEST_CASE("DMA from Y reads the source at its start, after the MPU instruction of the cycle before (11 3.9)", "[mpu][cpu][dma]") {
    DmaMpuCpuTest test;
    // MPU: Y[0] = 1, 2, 3, ... one store per cycle (i0 = i0 + 1; store_y i0 -> 0)
    test.program({ encodeL(OP_ADDI, REG_I0, REG_I0, 0, 1), encodeL(OP_STORE_Y, REG_I0, 0, 0, 0), encodeL(OP_JMP, 0, 0, 0, 0) });
    bool event = false;
    REQUIRE(test.mpu.writeRegister(MPU_CTRL, 4, MPU_CTRL_START, event));
    for (int i = 0; i < 5; ++i) {
        test.loadInstruction(NOP);
    }
    test.dmaStart(0, MPU_DEV_Y, MMAP_HEAP, 4, DMA_CTL_START);
    for (int i = 0; i < 16; ++i) {
        test.loadInstruction(NOP);
    }
    // cycles 0-4: NOPs; the MPU runs cycles 1-4 (addi, store 1, jmp, addi). Cycle 5: the start reads Y[0]
    test.execute(5);
    const u32 at_start = test.mpu.y()[0];
    test.execute();                                         // the start; the MPU stores after it
    REQUIRE(test.dma.isBusy(DMA_CH_MPU));
    REQUIRE(test.mpu.y()[0] != at_start);
    test.execute(8);
    REQUIRE_FALSE(test.dma.isBusy(DMA_CH_MPU));
    REQUIRE(test.mem.read32(MMAP_HEAP) == at_start);
}
