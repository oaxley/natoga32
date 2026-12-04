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
 *
 * State, one-cycle step and the run control of 11 3.7. The instruction set is
 * docs/console/mpu/isa.md. The CPU reaches the registers (MPU_*) and steps the MPU in lockstep (CPU::setMpu).
 */
#pragma once

// standard library headers
#include <array>
#include <span>

// program-specific headers
#include "vc/types.h"
#include "core/constants.h"
#include "core/mpu/mpu_decode.h"


namespace vc {

class Mpu
{
public:
    Mpu();

    /// Stopped, every register 0, stack empty, P / X / Y cleared, doorbell and signal cleared (11 3.11)
    void reset();

    /// A store to MPU_CTRL: clear signal, stop, start, doorbell, in that order (11 3.6, 3.7).
    /// Returns true when HW_MPU is raised (stop of a run, refused start)
    bool control(u32 value);

    /// A store to MPU_PC: the start address, any value (checked at the start)
    void setStartPc(u32 value) { start_pc_ = value; }
    u32 startPc() const { return start_pc_; }

    /// One MPU cycle (11 3.1). Returns true when HW_MPU is raised at this cycle
    bool step();

    /// Up to `n` cycles (the CPU idle skip, 11 4 step 6): stops after the cycle that raises HW_MPU
    /// (`event` = true). Returns the cycles taken; a stopped MPU takes all `n` at once
    u64 run(u64 n, bool& event);

    /// Page 0 of I/O slot 3 (11 3.6): 32-bit words only. False = access fault (reserved offset,
    /// read-only register, size). A store to MPU_CTRL sets `event` when it raises HW_MPU
    bool readRegister(u32 offset, u32 size, u32& value) const;
    bool writeRegister(u32 offset, u32 size, u32 value, bool& event);

    /// DMA channel 2 device side (11 3.9): true when [offset, offset + len) lies inside one memory of
    /// the device offset space (P, X, Y, 11 3.2); P only when `to_device` (P is a destination only)
    static bool deviceRange(u32 offset, u32 len, bool to_device);

    /// Bytes of the device offset space, little-endian in the words, any alignment; the range was
    /// accepted by deviceRange
    void readDevice(u32 offset, std::span<u8> out) const;
    void writeDevice(u32 offset, std::span<const u8> in);

    // state seen by the CPU (11 3.6)
    bool running() const { return running_; }
    bool waiting() const { return waiting_; }
    bool signalPending() const { return signal_; }
    bool doorbell() const { return doorbell_; }
    u32 errorCode() const { return error_; }
    u32 errorPc() const { return error_pc_; }
    u32 cycles() const { return cycles_; }
    u32 status() const;                         //< MPU_STATUS

    // registers (tests, debug view, the mailbox)
    u32 reg(u32 n) const { return regs_[n]; }
    void setReg(u32 n, u32 value);              //< r / n / m keep the low 16 bits
    u32 sr() const { return sr_; }
    u32 pc() const { return pc_; }
    u32 lc() const { return lc_; }
    u32 la() const { return la_; }
    u32 stackDepth() const { return sp_; }

    // memories (tests and DMA channel 2)
    std::array<u64, MPU_P_WORDS>& p() { return p_; }
    std::array<u32, MPU_X_WORDS>& x() { return x_; }
    std::array<u32, MPU_Y_WORDS>& y() { return y_; }

private:
    struct StackEntry
    {
        bool loop = false;      //< a do (else a jsr)
        u32 ret = 0;            //< jsr: return address
        u32 la = 0;             //< do: the outer loop
        u32 lc = 0;
        u32 ls = 0;
    };

    std::array<u64, MPU_P_WORDS> p_{};
    std::array<u32, MPU_X_WORDS> x_{};
    std::array<u32, MPU_Y_WORDS> y_{};

    std::array<u32, mpu::REG_COUNT> regs_{};
    u32 sr_ = 0;
    u32 pc_ = 0;
    u32 lc_ = 0;
    u32 la_ = 0;                //< end of the current loop, 0 = no loop
    u32 ls_ = 0;                //< start of the current loop body (hidden)
    std::array<StackEntry, MPU_STACK_DEPTH> stack_{};
    u32 sp_ = 0;

    // rep (hidden state, isa.md "rep")
    bool rep_ = false;
    u32 rep_lc_ = 0;            //< lc saved by rep

    // multi-cycle instruction in progress
    u32 busy_ = 0;              //< cycles left before its result
    mpu::Instr cur_{};          //< the instruction, run at its last cycle

    // run control (11 3.6, 3.7)
    u32 start_pc_ = 0;
    bool running_ = false;
    bool just_started_ = false; //< started at this cycle: the first instruction runs at the next
    bool waiting_ = false;
    bool signal_ = false;
    bool doorbell_ = false;
    u32 error_ = 0;
    u32 error_pc_ = 0;
    u32 cycles_ = 0;
    u32 status_flags_ = 0;      //< sticky flags of the last run, copied at its end

    bool start(u32 ctrl);       //< true = refused (event)
    bool end(u32 code, u32 at); //< ends the run with `code`, error at `at`; always true (event)

    // run the instruction `in` at pc_ (its last cycle); true = event
    bool execute(const mpu::Instr& in);

    // move past the instruction at `addr`: rep passes, loop ends (0 cycles), pc + 1; true = event
    bool advance(u32 addr);
    bool jump(u32 target);                      //< error 4 past P
    bool push(const StackEntry& e);             //< error 6 on the 17th entry
    bool popLoop(u32 at);                       //< restores the outer loop; errors 7, 3
    bool condition(u32 cond) const;             //< jcc

    // address register rk after the update of `mode` (linear or modulo, isa.md)
    u32 updated(u32 rk, u32 mode) const;
};

} // namespace vc
