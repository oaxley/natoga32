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
 * @brief	Tests - MPU core: decoder, moves, integer unit, flow, loops, run control (11 step 4)
 */

#include <catch2/catch_all.hpp>

#include <bit>
#include <vector>

#include "core/mpu/mpu.h"
#include "core/mpu/mpu_float.h"

using namespace vc;
using namespace vc::mpu;

namespace
{

u32 bits(float f) { return std::bit_cast<u32>(f); }

constexpr u32 F(u32 n) { return REG_F0 + n; }
constexpr u32 I(u32 n) { return REG_I0 + n; }
constexpr u32 R(u32 n) { return REG_R0 + n; }
constexpr u32 N(u32 n) { return REG_N0 + n; }
constexpr u32 M(u32 n) { return REG_M0 + n; }
constexpr u32 IN(u32 n) { return REG_IN0 + n; }
constexpr u32 OUT(u32 n) { return REG_OUT0 + n; }

const u64 HALT = encodeL(OP_HALT);
const u64 NOP = encodeL(OP_NOP);

u64 li(u32 d, u32 imm) { return encodeL(OP_LI, d, 0, 0, imm); }

// load a program at 0 and start it; the first instruction runs at the next step
struct MpuTest
{
    Mpu mpu;

    void load(const std::vector<u64>& program, u32 at = 0)
    {
        for (size_t i = 0; i < program.size(); ++i) {
            mpu.p()[at + i] = program[i];
        }
    }

    void start(u32 pc = 0)
    {
        mpu.setStartPc(pc);
        REQUIRE_FALSE(mpu.control(MPU_CTRL_START));
        REQUIRE(mpu.running());
        REQUIRE_FALSE(mpu.step());              // the start cycle: nothing runs
    }

    // step until the run ends; returns the number of MPU cycles it took
    u32 run(u32 limit = 1'000'000)
    {
        for (u32 n = 1; n <= limit; ++n) {
            if (mpu.step() && !mpu.running()) {
                return n;
            }
        }
        FAIL("the MPU did not stop");
        return 0;
    }
};

} // namespace

