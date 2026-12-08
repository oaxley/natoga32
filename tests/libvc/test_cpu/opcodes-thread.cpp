#include <catch2/catch_all.hpp>
#include <iostream>

#include "instruction_test.h"
#include "core/cpu/csr.h"
#include "vc/exceptions.h"

using namespace vc;

TEST_CASE("Thread instructions", "[cpu][instruction][thread]") {
    InstructionTest test;

    SECTION("NEW.T") {
        u32 value = MMAP_CODE + 0x100;
        test.setReg(3, value);
        test.loadInstruction(0x0001810b);          // NEW.T x2, x3
        test.execute();

        // count the number of threads
        int count = 0;
        for (int tid = 0; tid < THREADS_COUNT; tid++) {
            switch (test.getCtx(tid).getState())
            {
                case ThreadState::Running:
                case ThreadState::Ready:
                    count++;
                    break;
                default:
                    break;
            }
        }

        int tid = test.getReg(2, 0);
        REQUIRE(count == 2);
        REQUIRE(tid != 0);
        REQUIRE(test.getCtx(tid).getPC() == value);
        REQUIRE(test.deltaPC() == 4);
    }

    SECTION("END.T") {
        // load instruction in T0 NEW.T + YIELD
        u32 value = MMAP_CODE + 0x100;
        test.setReg(3, value);
        test.loadInstruction(0x0001810b);       // NEW.T x2, x3
        test.loadInstruction(0x0000100b);       // YIELD.T

        // 1st tick
        test.execute();

        // ensure we get ourself a new thread
        u32 tid = test.getReg(2);
        REQUIRE(test.getCtx(tid).getPC() == value);

        // execute the yield on thread 0
        test.execute();

        // checks
        REQUIRE((u32)test.cpu.getCurrentThreadID() == tid);
        REQUIRE(test.getCtx(tid).getState() == ThreadState::Running);
        REQUIRE(test.getCtx(0).getState() == ThreadState::Ready);

        // load END.T instruction into T1
        test.loadInstruction(0x0000700b, 0x100, tid);
        test.execute();

        // check we are back to T0
        REQUIRE((u32)test.cpu.getCurrentThreadID() == 0);
        REQUIRE(test.getCtx(0).getState() == ThreadState::Running);
        REQUIRE(test.getCtx(tid).getState() == ThreadState::Dead);
    }

    SECTION("ID.T") {
        // load id.t, new.t and then yield.t
        u32 value = MMAP_CODE + 0x100;
        test.loadInstruction(0x0000220B);       // ID.T x4
        test.setReg(3, value);
        test.loadInstruction(0x0001810b);       // NEW.T x2, x3
        test.loadInstruction(0x0000100b);       // YIELD.T

        // ID.T
        test.execute();
        REQUIRE(test.getReg(4) == 0);

        // NEW.T
        test.execute();
        u32 tid = test.getReg(2);
        REQUIRE(tid != 0);
        REQUIRE(test.getCtx(tid).getPC() == value);

        // load ID.T in the second thread
        test.loadInstruction(0x0000220B, 0x100, tid);

        // T0 YIELD.T
        test.execute();

        // T1 ID.T
        test.execute();
        REQUIRE(test.getReg(4, tid) == 1);
    }

    SECTION("SLEEP.T - State verification") {
        // create a new thread
        u32 value = MMAP_CODE + 0x100;
        test.setReg(3, value);
        test.loadInstruction(0x0001810b);       // NEW.T x2, x3
        test.execute();

        // sleep.t with a waitkey
        test.setReg(2, 0x1234);
        test.loadInstruction(0x0001400B);       // SLEEP.T x2, x0
        test.execute();

        // check status
        REQUIRE(test.getCtx(0).getState() == ThreadState::Sleeping);
        REQUIRE(test.getCtx(1).getState() == ThreadState::Running);
    }

    SECTION("SLEEP.T / WAKE.T - Waitkey") {
        // Thread 0: new + sleep
        u32 value = MMAP_CODE + 0x100;
        test.setReg(3, value);
        test.loadInstruction(0x0001810b);       // NEW.T x2, x3
        test.execute();

        test.setReg(2, 0x1234);              // x2 = 0x1234
        test.loadInstruction(0x0001400B);       // SLEEP.T x2, x0
        test.execute();

        // check status
        REQUIRE(test.getCtx(0).getState() == ThreadState::Sleeping);
        REQUIRE(test.getCtx(1).getState() == ThreadState::Running);

        // Thread 1: wake
        test.setReg(10, 0x1234, 1);      // x10 = 0x1234
        test.loadInstruction(0x0005500B, 0x100, 1);       // WAKE.T x10
        test.execute();

        REQUIRE(test.getCtx(0).getState() == ThreadState::Ready);
    }

    SECTION("SLEEP.T - Sleep until") {
        // load instruction in T0 NEW.T + YIELD
        u32 value = MMAP_CODE + 0x100;
        test.setReg(3, value);
        test.loadInstruction(0x0001810b);       // NEW.T x2, x3
        test.loadInstruction(0x0000100b);       // YIELD.T
        test.loadInstruction(0x00100013);       // NOP #1
        test.loadInstruction(0x00100013);       // NOP #2
        test.loadInstruction(0x00100013);       // NOP #3
        test.loadInstruction(0x00100013);       // NOP #4
        test.loadInstruction(0x0000100b);       // YIELD.T
        test.execute(2);

        // check status #1
        REQUIRE(test.getCtx(0).getState() == ThreadState::Ready);
        REQUIRE(test.getCtx(1).getState() == ThreadState::Running);

        // load sleep instruction in T1
        test.loadInstruction(0x00400513, 0x100, 1);       // ADDI x10, x0, 4
        test.loadInstruction(0x00A0400B, 0x100, 1);       // SLEEP x10, x0
        test.loadInstruction(0x00100013, 0x100, 1);       // NOP #1
        test.execute(2);

        // check status #2 -> T1 should be sleeping
        REQUIRE(test.getCtx(0).getState() == ThreadState::Running);
        REQUIRE(test.getCtx(1).getState() == ThreadState::Sleeping);

        // execute all the nops + yield
        test.execute(5);

        // check status #3 -> T1 should be running
        REQUIRE(test.getCtx(0).getState() == ThreadState::Ready);
        REQUIRE(test.getCtx(1).getState() == ThreadState::Running);
    }

    SECTION("YIELD.T - With one new thread") {
        // load instruction in T0 NEW.T + YIELD
        u32 value = MMAP_CODE + 0x100;
        test.setReg(3, value);
        test.loadInstruction(0x0001810b);       // NEW.T x2, x3
        test.loadInstruction(0x0000100b);       // YIELD.T

        // 1st tick
        test.execute();

        // ensure we get ourself a new thread
        u32 tid = test.getReg(2);
        REQUIRE(test.getCtx(tid).getPC() == value);

        // execute the yield on thread 0
        test.execute();

        // checks
        REQUIRE((u32)test.cpu.getCurrentThreadID() == tid);
        REQUIRE(test.getCtx(tid).getState() == ThreadState::Running);
        REQUIRE(test.getCtx(0).getState() == ThreadState::Ready);

        // load YIELD.T instruction into T1
        test.loadInstruction(0x0000100b, 0x100, tid);
        test.execute();

        // check we are back to T0
        REQUIRE((u32)test.cpu.getCurrentThreadID() == 0);
        REQUIRE(test.getCtx(0).getState() == ThreadState::Running);
        REQUIRE(test.getCtx(tid).getState() == ThreadState::Ready);
    }

    SECTION("YIELD.T - Only one thread") {
        // load YIELD instruction in T0
        test.loadInstruction(0x0000100b);

        // execute
        test.execute();

        // checks
        REQUIRE(test.cpu.getCurrentThreadID() == 0);
        REQUIRE(test.getCtx(0).getState() == ThreadState::Running);
    }
}

