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
 * @brief	Tests - misaligned loads, stores, jumps and branches (04 3.2), mtvec / mepc WARL (04 3.4)
 */

#include <catch2/catch_all.hpp>

#include "instruction_test.h"
#include "core/cpu/csr.h"
#include "vc/exceptions.h"

using namespace vc;

namespace {

constexpr u32 HANDLER = 0x0000'0200;
constexpr u32 DATA    = MMAP_CODE + 0x1000;        // plain RAM, 4-aligned

// I-type load: imm | rs1 | funct3 | rd | 0x03
constexpr u32 load(u32 funct3, u32 rd, u32 rs1, u32 imm = 0)
{
    return ((imm & 0xFFF) << 20) | (rs1 << 15) | (funct3 << 12) | (rd << 7) | 0x03;
}

// S-type store: imm[11:5] | rs2 | rs1 | funct3 | imm[4:0] | 0x23
constexpr u32 store(u32 funct3, u32 rs2, u32 rs1, u32 imm = 0)
{
    return (((imm >> 5) & 0x7F) << 25) | (rs2 << 20) | (rs1 << 15) | (funct3 << 12) | ((imm & 0x1F) << 7) | 0x23;
}

// JAL rd, imm (imm even, +-1 MiB)
constexpr u32 jal(u32 rd, i32 imm)
{
    u32 i = static_cast<u32>(imm);
    return (((i >> 20) & 1) << 31) | (((i >> 1) & 0x3FF) << 21) | (((i >> 11) & 1) << 20)
         | (((i >> 12) & 0xFF) << 12) | (rd << 7) | 0x6F;
}

// JALR rd, imm(rs1)
constexpr u32 jalr(u32 rd, u32 rs1, i32 imm)
{
    return ((static_cast<u32>(imm) & 0xFFF) << 20) | (rs1 << 15) | (rd << 7) | 0x67;
}

// BEQ / BNE rs1, rs2, imm
constexpr u32 branch(u32 funct3, u32 rs1, u32 rs2, i32 imm)
{
    u32 i = static_cast<u32>(imm);
    return (((i >> 12) & 1) << 31) | (((i >> 5) & 0x3F) << 25) | (rs2 << 20) | (rs1 << 15)
         | (funct3 << 12) | (((i >> 1) & 0xF) << 8) | (((i >> 11) & 1) << 7) | 0x63;
}

} // namespace