TEST_CASE("MPU decode: encoding examples of isa.md", "[mpu][decode]")
{
    // the words written in docs/console/mpu/isa.md
    CHECK(encodeR(OP_FADD, F(0), F(1), F(2)) == 0x0100'1080'0000'0000);
    CHECK(encodeR(OP_FMAC, F(0), F(1), F(2), encodeMove(false, F(1), 0, MODE_INC),
                  encodeMove(false, F(2), 4, MODE_INC)) == 0x0400'1080'8104'8284);
    CHECK(encodeR(OP_FMSC, F(4), F(5), F(6), 0, encodeMove(true, F(4), 5, MODE_ADD_N)) == 0x0510'5180'0000'C4AC);
    CHECK(encodeR(OP_FCVT_X16, F(3), F(3), 8) == 0x110C'3200'0000'0000);
    CHECK(encodeR(OP_ADD, I(0), I(0), I(1)) == 0x2041'0440'0000'0000);
    CHECK(encodeL(OP_ADDI, I(0), I(0), 0, 1) == 0x3041'0000'0000'0001);
    CHECK(encodeR(OP_MOV, OUT(0), F(0)) == 0x2AE0'0000'0000'0000);
    CHECK(li(F(0), bits(1.0f)) == 0x3A00'0000'3F80'0000);
    CHECK(li(R(0), 0xFFFF'FFFF) == 0x3A60'0000'FFFF'FFFF);
    CHECK(encodeR(OP_MOVE, 0, 0, 0, encodeMove(true, F(5), 1, MODE_SUB_N)) == 0x4000'0000'C530'0000);
    CHECK(encodeL(OP_LOAD_X, I(2), 0, 0, 100) == 0x4148'0000'0000'0064);
    CHECK(encodeL(OP_JMP_R, 0, R(2)) == 0x5501'A000'0000'0000);
    CHECK(encodeL(OP_JCC, COND_LT, 0, 0, 0x20) == 0x5608'0000'0000'0020);
    CHECK(encodeL(OP_DO, 0, 0, 13, 100) == 0x5900'000D'0000'0064);
    CHECK(encodeL(OP_DO_I, 0, I(3), 13) == 0x5A01'300D'0000'0000);
    CHECK(encodeL(OP_REP, 0, 0, 0, 8) == 0x5C00'0000'0000'0008);
    CHECK(HALT == 0x5100'0000'0000'0000);

    Instr in = decode(0x0400'1080'8104'8284);
    REQUIRE(in.legal);
    CHECK(in.op == OP_FMAC);
    CHECK((in.x.valid && !in.x.store && in.x.reg == F(1) && in.x.rk == 0 && in.x.mode == MODE_INC));
    CHECK((in.y.valid && in.y.reg == F(2) && in.y.rk == 4));
}

TEST_CASE("MPU decode: illegal words", "[mpu][decode]")
{
    CHECK_FALSE(decode(0).legal);                                           // all-zero word
    CHECK_FALSE(decode(u64{0xFF} << 56).legal);                             // unknown opcode
    CHECK_FALSE(decode(encodeR(OP_FADD, I(0), F(1), F(2))).legal);          // class of d
    CHECK_FALSE(decode(encodeR(OP_ADD, I(0), F(1), I(2))).legal);           // class of a
    CHECK_FALSE(decode(encodeR(OP_FNEG, F(0), F(1), F(2))).legal);          // unused b not 0
    CHECK_FALSE(decode(encodeR(OP_FADD, F(0), F(1), F(2)) | (u64{1} << 32)).legal); // bits 37-32
    CHECK_FALSE(decode(encodeR(OP_FCVT_X16, F(0), F(1), 16)).legal);        // n > 15
    CHECK_FALSE(decode(encodeR(OP_FCVT_X32, F(0), F(1), 32)).legal);        // n > 31
    CHECK_FALSE(decode(encodeR(OP_MOV, IN(0), F(1))).legal);                // write to in
    CHECK_FALSE(decode(encodeR(OP_MOV, F(0), OUT(1))).legal);               // read of out
    CHECK_FALSE(decode(li(IN(3), 5)).legal);
    CHECK(decode(encodeR(OP_MOV, OUT(0), IN(1))).legal);
    CHECK_FALSE(decode(encodeL(OP_JCC, 8, 0, 0, 0)).legal);                 // condition
    CHECK_FALSE(decode(encodeL(OP_HALT, 0, 0, 0, 1)).legal);                // unused imm
    CHECK_FALSE(decode(encodeL(OP_JMP, 0, 0, 5, 1)).legal);                 // unused aux
    CHECK_FALSE(decode(encodeR(OP_FDIV, F(0), F(1), F(2), encodeMove(false, F(3), 0, 0))).legal);  // no moves
    CHECK_FALSE(decode(encodeR(OP_MOVE)).legal);                            // move with no move

    // move fields
    const u16 ok = encodeMove(false, F(1), 0, MODE_INC);
    CHECK(decode(encodeR(OP_MOVE, 0, 0, 0, ok)).legal);
    CHECK_FALSE(decode(encodeR(OP_MOVE, 0, 0, 0, ok | 1)).legal);           // bits 1-0
    CHECK_FALSE(decode(encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, F(1), 0, 5))).legal);    // mode
    CHECK_FALSE(decode(encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, R(1), 0, 0))).legal);    // reg class
    CHECK_FALSE(decode(encodeR(OP_MOVE, 0, 0, 0, 0x0100)).legal);           // v = 0, not all 0
    // dual move: X with r0-r3, Y with r4-r7; a single move takes any
    CHECK(decode(encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, F(1), 3, 0), encodeMove(false, F(2), 4, 0))).legal);
    CHECK_FALSE(decode(encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, F(1), 4, 0), encodeMove(false, F(2), 5, 0))).legal);
    CHECK_FALSE(decode(encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, F(1), 0, 0), encodeMove(false, F(2), 3, 0))).legal);
    CHECK(decode(encodeR(OP_MOVE, 0, 0, 0, 0, encodeMove(false, F(2), 0, 0))).legal);
}

TEST_CASE("MPU decode: double write", "[mpu][decode]")
{
    // d and a load to the same register
    CHECK_FALSE(decode(encodeR(OP_FADD, F(1), F(1), F(2), encodeMove(false, F(1), 0, 0))).legal);
    // two loads to one register
    CHECK_FALSE(decode(encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, F(3), 0, 0), encodeMove(false, F(3), 4, 0))).legal);
    // d is the address register a move updates
    CHECK_FALSE(decode(encodeR(OP_MOV, R(0), I(1), 0, encodeMove(false, I(2), 0, MODE_INC))).legal);
    CHECK(decode(encodeR(OP_MOV, R(0), I(1), 0, encodeMove(false, I(2), 0, MODE_PLAIN))).legal);
    // a store of d and a load into another register: fine; a plain (rk) does not write rk
    CHECK(decode(encodeR(OP_FADD, F(1), F(1), F(2), encodeMove(true, F(1), 0, 0))).legal);
    CHECK(decode(encodeR(OP_MOVE, 0, 0, 0, 0, encodeMove(false, I(4), 4, MODE_PLAIN))).legal);
    // cmp writes sr only
    CHECK(decode(encodeR(OP_CMP, 0, I(0), I(1), encodeMove(false, I(0), 0, 0))).legal);
}

TEST_CASE("MPU: reset state", "[mpu]")
{
    MpuTest t;
    t.mpu.setReg(F(3), 5);
    t.mpu.x()[7] = 9;
    t.mpu.p()[2] = NOP;
    t.mpu.reset();
    CHECK(t.mpu.reg(F(3)) == 0);
    CHECK(t.mpu.x()[7] == 0);
    CHECK(t.mpu.p()[2] == 0);
    CHECK(t.mpu.status() == 0);
    CHECK_FALSE(t.mpu.step());
}

TEST_CASE("MPU: start, halt, cycles", "[mpu]")
{
    MpuTest t;
    t.load({ NOP, NOP, HALT });
    t.start();
    CHECK_FALSE(t.mpu.step());
    CHECK_FALSE(t.mpu.step());
    CHECK(t.mpu.step());                        // halt raises HW_MPU at its cycle
    CHECK_FALSE(t.mpu.running());
    CHECK(t.mpu.errorCode() == MPU_ERR_OK);
    CHECK(t.mpu.cycles() == 3);
    CHECK(t.mpu.status() == 0);
}

TEST_CASE("MPU: refused starts", "[mpu]")
{
    MpuTest t;
    t.load({ NOP, encodeL(OP_JMP, 0, 0, 0, 0) });
    t.start();
    t.mpu.step();
    // start while running: code 1, the run goes on
    CHECK(t.mpu.control(MPU_CTRL_START));
    CHECK(t.mpu.running());
    CHECK(t.mpu.errorCode() == MPU_ERR_BUSY);
    CHECK(t.mpu.control(MPU_CTRL_STOP));
    CHECK(t.mpu.errorCode() == MPU_ERR_STOPPED);

    // reserved bit: code 2
    CHECK(t.mpu.control(MPU_CTRL_START | 0x10));
    CHECK_FALSE(t.mpu.running());
    CHECK(t.mpu.errorCode() == MPU_ERR_CTRL);

    // bad start PC: code 4
    t.mpu.setStartPc(MPU_P_WORDS);
    CHECK(t.mpu.control(MPU_CTRL_START));
    CHECK(t.mpu.errorCode() == MPU_ERR_PC);
}

TEST_CASE("MPU: illegal instruction and cleared P", "[mpu]")
{
    MpuTest t;
    t.start(5);
    CHECK(t.mpu.step());
    CHECK(t.mpu.errorCode() == MPU_ERR_ILLEGAL);
    CHECK(t.mpu.errorPc() == 5);
    CHECK((t.mpu.status() >> MPU_STATUS_ERROR_SHIFT & 0xFF) == MPU_ERR_ILLEGAL);
}

TEST_CASE("MPU: pc past the end of P", "[mpu]")
{
    MpuTest t;
    t.load({ NOP }, MPU_P_WORDS - 1);
    t.start(MPU_P_WORDS - 1);
    CHECK(t.mpu.step());
    CHECK(t.mpu.errorCode() == MPU_ERR_PC);
    CHECK(t.mpu.errorPc() == MPU_P_WORDS - 1);
}

TEST_CASE("MPU: stop", "[mpu]")
{
    MpuTest t;
    t.load({ NOP, NOP, NOP, HALT });
    t.start();
    t.mpu.step();
    CHECK(t.mpu.control(MPU_CTRL_STOP));
    CHECK_FALSE(t.mpu.running());
    CHECK(t.mpu.errorCode() == MPU_ERR_STOPPED);
    CHECK(t.mpu.errorPc() == 1);                // the instruction that would have run next
    CHECK_FALSE(t.mpu.control(MPU_CTRL_STOP));  // not running: nothing happens
}

TEST_CASE("MPU: registers kept between runs, sticky flags cleared", "[mpu]")
{
    MpuTest t;
    t.load({ encodeR(OP_FMUL, F(0), F(1), F(1)), HALT });
    t.mpu.setReg(F(1), 0x7F7F'FFFF);
    t.start();
    t.run();
    CHECK(t.mpu.reg(F(0)) == 0x7F80'0000);
    CHECK(t.mpu.status() == MPU_STATUS_OF);
    t.mpu.setReg(F(1), bits(2.0f));
    t.start();
    t.run();
    CHECK(t.mpu.reg(F(0)) == bits(4.0f));
    CHECK(t.mpu.status() == 0);
}

TEST_CASE("MPU: float ALU through the core", "[mpu]")
{
    MpuTest t;
    t.load({
        li(F(1), bits(1.5f)),
        li(F(2), bits(2.0f)),
        encodeR(OP_FADD, F(3), F(1), F(2)),         // 3.5
        encodeR(OP_FMAC, F(3), F(1), F(2)),         // 6.5
        encodeR(OP_FCVT_X16, F(4), F(3), 8),        // 0x0680
        encodeR(OP_FPACK, F(5), F(4), F(4)),
        encodeR(OP_FCMP, 0, F(1), F(2)),
        encodeR(OP_MOV, OUT(0), F(3)),
        HALT,
    });
    t.start();
    CHECK(t.run() == 9);
    CHECK(t.mpu.reg(F(3)) == bits(6.5f));
    CHECK(t.mpu.reg(F(5)) == 0x0680'0680);
    CHECK(t.mpu.reg(OUT(0)) == bits(6.5f));
    CHECK(t.mpu.sr() == SR_N);
}

TEST_CASE("MPU: integer unit", "[mpu]")
{
    MpuTest t;
    t.load({
        li(I(0), 7),
        encodeL(OP_ADDI, I(1), I(0), 0, 0xFFFF'FFFE),   // 5
        encodeR(OP_MUL, I(2), I(1), I(0)),              // 35
        encodeL(OP_SLLI, I(3), I(0), 0, 33),            // shift 1: 14
        li(I(4), 0x8000'0000),
        encodeL(OP_SRAI, I(5), I(4), 0, 4),             // 0xF800_0000
        encodeL(OP_SRLI, I(6), I(4), 0, 4),             // 0x0800_0000
        encodeL(OP_CMPI, 0, I(4), 0, 1),                // negative < 1: N
        encodeR(OP_MOV, R(0), I(4)),                    // low 16 bits: 0
        li(N(1), 0x1234'5678),                          // 0x5678
        encodeR(OP_MOV, OUT(1), IN(2)),
        HALT,
    });
    t.start();
    t.run();
    CHECK(t.mpu.reg(I(1)) == 5);
    CHECK(t.mpu.reg(I(2)) == 35);
    CHECK(t.mpu.reg(I(3)) == 14);
    CHECK(t.mpu.reg(I(5)) == 0xF800'0000);
    CHECK(t.mpu.reg(I(6)) == 0x0800'0000);
    CHECK(t.mpu.sr() == SR_N);
    CHECK(t.mpu.reg(R(0)) == 0);
    CHECK(t.mpu.reg(N(1)) == 0x5678);
    CHECK(t.mpu.reg(OUT(1)) == 0);
}

TEST_CASE("MPU: moves and addressing modes", "[mpu]")
{
    MpuTest t;
    for (u32 i = 0; i < 16; ++i) {
        t.mpu.x()[i] = 100 + i;
        t.mpu.y()[i] = 200 + i;
    }
    t.load({
        li(R(0), 2), li(R(4), 5), li(N(0), 3), li(R(1), 10),
        // dual load in one cycle
        encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, I(0), 0, MODE_INC), encodeMove(false, I(1), 4, MODE_DEC)),
        encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, I(2), 0, MODE_ADD_N)),     // x[3], r0 = 6
        encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, I(3), 0, MODE_SUB_N)),     // x[6], r0 = 3
        encodeR(OP_MOVE, 0, 0, 0, encodeMove(true, I(0), 1, MODE_PLAIN)),      // x[10] = 102
        encodeL(OP_LOAD_Y, I(4), 0, 0, 15),
        encodeL(OP_STORE_Y, I(1), 0, 0, 0),                                    // y[0] = 205
        HALT,
    });
    t.start();
    t.run();
    CHECK(t.mpu.reg(I(0)) == 102);
    CHECK(t.mpu.reg(I(1)) == 205);
    CHECK(t.mpu.reg(R(4)) == 4);
    CHECK(t.mpu.reg(I(2)) == 103);
    CHECK(t.mpu.reg(I(3)) == 106);
    CHECK(t.mpu.reg(R(0)) == 3);
    CHECK(t.mpu.reg(R(1)) == 10);
    CHECK(t.mpu.x()[10] == 102);
    CHECK(t.mpu.reg(I(4)) == 215);
    CHECK(t.mpu.y()[0] == 205);
}

TEST_CASE("MPU: reads before writes with parallel loads", "[mpu]")
{
    MpuTest t;
    t.mpu.x()[0] = bits(10.0f);
    t.mpu.y()[0] = bits(20.0f);
    t.mpu.setReg(F(1), bits(2.0f));
    t.mpu.setReg(F(2), bits(3.0f));
    t.mpu.setReg(F(0), bits(1.0f));
    t.load({
        encodeR(OP_FMAC, F(0), F(1), F(2), encodeMove(false, F(1), 0, MODE_INC), encodeMove(false, F(2), 4, MODE_INC)),
        HALT,
    });
    t.start();
    t.run();
    CHECK(t.mpu.reg(F(0)) == bits(7.0f));       // old f1 and f2: 1 + 2 * 3
    CHECK(t.mpu.reg(F(1)) == bits(10.0f));
    CHECK(t.mpu.reg(F(2)) == bits(20.0f));
    CHECK(t.mpu.reg(R(0)) == 1);
    CHECK(t.mpu.reg(R(4)) == 1);
}

TEST_CASE("MPU: store of a register the instruction writes", "[mpu]")
{
    MpuTest t;
    t.mpu.setReg(F(1), bits(4.0f));
    t.load({
        encodeR(OP_FADD, F(1), F(1), F(1), encodeMove(true, F(1), 0, MODE_PLAIN)),
        HALT,
    });
    t.start();
    t.run();
    CHECK(t.mpu.x()[0] == bits(4.0f));          // the value read at the start
    CHECK(t.mpu.reg(F(1)) == bits(8.0f));
}

TEST_CASE("MPU: modulo addressing", "[mpu]")
{
    MpuTest t;
    // a buffer of 5 words at 8-12 (base = multiple of 8)
    t.load({
        li(M(0), 5), li(R(0), 11), li(N(0), 3),
        encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, I(0), 0, MODE_INC)),       // 11 -> 12
        encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, I(0), 0, MODE_INC)),       // 12 -> 8
        encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, I(0), 0, MODE_DEC)),       // 8 -> 12
        encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, I(0), 0, MODE_ADD_N)),     // 12 -> 10
        encodeR(OP_MOV, I(1), R(0)),
        encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, I(0), 0, MODE_SUB_N)),     // 10 -> 12
        HALT,
    });
    t.start();
    t.run();
    CHECK(t.mpu.reg(I(1)) == 10);
    CHECK(t.mpu.reg(R(0)) == 12);
}