TEST_CASE("NEW.T resets the thread context of the reused slot", "[cpu][instruction][thread]") {
    InstructionTest test;

    // dirty the context of thread 1 (the first Free slot), as a previous use would
    test.getCtx(1).sleep(100, 0x1234, 77);      // waitkey, sleep_until
    test.getCtx(1).wake();                      // back to Ready, then Free: the fields stay dirty
    test.getCtx(1).setState(ThreadState::Free);
    for (int i = 0; i < 88; i++) {
        test.getCtx(1).incrementCycles();       // total_cycles
    }

    u32 entry = MMAP_CODE + 0x100;
    test.setReg(3, entry);
    test.loadInstruction(0x0001810b);           // NEW.T x2, x3
    test.execute();

    REQUIRE(test.getReg(2) == 1);
    REQUIRE(test.getCtx(1).getState() == ThreadState::Ready);
    REQUIRE(test.getCtx(1).getPC() == entry);
    REQUIRE(test.getCtx(1).getWaitKey() == 0);
    REQUIRE(test.getCtx(1).getSleepUntil() == 0);
    REQUIRE(test.getCtx(1).getTotalCycles() == 0);
}

namespace
{

// new.t rd, rs1, rs2: R format, opcode 0x0B, funct3 0 (03 3.1)
constexpr u32 newT(u32 rd, u32 rs1, u32 rs2)
{
    return (rs2 << 20) | (rs1 << 15) | (rd << 7) | 0x0B;
}

constexpr u32 YIELD_T = 0x0000'100B;
constexpr u32 END_T   = 0x0000'700B;

}