TEST_CASE("Misaligned loads raise cause 4", "[cpu][trap][alignment]") {
    auto [funct3, offset] = GENERATE(
        std::tuple{0b001u, 1u},         // LH
        std::tuple{0b101u, 1u},         // LHU
        std::tuple{0b001u, 3u},
        std::tuple{0b010u, 1u},         // LW
        std::tuple{0b010u, 2u},
        std::tuple{0b010u, 3u});
    CAPTURE(funct3, offset);

    InstructionTest test;
    test.writeCsr(CSR_MTVEC, HANDLER);
    test.setReg(1, DATA + offset);
    test.setReg(5, 0x1234'5678);
    test.loadInstruction(load(funct3, 5, 1));
    u32 pc = test.getPC();
    test.execute();

    REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_LOAD_ADDRESS_MISALIGNED);
    REQUIRE(test.readCsr(CSR_MEPC) == pc);
    REQUIRE(test.readCsr(CSR_MTVAL) == DATA + offset);
    REQUIRE(test.getReg(5) == 0x1234'5678);
    REQUIRE(test.getPC() == HANDLER);
}

TEST_CASE("Misaligned stores raise cause 6 and write nothing", "[cpu][trap][alignment]") {
    auto [funct3, offset] = GENERATE(
        std::tuple{0b001u, 1u},         // SH
        std::tuple{0b001u, 3u},
        std::tuple{0b010u, 1u},         // SW
        std::tuple{0b010u, 2u},
        std::tuple{0b010u, 3u});
    CAPTURE(funct3, offset);

    InstructionTest test;
    test.writeCsr(CSR_MTVEC, HANDLER);
    test.mem.write32(DATA, 0xAAAA'AAAA);
    test.mem.write32(DATA + 4, 0xBBBB'BBBB);
    test.setReg(1, DATA + offset);
    test.setReg(2, 0x1234'5678);
    test.loadInstruction(store(funct3, 2, 1));
    test.execute();

    REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_STORE_ADDRESS_MISALIGNED);
    REQUIRE(test.readCsr(CSR_MTVAL) == DATA + offset);
    REQUIRE(test.mem.read32(DATA) == 0xAAAA'AAAA);
    REQUIRE(test.mem.read32(DATA + 4) == 0xBBBB'BBBB);
    REQUIRE(test.getPC() == HANDLER);
}

TEST_CASE("Aligned and byte accesses still work", "[cpu][alignment]") {
    InstructionTest test;
    test.writeCsr(CSR_MTVEC, HANDLER);
    test.mem.write32(DATA, 0x8877'6655);

    SECTION("byte loads and stores at any address") {
        auto offset = GENERATE(0u, 1u, 2u, 3u);
        test.setReg(1, DATA + offset);
        test.setReg(2, 0xEE);
        test.loadInstruction(load(0b100, 5, 1));    // LBU x5, 0(x1)
        test.loadInstruction(store(0b000, 2, 1));   // SB x2, 0(x1)
        test.execute(2);

        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
        REQUIRE(test.getReg(5) == ((0x8877'6655u >> (8 * offset)) & 0xFF));
        REQUIRE(test.mem.read8(DATA + offset) == 0xEE);
    }

    SECTION("halfword at offset 2, word at offset 0") {
        test.setReg(1, DATA);
        test.loadInstruction(load(0b101, 5, 1, 2)); // LHU x5, 2(x1)
        test.loadInstruction(load(0b010, 6, 1, 0)); // LW x6, 0(x1)
        test.execute(2);

        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
        REQUIRE(test.getReg(5) == 0x8877);
        REQUIRE(test.getReg(6) == 0x8877'6655);
    }
}

TEST_CASE("Misaligned jump and branch targets raise cause 0 on the jump", "[cpu][trap][alignment]") {
    InstructionTest test;
    test.writeCsr(CSR_MTVEC, HANDLER);
    test.setReg(5, 0xAAAA'5555);

    SECTION("JAL to pc + 6") {
        test.loadInstruction(jal(5, 6));
        u32 pc = test.getPC();
        test.execute();

        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_INSTRUCTION_ADDRESS_MISALIGNED);
        REQUIRE(test.readCsr(CSR_MEPC) == pc);
        REQUIRE(test.readCsr(CSR_MTVAL) == pc + 6);
        REQUIRE(test.getReg(5) == 0xAAAA'5555);
        REQUIRE(test.getPC() == HANDLER);
    }

    SECTION("JALR to a target = 2 (mod 4)") {
        test.setReg(1, DATA + 2);
        test.loadInstruction(jalr(5, 1, 0));
        u32 pc = test.getPC();
        test.execute();

        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_INSTRUCTION_ADDRESS_MISALIGNED);
        REQUIRE(test.readCsr(CSR_MEPC) == pc);
        REQUIRE(test.readCsr(CSR_MTVAL) == DATA + 2);
        REQUIRE(test.getReg(5) == 0xAAAA'5555);
    }

    SECTION("JALR to an odd target aligned after clearing bit 0: no trap") {
        test.setReg(1, DATA);
        test.loadInstruction(jalr(5, 1, 1));
        u32 pc = test.getPC();
        test.execute();

        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
        REQUIRE(test.getPC() == DATA);
        REQUIRE(test.getReg(5) == pc + 4);
    }

    SECTION("taken branch to pc + 6") {
        test.setReg(1, 7);
        test.setReg(2, 7);
        test.loadInstruction(branch(0b000, 1, 2, 6));   // BEQ x1, x2, +6
        u32 pc = test.getPC();
        test.execute();

        REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_INSTRUCTION_ADDRESS_MISALIGNED);
        REQUIRE(test.readCsr(CSR_MEPC) == pc);
        REQUIRE(test.readCsr(CSR_MTVAL) == pc + 6);
    }

    SECTION("the same branch not taken: no trap") {
        test.setReg(1, 7);
        test.setReg(2, 8);
        test.loadInstruction(branch(0b000, 1, 2, 6));   // BEQ x1, x2, +6
        test.execute();

        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
        REQUIRE(test.deltaPC() == 4);
    }
}

TEST_CASE("new.t with a misaligned entry raises cause 0 and uses no slot", "[cpu][trap][alignment][threads]") {
    InstructionTest test;
    test.writeCsr(CSR_MTVEC, HANDLER);
    test.setReg(2, 0xAAAA'5555);
    test.setReg(3, MMAP_CODE + 0x102);
    test.loadInstruction(0x0001810b);           // NEW.T x2, x3
    test.execute();

    REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_INSTRUCTION_ADDRESS_MISALIGNED);
    REQUIRE(test.readCsr(CSR_MTVAL) == MMAP_CODE + 0x102);
    REQUIRE(test.getReg(2) == 0xAAAA'5555);
    for (int tid = 1; tid < THREADS_COUNT; tid++) {
        REQUIRE(test.getCtx(tid).getState() == ThreadState::Free);
    }
}

TEST_CASE("mtvec and mepc bits 1:0 read 0", "[cpu][csr][alignment]") {
    InstructionTest test;
    test.writeCsr(CSR_MTVEC, 0x0000'0203);
    test.writeCsr(CSR_MEPC, 0x0000'1237);

    REQUIRE(test.readCsr(CSR_MTVEC) == 0x0000'0200);
    REQUIRE(test.readCsr(CSR_MEPC) == 0x0000'1234);
}