TEST_CASE("MPU: linear update wraps at 16 bits, the access checks the range", "[mpu]")
{
    MpuTest t;
    t.load({
        li(R(0), 0),
        encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, I(0), 0, MODE_DEC)),       // r0 = 0xFFFF
        encodeR(OP_MOVE, 0, 0, 0, encodeMove(false, I(0), 0, MODE_PLAIN)),     // x[0xFFFF]: error 5
        HALT,
    });
    t.start();
    t.run();
    CHECK(t.mpu.reg(R(0)) == 0xFFFF);
    CHECK(t.mpu.errorCode() == MPU_ERR_ADDRESS);
    CHECK(t.mpu.errorPc() == 2);

    t.load({ encodeL(OP_LOAD_X, I(0), 0, 0, MPU_X_WORDS) });
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_ADDRESS);
}

TEST_CASE("MPU: jumps and conditions", "[mpu]")
{
    MpuTest t;
    // count i0 from 0 to 5 with a backward jcc
    t.load({
        li(I(0), 0),
        encodeL(OP_ADDI, I(0), I(0), 0, 1),         // 1
        encodeL(OP_CMPI, 0, I(0), 0, 5),
        encodeL(OP_JCC, COND_LT, 0, 0, 1),
        li(R(2), 7),
        encodeL(OP_JMP_R, 0, R(2)),
        HALT,                                       // skipped
        encodeL(OP_JMP, 0, 0, 0, 9),
        HALT,                                       // skipped
        encodeR(OP_FCMP, 0, F(0), F(1)),            // f0 = NaN: unordered
        encodeL(OP_JCC, COND_GE, 0, 0, 0),          // not taken
        encodeL(OP_JCC, COND_NE, 0, 0, 13),         // taken
        HALT,
        encodeR(OP_MOV, OUT(0), I(0)),
        HALT,
    });
    t.mpu.setReg(F(0), CANONICAL_NAN);
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_OK);
    CHECK(t.mpu.reg(OUT(0)) == 5);
    CHECK(t.mpu.status() == MPU_STATUS_NV);

    t.load({ encodeL(OP_JMP, 0, 0, 0, MPU_P_WORDS) });
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_PC);
    CHECK(t.mpu.errorPc() == 0);
}

