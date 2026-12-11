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
 * @brief	Tests - Boot ROM trap handler from U: crash screen of a game (14 3.7, 3.8)
 */

#include <catch2/catch_all.hpp>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "console.h"
#include "core/cpu/cpu.h"
#include "core/memory/memory.h"
#include "core/constants.h"
#include "core/cpu/csr.h"
#include "rom_screen.h"

using namespace vc;

namespace
{

constexpr u16 COLOR_ERROR = 0xF800;

// ROM state block at ROMRAM_STATE: RS_* and BOOT_* in rom/rom.inc (14 3.13)
constexpr u32 RS_BOOT_STATE = 0x00;
constexpr u32 BOOT_RUNNING = 1;

// tests/cartridge/boot/crash.s: the selector is the first .data word, fault n
// is at FAULT_BASE + n * FAULT_STEP + FAULT_AT, with ra and sp set before it
constexpr u32 SELECTOR_ADDR = 0x0140'0000;
constexpr u32 FAULT_BASE = 0x01A0'1000;
constexpr u32 FAULT_STEP = 0x100;
constexpr u32 FAULT_AT = 0x80;
constexpr u32 CRASH_RA = 0x1357'2468;
constexpr u32 CRASH_SP = 0x0201'0000;       // bottom of the stack of thread 0

// read a whole file (empty when missing)
std::vector<u8> readFile(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return {};
    }
    return std::vector<u8>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// "NAME   0000ABCD": a crash screen line with a hex value
std::string hexLine(const char* name, u32 value)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%-7s%08X", name, value);
    return text;
}

struct Fault
{
    u32 selector;
    u32 cause;
    const char* name;
    u32 pc;
    u32 addr;
};

u32 faultPc(u32 selector)
{
    return FAULT_BASE + selector * FAULT_STEP + FAULT_AT;
}

// boots `cart`, writes the selector (first .data word) while the splash is
// still up, then skips the rest of the splash: the game is entered
void enterGame(Console& c, const std::vector<u8>& rom, const std::vector<u8>& cart, u32 selector)
{
    REQUIRE(c.loadCartridge(cart.data(), cart.size()));
    REQUIRE(c.loadROM(rom.data(), rom.size()));
    c.reset();
    c.resume();
    REQUIRE(c.getCartridgeStatus() == 3);

    // the small game is loaded in the first splash frames
    for (int frame = 0; frame < 10; ++frame) {
        c.runFrame();
    }
    auto& mem = c.getMemory();
    REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) != BOOT_RUNNING);
    REQUIRE(mem.read32(SELECTOR_ADDR) == 0xFFFF'FFFF);
    mem.write32(SELECTOR_ADDR, selector);

    // Start skips the rest of the splash
    c.getInput().setPadConnected(0, true, false);
    c.getInput().setPadState(0, PAD_START, 0, 0, 0);
    for (int frame = 0; frame < 5; ++frame) {
        c.runFrame();
    }
    REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_RUNNING);
}

// the crash screen of thread 0, with the game's ra and sp (CRASH_RA, CRASH_SP)
void checkCrashScreen(Console& c, u32 causeNumber, const char* name, u32 pc, u32 addr)
{
    auto& cpu = c.getCPU();
    REQUIRE(cpu.getState() != CPUState::Halted);
    REQUIRE(cpu.peekCSR(CSR_MTVEC, 0) == 0);           // a second fault halts (14 3.8)

    const u16* fb = c.getFramebuffer();
    REQUIRE(fb[0] == COLOR_ERROR);
    REQUIRE(fb[VIDEO_WIDTH * VIDEO_HEIGHT - 1] == COLOR_ERROR);

    char cause[64];
    std::snprintf(cause, sizeof(cause), "CAUSE  %02u  %s", causeNumber, name);
    const auto& mem = c.getMemory();
    REQUIRE(readScreenText(fb, 0, mem) == "SYSTEM ERROR");
    REQUIRE(readScreenText(fb, 1, mem) == cause);
    REQUIRE(readScreenText(fb, 2, mem) == "THREAD 0");
    REQUIRE(readScreenText(fb, 3, mem) == hexLine("PC", pc));
    REQUIRE(readScreenText(fb, 4, mem) == hexLine("ADDR", addr));
    REQUIRE(readScreenText(fb, 5, mem) == hexLine("RA", CRASH_RA));
    REQUIRE(readScreenText(fb, 6, mem) == hexLine("SP", CRASH_SP));
    REQUIRE(readScreenText(fb, 7, mem).empty());
}

} // namespace


