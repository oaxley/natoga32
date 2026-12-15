#/* -*- coding: utf-8 -*-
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
 * @brief	Virtual Console - CPU Header
 */
#pragma once

// standard library headers
#include <array>
#include <span>
#include <memory>
#include <tuple>

// program-specific headers
#include "vc/types.h"
#include "core/constants.h"
#include "core/cpu/cpu_thread.h"

namespace vc
{

class Video;
class Dma;
class Input;
class Mpu;
class Audio;
class Memcard;
class Scheduler;
// forward declarations
class Memory;
class Cartridge;


//----- enums
enum class CPUState
{
    Running,        // CPU is actively executing instructions
    Idle,           // All threads sleeping on events/timers
    Halted          // trap without a handler (mtvec = 0), stopped until reset
};


//----- class
class CPU
{
public:
    CPU(Memory& mem);

    void reset();
    void tick();

    // fast-forward an idle CPU by up to max_cycles, returns the cycles consumed
    u64 skipIdle(u64 max_cycles);

    void wakeThreadOnEvent(u32 event);

    // set or clear mip bits (MIX_*): the only way to change mip, for the interrupt sources and the tests (04 3.6)
    void setInterruptPending(u32 bits, bool pending);

    // cartridge seen through the window (nullptr = none, the window reads 0)
    void setCartridge(const Cartridge* cart);

    // video chip of I/O slot 0 (nullptr = none, its page faults)
    void setVideo(Video* video);

    // start-of-cycle device steps (DMA ends, audio samples), made by tick() and skipIdle() (08 I3);
    // nullptr = none, no device step
    void setScheduler(Scheduler* sched);

    // DMA of I/O slot 1 (nullptr = none, its page faults); its ends are applied by the scheduler (08)
    void setDma(Dma* dma);

    // input device of I/O slot 6 (nullptr = none, its page faults) (12)
    void setInput(Input* input);

    // MPU of I/O slot 3 (nullptr = none, its page faults); stepped in lockstep by tick() and skipIdle() (11 3.1)
    void setMpu(Mpu* mpu);

    // audio chip of I/O slot 2 (nullptr = none, its page faults); its samples are made by the
    // scheduler, one at every cycle n x 375 before the instruction of that cycle (10 3.12)
    void setAudio(Audio* audio);

    // memory card of I/O slot 4 (nullptr = none, its slot faults); its ends are applied by the scheduler (13)
    void setMemcard(Memcard* card);

    // debug access
    CPUThread& getThread(int id);
    // CSR of a thread (shared CSRs give the same value for every thread), no trap
    u32 peekCSR(u16 csr, int tid);
    void pokeCSR(u16 csr, u32 value, int tid);
    int getCurrentThreadID() const;
    CPUState getState() const;
    u64 getTotalCycles() const;

private:
    //----- private members
    std::array<CPUThread, THREADS_COUNT> threads_;
    int current_thread_ = 0;
    u64 total_cycles_ = 0;
    bool trap_taken_ = false;       //< set by triggerTrap during the current instruction
    bool stack_overflow_ = false;   //< a stack canary was found broken: the canary is no longer checked
    u32 mtvec_ = 0;                 //< trap vector, shared by the threads
    u32 mie_ = 0;                   //< interrupt enable, shared
    u32 mip_ = 0;                   //< interrupt pending, shared

    Memory& mem_;
    const Cartridge* cartridge_ = nullptr;
    Video* video_ = nullptr;
    Dma* dma_ = nullptr;
    Mpu* mpu_ = nullptr;
    Audio* audio_ = nullptr;
    Input* input_ = nullptr;
    Memcard* memcard_ = nullptr;
    Scheduler* sched_ = nullptr;
    CPUState cpu_state_;

    //----- private methods
    // threads methods
    void yieldT();
    void resumeFromIdle();
    void wakeExpiredSleepers();
    void sleepT(u8 rs1, u8 rs2);
    void wakeT(u8 rs1);
    void endT();
    void newT(u8 rd, u8 rs1, u8 rs2);
    bool stackOverflowed();
    void startOfCycle();
    void stepMpu();
    bool eventAlreadyDone(u32 waitkey) const;

    // interruption / exception trigger
    void triggerTrap(bool is_interrupt, u32 cause, u32 trap_value = 0);

    // memory access: rights of the zones, then routing to the memory or the device (02 3.5, 07)
    static Mode effectiveMode(const CPUThread& thread);
    static u32 accessSize(u32 funct3);
    const Cartridge& cartridge() const;
    bool busRead(u32 addr, u32 size, u32& value);       // false = load access fault
    bool busWrite(u32 addr, u32 size, u32 value);       // false = store access fault

    // instruction executor
    bool takePendingInterrupt();
    void execute_instruction();

    // CSR read/write
    static bool isReadOnlyCSR(u16 csr);
    static bool isKnownCSR(u16 csr);
    static u32 warlMstatus(u32 value);
    u32 readCSR(u16 csr);
    void writeCSR(u16 csr, u32 value);
};


} // namespace vc