TEST_CASE("MPU: jsr and rts", "[mpu]")
{
    MpuTest t;
    t.load({
        encodeL(OP_JSR, 0, 0, 0, 10),
        encodeR(OP_MOV, OUT(0), I(0)),
        HALT,
    });
    t.load({ li(I(0), 42), encodeL(OP_RTS) }, 10);
    t.start();
    CHECK(t.run() == 5);
    CHECK(t.mpu.reg(OUT(0)) == 42);
    CHECK(t.mpu.stackDepth() == 0);

    t.load({ encodeL(OP_RTS) });
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_UNDERFLOW);
}

TEST_CASE("MPU: system stack overflow", "[mpu]")
{
    MpuTest t;
    t.load({ encodeL(OP_JSR, 0, 0, 0, 0) });    // calls itself
    t.start();
    CHECK(t.run() == MPU_STACK_DEPTH + 1);
    CHECK(t.mpu.errorCode() == MPU_ERR_OVERFLOW);
}

TEST_CASE("MPU: do loops", "[mpu]")
{
    MpuTest t;
    // i0 += 1, 1000 times: 1 cycle to set up, 0 per pass
    t.load({
        encodeL(OP_DO, 0, 0, 2, 1000),
        encodeL(OP_ADDI, I(0), I(0), 0, 1),
        HALT,
    });
    t.start();
    CHECK(t.run() == 1 + 1000 + 1);
    CHECK(t.mpu.reg(I(0)) == 1000);
    CHECK(t.mpu.stackDepth() == 0);
    CHECK(t.mpu.la() == 0);

    // count 0 skips the body
    t.mpu.setReg(I(0), 0);
    t.load({ encodeL(OP_DO, 0, 0, 2, 0) });
    t.start();
    CHECK(t.run() == 2);
    CHECK(t.mpu.reg(I(0)) == 0);

    // count from a register, 1 pass
    t.mpu.setReg(I(3), 1);
    t.load({ encodeL(OP_DO_I, 0, I(3), 2) });
    t.start();
    t.run();
    CHECK(t.mpu.reg(I(0)) == 1);
}

