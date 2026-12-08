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
 * @brief	Tests - the video register page through the CPU (09 4 step 5, 05 3.6)
 */

#include <catch2/catch_all.hpp>

#include "instruction_test.h"
#include "core/cpu/csr.h"
#include "core/video/video.h"
#include "vc/exceptions.h"

using namespace vc;

namespace
{

constexpr u32 TRAP_HANDLER = 0x0000'0200;
constexpr u32 USER = MMAP_CODE + 0x400;
constexpr u32 LW_X3_X1  = 0x0000A183;           // LW x3, 0(x1)
constexpr u32 LB_X3_X1  = 0x00008183;           // LB x3, 0(x1)
constexpr u32 SW_X2_X1  = 0x0020A023;           // SW x2, 0(x1)
constexpr u32 MRET      = 0x3020'0073;

struct VideoCpuTest : InstructionTest
{
    Video video;

    VideoCpuTest()
    {
        cpu.setVideo(&video);
        writeCsr(CSR_MTVEC, TRAP_HANDLER);
    }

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
};

}

TEST_CASE("Video registers through the CPU, in M and in U (09 3.3, decision 60)", "[video][cpu]") {
    VideoCpuTest test;
    const bool user = GENERATE(false, true);
    CAPTURE(user);

    test.run(LW_X3_X1, IO_VIDEO + VIDEO_ID, 0, user);
    REQUIRE(test.cause() == 0);
    REQUIRE(test.getReg(3) == VIDEO_ID_VALUE);

    test.run(SW_X2_X1, IO_VIDEO + VIDEO_BACKDROP, 0x1234'F00F, user);
    REQUIRE(test.cause() == 0);
    test.run(LW_X3_X1, IO_VIDEO + VIDEO_BACKDROP, 0, user);
    REQUIRE(test.getReg(3) == 0xF00F);

    test.run(SW_X2_X1, IO_VIDEO + VIDEO_STATUS, 1, user);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    test.run(LW_X3_X1, IO_VIDEO + 0x034, 0, user);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    REQUIRE(test.getReg(3) == 0xAAAA);
    test.run(LW_X3_X1, IO_VIDEO + IO_PAGE_SIZE, 0, user);       // page 1 is empty
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    test.run(LB_X3_X1, IO_VIDEO + VIDEO_ID, 0, user);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
}

TEST_CASE("Video RAM is plain RAM for the CPU (09 4 step 5)", "[video][cpu]") {
    VideoCpuTest test;
    test.run(SW_X2_X1, VRAM_OAM + 8, 0x0BAD'F00D, true);
    REQUIRE(test.cause() == 0);
    REQUIRE(test.mem.read32(VRAM_OAM + 8) == 0x0BAD'F00D);
}
