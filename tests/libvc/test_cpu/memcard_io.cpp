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
 * @brief	Tests - the memory card through the CPU: register rights, end event, idle skip, sleep.t (13)
 */

#include <catch2/catch_all.hpp>

#include <algorithm>
#include <vector>

#include "instruction_test.h"
#include "core/cpu/csr.h"
#include "core/memcard/memcard.h"
#include "core/memcard/format.h"
#include "core/dma/dma.h"
#include "core/cartridge/cartridge.h"
#include "vc/exceptions.h"
#include "vc/events.h"

using namespace vc;

namespace
{

constexpr u32 TRAP_HANDLER = 0x0000'0200;
constexpr u32 USER = MMAP_CODE + 0x400;

constexpr u32 LW_X3_X1      = 0x0000A183;       // lw x3, 0(x1)
constexpr u32 SW_X2_X1      = 0x0020A023;       // sw x2, 0(x1)
constexpr u32 MRET          = 0x3020'0073;
constexpr u32 NEW_T_X2_X3   = 0x0001810B;       // new.t x2, x3
constexpr u32 YIELD_T       = 0x0000100B;       // yield.t
constexpr u32 SLEEP_T_A0_A1 = 0x00B5400B;       // sleep.t a0, a1
constexpr u32 NOP           = 0x00000013;       // addi x0, x0, 0

constexpr u32 ENTRY_1 = MMAP_CODE + 0x100;

constexpr u32 PAGE1 = IO_MEMCARD + IO_PAGE_SIZE;

struct MemcardCpuTest : InstructionTest
{
    Memcard card;

    MemcardCpuTest()
    {
        sched.setMemcard(&card);
        cpu.setMemcard(&card);
        std::vector<u8> img(16 * 1024 * 1024);
        REQUIRE(formatMemcardImage(img, 0x1234, "CPU TEST", 0));
        REQUIRE(card.queueInsert(img.data(), img.size(), false));
        card.reset();
        bool event = false;
        REQUIRE(card.writeRegister(IO_PAGE_SIZE + MC_COMMAND, 4, MC_CMD_ACK, Mode::M, 0, event));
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
        writeCsr(CSR_MTVAL, 0);
        execute();
    }
    u32 cause() { return readCsr(CSR_MCAUSE); }
};

} // namespace


TEST_CASE("Memory card page 1 from U faults (13 3.2)", "[memcard][cpu]") {
    MemcardCpuTest test;

    test.run(LW_X3_X1, PAGE1 + MC_STATUS, 0, true);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    REQUIRE(test.readCsr(CSR_MTVAL) == PAGE1 + MC_STATUS);
    REQUIRE(test.getReg(3) == 0xAAAA);

    test.run(SW_X2_X1, PAGE1 + MC_COMMAND, MC_CMD_READ, true);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    REQUIRE(test.readCsr(CSR_MTVAL) == PAGE1 + MC_COMMAND);
    REQUIRE_FALSE(test.card.isBusy());

    // the same from M works
    test.run(LW_X3_X1, PAGE1 + MC_STATUS);
    REQUIRE(test.cause() == 0);
    REQUIRE(test.getReg(3) == MC_STATUS_PRESENT);
}

TEST_CASE("Memory card page 0 MC_ID from U loads (13 3.2)", "[memcard][cpu]") {
    MemcardCpuTest test;
    const bool user = GENERATE(false, true);
    CAPTURE(user);

    test.run(LW_X3_X1, IO_MEMCARD + MC_ID, 0, user);
    REQUIRE(test.cause() == 0);
    REQUIRE(test.getReg(3) == MC_ID_VALUE);
}