TEST_CASE("MPU: nested do loops", "[mpu]")
{
    MpuTest t;
    t.load({
        encodeL(OP_DO, 0, 0, 4, 3),
        encodeL(OP_DO, 0, 0, 3, 4),
        encodeL(OP_ADDI, I(0), I(0), 0, 1),         // inner body, ends both loops
        encodeL(OP_ADDI, I(1), I(1), 0, 1),         // outer body end
        HALT,
    });
    t.start();
    t.run();
    CHECK(t.mpu.reg(I(0)) == 12);
    CHECK(t.mpu.reg(I(1)) == 3);

    // two loops ending on the same instruction
    t.mpu.setReg(I(0), 0);
    t.load({
        encodeL(OP_DO, 0, 0, 3, 3),
        encodeL(OP_DO, 0, 0, 3, 4),
        encodeL(OP_ADDI, I(0), I(0), 0, 1),
        HALT,
    });
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_OK);
    CHECK(t.mpu.reg(I(0)) == 12);
}

TEST_CASE("MPU: do nested 16 deep, then the 17th overflows", "[mpu]")
{
    MpuTest t;
    std::vector<u64> program;
    for (u32 i = 0; i < 16; ++i) {
        program.push_back(encodeL(OP_DO, 0, 0, 20, 1));
    }
    program.insert(program.end(), 4, NOP);     // 16-19: the innermost body
    t.load(program);
    t.load({ HALT }, 20);
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_OK);

    program.insert(program.begin(), encodeL(OP_DO, 0, 0, 20, 1));
    t.load(program);
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_OVERFLOW);
    CHECK(t.mpu.errorPc() == 16);
}

TEST_CASE("MPU: enddo leaves a loop", "[mpu]")
{
    MpuTest t;
    t.load({
        encodeL(OP_DO, 0, 0, 5, 100),
        encodeL(OP_ADDI, I(0), I(0), 0, 1),
        encodeL(OP_CMPI, 0, I(0), 0, 3),
        encodeL(OP_JCC, COND_EQ, 0, 0, 6),
        NOP,
        HALT,
        encodeL(OP_ENDDO),
        encodeL(OP_JMP, 0, 0, 0, 5),
    });
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_OK);
    CHECK(t.mpu.reg(I(0)) == 3);
    CHECK(t.mpu.stackDepth() == 0);
    CHECK(t.mpu.la() == 0);

    t.load({ encodeL(OP_ENDDO) });
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_UNDERFLOW);
}

TEST_CASE("MPU: rts and enddo on the wrong entry", "[mpu]")
{
    MpuTest t;
    t.load({ encodeL(OP_DO, 0, 0, 3, 2), encodeL(OP_RTS), NOP });
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_ILLEGAL);

    t.load({ encodeL(OP_JSR, 0, 0, 0, 2), NOP, encodeL(OP_ENDDO) });
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_ILLEGAL);
}