TEST_CASE("NEW.T passes rs2 to the new thread in a0", "[cpu][instruction][thread]") {
    InstructionTest test;
    const u32 entry = MMAP_CODE + 0x100;

    SECTION("a0 = rs2, sp = top of its stack, every other register 0 (tp included)") {
        test.setReg(3, entry);
        test.setReg(4, 0x1234'5678);
        test.setReg(4, 0x1234'5678, 1);         // a stale value in the slot itself
        test.loadInstruction(newT(2, 3, 4));
        test.execute();

        REQUIRE(test.getReg(2) == 1);
        REQUIRE(test.getReg(10, 1) == 0x1234'5678);
        REQUIRE(test.getReg(2, 1) == STACK_TOP(1));
        for (int r = 0; r < THREADS_REGISTERS; r++) {
            if (r != 2 && r != 10) {
                CAPTURE(r);
                REQUIRE(test.getReg(r, 1) == 0);
            }
        }
        REQUIRE(test.getReg(4) == 0x1234'5678);  // the creator keeps its registers
    }

    SECTION("new.t a0, a1, a0: the child gets the old a0, the creator gets the tid") {
        test.setReg(11, entry);
        test.setReg(10, 0xCAFE'0000);
        test.loadInstruction(newT(10, 11, 10));
        test.execute();

        REQUIRE(test.getReg(10) == 1);
        REQUIRE(test.getReg(10, 1) == 0xCAFE'0000);
    }

    SECTION("new.t a1, a1, a2: rs1 is read before rd is written") {
        test.setReg(11, entry);
        test.setReg(12, 7);
        test.loadInstruction(newT(11, 11, 12));
        test.execute();

        REQUIRE(test.getReg(11) == 1);
        REQUIRE(test.getPC(1) == entry);
        REQUIRE(test.getReg(10, 1) == 7);
    }

    SECTION("rs2 = x0 gives a0 = 0: the two-operand form behaves as before") {
        test.setReg(3, entry);
        test.loadInstruction(newT(2, 3, 0));
        test.execute();

        REQUIRE(test.getReg(10, 1) == 0);
        REQUIRE(test.getCtx(1).getState() == ThreadState::Ready);
    }
}

TEST_CASE("tp is 0 at reset and in a new thread", "[cpu][instruction][thread]") {
    InstructionTest test;
    REQUIRE(test.getReg(4) == 0);
    REQUIRE(test.getReg(2) == STACK_TOP(0));

    test.setReg(3, MMAP_CODE + 0x100);
    test.setReg(4, 0xDEAD'BEEF);
    test.loadInstruction(newT(5, 3, 4));
    test.execute();
    REQUIRE(test.getReg(4, 1) == 0);
}

TEST_CASE("NEW.T reuses the slot of an ended thread", "[cpu][instruction][thread]") {
    InstructionTest test;
    const u32 entry = MMAP_CODE + 0x1000;
    test.mem.write32(entry, END_T);

    SECTION("7 threads running, one ends: new.t gets its id") {
        test.setReg(3, entry);
        for (int i = 0; i < THREADS_COUNT; i++) {
            test.loadInstruction(newT(2, 3, 0));
        }
        test.execute(THREADS_COUNT - 1);
        for (int tid = 1; tid < THREADS_COUNT; tid++) {
            REQUIRE(test.getCtx(tid).getState() == ThreadState::Ready);
        }

        test.getCtx(4).end();
        REQUIRE(test.getCtx(4).getState() == ThreadState::Dead);
        test.execute();                         // 8th new.t
        REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
        REQUIRE(test.getReg(2) == 4);
        REQUIRE(test.getCtx(4).getState() == ThreadState::Ready);
    }

    SECTION("the first Free or Dead slot from 1 to 7 is taken") {
        test.setReg(3, entry);
        test.loadInstruction(newT(2, 3, 0));
        test.loadInstruction(newT(2, 3, 0));
        test.loadInstruction(newT(2, 3, 0));
        test.execute(2);                        // slots 1 and 2
        test.getCtx(1).end();                   // 1 Dead, 2 Ready, 3 Free
        test.execute();
        REQUIRE(test.getReg(2) == 1);
    }

    SECTION("start and end a thread 20 times: never runs out of slots") {
        test.setReg(3, entry);
        for (int i = 0; i < 20; i++) {
            test.loadInstruction(newT(2, 3, 0));
            test.loadInstruction(YIELD_T);
        }
        for (int i = 0; i < 20; i++) {
            CAPTURE(i);
            test.execute();                     // new.t
            REQUIRE(test.readCsr(CSR_MCAUSE) == 0);
            REQUIRE(test.getReg(2) == 1);
            test.execute();                     // yield.t: the child runs
            REQUIRE(test.cpu.getCurrentThreadID() == 1);
            test.execute();                     // end.t: back to thread 0
            REQUIRE(test.getCtx(1).getState() == ThreadState::Dead);
            REQUIRE(test.cpu.getCurrentThreadID() == 0);
        }
    }
}

TEST_CASE("NEW.T: a reused slot shows nothing of the old thread", "[cpu][instruction][thread]") {
    InstructionTest test;
    const u32 entry = MMAP_CODE + 0x100;

    // an old thread 1 that ended with a dirty context
    CPUThread& old = test.getCtx(1);
    old.getRegisters().fill(0x5555'5555);
    old.setPC(MMAP_CODE + 0x2000);
    old.setMode(Mode::U);
    old.getTrapState().mstatus = MSTATUS_MPIE;
    old.getTrapState().mepc = 0x1111'1110;
    old.getTrapState().mcause = 7;
    old.getTrapState().mtval = 0x2222;
    old.getTrapState().mscratch = 0x3333;
    old.getCartState() = { CART_ASSET_IN_USE | 2, 5 };
    old.sleep(100, 0x1234, 77);
    for (int i = 0; i < 88; i++) {
        old.incrementCycles();
    }
    old.end();
    test.mem.write32(STACK_BOTTOM(1), 0);       // broken canary

    test.setReg(3, entry);
    test.setReg(4, 42);
    test.loadInstruction(newT(2, 3, 4));
    test.execute();

    CPUThread& t = test.getCtx(1);
    REQUIRE(test.getReg(2) == 1);
    REQUIRE(t.getState() == ThreadState::Ready);
    REQUIRE(t.getPC() == entry);
    REQUIRE(t.getMode() == Mode::M);            // the mode of the creator
    REQUIRE(t.getRegisters()[10] == 42);
    REQUIRE(t.getRegisters()[2] == STACK_TOP(1));
    REQUIRE(t.getRegisters()[1] == 0);
    REQUIRE(t.getRegisters()[31] == 0);
    REQUIRE(t.getTrapState().mstatus == 0);
    REQUIRE(t.getTrapState().mepc == 0);
    REQUIRE(t.getTrapState().mcause == 0);
    REQUIRE(t.getTrapState().mtval == 0);
    REQUIRE(t.getTrapState().mscratch == KSTACK_TOP(1));
    REQUIRE(t.getCartState().asset == 0);
    REQUIRE(t.getCartState().window_pos == 0);
    REQUIRE(t.getWaitKey() == 0);
    REQUIRE(t.getSleepUntil() == 0);
    REQUIRE(t.getTotalCycles() == 0);
    REQUIRE(test.mem.read32(STACK_BOTTOM(1)) == STACK_CANARY_VALUE);
}

TEST_CASE("NEW.T with no Free or Dead slot changes nothing", "[cpu][instruction][thread][trap]") {
    InstructionTest test;
    test.writeCsr(CSR_MTVEC, MMAP_CODE + 0x800);
    test.setReg(3, MMAP_CODE + 0x100);
    test.setReg(4, 99);
    for (int i = 0; i < THREADS_COUNT; i++) {
        test.loadInstruction(newT(2, 3, 4));
    }
    test.execute(THREADS_COUNT - 1);
    test.getCtx(5).sleep(test.cpu.getTotalCycles(), 0x1000'0000, 0);     // Sleeping still holds its slot

    ThreadState states[THREADS_COUNT];
    for (int tid = 0; tid < THREADS_COUNT; tid++) {
        states[tid] = test.getCtx(tid).getState();
    }
    test.setReg(2, 0xAAAA);
    test.execute();

    REQUIRE(test.readCsr(CSR_MCAUSE) == CPU_THREAD_SPAWN_ERROR);
    REQUIRE(test.getReg(2) == 0xAAAA);
    for (int tid = 1; tid < THREADS_COUNT; tid++) {
        CAPTURE(tid);
        REQUIRE(test.getCtx(tid).getState() == states[tid]);
        REQUIRE(test.getReg(10, tid) == 99);
    }
}
