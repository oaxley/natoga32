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