TEST_CASE("MPU: do rules", "[mpu]")
{
    MpuTest t;
    // empty body
    t.load({ encodeL(OP_DO, 0, 0, 1, 5) });
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_ILLEGAL);

    // a jump as the last instruction of the body
    t.load({ encodeL(OP_DO, 0, 0, 2, 5), encodeL(OP_JMP, 0, 0, 0, 0), HALT });
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_ILLEGAL);
    CHECK(t.mpu.errorPc() == 1);
}

TEST_CASE("MPU: rep", "[mpu]")
{
    MpuTest t;
    t.load({
        encodeL(OP_REP, 0, 0, 0, 10),
        encodeL(OP_ADDI, I(0), I(0), 0, 2),
        HALT,
    });
    t.start();
    CHECK(t.run() == 1 + 10 + 1);
    CHECK(t.mpu.reg(I(0)) == 20);

    // rep 0 skips; rep ik
    t.mpu.setReg(I(0), 0);
    t.load({ encodeL(OP_REP, 0, 0, 0, 0), encodeL(OP_ADDI, I(0), I(0), 0, 2), HALT });
    t.start();
    CHECK(t.run() == 2);
    CHECK(t.mpu.reg(I(0)) == 0);

    t.mpu.setReg(I(5), 3);
    t.load({ encodeL(OP_REP_I, 0, I(5)), encodeL(OP_ADDI, I(0), I(0), 0, 2), HALT });
    t.start();
    t.run();
    CHECK(t.mpu.reg(I(0)) == 6);

    // flow after rep is illegal
    t.load({ encodeL(OP_REP, 0, 0, 0, 2), HALT });
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_ILLEGAL);
    CHECK(t.mpu.errorPc() == 1);
}

TEST_CASE("MPU: rep inside a do keeps the loop count", "[mpu]")
{
    MpuTest t;
    t.load({
        encodeL(OP_DO, 0, 0, 4, 3),
        encodeL(OP_REP, 0, 0, 0, 4),
        encodeL(OP_ADDI, I(0), I(0), 0, 1),
        encodeL(OP_ADDI, I(1), I(1), 0, 1),
        HALT,
    });
    t.start();
    t.run();
    CHECK(t.mpu.reg(I(0)) == 12);
    CHECK(t.mpu.reg(I(1)) == 3);
}

TEST_CASE("MPU: rep as the last instruction of a do body", "[mpu]")
{
    MpuTest t;
    t.load({ encodeL(OP_DO, 0, 0, 2, 3), encodeL(OP_REP, 0, 0, 0, 2), NOP, HALT });
    t.start();
    t.run();
    CHECK(t.mpu.errorCode() == MPU_ERR_ILLEGAL);
}

TEST_CASE("MPU: stop during rep", "[mpu]")
{
    MpuTest t;
    t.mpu.setReg(I(0), 0);
    t.load({ encodeL(OP_REP, 0, 0, 0, 10), encodeL(OP_ADDI, I(0), I(0), 0, 1), HALT });
    t.start();
    t.mpu.step();                               // rep
    t.mpu.step();                               // pass 1
    t.mpu.step();                               // pass 2
    CHECK(t.mpu.control(MPU_CTRL_STOP));
    CHECK(t.mpu.reg(I(0)) == 2);
    CHECK(t.mpu.lc() == 8);
    CHECK(t.mpu.errorPc() == 1);
}

TEST_CASE("MPU: signal", "[mpu]")
{
    MpuTest t;
    t.load({ encodeL(OP_SIGNAL), NOP, HALT });
    t.start();
    CHECK(t.mpu.step());                        // signal raises HW_MPU, the run goes on
    CHECK(t.mpu.running());
    CHECK(t.mpu.signalPending());
    CHECK(t.mpu.status() == (MPU_STATUS_RUNNING | MPU_STATUS_SIGNAL));
    CHECK_FALSE(t.mpu.control(MPU_CTRL_CLEAR_SIGNAL));
    CHECK_FALSE(t.mpu.signalPending());
    CHECK_FALSE(t.mpu.step());
    CHECK(t.mpu.step());
}

TEST_CASE("MPU: wait and doorbell", "[mpu]")
{
    MpuTest t;
    t.load({ encodeL(OP_WAIT), encodeR(OP_MOV, OUT(0), IN(0)), HALT });

    SECTION("doorbell after the wait") {
        t.start();
        CHECK_FALSE(t.mpu.step());
        CHECK(t.mpu.waiting());
        CHECK(t.mpu.status() == (MPU_STATUS_RUNNING | MPU_STATUS_WAITING));
        for (int i = 0; i < 5; ++i) {
            CHECK_FALSE(t.mpu.step());
        }
        CHECK(t.mpu.cycles() == 6);
        t.mpu.setReg(IN(0), 77);
        t.mpu.control(MPU_CTRL_DOORBELL);
        CHECK_FALSE(t.mpu.step());              // the wait ends, doorbell cleared
        CHECK_FALSE(t.mpu.waiting());
        CHECK_FALSE(t.mpu.doorbell());
        t.run();
        CHECK(t.mpu.reg(OUT(0)) == 77);
        CHECK(t.mpu.cycles() == 9);
    }

    SECTION("doorbell before the wait") {
        t.start();
        t.mpu.control(MPU_CTRL_DOORBELL);
        CHECK_FALSE(t.mpu.step());
        CHECK_FALSE(t.mpu.waiting());
        CHECK_FALSE(t.mpu.doorbell());
        CHECK(t.run() == 2);
    }

    SECTION("a start clears the doorbell") {
        t.mpu.control(MPU_CTRL_DOORBELL);
        t.start();
        CHECK_FALSE(t.mpu.step());
        CHECK(t.mpu.waiting());
    }

    SECTION("stop in wait") {
        t.start();
        t.mpu.step();
        CHECK(t.mpu.control(MPU_CTRL_STOP));
        CHECK_FALSE(t.mpu.waiting());
        CHECK(t.mpu.errorPc() == 0);
    }

    SECTION("start and doorbell in one store") {
        t.mpu.setStartPc(0);
        t.mpu.control(MPU_CTRL_START | MPU_CTRL_DOORBELL);
        t.mpu.step();
        CHECK_FALSE(t.mpu.step());
        CHECK_FALSE(t.mpu.waiting());
    }
}

