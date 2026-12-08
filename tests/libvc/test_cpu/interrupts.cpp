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
 * @brief	Tests - interrupts: mie / mip, when an interrupt is taken, priority (04 3.6)
 */

#include <catch2/catch_all.hpp>

#include "instruction_test.h"
#include "core/cpu/csr.h"
#include "vc/events.h"
#include "vc/exceptions.h"

using namespace vc;

namespace
{

constexpr u32 HANDLER  = MMAP_CODE + 0x800;         // in RAM, so the test can put code there
constexpr u32 USER     = MMAP_CODE + 0x400;
constexpr u32 ADDI_X5  = 0x0012'8293;               // addi x5, x5, 1
constexpr u32 MRET     = 0x3020'0073;
constexpr u32 SLEEP_T  = 0x00B5'400B;               // sleep.t a0, a1
constexpr u32 CSRW_MIP = 0x3442'9073;               // csrrw x0, mip, x5
constexpr u32 INT      = 0x8000'0000;

struct InterruptTest : InstructionTest
{
    InterruptTest()
    {
        writeCsr(CSR_MTVEC, HANDLER);
        writeCsr(CSR_MIE, MIX_MASK);
    }

    // the thread continues at USER in U
    void enterU()
    {
        writeCsr(CSR_MEPC, USER);
        writeCsr(CSR_MSTATUS, 0);                   // MPP = U, MIE = 0
        loadInstruction(MRET);
        execute();
        REQUIRE(getCtx().getMode() == Mode::U);
        mem.write32(USER, ADDI_X5);
    }
};

}

TEST_CASE("Interrupts: not taken", "[cpu][trap][interrupt]") {
    InterruptTest test;
    test.loadInstruction(ADDI_X5);

    SECTION("mip = 0 (every case outside the tests): the CPU runs as before") {
        test.writeCsr(CSR_MSTATUS, MSTATUS_MIE);
        test.execute();
        REQUIRE(test.getReg(5) == 1);
        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
    }

    SECTION("mie = 0") {
        test.writeCsr(CSR_MIE, 0);
        test.writeCsr(CSR_MSTATUS, MSTATUS_MIE);
        test.cpu.setInterruptPending(MIX_MEI, true);
        test.execute();
        REQUIRE(test.getReg(5) == 1);
        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
    }

    SECTION("in M with mstatus.MIE = 0") {
        test.cpu.setInterruptPending(MIX_MASK, true);
        test.execute();
        REQUIRE(test.getReg(5) == 1);
        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
        REQUIRE(test.deltaPC() == 4);
    }
}

TEST_CASE("Interrupts: taken in M with MIE = 1", "[cpu][trap][interrupt]") {
    InterruptTest test;
    test.loadInstruction(ADDI_X5);
    const u32 pc = test.getPC();
    test.writeCsr(CSR_MSTATUS, MSTATUS_MIE | MSTATUS_MPP);
    test.cpu.setInterruptPending(MIX_MEI, true);

    const u64 cycles = test.cpu.getTotalCycles();
    const u64 instret = test.getCtx().getTotalCycles();
    test.execute();

    SECTION("trap entry: mcause bit 31, mepc = the instruction not run, mtval = 0") {
        REQUIRE(test.readCsr(CSR_MCAUSE) == (INT | CPU_INT_M_EXTERNAL));
        REQUIRE(test.readCsr(CSR_MEPC) == pc);
        REQUIRE(test.readCsr(CSR_MTVAL) == 0);
        REQUIRE(test.getPC() == HANDLER);
        REQUIRE(test.getReg(5) == 0);

        u32 mstatus = test.readCsr(CSR_MSTATUS);
        REQUIRE((mstatus & MSTATUS_MIE) == 0);
        REQUIRE((mstatus & MSTATUS_MPIE) != 0);
        REQUIRE((mstatus & MSTATUS_MPP) == MSTATUS_MPP);       // came from M
    }

    SECTION("one cycle, not counted in instret") {
        REQUIRE(test.cpu.getTotalCycles() == cycles + 1);
        REQUIRE(test.getCtx().getTotalCycles() == instret);
    }

    SECTION("mret resumes at mepc and the instruction runs once") {
        test.cpu.setInterruptPending(MIX_MEI, false);
        test.mem.write32(HANDLER, MRET);
        test.execute();
        REQUIRE(test.getPC() == pc);
        REQUIRE((test.readCsr(CSR_MSTATUS) & MSTATUS_MIE) != 0);
        test.execute();
        REQUIRE(test.getReg(5) == 1);
        REQUIRE(test.getPC() == pc + 4);
    }

    SECTION("the handler runs with MIE = 0, so the still-pending interrupt waits") {
        test.mem.write32(HANDLER, ADDI_X5);
        test.execute();
        REQUIRE(test.getReg(5) == 1);
        REQUIRE(test.getPC() == HANDLER + 4);
    }
}

