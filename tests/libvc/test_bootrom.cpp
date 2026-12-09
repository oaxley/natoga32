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
 * @brief	Tests - Boot ROM (logo fade-in, cartridge message, trap handler)
 */

#include <catch2/catch_all.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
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

constexpr u32 LOGO_X = 40;
constexpr u32 LOGO_Y = 60;
constexpr u32 LOGO_W = 560;
constexpr u32 LOGO_H = 205;

constexpr u16 COLOR_BACKGROUND = 0x0843;
constexpr u16 COLOR_MESSAGE = 0xCE5A;
constexpr u16 COLOR_ERROR = 0xF800;

// ROM state block at ROMRAM_STATE: RS_* and BOOT_* in rom/rom.inc (14 3.13)
constexpr u32 RS_BOOT_STATE = 0x00;
constexpr u32 RS_SKIP = 0x04;
constexpr u32 RS_FRAMES = 0x08;
constexpr u32 BOOT_BOOTING = 0;
constexpr u32 BOOT_STOPPED = 2;

// pixel-pair table of the logo fade: PAIR_TABLE in rom/rom.inc
constexpr u32 PAIR_TABLE_OFFSET = 0x040;

// version line "ROM 1.0 NATOGA32": 16 glyphs of 8x8 at (8, 368) (14 3.14)
constexpr u32 VERSION_X = 8;
constexpr u32 VERSION_Y = 368;
constexpr u32 VERSION_W = 16 * 8;

// font8x8 glyphs (public domain, https://github.com/dhepper/font8x8)
constexpr u8 GLYPH_A[8] = {0x0C, 0x1E, 0x33, 0x33, 0x3F, 0x33, 0x33, 0x00};        // font8x8_basic['A']
constexpr u8 GLYPH_E_ACUTE[8] = {0x38, 0x00, 0x1E, 0x33, 0x3F, 0x03, 0x1E, 0x00};  // font8x8_ext_latin[233 - 160]

// read the boot ROM image built by the rombios target (empty when unavailable)
std::vector<u8> readBootRom()
{
#ifdef VC_ROMBIOS_PATH
    std::ifstream f(VC_ROMBIOS_PATH, std::ios::binary);
    if (f) {
        return std::vector<u8>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }
#endif
    return {};
}

// true when the message area holds at least one message-coloured pixel
bool messageVisible(const u16* fb)
{
    for (u32 y = 310; y <= 325; ++y) {
        for (u32 x = 48; x <= 591; ++x) {
            if (fb[y * VIDEO_WIDTH + x] == COLOR_MESSAGE) {
                return true;
            }
        }
    }
    return false;
}

void runFrames(Console& c, int count)
{
    for (int i = 0; i < count; ++i) {
        c.runFrame();
    }
}

// number of logo pixels that are not the background
u32 logoInk(const Console& c)
{
    const u16* fb = c.getFramebuffer();
    u32 ink = 0;
    for (u32 y = LOGO_Y; y < LOGO_Y + LOGO_H; ++y) {
        for (u32 x = LOGO_X; x < LOGO_X + LOGO_W; ++x) {
            ink += fb[y * VIDEO_WIDTH + x] != COLOR_BACKGROUND;
        }
    }
    return ink;
}

} // namespace


