#include <catch2/catch_all.hpp>

#include "instruction_test.h"
#include "core/csr.h"
#include "vc/events.h"
#include "vc/exceptions.h"

using namespace vc;

TEST_CASE("CSR Instructions", "[cpu][instruction][csr]") {
    InstructionTest test;

    SECTION("CSRRW") {
        test.writeCsr(CSR_MSCRATCH, 0xAABBCCDD);  // Initialize mscratch with a value
        test.setReg(6, 0x12345678);               // x6 = 0x12345678
        test.loadInstruction(0x340312F3);   // CSRRW x5, mscratch, x6
        test.execute();
        REQUIRE(test.getReg(5) == 0xAABBCCDD);           // x5 should contain old CSR value
        REQUIRE(test.readCsr(CSR_MSCRATCH) == 0x12345678); // CSR should contain value from x6
        REQUIRE(test.deltaPC() == 4);
    }

    SECTION("CSRRS") {
        test.writeCsr(CSR_MIE, 0xF0F0F0F0);       // Initialize mie
        test.setReg(8, 0x0F0F0F0F);               // x8 = bits to set
        test.loadInstruction(0x304423F3);   // CSRRS x7, mie, x8
        test.execute();
        REQUIRE(test.getReg(7) == 0xF0F0F0F0);           // x7 should contain old CSR value
        REQUIRE(test.readCsr(CSR_MIE) == 0xFFFFFFFF); // CSR = 0xF0F0F0F0 | 0x0F0F0F0F = 0xFFFFFFFF
        REQUIRE(test.deltaPC() == 4);
    }

    SECTION("CSRRS - Read Only") {
        test.loadInstruction(0xC0102BF3);   // CSRRS x23, time, x0
        test.execute();
        REQUIRE(test.getReg(23) == 0);                   // time reads 0 at reset
        REQUIRE(test.deltaPC() == 4);
    }

    SECTION("CSRRC") {
        test.writeCsr(CSR_MIE, 0xFFFFFFFF);       // Initialize mie (all bits set)
        test.setReg(10, 0x0F0F0F0F);              // x10 = bits to clear
        test.loadInstruction(0x304534F3);   // CSRRC x9, mie, x10
        test.execute();
        REQUIRE(test.getReg(9) == 0xFFFFFFFF);           // x9 should contain old CSR value
        REQUIRE(test.readCsr(CSR_MIE) == 0xF0F0F0F0); // CSR = 0xFFFFFFFF & ~0x0F0F0F0F = 0xF0F0F0F0
        REQUIRE(test.deltaPC() == 4);
    }

    SECTION("CSRRC - misa ignores writes") {
        test.loadInstruction(0x301037F3);   // CSRRC x15, misa, x0: no write, reads misa
        test.execute();
        REQUIRE(test.getReg(15) == MISA_VALUE);
        REQUIRE(test.readCsr(CSR_MISA) == MISA_VALUE);
        REQUIRE(test.deltaPC() == 4);
    }
}

