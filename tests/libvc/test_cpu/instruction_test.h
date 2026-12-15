// Helper class for instruction testing
#pragma once
#include <array>

#include "core/memory/memory.h"
#include "core/cpu/cpu.h"
#include "core/scheduler.h"

using namespace vc;

struct ThreadTest
{
    u32 size;           // code size
    u32 addr;           // current code address
    u32 old_pc;         // previous PC before execution
};

class InstructionTest
{
private:
    std::array<ThreadTest, THREADS_COUNT> thread_;

public:
    Memory mem;
    Scheduler sched;    // the start-of-cycle device steps, wired to the CPU
    CPU cpu;

    InstructionTest() :
        thread_{}, mem(), cpu(mem)
    {
        cpu.setScheduler(&sched);
        for (int tid = 0; tid < THREADS_COUNT; tid++) {
            thread_[tid].size = 0;
            thread_[tid].addr = MMAP_CODE;
            thread_[tid].old_pc = 0;
        }
    }

    CPUThread& getCtx(int tid = 0)
    {
        return cpu.getThread(tid);
    }

    void loadInstruction(u32 instr, u32 offset = 0, int tid = 0)
    {
        u32 addr = thread_[tid].addr + offset + (thread_[tid].size * sizeof(u32));
        mem.write32(addr, instr);
        if (thread_[tid].size == 0) {
            getCtx(tid).setPC(addr);
            thread_[tid].old_pc = addr;
        }
        thread_[tid].size++;
    }

    void reset(int tid = 0)
    {
        thread_[tid].size = 0;
        thread_[tid].addr = MMAP_CODE;
        thread_[tid].old_pc = MMAP_CODE;
    }

    u32 readCsr(u16 csr, int tid = 0) {
        return cpu.peekCSR(csr, tid);
    }

    void writeCsr(u16 csr, u32 value, int tid = 0) {
        cpu.pokeCSR(csr, value, tid);
    }

    u32 getPC(int tid = 0) {
        return getCtx(tid).getPC();
    }

    void execute(int cycles = 1)
    {
        for (int i = 0; i < cycles; i++) {
            cpu.tick();
        }
    }

    u32 getReg(int r, int tid = 0) {
        return getCtx(tid).getRegisters()[r];
    }

    void setReg(int r, u32 value, int tid = 0) {
        getCtx(tid).getRegisters()[r] = value;
    }

    u32 deltaPC(int tid = 0) {
        u32 new_pc = getCtx(tid).getPC();
        u32 delta = new_pc - thread_[tid].old_pc;
        thread_[tid].old_pc = new_pc;
        return delta;
    }
};
