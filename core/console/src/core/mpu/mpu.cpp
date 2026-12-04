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
 * @brief	Virtual Console - MPU, the maths coprocessor (11)
 */

// standard library headers
#include <bit>

// program-specific headers
#include "core/mpu/mpu.h"
#include "core/mpu/mpu_float.h"


namespace vc {

using namespace mpu;

namespace {

constexpr u32 P_LAST = MPU_P_WORDS - 1;
constexpr u32 XY_LAST = MPU_X_WORDS - 1;
static_assert(MPU_X_WORDS == MPU_Y_WORDS);

constexpr bool isShort(u32 n) { return n >= REG_R0 && n < REG_IN0; }

} // namespace

Mpu::Mpu()
{
    reset();
}

void Mpu::reset()
{
    p_.fill(0);
    x_.fill(0);
    y_.fill(0);
    regs_.fill(0);
    stack_.fill({});
    sr_ = pc_ = lc_ = la_ = ls_ = sp_ = 0;
    rep_ = false;
    rep_lc_ = 0;
    busy_ = 0;
    cur_ = {};
    start_pc_ = 0;
    running_ = waiting_ = signal_ = doorbell_ = just_started_ = false;
    error_ = error_pc_ = cycles_ = status_flags_ = 0;
}

void Mpu::setReg(u32 n, u32 value)
{
    regs_[n] = isShort(n) ? (value & 0xFFFF) : value;
}

u32 Mpu::status() const
{
    return (running_ ? MPU_STATUS_RUNNING : 0) | (waiting_ ? MPU_STATUS_WAITING : 0) |
           (signal_ ? MPU_STATUS_SIGNAL : 0) | (doorbell_ ? MPU_STATUS_DOORBELL : 0) |
           (error_ << MPU_STATUS_ERROR_SHIFT) | status_flags_;
}

bool Mpu::control(u32 value)
{
    bool event = false;
    if (value & MPU_CTRL_CLEAR_SIGNAL) {
        signal_ = false;
    }
    if ((value & MPU_CTRL_STOP) && running_) {
        event = end(MPU_ERR_STOPPED, pc_);
    }
    if (value & MPU_CTRL_START) {
        event |= start(value);
    }
    if (value & MPU_CTRL_DOORBELL) {
        doorbell_ = true;
    }
    return event;
}

bool Mpu::readRegister(u32 offset, u32 size, u32& value) const
{
    if (size != 4 || offset % 4 != 0 || offset >= MPU_REGS_END) {
        return false;
    }
    if (offset >= MPU_IN0 && offset < MPU_IN0 + 4 * MPU_MAILBOX) {
        value = regs_[REG_IN0 + (offset - MPU_IN0) / 4];
        return true;
    }
    if (offset >= MPU_OUT0 && offset < MPU_OUT0 + 4 * MPU_MAILBOX) {
        value = regs_[REG_OUT0 + (offset - MPU_OUT0) / 4];
        return true;
    }
    switch (offset) {
    case MPU_ID:       value = MPU_ID_VALUE; return true;
    case MPU_CTRL:     value = 0; return true;
    case MPU_STATUS:   value = status(); return true;
    case MPU_PC:       value = start_pc_; return true;
    case MPU_ERROR_PC: value = error_pc_; return true;
    case MPU_CYCLES:   value = cycles_; return true;
    default:           return false;            // reserved
    }
}

bool Mpu::writeRegister(u32 offset, u32 size, u32 value, bool& event)
{
    event = false;
    if (size != 4 || offset % 4 != 0) {
        return false;
    }
    if (offset >= MPU_IN0 && offset < MPU_IN0 + 4 * MPU_MAILBOX) {
        regs_[REG_IN0 + (offset - MPU_IN0) / 4] = value;
        return true;
    }
    switch (offset) {
    case MPU_CTRL: event = control(value); return true;
    case MPU_PC:   start_pc_ = value; return true;
    default:       return false;                // read-only or reserved
    }
}

bool Mpu::deviceRange(u32 offset, u32 len, bool to_device)
{
    const u64 end = static_cast<u64>(offset) + len;
    auto inside = [&](u32 base, u32 size) { return offset >= base && end <= static_cast<u64>(base) + size; };
    return (to_device && inside(MPU_DEV_P, MPU_DEV_P_SIZE)) ||
           inside(MPU_DEV_X, MPU_DEV_X_SIZE) || inside(MPU_DEV_Y, MPU_DEV_Y_SIZE);
}

void Mpu::readDevice(u32 offset, std::span<u8> out) const
{
    for (size_t i = 0; i < out.size(); ++i) {
        const u32 off = offset + static_cast<u32>(i);
        if (off >= MPU_DEV_Y) {
            out[i] = static_cast<u8>(y_[(off - MPU_DEV_Y) / 4] >> (8 * (off % 4)));
        } else if (off >= MPU_DEV_X) {
            out[i] = static_cast<u8>(x_[(off - MPU_DEV_X) / 4] >> (8 * (off % 4)));
        } else {
            out[i] = static_cast<u8>(p_[(off - MPU_DEV_P) / 8] >> (8 * (off % 8)));
        }
    }
}

void Mpu::writeDevice(u32 offset, std::span<const u8> in)
{
    for (size_t i = 0; i < in.size(); ++i) {
        const u32 off = offset + static_cast<u32>(i);
        if (off >= MPU_DEV_Y) {
            u32& w = y_[(off - MPU_DEV_Y) / 4];
            const u32 shift = 8 * (off % 4);
            w = (w & ~(0xFFu << shift)) | (static_cast<u32>(in[i]) << shift);
        } else if (off >= MPU_DEV_X) {
            u32& w = x_[(off - MPU_DEV_X) / 4];
            const u32 shift = 8 * (off % 4);
            w = (w & ~(0xFFu << shift)) | (static_cast<u32>(in[i]) << shift);
        } else {
            u64& w = p_[(off - MPU_DEV_P) / 8];
            const u32 shift = 8 * (off % 8);
            w = (w & ~(0xFFull << shift)) | (static_cast<u64>(in[i]) << shift);
        }
    }
}

u64 Mpu::run(u64 n, bool& event)
{
    event = false;
    if (!running_) {
        return n;
    }
    for (u64 c = 1; c <= n; ++c) {
        if (waiting_ && !doorbell_ && !just_started_) {
            // only a CPU store rings the doorbell: the rest of the batch is spent waiting
            cycles_ += static_cast<u32>(n - c + 1);
            return n;
        }
        if (step()) {
            event = true;
            return c;
        }
    }
    return n;
}

bool Mpu::start(u32 ctrl)
{
    // checks in order, the first failure refuses the start (11 3.7)
    u32 code = MPU_ERR_OK;
    if (running_) {
        code = MPU_ERR_BUSY;
    } else if (ctrl & ~MPU_CTRL_MASK) {
        code = MPU_ERR_CTRL;
    } else if (start_pc_ > P_LAST) {
        code = MPU_ERR_PC;
    }
    if (code != MPU_ERR_OK) {
        error_ = code;
        return true;
    }

    running_ = true;
    just_started_ = true;
    waiting_ = signal_ = doorbell_ = false;
    error_ = error_pc_ = cycles_ = status_flags_ = 0;
    sr_ = 0;
    sp_ = 0;
    la_ = lc_ = ls_ = 0;
    rep_ = false;
    busy_ = 0;
    pc_ = start_pc_;
    return false;
}

bool Mpu::end(u32 code, u32 at)
{
    running_ = waiting_ = false;
    busy_ = 0;
    error_ = code;
    if (code != MPU_ERR_OK) {
        error_pc_ = at;
    }
    status_flags_ = sr_ & SR_STICKY;
    return true;
}

bool Mpu::step()
{
    if (!running_) {
        return false;
    }
    if (just_started_) {
        // a start at cycle c runs the first instruction at cycle c + 1 (11 3.1)
        just_started_ = false;
        return false;
    }
    ++cycles_;

    if (waiting_) {
        if (!doorbell_) {
            return false;
        }
        doorbell_ = false;
        waiting_ = false;
        return advance(pc_);
    }

    if (busy_ > 0) {
        if (--busy_ > 0) {
            return false;
        }
        return execute(cur_);
    }

    Instr in = decode(p_[pc_]);
    if (!in.legal || (rep_ && isFlowAfterRep(in.op)) ||
        (la_ != 0 && pc_ + 1 == la_ && isFlowEndOfLoop(in.op))) {
        return end(MPU_ERR_ILLEGAL, pc_);
    }
    if (in.cycles > 1) {
        cur_ = in;
        busy_ = in.cycles - 1;
        return false;
    }
    return execute(in);
}

bool Mpu::advance(u32 addr)
{
    if (rep_) {
        if (--lc_ > 0) {
            return false;                       // next pass of the same instruction
        }
        rep_ = false;
        lc_ = rep_lc_;
    }
    u32 next = addr + 1;
    while (la_ != 0 && next == la_) {
        if (--lc_ > 0) {
            pc_ = ls_;                          // next pass, 0 cycles
            return false;
        }
        if (bool event = popLoop(addr); event) {
            return true;
        }
    }
    if (next > P_LAST) {
        return end(MPU_ERR_PC, addr);
    }
    pc_ = next;
    return false;
}

bool Mpu::popLoop(u32 at)
{
    if (sp_ == 0) {
        return end(MPU_ERR_UNDERFLOW, at);
    }
    const StackEntry& e = stack_[sp_ - 1];
    if (!e.loop) {
        return end(MPU_ERR_ILLEGAL, at);
    }
    la_ = e.la;
    lc_ = e.lc;
    ls_ = e.ls;
    --sp_;
    return false;
}

bool Mpu::push(const StackEntry& e)
{
    if (sp_ == MPU_STACK_DEPTH) {
        return end(MPU_ERR_OVERFLOW, pc_);
    }
    stack_[sp_++] = e;
    return false;
}

bool Mpu::jump(u32 target)
{
    if (target > P_LAST) {
        return end(MPU_ERR_PC, pc_);
    }
    pc_ = target;
    return false;
}

u32 Mpu::updated(u32 rk, u32 mode) const
{
    const u32 r = regs_[REG_R0 + rk];
    const u32 n = regs_[REG_N0 + rk];
    const u32 m = regs_[REG_M0 + rk];
    i64 step = 0;
    switch (mode) {
    case MODE_INC:   step = 1; break;
    case MODE_DEC:   step = -1; break;
    case MODE_ADD_N: step = n; break;
    case MODE_SUB_N: step = -static_cast<i64>(n); break;
    default:         return r;
    }
    if (m == 0) {
        return static_cast<u32>(r + step) & 0xFFFF;
    }
    // modulo buffer of m words, starting at the multiple of 2^ceil(log2 m) at or below r (isa.md)
    const u32 base = r & ~(std::bit_ceil(m) - 1);
    i64 off = (static_cast<i64>(r - base) + step) % m;
    if (off < 0) {
        off += m;
    }
    return (base + static_cast<u32>(off)) & 0xFFFF;
}

bool Mpu::execute(const Instr& in)
{
    // reads before writes: every register is read here, every result written at the end (isa.md)
    const u32 vd = regs_[in.d];
    const u32 va = regs_[in.a];
    const u32 vb = regs_[in.b];

    u32 result = 0;
    bool write_d = false;
    u32 flags = 0;                              // sticky flags of this instruction

    switch (in.op) {
    // float ALU
    case OP_FADD:   result = fadd(va, vb, flags); write_d = true; break;
    case OP_FSUB:   result = fsub(va, vb, flags); write_d = true; break;
    case OP_FMUL:   result = fmul(va, vb, flags); write_d = true; break;
    case OP_FMAC:   result = fmac(vd, va, vb, flags); write_d = true; break;
    case OP_FMSC:   result = fmsc(vd, va, vb, flags); write_d = true; break;
    case OP_FNEG:   result = fneg(va); write_d = true; break;
    case OP_FABS:   result = mpu::fabs(va); write_d = true; break;
    case OP_FMOV:   result = va; write_d = true; break;
    case OP_FCLR:   result = 0; write_d = true; break;
    case OP_FMIN:   result = mpu::fmin(va, vb, flags); write_d = true; break;
    case OP_FMAX:   result = mpu::fmax(va, vb, flags); write_d = true; break;
    case OP_FFLOOR: result = ffloor(va, flags); write_d = true; break;
    case OP_FFRAC:  result = ffrac(va, flags); write_d = true; break;
    case OP_FCMP:   sr_ = (sr_ & ~(SR_N | SR_Z | SR_U)) | fcmp(va, vb, flags); break;
    case OP_FTST:   sr_ = (sr_ & ~(SR_N | SR_Z | SR_U)) | fcmp(va, 0, flags); break;

    // special functions: run here at their last cycle (multi-cycle, no parallel move)
    case OP_FDIV:   result = fdiv(va, vb, flags); write_d = true; break;
    case OP_FRCP:   result = frcp(va, flags); write_d = true; break;
    case OP_FSQRT:  result = fsqrt(va, flags); write_d = true; break;
    case OP_FRSQRT: result = frsqrt(va, flags); write_d = true; break;
    case OP_FSIN:   result = fsin(va, flags); write_d = true; break;
    case OP_FCOS:   result = fcos(va, flags); write_d = true; break;

    // conversions (b = fraction bits)
    case OP_FCVT_X32:  result = fcvtX32(va, in.b, flags); write_d = true; break;
    case OP_FCVT_X16:  result = fcvtX16(va, in.b, flags); write_d = true; break;
    case OP_FPACK:     result = fpack(va, vb); write_d = true; break;
    case OP_FCVT_F32:  result = fcvtF32(va, in.b); write_d = true; break;
    case OP_FCVT_F16:  result = fcvtF16(va, in.b); write_d = true; break;
    case OP_FCVT_F16H: result = fcvtF16h(va, in.b); write_d = true; break;

    // integer unit: register form, then the immediate form (opcode + 0x10)
    case OP_ADD: case OP_ADDI: case OP_SUB: case OP_SUBI: case OP_AND: case OP_ANDI:
    case OP_OR: case OP_ORI: case OP_XOR: case OP_XORI: case OP_SLL: case OP_SLLI:
    case OP_SRL: case OP_SRLI: case OP_SRA: case OP_SRAI: case OP_MUL: case OP_MULI:
    {
        const u32 b = in.op >= OP_ADDI ? in.imm : vb;
        switch (in.op & 0x0F) {
        case OP_ADD & 0x0F: result = va + b; break;
        case OP_SUB & 0x0F: result = va - b; break;
        case OP_AND & 0x0F: result = va & b; break;
        case OP_OR & 0x0F:  result = va | b; break;
        case OP_XOR & 0x0F: result = va ^ b; break;
        case OP_SLL & 0x0F: result = va << (b & 31); break;
        case OP_SRL & 0x0F: result = va >> (b & 31); break;
        case OP_SRA & 0x0F: result = static_cast<u32>(static_cast<i32>(va) >> (b & 31)); break;
        default:            result = va * b; break;
        }
        write_d = true;
        break;
    }
    case OP_CMP:
    case OP_CMPI:
    {
        const i32 a = static_cast<i32>(va);
        const i32 b = static_cast<i32>(in.op == OP_CMPI ? in.imm : vb);
        sr_ = (sr_ & ~(SR_N | SR_Z | SR_U)) | (a < b ? SR_N : 0) | (a == b ? SR_Z : 0);
        break;
    }
    case OP_MOV: result = va; write_d = true; break;
    case OP_LI:  result = in.imm; write_d = true; break;

    // moves: the parallel moves below; an absolute address here
    case OP_MOVE:
        break;
    case OP_LOAD_X: case OP_STORE_X: case OP_LOAD_Y: case OP_STORE_Y:
    {
        if (in.imm > XY_LAST) {
            return end(MPU_ERR_ADDRESS, pc_);
        }
        auto& mem = (in.op == OP_LOAD_X || in.op == OP_STORE_X) ? x_ : y_;
        if (in.op == OP_LOAD_X || in.op == OP_LOAD_Y) {
            result = mem[in.imm];
            write_d = true;
        } else {
            mem[in.imm] = vd;
        }
        break;
    }

    // flow and control
    case OP_NOP:
        break;
    case OP_HALT:
        return end(MPU_ERR_OK, pc_);
    case OP_SIGNAL:
        signal_ = true;
        return advance(pc_) || true;
    case OP_WAIT:
        if (doorbell_) {
            doorbell_ = false;
            break;
        }
        waiting_ = true;
        return false;
    case OP_JMP:
        return jump(in.imm);
    case OP_JMP_R:
        return jump(va);
    case OP_JCC:
        if (condition(in.d)) {
            return jump(in.imm);
        }
        break;
    case OP_JSR:
        if (in.imm > P_LAST) {
            return end(MPU_ERR_PC, pc_);
        }
        if (push({ false, pc_ + 1, 0, 0, 0 })) {
            return true;
        }
        pc_ = in.imm;
        return false;
    case OP_RTS:
    {
        if (sp_ == 0) {
            return end(MPU_ERR_UNDERFLOW, pc_);
        }
        const StackEntry& e = stack_[sp_ - 1];
        if (e.loop) {
            return end(MPU_ERR_ILLEGAL, pc_);
        }
        --sp_;
        return jump(e.ret);
    }
    case OP_DO:
    case OP_DO_I:
    {
        const u32 count = in.op == OP_DO ? in.imm : va;
        if (in.aux <= pc_ + 1) {
            return end(MPU_ERR_ILLEGAL, pc_);   // empty body
        }
        if (count == 0) {
            pc_ = in.aux;
            return false;
        }
        if (push({ true, 0, la_, lc_, ls_ })) {
            return true;
        }
        la_ = in.aux;
        lc_ = count;
        ls_ = pc_ + 1;
        pc_ = ls_;
        return false;
    }
    case OP_ENDDO:
        if (sp_ == 0) {
            return end(MPU_ERR_UNDERFLOW, pc_);
        }
        if (popLoop(pc_)) {
            return true;
        }
        break;
    case OP_REP:
    case OP_REP_I:
    {
        const u32 count = in.op == OP_REP ? in.imm : va;
        if (count == 0) {
            // skip the next instruction: as if it ran its last pass
            if (pc_ + 1 > P_LAST) {
                return end(MPU_ERR_PC, pc_);
            }
            return advance(pc_ + 1);
        }
        rep_lc_ = lc_;
        lc_ = count;
        rep_ = true;
        if (pc_ + 1 > P_LAST) {
            return end(MPU_ERR_PC, pc_);
        }
        pc_ = pc_ + 1;
        return false;
    }

    default:
        // the decoder refused every other opcode
        return end(MPU_ERR_ILLEGAL, pc_);
    }

    // parallel moves: addresses from the registers read at the start, checked before any write
    const Move* moves[2] = { &in.x, &in.y };
    u32 addr[2] = {};
    for (int i = 0; i < 2; ++i) {
        if (moves[i]->valid) {
            addr[i] = regs_[REG_R0 + moves[i]->rk];
            if (addr[i] > XY_LAST) {
                return end(MPU_ERR_ADDRESS, pc_);
            }
        }
    }
    u32 loaded[2] = {};
    u32 new_rk[2] = {};
    for (int i = 0; i < 2; ++i) {
        const Move& m = *moves[i];
        if (!m.valid) {
            continue;
        }
        auto& mem = i == 0 ? x_ : y_;
        if (m.store) {
            mem[addr[i]] = regs_[m.reg];
        } else {
            loaded[i] = mem[addr[i]];
        }
        new_rk[i] = updated(m.rk, m.mode);
    }

    // writes at the end (the decoder refused a register written twice)
    sr_ |= flags;
    if (write_d) {
        setReg(in.d, result);
    }
    for (int i = 0; i < 2; ++i) {
        const Move& m = *moves[i];
        if (!m.valid) {
            continue;
        }
        if (!m.store) {
            setReg(m.reg, loaded[i]);
        }
        if (m.updates()) {
            setReg(REG_R0 + m.rk, new_rk[i]);
        }
    }
    return advance(pc_);
}

bool Mpu::condition(u32 cond) const
{
    const bool n = sr_ & SR_N, z = sr_ & SR_Z, u = sr_ & SR_U;
    switch (cond) {
    case COND_EQ: return z;
    case COND_NE: return !z;
    case COND_LT: return n && !u;
    case COND_GE: return !n && !u;
    case COND_LE: return (n || z) && !u;
    case COND_GT: return !n && !z && !u;
    case COND_UN: return u;
    default:      return !u;                    // COND_OR
    }
}

} // namespace vc