TEST_CASE("Boot ROM", "[rom]") {
    auto rom = readBootRom();
    if (rom.empty()) {
        SKIP("boot ROM image not built (rombios target unavailable)");
    }

    Console c;
    REQUIRE(c.initialize());

    SECTION("boots, fades the logo in, then blinks the insert message") {
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();

        // header
        REQUIRE(c.getMemory().read32(0x00) == 0x5232334E);      // "N32R"
        REQUIRE(c.getMemory().read32(0x08) == 0x100);

        // the fade ends at splash frame 45; the logo is held up to frame 180.
        // Each splash step fits its frame (a longer one would miss a vblank and the
        // count would fall behind): step n - 1 is done in runFrame n
        for (u32 frame = 1; frame <= 150; ++frame) {
            c.runFrame();
            REQUIRE(c.getMemory().read32(ROMRAM_STATE + RS_FRAMES) == frame - 1);
        }
        REQUIRE(c.getCPU().getState() != CPUState::Halted);
        REQUIRE(c.getState() == ConsoleState::Running);

        const u16* fb = c.getFramebuffer();
        REQUIRE(fb[0] == COLOR_BACKGROUND);
        REQUIRE(!messageVisible(fb));

        // the first solid-ink logo pixel must be fully white after the fade
        u32 logo_addr = c.getMemory().read32(0x14);
        bool found = false;
        for (u32 y = 0; y < LOGO_H && !found; ++y) {
            for (u32 x = 0; x < LOGO_W && !found; ++x) {
                u8 b = c.getMemory().read8(logo_addr + y * (LOGO_W / 2) + x / 2);
                u8 nibble = (x & 1) ? (b & 0x0F) : (b >> 4);
                if (nibble == 15) {
                    found = true;
                    REQUIRE(fb[(LOGO_Y + y) * VIDEO_WIDTH + LOGO_X + x] == 0xFFFF);
                }
            }
        }
        REQUIRE(found);

        // no cartridge: the insert screen after the splash, its message blinks
        bool seen_on = false;
        bool seen_off = false;
        for (int frame = 151; frame <= 330; ++frame) {
            c.runFrame();
            if (frame >= 181) {
                if (messageVisible(c.getFramebuffer())) {
                    seen_on = true;
                } else {
                    seen_off = true;
                }
            }
        }
        REQUIRE(c.getCPU().getState() != CPUState::Halted);

        REQUIRE(seen_on);
        REQUIRE(seen_off);
    }

    SECTION("keeps its tables in the ROM RAM scratch, not in the game heap") {
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();

        for (int frame = 1; frame <= 60; ++frame) {
            c.runFrame();
        }

        REQUIRE(c.getMemory().read32(MMAP_HEAP) == 0);                  // old heap untouched
        REQUIRE(c.getMemory().read32(ROMRAM_SCRATCH + PAIR_TABLE_OFFSET) != 0);     // pair table written
    }

    SECTION("has a 1.0 header with its name, font and tables") {
        REQUIRE(rom.size() > 0x100);
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        auto& mem = c.getMemory();

        REQUIRE(mem.read32(0x00) == 0x5232334E);        // "N32R"
        REQUIRE(mem.read16(0x04) == 1);                 // version major
        REQUIRE(mem.read16(0x06) == 0);                 // version minor
        REQUIRE(mem.read32(0x08) == 0x100);             // entry point
        const u32 trap = mem.read32(0x0C);
        const u32 syscalls = mem.read32(0x10);
        const u32 logo = mem.read32(0x14);
        const u32 font = mem.read32(0x18);
        for (u32 addr : {trap, syscalls, logo, font}) {
            REQUIRE(addr >= 0x100);
            REQUIRE(addr < rom.size());
            REQUIRE(addr % 4 == 0);
        }
        REQUIRE(font + 256 * 8 <= rom.size());
        REQUIRE(mem.read32(0x1C) == 0);                 // jingle: none yet

        // casual name, zero-padded to 32 bytes
        const char name[] = "NATOGA32";
        for (u32 i = 0; i < 32; ++i) {
            const u8 expected = i < sizeof(name) - 1 ? static_cast<u8>(name[i]) : 0;
            REQUIRE(mem.read8(0x20 + i) == expected);
        }
        for (u32 i = 0x40; i < 0x100; ++i) {
            REQUIRE(mem.read8(i) == 0);                 // reserved
        }

        // 256 glyphs indexed by Latin-1 code
        for (u32 i = 0; i < 8; ++i) {
            REQUIRE(mem.read8(font + 'A' * 8 + i) == GLYPH_A[i]);
            REQUIRE(mem.read8(font + 233 * 8 + i) == GLYPH_E_ACUTE[i]);
            REQUIRE(mem.read8(font + i) == 0);          // code 0 is blank
        }
    }

    SECTION("shows the version line at the bottom left") {
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();

        for (int frame = 1; frame <= 60; ++frame) {
            c.runFrame();
        }

        const u16* fb = c.getFramebuffer();
        u32 inside = 0;
        u32 outside = 0;
        for (u32 y = VERSION_Y - 8; y < VIDEO_HEIGHT; ++y) {
            for (u32 x = 0; x < VIDEO_WIDTH; ++x) {
                if (fb[y * VIDEO_WIDTH + x] != COLOR_MESSAGE) {
                    continue;
                }
                const bool in_box = x >= VERSION_X && x < VERSION_X + VERSION_W && y >= VERSION_Y && y < VERSION_Y + 8;
                ++(in_box ? inside : outside);
            }
        }
        REQUIRE(inside > 0);
        REQUIRE(outside == 0);

        // first glyph is 'R' at its own size: row 0 of font8x8_basic['R'] = 0x3F
        for (u32 x = 0; x < 8; ++x) {
            const bool set = (0x3F >> x) & 1;
            REQUIRE((fb[VERSION_Y * VIDEO_WIDTH + VERSION_X + x] == COLOR_MESSAGE) == set);
        }
    }

    SECTION("an illegal instruction in M shows the crash screen") {
        // the instruction after "csrw mscratch, zero": the trap comes from M (14 3.7)
        REQUIRE(rom.size() > 0x114);
        rom[0x110] = rom[0x111] = rom[0x112] = rom[0x113] = 0x00;

        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();

        c.runFrame();
        c.runFrame();

        auto& cpu = c.getCPU();
        REQUIRE(cpu.getState() != CPUState::Halted);
        REQUIRE(cpu.peekCSR(CSR_MTVEC, 0) == 0);           // a second fault halts (14 3.8)
        REQUIRE(cpu.peekCSR(CSR_MSCRATCH, 0) == 0);        // still in M

        const u16* fb = c.getFramebuffer();
        REQUIRE(fb[0] == COLOR_ERROR);
        REQUIRE(fb[VIDEO_WIDTH * VIDEO_HEIGHT - 1] == COLOR_ERROR);

        const auto& mem = c.getMemory();
        REQUIRE(readScreenText(fb, 0, mem) == "SYSTEM ERROR");
        REQUIRE(readScreenText(fb, 1, mem) == "CAUSE  02  ILLEGAL INSTRUCTION");
        REQUIRE(readScreenText(fb, 2, mem) == "THREAD 0");
        REQUIRE(readScreenText(fb, 3, mem) == "PC     00000110");
        REQUIRE(readScreenText(fb, 4, mem) == "ADDR   00000000");
        REQUIRE(readScreenText(fb, 5, mem) == "RA     00000000");
        REQUIRE(readScreenText(fb, 6, mem) == "SP     02020000");      // STACK_TOP(0): sp at reset
        REQUIRE(readScreenText(fb, 7, mem).empty());

        // audio silenced
        u32 master = 1;
        REQUIRE(c.getAudio().readRegister(AUDIO_MASTER, 4, master));
        REQUIRE(master == 0);

        // more frames: the crash screen stays, the CPU keeps running its busy loop
        c.runFrame();
        REQUIRE(cpu.getState() != CPUState::Halted);
        REQUIRE(readScreenText(c.getFramebuffer(), 1, mem) == "CAUSE  02  ILLEGAL INSTRUCTION");
    }

    SECTION("no cartridge: the insert screen comes at frame 181, not before") {
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        const auto& mem = c.getMemory();

        // the ROM step of splash frame n runs during runFrame n + 1
        runFrames(c, 180);
        REQUIRE(!messageVisible(c.getFramebuffer()));
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_BOOTING);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_FRAMES) == 179);

        c.runFrame();
        const u16* fb = c.getFramebuffer();
        REQUIRE(readStopText(fb, 1, mem) == "INSERT A CARTRIDGE AND PRESS RESET");
        REQUIRE(readStopText(fb, 2, mem).empty());
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_STOPPED);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_FRAMES) == 180);
        REQUIRE(fb[0] == COLOR_BACKGROUND);
        REQUIRE(logoInk(c) == 0);       // the splash is cleared
    }

    SECTION("a cartridge refused by the device shows its error code") {
        test::CartBuilder b;
        auto file = b.build();
        test::breakChunkCrc(file, 0);   // IHDR CRC: error 6
        REQUIRE(c.loadCartridge(file.data(), file.size()));
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        REQUIRE(c.getCartridgeStatus() == (1u | (6u << 8)));

        const auto& mem = c.getMemory();
        runFrames(c, 180);
        REQUIRE(readStopText(c.getFramebuffer(), 1, mem).empty());
        c.runFrame();
        REQUIRE(readStopText(c.getFramebuffer(), 1, mem) == "CARTRIDGE ERROR 06");
        REQUIRE(readStopText(c.getFramebuffer(), 2, mem) == "PRESS RESET");
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_STOPPED);

        // no blink: the text is still there 40 frames later
        runFrames(c, 40);
        REQUIRE(readStopText(c.getFramebuffer(), 1, mem) == "CARTRIDGE ERROR 06");
        REQUIRE(readStopText(c.getFramebuffer(), 2, mem) == "PRESS RESET");
        REQUIRE(c.getCPU().getState() != CPUState::Halted);
    }

    SECTION("a game for a newer boot ROM is refused") {
        test::CartBuilder b;
        b.setMinRom(1, 1);
        auto file = b.build();
        REQUIRE(c.loadCartridge(file.data(), file.size()));
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        REQUIRE(c.getCartridgeStatus() == 3);

        const auto& mem = c.getMemory();
        runFrames(c, 181);
        REQUIRE(readStopText(c.getFramebuffer(), 1, mem) == "THIS GAME NEEDS A NEWER BOOT ROM");
        REQUIRE(readStopText(c.getFramebuffer(), 2, mem) == "PRESS RESET");
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_STOPPED);
    }

    SECTION("a game for boot ROM 1.0 is accepted and stays on the splash") {
        test::CartBuilder b;
        b.setMinRom(1, 0);
        auto file = b.build();
        REQUIRE(c.loadCartridge(file.data(), file.size()));
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        REQUIRE(c.getCartridgeStatus() == 3);

        const auto& mem = c.getMemory();
        runFrames(c, 200);
        const u16* fb = c.getFramebuffer();
        REQUIRE(readStopText(fb, 1, mem).empty());
        REQUIRE(readStopText(fb, 2, mem).empty());
        REQUIRE(logoInk(c) > 0);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_BOOTING);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_FRAMES) == 199);
        REQUIRE(c.getCPU().getState() != CPUState::Halted);
    }

    SECTION("Start on pad 2 skips: not read before the first vblank, remembered after release") {
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        const auto& mem = c.getMemory();
        auto& input = c.getInput();

        // pressed and released before the first vblank: latched by it, read in splash frame 1
        input.setPadConnected(2, true, false);
        input.setPadState(2, PAD_START, 0, 0, 0);
        input.setPadState(2, 0, 0, 0, 0);
        c.runFrame();
        REQUIRE(mem.read32(ROMRAM_STATE + RS_SKIP) == 0);   // frame 0: inputs not read
        c.runFrame();
        REQUIRE(mem.read32(ROMRAM_STATE + RS_SKIP) == 1);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_FRAMES) == 1);

        // no load: the splash ends at once, here with the insert screen (drawn by the next frame)
        c.runFrame();
        REQUIRE(mem.read32(ROMRAM_STATE + RS_FRAMES) == 1);
        REQUIRE(readStopText(c.getFramebuffer(), 1, mem) == "INSERT A CARTRIDGE AND PRESS RESET");
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_STOPPED);
    }

    SECTION("Enter, Space and A each skip the splash") {
        for (int which = 0; which < 3; ++which) {
            REQUIRE(c.loadROM(rom.data(), rom.size()));
            c.reset();
            c.resume();
            const auto& mem = c.getMemory();
            auto& input = c.getInput();
            input.setKeyboardConnected(true);

            runFrames(c, 10);
            REQUIRE(mem.read32(ROMRAM_STATE + RS_SKIP) == 0);
            if (which == 0) {
                input.setKeyHeld(40, true);                 // Enter
                input.setKeyHeld(40, false);
            } else if (which == 1) {
                input.setKeyHeld(44, true);                 // Space
                input.setKeyHeld(44, false);
            } else {
                input.setPadConnected(0, true, false);
                input.setPadState(0, PAD_A, 0, 0, 0);
                input.setPadState(0, 0, 0, 0, 0);
            }
            runFrames(c, 3);           // latched, read, stop screen drawn
            CAPTURE(which);
            REQUIRE(mem.read32(ROMRAM_STATE + RS_SKIP) == 1);
            REQUIRE(mem.read32(ROMRAM_STATE + RS_FRAMES) == 11);
            REQUIRE(readStopText(c.getFramebuffer(), 1, mem) == "INSERT A CARTRIDGE AND PRESS RESET");
            input.setPadConnected(0, false, false);
        }
    }

    SECTION("other keys and buttons do not skip") {
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        auto& input = c.getInput();
        input.setKeyboardConnected(true);
        input.setKeyHeld(41, true);                         // Escape
        input.setPadConnected(1, true, false);
        input.setPadState(1, PAD_BUTTONS_MASK & ~(PAD_A | PAD_START), 0, 0, 0);
        runFrames(c, 20);
        REQUIRE(c.getMemory().read32(ROMRAM_STATE + RS_SKIP) == 0);
        REQUIRE(c.getMemory().read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_BOOTING);
    }

    SECTION("a skipped game stays on the splash until the loader exists") {
        test::CartBuilder b;
        auto file = b.build();
        REQUIRE(c.loadCartridge(file.data(), file.size()));
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        auto& input = c.getInput();
        input.setPadConnected(3, true, false);
        input.setPadState(3, PAD_START, 0, 0, 0);
        runFrames(c, 200);
        const auto& mem = c.getMemory();
        REQUIRE(mem.read32(ROMRAM_STATE + RS_SKIP) == 1);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_BOOTING);
        REQUIRE(readStopText(c.getFramebuffer(), 1, mem).empty());
    }

    SECTION("a second fault after the crash screen halts the CPU") {
        REQUIRE(rom.size() > 0x114);
        rom[0x110] = rom[0x111] = rom[0x112] = rom[0x113] = 0x00;

        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();

        c.runFrame();
        auto& cpu = c.getCPU();
        REQUIRE(cpu.peekCSR(CSR_MTVEC, 0) == 0);
        REQUIRE(cpu.getState() != CPUState::Halted);

        // the crashed thread meets the illegal instruction again: mtvec = 0 halts the CPU
        cpu.getThread(0).setPC(0x110);
        c.runFrame();
        REQUIRE(cpu.getState() == CPUState::Halted);
    }
}
