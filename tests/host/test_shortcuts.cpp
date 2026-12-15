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
 * @brief	Tests - vchost F12 shortcut prefix
 */

#include <catch2/catch_all.hpp>

#include "shortcuts.h"

namespace
{

// key codes given by the caller (SDL key codes in vchost)
constexpr int K_F12 = 1000;
constexpr int K_Q = 'q';
constexpr int K_R = 'r';
constexpr int K_E = 'e';
constexpr int K_X = 'x';
constexpr int K_ESC = 27;

constexpr uint64_t MS = 1'000'000;      // 1 ms in ns

} // namespace

TEST_CASE("F12 prefix: the key after F12 decides", "[host][shortcuts]") {
    ShortcutPrefix prefix(K_F12, K_Q, K_R, K_E);

    REQUIRE(prefix.keyDown(K_F12, 0) == Shortcut::None);
    REQUIRE(prefix.armed());

    SECTION("Q quits") {
        REQUIRE(prefix.keyDown(K_Q, 10 * MS) == Shortcut::Quit);
    }
    SECTION("R resets") {
        REQUIRE(prefix.keyDown(K_R, 10 * MS) == Shortcut::Reset);
    }
    SECTION("E ejects or inserts the card") {
        REQUIRE(prefix.keyDown(K_E, 10 * MS) == Shortcut::Eject);
    }
    SECTION("a second F12 is sent to the console") {
        REQUIRE(prefix.keyDown(K_F12, 10 * MS) == Shortcut::SendF12);
    }
    SECTION("any other key cancels") {
        REQUIRE(prefix.keyDown(K_X, 10 * MS) == Shortcut::Cancelled);
    }
    REQUIRE_FALSE(prefix.armed());
    // the next key goes to the console again
    REQUIRE(prefix.keyDown(K_X, 20 * MS) == Shortcut::Pass);
}

TEST_CASE("F12 prefix: keys without F12 go to the console", "[host][shortcuts]") {
    ShortcutPrefix prefix(K_F12, K_Q, K_R, K_E);

    REQUIRE(prefix.keyDown(K_X, 0) == Shortcut::Pass);
    REQUIRE(prefix.keyDown(K_ESC, 0) == Shortcut::Pass);
    REQUIRE(prefix.keyDown(K_R, 0) == Shortcut::Pass);
    REQUIRE(prefix.keyDown(K_Q, 0) == Shortcut::Pass);
    REQUIRE_FALSE(prefix.armed());
    REQUIRE(prefix.tick(10 * MS) == Shortcut::None);
}

TEST_CASE("F12 prefix: cancelled after 2 s", "[host][shortcuts]") {
    ShortcutPrefix prefix(K_F12, K_Q, K_R, K_E);
    REQUIRE(prefix.keyDown(K_F12, 100 * MS) == Shortcut::None);

    SECTION("nothing pressed: tick cancels once") {
        REQUIRE(prefix.tick(1000 * MS) == Shortcut::None);
        REQUIRE(prefix.armed());
        REQUIRE(prefix.tick(100 * MS + ShortcutPrefix::TIMEOUT_NS) == Shortcut::Cancelled);
        REQUIRE_FALSE(prefix.armed());
        REQUIRE(prefix.tick(3000 * MS) == Shortcut::None);
    }
    SECTION("Q at 1.9 s still quits") {
        REQUIRE(prefix.tick(2000 * MS) == Shortcut::None);
        REQUIRE(prefix.keyDown(K_Q, 2000 * MS) == Shortcut::Quit);
    }
}

TEST_CASE("F12 prefix: a swallowed key held down stays swallowed until released", "[host][shortcuts]") {
    ShortcutPrefix prefix(K_F12, K_Q, K_R, K_E);
    constexpr int SC_R = 21;
    constexpr int SC_X = 27;

    REQUIRE_FALSE(prefix.dropRepeat(SC_R));
    prefix.swallow(SC_R);
    prefix.swallow(SC_R);                   // twice: still one entry
    REQUIRE(prefix.dropRepeat(SC_R));       // repeat of the held key: dropped
    REQUIRE_FALSE(prefix.dropRepeat(SC_X)); // another key passes

    prefix.keyUp(SC_X);
    REQUIRE(prefix.dropRepeat(SC_R));
    prefix.keyUp(SC_R);                     // released: its next presses pass
    REQUIRE_FALSE(prefix.dropRepeat(SC_R));
}
