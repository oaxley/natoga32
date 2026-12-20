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

#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstdlib>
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
constexpr u32 BOOT_RUNNING = 1;
constexpr u32 BOOT_STOPPED = 2;

// game program windows (14 3.4) and game entry (14 3.6)
constexpr u32 TEXT_START = 0x01A0'0000;
constexpr u32 DATA_START = 0x0140'0000;
constexpr u32 DATA_END = 0x01A0'0000;
constexpr u32 BSS_START = 0x0100'0000;
constexpr u32 GAME_SP = 0x0202'0000;
constexpr u32 ROM_STACK_TOP = 0x0020'1000;
constexpr u32 DATA_VALUE = 0xCAFE'F00D;

// a small game, at TEXT_START: stores sp, a marker and the .data word in .bss, then sleeps on vblanks
constexpr u32 GAME_CODE[] = {
    0x010002b7,     // lui t0, 0x01000          t0 = .bss
    0x0022a023,     // sw sp, 0(t0)
    0x05500313,     // addi t1, zero, 0x55
    0x0062a223,     // sw t1, 4(t0)
    0x014003b7,     // lui t2, 0x01400          t2 = .data
    0x0003ae03,     // lw t3, 0(t2)
    0x01c2a423,     // sw t3, 8(t0)
    0x80000537,     // lui a0, 0x80000
    0x00150513,     // addi a0, a0, 1           a0 = HW_VBLANK
    0x0005400b,     // loop: sleep.t a0, zero
    0xffdff06f,     // j loop
};
constexpr u32 GAME_CODE_SIZE = sizeof(GAME_CODE);

std::vector<u8> gameText()
{
    std::vector<u8> code(GAME_CODE_SIZE);
    for (u32 i = 0; i < GAME_CODE_SIZE / 4; ++i) {
        test::put32(code, 4 * i, GAME_CODE[i]);
    }
    return test::rscvSection(1, TEXT_START, code);
}

std::vector<u8> dataWord(u32 load, u32 value)
{
    std::vector<u8> word(4);
    test::put32(word, 0, value);
    return test::rscvSection(2, load, word);
}

void append(std::vector<u8>& to, const std::vector<u8>& more)
{
    to.insert(to.end(), more.begin(), more.end());
}

// the small game: .text, a .data word, a .bss area
std::vector<u8> smallGame()
{
    std::vector<u8> rscv = gameText();
    append(rscv, dataWord(DATA_START, DATA_VALUE));
    append(rscv, test::rscvBss(BSS_START, 64));
    return rscv;
}

using test::MPU_P;
using test::MPU_X;
using test::MPU_Y;
using test::MPU_X_END;
using test::fill;
using test::mpuLoop;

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

u32 audioReg(const Console& c, u32 offset)
{
    u32 value = 0;
    REQUIRE(c.getAudio().readRegister(offset, 4, value));
    return value;
}

// state of player 0: 0 stopped, 1 playing, 2 paused (10 3.5)
u32 player0State(const Console& c)
{
    return audioReg(c, AUDIO_PLAYER_BASE + PLAY_STATUS) & 3;
}

// every voice free and silent (10 3.4)
void checkVoicesOff(const Console& c)
{
    REQUIRE(audioReg(c, AUDIO_FREE) == AUDIO_VOICE_MASK);
    for (u32 v = 0; v < AUDIO_VOICES; ++v) {
        CAPTURE(v);
        REQUIRE(audioReg(c, AUDIO_VOICE_BASE + v * AUDIO_VOICE_SIZE + VOICE_STATUS) == 0);
    }
}

