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
#include "core/cpu/csr.h"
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

namespace {

constexpr u32 LW_T0_A0  = 0x0005'2283;     // lw t0, 0(a0)
constexpr u32 SW_T1_A0  = 0x0065'2023;     // sw t1, 0(a0)
constexpr u32 JALR_A0   = 0x0005'0067;     // jalr x0, 0(a0)

struct Row {
    const char* name;
    u32 addr;
    bool u_load, u_store, u_fetch;
    bool m_load, m_store, m_fetch;
};

// rows of zones.h (05 3.2) and the unmapped probes of 05 section 5. Thread 0 runs the tests
const Row ROWS[] = {
    { "ROM",            MMAP_ROM_BOOT_LOADER + 0x1000, false, false, false, true,  false, true  },
    { "ROM RAM",        MMAP_ROM_RAM + 0x100,          false, false, false, true,  true,  false },
    { "cart header",    MMAP_CART_HEADER,              true,  false, false, true,  false, false },
    { "Card RAM",       MMAP_CARD_RAM,                 false, false, false, true,  true,  false },
    { "Card RAM end",   MMAP_CARD_RAM + MMAP_CARD_RAM_SIZE - 4, false, false, false, true, true, false },
    { "reserved",       0x002A'0000,                   false, false, false, false, false, false },
    { "Audio RAM",      MMAP_AUDIO_RAM,                true,  true,  false, true,  true,  false },
    { "Audio RAM end",  MMAP_VIDEO_RAM - 4,            true,  true,  false, true,  true,  false },
    { "Video RAM",      MMAP_VIDEO_RAM,                true,  true,  false, true,  true,  false },
    { "heap",           MMAP_HEAP,                     true,  true,  false, true,  true,  true  },
    { ".bss",           MMAP_BSS,                      true,  true,  false, true,  true,  true  },
    { ".rodata",        MMAP_RODATA,                   true,  false, false, true,  true,  true  },
    { ".data",          MMAP_DATA,                     true,  true,  false, true,  true,  true  },
    { ".text",          MMAP_CODE + 0x2000,            true,  false, true,  true,  true,  true  },
    { "guard 0",        0x0200'0000,                   false, false, false, false, false, false },
    { "stack 0",        STACK_BOTTOM(0),               true,  true,  false, true,  true,  true  },
    { "stack 0 end",    STACK_TOP(0) - 4,              true,  true,  false, true,  true,  true  },
    { "guard 1",        STACK_TOP(0),                  false, false, false, false, false, false },
    { "stack 1",        STACK_BOTTOM(1),               false, false, false, true,  true,  true  },
    { "stack 7 end",    STACK_TOP(7) - 4,              false, false, false, true,  true,  true  },
    { "above stacks",   0x0210'0000,                   false, false, false, false, false, false },
    { "end of RAM",     0x0400'0000,                   false, false, false, false, false, false },
    { "I/O last word",  0x0801'FFFC,                   false, false, false, false, false, false },
    { "after I/O",      0x0802'0000,                   false, false, false, false, false, false },
    { "top",            0xFFFF'FFFC,                   false, false, false, false, false, false },
};

// run one instruction at USER in the given mode, a0 = addr
void runAt(InstructionTest& test, Mode mode, u32 instr, u32 addr)
{
    if (mode == Mode::U) {
        enterU(test);
    } else {
        test.writeCsr(CSR_MTVEC, HANDLER);
        test.writeCsr(CSR_MEPC, USER);
        test.writeCsr(CSR_MSTATUS, MSTATUS_MPP);
        test.loadInstruction(MRET);
        test.execute();
    }
    test.setReg(10, addr);
    test.setReg(5, 0xAAAA'5555);
    test.setReg(6, 0x1234'5678);
    test.mem.write32(USER, instr);
    test.execute();
}

} // namespace


TEST_CASE("Zone rights: each zone, each access, each mode", "[cpu][privilege][zones]") {
    auto mode = GENERATE(Mode::U, Mode::M);
    auto row = GENERATE(Catch::Generators::from_range(std::begin(ROWS), std::end(ROWS)));
    CAPTURE(row.name, mode == Mode::U ? "U" : "M");

    InstructionTest test;

    SECTION("load") {
        bool ok = mode == Mode::U ? row.u_load : row.m_load;
        runAt(test, mode, LW_T0_A0, row.addr);
        if (ok) {
            REQUIRE(test.getPC() == USER + 4);
            REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
        } else {
            REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_LOAD_ACCESS_FAULT);
            REQUIRE(test.readCsr(CSR_MTVAL) == row.addr);
            REQUIRE(test.getReg(5) == 0xAAAA'5555);
        }
    }

    SECTION("store") {
        bool ok = mode == Mode::U ? row.u_store : row.m_store;
        u32 before = test.mem.read32(row.addr);
        runAt(test, mode, SW_T1_A0, row.addr);
        if (ok) {
            REQUIRE(test.getPC() == USER + 4);
            REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
        } else {
            REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_STORE_ACCESS_FAULT);
            REQUIRE(test.readCsr(CSR_MTVAL) == row.addr);
            REQUIRE(test.mem.read32(row.addr) == before);
        }
    }

    SECTION("fetch") {
        bool ok = mode == Mode::U ? row.u_fetch : row.m_fetch;
        runAt(test, mode, JALR_A0, row.addr);       // the jump itself is allowed
        REQUIRE(test.getPC() == row.addr);
        test.execute();                             // fetch at row.addr
        if (ok) {
            REQUIRE(test.readCsr(CSR_MCAUSE) != CPU_INSTRUCTION_ACCESS_FAULT);
        } else {
            REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_INSTRUCTION_ACCESS_FAULT);
            REQUIRE(test.readCsr(CSR_MEPC) == row.addr);
            REQUIRE(test.readCsr(CSR_MTVAL) == row.addr);
        }
    }
}

TEST_CASE("Thread stacks: own stack only in U", "[cpu][privilege][zones]") {
    InstructionTest test;
    u32 own = STACK_BOTTOM(0) + 0x40;           // thread 0 stack
    u32 other = STACK_BOTTOM(1) + 0x40;

    SECTION("U: own stack load and store") {
        runAt(test, Mode::U, SW_T1_A0, own);
        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
        REQUIRE(test.mem.read32(own) == 0x1234'5678);
    }

    SECTION("U: store to another thread's stack faults") {
        runAt(test, Mode::U, SW_T1_A0, other);
        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_STORE_ACCESS_FAULT);
        REQUIRE(test.readCsr(CSR_MTVAL) == other);
    }

    SECTION("U: load from another thread's stack faults") {
        runAt(test, Mode::U, LW_T0_A0, other);
        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_LOAD_ACCESS_FAULT);
    }

    SECTION("M: any stack") {
        runAt(test, Mode::M, SW_T1_A0, other);
        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
        REQUIRE(test.mem.read32(other) == 0x1234'5678);
    }
}

TEST_CASE("MPRV: loads and stores in M use the rights of MPP", "[cpu][privilege][zones]") {
    InstructionTest test;
    test.writeCsr(CSR_MTVEC, HANDLER);
    test.setReg(10, MMAP_ROM_RAM + 0x100);
    test.setReg(6, 0x1234'5678);

    SECTION("MPRV = 1, MPP = U: a load from the ROM RAM faults") {
        test.writeCsr(CSR_MSTATUS, MSTATUS_MPRV);
        test.loadInstruction(LW_T0_A0);
        test.execute();
        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_LOAD_ACCESS_FAULT);
        REQUIRE(test.getCtx().getMode() == Mode::M);
    }

    SECTION("MPRV = 1, MPP = U: a store to the ROM RAM faults, nothing written") {
        test.writeCsr(CSR_MSTATUS, MSTATUS_MPRV);
        test.loadInstruction(SW_T1_A0);
        test.execute();
        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_STORE_ACCESS_FAULT);
        REQUIRE(test.mem.read32(MMAP_ROM_RAM + 0x100) == 0);
    }

    SECTION("MPRV = 1, MPP = M: the load is allowed") {
        test.writeCsr(CSR_MSTATUS, MSTATUS_MPRV | MSTATUS_MPP);
        test.loadInstruction(LW_T0_A0);
        test.execute();
        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
    }

    SECTION("MPRV = 1, MPP = U: the fetch keeps M rights (ROM fetch works)") {
        test.writeCsr(CSR_MSTATUS, MSTATUS_MPRV);
        test.setReg(10, RESET_DEFAULT_ADDR);
        test.loadInstruction(JALR_A0);
        test.execute(2);
        REQUIRE(test.readCsr(CSR_MCAUSE) != CPU_INSTRUCTION_ACCESS_FAULT);
    }
}

TEST_CASE("mscratch holds the kernel stack top of the slot", "[cpu][privilege][threads]") {
    InstructionTest test;

    SECTION("thread 0 at reset") {
        REQUIRE(test.readCsr(CSR_MSCRATCH) == 0x0020'1000);
        REQUIRE(KSTACK_TOP(0) == 0x0020'1000);
        REQUIRE(KSTACK_TOP(7) == 0x0020'8000);
    }

    SECTION("new.t in U: U thread with its own mscratch") {
        enterU(test);
        test.setReg(3, MMAP_CODE + 0x100);
        test.mem.write32(USER, 0x0001810b);     // NEW.T x2, x3
        test.execute();

        REQUIRE(test.getReg(2) == 1);
        REQUIRE(test.getCtx(1).getMode() == Mode::U);
        REQUIRE(test.getCtx(1).getTrapState().mscratch == KSTACK_TOP(1));
        REQUIRE(test.readCsr(CSR_MSCRATCH) == KSTACK_TOP(0));   // thread 0 keeps its own
    }

    SECTION("the kernel stacks are in the ROM RAM: U cannot reach them") {
        runAt(test, Mode::U, SW_T1_A0, KSTACK_TOP(0) - 4);
        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_STORE_ACCESS_FAULT);
    }
}

TEST_CASE("Mode is kept across sleep.t", "[cpu][privilege][threads]") {
    InstructionTest test;
    test.writeCsr(CSR_MTVEC, HANDLER);
    test.setReg(3, MMAP_CODE + 0x100);
    test.loadInstruction(0x0001810b);           // NEW.T x2, x3 (thread 1, M)
    test.execute();
    test.getCtx(0).setMode(Mode::U);
    test.setReg(2, 0x1234);
    test.loadInstruction(0x0001400B);           // SLEEP.T x2, x0
    test.execute();

    REQUIRE(test.getCtx(0).getState() == ThreadState::Sleeping);
    REQUIRE(test.getCtx(0).getMode() == Mode::U);
    REQUIRE(test.getCtx(1).getMode() == Mode::M);
}

TEST_CASE("Counter write in U is illegal", "[cpu][privilege][csr]") {
    auto csr = GENERATE(0xC00u, 0xC01u, 0xC02u, 0xC80u);
    CAPTURE(csr);
    InstructionTest test;
    enterU(test);
    test.setReg(5, 1);
    test.mem.write32(USER, (csr << 20) | (5 << 15) | (0b001 << 12) | 0x73);   // csrrw x0, csr, t0
    test.execute();
    REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_MAIN_ILLEGAL_INSTRUCTION);
    REQUIRE(test.getPC() == HANDLER);
}

TEST_CASE("Zone edges: the last word of a zone and the first of the next", "[cpu][privilege][zones]") {
    InstructionTest test;

    SECTION("U store: last word of .bss allowed, first word of .rodata faults") {
        runAt(test, Mode::U, SW_T1_A0, MMAP_RODATA - 4);
        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
        test.mem.write32(USER + 4, SW_T1_A0);
        test.setReg(10, MMAP_RODATA);
        test.execute();
        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_STORE_ACCESS_FAULT);
        REQUIRE(test.readCsr(CSR_MTVAL) == MMAP_RODATA);
    }

    SECTION("U load: last word of the ROM RAM faults") {
        runAt(test, Mode::U, LW_T0_A0, MMAP_ROM_RAM + MMAP_ROM_RAM_SIZE - 4);
        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_LOAD_ACCESS_FAULT);
    }

    SECTION("U load: first word of the cartridge header allowed") {
        runAt(test, Mode::U, LW_T0_A0, MMAP_CART_HEADER);
        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
    }

    SECTION("U: halfword at the last two bytes of thread 0 stack allowed, first of guard 1 faults") {
        u32 end0 = STACK_TOP(0);
        runAt(test, Mode::U, 0x0065'1023, end0 - 2);    // sh t1, 0(a0)
        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
        test.mem.write32(USER + 4, 0x0065'1023);
        test.setReg(10, end0);
        test.execute();
        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_STORE_ACCESS_FAULT);
    }
}