TEST_CASE("Memory card page 1 under MPRV with MPP = U faults (13 3.2)", "[memcard][cpu]") {
    MemcardCpuTest test;

    test.reset();
    test.getCtx().setMode(Mode::M);
    test.writeCsr(CSR_MSTATUS, MSTATUS_MPRV);            // MPP = U
    test.loadInstruction(LW_X3_X1);
    test.loadInstruction(SW_X2_X1);
    test.setReg(1, PAGE1 + MC_STATUS);
    test.setReg(3, 0xAAAA);
    test.execute();
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    REQUIRE(test.getReg(3) == 0xAAAA);

    test.reset();
    test.getCtx().setMode(Mode::M);
    test.writeCsr(CSR_MSTATUS, MSTATUS_MPRV);
    test.writeCsr(CSR_MCAUSE, 0);
    test.loadInstruction(SW_X2_X1);
    test.setReg(1, PAGE1 + MC_COMMAND);
    test.setReg(2, MC_CMD_READ);
    test.execute();
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    REQUIRE_FALSE(test.card.isBusy());
}

TEST_CASE("sleep.t HW_MEMCARD while busy sleeps until the end cycle (13 3.4)", "[memcard][cpu][idle]") {
    MemcardCpuTest test;

    // thread 0: start a READ, sleep.t HW_MEMCARD, then a NOP
    test.setReg(1, PAGE1 + MC_COMMAND);
    test.setReg(2, MC_CMD_READ);
    test.setReg(10, HW_MEMCARD);
    test.setReg(11, 0);
    test.loadInstruction(SW_X2_X1);
    test.loadInstruction(SLEEP_T_A0_A1);
    test.loadInstruction(NOP);
    test.execute();
    REQUIRE(test.card.isBusy());
    const u64 end = test.card.nextEndCycle();
    REQUIRE(end == 1 + MC_READ_CYCLES);                 // start cycle = counter after the store
    const u32 nop_pc = test.getPC() + 4;
    test.execute();
    REQUIRE(test.getCtx(0).getState() == ThreadState::Sleeping);
    REQUIRE(test.cpu.getState() == CPUState::Idle);

    // the loop of Console::run: skip when idle, tick otherwise
    for (int guard = 0; guard < 1000 && test.cpu.getState() == CPUState::Idle; ++guard) {
        if (test.cpu.skipIdle(1'000'000) == 0 && test.cpu.getState() == CPUState::Idle) {
            test.execute();
        }
    }
    REQUIRE(test.cpu.getTotalCycles() == end);          // woken at the start of the end cycle
    REQUIRE(test.getPC(0) == nop_pc);
    REQUIRE_FALSE(test.card.isBusy());
    test.execute();                                     // its next instruction runs on the end cycle
    REQUIRE(test.getPC(0) == nop_pc + 4);
    REQUIRE(test.cpu.getTotalCycles() == end + 1);
}

TEST_CASE("sleep.t HW_MEMCARD when not busy acts as yield.t (13 3.4, 03 3.6)", "[memcard][cpu][threads]") {
    MemcardCpuTest test;

    // thread 1 runs NOPs; thread 0 sleeps on HW_MEMCARD with no command running
    test.setReg(3, ENTRY_1);
    test.loadInstruction(NEW_T_X2_X3);
    test.loadInstruction(SLEEP_T_A0_A1);
    test.loadInstruction(NOP);
    test.loadInstruction(NOP, 0x100, 1);
    test.loadInstruction(YIELD_T, 0x100, 1);
    test.execute();
    test.setReg(10, HW_MEMCARD);
    test.setReg(11, 0);
    const u32 sleep_pc = test.getPC();

    test.execute();
    REQUIRE(test.getCtx(0).getState() == ThreadState::Ready);
    REQUIRE(test.getCtx(0).getWaitKey() == 0);
    REQUIRE(test.cpu.getCurrentThreadID() == 1);
    REQUIRE(test.getPC(0) == sleep_pc + 4);
    test.execute(2);                                    // NOP, yield.t
    REQUIRE(test.cpu.getCurrentThreadID() == 0);
    REQUIRE(test.getCtx(0).getState() == ThreadState::Running);
}

