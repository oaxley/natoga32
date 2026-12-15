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
 * @brief	Virtual Console - CPU Implementation
 */

// standard library headers
#include <cassert>
#include <cstring>
#include <array>
#include <span>
#include <bit>
#include <algorithm>

// program-specific headers
#include "vc/exceptions.h"
#include "vc/events.h"
#include "core/constants.h"
#include "core/memory/memory.h"
#include "core/cartridge/cartridge.h"
#include "core/cpu/decoders.h"
#include "core/cpu/helpers.h"
#include "core/cpu/cpu.h"
#include "core/video/video.h"
#include "core/audio/audio.h"
#include "core/dma/dma.h"
#include "core/input/input.h"
#include "core/mpu/mpu.h"
#include "core/memcard/memcard.h"
#include "core/scheduler.h"
#include "core/cpu/cpu_thread.h"
#include "core/cpu/csr.h"
#include "core/memory/zones.h"


namespace vc
{


//----- CPU class definition

CPU::CPU(Memory& mem) :
    mem_{mem}, cpu_state_{CPUState::Idle}
{
    reset();
}

void CPU::reset()
{
    // reset all the threads
    for (int tid = 0; tid < THREADS_COUNT; tid++) {
        threads_[tid].init(mem_, tid);
    }

    // reset the global cycle counter
    total_cycles_ = 0;

    // the canaries are written again by the threads init
    stack_overflow_ = false;

    // shared CSRs
    mtvec_ = 0;
    mie_ = 0;
    mip_ = 0;

    // Thread 0 is the main thread
    current_thread_ = 0;
    threads_[current_thread_].setState(ThreadState::Running);
    threads_[current_thread_].setPC(RESET_DEFAULT_ADDR);

    // CPU is running
    cpu_state_ = CPUState::Running;
}

void CPU::tick()
{
    // DMA ends, then the audio sample of this cycle, come before its instruction (01 3.5.1)
    startOfCycle();

    if (cpu_state_ == CPUState::Idle) {
        // time keeps going while every thread sleeps, the MPU too (11 3.1)
        stepMpu();
        total_cycles_++;
        wakeExpiredSleepers();
        resumeFromIdle();
        return;
    }

    if (cpu_state_ != CPUState::Running) {
        return;
    }

    // execute one instruction, then the MPU instruction of the same cycle (11 3.1)
    execute_instruction();
    stepMpu();

    // increment the global instructions cycle counter
    total_cycles_++;
}

// same result as calling tick() repeatedly while idle, in a single jump
u64 CPU::skipIdle(u64 max_cycles)
{
    startOfCycle();
    if (cpu_state_ != CPUState::Idle || max_cycles == 0) {
        return 0;
    }

    // an idle tick always consumes one cycle before checking the sleepers
    u64 cycles = max_cycles;

    // never jump over a start-of-cycle device step (08 3.5, 10 3.12): stop on its cycle, the next
    // call makes it. startOfCycle() above made every step <= total_cycles_, so due > total_cycles_ here
    if (sched_ != nullptr) {
        const u64 due = sched_->nextDueCycle(total_cycles_);
        if (due != SCHED_NONE) {
            assert(due > total_cycles_);
            cycles = std::min(cycles, due - total_cycles_);
        }
    }
    for (const auto& t : threads_) {
        if (t.getState() == ThreadState::Sleeping && t.getSleepUntil() > 0) {
            u64 until = t.getSleepUntil();
            u64 needed = (until > total_cycles_) ? until - total_cycles_ : 1;
            cycles = std::min(cycles, needed);
        }
    }

    // the MPU runs through the skip and cuts it at the cycle of its HW_MPU (11 5)
    bool mpu_event = false;
    if (mpu_ != nullptr) {
        cycles = mpu_->run(cycles, mpu_event);
    }

    total_cycles_ += cycles;
    if (mpu_event) {
        wakeThreadOnEvent(HW_MPU);
    }
    wakeExpiredSleepers();
    resumeFromIdle();

    return cycles;
}

// wake any threads waiting for this event
void CPU::wakeThreadOnEvent(u32 event)
{
    for (auto& t : threads_) {
        if (t.getState() == ThreadState::Sleeping && t.getWaitKey() == event) {
            t.wake();
        }
    }

    resumeFromIdle();
}

// debug access: unknown numbers read 0 and writes to them are ignored, no trap is raised
// the thread is selected for the access only, current_thread_ is not changed
u32 CPU::peekCSR(u16 csr, int tid)
{
    if (!isKnownCSR(csr)) {
        return 0;
    }

    int saved = current_thread_;
    current_thread_ = tid;
    u32 value = readCSR(csr);
    current_thread_ = saved;
    return value;
}

void CPU::pokeCSR(u16 csr, u32 value, int tid)
{
    if (!isKnownCSR(csr) || isReadOnlyCSR(csr)) {
        return;
    }

    int saved = current_thread_;
    current_thread_ = tid;
    writeCSR(csr, value);
    current_thread_ = saved;
}

void CPU::setVideo(Video* video)
{
    video_ = video;
}

void CPU::setDma(Dma* dma)
{
    dma_ = dma;
}

void CPU::setInput(Input* input)
{
    input_ = input;
}

void CPU::setMpu(Mpu* mpu)
{
    mpu_ = mpu;
}

// one MPU cycle, after the CPU instruction of the same cycle; HW_MPU wakes its waiters at once (11 3.7)
void CPU::stepMpu()
{
    if (mpu_ != nullptr && mpu_->step()) {
        wakeThreadOnEvent(HW_MPU);
    }
}

void CPU::setAudio(Audio* audio)
{
    audio_ = audio;
}

// the start-of-cycle device steps of total_cycles_ (DMA ends, audio sample), then their waiters (01 3.5.1)
void CPU::startOfCycle()
{
    if (sched_ == nullptr) {
        return;
    }
    SchedEvents ev;
    sched_->startOfCycle(total_cycles_, mem_, cpu_state_ == CPUState::Halted, ev);
    for (u32 i = 0; i < ev.count; i++) {
        wakeThreadOnEvent(ev.list[i]);
    }
}

void CPU::setScheduler(Scheduler* sched)
{
    sched_ = sched;
}

void CPU::setMemcard(Memcard* card)
{
    memcard_ = card;
}

void CPU::setCartridge(const Cartridge* cart)
{
    cartridge_ = cart;
}

// debug access
CPUThread& CPU::getThread(int id)
{
    return threads_[id];
}

int CPU::getCurrentThreadID() const
{
    return current_thread_;
}

CPUState CPU::getState() const
{
    return cpu_state_;
}

u64 CPU::getTotalCycles() const
{
    return total_cycles_;
}


//----- private methods

// wake the threads whose timed sleep has expired
void CPU::wakeExpiredSleepers()
{
    for (auto& t : threads_) {
        if (t.getState() == ThreadState::Sleeping && t.getSleepUntil() > 0 && total_cycles_ >= t.getSleepUntil()) {
            t.wake();
        }
    }
}

// leave the idle state when a thread is ready (round robin search)
void CPU::resumeFromIdle()
{
    if (cpu_state_ != CPUState::Idle) {
        return;
    }

    for (int i = 1; i <= THREADS_COUNT; i++) {
        int tid = (current_thread_ + i) % THREADS_COUNT;
        if (threads_[tid].getState() == ThreadState::Ready) {
            current_thread_ = tid;
            threads_[tid].setState(ThreadState::Running);
            cpu_state_ = CPUState::Running;
            return;
        }
    }
}

// yield the current thread
void CPU::yieldT()
{
    CPUThread& current = threads_[current_thread_];

    // step 1 : the current thread gives the CPU away (the canary is checked by the caller)
    if (current.getState() == ThreadState::Running) {
        current.setState(ThreadState::Ready);
    }

    // step 2 : update cycle-based sleepers
    wakeExpiredSleepers();

    // step 3 : find the next READY thread (round robin search)
    int start = current_thread_;
    do {
        current_thread_ = (current_thread_ + 1) % THREADS_COUNT;
        if (threads_[current_thread_].getState() == ThreadState::Ready) {
            threads_[current_thread_].setState(ThreadState::Running);
            cpu_state_ = CPUState::Running;
            return;
        }
    } while (current_thread_ != start);

    // step 4 : no READY threads - check for deadlocks
    bool has_hardware_waiters = false;
    bool has_cycle_waiters = false;

    for (const auto& t : threads_) {
        if (t.getState() == ThreadState::Sleeping) {
            if (isHardwareEvent(t.getWaitKey())) {
                has_hardware_waiters = true;
            }
            if (t.getSleepUntil() > 0) {
                has_cycle_waiters = true;
            }
        }
    }

    if (has_hardware_waiters || has_cycle_waiters) {
        // CPU idle - waiting for external events
        cpu_state_ = CPUState::Idle;
    } else {
        // deadlock situation
        triggerTrap(false, CPU_THREAD_DEADLOCK);
    }
}

// true when `waitkey` is a one-time hardware event whose condition is already met (03 3.6).
// HW_DMAn: channel n not busy. HW_AUDIOn: player n stopped (10 3.11).
// HW_MEMCARD: no command running (13 3.4). Recurring events (HW_VBLANK) and every other key: false
bool CPU::eventAlreadyDone(u32 waitkey) const
{
    if (dma_ != nullptr && waitkey >= HW_DMA0 && waitkey < HW_DMA0 + DMA_CHANNELS) {
        return !dma_->isBusy(waitkey - HW_DMA0);
    }
    if (audio_ != nullptr && waitkey >= HW_AUDIO0 && waitkey < HW_AUDIO0 + AUDIO_PLAYERS) {
        return audio_->playerStopped(waitkey - HW_AUDIO0);
    }
    if (mpu_ != nullptr && waitkey == HW_MPU) {
        // the routine has ended, or it raised a signal not yet cleared (11 3.7)
        return !mpu_->running() || mpu_->signalPending();
    }
    if (memcard_ != nullptr && waitkey == HW_MEMCARD) {
        return !memcard_->isBusy();
    }
    return false;
}

// move the current thread to Sleeping status
void CPU::sleepT(u8 rs1, u8 rs2)
{
    CPUThread& t = threads_[current_thread_];
    auto& registers = t.getRegisters();
    bool yield = false;

    u32 waitkey_value = 0;
    u32 sleep_cycles = 0;

    // waitkey
    if (registers[rs1] > 0) {
        waitkey_value = registers[rs1];
        yield = true;
    }

    // sleep until
    if (registers[rs2] > 0) {
        sleep_cycles = registers[rs2];
        yield = true;
    }

    // switch to next thread
    if (yield) {
        if (stackOverflowed()) {
            return;
        }
        // a one-time hardware event already done: no sleep, the thread yields and stays Ready (03 3.6, 08 3.10)
        if (eventAlreadyDone(waitkey_value)) {
            yieldT();
            return;
        }
        t.sleep(total_cycles_, waitkey_value, sleep_cycles);
        yieldT();
    }
}

// wake all the threads that match the waitkey value in RS1
void CPU::wakeT(u8 rs1)
{
    u32 waitkey = threads_[current_thread_].getRegisters()[rs1];

    for (auto& t : threads_) {
        if (t.getState() == ThreadState::Sleeping && t.getWaitKey() == waitkey) {
            t.wake();
        }
    }
}

// end the current thread
void CPU::endT()
{
    if (stackOverflowed()) {
        return;
    }

    // Thread 0 is immortal
    if (current_thread_ == 0) {
        triggerTrap(false, CPU_THREAD_MAIN_EXIT_ERROR);
        return;
    }

    // mark this thread as dead, and yield
    threads_[current_thread_].end();
    yieldT();
}

// create a new thread: entry in rs1, its a0 = rs2 (03 3.1)
void CPU::newT(u8 rd, u8 rs1, u8 rs2)
{
    auto& thread = threads_[current_thread_];
    auto& registers = thread.getRegisters();

    // both operands are read before rd is written, so new.t a0, a1, a0 works (03 decision 5)
    u32 entry = registers[rs1];
    u32 arg = registers[rs2];

    // the entry is checked like a jalr target: no slot used, rd unchanged (04 3.2)
    if (entry & 3) {
        triggerTrap(false, CPU_INSTRUCTION_ADDRESS_MISALIGNED, entry);
        return;
    }

    // first Free or Dead slot from 1 to 7: an ended thread gives its slot back (03 3.4)
    for (int tid = 1; tid < THREADS_COUNT; tid++) {
        auto& t = threads_[tid];

        if (t.getState() == ThreadState::Free || t.getState() == ThreadState::Dead) {
            // reset the whole context, in the mode of its creator (02 3.1), a0 = the argument
            t.init(mem_, tid, entry);
            t.setMode(thread.getMode());
            t.getRegisters()[10] = arg;             // a0 (x10)
            t.setState(ThreadState::Ready);

            // return its id
            registers[rd] = tid;
            return;
        }
    }

    // no available slot found!
    triggerTrap(false, CPU_THREAD_SPAWN_ERROR);
}

// a broken canary is fatal: every other thread stops and the current one traps (true when it happened)
// after the first overflow the canary is no longer checked, so the trap handler can sleep.t on the vblank
bool CPU::stackOverflowed()
{
    if (stack_overflow_ || threads_[current_thread_].checkStackCanary(mem_)) {
        return false;
    }

    stack_overflow_ = true;
    for (int tid = 0; tid < THREADS_COUNT; tid++) {
        if (tid != current_thread_) {
            threads_[tid].end();
        }
    }

    triggerTrap(false, CPU_THREAD_STACK_OVERFLOW_ERROR);
    return true;
}

// trigger
void CPU::triggerTrap(bool is_interrupt, u32 cause, u32 trap_value)
{
    // save the current PC
    writeCSR(CSR_MEPC, threads_[current_thread_].getPC());

    // set cause
    u32 value = cause;
    if (is_interrupt) {
        value |= 0x8000'0000;       // set interrupt bit
    }
    writeCSR(CSR_MCAUSE, value);

    // set trap value
    writeCSR(CSR_MTVAL, trap_value);

    // MPIE = MIE, MIE = 0, MPP = mode, the mode becomes M (02 3.3)
    CPUThread& thread = threads_[current_thread_];
    TrapState& trap = thread.getTrapState();
    u32 mstatus = trap.mstatus & ~(MSTATUS_MPIE | MSTATUS_MIE | MSTATUS_MPP);
    if (trap.mstatus & MSTATUS_MIE) {
        mstatus |= MSTATUS_MPIE;
    }
    mstatus |= static_cast<u32>(thread.getMode()) << MSTATUS_MPP_SHIFT;
    trap.mstatus = mstatus;
    thread.setMode(Mode::M);

    // the current instruction must not write back its PC
    trap_taken_ = true;

    // no handler installed (mtvec = 0): stop the CPU on the faulting instruction
    u32 addr_handler = mtvec_;
    if (addr_handler == 0) {
        cpu_state_ = CPUState::Halted;
        return;
    }

    // jump to handler
    threads_[current_thread_].setPC(addr_handler);
}



// mode used to check a load or a store: MPP when the thread is in M with MPRV = 1 (02 3.5)
Mode CPU::effectiveMode(const CPUThread& thread)
{
    if (thread.getMode() == Mode::M) {
        u32 mstatus = thread.getTrapState().mstatus;
        if ((mstatus & MSTATUS_MPRV) && ((mstatus & MSTATUS_MPP) >> MSTATUS_MPP_SHIFT) != static_cast<u32>(Mode::M)) {
            return Mode::U;
        }
    }
    return thread.getMode();
}

// the attached cartridge, or an empty slot (no cartridge) when none is attached
const Cartridge& CPU::cartridge() const
{
    static const Cartridge empty;
    return cartridge_ != nullptr ? *cartridge_ : empty;
}

// load of size bytes, already aligned and allowed by the zone rights: the zone says who answers
bool CPU::busRead(u32 addr, u32 size, u32& value)
{
    const zones::Zone* zone = zones::find(addr);
    CartThreadState& cart = threads_[current_thread_].getCartState();

    switch (zone->device)
    {
        case zones::Device::Ram:
            value = (size == 1) ? mem_.read8(addr) : (size == 2) ? mem_.read16(addr) : mem_.read32(addr);
            return true;

        case zones::Device::CartHeader:
            value = 0;
            for (u32 i = 0; i < size; i++) {
                value |= static_cast<u32>(cartridge().readHeader(addr - MMAP_CART_HEADER + i)) << (8 * i);
            }
            return true;

        case zones::Device::CartWindow:
            return cartridge().readWindow(cart, addr - MMAP_CART_WINDOW, size, value);

        case zones::Device::Io:
            // only the video, DMA, audio, cartridge, input, MPU and memory card slots are built; every other slot
            // and page faults (05 3.6)
            if (audio_ != nullptr && addr >= IO_AUDIO && addr < IO_AUDIO + IO_PAGE_SIZE) {
                return audio_->readRegister(addr - IO_AUDIO, size, value);
            }
            if (addr >= IO_CARTRIDGE && addr < IO_CARTRIDGE + IO_PAGE_SIZE) {
                return cartridge().readRegister(cart, addr - IO_CARTRIDGE, size, value);
            }
            if (video_ != nullptr && addr >= IO_VIDEO && addr < IO_VIDEO + IO_PAGE_SIZE) {
                return video_->readRegister(addr - IO_VIDEO, size, value);
            }
            if (dma_ != nullptr && addr >= IO_DMA && addr < IO_DMA + IO_PAGE_SIZE) {
                return dma_->readRegister(addr - IO_DMA, size, value);
            }
            if (input_ != nullptr && addr >= IO_INPUTS && addr < IO_INPUTS + IO_PAGE_SIZE) {
                return input_->readRegister(addr - IO_INPUTS, size, value);
            }
            if (mpu_ != nullptr && addr >= IO_MPU && addr < IO_MPU + IO_PAGE_SIZE) {
                return mpu_->readRegister(addr - IO_MPU, size, value);
            }
            if (memcard_ != nullptr && addr >= IO_MEMCARD && addr < IO_MEMCARD + IO_SLOT_SIZE) {
                // the whole slot: the device checks the page and the effective mode (13 3.2)
                return memcard_->readRegister(addr - IO_MEMCARD, size, effectiveMode(threads_[current_thread_]), value);
            }
            return false;
    }
    return false;
}

// store of size bytes, already aligned and allowed by the zone rights
bool CPU::busWrite(u32 addr, u32 size, u32 value)
{
    const zones::Zone* zone = zones::find(addr);

    switch (zone->device)
    {
        case zones::Device::Ram:
            if (size == 1) {
                mem_.write8(addr, static_cast<u8>(value));
            } else if (size == 2) {
                mem_.write16(addr, static_cast<u16>(value));
            } else {
                mem_.write32(addr, value);
            }
            return true;

        case zones::Device::Io:
            if (addr >= IO_CARTRIDGE && addr < IO_CARTRIDGE + IO_PAGE_SIZE) {
                return cartridge().writeRegister(threads_[current_thread_].getCartState(), addr - IO_CARTRIDGE, size, value);
            }
            if (video_ != nullptr && addr >= IO_VIDEO && addr < IO_VIDEO + IO_PAGE_SIZE) {
                return video_->writeRegister(addr - IO_VIDEO, size, value);
            }
            if (dma_ != nullptr && addr >= IO_DMA && addr < IO_DMA + IO_PAGE_SIZE) {
                // the start cycle is the counter value after this store (08 3.5)
                const CPUThread& thread = threads_[current_thread_];
                const DmaStart start{ effectiveMode(thread), thread.getMode(), current_thread_, total_cycles_ + 1, mem_, cartridge() };
                u32 event = 0;
                if (!dma_->writeRegister(addr - IO_DMA, size, value, start, event)) {
                    return false;
                }
                if (event != 0) {
                    wakeThreadOnEvent(event);
                }
                return true;
            }
            if (input_ != nullptr && addr >= IO_INPUTS && addr < IO_INPUTS + IO_PAGE_SIZE) {
                return input_->writeRegister(addr - IO_INPUTS, size, value);
            }
            if (audio_ != nullptr && addr >= IO_AUDIO && addr < IO_AUDIO + IO_PAGE_SIZE) {
                // a refused play raises HW_AUDIOn at once (10 3.5)
                u32 event = 0;
                if (!audio_->writeRegister(addr - IO_AUDIO, size, value, mem_, event)) {
                    return false;
                }
                if (event != 0) {
                    wakeThreadOnEvent(event);
                }
                return true;
            }
            if (mpu_ != nullptr && addr >= IO_MPU && addr < IO_MPU + IO_PAGE_SIZE) {
                bool event = false;
                if (!mpu_->writeRegister(addr - IO_MPU, size, value, event)) {
                    return false;
                }
                if (event) {
                    wakeThreadOnEvent(HW_MPU);
                }
                return true;
            }
            if (memcard_ != nullptr && addr >= IO_MEMCARD && addr < IO_MEMCARD + IO_SLOT_SIZE) {
                // the start cycle is the counter value after this store; a refused command raises
                // HW_MEMCARD at once (13 3.4, 3.5)
                bool event = false;
                if (!memcard_->writeRegister(addr - IO_MEMCARD, size, value, effectiveMode(threads_[current_thread_]),
                                             total_cycles_ + 1, event)) {
                    return false;
                }
                if (event) {
                    wakeThreadOnEvent(HW_MEMCARD);
                }
                return true;
            }
            return false;

        default:
            // CH and CW have no store right: the zone check refused it already
            return false;
    }
}

// access size in bytes of a load/store, from its funct3 (bits 1..0: 0 = byte, 1 = half, 2 = word)
u32 CPU::accessSize(u32 funct3)
{
    return 1u << (funct3 & 0b11);
}


void CPU::setInterruptPending(u32 bits, bool pending)
{
    bits &= MIX_MASK;
    mip_ = pending ? (mip_ | bits) : (mip_ & ~bits);
}

// interrupt check at an instruction boundary of the Running thread (04 3.6).
// Returns true when an interrupt was taken: the cycle is used, nothing is fetched
bool CPU::takePendingInterrupt()
{
    u32 pending = mip_ & mie_;
    if (pending == 0) {
        return false;
    }

    // U can always be interrupted, M only with mstatus.MIE = 1
    const CPUThread& thread = threads_[current_thread_];
    if (thread.getMode() == Mode::M && (thread.getTrapState().mstatus & MSTATUS_MIE) == 0) {
        return false;
    }

    // RISC-V priority: external, software, timer. mepc = the PC of the instruction not run
    u32 code = (pending & MIX_MEI) ? CPU_INT_M_EXTERNAL
             : (pending & MIX_MSI) ? CPU_INT_M_SOFTWARE
             : CPU_INT_M_TIMER;
    triggerTrap(true, code, 0);
    return true;
}

void CPU::execute_instruction()
{
    trap_taken_ = false;
    if (takePendingInterrupt()) {
        return;
    }

    // thread accessor
    CPUThread& thread = threads_[current_thread_];
    auto& registers = thread.getRegisters();
    u32 pc = thread.getPC();

    // the fetch is checked with the mode of the thread (02 3.5)
    if (!zones::allowed(pc, zones::Access::Fetch, thread.getMode(), current_thread_)) {
        triggerTrap(false, CPU_INSTRUCTION_ACCESS_FAULT, pc);
        return;
    }

    // fetch the instruction
    u32 instruction = mem_.read32(pc);

    // decode all the parts
    u8 opcode = decoder::opcode(instruction);
    u8 rd = decoder::rd(instruction);
    u8 rs1 = decoder::rs1(instruction);
    u8 rs2 = decoder::rs2(instruction);
    u8 funct3 = decoder::funct3(instruction);
    u8 funct7 = decoder::funct7(instruction);

    // retrieve the value for RS1 and RS2
    u32 urs1 = registers[rs1];
    u32 urs2 = registers[rs2];

    // Very BIG switch/case
    switch(opcode)
    {
        case OP_LUI:        // load upper immediate
        {
            registers[rd] = decoder::immTypeU(instruction);
            pc += 4;
            break;
        }

        case OP_AUIPC:      // add upper immediate to PC
        {
            registers[rd] = pc + decoder::immTypeU(instruction);
            pc += 4;
            break;
        }

        case OP_JAL:        // jump and link
        {
            // the target must be a multiple of 4: cause 0 on the jump, rd unchanged (04 3.2)
            u32 target = pc + decoder::immTypeJ(instruction);
            if (target & 3) {
                triggerTrap(false, CPU_INSTRUCTION_ADDRESS_MISALIGNED, target);
                break;
            }
            registers[rd] = pc + 4;
            pc = target;
            break;
        }

        case OP_JALR:       // jump and link register
        {
            // only funct3 0 exists
            if (funct3 != 0b000) {
                triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                break;
            }

            i32 imm = decoder::immTypeI(instruction);
            u32 target = (urs1 + imm) & ~1;
            if (target & 3) {
                triggerTrap(false, CPU_INSTRUCTION_ADDRESS_MISALIGNED, target);
                break;
            }
            registers[rd] = pc + 4;
            pc = target;
            break;
        }

        case OP_BRANCH:     // branches
        {
            bool take_branch = false;
            i32 irs1 = static_cast<i32>(urs1);
            i32 irs2 = static_cast<i32>(urs2);
            i32 imm = decoder::immTypeB(instruction);

            switch(funct3)
            {
                case 0b000: // BEQ
                    take_branch = (irs1 == irs2);
                    break;
                case 0b001: // BNE
                    take_branch = (irs1 != irs2);
                    break;
                case 0b100: // BLT
                    take_branch = (irs1 < irs2);
                    break;
                case 0b101: // BGE
                    take_branch = (irs1 >= irs2);
                    break;
                case 0b110: // BLTU
                    take_branch = (urs1 < urs2);
                    break;
                case 0b111: // BGEU
                    take_branch = (urs1 >= urs2);
                    break;
                default:    // funct3 2 and 3 are not assigned
                    triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                    break;
            }

            if (take_branch) {
                u32 target = pc + imm;
                if (target & 3) {
                    triggerTrap(false, CPU_INSTRUCTION_ADDRESS_MISALIGNED, target);
                    break;
                }
                pc = target;
            } else {
                pc += 4;
            }
            break;
        }

        case OP_LOAD:       // load
        {
            i32 imm = decoder::immTypeI(instruction);
            u32 addr = urs1 + imm;

            // only LB, LH, LW, LBU, LHU exist
            if (funct3 == 0b011 || funct3 >= 0b110) {
                triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                return;
            }

            // the address must be a multiple of the size, checked before the zones (04 3.2)
            u32 size = accessSize(funct3);
            if (addr % size != 0) {
                triggerTrap(false, CPU_LOAD_ADDRESS_MISALIGNED, addr);
                return;
            }

            // zone rights with the effective mode (02 3.5); aligned, so the access is in one zone
            if (!zones::allowed(addr, zones::Access::Load, effectiveMode(thread), current_thread_)) {
                triggerTrap(false, CPU_LOAD_ACCESS_FAULT, addr);
                return;     // don't do PC+4, rd is unchanged
            }

            // the memory or the device answers; a device may still refuse the access (07, I/O rules 3, 4)
            u32 value = 0;
            if (!busRead(addr, size, value)) {
                triggerTrap(false, CPU_LOAD_ACCESS_FAULT, addr);
                return;
            }

            switch(funct3)
            {
                case 0b000:     // LB
                    registers[rd] = static_cast<i32>(static_cast<i8>(value));
                    break;
                case 0b001:     // LH
                    registers[rd] = static_cast<i32>(static_cast<i16>(value));
                    break;
                default:        // LW, LBU, LHU
                    registers[rd] = value;
                    break;
            }
            pc += 4;
            break;
        }

        case OP_STORE:      // store
        {
            i32 imm = decoder::immTypeS(instruction);
            u32 addr = urs1 + imm;

            // only SB, SH, SW exist
            if (funct3 > 0b010) {
                triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                return;
            }

            // the address must be a multiple of the size, checked before the zones (04 3.2)
            u32 size = accessSize(funct3);
            if (addr % size != 0) {
                triggerTrap(false, CPU_STORE_ADDRESS_MISALIGNED, addr);
                return;
            }

            // zone rights with the effective mode (02 3.5); aligned, so the access is in one zone
            if (!zones::allowed(addr, zones::Access::Store, effectiveMode(thread), current_thread_)) {
                triggerTrap(false, CPU_STORE_ACCESS_FAULT, addr);
                return;     // don't do PC+4, memory is unchanged
            }

            if (!busWrite(addr, size, urs2)) {
                triggerTrap(false, CPU_STORE_ACCESS_FAULT, addr);
                return;
            }
            pc += 4;
            break;
        }

        case OP_OP_IMM:     // Integer operations with Immediate
        {
            i32 imm = decoder::immTypeI(instruction);
            u32 shamt = decoder::rs2(instruction) & 0x1F;
            i32 irs1 = static_cast<i32>(urs1);

            switch(funct3)
            {
                case 0b000:     // ADDI
                    registers[rd] = urs1 + imm;
                    break;
                case 0b001:     // SLLI or Zbb instruction
                {
                    switch (funct7)
                    {
                        case 0b000'0000:    // SLLI
                            registers[rd] = urs1 << shamt;
                            break;
                        case 0b001'0100:    // BSETI
                            registers[rd] = urs1 | (1u << shamt);
                            break;
                        case 0b010'0100:    // BCLRI
                            registers[rd] = urs1 & ~(1u << shamt);
                            break;
                        case 0b011'0000:    // SEXT.[H,B] / CLZ / CTZ / CPOP
                        {
                            switch (shamt)
                            {
                                case 0b00000:       // CLZ
                                    registers[rd] = std::countl_zero(urs1);
                                    break;
                                case 0b00001:       // CTZ
                                    registers[rd] = std::countr_zero(urs1);
                                    break;
                                case 0b00010:       // CPOP
                                    registers[rd] = std::popcount(urs1);
                                    break;
                                case 0b00100:       // SEXT.B
                                    registers[rd] = static_cast<u32>(static_cast<i8>(urs1));
                                    break;
                                case 0b00101:       // SEXT.H
                                    registers[rd] = static_cast<u32>(static_cast<i16>(urs1));
                                    break;
                                default:
                                    triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                                    break;
                            }
                            break;
                        }
                        case 0b011'0100:    // BINVI
                            registers[rd] = urs1 ^ (1u << shamt);
                            break;
                        default:            // also funct7 bit 0 set: shamt >= 32
                            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                            break;
                    }
                    break;
                }
                case 0b010:     // SLTI
                    registers[rd] = (irs1 < imm) ? 1 : 0;
                    break;
                case 0b011:     // SLTIU
                    registers[rd] = (urs1 < static_cast<u32>(imm)) ? 1 : 0;
                    break;
                case 0b100:     // XORI
                    registers[rd] = urs1 ^ imm;
                    break;
                case 0b101:
                {
                    switch (funct7)
                    {
                        case 0b000'0000:    // SRLI
                            registers[rd] = urs1 >> shamt;
                            break;
                        case 0b010'0000:    // SRAI
                            registers[rd] = irs1 >> shamt;
                            break;
                        case 0b010'0100:    // BEXTI
                            registers[rd] = (urs1 >> shamt) & 1u;
                            break;
                        case 0b001'0100:    // ORC.B (rs2 field 0b00111)
                        {
                            if (shamt == 0b00111) {
                                u32 result = 0;
                                for (u32 byte = 0; byte < 32; byte += 8) {
                                    if ((urs1 >> byte) & 0xFF) {
                                        result |= 0xFFu << byte;
                                    }
                                }
                                registers[rd] = result;
                            } else {
                                triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                            }
                            break;
                        }
                        case 0b011'0000:    // RORI
                            registers[rd] = std::rotr(urs1, shamt);
                            break;
                        case 0b011'0100:    // REV8 (rs2 field 0b11000)
                        {
                            if (shamt != 0b11000) {
                                triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                                break;
                            }
                            registers[rd] = ((urs1 >> 24) & 0xFF)
                                                 | ((urs1 >> 8 ) & 0xFF00)
                                                 | ((urs1 << 8) & 0xFF0000)
                                                 | ((urs1 << 24) & 0xFF000000);
                            break;
                        }
                        default:            // also funct7 bit 0 set: shamt >= 32
                            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                            break;
                    }
                    break;
                }
                case 0b110:     // ORI
                    registers[rd] = urs1 | imm;
                    break;
                case 0b111:     // ANDI
                    registers[rd] = urs1 & imm;
                    break;
            }
            pc += 4;
            break;
        }

        case OP_OP:         // register-register operations
        {
            u32 shamt = urs2 & 0x1F;
            i32 irs1 = static_cast<i32>(urs1);
            i32 irs2 = static_cast<i32>(urs2);

            switch(funct3)
            {
                case 0b000:
                {
                    switch (funct7)
                    {
                        case 0b000'0000:    // ADD
                            registers[rd] = urs1 + urs2;
                            break;
                        case 0b000'0001:    // MUL
                            registers[rd] = urs1 * urs2;
                            break;
                        case 0b010'0000:    // SUB
                            registers[rd] = urs1 - urs2;
                            break;
                        default:
                            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                            break;
                    }
                    break;
                }
                case 0b001:
                {
                    switch (funct7)
                    {
                        case 0b000'0000:    // SLL
                            registers[rd] = urs1 << shamt;
                            break;
                        case 0b000'0001:    // MULH
                        {
                            i64 a = static_cast<i64>(irs1);
                            i64 b = static_cast<i64>(irs2);
                            i64 result = a * b;
                            registers[rd] = static_cast<u32>(result >> 32);
                            break;
                        }
                        case 0b001'0100:    // BSET
                            registers[rd] = urs1 | (1u << shamt);
                            break;
                        case 0b010'0100:    // BCLR
                            registers[rd] = urs1 & ~(1u << shamt);
                            break;
                        case 0b011'0000:    // ROL
                            registers[rd] = std::rotl(urs1, shamt);
                            break;
                        case 0b011'0100:    // BINV
                            registers[rd] = urs1 ^ (1u << shamt);
                            break;
                        default:
                            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                            break;
                    }
                    break;
                }
                case 0b010:
                {
                    switch (funct7)
                    {
                        case 0b000'0000:    // SLT
                            registers[rd] = (irs1 < irs2) ? 1 : 0;
                            break;
                        case 0b001'0000:    // SH1ADD
                            registers[rd] = (urs1 << 1) + urs2;
                            break;
                        case 0b000'0001:    // MULHSU
                        {
                            i64 a = static_cast<i64>(irs1);
                            i64 b = static_cast<i64>(urs2);     // zero-extended: rs2 is unsigned
                            i64 result = a * b;
                            registers[rd] = static_cast<u32>(result >> 32);
                            break;
                        }
                        default:
                            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                            break;
                    }
                    break;
                }
                case 0b011:
                {
                    switch (funct7)
                    {
                        case 0b000'0000:    // SLTU
                            registers[rd] = (urs1 < urs2) ? 1 : 0;
                            break;
                        case 0b000'0001:    // MULHU
                        {
                            u64 a = static_cast<u64>(urs1);
                            u64 b = static_cast<u64>(urs2);
                            u64 result = a * b;
                            registers[rd] = static_cast<u32>(result >> 32);
                            break;
                        }
                        default:
                            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                            break;
                    }
                    break;
                }
                case 0b100:
                {
                    switch (funct7)
                    {
                        case 0b000'0000:    // XOR
                            registers[rd] = urs1 ^ urs2;
                            break;
                        case 0b001'0000:    // SH2ADD
                            registers[rd] = (urs1 << 2) + urs2;
                            break;
                        case 0b010'0000:    // XNOR
                            registers[rd] = ~(urs1 ^ urs2);
                            break;
                        case 0b000'0001:     // DIV
                        {
                            i32 dividend = irs1;
                            i32 divisor = irs2;

                            if (divisor == 0) {
                                registers[rd] = 0xFFFF'FFFF;     // -1
                            } else if (dividend == INT32_MIN && divisor == -1) {
                                registers[rd] = static_cast<u32>(INT32_MIN);     // overflow
                            } else {
                                registers[rd] = static_cast<u32>(dividend / divisor);
                            }
                            break;
                        }
                        case 0b000'0100:    // ZEXT.H & PACK
                        {
                            if (rs2 == 0) {         //< we need the register to be 0 (not its value)
                                // ZEXT.H
                                registers[rd] = urs1 & 0xFFFF;
                            } else {
                                // PACK
                                registers[rd] = (urs1 & 0xFFFF) | (urs2 << 16);
                            }
                            break;
                        }
                        case 0b000'0101:    // MIN
                            registers[rd] = static_cast<u32>(std::min(irs1, irs2));
                            break;
                        default:
                            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                            break;
                    }
                    break;
                }
                case 0b101:
                {
                    switch (funct7)
                    {
                        case 0b000'0000:    // SRL
                            registers[rd] = urs1 >> shamt;
                            break;
                        case 0b000'0001:    // DIVU
                        {
                            if (urs2 == 0) {
                                registers[rd] = 0xFFFF'FFFF; // max unsigned
                            } else {
                                registers[rd] = urs1 / urs2;
                            }
                            break;
                        }
                        case 0b000'0101:    // MINU
                            registers[rd] = std::min(urs1, urs2);
                            break;
                        case 0b000'0111:    // CZERO.EQZ
                            registers[rd] = (urs2 == 0) ? 0 : urs1;
                            break;
                        case 0b010'0000:    // SRA
                            registers[rd] = static_cast<u32>(irs1 >> shamt);
                            break;
                        case 0b010'0100:    // BEXT
                            registers[rd] = (urs1 >> shamt) & 1u;
                            break;
                        case 0b011'0000:    // ROR
                            registers[rd] = std::rotr(urs1, shamt);
                            break;
                        default:
                            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                            break;
                    }
                    break;
                }
                case 0b110:
                {
                    switch (funct7)
                    {
                        case 0b000'0000:    // OR
                            registers[rd] = urs1 | urs2;
                            break;
                        case 0b001'0000:    // SH3ADD
                            registers[rd] = (urs1 << 3) + urs2;
                            break;
                        case 0b010'0000:    // ORN
                            registers[rd] = urs1 | ~urs2;
                            break;
                        case 0b000'0001:    // REM
                        {
                            i32 dividend = irs1;
                            i32 divisor = irs2;

                            if (divisor == 0) {
                                registers[rd] = urs1;
                            } else if (dividend == INT32_MIN && divisor == -1) {
                                registers[rd] = 0;     // overflow
                            } else {
                                registers[rd] = static_cast<u32>(dividend % divisor);
                            }
                            break;
                        }
                        case 0b000'0101:    // MAX
                            registers[rd] = static_cast<u32>(std::max(irs1, irs2));
                            break;
                        default:
                            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                            break;
                    }
                    break;
                }
                case 0b111:
                {
                    switch (funct7)
                    {
                        case 0b000'0000:    // AND
                            registers[rd] = urs1 & urs2;
                            break;
                        case 0b010'0000:    // ANDN
                            registers[rd] = urs1 & ~urs2;
                            break;
                        case 0b000'0001:    // REMU
                        {
                            if (urs2 == 0) {
                                registers[rd] = urs1;
                            } else {
                                registers[rd] = urs1 % urs2;
                            }
                            break;
                        }
                        case 0b000'0100:    // PACKH
                            registers[rd] = (urs1 & 0xFF) | ((urs2 & 0xFF) << 8);
                            break;
                        case 0b000'0101:    // MAXU
                            registers[rd] = std::max(urs1, urs2);
                            break;
                        case 0b000'0111:    // CZERO.NEZ
                            registers[rd] = (urs2 != 0) ? 0 : urs1;
                            break;
                        default:
                            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                            break;
                    }
                    break;
                }
            }
            pc += 4;
            break;
        }

        case OP_CUSTOM:     // custom instruction
        {
            switch (funct3)
            {
                case 0b000:     // new.t rd, rs1, rs2
                    newT(rd, rs1, rs2);
                    break;
                case 0b001:     // yield.t
                    if (!stackOverflowed()) {
                        yieldT();
                    }
                    break;
                case 0b010:     // id.t rd
                    registers[rd] = static_cast<u32>(current_thread_);
                    break;
                case 0b100:     // sleep.t rs1, rs2
                    sleepT(rs1, rs2);
                    break;
                case 0b101:     // wake.t rs1
                    wakeT(rs1);
                    break;
                case 0b111:     // end.t
                    endT();
                    break;
                default:        // funct3 3 and 6 are not assigned
                    triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                    break;
            }
            pc += 4;
            break;
        }

        case OP_MISC_MEM:   // memory ordering
        {
            // one hart, no cache, no reordering: every access is already done
            // in order and every fetch reads memory, so FENCE and FENCE.I do nothing.
            // A DMA or an instruction cache would have to act here.
            switch (funct3)
            {
                case 0b000:     // FENCE (any pred/succ, fm, rd and rs1)
                case 0b001:     // FENCE.I
                    pc += 4;
                    break;
                default:
                    triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                    break;
            }
            break;
        }

        case OP_SYSTEM:     // system instructions
        {
            u32 csr = (instruction >> 20) & 0xFFF;

            // in U, a CSR whose bits [9:8] are not 0 is illegal, before the other checks (02 3.2)
            if (funct3 != 0b000 && thread.getMode() == Mode::U && ((csr >> 8) & 3) != 0) {
                triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                return;
            }

            // a CSR instruction that writes a read-only CSR is illegal, nothing is written (not even rd)
            // CSRRW/CSRRWI always write, the set/clear variants only when rs1 (or uimm) != 0
            bool csr_write = (funct3 == 0b001 || funct3 == 0b101) ||
                             ((funct3 == 0b010 || funct3 == 0b011 || funct3 == 0b110 || funct3 == 0b111) && rs1 != 0);
            if (csr_write && isReadOnlyCSR(csr)) {
                triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                return;
            }

            // a CSR instruction on an unknown number is illegal, before any side effect (01 3.2)
            if (funct3 != 0b000 && !isKnownCSR(csr)) {
                triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                return;
            }

            u32 csr_val = (funct3 != 0b000) ? readCSR(csr) : 0;

            switch (funct3)
            {
                case 0b000:     // ECALL/EBREAK/MRET/WFI
                {
                    u32 funct12 = instruction >> 20;

                    // these instructions have no operands: rd and rs1 must be 0
                    if (rd != 0 || rs1 != 0) {
                        triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                        return;
                    }

                    switch (funct12)
                    {
                        case 0x000:    // ECALL
                        {
                            // environment call: cause 8 from U, 11 from M (02 3.5)
                            bool from_u = thread.getMode() == Mode::U;
                            triggerTrap(false, from_u ? CPU_ECALL_FROM_U_MODE : CPU_ECALL_FROM_M_MODE);

                            // we return early, don't do PC+4
                            return;
                        }
                        case 0x302:     // MRET (02 3.4)
                        {
                            if (thread.getMode() == Mode::U) {
                                triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                                return;
                            }

                            TrapState& trap = thread.getTrapState();
                            u32 mstatus = trap.mstatus;
                            Mode mpp = ((mstatus & MSTATUS_MPP) >> MSTATUS_MPP_SHIFT) == static_cast<u32>(Mode::M) ? Mode::M : Mode::U;

                            // 1-2: the mode becomes MPP, MPRV is cleared when leaving M
                            thread.setMode(mpp);
                            if (mpp != Mode::M) {
                                mstatus &= ~MSTATUS_MPRV;
                            }
                            // 3: MIE = MPIE, MPIE = 1
                            mstatus &= ~MSTATUS_MIE;
                            if (mstatus & MSTATUS_MPIE) {
                                mstatus |= MSTATUS_MIE;
                            }
                            mstatus |= MSTATUS_MPIE;
                            // 4: MPP = U
                            mstatus &= ~MSTATUS_MPP;
                            trap.mstatus = mstatus;

                            // 5: resume at mepc, no + 4
                            thread.setPC(trap.mepc);
                            thread.incrementCycles();
                            registers[0] = 0;
                            return;
                        }
                        case 0x001:     // EBREAK: breakpoint, mepc = mtval = its PC (04 3.3)
                            triggerTrap(false, CPU_BREAKPOINT, pc);
                            return;
                        case 0x105:     // WFI: a hint, does nothing; threads wait with sleep.t (04 3.3)
                            break;
                        default:
                            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                            return;
                    }
                    break;
                }
                case 0b001:     // CSRRW
                {
                    writeCSR(csr, urs1);
                    registers[rd] = csr_val;
                    break;
                }
                case 0b010:     // CSRRS
                {
                    if (rs1 != 0) {
                        writeCSR(csr, csr_val | urs1);
                    }
                    registers[rd] = csr_val;
                    break;
                }
                case 0b011:     // CSRRC
                {
                    if (rs1 != 0) {
                        writeCSR(csr, csr_val & ~urs1);
                    }
                    registers[rd] = csr_val;
                    break;
                }
                case 0b101:     // CSRRWI
                {
                    // rs1 holds the 5-bit immediate
                    writeCSR(csr, rs1);
                    registers[rd] = csr_val;
                    break;
                }
                case 0b110:     // CSRRSI
                {
                    if (rs1 != 0) {
                        writeCSR(csr, csr_val | rs1);
                    }
                    registers[rd] = csr_val;
                    break;
                }
                case 0b111:     // CSRRCI
                {
                    if (rs1 != 0) {
                        writeCSR(csr, csr_val & ~rs1);
                    }
                    registers[rd] = csr_val;
                    break;
                }
                default:        // funct3 4 is not assigned
                    triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
                    return;
            }
            pc += 4;
            break;
        }

        default:            // unknown instruction
            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
            break;
    }

    // a trap already moved the PC to the handler: the instruction has no other effect
    if (trap_taken_) {
        registers[0] = 0;
        return;
    }

    // write back the PC to the thread
    thread.setPC(pc);

    // increase the number of cycles for this thread
    thread.incrementCycles();

    // ensure x0 remains at 0 as per specification
    registers[0] = 0;
}

// read-only CSR are the one starting with 0b11
bool CPU::isReadOnlyCSR(u16 csr)
{
    return (csr >> 10) == 3;
}

// mstatus keeps MIE, MPIE, MPP and MPRV only; MPP 1 or 2 is stored as 0 (U) (02 3.2, decision 11)
u32 CPU::warlMstatus(u32 value)
{
    value &= MSTATUS_MASK;
    u32 mpp = (value & MSTATUS_MPP) >> MSTATUS_MPP_SHIFT;
    if (mpp != static_cast<u32>(Mode::M)) {
        value &= ~MSTATUS_MPP;
    }
    return value;
}

// CSR numbers of the table of 01 3.2; any other number is illegal
bool CPU::isKnownCSR(u16 csr)
{
    switch (csr)
    {
        case CSR_MSTATUS: case CSR_MISA: case CSR_MIE: case CSR_MTVEC:
        case CSR_MCOUNTEREN: case CSR_MENVCFG: case CSR_MSTATUSH: case CSR_MENVCFGH:
        case CSR_MSCRATCH: case CSR_MEPC: case CSR_MCAUSE: case CSR_MTVAL: case CSR_MIP:
        case CSR_CYCLE: case CSR_TIME: case CSR_INSTRET:
        case CSR_CYCLEH: case CSR_TIMEH: case CSR_INSTRETH:
        case CSR_MVENDORID: case CSR_MARCHID: case CSR_MIMPID: case CSR_MHARTID: case CSR_MCONFIGPTR:
            return true;
        default:
            return false;
    }
}

// CSR read/write
u32 CPU::readCSR(u16 csr)
{
    CPUThread& current = threads_[current_thread_];
    TrapState& trap = current.getTrapState();

    switch (csr)
    {
        case CSR_CYCLE:
            return static_cast<u32>(total_cycles_);
        case CSR_CYCLEH:
            return static_cast<u32>(total_cycles_ >> 32);

        case CSR_INSTRET:
            return static_cast<u32>(current.getTotalCycles());
        case CSR_INSTRETH:
            return static_cast<u32>(current.getTotalCycles() >> 32);

        // 3 MHz timebase derived from the global counter, never stored (06 3.1)
        case CSR_TIME:
            return static_cast<u32>(total_cycles_ / CYCLES_PER_TIME_TICK);
        case CSR_TIMEH:
            return static_cast<u32>((total_cycles_ / CYCLES_PER_TIME_TICK) >> 32);

        case CSR_MHARTID:
            return static_cast<u32>(current_thread_);
        case CSR_MISA:
            return MISA_VALUE;
        case CSR_MCOUNTEREN:
            return MCOUNTEREN_VALUE;
        case CSR_MVENDORID: case CSR_MARCHID: case CSR_MIMPID: case CSR_MCONFIGPTR:
        case CSR_MENVCFG: case CSR_MENVCFGH: case CSR_MSTATUSH:
            return 0;

        case CSR_MSTATUS:   return trap.mstatus;
        case CSR_MEPC:      return trap.mepc;
        case CSR_MCAUSE:    return trap.mcause;
        case CSR_MTVAL:     return trap.mtval;
        case CSR_MSCRATCH:  return trap.mscratch;

        case CSR_MTVEC:     return mtvec_;
        case CSR_MIE:       return mie_;
        case CSR_MIP:       return mip_;

        default:
            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
            return 0;
    }
}

void CPU::writeCSR(u16 csr, u32 value)
{
    if (isReadOnlyCSR(csr)) {
        triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
        return;
    }

    CPUThread& current = threads_[current_thread_];
    TrapState& trap = current.getTrapState();

    switch (csr)
    {
        case CSR_MSTATUS:   trap.mstatus = warlMstatus(value); return;
        case CSR_MEPC:      trap.mepc = value & ~3u; return;     // WARL: bits 1:0 read 0 (04 3.4)
        case CSR_MCAUSE:    trap.mcause = value; return;
        case CSR_MTVAL:     trap.mtval = value; return;
        case CSR_MSCRATCH:  trap.mscratch = value; return;

        case CSR_MTVEC:     mtvec_ = value & ~3u; return;        // direct mode only: MODE reads 0 (04 3.4)
        case CSR_MIE:       mie_ = value & MIX_MASK; return;     // WARL: bits 3, 7, 11 only (04 3.6)
        case CSR_MIP:       return;                             // set by the sources only: a write changes nothing (04 decision 10)

        // writes ignored: the ISA and the constant CSRs cannot change
        case CSR_MISA: case CSR_MCOUNTEREN: case CSR_MENVCFG: case CSR_MENVCFGH: case CSR_MSTATUSH:
            return;

        default:
            triggerTrap(false, CPU_MAIN_ILLEGAL_INSTRUCTION);
            return;
    }
}

} // namespace vc
