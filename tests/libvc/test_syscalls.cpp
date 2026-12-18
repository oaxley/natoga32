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
#include "cartridge_builder.h"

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
// `words`: more (address, value) pairs written with the selector
void enterGame(Console& c, const std::vector<u8>& rom, const std::vector<u8>& cart, u32 selector,
               std::initializer_list<std::pair<u32, u32>> words = {})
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
    for (const auto& [addr, value] : words) {
        mem.write32(addr, value);
    }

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

    // audio silenced: master volume 0, every voice off (14 3.8 step 5)
    u32 value = 1;
    REQUIRE(c.getAudio().readRegister(AUDIO_MASTER, 4, value));
    REQUIRE(value == 0);
    REQUIRE(c.getAudio().readRegister(AUDIO_FREE, 4, value));
    REQUIRE(value == AUDIO_VOICE_MASK);
    REQUIRE(c.getAudio().readRegister(AUDIO_PLAYER_BASE + PLAY_STATUS, 4, value));
    REQUIRE((value & 3) == 0);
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

    SECTION("a copy of the game into framebuffer A ends before the crash screen") {
        // fault 9: a 4 MiB channel 3 copy (about 3.5 frames) runs at the breakpoint
        crashWith(9);
        auto& mem = c.getMemory();
        REQUIRE((mem.read32(SELECTOR_ADDR + 4) & 0xFF01) == DMA_STATUS_BUSY);    // started, no error
        for (int frame = 0; frame < 5; ++frame) {
            c.runFrame();
        }
        for (u32 ch = 0; ch < DMA_CHANNELS; ++ch) {
            REQUIRE_FALSE(c.getDma().isBusy(ch));
        }
        checkCrash({ 9, 3, "BREAKPOINT", faultPc(9), faultPc(9) });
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
    info[0x04] = 0x7;                       // SYS_FEAT_MODULES | SYS_FEAT_MPUC | SYS_FEAT_MC
    const char name[] = "NATOGA32";
    for (u32 i = 0; i < sizeof(name) - 1; ++i) {
        info[0x08 + i] = static_cast<u8>(name[i]);
    }
    info[0x28] = 0x11;                      // highest system call: load_mpuc
    info[0x2C] = 0x09;                      // highest memory card call: mc_close (0x109)
    info[0x2D] = 0x01;
    return info;                            // reserved 0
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

    SECTION("BAD SYSCALL: 0x00F, the last free slot") {
        checkBadCall({ 1, 0x00F });
    }

    SECTION("BAD SYSCALL: 0x001, a free slot") {
        checkBadCall({ 2, 0x001 });
    }

    SECTION("BAD SYSCALL: 0x10A, past the count of group 1") {
        checkBadCall({ 3, 0x10A });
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


namespace
{

// tests/cartridge/boot/mpuc.s: .data words, then the ecall of selector 0 at MPUC_CALL_PC
constexpr u32 MPUC_ID_ADDR = 0x0140'0004;
constexpr u32 MPUC_ID2_ADDR = 0x0140'0008;
constexpr u32 MPUC_RESULT_ADDR = 0x0140'000C;
constexpr u32 MPUC_RESULT2_ADDR = 0x0140'0010;
constexpr u32 MPUC_ASSET_AFTER = 0x0140'0014;
constexpr u32 MPUC_WINDOW_AFTER = 0x0140'0018;
constexpr u32 MPUC_GO_ADDR = 0x0140'001C;
constexpr u32 MPUC_CALL_PC = 0x01A0'1000;

// tests/cartridge/boot/module.s: .data words
constexpr u32 MODULE_ID_ADDR   = 0x0140'0004;
constexpr u32 MODULE_ID2_ADDR  = 0x0140'0008;
constexpr u32 MODULE_RESULT    = 0x0140'000C;
constexpr u32 MODULE_ASSET_AFT = 0x0140'0010;
constexpr u32 MODULE_WINDOW_AFT= 0x0140'0014;
constexpr u32 MODULE_GO        = 0x0140'0018;
constexpr u32 MODULE_MARKER    = 0x0140'001C;
constexpr u32 MODULE_BUSY_DATA = 0x0100'0010;   // .bss: the 4 KiB destination of selector 2
constexpr u32 MODULE_BUSY_OK   = 0x0100'1010;   // .bss: DMA status right after its start

constexpr u32 SEL_MODULE_CALL   = 0;   // basic load, window kept
constexpr u32 SEL_MODULE_REGS   = 1;   // every register preserved
constexpr u32 SEL_MODULE_BUSY   = 2;   // channel 0 busy: ROM waits then loads
constexpr u32 SEL_MODULE_JUMP   = 3;   // call through the jump table
constexpr u32 SEL_MODULE_REPLACE= 4;   // module B replaces module A
constexpr u32 SEL_MODULE_WAIT_GO = 5;  // as 0, once MODULE_GO is set
constexpr u32 SEL_MODULE_REPLACE_GO = 6; // load id2, wait for MODULE_GO, load id

constexpr u32 SEL_MPUC_CALL = 0;
constexpr u32 SEL_MPUC_REGS = 1;
constexpr u32 SEL_MPUC_RUNNING = 2;
constexpr u32 SEL_MPUC_THREADS = 3;
constexpr u32 SEL_MPUC_WAIT_GO = 4;

// loader lock word, also its sleep.t key: ROMRAM_STATE + RS_LOADER_LOCK (rom/rom.inc)
constexpr u32 LOADER_LOCK_KEY = ROMRAM_STATE + 0x0C;

using test::MPU_P;
using test::MPU_X;
using test::MPU_Y;
using test::MPU_X_END;
using test::fill;
using test::mpuLoop;

// the assets of the load_mpuc cartridge, by INDX id
enum : u32 {
    ID_RSCV,            // the game program
    ID_BOOT_LOOP,       // boot MPUC: a loop at P 0
    ID_GOOD,            // P, X and Y
    ID_BAD_KIND,        // a good Y section, then kind 4
    ID_BAD_RANGE,       // a good Y section, then X one byte past its end
    ID_BIG,             // 40 KiB of X: 3 staging blocks
    ID_Y_A,             // Y data
    ID_Y_B,             // other Y data
    ID_COUNT
};

std::vector<u8> pattern(u32 n, u32 mul, u32 add)
{
    std::vector<u8> v(n);
    for (u32 i = 0; i < n; ++i) {
        v[i] = static_cast<u8>(i * mul + add);
    }
    return v;
}

// the mpuc.n32 game program and entry, with the MPUC assets of the enum
std::vector<u8> mpucCart(const std::vector<u8>& packed)
{
    const u32 ihdr = test::chunkOffset(packed, 0);
    const u32 rscv = test::chunkOffset(packed, 2);
    const u32 length = test::get32(packed, rscv);
    test::CartBuilder b;
    b.setRscv(std::vector<u8>(packed.begin() + rscv + 8, packed.begin() + rscv + 8 + length));
    b.setEntry(test::get32(packed, ihdr + 8 + 0x0C));
    b.chunks.push_back({ "MPUC", test::mpucAsset({ test::rscvSection(1, MPU_P, mpuLoop()) }), 1 });
    b.chunks.push_back({ "MPUC", test::mpucAsset({ test::rscvSection(1, MPU_P + 0x100, fill(24, 0x10)),
                                                   test::rscvSection(2, MPU_X + 0x40, fill(20, 0x20)),
                                                   test::rscvSection(3, MPU_Y + 0x80, fill(12, 0x30)) }), 0 });
    b.chunks.push_back({ "MPUC", test::mpucAsset({ test::rscvSection(3, MPU_Y + 0x200, fill(16, 0x40)),
                                                   test::rscvSection(4, MPU_X, fill(4, 0x41)) }), 0 });
    b.chunks.push_back({ "MPUC", test::mpucAsset({ test::rscvSection(3, MPU_Y + 0x200, fill(16, 0x50)),
                                                   test::rscvSection(2, MPU_X_END - 4, fill(5, 0x51)) }), 0 });
    b.chunks.push_back({ "MPUC", test::mpucAsset({ test::rscvSection(2, MPU_X + 0x2000, pattern(40 * 1024, 7, 3)) }), 0 });
    b.chunks.push_back({ "MPUC", test::mpucAsset({ test::rscvSection(3, MPU_Y + 0x1000, pattern(4096, 3, 1)) }), 0 });
    b.chunks.push_back({ "MPUC", test::mpucAsset({ test::rscvSection(3, MPU_Y + 0x4000, pattern(8192, 5, 2)) }), 0 });
    return b.build();
}


// the module.n32 game program and entry, with the given CODE assets (ids 1, 2, ...)
std::vector<u8> moduleCart(const std::vector<u8>& packed, std::initializer_list<std::vector<u8>> modules)
{
    const u32 ihdr = test::chunkOffset(packed, 0);
    const u32 rscv = test::chunkOffset(packed, 2);
    const u32 length = test::get32(packed, rscv);
    test::CartBuilder b;
    b.setRscv(std::vector<u8>(packed.begin() + rscv + 8, packed.begin() + rscv + 8 + length));
    b.setEntry(test::get32(packed, ihdr + 8 + 0x0C));
    for (const auto& m : modules) {
        b.chunks.push_back({ "CODE", m, 0 });
    }
    return b.build();
}

} // namespace

// the module.n32 game program, for load_module tests
constexpr u32 MODULE_OVERLAY_TEXT = 0x01B0'0000;   // MMAP_CODE + 0x10'0000
constexpr u32 MODULE_OVERLAY_DATA = 0x0150'0000;   // MMAP_DATA + 0x10'0000
constexpr u32 MODULE_OVERLAY_RODATA = 0x0130'0000; // MMAP_RODATA + 0x10'0000
constexpr u32 MODULE_OVERLAY_BSS  = 0x0110'0000;   // MMAP_BSS + 0x10'0000

TEST_CASE("Boot ROM load_module", "[rom][syscalls]") {
#if defined(VC_ROMBIOS_PATH) && defined(VC_BOOT_GAMES_DIR)
    auto rom = readFile(VC_ROMBIOS_PATH);
    auto packed = readFile(std::string(VC_BOOT_GAMES_DIR) + "/module.n32");
#else
    std::vector<u8> rom;
    std::vector<u8> packed;
#endif
    if (rom.empty() || packed.empty()) {
        SKIP("boot ROM or boot test games not built");
    }

    Console c;
    REQUIRE(c.initialize());
    auto& mem = c.getMemory();
    const u32 AA = 0xAAAA'AAAA;

    // enter the game with the selector and words, run it, check the ROM state after the call
    auto run = [&](const std::vector<u8>& cart, u32 selector, std::initializer_list<std::pair<u32, u32>> words,
                   int frames = 2) {
        enterGame(c, rom, cart, selector, words);
        runFrames(c, frames);
        REQUIRE(mem.read32(LOADER_LOCK_KEY) == 0);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_THREADS + RT_IN_SYSCALL) == 0);
        return static_cast<int32_t>(mem.read32(MODULE_RESULT));
    };
    // selector 0: the result, the window kept across the call; the overlay .data
    // and .bss starts filled with 0xAA first
    auto callWith = [&](const std::vector<u8>& cart, u32 id) {
        const int32_t result = run(cart, SEL_MODULE_CALL, { { MODULE_ID_ADDR, id },
            { MODULE_OVERLAY_DATA, AA }, { MODULE_OVERLAY_DATA + 4, AA }, { MODULE_OVERLAY_DATA + 8, AA },
            { MODULE_OVERLAY_BSS, AA }, { MODULE_OVERLAY_BSS + 4, AA }, { MODULE_OVERLAY_BSS + 8, AA },
            { MODULE_OVERLAY_BSS + 12, AA }, { MODULE_OVERLAY_BSS + 16, AA } });
        REQUIRE(mem.read32(MODULE_ASSET_AFT) == CART_ASSET_IN_USE);   // asset 0
        REQUIRE(mem.read32(MODULE_WINDOW_AFT) == 1);
        return result;
    };
    const auto code = [](std::initializer_list<std::vector<u8>> sections) { return test::codeAsset(sections); };

    SECTION("a module is copied, its .bss zeroed") {
        const auto cart = moduleCart(packed, { code({ test::rscvSection(2, MODULE_OVERLAY_DATA, fill(8, 0x11)),
                                                      test::rscvSection(3, MODULE_OVERLAY_RODATA, fill(4, 0x22)),
                                                      test::rscvBss(MODULE_OVERLAY_BSS, 14) }) });
        REQUIRE(callWith(cart, 1) == 0);
        REQUIRE(readBytes(mem, MODULE_OVERLAY_DATA, 8) == fill(8, 0x11));
        REQUIRE(mem.read32(MODULE_OVERLAY_DATA + 8) == AA);
        REQUIRE(readBytes(mem, MODULE_OVERLAY_RODATA, 4) == fill(4, 0x22));
        REQUIRE(readBytes(mem, MODULE_OVERLAY_BSS, 16) == fill(16, 0));   // 14 bytes, rounded up to words
        REQUIRE(mem.read32(MODULE_OVERLAY_BSS + 16) == AA);
    }

    SECTION("a module without .text is accepted") {
        const auto cart = moduleCart(packed, { code({ test::rscvSection(3, MODULE_OVERLAY_RODATA, fill(16, 0x33)) }) });
        REQUIRE(callWith(cart, 1) == 0);
        REQUIRE(readBytes(mem, MODULE_OVERLAY_RODATA, 16) == fill(16, 0x33));
    }

    SECTION("size-0 sections are skipped") {
        const auto cart = moduleCart(packed, { code({ test::rscvSection(2, MODULE_OVERLAY_DATA, std::vector<u8>{}),
                                                      test::rscvBss(MODULE_OVERLAY_BSS, 0),
                                                      test::rscvBss(MODULE_OVERLAY_BSS + 8, 4) }) });
        REQUIRE(callWith(cart, 1) == 0);
        REQUIRE(mem.read32(MODULE_OVERLAY_DATA) == AA);
        REQUIRE(mem.read32(MODULE_OVERLAY_BSS) == AA);
        REQUIRE(mem.read32(MODULE_OVERLAY_BSS + 8) == 0);
    }

    SECTION("a module replaces the previous one") {
        // module 1 (.data 8 bytes, .bss 16), then module 2 (.data 4, .bss 4): the ROM
        // does not clear the rest of the overlay (plan edge case 4)
        const auto cart = moduleCart(packed, { code({ test::rscvSection(2, MODULE_OVERLAY_DATA, fill(8, 0x11)),
                                                      test::rscvBss(MODULE_OVERLAY_BSS, 16) }),
                                               code({ test::rscvSection(2, MODULE_OVERLAY_DATA, fill(4, 0x22)),
                                                      test::rscvBss(MODULE_OVERLAY_BSS, 4) }) });
        REQUIRE(run(cart, SEL_MODULE_REPLACE_GO, { { MODULE_ID2_ADDR, 1 }, { MODULE_ID_ADDR, 2 } }) == 0);
        REQUIRE(readBytes(mem, MODULE_OVERLAY_DATA, 8) == fill(8, 0x11));
        REQUIRE(readBytes(mem, MODULE_OVERLAY_BSS, 16) == fill(16, 0));
        for (u32 off = 0; off < 16; off += 4) {
            mem.write32(MODULE_OVERLAY_BSS + off, AA);
        }
        mem.write32(MODULE_RESULT, AA);
        mem.write32(MODULE_GO, 1);
        runFrames(c, 2);
        REQUIRE(mem.read32(MODULE_RESULT) == 0);
        REQUIRE(readBytes(mem, MODULE_OVERLAY_DATA, 4) == fill(4, 0x22));
        REQUIRE(readBytes(mem, MODULE_OVERLAY_DATA + 4, 4) == fill(4, 0x11));   // past module 2: kept
        REQUIRE(mem.read32(MODULE_OVERLAY_BSS) == 0);
        for (u32 off = 4; off < 16; off += 4) {
            REQUIRE(mem.read32(MODULE_OVERLAY_BSS + off) == AA);              // past module 2's .bss: kept
        }
    }

    SECTION("two loads in a row: the second one wins") {
        const auto cart = moduleCart(packed, { code({ test::rscvSection(2, MODULE_OVERLAY_DATA, fill(8, 0x11)) }),
                                               code({ test::rscvSection(2, MODULE_OVERLAY_DATA, fill(4, 0x22)) }) });
        REQUIRE(run(cart, SEL_MODULE_REPLACE, { { MODULE_ID2_ADDR, 1 }, { MODULE_ID_ADDR, 2 } }) == 0);
        REQUIRE(readBytes(mem, MODULE_OVERLAY_DATA, 4) == fill(4, 0x22));
        REQUIRE(readBytes(mem, MODULE_OVERLAY_DATA + 4, 4) == fill(4, 0x11));
    }

    SECTION("jump table: entry 0 at the overlay .text start") {
        // entry 0: j +4; then lui t1, 0x01400; li t2, 0x5A; sw t2, 0x1C(t1) (MODULE_MARKER); ret
        std::vector<u8> text;
        for (u32 w : { 0x0040'006Fu, 0x0140'0337u, 0x05A0'0393u, 0x0073'2E23u, 0x0000'8067u }) {
            for (u32 i = 0; i < 4; ++i) {
                text.push_back(static_cast<u8>(w >> (8 * i)));
            }
        }
        const auto cart = moduleCart(packed, { code({ test::rscvSection(1, MODULE_OVERLAY_TEXT, text) }) });
        REQUIRE(run(cart, SEL_MODULE_JUMP, { { MODULE_ID_ADDR, 1 } }) == 0);
        REQUIRE(mem.read32(MODULE_MARKER) == 0x5A);
    }

    SECTION("keeps every register but a0") {
        const auto cart = moduleCart(packed, { code({ test::rscvSection(2, MODULE_OVERLAY_DATA, fill(4, 0x44)) }) });
        run(cart, SEL_MODULE_REGS, { { MODULE_ID_ADDR, 1 } });
        REQUIRE(readBytes(mem, MODULE_OVERLAY_DATA, 4) == fill(4, 0x44));
        const u32 base = REGS_SP - 128;
        for (u32 n = 1; n < 32; ++n) {
            u32 expected = 0x1111'1100 + (n / 10) * 0x10 + n % 10;
            if (n == 2) {
                expected = REGS_SP;
            } else if (n == 10) {
                expected = 0;                           // a0 = the result
            } else if (n == 17) {
                expected = 0x010;                       // a7 = SYS_NR_LOAD_MODULE
            }
            INFO("x" << n);
            REQUIRE(mem.read32(base + 4 * n) == expected);
        }
    }

    SECTION("channel 0 busy: the ROM waits, then loads") {
        // selector 2 starts a 4 KiB channel 0 copy of asset 2, then calls load_module(1)
        const auto cart = moduleCart(packed, { code({ test::rscvSection(2, MODULE_OVERLAY_DATA, fill(8, 0x11)) }),
                                               code({ test::rscvSection(2, MODULE_OVERLAY_DATA + 0x100,
                                                                        pattern(8192, 3, 1)) }) });
        REQUIRE(run(cart, SEL_MODULE_BUSY, { { MODULE_ID_ADDR, 1 }, { MODULE_ID2_ADDR, 2 } }, 4) == 0);
        REQUIRE((mem.read32(MODULE_BUSY_OK) & 0xFF01) == 0x0001);   // busy, no error, at the start
        REQUIRE(readBytes(mem, MODULE_OVERLAY_DATA, 8) == fill(8, 0x11));
        // the game's copy went on to the end: 4 KiB of asset 2 (its header, then the section)
        const auto asset2 = code({ test::rscvSection(2, MODULE_OVERLAY_DATA + 0x100, pattern(8192, 3, 1)) });
        REQUIRE(readBytes(mem, MODULE_BUSY_DATA, 4096) == std::vector<u8>(asset2.begin(), asset2.begin() + 4096));
    }

    SECTION("a load uses less than the 4 KiB kernel stack") {
        // as for sys_info: thread 0's kernel stack and thread 1's slot hold a
        // pattern; the call leaves the bottom 1 KiB and thread 1's slot alone
        constexpr u32 PATTERN = 0xA5A5'5A5A;
        const auto cart = moduleCart(packed, { code({ test::rscvSection(2, MODULE_OVERLAY_DATA, fill(8, 0x11)),
                                                      test::rscvBss(MODULE_OVERLAY_BSS, 16) }) });
        enterGame(c, rom, cart, SEL_MODULE_WAIT_GO, { { MODULE_ID_ADDR, 1 } });
        runFrames(c, 1);
        const u32 bottom = KSTACK_TOP(0) - KSTACK_SIZE;
        for (u32 a = bottom; a < KSTACK_TOP(1); a += 4) {
            mem.write32(a, PATTERN);
        }
        mem.write32(MODULE_GO, 1);
        runFrames(c, 2);
        REQUIRE(mem.read32(MODULE_RESULT) == 0);
        REQUIRE(readBytes(mem, MODULE_OVERLAY_DATA, 8) == fill(8, 0x11));

        u32 lowest = KSTACK_TOP(0);
        for (u32 a = bottom; a < KSTACK_TOP(0); a += 4) {
            if (mem.read32(a) != PATTERN) {
                lowest = a;
                break;
            }
        }
        INFO("kernel stack depth " << (KSTACK_TOP(0) - lowest) << " bytes");
        REQUIRE(lowest < KSTACK_TOP(0));
        REQUIRE(lowest >= bottom + 0x400);
        for (u32 a = KSTACK_TOP(0); a < KSTACK_TOP(1); a += 4) {
            REQUIRE(mem.read32(a) == PATTERN);
        }
    }

    SECTION("-2: an id past the INDX count") {
        const auto cart = moduleCart(packed, { code({ test::rscvSection(2, MODULE_OVERLAY_DATA, fill(8, 0x11)) }) });
        const u32 id = GENERATE(2u, 4095u);
        REQUIRE(callWith(cart, id) == -2);
    }

    SECTION("-3: not a CODE asset") {
        auto cart = moduleCart(packed, { code({ test::rscvSection(2, MODULE_OVERLAY_DATA, fill(8, 0x11)) }) });
        const u32 id = GENERATE(0u, 1u);                            // the game program, an MPUC
        if (id == 1) {
            // the same sections as an MPUC: chunk 3 (IHDR, INDX, RSCV, asset 1) and INDX entry 1
            test::patchChunkType(cart, 3, "MPUC");
            const u32 indx = test::chunkOffset(cart, 1);
            std::memcpy(&cart[indx + 8 + vc::CART_INDX_ENTRY_SIZE], "MPUC", 4);
            test::fixChunkCrc(cart, indx);
        }
        REQUIRE(callWith(cart, id) == -3);
        REQUIRE(mem.read32(MODULE_OVERLAY_DATA) == AA);
    }

    SECTION("-4: bad format, nothing copied") {
        // a good first section, then the bad part: nothing copied at all
        const auto good = test::rscvSection(2, MODULE_OVERLAY_DATA, fill(8, 0x11));
        std::vector<u8> asset;
        SECTION("unknown kind") {
            asset = code({ good, test::rscvSection(5, MODULE_OVERLAY_DATA, fill(4, 0x55)) });
        }
        SECTION("flags not 0") {
            auto bad = test::rscvSection(2, MODULE_OVERLAY_DATA + 8, fill(4, 0x55));
            bad[1] = 1;
            asset = code({ good, bad });
        }
        SECTION("asset header not 0") {
            asset = code({ good });
            asset[GENERATE(3, 5)] = 1;
        }
        SECTION(".bss load not 4-aligned") {
            asset = code({ good, test::rscvBss(MODULE_OVERLAY_BSS + 2, 4) });
        }
        SECTION("data short by 4 bytes") {
            asset = code({ good, test::rscvSection(2, MODULE_OVERLAY_DATA + 8, fill(8, 0x55)) });
            asset.resize(asset.size() - 4);
        }
        SECTION("a partial section header") {
            asset = code({ good });
            asset.resize(asset.size() + 8, 0);
        }
        const auto cart = moduleCart(packed, { asset });
        REQUIRE(callWith(cart, 1) == -4);
        REQUIRE(mem.read32(MODULE_OVERLAY_DATA) == AA);
        REQUIRE(mem.read32(MODULE_OVERLAY_DATA + 8) == AA);
    }

    SECTION("-5: a section out of its window, nothing copied") {
        const auto good = test::rscvSection(2, MODULE_OVERLAY_DATA, fill(8, 0x11));
        std::vector<u8> bad;
        SECTION(".data below MMAP_DATA") {
            bad = test::rscvSection(2, MMAP_DATA - 4, fill(4, 0x55));
        }
        SECTION(".text below MMAP_CODE") {
            bad = test::rscvSection(1, MMAP_CODE - 4, fill(4, 0x55));
        }
        SECTION(".text past the end of the code window") {
            bad = test::rscvSection(1, 0x0200'0000 - 4, fill(8, 0x55));
        }
        SECTION(".bss past SEC_BSS_END") {
            bad = test::rscvBss(MMAP_RODATA - 0x10, 0x20);
        }
        SECTION("load + size overflows") {
            bad = test::rscvBss(MODULE_OVERLAY_BSS, 0xFFFF'FFF0);
        }
        const auto cart = moduleCart(packed, { code({ good, bad }) });
        REQUIRE(callWith(cart, 1) == -5);
        REQUIRE(mem.read32(MODULE_OVERLAY_DATA) == AA);
    }
}

// tests/cartridge/boot/modgame.s: .data words of the main program
constexpr u32 MODGAME_COUNTER = 0x0140'0000;
constexpr u32 MODGAME_RESULT = 0x0140'0004;
constexpr u32 MODGAME_DONE = 0x0140'0008;

TEST_CASE("Boot ROM code modules end to end", "[rom][syscalls]") {
#if defined(VC_ROMBIOS_PATH) && defined(VC_BOOT_GAMES_DIR)
    auto rom = readFile(VC_ROMBIOS_PATH);
    auto cart = readFile(std::string(VC_BOOT_GAMES_DIR) + "/modgame.n32");
#else
    std::vector<u8> rom;
    std::vector<u8> cart;
#endif
    if (rom.empty() || cart.empty()) {
        SKIP("boot ROM or boot test games not built");
    }

    // n32asm --export, n32asm --sections, n32pack CODE + overlay, then the ROM:
    // module A, then module B over it, both call back the main program
    Console c;
    REQUIRE(c.initialize());
    REQUIRE(c.loadCartridge(cart.data(), cart.size()));
    REQUIRE(c.loadROM(rom.data(), rom.size()));
    c.reset();
    c.resume();
    REQUIRE(c.getCartridgeStatus() == 3);
    c.getInput().setPadConnected(0, true, false);
    c.getInput().setPadState(0, PAD_START, 0, 0, 0);          // Start skips the splash
    auto& mem = c.getMemory();
    for (int frame = 0; frame < 30 && mem.read32(MODGAME_DONE) == 0; ++frame) {
        c.runFrame();
    }
    REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_RUNNING);
    REQUIRE(c.getCPU().getState() != CPUState::Halted);
    REQUIRE(readScreenText(c.getFramebuffer(), 0, mem) != "SYSTEM ERROR");
    REQUIRE(mem.read32(MODGAME_DONE) == 1);
    REQUIRE(mem.read32(MODGAME_RESULT) == 11);
    REQUIRE(mem.read32(MODGAME_COUNTER) == 11);
}

TEST_CASE("Boot ROM load_mpuc", "[rom][syscalls]") {
#if defined(VC_ROMBIOS_PATH) && defined(VC_BOOT_GAMES_DIR)
    auto rom = readFile(VC_ROMBIOS_PATH);
    auto packed = readFile(std::string(VC_BOOT_GAMES_DIR) + "/mpuc.n32");
#else
    std::vector<u8> rom;
    std::vector<u8> packed;
#endif
    if (rom.empty() || packed.empty()) {
        SKIP("boot ROM or boot test games not built");
    }
    const auto cart = mpucCart(packed);

    Console c;
    REQUIRE(c.initialize());
    auto& mem = c.getMemory();
    auto& mpu = c.getMpu();

    // selector 0 with the asset id: the result, the window kept across the call
    auto callWith = [&](u32 id) {
        enterGame(c, rom, cart, SEL_MPUC_CALL, { { MPUC_ID_ADDR, id } });
        runFrames(c, 2);
        REQUIRE(mem.read32(MPUC_ASSET_AFTER) == 0x8000'0000);       // CART_ASSET_IN_USE + asset 0
        REQUIRE(mem.read32(MPUC_WINDOW_AFTER) == 1);
        REQUIRE(mem.read32(LOADER_LOCK_KEY) == 0);                  // the loader lock is free
        REQUIRE(mem.read32(ROMRAM_STATE + RS_THREADS + RT_IN_SYSCALL) == 0);
        return static_cast<int32_t>(mem.read32(MPUC_RESULT_ADDR));
    };

    SECTION("the boot MPUC of the game is loaded, the MPU stopped") {
        enterGame(c, rom, cart, 0xFFFF'FFFF);
        REQUIRE_FALSE(mpu.running());
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_P, 16) == mpuLoop());
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_P + 0x100, 8) == fill(8, 0));      // no boot flag
    }

    SECTION("an MPUC is copied to P, X and Y, returns 0") {
        REQUIRE(callWith(ID_GOOD) == 0);
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_P + 0x100, 24) == fill(24, 0x10));
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_X + 0x40, 20) == fill(20, 0x20));
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_X + 0x54, 4) == fill(4, 0));
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_Y + 0x80, 12) == fill(12, 0x30));
        REQUIRE_FALSE(mpu.running());                               // never started by the ROM
    }

    SECTION("40 KiB of X: three staging blocks") {
        REQUIRE(callWith(ID_BIG) == 0);
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_X + 0x2000, 40 * 1024) == pattern(40 * 1024, 7, 3));
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_X + 0x2000 + 40 * 1024, 4) == fill(4, 0));
    }

    // -1 LD_ERR_NO_CART cannot happen here: a game runs only from a valid
    // cartridge, and U cannot change CART_STATUS

    SECTION("-2: an id past the INDX count") {
        REQUIRE(callWith(ID_COUNT) == -2);
    }

    SECTION("-3: not an MPUC (the game program)") {
        REQUIRE(callWith(ID_RSCV) == -3);
    }

    SECTION("-4: a bad section kind, nothing copied") {
        REQUIRE(callWith(ID_BAD_KIND) == -4);
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_Y + 0x200, 16) == fill(16, 0));
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_X, 4) == fill(4, 0));
    }

    SECTION("-5: X one byte past its end, nothing copied") {
        REQUIRE(callWith(ID_BAD_RANGE) == -5);
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_Y + 0x200, 16) == fill(16, 0));
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_X_END - 4, 4) == fill(4, 0));
    }

    SECTION("the MPU keeps running during the load") {
        enterGame(c, rom, cart, SEL_MPUC_RUNNING, { { MPUC_ID_ADDR, ID_Y_A } });
        runFrames(c, 2);
        REQUIRE(mem.read32(MPUC_RESULT_ADDR) == 0);
        REQUIRE(mpu.running());
        REQUIRE(mpu.errorCode() == 0);
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_Y + 0x1000, 4096) == pattern(4096, 3, 1));
    }

    SECTION("two threads at once: the loader lock") {
        // thread 0 copies 40 KiB and sleeps on the DMA; thread 1 then finds the
        // lock taken and sleeps on its key until thread 0 releases it
        enterGame(c, rom, cart, SEL_MPUC_THREADS, { { MPUC_ID_ADDR, ID_BIG }, { MPUC_ID2_ADDR, ID_Y_B } });
        runFrames(c, 1);
        mem.write32(MPUC_GO_ADDR, 1);
        const auto& t1 = c.getCPU().getThread(1);
        // 1000-cycle slices, so the wait on the lock is seen; 900 slices = 3 frames.
        // Thread 0 takes the lock at once and holds it for its 3 blocks of 16 KiB
        // (2 DMA transfers each, about 4,100 cycles per transfer, plus the vblank
        // the game slept on first). Measured: thread 1 sleeps on the lock key
        // in slices 0-20 and its call ends in slice 25. The loop runs far longer
        // so that both calls are done
        bool waited = false;
        for (int slice = 0; slice < 900; ++slice) {
            c.run(1000);
            if (t1.getState() == ThreadState::Sleeping && t1.getWaitKey() == LOADER_LOCK_KEY) {
                waited = true;
                REQUIRE(mem.read32(LOADER_LOCK_KEY) == 1);
            }
        }
        REQUIRE(waited);
        REQUIRE(mem.read32(MPUC_RESULT_ADDR) == 0);
        REQUIRE(mem.read32(MPUC_RESULT2_ADDR) == 0);
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_X + 0x2000, 40 * 1024) == pattern(40 * 1024, 7, 3));
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_Y + 0x4000, 8192) == pattern(8192, 5, 2));
        REQUIRE(mem.read32(LOADER_LOCK_KEY) == 0);
        REQUIRE(c.getCPU().getThread(1).getCartState().asset == 0);  // thread 1's window back
    }

    SECTION("load_mpuc keeps every register but a0") {
        enterGame(c, rom, cart, SEL_MPUC_REGS, { { MPUC_ID_ADDR, ID_Y_A } });
        runFrames(c, 2);
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_Y + 0x1000, 4096) == pattern(4096, 3, 1));
        const u32 base = REGS_SP - 128;
        for (u32 n = 1; n < 32; ++n) {
            u32 expected = 0x1111'1100 + (n / 10) * 0x10 + n % 10;
            if (n == 2) {
                expected = REGS_SP;
            } else if (n == 10) {
                expected = 0;                           // a0 = the result
            } else if (n == 17) {
                expected = 0x011;                       // a7 = SYS_NR_LOAD_MPUC
            }
            INFO("x" << n);
            REQUIRE(mem.read32(base + 4 * n) == expected);
        }
    }

    SECTION("a DMA refused: crash screen DMA REFUSED") {
        // channel 2 without its device: the start is refused with code 8
        enterGame(c, rom, cart, SEL_MPUC_WAIT_GO, { { MPUC_ID_ADDR, ID_Y_A } });
        runFrames(c, 1);
        c.getDma().setMpu(nullptr);
        mem.write32(MPUC_GO_ADDR, 1);
        runFrames(c, 2);
        const u16* fb = c.getFramebuffer();
        REQUIRE(fb[0] == COLOR_ERROR);
        REQUIRE(readScreenText(fb, 0, mem) == "SYSTEM ERROR");
        REQUIRE(readScreenText(fb, 1, mem) == "CAUSE  08  DMA REFUSED");
        REQUIRE(readScreenText(fb, 2, mem) == "THREAD 0");
        REQUIRE(readScreenText(fb, 3, mem) == hexLine("PC", MPUC_CALL_PC));
        REQUIRE(readScreenText(fb, 4, mem) == hexLine("ADDR", ID_Y_A));
        REQUIRE(c.getCPU().getState() != CPUState::Halted);
        c.getDma().setMpu(&mpu);
    }
}
