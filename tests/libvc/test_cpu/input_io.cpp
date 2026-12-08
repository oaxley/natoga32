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
 * @brief	Tests - the input device through the CPU: register page, rights (12 3.2, 3.8)
 */

#include <catch2/catch_all.hpp>

#include "instruction_test.h"
#include "core/cpu/csr.h"
#include "core/input/input.h"
#include "vc/exceptions.h"

using namespace vc;

namespace
{

constexpr u32 TRAP_HANDLER = 0x0000'0200;
constexpr u32 USER = MMAP_CODE + 0x400;

constexpr u32 LW_X3_X1 = 0x0000A183;        // lw x3, 0(x1)
constexpr u32 LB_X3_X1 = 0x00008183;        // lb x3, 0(x1)
constexpr u32 LH_X3_X1 = 0x00009183;        // lh x3, 0(x1)
constexpr u32 SW_X2_X1 = 0x0020A023;        // sw x2, 0(x1)
constexpr u32 SB_X2_X1 = 0x00208023;        // sb x2, 0(x1)
constexpr u32 MRET     = 0x3020'0073;

struct InputCpuTest : InstructionTest
{
    Input input;

    InputCpuTest()
    {
        cpu.setInput(&input);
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
};

} // namespace


TEST_CASE("Input register page through the CPU, in M and in U (12 3.2, 3.8)", "[input][cpu]") {
    InputCpuTest test;
    const bool user = GENERATE(false, true);
    CAPTURE(user);

    test.run(LW_X3_X1, IO_INPUTS + INPUT_ID, 0, user);
    REQUIRE(test.cause() == 0);
    REQUIRE(test.getReg(3) == INPUT_ID_VALUE);

    // KEY_CHAR: the load removes the entry
    test.input.setKeyboardConnected(true);
    test.input.queueKeyChar('q');
    test.input.latch(640, 384);
    test.run(LW_X3_X1, IO_INPUTS + KEY_CHAR, 0, user);
    REQUIRE(test.cause() == 0);
    REQUIRE(test.getReg(3) == 'q');
    REQUIRE(test.input.keyCount() == 0);

    // the three registers that take stores
    test.run(SW_X2_X1, IO_INPUTS + INPUT_PAD_BASE + 2 * INPUT_PAD_SIZE + PAD_RUMBLE, 0x00FF'8040, user);
    REQUIRE(test.cause() == 0);
    REQUIRE(test.input.padRumble(2) == 0x8040);
    test.run(SW_X2_X1, IO_INPUTS + MOUSE_CTRL, 1, user);
    REQUIRE(test.cause() == 0);
    REQUIRE(test.input.mouseCaptureRequested());

    // faults: read-only store, reserved offset, byte / halfword, page 1
    test.run(SW_X2_X1, IO_INPUTS + INPUT_FRAME, 0, user);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    test.run(LW_X3_X1, IO_INPUTS + INPUT_REGS_END, 0, user);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    REQUIRE(test.getReg(3) == 0xAAAA);
    test.run(LB_X3_X1, IO_INPUTS + INPUT_ID, 0, user);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    test.run(LH_X3_X1, IO_INPUTS + INPUT_ID, 0, user);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    test.run(SB_X2_X1, IO_INPUTS + MOUSE_CTRL, 1, user);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    test.run(LW_X3_X1, IO_INPUTS + IO_PAGE_SIZE, 0, user);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    test.run(SW_X2_X1, IO_INPUTS + IO_PAGE_SIZE + MOUSE_CTRL, 1, user);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
}

TEST_CASE("Input page faults when no input device is attached", "[input][cpu]") {
    InputCpuTest test;
    test.cpu.setInput(nullptr);
    test.run(LW_X3_X1, IO_INPUTS + INPUT_ID);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
}