TEST_CASE("Boot ROM crash screen from U", "[rom][syscalls]") {
#if defined(VC_ROMBIOS_PATH) && defined(VC_BOOT_GAMES_DIR)
    auto rom = readFile(VC_ROMBIOS_PATH);
    auto cart = readFile(std::string(VC_BOOT_GAMES_DIR) + "/crash.n32");
#else
    std::vector<u8> rom;
    std::vector<u8> cart;
#endif
    if (rom.empty() || cart.empty()) {
        SKIP("boot ROM or boot test games not built");
    }

    Console c;
    REQUIRE(c.initialize());

    auto crashWith = [&](u32 selector) {
        enterGame(c, rom, cart, selector);
    };
    auto checkCrash = [&](const Fault& f) {
        checkCrashScreen(c, f.cause, f.name, f.pc, f.addr);
    };

    SECTION("cause 0: misaligned jump") {
        crashWith(0);
        checkCrash({ 0, 0, "MISALIGNED JUMP", faultPc(0), faultPc(0) + 6 });
    }

    SECTION("cause 1: fetch fault") {
        // the jump to the heap succeeds, the fetch there faults
        crashWith(1);
        checkCrash({ 1, 1, "FETCH FAULT", MMAP_HEAP, MMAP_HEAP });
    }

    SECTION("cause 2: illegal instruction") {
        crashWith(2);
        checkCrash({ 2, 2, "ILLEGAL INSTRUCTION", faultPc(2), 0 });
    }

    SECTION("cause 3: breakpoint") {
        crashWith(3);
        checkCrash({ 3, 3, "BREAKPOINT", faultPc(3), faultPc(3) });
    }

    SECTION("cause 4: misaligned load") {
        crashWith(4);
        checkCrash({ 4, 4, "MISALIGNED LOAD", faultPc(4), 0x0140'0006 });     // data_word + 2
    }

    SECTION("cause 5: load fault") {
        crashWith(5);
        checkCrash({ 5, 5, "LOAD FAULT", faultPc(5), MMAP_ROM_RAM });
    }

    SECTION("cause 6: misaligned store") {
        crashWith(6);
        checkCrash({ 6, 6, "MISALIGNED STORE", faultPc(6), 0x0100'0002 });    // bss_word + 2
    }

    SECTION("cause 7: store fault") {
        crashWith(7);
        checkCrash({ 7, 7, "STORE FAULT", faultPc(7), 0x01A0'0000 });          // main, in .text
    }

    SECTION("a store below the game stack hits its guard: store fault") {
        crashWith(8);
        checkCrash({ 8, 7, "STORE FAULT", faultPc(8), CRASH_SP - 4 });
    }
}


namespace
{

// tests/cartridge/boot/sys.s: selector (first .data word), then result, go
// and result3; info and info3 are the two .bss structs. The ecall of slot n
// is at ECALL_BASE + n * ECALL_STEP + ECALL_AT
constexpr u32 SYS_RESULT_ADDR = 0x0140'0004;
constexpr u32 SYS_GO_ADDR = 0x0140'0008;
constexpr u32 SYS_RESULT3_ADDR = 0x0140'000C;
constexpr u32 SYS_INFO_ADDR = 0x0100'0000;
constexpr u32 SYS_INFO3_ADDR = 0x0100'0040;
constexpr u32 ECALL_BASE = 0x01A0'1000;
constexpr u32 ECALL_STEP = 0x100;
constexpr u32 ECALL_AT = 0x80;
constexpr u32 BAD_A0 = 0x2468'ACE0;
constexpr u32 REGS_SP = 0x0201'FF00;       // sp of the register test (selector 1)

constexpr u32 SEL_INFO = 0;
constexpr u32 SEL_REGS = 1;
constexpr u32 SEL_ECALL = 2;                // + the slot
constexpr u32 SEL_THREADS = 10;
constexpr u32 SEL_WAIT_GO = 11;

// ROM state of thread n: ROMRAM_STATE + RS_THREADS + n * RS_THREAD_SIZE (rom/rom.inc)
constexpr u32 RS_THREADS = 0x100;
constexpr u32 RS_THREAD_SIZE = 32;
constexpr u32 RT_IN_SYSCALL = 0;

u32 ecallPc(u32 slot)
{
    return ECALL_BASE + slot * ECALL_STEP + ECALL_AT;
}

// the 64 bytes of sys_info in this ROM build (14 3.12)
std::vector<u8> expectedInfo()
{
    std::vector<u8> info(64, 0);
    info[0x00] = 1;                         // version 1.0
    info[0x04] = 0x2;                       // SYS_FEAT_MPUC only
    const char name[] = "NATOGA32";
    for (u32 i = 0; i < sizeof(name) - 1; ++i) {
        info[0x08 + i] = static_cast<u8>(name[i]);
    }
    info[0x28] = 0x11;                      // highest system call: load_mpuc
    return info;                            // no memory card call, reserved 0
}

std::vector<u8> readBytes(const Memory& mem, u32 addr, u32 size)
{
    std::vector<u8> bytes(size);
    for (u32 i = 0; i < size; ++i) {
        bytes[i] = mem.read8(addr + i);
    }
    return bytes;
}

void runFrames(Console& c, int count)
{
    for (int frame = 0; frame < count; ++frame) {
        c.runFrame();
    }
}

} // namespace


TEST_CASE("Boot ROM syscalls", "[rom][syscalls]") {
#if defined(VC_ROMBIOS_PATH) && defined(VC_BOOT_GAMES_DIR)
    auto rom = readFile(VC_ROMBIOS_PATH);
    auto cart = readFile(std::string(VC_BOOT_GAMES_DIR) + "/sys.n32");
#else
    std::vector<u8> rom;
    std::vector<u8> cart;
#endif
    if (rom.empty() || cart.empty()) {
        SKIP("boot ROM or boot test games not built");
    }

    Console c;
    REQUIRE(c.initialize());
    auto& mem = c.getMemory();
    auto& cpu = c.getCPU();

    SECTION("sys_info writes the 64-byte struct and returns 0") {
        enterGame(c, rom, cart, SEL_INFO);
        runFrames(c, 2);
        REQUIRE(mem.read32(SYS_RESULT_ADDR) == 0);
        REQUIRE(readBytes(mem, SYS_INFO_ADDR, 64) == expectedInfo());
        REQUIRE(mem.read32(ROMRAM_STATE + RS_THREADS + RT_IN_SYSCALL) == 0);
        REQUIRE(cpu.peekCSR(CSR_MSCRATCH, 0) == KSTACK_TOP(0));
    }

    SECTION("a syscall keeps every register but a0") {
        // the game stored x1-x31 at REGS_SP - 128 + 4 * n after the ecall
        enterGame(c, rom, cart, SEL_REGS);
        runFrames(c, 2);
        REQUIRE(readBytes(mem, SYS_INFO_ADDR, 64) == expectedInfo());
        const u32 base = REGS_SP - 128;
        for (u32 n = 1; n < 32; ++n) {
            u32 expected = 0x1111'1100 + (n / 10) * 0x10 + n % 10;
            if (n == 2) {
                expected = REGS_SP;
            } else if (n == 10) {
                expected = 0;                           // a0 = the result
            } else if (n == 17) {
                expected = 0;                           // a7 = SYS_NR_INFO
            }
            INFO("x" << n);
            REQUIRE(mem.read32(base + 4 * n) == expected);
        }
    }

    // a bad number: crash screen BAD SYSCALL, cause = a7, ADDR = a0 of the call
    struct BadCall
    {
        u32 slot;
        u32 number;
    };
    auto checkBadCall = [&](const BadCall& b) {
        enterGame(c, rom, cart, SEL_ECALL + b.slot);
        checkCrashScreen(c, b.number, "BAD SYSCALL", ecallPc(b.slot), BAD_A0);
    };

    SECTION("BAD SYSCALL: 0x012, past the count of group 0") {
        checkBadCall({ 0, 0x012 });
    }

    SECTION("BAD SYSCALL: 0x010, an empty slot") {
        checkBadCall({ 1, 0x010 });
    }

    SECTION("BAD SYSCALL: 0x011, empty in this ROM build") {
        checkBadCall({ 2, 0x011 });
    }

    SECTION("BAD SYSCALL: 0x100, group 1 has no call") {
        checkBadCall({ 3, 0x100 });
    }

    SECTION("BAD SYSCALL: 0x1000, bits 12-31 not 0") {
        checkBadCall({ 4, 0x1000 });
    }

    // a pointer U cannot write: the MPRV store faults in M, the screen shows the game's call
    SECTION("sys_info on the ROM RAM: store fault") {
        enterGame(c, rom, cart, SEL_ECALL + 5);
        checkCrashScreen(c, 7, "STORE FAULT", ecallPc(5), ROMRAM_STATE);
    }

    SECTION("sys_info on .text: store fault") {
        enterGame(c, rom, cart, SEL_ECALL + 6);
        checkCrashScreen(c, 7, "STORE FAULT", ecallPc(6), 0x01A0'0000);         // main
    }

    SECTION("sys_info on the stack guard: store fault") {
        enterGame(c, rom, cart, SEL_ECALL + 7);
        checkCrashScreen(c, 7, "STORE FAULT", ecallPc(7), CRASH_SP - 4);
    }

    SECTION("sys_info from thread 3") {
        enterGame(c, rom, cart, SEL_THREADS);
        runFrames(c, 2);
        REQUIRE(cpu.getThread(3).getState() != ThreadState::Free);
        REQUIRE(mem.read32(SYS_RESULT3_ADDR) == 0);
        REQUIRE(readBytes(mem, SYS_INFO3_ADDR, 64) == expectedInfo());
        REQUIRE(mem.read32(ROMRAM_STATE + RS_THREADS + 3 * RS_THREAD_SIZE + RT_IN_SYSCALL) == 0);
        REQUIRE(cpu.peekCSR(CSR_MSCRATCH, 3) == KSTACK_TOP(3));
        REQUIRE(KSTACK_TOP(3) == 0x0020'4000);
    }

    SECTION("a syscall uses less than the 4 KiB kernel stack") {
        // Thread 0's kernel stack is [KSTACK_TOP(0) - 4 KiB, KSTACK_TOP(0)), and
        // thread 1's slot sits just above it. Both are filled with a pattern
        // while the game waits; then the game calls sys_info. The words written
        // by the call are all in the top part of thread 0's slot: its bottom
        // 1 KiB and the whole slot of thread 1 still hold the pattern.
        constexpr u32 PATTERN = 0xA5A5'5A5A;
        enterGame(c, rom, cart, SEL_WAIT_GO);
        runFrames(c, 1);
        const u32 bottom = KSTACK_TOP(0) - KSTACK_SIZE;
        for (u32 a = bottom; a < KSTACK_TOP(1); a += 4) {
            mem.write32(a, PATTERN);
        }
        mem.write32(SYS_GO_ADDR, 1);
        runFrames(c, 2);
        REQUIRE(mem.read32(SYS_RESULT_ADDR) == 0);

        u32 lowest = KSTACK_TOP(0);
        for (u32 a = bottom; a < KSTACK_TOP(0); a += 4) {
            if (mem.read32(a) != PATTERN) {
                lowest = a;
                break;
            }
        }
        INFO("kernel stack depth " << (KSTACK_TOP(0) - lowest) << " bytes");
        REQUIRE(lowest < KSTACK_TOP(0));                // the frame is there
        REQUIRE(lowest >= bottom + 0x400);
        for (u32 a = KSTACK_TOP(0); a < KSTACK_TOP(1); a += 4) {
            REQUIRE(mem.read32(a) == PATTERN);
        }
    }
}