TEST_CASE("Interrupts: always taken in U", "[cpu][trap][interrupt][privilege]") {
    InterruptTest test;
    test.enterU();
    REQUIRE((test.readCsr(CSR_MSTATUS) & MSTATUS_MIE) == 0);

    test.cpu.setInterruptPending(MIX_MTI, true);
    test.execute();

    REQUIRE(test.readCsr(CSR_MCAUSE) == (INT | CPU_INT_M_TIMER));
    REQUIRE(test.readCsr(CSR_MEPC) == USER);
    REQUIRE(test.getReg(5) == 0);
    REQUIRE(test.getCtx().getMode() == Mode::M);
    REQUIRE((test.readCsr(CSR_MSTATUS) & MSTATUS_MPP) == 0);   // came from U
    REQUIRE(test.getPC() == HANDLER);
}

TEST_CASE("Interrupts: priority external, software, timer", "[cpu][trap][interrupt]") {
    InterruptTest test;
    test.enterU();
    test.cpu.setInterruptPending(MIX_MASK, true);

    auto take = [&test]() {
        test.getCtx().setMode(Mode::U);
        test.getCtx().setPC(USER);
        test.execute();
        return test.readCsr(CSR_MCAUSE);
    };

    REQUIRE(take() == (INT | CPU_INT_M_EXTERNAL));
    test.cpu.setInterruptPending(MIX_MEI, false);
    REQUIRE(take() == (INT | CPU_INT_M_SOFTWARE));
    test.cpu.setInterruptPending(MIX_MSI, false);
    REQUIRE(take() == (INT | CPU_INT_M_TIMER));
    test.cpu.setInterruptPending(MIX_MTI, false);
    REQUIRE(test.readCsr(CSR_MIP) == 0);

    // a disabled source is not chosen
    test.cpu.setInterruptPending(MIX_MEI | MIX_MTI, true);
    test.writeCsr(CSR_MIE, MIX_MTI);
    REQUIRE(take() == (INT | CPU_INT_M_TIMER));
}

TEST_CASE("Interrupts: pending while Idle waits for the first thread that runs", "[cpu][trap][interrupt][idle]") {
    InterruptTest test;
    test.writeCsr(CSR_MSTATUS, MSTATUS_MIE);
    test.setReg(10, HW_VBLANK);
    test.setReg(11, 0);
    test.loadInstruction(SLEEP_T);
    test.loadInstruction(ADDI_X5);
    test.execute();
    REQUIRE(test.cpu.getState() == CPUState::Idle);

    test.cpu.setInterruptPending(MIX_MSI, true);
    test.execute(5);
    REQUIRE(test.cpu.getState() == CPUState::Idle);             // an interrupt does not wake a thread
    REQUIRE(test.readCsr(CSR_MCAUSE) == 0);

    test.cpu.wakeThreadOnEvent(HW_VBLANK);
    const u32 next = test.getPC();
    test.execute();
    REQUIRE(test.readCsr(CSR_MCAUSE) == (INT | CPU_INT_M_SOFTWARE));
    REQUIRE(test.readCsr(CSR_MEPC) == next);
    REQUIRE(test.getReg(5) == 0);
}

TEST_CASE("Interrupts: mie and mip CSRs", "[cpu][trap][interrupt][csr]") {
    InterruptTest test;

    SECTION("mie keeps bits 3, 7, 11 only") {
        test.writeCsr(CSR_MIE, 0xFFFF'FFFF);
        REQUIRE(test.readCsr(CSR_MIE) == MIX_MASK);
    }

    SECTION("a csrw to mip changes nothing") {
        test.cpu.setInterruptPending(MIX_MTI, true);
        test.setReg(5, MIX_MEI | MIX_MSI);
        test.loadInstruction(CSRW_MIP);
        test.execute();
        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
        REQUIRE(test.readCsr(CSR_MIP) == MIX_MTI);
    }

    SECTION("the sources set only bits 3, 7, 11; reset clears mie and mip") {
        test.cpu.setInterruptPending(0xFFFF'FFFF, true);
        REQUIRE(test.readCsr(CSR_MIP) == MIX_MASK);
        test.cpu.reset();
        REQUIRE(test.readCsr(CSR_MIP) == 0);
        REQUIRE(test.readCsr(CSR_MIE) == 0);
    }
}
