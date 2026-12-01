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
 * @brief	Tests - privilege modes M / U (02)
 */

#include <catch2/catch_all.hpp>

#include "instruction_test.h"
#include "core/csr.h"
#include "vc/exceptions.h"

using namespace vc;

namespace {

constexpr u32 HANDLER = 0x0000'0200;

} // namespace


TEST_CASE("Mode at reset and mstatus fields", "[cpu][privilege]") {
    InstructionTest test;

    SECTION("thread 0 starts in M, mstatus = 0") {
        REQUIRE(test.getCtx(0).getMode() == Mode::M);
        REQUIRE(test.readCsr(CSR_MSTATUS) == 0);
    }

    SECTION("misa has the U bit, mcounteren reads 0b111 and ignores writes") {
        REQUIRE(test.readCsr(CSR_MISA) == 0x4090'1102);
        test.writeCsr(CSR_MCOUNTEREN, 0);
        REQUIRE(test.readCsr(CSR_MCOUNTEREN) == 0b111);
    }

    SECTION("mstatus keeps MIE, MPIE, MPP, MPRV only") {
        test.writeCsr(CSR_MSTATUS, 0xFFFF'FFFF);
        REQUIRE(test.readCsr(CSR_MSTATUS) == (MSTATUS_MIE | MSTATUS_MPIE | MSTATUS_MPP | MSTATUS_MPRV));
    }

    SECTION("MPP WARL: 1 and 2 are stored as 0 (U)") {
        auto mpp = GENERATE(1u, 2u);
        test.writeCsr(CSR_MSTATUS, (mpp << MSTATUS_MPP_SHIFT) | MSTATUS_MIE);
        REQUIRE(test.readCsr(CSR_MSTATUS) == MSTATUS_MIE);
    }

    SECTION("MPP = 3 (M) is kept") {
        test.writeCsr(CSR_MSTATUS, 3u << MSTATUS_MPP_SHIFT);
        REQUIRE(test.readCsr(CSR_MSTATUS) == MSTATUS_MPP);
    }
}

TEST_CASE("new.t gives the new thread the mode of its creator", "[cpu][privilege][threads]") {
    auto mode = GENERATE(Mode::M, Mode::U);

    InstructionTest test;
    test.writeCsr(CSR_MTVEC, HANDLER);
    test.getCtx(0).setMode(mode);
    test.setReg(3, MMAP_CODE + 0x100);
    test.loadInstruction(0x0001810b);           // NEW.T x2, x3
    test.execute();

    REQUIRE(test.getReg(2) == 1);
    REQUIRE(test.getCtx(1).getMode() == mode);
}

namespace {

constexpr u32 MRET   = 0x3020'0073;
constexpr u32 ECALL  = 0x0000'0073;
constexpr u32 NOP    = 0x0000'0013;
constexpr u32 USER   = MMAP_CODE + 0x400;         // U code, in .text

// run mret in M with mepc = entry and MPP = U: the thread continues at entry in U
void enterU(InstructionTest& test, u32 entry = USER)
{
    test.writeCsr(CSR_MTVEC, HANDLER);
    test.writeCsr(CSR_MEPC, entry);
    test.writeCsr(CSR_MSTATUS, 0);              // MPP = U
    test.loadInstruction(MRET);
    test.execute();
    REQUIRE(test.getCtx().getMode() == Mode::U);
    REQUIRE(test.getPC() == entry);
}

} // namespace


TEST_CASE("mret follows RISC-V", "[cpu][privilege][trap]") {
    InstructionTest test;

    SECTION("to U: mode, PC = mepc (no + 4), MIE = MPIE, MPIE = 1, MPP = U, MPRV cleared") {
        test.writeCsr(CSR_MEPC, USER);
        test.writeCsr(CSR_MSTATUS, MSTATUS_MPIE | MSTATUS_MPRV);
        test.loadInstruction(MRET);
        test.execute();

        REQUIRE(test.getCtx().getMode() == Mode::U);
        REQUIRE(test.getPC() == USER);
        REQUIRE(test.readCsr(CSR_MSTATUS) == (MSTATUS_MIE | MSTATUS_MPIE));
    }

    SECTION("to M: mode stays M, MPRV kept, MPP becomes U") {
        test.writeCsr(CSR_MEPC, USER);
        test.writeCsr(CSR_MSTATUS, MSTATUS_MPP | MSTATUS_MPRV);
        test.loadInstruction(MRET);
        test.execute();

        REQUIRE(test.getCtx().getMode() == Mode::M);
        REQUIRE(test.getPC() == USER);
        REQUIRE(test.readCsr(CSR_MSTATUS) == (MSTATUS_MPIE | MSTATUS_MPRV));
    }

    SECTION("in U: illegal instruction, the mode becomes M") {
        enterU(test);
        test.mem.write32(USER, MRET);
        test.execute();

        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_MAIN_ILLEGAL_INSTRUCTION);
        REQUIRE(test.readCsr(CSR_MEPC) == USER);
        REQUIRE(test.getCtx().getMode() == Mode::M);
        REQUIRE(test.getPC() == HANDLER);
    }
}

TEST_CASE("Trap entry saves the mode and the interrupt enable", "[cpu][privilege][trap]") {
    InstructionTest test;

    SECTION("from U: MPP = U, mode = M, MPIE = MIE, MIE = 0") {
        test.writeCsr(CSR_MEPC, USER);
        test.writeCsr(CSR_MSTATUS, MSTATUS_MPIE);   // mret gives MIE = 1 in U
        test.writeCsr(CSR_MTVEC, HANDLER);
        test.loadInstruction(MRET);
        test.execute();
        REQUIRE(test.readCsr(CSR_MSTATUS) == (MSTATUS_MIE | MSTATUS_MPIE));

        test.mem.write32(USER, ECALL);
        test.execute();

        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_ECALL_FROM_U_MODE);
        REQUIRE(test.readCsr(CSR_MEPC) == USER);
        REQUIRE(test.getCtx().getMode() == Mode::M);
        REQUIRE(test.readCsr(CSR_MSTATUS) == MSTATUS_MPIE);     // MPP = U, MIE = 0
        REQUIRE(test.getPC() == HANDLER);
    }

    SECTION("from M: MPP = M, ecall = 11") {
        test.writeCsr(CSR_MTVEC, HANDLER);
        test.loadInstruction(ECALL);
        test.execute();

        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_ECALL_FROM_M_MODE);
        REQUIRE(test.getCtx().getMode() == Mode::M);
        REQUIRE(test.readCsr(CSR_MSTATUS) == MSTATUS_MPP);
    }

    SECTION("ecall from U, handler adds 4 to mepc and returns: the game goes on in U") {
        // the handler runs from RAM: Memory ignores writes to the ROM
        constexpr u32 RAM_HANDLER = MMAP_CODE + 0x800;
        enterU(test);
        test.writeCsr(CSR_MTVEC, RAM_HANDLER);
        test.mem.write32(USER, ECALL);
        test.mem.write32(USER + 4, NOP);
        test.execute();                             // ecall -> handler
        REQUIRE(test.getPC() == RAM_HANDLER);

        // handler: csrr t0, mepc; addi t0, t0, 4; csrw mepc, t0; mret
        test.mem.write32(RAM_HANDLER + 0, 0x341022F3);  // csrrs t0, mepc, x0
        test.mem.write32(RAM_HANDLER + 4, 0x00428293);  // addi t0, t0, 4
        test.mem.write32(RAM_HANDLER + 8, 0x34129073);  // csrrw x0, mepc, t0
        test.mem.write32(RAM_HANDLER + 12, MRET);
        test.execute(4);

        REQUIRE(test.getCtx().getMode() == Mode::U);
        REQUIRE(test.getPC() == USER + 4);
    }
}

