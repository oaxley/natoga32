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
 * @brief	Tests - the audio chip through the CPU: register page, sample cycles, sleep.t done condition (10 3.4, 3.11, 3.12)
 */

#include <catch2/catch_all.hpp>

#include "instruction_test.h"
#include "audio_track_builder.h"
#include "core/audio/audio.h"
#include "core/cpu/csr.h"
#include "vc/events.h"
#include "vc/exceptions.h"

using namespace vc;

namespace
{

constexpr u32 TRAP_HANDLER = 0x0000'0200;
constexpr u32 USER = MMAP_CODE + 0x400;

constexpr u32 LW_X3_X1 = 0x0000A183;        // lw x3, 0(x1)
constexpr u32 LB_X3_X1 = 0x00008183;        // lb x3, 0(x1)
constexpr u32 SW_X2_X1 = 0x0020A023;        // sw x2, 0(x1)
constexpr u32 SH_X2_X1 = 0x00209023;        // sh x2, 0(x1)
constexpr u32 MRET     = 0x3020'0073;
constexpr u32 SLEEP_T_A0_A1 = 0x00B5400B;   // sleep.t a0, a1
constexpr u32 NOP      = 0x0000'0013;

struct AudioCpuTest : InstructionTest
{
    Audio audio;

    AudioCpuTest()
    {
        cpu.setAudio(&audio);
        sched.setAudio(&audio);
        writeCsr(CSR_MTVEC, TRAP_HANDLER);
    }

    /// run one instruction on thread 0, in M or in U, with x1 = addr and x2 = x2_value
    void run(u32 instr, u32 addr, u32 x2_value = 0, bool user = false)
    {
        reset();
        getCtx().setMode(Mode::M);
        if (user) {
            writeCsr(CSR_MEPC, USER);
            writeCsr(CSR_MSTATUS, 0);
            loadInstruction(MRET);
            execute();
            REQUIRE(getCtx().getMode() == Mode::U);
            mem.write32(USER, instr);
        } else {
            loadInstruction(instr);
        }
        setReg(1, addr);
        setReg(2, x2_value);
        setReg(3, 0xAAAA);
        writeCsr(CSR_MCAUSE, 0);
        execute();
    }
    u32 cause() { return readCsr(CSR_MCAUSE); }
};

} // namespace


