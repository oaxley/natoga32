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
 * @brief	Virtual Console - CPU Thread Implementation
 */

// program-specific headers
#include "core/cpu/cpu_thread.h"
#include "core/memory/memory.h"


namespace vc
{

//----- constants
// Specific Registers
constexpr int SP_REG = 2;


//----- CPUThread class definition

CPUThread::CPUThread()
{
}

void CPUThread::init(Memory& mem, int tid, u32 entrypoint)
{
    // thread id
    id_ = tid;

    // thread context: reset all the state
    registers_.fill(0);
    pc_ = entrypoint;
    state_ = ThreadState::Free;
    waitkey_ = 0;
    sleep_until_ = 0;
    total_cycles_ = 0;
    cart_ = {};
    trap_ = {};
    trap_.mscratch = KSTACK_TOP(tid);       // kernel stack of the slot, at reset and new.t (02 3.7)
    mode_ = Mode::M;

    // set the canary at the bottom of the thread stack
    mem.write32(getCanaryAddr(), STACK_CANARY_VALUE);

    // SP starts at the top of the thread stack (16-byte aligned, grows downward); TP stays 0, no console TLS (01 3.1)
    registers_[SP_REG] = getSP();
}

bool CPUThread::checkStackCanary(Memory& mem) const
{
    u32 value = mem.read32(getCanaryAddr());
    return value == STACK_CANARY_VALUE;
}

void CPUThread::sleep(u64 current_cycles, u32 waitkey_value, u32 sleep_cycles)
{
    if (waitkey_value > 0) {
        waitkey_ = waitkey_value;
    }

    if (sleep_cycles > 0) {
        sleep_until_ = current_cycles + static_cast<u64>(sleep_cycles);
    }

    setState(ThreadState::Sleeping);
}

void CPUThread::wake()
{
    setState(ThreadState::Ready);
    waitkey_ = 0;
    sleep_until_ = 0;
}

void CPUThread::end()
{
    setState(ThreadState::Dead);
}


} // namespace vc
