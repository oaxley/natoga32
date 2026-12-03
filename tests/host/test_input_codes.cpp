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
 * @brief	Tests - host input rules: text codes, AltGr, picture coordinates, pad packing (12)
 */

#include <catch2/catch_all.hpp>

#include "input_codes.h"

using namespace hostinput;
using vc::u32;


TEST_CASE("Host text: UTF-8 to codes (12 3.4.1)", "[host][input]") {
    REQUIRE(textCodes("Hi!") == std::vector<uint8_t>{ 'H', 'i', '!' });
    REQUIRE(textCodes("\xC3\xA9\xC3\xA7") == std::vector<uint8_t>{ 0xE9, 0xE7 });     // é ç
    REQUIRE(textCodes("\xE2\x82\xAC") == std::vector<uint8_t>{ CODE_EURO });          // €
    REQUIRE(textCodes("\xC2\xA4").empty());                                           // ¤: its code is the euro
    REQUIRE(textCodes("\xE4\xB8\xAD" "a" "\xF0\x9F\x98\x80").size() == 1);            // CJK and emoji dropped
    REQUIRE(textCodes("\x80" "b" "\xC3").size() == 1);                                // malformed bytes dropped
    REQUIRE(charCode(0x7F) == 0);
    REQUIRE(charCode(0x9F) == 0);
    REQUIRE(charCode(0xFF) == 0xFF);
}

TEST_CASE("Host text: editing keys and Ctrl + letter (12 3.4.1)", "[host][input]") {
    REQUIRE(editingKeyCode(0x28) == CODE_ENTER);
    REQUIRE(editingKeyCode(0x58) == CODE_ENTER);
    REQUIRE(editingKeyCode(0x2A) == CODE_BACKSPACE);
    REQUIRE(editingKeyCode(0x52) == CODE_UP);
    REQUIRE(editingKeyCode(0x4F) == CODE_RIGHT);
    REQUIRE(editingKeyCode(0x3A) == CODE_F1);
    REQUIRE(editingKeyCode(0x45) == 144);           // F12
    REQUIRE(editingKeyCode(0x04) == 0);             // A: a character, not an editing key
    REQUIRE(ctrlLetterCode('a') == 1);
    REQUIRE(ctrlLetterCode('z') == 26);
    REQUIRE(ctrlLetterCode('[') == 0);
}

TEST_CASE("Host text: entries and AltGr (12 decision 18)", "[host][input]") {
    Mods m;
    m.shift = true;
    REQUIRE(textEntry('A', m, false, 4) == ('A' | vc::KEY_ENTRY_SHIFT | 4u << vc::KEY_ENTRY_POS_SHIFT));
    REQUIRE(textEntry('a', {}, true, 200) == ('a' | vc::KEY_ENTRY_REPEAT));          // no position past 127

    Mods altgr;
    altgr.ctrl = true;
    altgr.alt = true;
    altgr.altgr = true;
    altgr.shift = true;
    REQUIRE(textEntry(CODE_EURO, altgr, false, 8) == (CODE_EURO | vc::KEY_ENTRY_SHIFT | 8u << vc::KEY_ENTRY_POS_SHIFT));
    REQUIRE(keyModsBits(altgr) == vc::KEY_MOD_SHIFT);

    Mods ctrl;
    ctrl.ctrl = true;
    ctrl.caps = true;
    REQUIRE(keyModsBits(ctrl) == (vc::KEY_MOD_CTRL | vc::KEY_MOD_CAPS));
}

TEST_CASE("Host mouse: window to picture pixels (12 3.5)", "[host][input]") {
    // a 640x384 picture in a 1280x768 window (x2)
    auto p = windowToPicture(0.0f, 0.0f, 1280, 768, 640, 384);
    REQUIRE((p.x == 0 && p.y == 0 && p.inside));
    p = windowToPicture(1279.5f, 767.9f, 1280, 768, 640, 384);
    REQUIRE((p.x == 639 && p.y == 383 && p.inside));
    p = windowToPicture(641.0f, 3.0f, 1280, 768, 320, 192);    // another display mode
    REQUIRE((p.x == 160 && p.y == 0));
    p = windowToPicture(-1.0f, 10.0f, 1280, 768, 640, 384);
    REQUIRE_FALSE(p.inside);
    p = windowToPicture(10.0f, 10.0f, 0, 0, 640, 384);
    REQUIRE_FALSE(p.inside);
}

TEST_CASE("Host controllers: sticks and triggers (12 3.3)", "[host][input]") {
    REQUIRE(packStick(-1, 1) == 0x0001'FFFFu);
    REQUIRE(packStick(-32768, 32767) == 0x7FFF'8000u);
    REQUIRE(triggerByte(0) == 0);
    REQUIRE(triggerByte(-5) == 0);
    REQUIRE(triggerByte(32767) == 255);
    REQUIRE(packTriggers(32767, 16384) == (255u | 127u << 8));
}
