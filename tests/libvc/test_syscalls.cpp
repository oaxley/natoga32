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

    // boots crash.n32, sets the fault before the entry, then skips the splash
    auto crashWith = [&](u32 selector) {
        REQUIRE(c.loadCartridge(cart.data(), cart.size()));
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        REQUIRE(c.getCartridgeStatus() == 3);

        // the small game is loaded in the first splash frames; the selector is
        // written over its .data word while the splash is still up
        for (int frame = 0; frame < 10; ++frame) {
            c.runFrame();
        }
        auto& mem = c.getMemory();
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) != BOOT_RUNNING);
        REQUIRE(mem.read32(SELECTOR_ADDR) == 0xFFFF'FFFF);
        mem.write32(SELECTOR_ADDR, selector);

        // Start skips the rest of the splash: the game is entered and faults at once
        c.getInput().setPadConnected(0, true, false);
        c.getInput().setPadState(0, PAD_START, 0, 0, 0);
        for (int frame = 0; frame < 5; ++frame) {
            c.runFrame();
        }
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_RUNNING);
    };

    // the crash screen of a fault in thread 0, with the game's ra and sp
    auto checkCrash = [&](const Fault& f) {
        auto& cpu = c.getCPU();
        REQUIRE(cpu.getState() != CPUState::Halted);
        REQUIRE(cpu.peekCSR(CSR_MTVEC, 0) == 0);           // a second fault halts (14 3.8)

        const u16* fb = c.getFramebuffer();
        REQUIRE(fb[0] == COLOR_ERROR);
        REQUIRE(fb[VIDEO_WIDTH * VIDEO_HEIGHT - 1] == COLOR_ERROR);

        char cause[64];
        std::snprintf(cause, sizeof(cause), "CAUSE  %02u  %s", f.cause, f.name);
        const auto& mem = c.getMemory();
        REQUIRE(readScreenText(fb, 0, mem) == "SYSTEM ERROR");
        REQUIRE(readScreenText(fb, 1, mem) == cause);
        REQUIRE(readScreenText(fb, 2, mem) == "THREAD 0");
        REQUIRE(readScreenText(fb, 3, mem) == hexLine("PC", f.pc));
        REQUIRE(readScreenText(fb, 4, mem) == hexLine("ADDR", f.addr));
        REQUIRE(readScreenText(fb, 5, mem) == hexLine("RA", CRASH_RA));
        REQUIRE(readScreenText(fb, 6, mem) == hexLine("SP", CRASH_SP));
        REQUIRE(readScreenText(fb, 7, mem).empty());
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
