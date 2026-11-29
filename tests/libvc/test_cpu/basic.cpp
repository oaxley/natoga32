#include <catch2/catch_all.hpp>

#include "instruction_test.h"


using namespace vc;

TEST_CASE("CPU Basics", "[cpu][basic]") {
    InstructionTest test;

    SECTION("Thread 0 is main thread after reset") {
        REQUIRE(test.cpu.getCurrentThreadID() == 0);
    }

    SECTION("Thread 0 starts at RESET_DEFAULT_ADDR") {
        REQUIRE(test.getCtx().getPC() == RESET_DEFAULT_ADDR);
    }

    SECTION("All threads are free except thread 0") {
        REQUIRE(test.getCtx().getState() == ThreadState::Running);

        for (int tid = 1; tid < THREADS_COUNT; tid++) {
            REQUIRE(test.getCtx(tid).getState() == ThreadState::Free);
        }
    }

    SECTION("All registers are set to 0") {
        for (int tid = 0; tid < THREADS_COUNT; tid++) {
            auto& thread = test.getCtx(tid);
            auto& registers = thread.getRegisters();

            for (int r = 0; r < THREADS_REGISTERS; r++) {
                switch (r)
                {
                    case 2:    // specific value for SP (x2)
                    {
                        // top of the thread's 64KiB stack, 16-byte aligned (RISC-V ABI)
                        u32 value = 0x0078'0000 + (tid + 1) * 0x1'0000;
                        REQUIRE(thread.getSP() == value);
                        REQUIRE((thread.getSP() % 16) == 0);
                        REQUIRE(registers[r] == value);
                        break;
                    }
                    case 4:    // specific value for TP (x4)
                    {
                        // 256B of thread local storage per thread
                        u32 value = 0x0020'6000 + tid * 256;
                        REQUIRE(thread.getTP() == value);
                        REQUIRE(registers[r] == value);
                        break;
                    }
                    default:
                        REQUIRE(registers[r] == 0);
                        break;
                }
            }
        }
    }

    SECTION("Stack canary is written at the bottom of each thread stack") {
        for (int tid = 0; tid < THREADS_COUNT; tid++) {
            u32 canary_addr = 0x0078'0000 + tid * 0x1'0000;
            REQUIRE(test.mem.read32(canary_addr) == STACK_CANARY_VALUE);
        }
    }

    SECTION("CPU State should be running") {
        REQUIRE(test.cpu.getState() == CPUState::Running);
    }

    SECTION("Registers of a thread are written and read through the thread context") {
        int thread_id = 6;
        int reg_num = 14;
        u32 value = 0xBAADF00D;

        test.setReg(reg_num, value, thread_id);
        REQUIRE(test.getReg(reg_num, thread_id) == value);
        REQUIRE(test.getReg(reg_num, 5) == 0);
    }
}

TEST_CASE("Thread context lives in the CPU", "[cpu][threads]") {
    InstructionTest test;

    SECTION("reset gives the main thread state and PC") {
        REQUIRE(test.getCtx(0).getState() == ThreadState::Running);
        REQUIRE(test.getCtx(0).getPC() == RESET_DEFAULT_ADDR);
        REQUIRE(test.getCtx(3).getState() == ThreadState::Free);
    }

    SECTION("setPC is kept by the thread") {
        test.getCtx(0).setPC(0x01A0'0010);
        REQUIRE(test.getCtx(0).getPC() == 0x01A0'0010);
    }

    SECTION("sleep / wake / end update the thread context") {
        test.getCtx(1).sleep(100, 0x42, 50);
        REQUIRE(test.getCtx(1).getState() == ThreadState::Sleeping);
        REQUIRE(test.getCtx(1).getWaitKey() == 0x42);
        REQUIRE(test.getCtx(1).getSleepUntil() == 150);

        test.getCtx(1).wake();
        REQUIRE(test.getCtx(1).getState() == ThreadState::Ready);
        REQUIRE(test.getCtx(1).getWaitKey() == 0);
        REQUIRE(test.getCtx(1).getSleepUntil() == 0);

        test.getCtx(1).end();
        REQUIRE(test.getCtx(1).getState() == ThreadState::Dead);
    }

    SECTION("total cycles are kept by the thread") {
        test.getCtx(0).incrementCycles();
        test.getCtx(0).incrementCycles();
        REQUIRE(test.getCtx(0).getTotalCycles() == 2);
    }

    SECTION("init resets a used thread context") {
        test.getCtx(5).sleep(100, 0x1234, 77);
        test.getCtx(5).incrementCycles();
        test.getCtx(5).init(test.mem, 5, 0x01A0'0100);
        REQUIRE(test.getCtx(5).getWaitKey() == 0);
        REQUIRE(test.getCtx(5).getSleepUntil() == 0);
        REQUIRE(test.getCtx(5).getTotalCycles() == 0);
        REQUIRE(test.getCtx(5).getPC() == 0x01A0'0100);
        REQUIRE(test.getCtx(5).getState() == ThreadState::Free);
    }
}