TEST_CASE("Mode is kept per thread across yield.t", "[cpu][privilege][threads]") {
    InstructionTest test;

    // thread 0 creates thread 1 in M, then drops itself to U and yields
    test.writeCsr(CSR_MTVEC, HANDLER);
    test.setReg(3, MMAP_CODE + 0x100);
    test.loadInstruction(0x0001810b);           // NEW.T x2, x3
    test.execute();
    test.getCtx(0).setMode(Mode::U);
    test.loadInstruction(0x0000100b);           // YIELD.T
    test.execute();

    REQUIRE(test.cpu.getCurrentThreadID() == 1);
    REQUIRE(test.getCtx(1).getMode() == Mode::M);
    REQUIRE(test.getCtx(0).getMode() == Mode::U);
}

TEST_CASE("ebreak and wfi in U", "[cpu][privilege][trap]") {
    InstructionTest test;
    enterU(test);

    SECTION("ebreak: cause 3") {
        test.mem.write32(USER, 0x0010'0073);
        test.execute();
        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_BREAKPOINT);
        REQUIRE(test.readCsr(CSR_MTVAL) == USER);
    }

    SECTION("wfi: no trap, PC + 4, still U") {
        test.mem.write32(USER, 0x1050'0073);
        test.execute();
        REQUIRE(test.getPC() == USER + 4);
        REQUIRE(test.getCtx().getMode() == Mode::U);
    }
}

TEST_CASE("CSR access in U", "[cpu][privilege][csr]") {
    InstructionTest test;
    test.writeCsr(CSR_MSCRATCH, 0x1234'5678);
    enterU(test);
    test.setReg(5, 0xAAAA'5555);

    SECTION("reading an M CSR is illegal, rd unchanged") {
        test.mem.write32(USER, 0x340022F3);         // csrrs t0, mscratch, x0
        test.execute();
        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_MAIN_ILLEGAL_INSTRUCTION);
        REQUIRE(test.getReg(5) == 0xAAAA'5555);
        REQUIRE(test.getCtx().getMode() == Mode::M);
    }

    SECTION("writing an M CSR is illegal, nothing is written") {
        test.mem.write32(USER, 0x34029073);         // csrrw x0, mscratch, t0
        test.execute();
        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_MAIN_ILLEGAL_INSTRUCTION);
        REQUIRE(test.readCsr(CSR_MSCRATCH) == 0x1234'5678);
    }

    SECTION("writing a read-only M CSR is illegal too (privilege first)") {
        test.mem.write32(USER, 0xF1129073);         // csrrw x0, mvendorid, t0
        test.execute();
        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_MAIN_ILLEGAL_INSTRUCTION);
    }

    SECTION("cycle, time, instret are readable") {
        auto csr = GENERATE(0xC00u, 0xC01u, 0xC02u);
        CAPTURE(csr);
        test.mem.write32(USER, (csr << 20) | (0b010 << 12) | (5 << 7) | 0x73);   // csrrs t0, csr, x0
        test.execute();
        REQUIRE(test.getCtx().getMode() == Mode::U);
        REQUIRE(test.getPC() == USER + 4);
        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
    }
}
