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
 * @brief	Virtual Console - CPU Thread Header
 */
#pragma once

// standard library headers
#include <array>
#include <cstddef>

// program-specific headers
#include "vc/types.h"
#include "constants.h"
#include "cartridge.h"

namespace vc
{
// forward declarations
class Memory;


//----- enums
enum class ThreadState : u8
{
    Free = 0,
    Ready = 1,
    Running = 2,
    Sleeping = 4,
    Dead = 8
};


//----- structures
// trap state of a thread: each thread has its own copy (01 3.2, 04)
// privilege mode, encoded as the RISC-V MPP field (02 3.1)
enum class Mode : u8
{
    U = 0,
    M = 3
};

struct TrapState
{
    u32 mstatus = 0;
    u32 mepc = 0;
    u32 mcause = 0;
    u32 mtval = 0;
    u32 mscratch = 0;
};


//----- class
class CPUThread
{
public:
    CPUThread();

    void init(Memory& mem, int tid, u32 entrypoint = 0);

    bool checkStackCanary(Memory& mem) const;
    void sleep(u64 current_cycles, u32 waitkey_value, u32 sleep_cycles);
    void wake();
    void end();

    // Getters
    u32 getPC() const { return pc_; }
    u32 getSP() const { return MMAP_STACK_BASE + (id_ + 1) * MMAP_THREAD_STACK_SIZE; }
    ThreadState getState() const { return state_; }
    u32 getWaitKey() const { return waitkey_; }
    u64 getSleepUntil() const { return sleep_until_; }
    u8 getID() const { return id_; }
    u64 getTotalCycles() const { return total_cycles_; }
    CartThreadState& getCartState() { return cart_; }
    const CartThreadState& getCartState() const { return cart_; }
    std::array<u32, THREADS_REGISTERS>& getRegisters() { return registers_; }
    TrapState& getTrapState() { return trap_; }
    const TrapState& getTrapState() const { return trap_; }
    Mode getMode() const { return mode_; }

    // Setters
    void setPC(u32 pc) { pc_ = pc; }
    void setState(ThreadState state) { state_ = state; }
    void setMode(Mode mode) { mode_ = mode; }
    void incrementCycles() { total_cycles_++; }
    void setTotalCycles(u64 cycles) { total_cycles_ = cycles; }     // debug and tests only
    void incrementPC(u32 offset = 4) { pc_ += offset; }

private:
    u32 getCanaryAddr() const { return MMAP_STACK_BASE + id_ * MMAP_THREAD_STACK_SIZE; }

    // the thread context lives in the CPU, never in console memory (01 3.1)
    std::array<u32, THREADS_REGISTERS> registers_ = {};
    u32 pc_ = 0;
    ThreadState state_ = ThreadState::Free;
    u32 waitkey_ = 0;
    u64 sleep_until_ = 0;
    u64 total_cycles_ = 0;
    CartThreadState cart_ = {};                 //< CART_ASSET / CART_WINDOW_POS of the thread (07 3.6)
    TrapState trap_ = {};
    Mode mode_ = Mode::M;
    u8 id_ = 0xFF;                              //< Thread ID
};


} // namespace vc
