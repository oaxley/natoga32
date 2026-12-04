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
 * @brief	Virtual Console - MPU decoder: the 64-bit encoding of docs/console/mpu/isa.md
 */
#pragma once

// program-specific headers
#include "vc/types.h"


namespace vc::mpu {

// register numbers (isa.md "Registers")
constexpr u32 REG_F0 = 0;
constexpr u32 REG_I0 = 16;
constexpr u32 REG_R0 = 24;
constexpr u32 REG_N0 = 32;
constexpr u32 REG_M0 = 40;
constexpr u32 REG_IN0 = 48;
constexpr u32 REG_OUT0 = 56;
constexpr u32 REG_COUNT = 64;

// opcodes
enum Op : u8
{
    OP_FADD = 0x01, OP_FSUB, OP_FMUL, OP_FMAC, OP_FMSC, OP_FNEG, OP_FABS, OP_FMOV, OP_FCLR,
    OP_FMIN, OP_FMAX, OP_FFLOOR, OP_FFRAC, OP_FCMP, OP_FTST,
    OP_FCVT_X32 = 0x10, OP_FCVT_X16, OP_FPACK, OP_FCVT_F32, OP_FCVT_F16, OP_FCVT_F16H,
    OP_FDIV = 0x18, OP_FRCP, OP_FSQRT, OP_FRSQRT, OP_FSIN, OP_FCOS,
    OP_ADD = 0x20, OP_SUB, OP_AND, OP_OR, OP_XOR, OP_SLL, OP_SRL, OP_SRA, OP_MUL, OP_CMP, OP_MOV,
    OP_ADDI = 0x30, OP_SUBI, OP_ANDI, OP_ORI, OP_XORI, OP_SLLI, OP_SRLI, OP_SRAI, OP_MULI, OP_CMPI, OP_LI,
    OP_MOVE = 0x40, OP_LOAD_X, OP_STORE_X, OP_LOAD_Y, OP_STORE_Y,
    OP_NOP = 0x50, OP_HALT, OP_SIGNAL, OP_WAIT, OP_JMP, OP_JMP_R, OP_JCC, OP_JSR, OP_RTS,
    OP_DO, OP_DO_I, OP_ENDDO, OP_REP, OP_REP_I,
};

// jcc conditions (d field)
enum Cond : u8 { COND_EQ, COND_NE, COND_LT, COND_GE, COND_LE, COND_GT, COND_UN, COND_OR, COND_COUNT };

// addressing modes of a move field
enum Mode : u8 { MODE_PLAIN, MODE_INC, MODE_DEC, MODE_ADD_N, MODE_SUB_N, MODE_COUNT };

struct Move
{
    bool valid = false;         //< v: the move is present
    bool store = false;         //< s: register to memory
    u8 reg = 0;                 //< data register (0-23)
    u8 rk = 0;                  //< address register r0-r7
    u8 mode = MODE_PLAIN;

    bool updates() const { return valid && mode != MODE_PLAIN; }
};

struct Instr
{
    bool legal = false;         //< false: illegal instruction (error 3)
    u8 op = 0;
    u8 d = 0;
    u8 a = 0;
    u8 b = 0;                   //< register, or the fraction bits n of a conversion
    u16 aux = 0;                //< do: end address
    u32 imm = 0;
    Move x;                     //< move on X memory
    Move y;                     //< move on Y memory
    u8 cycles = 1;              //< 1, or the cost of a special function
};

/// Decode one P word. Checks every rule that the word alone decides: opcode, unused fields 0,
/// register classes, move fields, n ranges, condition, and the double write (isa.md)
Instr decode(u64 word);

/// true for the flow instructions (halt to rep ik, 0x51-0x5D): illegal after `rep`
constexpr bool isFlowAfterRep(u8 op) { return op >= OP_HALT && op <= OP_REP_I; }

/// true for the instructions that cannot end a do body: jumps, jsr, rts, do, rep, enddo
constexpr bool isFlowEndOfLoop(u8 op) { return op >= OP_JMP && op <= OP_REP_I; }

/// encoding helpers (tests, and the shared vectors of 11 step 8)
constexpr u16 encodeMove(bool store, u32 reg, u32 rk, u32 mode)
{
    return static_cast<u16>(0x8000 | (store ? 0x4000 : 0) | (reg << 8) | (rk << 5) | (mode << 2));
}

constexpr u64 encodeR(u32 op, u32 d = 0, u32 a = 0, u32 b = 0, u16 xmove = 0, u16 ymove = 0)
{
    return static_cast<u64>(op) << 56 | static_cast<u64>(d) << 50 | static_cast<u64>(a) << 44 |
           static_cast<u64>(b) << 38 | static_cast<u64>(xmove) << 16 | ymove;
}

constexpr u64 encodeL(u32 op, u32 d = 0, u32 a = 0, u32 aux = 0, u32 imm = 0)
{
    return static_cast<u64>(op) << 56 | static_cast<u64>(d) << 50 | static_cast<u64>(a) << 44 |
           static_cast<u64>(aux) << 32 | imm;
}

} // namespace vc::mpu