TEST_CASE("MPU: special functions through the core", "[mpu][special]")
{
    MpuTest t;
    t.load({
        encodeR(OP_FDIV, F(0), F(1), F(2)),
        encodeR(OP_FRCP, F(3), F(2)),
        encodeR(OP_FSQRT, F(4), F(1)),
        encodeR(OP_FRSQRT, F(5), F(1)),
        encodeR(OP_FSIN, F(6), F(7)),
        encodeR(OP_FCOS, F(8), F(7)),
        HALT,
    });
    t.mpu.setReg(F(1), bits(9.0f));
    t.mpu.setReg(F(2), bits(4.0f));
    t.mpu.setReg(F(7), 0);
    t.start();
    // 6 + 4 + 6 + 8 + 2 + 2 + halt
    CHECK(t.run() == 29);
    CHECK(t.mpu.cycles() == 29);
    CHECK(t.mpu.reg(F(0)) == bits(2.25f));
    CHECK(t.mpu.reg(F(3)) == bits(0.25f));
    CHECK(t.mpu.reg(F(4)) == bits(3.0f));
    CHECK(t.mpu.reg(F(5)) == bits(1.0f / 3.0f));
    CHECK(t.mpu.reg(F(6)) == 0);
    CHECK(t.mpu.reg(F(8)) == bits(1.0f));
    CHECK(t.mpu.status() == 0);
}

TEST_CASE("MPU: special function result at its last cycle", "[mpu][special]")
{
    MpuTest t;
    t.load({ encodeR(OP_FDIV, F(0), F(1), F(2)), HALT });
    t.mpu.setReg(F(1), bits(1.0f));
    t.mpu.setReg(F(2), bits(2.0f));
    t.start();
    for (int c = 1; c < 6; ++c) {
        CHECK_FALSE(t.mpu.step());
        CHECK(t.mpu.reg(F(0)) == 0);
    }
    CHECK_FALSE(t.mpu.step());
    CHECK(t.mpu.reg(F(0)) == bits(0.5f));
}