// largest absolute value of the samples waiting in the output buffer, which it empties
i32 takePeak(Console& c)
{
    std::vector<i16> buf(2 * 4096);
    i32 peak = 0;
    while (const size_t frames = c.getAudio().takeSamples(buf.data(), 4096)) {
        for (size_t i = 0; i < 2 * frames; ++i) {
            peak = std::max(peak, std::abs(static_cast<i32>(buf[i])));
        }
    }
    return peak;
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

        // the fade ends at splash frame 90; the logo is held up to frame 180.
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

        // jingle: an N32T FM track of its own length, word aligned (14 3.2)
        const u32 jingle = mem.read32(0x1C);
        REQUIRE(jingle >= 0x100);
        REQUIRE(jingle % 4 == 0);
        REQUIRE(mem.read32(jingle) == 0x5432334E);      // "N32T"
        REQUIRE(mem.read8(jingle + 6) >= 1);            // FM channels
        REQUIRE(jingle + mem.read32(jingle + 0x1C) <= rom.size());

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
        REQUIRE(audioReg(c, AUDIO_MASTER) == 0);
        checkVoicesOff(c);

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
        REQUIRE(player0State(c) == 0);  // the jingle is stopped (14 3.3)
        checkVoicesOff(c);
    }

    SECTION("the jingle plays on player 0 during the splash") {
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();

        c.runFrame();
        REQUIRE(player0State(c) == 1);
        REQUIRE((audioReg(c, AUDIO_PLAYER_BASE + PLAY_STATUS) >> 8 & 0xFF) == AUDIO_ERR_OK);
        REQUIRE(audioReg(c, AUDIO_PLAYER_BASE + PLAY_VOICES) != 0);
        takePeak(c);
        runFrames(c, 20);
        REQUIRE(takePeak(c) > 0);

        // the track is copied to Audio RAM offset 0
        const auto& mem = c.getMemory();
        const u32 jingle = mem.read32(0x1C);
        const u32 length = mem.read32(jingle + 0x1C);
        for (u32 i = 0; i < length; i += 4) {
            CAPTURE(i);
            REQUIRE(mem.read32(MMAP_AUDIO_RAM + i) == mem.read32(jingle + i));
        }
    }

    SECTION("a crash during the jingle silences every voice") {
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        runFrames(c, 10);
        REQUIRE(player0State(c) == 1);

        // thread 0 goes on at 0x40, the reserved header: 0 is an illegal instruction
        c.getCPU().getThread(0).setPC(0x40);
        runFrames(c, 2);
        REQUIRE(readScreenText(c.getFramebuffer(), 1, c.getMemory()) == "CAUSE  02  ILLEGAL INSTRUCTION");
        REQUIRE(audioReg(c, AUDIO_MASTER) == 0);
        REQUIRE(player0State(c) == 0);
        checkVoicesOff(c);
        takePeak(c);
        c.runFrame();
        REQUIRE(takePeak(c) == 0);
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

    SECTION("a game for boot ROM 1.0 is accepted and keeps the splash up to frame 180") {
        test::CartBuilder b;
        b.setMinRom(1, 0);
        b.setRscv(smallGame());
        b.setEntry(TEXT_START);
        auto file = b.build();
        REQUIRE(c.loadCartridge(file.data(), file.size()));
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        REQUIRE(c.getCartridgeStatus() == 3);

        const auto& mem = c.getMemory();
        runFrames(c, 180);
        const u16* fb = c.getFramebuffer();
        REQUIRE(readStopText(fb, 1, mem).empty());
        REQUIRE(readStopText(fb, 2, mem).empty());
        REQUIRE(logoInk(c) > 0);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_BOOTING);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_FRAMES) == 179);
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

        // the stop screen stops the jingle while it plays (14 3.3)
        REQUIRE(player0State(c) == 0);
        checkVoicesOff(c);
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

    // boots the cartridge, Start held from the first frame when `skip`
    auto boot = [&](const std::vector<u8>& rscv, bool skip) {
        test::CartBuilder b;
        b.setRscv(rscv);
        b.setEntry(TEXT_START);
        auto file = b.build();
        REQUIRE(c.loadCartridge(file.data(), file.size()));
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        REQUIRE(c.getCartridgeStatus() == 3);
        if (skip) {
            c.getInput().setPadConnected(3, true, false);
            c.getInput().setPadState(3, PAD_START, 0, 0, 0);
        }
    };

    // runs frames until the game is entered (at most `limit`): the number of frames run
    auto runUntilRunning = [&](int limit) {
        int frames = 0;
        while (frames < limit && c.getMemory().read32(ROMRAM_STATE + RS_BOOT_STATE) != BOOT_RUNNING) {
            c.runFrame();
            ++frames;
        }
        return frames;
    };

    SECTION("a cartridge without RSCV in INDX entry 0 shows NO GAME PROGRAM") {
        test::CartBuilder b;
        b.chunks[0].type = "TILS";
        auto file = b.build();
        REQUIRE(c.loadCartridge(file.data(), file.size()));
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        REQUIRE(c.getCartridgeStatus() == 3);

        const auto& mem = c.getMemory();
        runFrames(c, 181);
        REQUIRE(readStopText(c.getFramebuffer(), 1, mem) == "NO GAME PROGRAM");
        REQUIRE(readStopText(c.getFramebuffer(), 2, mem) == "PRESS RESET");
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_STOPPED);
    }

    SECTION("a bad game program is refused before any copy") {
        struct BadCase {
            const char* name;
            std::vector<u8> rscv;
        };
        std::vector<BadCase> cases;
        {
            auto r = smallGame();
            r[12 + GAME_CODE_SIZE + 16] = 5;            // .bss header (after .text and .data): kind 5
            cases.push_back({ "kind 5", r });
        }
        {
            auto r = smallGame();
            r[GAME_CODE_SIZE + 12 + 1] = 1;              // .data header: flags 1
            cases.push_back({ "flags", r });
        }
        {
            auto r = gameText();
            append(r, dataWord(DATA_END - 3, DATA_VALUE));  // last byte one past the window
            cases.push_back({ "data past its window", r });
        }
        {
            auto r = smallGame();
            r.resize(r.size() + 4, 0);                  // 4 bytes after the last section
            cases.push_back({ "not filling the chunk", r });
        }
        {
            auto r = dataWord(DATA_START, DATA_VALUE);
            append(r, test::rscvBss(BSS_START, 64));
            cases.push_back({ "no .text", r });
        }

        for (const auto& bad : cases) {
            CAPTURE(bad.name);
            boot(bad.rscv, true);
            runFrames(c, 5);
            const auto& mem = c.getMemory();
            REQUIRE(readStopText(c.getFramebuffer(), 1, mem) == "BAD GAME PROGRAM");
            REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_STOPPED);
            REQUIRE(mem.read32(TEXT_START) == 0);
            REQUIRE(mem.read32(DATA_START) == 0);
            REQUIRE(c.getCPU().getThread(0).getCartState().asset == 0);
        }
    }

    SECTION("a section ending at the last byte of its window is accepted") {
        auto r = gameText();
        append(r, dataWord(DATA_END - 4, DATA_VALUE));
        boot(r, true);
        REQUIRE(runUntilRunning(10) < 10);
        REQUIRE(c.getMemory().read32(DATA_END - 4) == DATA_VALUE);
    }

    SECTION("a valid game is loaded and entered in U") {
        boot(smallGame(), false);
        REQUIRE(runUntilRunning(200) < 200);
        c.runFrame();

        auto& cpu = c.getCPU();
        auto& t0 = cpu.getThread(0);
        const auto& mem = c.getMemory();
        REQUIRE(cpu.getState() != CPUState::Halted);
        REQUIRE(t0.getMode() == Mode::U);
        REQUIRE(t0.getPC() >= TEXT_START);
        REQUIRE(t0.getPC() < TEXT_START + GAME_CODE_SIZE);
        REQUIRE(mem.read32(BSS_START + 0) == GAME_SP);      // sp at the entry
        REQUIRE(mem.read32(BSS_START + 4) == 0x55);         // the game ran
        REQUIRE(mem.read32(BSS_START + 8) == DATA_VALUE);   // .data loaded
        REQUIRE(mem.read32(BSS_START + 12) == 0);           // untouched .bss
        REQUIRE(mem.read32(TEXT_START) == GAME_CODE[0]);
        REQUIRE(mem.read32(TEXT_START + GAME_CODE_SIZE - 4) == GAME_CODE[GAME_CODE_SIZE / 4 - 1]);

        const u16* fb = c.getFramebuffer();
        bool black = true;
        for (u32 i = 0; i < VIDEO_WIDTH * 384; ++i) {
            black = black && fb[i] == 0;
        }
        REQUIRE(black);
        REQUIRE_FALSE(c.getDma().isBusy(0));
        REQUIRE(t0.getCartState().asset == 0);
        for (int tid = 1; tid < 8; ++tid) {
            CAPTURE(tid);
            REQUIRE(cpu.getThread(tid).getState() == ThreadState::Free);
        }
        REQUIRE(cpu.peekCSR(CSR_MSCRATCH, 0) == ROM_STACK_TOP);

        // audio as at reset: the jingle stopped, its bytes in Audio RAM cleared (14 3.6)
        REQUIRE(player0State(c) == 0);
        checkVoicesOff(c);
        REQUIRE(audioReg(c, AUDIO_MASTER) == AUDIO_MASTER_MAX);
        const u32 jingle = mem.read32(0x1C);
        const u32 cleared = (mem.read32(jingle + 0x1C) + 0xFFF) & ~0xFFFu;
        for (u32 i = 0; i < cleared; i += 4) {
            CAPTURE(i);
            REQUIRE(mem.read32(MMAP_AUDIO_RAM + i) == 0);
        }
    }

    SECTION("the registers are cleared at the game entry, except sp") {
        boot(smallGame(), true);
        REQUIRE(player0State(c) == 0);
        c.runFrame();
        REQUIRE(player0State(c) == 1);      // the jingle plays
        REQUIRE(runUntilRunning(10) < 10);
        c.runFrame();

        // a skip: the jingle was still playing, it is stopped and cleared (14 3.1 step 10)
        REQUIRE(player0State(c) == 0);
        checkVoicesOff(c);
        const auto& mem = c.getMemory();
        for (u32 i = 0; i < 0x1000; i += 4) {
            CAPTURE(i);
            REQUIRE(mem.read32(MMAP_AUDIO_RAM + i) == 0);
        }

        // sp is checked through .bss; the game only writes t0-t3 and a0 (x5-x7, x28, x10)
        const auto& regs = c.getCPU().getThread(0).getRegisters();
        REQUIRE(regs[2] == GAME_SP);
        for (u32 r = 1; r < 32; ++r) {
            if (r == 2 || r == 5 || r == 6 || r == 7 || r == 10 || r == 28) {
                continue;
            }
            CAPTURE(r);
            REQUIRE(regs[r] == 0);
        }
    }

    SECTION("without a skip the game is entered at splash frame 180") {
        boot(smallGame(), false);
        runFrames(c, 180);
        const auto& mem = c.getMemory();
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_BOOTING);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_FRAMES) == 179);
        c.runFrame();
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_RUNNING);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_FRAMES) == 180);
    }

    SECTION("a skip enters the game once the load ends, one transfer per frame") {
        // .data of 1200 KiB first: 512 KiB in splash frames 1 and 2 (both draw half the
        // logo), the rest in 3; then .text in 4, the .data word in 5
        std::vector<u8> big(1200 * 1024);
        for (size_t i = 0; i < big.size(); ++i) {
            big[i] = static_cast<u8>(i * 7 + 1);
        }
        auto r = test::rscvSection(2, DATA_START + 4, big);
        append(r, gameText());
        append(r, dataWord(DATA_START, DATA_VALUE));
        append(r, test::rscvBss(BSS_START, 64));
        boot(r, true);

        // runFrame n runs splash step n - 1: no step misses its vblank, and the game
        // is entered in the frame of step 5, the first one after the load ends
        const auto& mem = c.getMemory();
        for (u32 frame = 1; frame <= 5; ++frame) {
            c.runFrame();
            CAPTURE(frame);
            REQUIRE(mem.read32(ROMRAM_STATE + RS_FRAMES) == frame - 1);
            REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_BOOTING);
        }
        c.runFrame();
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_RUNNING);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_SKIP) == 1);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_FRAMES) == 5);
        REQUIRE(mem.read8(DATA_START + 4) == big[0]);
        REQUIRE(mem.read8(DATA_START + 4 + 512 * 1024) == big[512 * 1024]);
        REQUIRE(mem.read8(DATA_START + 4 + 1024 * 1024) == big[1024 * 1024]);
        REQUIRE(mem.read8(DATA_START + 4 + static_cast<u32>(big.size()) - 1) == big.back());
        REQUIRE(mem.read32(DATA_START) == DATA_VALUE);
        REQUIRE(mem.read32(TEXT_START) == GAME_CODE[0]);
    }

    SECTION("a 6 MiB .text fills its window, one transfer per frame") {
        // the whole .text window: a sleep loop first, then a pattern
        std::vector<u8> text(DATA_END - DATA_START);
        for (u32 i = 0; i < text.size(); i += 4) {
            test::put32(text, i, i * 0x9E37'79B9u + 1);
        }
        test::put32(text, 0, GAME_CODE[7]);         // lui a0, 0x80000
        test::put32(text, 4, GAME_CODE[8]);         // addi a0, a0, 1    a0 = HW_VBLANK
        test::put32(text, 8, GAME_CODE[9]);         // loop: sleep.t a0, zero
        test::put32(text, 12, GAME_CODE[10]);       // j loop
        boot(test::rscvSection(1, TEXT_START, text), true);

        // 12 transfers of 512 KiB: the splash steps 1 to 12. No step misses its
        // vblank, and the game is entered in step 12, the one of the last transfer
        const auto& mem = c.getMemory();
        for (u32 frame = 1; frame <= 12; ++frame) {
            c.runFrame();
            CAPTURE(frame);
            REQUIRE(mem.read32(ROMRAM_STATE + RS_FRAMES) == frame - 1);
            REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_BOOTING);
        }
        c.runFrame();
        REQUIRE(mem.read32(ROMRAM_STATE + RS_FRAMES) == 12);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_RUNNING);

        const u32 middle = static_cast<u32>(text.size()) / 2;
        const u32 last = static_cast<u32>(text.size()) - 4;
        REQUIRE(mem.read32(TEXT_START) == GAME_CODE[7]);
        REQUIRE(mem.read32(TEXT_START + middle) == middle * 0x9E37'79B9u + 1);
        REQUIRE(mem.read32(TEXT_START + last) == last * 0x9E37'79B9u + 1);
        REQUIRE(TEXT_START + last == 0x01FF'FFFC);

        c.runFrame();
        REQUIRE(c.getCPU().getThread(0).getMode() == Mode::U);
        REQUIRE(c.getCPU().getThread(0).getPC() < TEXT_START + 16);
    }

    // boots a cartridge with the small game and these chunks after it
    auto bootChunks = [&](const std::vector<test::CartChunk>& chunks) {
        test::CartBuilder b;
        b.setRscv(smallGame());
        b.setEntry(TEXT_START);
        for (const auto& chunk : chunks) {
            b.chunks.push_back(chunk);
        }
        auto file = b.build();
        REQUIRE(c.loadCartridge(file.data(), file.size()));
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        REQUIRE(c.getCartridgeStatus() == 3);
        c.getInput().setPadConnected(3, true, false);
        c.getInput().setPadState(3, PAD_START, 0, 0, 0);
    };

    SECTION("boot MPUC: every boot MPUC in INDX order, the MPU left stopped") {
        // A: P, X and Y; B overlaps the end of A's X; C has no boot flag; a boot TILS
        auto a = test::mpucAsset({ test::rscvSection(1, MPU_P, mpuLoop()),
                                   test::rscvSection(2, MPU_X, fill(64, 0x11)),
                                   test::rscvSection(3, MPU_Y + 0x40, fill(16, 0x33)) });
        auto bx = test::mpucAsset({ test::rscvSection(2, MPU_X + 0x20, fill(64, 0x22)) });
        auto cy = test::mpucAsset({ test::rscvSection(3, MPU_Y + 0x100, fill(16, 0x44)) });
        bootChunks({ { "MPUC", a, 1 }, { "TILS", fill(32, 0xEE), 1 }, { "MPUC", bx, 1 }, { "MPUC", cy, 0 } });

        // the MPU runs a loop of the host during the splash: the ROM stops it
        auto& mpu = c.getMpu();
        mpu.writeDevice(MPU_P, mpuLoop());
        c.runFrame();
        bool event = false;
        mpu.writeRegister(MPU_PC, 4, 0, event);
        mpu.writeRegister(MPU_CTRL, 4, MPU_CTRL_START, event);
        c.runFrame();
        REQUIRE(mpu.running());

        REQUIRE(runUntilRunning(10) < 10);
        c.runFrame();
        REQUIRE_FALSE(mpu.running());
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_P, 16) == mpuLoop());
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_X, 32) == fill(32, 0x11));
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_X + 0x20, 64) == fill(64, 0x22));        // B wins in the overlap
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_X + 0x60, 4) == fill(4, 0));
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_Y + 0x40, 16) == fill(16, 0x33));
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_Y + 0x100, 16) == fill(16, 0));          // C: no boot flag
        REQUIRE(c.getCPU().getThread(0).getCartState().asset == 0);
        REQUIRE(c.getMemory().read32(BSS_START + 4) == 0x55);           // the game runs
    }

    SECTION("boot MPUC: a full MPU image within the splash") {
        std::vector<u8> p(0x8000), x(0x1'0000), y(0x1'0000);
        for (u32 i = 0; i < x.size(); ++i) {
            if (i < p.size()) {
                p[i] = static_cast<u8>(i * 3 + 1);
            }
            x[i] = static_cast<u8>(i * 5 + 2);
            y[i] = static_cast<u8>(i * 7 + 3);
        }
        auto image = test::mpucAsset({ test::rscvSection(1, MPU_P, p), test::rscvSection(2, MPU_X, x),
                                       test::rscvSection(3, MPU_Y, y) });
        bootChunks({ { "MPUC", image, 1 } });
        REQUIRE(runUntilRunning(10) < 10);
        c.runFrame();
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_P, 0x8000) == p);
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_X, 0x1'0000) == x);
        REQUIRE(test::mpuBytes(c.getMpu(), MPU_Y, 0x1'0000) == y);
        REQUIRE(c.getMemory().read32(BSS_START + 4) == 0x55);
    }

    SECTION("boot MPUC: a bad one shows BAD GAME PROGRAM, nothing copied") {
        struct BadCase {
            const char* name;
            std::vector<u8> asset;
        };
        std::vector<BadCase> cases;
        cases.push_back({ "kind 4", test::mpucAsset({ test::rscvSection(4, MPU_X, fill(4, 1)) }) });
        cases.push_back({ "X one byte past its end", test::mpucAsset({ test::rscvSection(2, MPU_X_END - 4, fill(5, 1)) }) });
        {
            auto bad = test::mpucAsset({ test::rscvSection(2, MPU_X, fill(4, 1)) });
            bad[0] = 1;
            cases.push_back({ "asset header not 0", bad });
        }
        {
            auto bad = test::mpucAsset({ test::rscvSection(2, MPU_X, fill(4, 1)) });
            bad[8 + 1] = 1;
            cases.push_back({ "flags not 0", bad });
        }
        {
            auto bad = test::mpucAsset({ test::rscvSection(2, MPU_X, fill(4, 1)) });
            bad.resize(bad.size() + 4, 0);
            cases.push_back({ "not filling the asset", bad });
        }

        auto good = test::mpucAsset({ test::rscvSection(3, MPU_Y, fill(16, 0x55)) });
        for (const auto& bad : cases) {
            CAPTURE(bad.name);
            bootChunks({ { "MPUC", good, 1 }, { "MPUC", bad.asset, 1 } });
            runFrames(c, 5);
            const auto& mem = c.getMemory();
            REQUIRE(readStopText(c.getFramebuffer(), 1, mem) == "BAD GAME PROGRAM");
            REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_STOPPED);
            REQUIRE(test::mpuBytes(c.getMpu(), MPU_Y, 16) == fill(16, 0));             // checked before any copy
            REQUIRE(test::mpuBytes(c.getMpu(), MPU_X, 4) == fill(4, 0));
            REQUIRE_FALSE(c.getMpu().running());
        }
    }

    SECTION("the assembled entry game sees a clean state at its entry") {
#ifdef VC_BOOT_GAMES_DIR
        std::ifstream f(std::string(VC_BOOT_GAMES_DIR) + "/entry.n32", std::ios::binary);
        std::vector<u8> file(std::istreambuf_iterator<char>(f), {});
#else
        std::vector<u8> file;
#endif
        if (file.empty()) {
            SKIP("boot test games not built");
        }
        REQUIRE(c.loadCartridge(file.data(), file.size()));
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        REQUIRE(c.getCartridgeStatus() == 3);
        REQUIRE(runUntilRunning(200) < 200);
        c.runFrame();

        // tests/cartridge/boot/entry.s: xN at BSS_START + 4 * N, then the values it read
        auto& cpu = c.getCPU();
        auto& t0 = cpu.getThread(0);
        const auto& mem = c.getMemory();
        for (u32 r = 1; r < 32; ++r) {
            CAPTURE(r);
            REQUIRE(mem.read32(BSS_START + 4 * r) == (r == 2 ? GAME_SP : 0));
        }
        REQUIRE(mem.read32(BSS_START + 0x80) == DATA_VALUE);    // .data word
        REQUIRE(mem.read32(BSS_START + 0x84) == 0);             // untouched .bss word
        REQUIRE(mem.read32(BSS_START + 0x88) == 0);             // CART_ASSET
        REQUIRE(mem.read32(BSS_START + 0x8C) == 0);             // DMA channel 0 status: idle

        REQUIRE(cpu.getState() != CPUState::Halted);
        REQUIRE(t0.getMode() == Mode::U);
        REQUIRE(t0.getPC() >= TEXT_START);
        REQUIRE(t0.getPC() < TEXT_START + 0x200);               // the game's .text is smaller
        REQUIRE(mem.read32(t0.getPC()) != 0);
        for (int tid = 1; tid < 8; ++tid) {
            CAPTURE(tid);
            REQUIRE(cpu.getThread(tid).getState() == ThreadState::Free);
        }
        const u16* fb = c.getFramebuffer();
        bool black = true;
        for (u32 i = 0; i < VIDEO_WIDTH * VIDEO_HEIGHT; ++i) {
            black = black && fb[i] == 0;
        }
        REQUIRE(black);
        REQUIRE(cpu.peekCSR(CSR_MSCRATCH, 0) == ROM_STACK_TOP);
    }

    SECTION("the text demo writes its screen through the SDK") {
#ifdef VC_DEMOS_DIR
        std::ifstream f(std::string(VC_DEMOS_DIR) + "/text.n32", std::ios::binary);
        std::vector<u8> file(std::istreambuf_iterator<char>(f), {});
#else
        std::vector<u8> file;
#endif
        if (file.empty()) {
            SKIP("demos not built");
        }
        REQUIRE(c.loadCartridge(file.data(), file.size()));
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        c.reset();
        c.resume();
        REQUIRE(runUntilRunning(200) < 200);
        runFrames(c, 60);

        // demos/text/main.s: mode 1, 8x8 glyphs, 40 x 24 cells, no scroll yet
        const auto& mem = c.getMemory();
        auto row = [&](u32 r, u32 n) {
            std::string s;
            for (u32 col = 0; col < n; ++col) {
                s += static_cast<char>(mem.read16(VRAM_TEXT + (r * 40 + col) * 2) & 0xFF);
            }
            return s;
        };
        REQUIRE(c.getCPU().getState() != CPUState::Halted);
        REQUIRE(c.getMemory().read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_RUNNING);
        REQUIRE(row(0, 24) == "NATOGA32 SDK - text demo");
        REQUIRE(mem.read16(VRAM_TEXT + (40 + 0) * 2) == 'n');                       // normal
        REQUIRE(mem.read16(VRAM_TEXT + (40 + 7) * 2) == ('i' | 0x2000));            // inverse
        REQUIRE(mem.read16(VRAM_TEXT + (40 + 15) * 2) == ('b' | 0x1000));           // blink
        REQUIRE(mem.read16(VRAM_TEXT + (40 + 21) * 2) == ('y' | 0x0100));           // palette 1
        REQUIRE(row(2, 6) == "frame ");
        REQUIRE(row(4, 22) == "log line 0 at frame 29");
        REQUIRE(mem.read32(VRAM_FONTS + 'A' * 32) != 0);                            // font copied
    }

    SECTION("the pad demo moves its sprite with the D-pad") {
#ifdef VC_DEMOS_DIR
        std::ifstream f(std::string(VC_DEMOS_DIR) + "/pad.n32", std::ios::binary);
        std::vector<u8> file(std::istreambuf_iterator<char>(f), {});
#else
        std::vector<u8> file;
#endif
        if (file.empty()) {
            SKIP("demos not built");
        }
        REQUIRE(c.loadCartridge(file.data(), file.size()));
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        auto& in = c.getInput();
        in.setPadConnected(0, true, false);
        c.reset();
        c.resume();
        REQUIRE(runUntilRunning(200) < 200);
        runFrames(c, 10);

        // demos/pad/main.s: mode 1, 40 x 24 cells; OAM entry 0 is the sprite
        const auto& mem = c.getMemory();
        auto row = [&](u32 r, u32 n) {
            std::string s;
            for (u32 col = 0; col < n; ++col) {
                s += static_cast<char>(mem.read16(VRAM_TEXT + (r * 40 + col) * 2) & 0xFF);
            }
            return s;
        };
        auto oamX = [&] { return mem.read32(VRAM_OAM) & 0x7FF; };
        REQUIRE(c.getCPU().getState() != CPUState::Halted);
        REQUIRE(mem.read32(ROMRAM_STATE + RS_BOOT_STATE) == BOOT_RUNNING);
        REQUIRE(row(0, 23) == "NATOGA32 SDK - pad demo");
        REQUIRE(mem.read32(VRAM_FONTS + 'A' * 32) != 0);                            // font loaded
        REQUIRE(mem.read8(VRAM_SPRITES) == 1);                                      // block 0
        const u32 lo = mem.read32(VRAM_OAM);
        REQUIRE((lo & 0x200000) != 0);                                              // enabled
        REQUIRE((lo & 0x3C000000) == 0);                                            // 8 x 8: size 0, shape 0
        REQUIRE((mem.read32(VRAM_OAM + 4) >> 15) == 0);                             // block 0
        const u32 x0 = oamX();
        REQUIRE(x0 == 156);                                                         // (320 - 8) / 2
        REQUIRE(mem.read16(VRAM_TEXT + 5 * 40 * 2) == 0);                           // no edge yet

        in.setPadState(0, PAD_RIGHT, 0, 0, 0);
        runFrames(c, 30);
        const u32 x1 = oamX();
        CAPTURE(x0, x1);
        REQUIRE(x1 > x0);
        REQUIRE(x1 <= 319 - 7);
        REQUIRE(row(2, 12) == "held 0x00008");
        REQUIRE(row(5, 13) == "pressed RIGHT");
        REQUIRE(mem.read16(VRAM_TEXT + 6 * 40 * 2) == 0);                           // one edge only

        in.setPadState(0, 0, 0, 0, 0);
        runFrames(c, 3);
        REQUIRE(row(6, 14) == "released RIGHT");
        REQUIRE(c.getCPU().getState() != CPUState::Halted);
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