TEST_CASE("Audio register page through the CPU, in M and in U (10 3.4, step 10)", "[audio][cpu]") {
    AudioCpuTest test;
    const bool user = GENERATE(false, true);
    CAPTURE(user);

    test.run(LW_X3_X1, IO_AUDIO + AUDIO_ID, 0, user);
    REQUIRE(test.cause() == 0);
    REQUIRE(test.getReg(3) == AUDIO_ID_VALUE);

    test.run(SW_X2_X1, IO_AUDIO + AUDIO_CLAIM, 0x0000'0101, user);
    REQUIRE(test.cause() == 0);
    test.run(LW_X3_X1, IO_AUDIO + AUDIO_FREE, 0, user);
    REQUIRE(test.getReg(3) == (0x00FF'FFFF & ~0x101u));

    // a refused value is a code, not a trap
    test.run(SW_X2_X1, IO_AUDIO + AUDIO_MASTER, 1000, user);
    REQUIRE(test.cause() == 0);
    test.run(LW_X3_X1, IO_AUDIO + AUDIO_ERROR, 0, user);
    REQUIRE(test.getReg(3) == (AUDIO_ERR_VALUE | 0xFF00));

    // faults: read-only store, reserved offset, byte / halfword, page 1
    test.run(SW_X2_X1, IO_AUDIO + AUDIO_FREE, 0, user);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    test.run(LW_X3_X1, IO_AUDIO + AUDIO_REGS_END, 0, user);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    REQUIRE(test.getReg(3) == 0xAAAA);
    test.run(LB_X3_X1, IO_AUDIO + AUDIO_ID, 0, user);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    test.run(SH_X2_X1, IO_AUDIO + AUDIO_MASTER, 1, user);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
    test.run(LW_X3_X1, IO_AUDIO + IO_PAGE_SIZE, 0, user);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    test.run(SW_X2_X1, IO_AUDIO + IO_PAGE_SIZE + AUDIO_MASTER, 1, user);
    REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
}

TEST_CASE("Audio page faults when no audio chip is attached", "[audio][cpu]") {
    AudioCpuTest test;
    test.cpu.setAudio(nullptr);
    test.sched.setAudio(nullptr);
    test.run(LW_X3_X1, IO_AUDIO + AUDIO_ID);
    REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
}

TEST_CASE("Audio: one sample at every cycle n x 375, running or idle (10 3.12)", "[audio][cpu]") {
    AudioCpuTest test;
    for (int i = 0; i < 1000; i++) {
        test.loadInstruction(NOP);
    }

    // sample 0 at cycle 0, before the first instruction
    test.execute(1);
    REQUIRE(test.audio.sampleCount() == 1);
    test.execute(374);
    REQUIRE(test.audio.sampleCount() == 1);             // cycles 1-374
    test.execute(1);
    REQUIRE(test.audio.sampleCount() == 2);             // cycle 375
    test.execute(375);
    REQUIRE(test.audio.sampleCount() == 3);             // cycle 750

    SECTION("idle ticks and idle skips produce the same samples") {
        // thread 0 sleeps on HW_VBLANK, which nobody raises here
        test.reset();
        test.loadInstruction(SLEEP_T_A0_A1);
        test.setReg(10, HW_VBLANK);
        test.setReg(11, 0);
        test.execute();
        REQUIRE(test.cpu.getState() == CPUState::Idle);
        const u64 start = test.cpu.getTotalCycles();     // 752

        // the skip never jumps over a sample cycle: it stops just before it, the next tick produces it
        u64 done = 0;
        const u64 budget = 10'000;
        while (done < budget) {
            const u64 skipped = test.cpu.skipIdle(budget - done);
            if (skipped == 0) {
                test.execute();
                done += 1;
            } else {
                REQUIRE((test.cpu.getTotalCycles() % CYCLES_PER_SAMPLE == 0 || done + skipped == budget));
                done += skipped;
            }
        }
        const u64 end = start + budget;
        REQUIRE(test.cpu.getTotalCycles() == end);
        REQUIRE(test.audio.sampleCount() == (end + CYCLES_PER_SAMPLE - 1) / CYCLES_PER_SAMPLE);
    }
}

TEST_CASE("Audio: no sample while the CPU is halted (10 3.12)", "[audio][cpu]") {
    AudioCpuTest test;
    test.writeCsr(CSR_MTVEC, 0);                        // a trap without a handler halts the CPU
    test.loadInstruction(0xFFFF'FFFF);                  // illegal
    test.execute();
    REQUIRE(test.cpu.getState() == CPUState::Halted);
    const u64 samples = test.audio.sampleCount();
    test.execute(2000);
    REQUIRE(test.audio.sampleCount() == samples);
}

TEST_CASE("sleep.t HW_AUDIOn on a stopped player yields (10 3.11, 03 3.6)", "[audio][cpu][threads]") {
    AudioCpuTest test;
    test.loadInstruction(SLEEP_T_A0_A1);
    test.setReg(10, HW_AUDIO2);
    test.setReg(11, 0);
    test.execute();
    REQUIRE(test.audio.playerStopped(2));
    REQUIRE(test.getCtx(0).getState() != ThreadState::Sleeping);
    REQUIRE(test.cpu.getState() == CPUState::Running);

    SECTION("without an audio chip the thread sleeps") {
        AudioCpuTest bare;
        bare.cpu.setAudio(nullptr);
        bare.sched.setAudio(nullptr);
        bare.loadInstruction(SLEEP_T_A0_A1);
        bare.setReg(10, HW_AUDIO2);
        bare.setReg(11, 0);
        bare.execute();
        REQUIRE(bare.getCtx(0).getState() == ThreadState::Sleeping);
    }
}

TEST_CASE("sleep.t HW_AUDIOn on a playing player sleeps until the track end (10 3.11, 3.12)", "[audio][cpu][threads][player]") {
    AudioCpuTest test;
    // one row at speed 1, 255 BPM: one tick of 470 samples, the end at sample 470
    test::TrackBuilder t;
    t.bpm = 255;
    t.samples.push_back(test::constantSample(1000));
    t.pattern(0, 1)[0][0] = test::BuiltCell{ 49, 1 };
    t.write(test.mem, 0x2000);
    u32 event = 0;
    REQUIRE(test.audio.writeRegister(AUDIO_PLAYER_BASE + PLAY_TRACK, 4, 0x2000, test.mem, event));
    REQUIRE(test.audio.writeRegister(AUDIO_PLAYER_BASE + PLAY_CTL, 4, PLAY_CTL_PLAY, test.mem, event));
    REQUIRE(event == 0);

    test.loadInstruction(SLEEP_T_A0_A1);
    test.setReg(10, HW_AUDIO0);
    test.setReg(11, 0);
    test.execute();
    REQUIRE(test.getCtx(0).getState() == ThreadState::Sleeping);

    u64 woke_at = 0;
    for (int i = 0; i < 200'000 && woke_at == 0; i++) {
        test.execute();
        if (test.getCtx(0).getState() != ThreadState::Sleeping) {
            woke_at = test.cpu.getTotalCycles();
        }
    }
    REQUIRE(test.audio.playerStopped(0));
    // raised at the cycle of sample 470, the waiter runs from there
    REQUIRE(woke_at >= 470 * CYCLES_PER_SAMPLE);
    REQUIRE(woke_at <= 470 * CYCLES_PER_SAMPLE + 1);
}