TEST_CASE("Unknown CSR numbers are illegal instructions", "[cpu][instruction][csr][trap]") {
    constexpr u32 HANDLER = 0x0000'0200;

    // CSR 0x302 (medeleg), 0x7C1 (free), 0xC03 (no counter), 0xFFF (read-only range)
    auto csr = GENERATE(0x302u, 0x7C1u, 0xC03u, 0xFFFu);

    InstructionTest test;
    test.writeCsr(CSR_MTVEC, HANDLER);
    test.setReg(5, 0xAAAA'5555);
    test.setReg(6, 0x1234'5678);
    // CSRRW x5, csr, x6
    test.loadInstruction((csr << 20) | (6u << 15) | (0b001u << 12) | (5u << 7) | 0x73u);
    u32 instr_addr = test.getPC();
    test.execute();

    REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_MAIN_ILLEGAL_INSTRUCTION);
    REQUIRE(test.readCsr(CSR_MEPC) == instr_addr);
    REQUIRE(test.getPC() == HANDLER);
    REQUIRE(test.getReg(5) == 0xAAAA'5555);
}

TEST_CASE("instret CSRs read the counter of the executing thread", "[cpu][instruction][csr]") {
    InstructionTest test;

    // thread 0 counter = 0x5'0000'0010, the CPU global counter is 0
    for (u64 i = 0; i < 0x5'0000'0010ull; i++) {
        test.getCtx(0).incrementCycles();
    }

    test.loadInstruction(0xC02022F3);   // CSRRS x5, instret, x0
    test.loadInstruction(0xC8202373);   // CSRRS x6, instreth, x0
    test.execute(2);

    // the value is read before the instruction itself is counted
    REQUIRE(test.getReg(5) == 0x10);
    REQUIRE(test.getReg(6) == 0x5);
    REQUIRE(test.getCtx(0).getTotalCycles() == 0x5'0000'0012);
}

TEST_CASE("instret is per thread after a yield", "[cpu][instruction][csr]") {
    InstructionTest test;

    // T0: NEW.T x2, x3 then YIELD.T; T1 reads instret
    u32 entry = MMAP_CODE + 0x100;
    test.setReg(3, entry);
    test.loadInstruction(0x0001810b);           // NEW.T x2, x3
    test.loadInstruction(0x0000100b);           // YIELD.T
    test.execute(2);
    REQUIRE(test.cpu.getCurrentThreadID() == 1);

    for (int i = 0; i < 1000; i++) {
        test.getCtx(1).incrementCycles();
    }
    test.loadInstruction(0xC02022F3, 0x100, 1); // CSRRS x5, instret, x0
    test.execute();

    REQUIRE(test.getReg(5, 1) == 1000);
}

TEST_CASE("cycle CSR reads the CPU global counter", "[cpu][instruction][csr]") {
    InstructionTest test;

    test.loadInstruction(0x00000013);   // NOP
    test.loadInstruction(0x00000013);   // NOP
    test.loadInstruction(0xC00022F3);   // CSRRS x5, cycle, x0
    test.execute(3);

    REQUIRE(test.getReg(5) == 2);
}

TEST_CASE("CSR Instructions Immediate", "[cpu][instruction][csr]") {
    InstructionTest test;

    SECTION("CSRRWI") {
        test.writeCsr(CSR_MTVEC, 0xDEADBEEF);     // Initialize mtvec with a value
        test.loadInstruction(0x3057D6F3);   // CSRRWI x13, mtvec, 15
        test.execute();
        REQUIRE(test.getReg(13) == 0xDEADBEEF);        // x13 should contain old CSR value
        REQUIRE(test.readCsr(CSR_MTVEC) == 0x0000000F); // CSR should contain immediate value 15
        REQUIRE(test.deltaPC() == 4);
    }

    SECTION("CSRRSI") {
        test.writeCsr(CSR_MSCRATCH, 0xF0F0F0F0);  // Initialize mscratch
        test.loadInstruction(0x3407E773);   // CSRRSI x14, mscratch, 0x0F
        test.execute();
        REQUIRE(test.getReg(14) == 0xF0F0F0F0);           // x14 should contain old CSR value
        REQUIRE(test.readCsr(CSR_MSCRATCH) == 0xF0F0F0FF); // CSR = 0xF0F0F0F0 | 0x0F = 0xF0F0F0FF
        REQUIRE(test.deltaPC() == 4);
    }

    SECTION("CSRRSI - misa is read-only") {
        test.loadInstruction(0x301067F3);   // CSRRSI x15, misa, 0
        test.execute();
        REQUIRE(test.getReg(15) == MISA_VALUE);
        REQUIRE(test.deltaPC() == 4);
    }

    SECTION("CSRRCI") {
        test.writeCsr(CSR_MIP, 0xFFFFFFFF);       // Initialize mip (all bits set)
        test.loadInstruction(0x3447F873);   // CSRRCI x16, mip, 0x0F
        test.execute();
        REQUIRE(test.getReg(16) == 0xFFFFFFFF);           // x16 should contain old CSR value
        REQUIRE(test.readCsr(CSR_MIP) == 0xFFFFFFF0); // CSR = 0xFFFFFFFF & ~0x0F = 0xFFFFFFF0
        REQUIRE(test.deltaPC() == 4);
    }

    SECTION("CSRRCI - unknown CSR 0x309 is illegal") {
        test.writeCsr(CSR_MTVEC, 0x0000'0200);
        test.loadInstruction(0x309078F3);   // CSRRCI x17, 0x309, 0
        u32 instr_addr = test.getPC();
        test.execute();
        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_MAIN_ILLEGAL_INSTRUCTION);
        REQUIRE(test.readCsr(CSR_MEPC) == instr_addr);
        REQUIRE(test.getReg(17) == 0);
    }
}

TEST_CASE("time CSRs read the 3 MHz timebase", "[cpu][instruction][csr][timer]") {
    InstructionTest test;

    SECTION("time reads 0 right after reset") {
        test.loadInstruction(0xC01022F3);   // CSRRS x5, time, x0
        test.loadInstruction(0xC8102373);   // CSRRS x6, timeh, x0
        test.execute(2);

        REQUIRE(test.getReg(5) == 0);
        REQUIRE(test.getReg(6) == 0);
    }

    SECTION("time = cycle / 6, floor, split in two halves") {
        // every thread sleeps on an event, the idle skip moves the global counter to T
        constexpr u64 TICKS = 0x1'2345'6789ull;             // timeh = 1
        constexpr u64 T = TICKS * CYCLES_PER_TIME_TICK + 4; // not a multiple of 6
        test.setReg(10, HW_VBLANK);
        test.setReg(11, 0);
        test.loadInstruction(0x00B5400B);   // SLEEP.T a0, a1
        test.loadInstruction(0xC01022F3);   // CSRRS x5, time, x0   (reads at T)
        test.loadInstruction(0xC8102373);   // CSRRS x6, timeh, x0  (reads at T + 1)
        test.loadInstruction(0xC01023F3);   // CSRRS x7, time, x0   (reads at T + 2)
        test.execute();
        REQUIRE(test.cpu.getState() == CPUState::Idle);

        REQUIRE(test.cpu.skipIdle(T - test.cpu.getTotalCycles()) > 0);
        REQUIRE(test.cpu.getTotalCycles() == T);
        test.cpu.wakeThreadOnEvent(HW_VBLANK);
        test.execute(3);

        REQUIRE(test.getReg(5) == static_cast<u32>(TICKS));
        REQUIRE(test.getReg(6) == static_cast<u32>(TICKS >> 32));
        REQUIRE(test.getReg(7) == static_cast<u32>(TICKS + 1));   // T + 2 = 6 (TICKS + 1)
    }

    SECTION("an idle skip advances time by the skipped cycles / 6") {
        test.setReg(10, HW_VBLANK);
        test.setReg(11, 0);
        test.loadInstruction(0x00B5400B);   // SLEEP.T a0, a1
        test.execute();
        u32 before = test.readCsr(CSR_TIME);

        REQUIRE(test.cpu.skipIdle(6000 - 1) == 6000 - 1);   // counter = 6000
        REQUIRE(test.readCsr(CSR_TIME) == before + 1000);
    }

    SECTION("writing time or timeh is an illegal instruction") {
        constexpr u32 HANDLER = 0x0000'0200;
        auto csr = GENERATE(CSR_TIME, CSR_TIMEH);

        test.writeCsr(CSR_MTVEC, HANDLER);
        test.setReg(5, 0xAAAA'5555);
        test.setReg(6, 0x1234'5678);
        // CSRRW x5, csr, x6
        test.loadInstruction((u32(csr) << 20) | (6u << 15) | (0b001u << 12) | (5u << 7) | 0x73u);
        test.execute();

        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_MAIN_ILLEGAL_INSTRUCTION);
        REQUIRE(test.getPC() == HANDLER);
        REQUIRE(test.getReg(5) == 0xAAAA'5555);
        REQUIRE(test.readCsr(CSR_TIME) == test.cpu.getTotalCycles() / 6);
    }
}