TEST_CASE("A refused memory card command raises HW_MEMCARD at once (13 3.5)", "[memcard][cpu]") {
    MemcardCpuTest test;

    // thread 1 sleeps on HW_MEMCARD (set directly: sleep.t on an idle card does not sleep)
    test.setReg(3, ENTRY_1);
    test.loadInstruction(NEW_T_X2_X3);
    test.loadInstruction(SW_X2_X1);
    test.loadInstruction(NOP, 0x100, 1);
    test.execute();
    test.getCtx(1).sleep(test.cpu.getTotalCycles(), HW_MEMCARD, 0);
    REQUIRE(test.getCtx(1).getState() == ThreadState::Sleeping);

    // thread 0: an unknown command is refused (code 4)
    test.setReg(1, PAGE1 + MC_COMMAND);
    test.setReg(2, 9);
    test.execute();
    REQUIRE(test.cause() == 0);
    REQUIRE_FALSE(test.card.isBusy());
    u32 status = 0;
    REQUIRE(test.card.readRegister(IO_PAGE_SIZE + MC_STATUS, 4, Mode::M, status));
    REQUIRE(((status >> MC_STATUS_ERROR_SHIFT) & 0xFF) == MC_DEV_ERR_COMMAND);
    REQUIRE(test.getCtx(1).getState() == ThreadState::Ready);
}

TEST_CASE("Memory card page faults when no card device is attached", "[memcard][cpu]") {
    MemcardCpuTest test;
    test.cpu.setMemcard(nullptr);
    test.sched.setMemcard(nullptr);

    test.run(LW_X3_X1, IO_MEMCARD + MC_ID);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
}

TEST_CASE("DMA end before card end on one cycle (13 3.3)", "[memcard][dma]") {
    MemcardCpuTest test;
    Dma dma;
    Cartridge no_cart;
    dma.setMemcard(&test.card);
    test.sched.setDma(&dma);

    // a READ of block 0 started at cycle 100
    const u64 end = 100 + MC_READ_CYCLES;
    bool event = false;
    REQUIRE(test.card.writeRegister(IO_PAGE_SIZE + MC_COMMAND, 4, MC_CMD_READ, Mode::M, 100, event));
    REQUIRE(test.card.nextEndCycle() == end);

    // a channel-1 copy RAM -> page buffer of the whole block, ending on the same cycle
    for (u32 i = 0; i < MC_BLOCK_SIZE; ++i) {
        test.mem.write8(MMAP_HEAP + i, 0xEE);
    }
    const u64 start = end - DMA_SETUP_CYCLES - MC_BLOCK_SIZE / 4;
    const DmaStart info{ Mode::M, Mode::M, 0, start, test.mem, no_cart };
    u32 dma_event = 0;
    const u32 ch = DMA_CH_BASE + DMA_CH_CARD * DMA_CH_SIZE;
    REQUIRE(dma.writeRegister(ch + DMA_SRC, 4, MMAP_HEAP, info, dma_event));
    REQUIRE(dma.writeRegister(ch + DMA_LEN, 4, MC_BLOCK_SIZE, info, dma_event));
    REQUIRE(dma.writeRegister(ch + DMA_CTL, 4, DMA_CTL_START | DMA_CTL_DIR, info, dma_event));
    REQUIRE(dma.errorCode(DMA_CH_CARD) == 0);
    REQUIRE(dma.endCycle(DMA_CH_CARD) == end);

    SchedEvents out;
    test.sched.startOfCycle(end, test.mem, false, out);
    REQUIRE(out.count == 2);
    REQUIRE(out.list[0] == HW_DMA0 + DMA_CH_CARD);         // the DMA end first
    REQUIRE(out.list[1] == HW_MEMCARD);

    // the READ end ran last: the buffer holds block 0
    size_t size = 0;
    const u8* image = test.card.image(size);
    REQUIRE(image != nullptr);
    std::vector<u8> buf(MC_BLOCK_SIZE);
    test.card.readBuffer(0, buf);
    REQUIRE(std::equal(buf.begin(), buf.end(), image));
    REQUIRE(std::any_of(buf.begin(), buf.end(), [](u8 b) { return b != 0xEE; }));
}