TEST_CASE("MPU: sticky flags of the special functions", "[mpu][special]")
{
    MpuTest t;
    t.load({ encodeR(OP_FDIV, F(0), F(1), F(2)), encodeR(OP_FSQRT, F(3), F(4)), HALT });
    t.mpu.setReg(F(1), bits(1.0f));
    t.mpu.setReg(F(2), 0);
    t.mpu.setReg(F(4), bits(-1.0f));
    t.start();
    t.run();
    CHECK(t.mpu.reg(F(0)) == 0x7F80'0000);
    CHECK(t.mpu.reg(F(3)) == CANONICAL_NAN);
    CHECK(t.mpu.status() == (MPU_STATUS_DZ | MPU_STATUS_NV));
}

TEST_CASE("MPU: stop during a special function drops it", "[mpu][special]")
{
    MpuTest t;
    t.load({ NOP, encodeR(OP_FRSQRT, F(0), F(1)), HALT });
    t.mpu.setReg(F(1), bits(4.0f));
    t.start();
    t.mpu.step();                               // nop
    for (int c = 0; c < 7; ++c) {
        CHECK_FALSE(t.mpu.step());              // 7 of the 8 cycles
    }
    CHECK(t.mpu.control(MPU_CTRL_STOP));
    CHECK(t.mpu.errorCode() == MPU_ERR_STOPPED);
    CHECK(t.mpu.errorPc() == 1);
    CHECK(t.mpu.reg(F(0)) == 0);                // never written
    // the next run starts clean, not in the middle of the dropped instruction
    t.load({ HALT });
    t.start();
    CHECK(t.mpu.step());
    CHECK(t.mpu.cycles() == 1);
}

TEST_CASE("MPU registers: loads (11 3.6)", "[mpu][regs]")
{
    MpuTest t;
    u32 v = 0xAAAA;
    CHECK(t.mpu.readRegister(MPU_ID, 4, v));
    CHECK(v == MPU_ID_VALUE);
    CHECK(t.mpu.readRegister(MPU_CTRL, 4, v));
    CHECK(v == 0);                                      // always reads 0

    bool event = false;
    CHECK(t.mpu.writeRegister(MPU_PC, 4, 0x1234, event));
    CHECK_FALSE(event);
    CHECK(t.mpu.readRegister(MPU_PC, 4, v));
    CHECK(v == 0x1234);                                 // the value written, any value

    for (u32 n = 0; n < MPU_MAILBOX; ++n) {
        CHECK(t.mpu.writeRegister(MPU_IN0 + 4 * n, 4, 100 + n, event));
        CHECK(t.mpu.reg(IN(n)) == 100 + n);
        CHECK(t.mpu.readRegister(MPU_IN0 + 4 * n, 4, v));
        CHECK(v == 100 + n);
        t.mpu.setReg(OUT(n), 200 + n);
        CHECK(t.mpu.readRegister(MPU_OUT0 + 4 * n, 4, v));
        CHECK(v == 200 + n);
    }

    // a run with an error: status, error PC, cycles
    t.load({ NOP, NOP, encodeR(OP_FADD, F(0), F(1), F(1)), 0 }, 0);
    t.mpu.setReg(F(1), 0x7F7F'FFFF);
    t.start();
    t.run();
    CHECK(t.mpu.readRegister(MPU_STATUS, 4, v));
    CHECK(v == ((MPU_ERR_ILLEGAL << MPU_STATUS_ERROR_SHIFT) | MPU_STATUS_OF));
    CHECK(t.mpu.readRegister(MPU_ERROR_PC, 4, v));
    CHECK(v == 3);
    CHECK(t.mpu.readRegister(MPU_CYCLES, 4, v));
    CHECK(v == 4);
}

TEST_CASE("MPU registers: refused accesses (11 3.6)", "[mpu][regs]")
{
    MpuTest t;
    u32 v = 0;
    bool event = false;
    // read-only registers
    for (u32 off : { MPU_ID, MPU_STATUS, MPU_ERROR_PC, MPU_CYCLES, MPU_OUT0, MPU_OUT0 + 28 }) {
        CAPTURE(off);
        CHECK_FALSE(t.mpu.writeRegister(off, 4, 0, event));
    }
    // reserved offsets, sizes, alignment
    for (u32 off : { 0x018u, 0x01Cu, MPU_REGS_END, 0xFFCu, 0x1000u }) {
        CAPTURE(off);
        CHECK_FALSE(t.mpu.readRegister(off, 4, v));
        CHECK_FALSE(t.mpu.writeRegister(off, 4, 0, event));
    }
    CHECK_FALSE(t.mpu.readRegister(MPU_ID, 1, v));
    CHECK_FALSE(t.mpu.readRegister(MPU_ID, 2, v));
    CHECK_FALSE(t.mpu.writeRegister(MPU_IN0, 1, 0, event));
    CHECK_FALSE(t.mpu.readRegister(MPU_IN0 + 2, 4, v));
    CHECK_FALSE(event);
}

TEST_CASE("MPU registers: MPU_CTRL acts and reports the event", "[mpu][regs]")
{
    MpuTest t;
    t.load({ NOP, HALT });
    bool event = true;
    CHECK(t.mpu.writeRegister(MPU_CTRL, 4, MPU_CTRL_START, event));
    CHECK_FALSE(event);
    CHECK(t.mpu.running());
    CHECK(t.mpu.writeRegister(MPU_CTRL, 4, MPU_CTRL_STOP, event));
    CHECK(event);
    CHECK(t.mpu.errorCode() == MPU_ERR_STOPPED);
    // a reserved bit: refused start, still a completed store, event raised
    CHECK(t.mpu.writeRegister(MPU_CTRL, 4, MPU_CTRL_START | 0x100, event));
    CHECK(event);
    CHECK(t.mpu.errorCode() == MPU_ERR_CTRL);
}

TEST_CASE("MPU run(n): stops at the cycle of the event", "[mpu][run]")
{
    MpuTest t;
    bool event = false;

    SECTION("not running: every cycle passes, nothing happens") {
        CHECK(t.mpu.run(50, event) == 50);
        CHECK_FALSE(event);
        CHECK(t.mpu.cycles() == 0);
    }

    SECTION("halt: stops after its cycle") {
        std::vector<u64> prog(9, NOP);
        prog.push_back(HALT);
        t.load(prog);
        t.start();
        CHECK(t.mpu.run(1000, event) == 10);
        CHECK(event);
        CHECK_FALSE(t.mpu.running());
        CHECK(t.mpu.cycles() == 10);
    }

    SECTION("no event within n: n cycles") {
        t.load({ NOP, NOP, NOP, NOP, HALT });
        t.start();
        CHECK(t.mpu.run(3, event) == 3);
        CHECK_FALSE(event);
        CHECK(t.mpu.running());
        CHECK(t.mpu.run(10, event) == 2);
        CHECK(event);
    }

    SECTION("signal: stops at its cycle, the MPU goes on") {
        t.load({ NOP, encodeL(OP_SIGNAL), NOP, HALT });
        t.start();
        CHECK(t.mpu.run(1000, event) == 2);
        CHECK(event);
        CHECK(t.mpu.running());
        CHECK(t.mpu.signalPending());
        CHECK(t.mpu.run(1000, event) == 2);
        CHECK(event);
        CHECK_FALSE(t.mpu.running());
    }

    SECTION("wait: the cycles keep counting") {
        t.load({ encodeL(OP_WAIT), HALT });
        t.start();
        CHECK(t.mpu.run(100'000, event) == 100'000);
        CHECK_FALSE(event);
        CHECK(t.mpu.waiting());
        CHECK(t.mpu.cycles() == 100'000);
    }

    SECTION("a long loop gives the same cycles as step by step") {
        t.load({ encodeL(OP_DO, 0, 0, 2, 100'000), NOP, HALT });
        t.start();
        CHECK(t.mpu.run(1'000'000, event) == 100'002);
        CHECK(event);
    }
}
