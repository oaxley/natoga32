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
 * @brief	Tests - input device: latch, controllers, keyboard, mouse, guns, registers (12)
 */

#include <catch2/catch_all.hpp>

#include "core/input/input.h"

using namespace vc;

namespace
{

constexpr u32 W = 640;
constexpr u32 H = 384;

u32 pad(u32 n, u32 r) { return INPUT_PAD_BASE + n * INPUT_PAD_SIZE + r; }
u32 gun(u32 g, u32 r) { return INPUT_GUN_BASE + g * INPUT_GUN_SIZE + r; }

u32 read(Input& in, u32 offset)
{
    u32 value = 0xDEAD'BEEF;
    REQUIRE(in.readRegister(offset, 4, value));
    return value;
}

u32 xy(i32 x, i32 y) { return static_cast<u16>(x) | static_cast<u32>(static_cast<u16>(y)) << 16; }

} // namespace


TEST_CASE("Input latch: the pending state shows only at the latch (12 3.1)", "[input]") {
    Input in;
    REQUIRE(read(in, INPUT_ID) == INPUT_ID_VALUE);
    REQUIRE(read(in, INPUT_FRAME) == 0);
    REQUIRE(read(in, INPUT_CONNECTED) == 0);

    in.setPadConnected(1, true, true);
    in.setPadState(1, PAD_A | PAD_START, xy(-100, 200), xy(32767, -32768), 0x40FF);
    in.setKeyboardConnected(true);
    in.setKeyHeld(4, true);
    in.setMouseConnected(true);
    in.setMouse(10, 20, true, false, MOUSE_BTN_LEFT);
    in.setGunConnected(1, true);
    in.setGun(1, 30, 40, GUN_TRIGGER);
    in.queueKeyChar('a');

    // nothing visible before the latch
    REQUIRE(read(in, INPUT_CONNECTED) == 0);
    REQUIRE(read(in, pad(1, PAD_BUTTONS)) == 0);
    REQUIRE(read(in, KEY_HELD0) == 0);
    REQUIRE(read(in, KEY_CHAR) == 0);
    REQUIRE(read(in, MOUSE_POS) == 0);
    REQUIRE(read(in, gun(1, GUN_POS)) == 0);

    in.latch(W, H);
    REQUIRE(read(in, INPUT_FRAME) == 1);
    REQUIRE(read(in, INPUT_CONNECTED) == (0x2u | INPUT_CONN_KEYBOARD | INPUT_CONN_MOUSE | (1u << (INPUT_CONN_GUN_SHIFT + 1))));
    REQUIRE(read(in, pad(1, PAD_BUTTONS)) == (PAD_A | PAD_START | PAD_L2));
    REQUIRE(read(in, pad(1, PAD_STICK_L)) == xy(-100, 200));
    REQUIRE(read(in, pad(1, PAD_STICK_R)) == xy(32767, -32768));
    REQUIRE(read(in, pad(1, PAD_TRIGGERS)) == 0x40FF);
    REQUIRE(read(in, pad(1, PAD_STATUS)) == (PAD_STATUS_CONNECTED | PAD_STATUS_RUMBLE));
    REQUIRE(read(in, KEY_HELD0) == (1u << 4));
    REQUIRE(read(in, KEY_STATUS) == (1u | KEY_STATUS_CONNECTED));
    REQUIRE(read(in, MOUSE_POS) == xy(10, 20));
    REQUIRE(read(in, MOUSE_BUTTONS) == MOUSE_BTN_LEFT);
    REQUIRE(read(in, MOUSE_STATUS) == (MOUSE_STATUS_CONNECTED | MOUSE_STATUS_INSIDE));
    REQUIRE(read(in, gun(1, GUN_POS)) == xy(30, 40));
    REQUIRE(read(in, gun(1, GUN_BUTTONS)) == GUN_TRIGGER);
    REQUIRE(read(in, gun(1, GUN_STATUS)) == GUN_STATUS_CONNECTED);
    REQUIRE(read(in, gun(0, GUN_STATUS)) == 0);

    // a change after the latch waits for the next one
    in.setPadState(1, 0, 0, 0, 0);
    REQUIRE(read(in, pad(1, PAD_BUTTONS)) == (PAD_A | PAD_START | PAD_L2));
    in.latch(W, H);
    REQUIRE(read(in, INPUT_FRAME) == 2);
}

