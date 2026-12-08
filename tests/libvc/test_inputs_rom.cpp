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
 * @brief	Tests - input test ROM (rom/tests/inputs.s) driven headless (12)
 */

#include <catch2/catch_all.hpp>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "console.h"
#include "core/memory/memory.h"
#include "core/constants.h"

using namespace vc;

namespace
{

constexpr u16 COLOR_CURSOR = 0xFFE0;
constexpr u32 TEXT_BUFFER = MMAP_HEAP + 16;

std::vector<u8> readInputsRom()
{
#ifdef VC_INPUTS_ROM_PATH
    std::ifstream f(VC_INPUTS_ROM_PATH, std::ios::binary);
    if (f) {
        return std::vector<u8>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }
#endif
    return {};
}

std::string typedText(const Console& c)
{
    std::string s;
    for (u32 a = TEXT_BUFFER; c.getMemory().read8(a) != 0 && s.size() < 64; ++a) {
        s.push_back(static_cast<char>(c.getMemory().read8(a)));
    }
    return s;
}

} // namespace


TEST_CASE("Input test ROM", "[rom][input]") {
    auto rom = readInputsRom();
    if (rom.empty()) {
        SKIP("input test ROM not built (inputs_rom target unavailable)");
    }

    Console c;
    REQUIRE(c.initialize());
    REQUIRE(c.loadROM(rom.data(), rom.size()));
    c.reset();
    c.resume();
    Input& in = c.getInput();
    in.setPadConnected(0, true, true);
    in.setKeyboardConnected(true);
    in.setMouseConnected(true);

    for (int i = 0; i < 3; ++i) {
        c.runFrame();
    }
    REQUIRE(c.getState() == ConsoleState::Running);

    SECTION("typed text: capitals, '?' for no glyph, Backspace, Enter") {
        for (u32 ch : { u32('h'), u32('I'), u32('!'), 0xE9u, u32('x'), 8u }) {
            in.queueKeyChar(ch);
        }
        c.runFrame();
        c.runFrame();
        REQUIRE(typedText(c) == "HI!?");
        in.queueKeyChar(13);
        c.runFrame();
        c.runFrame();
        REQUIRE(typedText(c).empty());
    }

    // the program reads the inputs latched at the end of a frame during the next one: 2 frames per check
    SECTION("A and B drive the rumble of controller 0") {
        in.setPadState(0, PAD_A, 0, 0, 0);
        c.runFrame();
        c.runFrame();
        REQUIRE(in.padRumble(0) == 0x00FF);
        in.setPadState(0, PAD_A | PAD_B, 0, 0, 0);
        c.runFrame();
        c.runFrame();
        REQUIRE(in.padRumble(0) == 0xFFFF);
        in.setPadState(0, 0, 0, 0, 0);
        c.runFrame();
        c.runFrame();
        REQUIRE(in.padRumble(0) == 0);
    }

    SECTION("the cursor follows the mouse; the middle button toggles the capture request") {
        in.setMouse(100, 200, true, false, 0);
        c.runFrame();
        c.runFrame();
        const u16* fb = c.getFramebuffer();
        REQUIRE(fb[200 * 640 + 100] == COLOR_CURSOR);
        REQUIRE(fb[207 * 640 + 107] == COLOR_CURSOR);

        in.setMouse(300, 50, true, false, 0);
        c.runFrame();
        c.runFrame();
        fb = c.getFramebuffer();
        REQUIRE(fb[200 * 640 + 100] != COLOR_CURSOR);           // the old one is erased
        REQUIRE(fb[50 * 640 + 300] == COLOR_CURSOR);

        REQUIRE_FALSE(in.mouseCaptureRequested());
        in.setMouse(300, 50, true, false, MOUSE_BTN_MIDDLE);
        c.runFrame();
        c.runFrame();
        REQUIRE(in.mouseCaptureRequested());
        c.runFrame();                                           // still held: no new toggle
        REQUIRE(in.mouseCaptureRequested());
        in.setMouse(300, 50, true, false, 0);
        c.runFrame();
        in.setMouse(300, 50, true, false, MOUSE_BTN_MIDDLE);
        c.runFrame();
        c.runFrame();
        REQUIRE_FALSE(in.mouseCaptureRequested());
    }

    REQUIRE(c.getState() == ConsoleState::Running);
}
