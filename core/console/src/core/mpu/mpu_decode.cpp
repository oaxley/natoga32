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
 * @brief	Virtual Console - MPU decoder (docs/console/mpu/isa.md)
 */

// standard library headers
#include <array>

// program-specific headers
#include "core/mpu/mpu_decode.h"


namespace vc::mpu {

namespace {

// what a register field may hold
enum Class : u8
{
    C_NONE,     //< unused: must be 0
    C_F,        //< f0-f15
    C_I,        //< i0-i7
    C_R,        //< r0-r7
    C_D,        //< f or i (0-23)
    C_AW,       //< any register the MPU may write (not in0-in7)
    C_AR,       //< any register the MPU may read (not out0-out7)
    C_N31,      //< fraction bits 0-31
    C_N15,      //< fraction bits 0-15
    C_COND,     //< jcc condition 0-7
};

enum Format : u8 { F_ILLEGAL, F_R, F_L };

// L-format use of imm / aux
enum Imm : u8 { I_NONE, I_USED };

struct OpInfo
{
    Format format = F_ILLEGAL;
    Class d = C_NONE;
    Class a = C_NONE;
    Class b = C_NONE;           //< R format only
    bool moves = false;         //< R format: parallel moves allowed
    bool writes_d = false;
    Imm imm = I_NONE;           //< L format
    bool aux = false;           //< L format: aux holds the end of a do
    u8 cycles = 1;
};

constexpr OpInfo R(Class d, Class a, Class b, bool moves, bool writes_d, u8 cycles = 1)
{
    return { F_R, d, a, b, moves, writes_d, I_NONE, false, cycles };
}

constexpr OpInfo L(Class d, Class a, Imm imm, bool writes_d = false, bool aux = false)
{
    return { F_L, d, a, C_NONE, false, writes_d, imm, aux, 1 };
}

constexpr std::array<OpInfo, 256> makeTable()
{
    std::array<OpInfo, 256> t{};

    // float ALU: 1 cycle, moves
    t[OP_FADD] = R(C_F, C_F, C_F, true, true);
    t[OP_FSUB] = R(C_F, C_F, C_F, true, true);
    t[OP_FMUL] = R(C_F, C_F, C_F, true, true);
    t[OP_FMAC] = R(C_F, C_F, C_F, true, true);
    t[OP_FMSC] = R(C_F, C_F, C_F, true, true);
    t[OP_FNEG] = R(C_F, C_F, C_NONE, true, true);
    t[OP_FABS] = R(C_F, C_F, C_NONE, true, true);
    t[OP_FMOV] = R(C_F, C_F, C_NONE, true, true);
    t[OP_FCLR] = R(C_F, C_NONE, C_NONE, true, true);
    t[OP_FMIN] = R(C_F, C_F, C_F, true, true);
    t[OP_FMAX] = R(C_F, C_F, C_F, true, true);
    t[OP_FFLOOR] = R(C_F, C_F, C_NONE, true, true);
    t[OP_FFRAC] = R(C_F, C_F, C_NONE, true, true);
    t[OP_FCMP] = R(C_NONE, C_F, C_F, true, false);
    t[OP_FTST] = R(C_NONE, C_F, C_NONE, true, false);

    // conversions
    t[OP_FCVT_X32] = R(C_F, C_F, C_N31, true, true);
    t[OP_FCVT_X16] = R(C_F, C_F, C_N15, true, true);
    t[OP_FPACK] = R(C_F, C_F, C_F, true, true);
    t[OP_FCVT_F32] = R(C_F, C_F, C_N31, true, true);
    t[OP_FCVT_F16] = R(C_F, C_F, C_N15, true, true);
    t[OP_FCVT_F16H] = R(C_F, C_F, C_N15, true, true);

    // special functions: no moves
    t[OP_FDIV] = R(C_F, C_F, C_F, false, true, 6);
    t[OP_FRCP] = R(C_F, C_F, C_NONE, false, true, 4);
    t[OP_FSQRT] = R(C_F, C_F, C_NONE, false, true, 6);
    t[OP_FRSQRT] = R(C_F, C_F, C_NONE, false, true, 8);
    t[OP_FSIN] = R(C_F, C_F, C_NONE, false, true, 2);
    t[OP_FCOS] = R(C_F, C_F, C_NONE, false, true, 2);

    // integer unit
    for (u32 op = OP_ADD; op <= OP_MUL; ++op) {
        t[op] = R(C_I, C_I, C_I, true, true);
        t[op + 0x10] = L(C_I, C_I, I_USED, true);
    }
    t[OP_CMP] = R(C_NONE, C_I, C_I, true, false);
    t[OP_CMPI] = L(C_NONE, C_I, I_USED);
    t[OP_MOV] = R(C_AW, C_AR, C_NONE, true, true);
    t[OP_LI] = L(C_AW, C_NONE, I_USED, true);

    // moves
    t[OP_MOVE] = R(C_NONE, C_NONE, C_NONE, true, false);
    t[OP_LOAD_X] = L(C_D, C_NONE, I_USED, true);
    t[OP_STORE_X] = L(C_D, C_NONE, I_USED);
    t[OP_LOAD_Y] = L(C_D, C_NONE, I_USED, true);
    t[OP_STORE_Y] = L(C_D, C_NONE, I_USED);

    // flow and control
    t[OP_NOP] = L(C_NONE, C_NONE, I_NONE);
    t[OP_HALT] = L(C_NONE, C_NONE, I_NONE);
    t[OP_SIGNAL] = L(C_NONE, C_NONE, I_NONE);
    t[OP_WAIT] = L(C_NONE, C_NONE, I_NONE);
    t[OP_JMP] = L(C_NONE, C_NONE, I_USED);
    t[OP_JMP_R] = L(C_NONE, C_R, I_NONE);
    t[OP_JCC] = L(C_COND, C_NONE, I_USED);
    t[OP_JSR] = L(C_NONE, C_NONE, I_USED);
    t[OP_RTS] = L(C_NONE, C_NONE, I_NONE);
    t[OP_DO] = L(C_NONE, C_NONE, I_USED, false, true);
    t[OP_DO_I] = L(C_NONE, C_I, I_NONE, false, true);
    t[OP_ENDDO] = L(C_NONE, C_NONE, I_NONE);
    t[OP_REP] = L(C_NONE, C_NONE, I_USED);
    t[OP_REP_I] = L(C_NONE, C_I, I_NONE);
    return t;
}

constexpr std::array<OpInfo, 256> TABLE = makeTable();

bool fits(Class c, u32 v)
{
    switch (c) {
    case C_NONE: return v == 0;
    case C_F:    return v < REG_I0;
    case C_I:    return v >= REG_I0 && v < REG_R0;
    case C_R:    return v >= REG_R0 && v < REG_N0;
    case C_D:    return v < REG_R0;
    case C_AW:   return v < REG_IN0 || v >= REG_OUT0;
    case C_AR:   return v < REG_OUT0;
    case C_N31:  return v <= 31;
    case C_N15:  return v <= 15;
    case C_COND: return v < COND_COUNT;
    }
    return false;
}

// decode a move field; false = illegal
bool decodeMove(u16 field, Move& m)
{
    if (!(field & 0x8000)) {
        return field == 0;
    }
    m.valid = true;
    m.store = (field & 0x4000) != 0;
    m.reg = static_cast<u8>((field >> 8) & 0x3F);
    m.rk = static_cast<u8>((field >> 5) & 0x7);
    m.mode = static_cast<u8>((field >> 2) & 0x7);
    return (field & 0x3) == 0 && m.reg < REG_R0 && m.mode < MODE_COUNT;
}

} // namespace

Instr decode(u64 word)
{
    Instr in;
    in.op = static_cast<u8>(word >> 56);
    in.d = static_cast<u8>((word >> 50) & 0x3F);
    in.a = static_cast<u8>((word >> 44) & 0x3F);

    const OpInfo& info = TABLE[in.op];
    in.cycles = info.cycles;
    if (info.format == F_ILLEGAL || !fits(info.d, in.d) || !fits(info.a, in.a)) {
        return in;
    }

    // the registers this instruction writes: no register twice (isa.md "Execution rules")
    u64 written = 0;
    auto write = [&written](u32 reg) {
        u64 bit = u64{1} << reg;
        bool twice = (written & bit) != 0;
        written |= bit;
        return !twice;
    };
    if (info.writes_d && !write(in.d)) {
        return in;
    }

    if (info.format == F_R) {
        in.b = static_cast<u8>((word >> 38) & 0x3F);
        if (!fits(info.b, in.b) || ((word >> 32) & 0x3F) != 0) {
            return in;
        }
        u16 xf = static_cast<u16>(word >> 16);
        u16 yf = static_cast<u16>(word);
        if (!info.moves) {
            if (xf != 0 || yf != 0) {
                return in;
            }
        } else {
            if (!decodeMove(xf, in.x) || !decodeMove(yf, in.y)) {
                return in;
            }
            if (in.op == OP_MOVE && !in.x.valid && !in.y.valid) {
                return in;
            }
            // dual move: X with r0-r3, Y with r4-r7
            if (in.x.valid && in.y.valid && (in.x.rk > 3 || in.y.rk < 4)) {
                return in;
            }
            for (const Move* m : { &in.x, &in.y }) {
                if (!m->valid) {
                    continue;
                }
                if (!m->store && !write(m->reg)) {
                    return in;
                }
                if (m->updates() && !write(REG_R0 + m->rk)) {
                    return in;
                }
            }
        }
    } else {
        in.aux = static_cast<u16>((word >> 32) & 0xFFF);
        in.imm = static_cast<u32>(word);
        if ((!info.aux && in.aux != 0) || (info.imm == I_NONE && in.imm != 0)) {
            return in;
        }
    }

    in.legal = true;
    return in;
}

} // namespace vc::mpu