TEST_CASE("Input short presses are latched for one frame (12 decision 16)", "[input]") {
    Input in;
    in.setPadConnected(0, true, false);
    in.setKeyboardConnected(true);
    in.setMouseConnected(true);
    in.setGunConnected(0, true);

    // down then up before one latch
    in.setPadState(0, PAD_B, 0, 0, 0);
    in.setPadState(0, 0, 0, 0, 0);
    in.setKeyHeld(127, true);
    in.setKeyHeld(127, false);
    in.setMouse(0, 0, true, false, MOUSE_BTN_FORWARD);
    in.setMouse(0, 0, true, false, 0);
    in.setGun(0, 5, 5, GUN_TRIGGER);
    in.setGun(0, 5, 5, 0);

    in.latch(W, H);
    REQUIRE(read(in, pad(0, PAD_BUTTONS)) == PAD_B);
    REQUIRE(read(in, KEY_HELD3) == 0x8000'0000);
    REQUIRE(read(in, MOUSE_BUTTONS) == MOUSE_BTN_FORWARD);
    REQUIRE(read(in, gun(0, GUN_BUTTONS)) == GUN_TRIGGER);

    in.latch(W, H);
    REQUIRE(read(in, pad(0, PAD_BUTTONS)) == 0);
    REQUIRE(read(in, KEY_HELD3) == 0);
    REQUIRE(read(in, MOUSE_BUTTONS) == 0);
    REQUIRE(read(in, gun(0, GUN_BUTTONS)) == 0);

    // a held button stays pressed
    in.setPadState(0, PAD_B, 0, 0, 0);
    in.latch(W, H);
    in.latch(W, H);
    REQUIRE(read(in, pad(0, PAD_BUTTONS)) == PAD_B);
}

TEST_CASE("Input controllers (12 3.3)", "[input]") {
    Input in;
    in.setPadConnected(3, true, false);

    SECTION("L2 / R2 pressed bits from the triggers at 128; the caller's bits are ignored") {
        in.setPadState(3, PAD_L2 | PAD_R2 | PAD_HOME | 0xFFFE'0000, 0, 0, (128u << 8) | 127u);
        in.latch(W, H);
        REQUIRE(read(in, pad(3, PAD_BUTTONS)) == (PAD_R2 | PAD_HOME));
        REQUIRE(read(in, pad(3, PAD_STATUS)) == PAD_STATUS_CONNECTED);
    }

    SECTION("disconnect clears every register but RUMBLE; reconnect") {
        in.setPadState(3, PAD_X, xy(1, 2), xy(3, 4), 0x0505);
        in.latch(W, H);
        REQUIRE(in.writeRegister(pad(3, PAD_RUMBLE), 4, 0xFFFF'1234));
        REQUIRE(read(in, pad(3, PAD_RUMBLE)) == 0x1234);       // reserved bits read 0
        REQUIRE(in.padRumble(3) == 0x1234);

        in.setPadConnected(3, false, false);
        in.latch(W, H);
        for (u32 r : { PAD_BUTTONS, PAD_STICK_L, PAD_STICK_R, PAD_TRIGGERS, PAD_STATUS }) {
            REQUIRE(read(in, pad(3, r)) == 0);
        }
        REQUIRE(read(in, pad(3, PAD_RUMBLE)) == 0x1234);
        REQUIRE(read(in, INPUT_CONNECTED) == 0);

        in.setPadConnected(3, true, true);
        in.latch(W, H);
        REQUIRE(read(in, INPUT_CONNECTED) == 0x8);
        REQUIRE(read(in, pad(3, PAD_STATUS)) == (PAD_STATUS_CONNECTED | PAD_STATUS_RUMBLE));
    }
}

TEST_CASE("Input keyboard (12 3.4)", "[input]") {
    Input in;
    in.setKeyboardConnected(true);

    SECTION("held bitmap by usage id; modifiers; ids past 127 ignored") {
        in.setKeyHeld(4, true);         // A
        in.setKeyHeld(44, true);        // Space
        in.setKeyHeld(79, true);        // Right
        in.setKeyHeld(224, true);       // Left Ctrl: not in the bitmap
        in.setKeyMods(KEY_MOD_SHIFT | KEY_MOD_CAPS | 0xFFC0);
        in.latch(W, H);
        REQUIRE(read(in, KEY_HELD0) == (1u << 4));
        REQUIRE(read(in, KEY_HELD1) == (1u << (44 - 32)));
        REQUIRE(read(in, KEY_HELD2) == (1u << (79 - 64)));
        REQUIRE(read(in, KEY_HELD3) == 0);
        REQUIRE(read(in, KEY_MODS) == (KEY_MOD_SHIFT | KEY_MOD_CAPS));
    }

    SECTION("text order kept across latches; KEY_CHAR on empty = 0") {
        in.queueKeyChar('H' | KEY_ENTRY_SHIFT | (11u << KEY_ENTRY_POS_SHIFT));
        in.queueKeyChar('i');
        in.queueKeyChar(0);             // never an entry
        in.latch(W, H);
        in.queueKeyChar('!');
        in.latch(W, H);
        REQUIRE((read(in, KEY_STATUS) & KEY_STATUS_COUNT_MASK) == 3);
        REQUIRE(read(in, KEY_CHAR) == ('H' | KEY_ENTRY_SHIFT | (11u << KEY_ENTRY_POS_SHIFT)));
        REQUIRE(read(in, KEY_CHAR) == 'i');
        REQUIRE((read(in, KEY_STATUS) & KEY_STATUS_COUNT_MASK) == 1);
        REQUIRE(read(in, KEY_CHAR) == '!');
        REQUIRE(read(in, KEY_CHAR) == 0);
        REQUIRE(read(in, KEY_STATUS) == KEY_STATUS_CONNECTED);
    }

    SECTION("64 fit, the 65th is dropped and sets the overflow; a store clears it") {
        for (u32 i = 0; i < KEY_BUFFER_SIZE + 1; ++i) {
            in.queueKeyChar(32 + i);
        }
        in.latch(W, H);
        REQUIRE(read(in, KEY_STATUS) == (KEY_BUFFER_SIZE | KEY_STATUS_OVERFLOW | KEY_STATUS_CONNECTED));
        REQUIRE(in.writeRegister(KEY_STATUS, 4, 0x0000'00FF));          // bit 8 = 0: nothing
        REQUIRE((read(in, KEY_STATUS) & KEY_STATUS_OVERFLOW) != 0);
        REQUIRE(in.writeRegister(KEY_STATUS, 4, KEY_STATUS_OVERFLOW));
        REQUIRE(read(in, KEY_STATUS) == (KEY_BUFFER_SIZE | KEY_STATUS_CONNECTED));
        for (u32 i = 0; i < KEY_BUFFER_SIZE; ++i) {
            REQUIRE(read(in, KEY_CHAR) == 32 + i);
        }
        REQUIRE(read(in, KEY_CHAR) == 0);
    }

    SECTION("a batch larger than the buffer keeps the first 64, in order, and drops the rest") {
        // the pending limit (256) only bounds the host's memory: any batch above 64 overflows
        // the buffer first, so the program sees the same thing
        for (u32 i = 0; i < KEY_PENDING_MAX + 10; ++i) {
            in.queueKeyChar(1 + i % 200);
        }
        in.latch(W, H);
        REQUIRE(read(in, KEY_STATUS) == (KEY_BUFFER_SIZE | KEY_STATUS_OVERFLOW | KEY_STATUS_CONNECTED));
        for (u32 i = 0; i < KEY_BUFFER_SIZE; ++i) {
            REQUIRE(read(in, KEY_CHAR) == 1 + i);
        }
        in.latch(W, H);
        REQUIRE(read(in, KEY_CHAR) == 0);           // the dropped ones never come
    }

    SECTION("a disconnected keyboard drops the typed characters") {
        in.setKeyboardConnected(false);
        in.queueKeyChar('z');
        in.latch(W, H);
        in.setKeyboardConnected(true);
        in.latch(W, H);
        REQUIRE(read(in, KEY_CHAR) == 0);
    }
}

TEST_CASE("Input mouse (12 3.5)", "[input]") {
    Input in;
    in.setMouseConnected(true);

    SECTION("position clamped to the picture of the display mode") {
        in.setMouse(-5, 9999, true, false, 0);
        in.latch(W, H);
        REQUIRE(read(in, MOUSE_POS) == xy(0, H - 1));
        in.latch(320, 192);
        REQUIRE(read(in, MOUSE_POS) == xy(0, 191));
        in.setMouse(1000, 100, true, false, 0);
        in.latch(320, 192);
        REQUIRE(read(in, MOUSE_POS) == xy(319, 100));
    }

    SECTION("outside or captured: the position keeps its last value") {
        in.setMouse(50, 60, true, false, 0);
        in.latch(W, H);
        in.setMouse(70, 80, false, false, 0);
        in.latch(W, H);
        REQUIRE(read(in, MOUSE_POS) == xy(50, 60));
        REQUIRE(read(in, MOUSE_STATUS) == MOUSE_STATUS_CONNECTED);
        in.setMouse(90, 100, true, true, 0);
        in.latch(W, H);
        REQUIRE(read(in, MOUSE_POS) == xy(50, 60));
        REQUIRE(read(in, MOUSE_STATUS) == (MOUSE_STATUS_CONNECTED | MOUSE_STATUS_INSIDE | MOUSE_STATUS_CAPTURED));
    }

    SECTION("delta and wheel summed over reports, reset at the latch, saturated") {
        in.addMouseMotion(3, -4, 1);
        in.addMouseMotion(10, -20, 2);
        in.latch(W, H);
        REQUIRE(read(in, MOUSE_DELTA) == xy(13, -24));
        REQUIRE(read(in, MOUSE_BUTTONS) >> MOUSE_WHEEL_SHIFT == 3);
        in.latch(W, H);
        REQUIRE(read(in, MOUSE_DELTA) == 0);
        REQUIRE(read(in, MOUSE_BUTTONS) == 0);

        in.addMouseMotion(30000, -30000, -40000);
        in.addMouseMotion(30000, -30000, 0);
        in.latch(W, H);
        REQUIRE(read(in, MOUSE_DELTA) == xy(32767, -32767));
        REQUIRE(read(in, MOUSE_BUTTONS) >> MOUSE_WHEEL_SHIFT == static_cast<u16>(-32767));
    }

    SECTION("MOUSE_CTRL: capture request read back by the host, reserved bits read 0") {
        REQUIRE_FALSE(in.mouseCaptureRequested());
        REQUIRE(in.writeRegister(MOUSE_CTRL, 4, 0xFFFF'FFFF));
        REQUIRE(read(in, MOUSE_CTRL) == MOUSE_CTRL_CAPTURE);
        REQUIRE(in.mouseCaptureRequested());
        REQUIRE(in.writeRegister(MOUSE_CTRL, 4, 0));
        REQUIRE_FALSE(in.mouseCaptureRequested());
    }
}

TEST_CASE("Input light guns (12 3.6)", "[input]") {
    Input in;
    in.setGunConnected(0, true);
    in.setGun(0, 100, 900, GUN_A | GUN_B);
    in.latch(W, H);
    REQUIRE(read(in, gun(0, GUN_POS)) == xy(100, H - 1));
    REQUIRE(read(in, gun(0, GUN_BUTTONS)) == (GUN_A | GUN_B));

    // off screen: the position is kept, the bit is set
    in.setGun(0, 5, 5, GUN_TRIGGER | GUN_OFFSCREEN);
    in.latch(W, H);
    REQUIRE(read(in, gun(0, GUN_POS)) == xy(100, H - 1));
    REQUIRE(read(in, gun(0, GUN_BUTTONS)) == (GUN_TRIGGER | GUN_OFFSCREEN));
}

TEST_CASE("Input registers: access rules (12 3.2, 3.8)", "[input]") {
    Input in;
    u32 value = 0;

    SECTION("stores to read-only registers fault") {
        for (u32 off : { INPUT_ID, INPUT_CONNECTED, INPUT_FRAME, pad(0, PAD_BUTTONS), pad(2, PAD_STATUS),
                         KEY_HELD0, KEY_HELD3, KEY_CHAR, KEY_MODS, MOUSE_POS, MOUSE_DELTA, MOUSE_BUTTONS,
                         MOUSE_STATUS, gun(1, GUN_POS), gun(1, GUN_STATUS) }) {
            CAPTURE(off);
            REQUIRE_FALSE(in.writeRegister(off, 4, 0));
        }
    }

    SECTION("reserved offsets fault, for loads and stores") {
        for (u32 off : { 0x00Cu, 0x03Cu, pad(0, 0x18), pad(3, 0x1C), 0x0C0u, 0x0FCu, 0x11Cu, 0x154u,
                         0x15Cu, gun(0, 0x0C), gun(1, 0x0C), 0x180u, 0xFFCu, 0x1000u }) {
            CAPTURE(off);
            REQUIRE_FALSE(in.readRegister(off, 4, value));
            REQUIRE_FALSE(in.writeRegister(off, 4, 0));
        }
    }

    SECTION("byte and halfword accesses fault") {
        REQUIRE_FALSE(in.readRegister(INPUT_ID, 1, value));
        REQUIRE_FALSE(in.readRegister(INPUT_ID, 2, value));
        REQUIRE_FALSE(in.writeRegister(pad(0, PAD_RUMBLE), 1, 0));
        REQUIRE_FALSE(in.writeRegister(MOUSE_CTRL, 2, 0));
    }
}

TEST_CASE("Input reset: registers cleared, the devices come back at the next latch (12 3.7)", "[input]") {
    Input in;
    in.setPadConnected(0, true, true);
    in.setPadState(0, PAD_A, 0, 0, 0);
    in.setKeyboardConnected(true);
    in.queueKeyChar('a');
    in.latch(W, H);
    REQUIRE(in.writeRegister(pad(0, PAD_RUMBLE), 4, 0xFF));
    REQUIRE(in.writeRegister(MOUSE_CTRL, 4, 1));
    in.queueKeyChar('b');               // typed before the reset, not latched: dropped

    in.reset();
    REQUIRE(read(in, INPUT_FRAME) == 0);
    REQUIRE(read(in, INPUT_CONNECTED) == 0);
    REQUIRE(read(in, pad(0, PAD_BUTTONS)) == 0);
    REQUIRE(read(in, pad(0, PAD_RUMBLE)) == 0);
    REQUIRE(read(in, MOUSE_CTRL) == 0);
    REQUIRE(read(in, KEY_STATUS) == 0);

    in.latch(W, H);
    REQUIRE(read(in, INPUT_CONNECTED) == (1u | INPUT_CONN_KEYBOARD));
    REQUIRE(read(in, pad(0, PAD_BUTTONS)) == PAD_A);
    REQUIRE(read(in, KEY_CHAR) == 0);
}
