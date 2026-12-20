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
 * @brief	Tests - SDK test programs (tests/sdk/test_<name>.s) run in a Console (16 5.3)
 */

#include <catch2/catch_all.hpp>
#include <array>
#include <string>

#include "cartridge_builder.h"
#include "console.h"
#include "sdk_loader.h"

using namespace vc;

namespace
{

// empty when n32asm was not built (no Go): the tests are skipped
std::string sdkPath(const std::string& name, const char* ext)
{
#ifdef VC_SDK_TESTS_DIR
    return std::string(VC_SDK_TESTS_DIR) + "/test_" + name + ext;
#else
    (void)name;
    (void)ext;
    return {};
#endif
}

// loads and runs tests/sdk/test_<name>.s, with `cart` inserted when given
// (it must be valid: CART_STATUS = present | valid); returns its result block
sdktest::Result runProgram(const std::string& name, const std::vector<u8>* cart = nullptr)
{
    if (sdkPath(name, ".rscv").empty()) {
        SKIP("SDK test programs not built (no n32asm)");
    }
    Console c;
    REQUIRE(c.initialize());
    auto program = sdktest::load(c, sdkPath(name, ".rscv"), sdkPath(name, ".sym"), cart);
    if (cart != nullptr) {
        REQUIRE(c.getCartridgeStatus() == 3);
    }
    return sdktest::runUntilDone(c, program);
}

// a test program that must pass: started, finished, no trap, no failed check
void runSdkTest(const std::string& name, const std::vector<u8>* cart = nullptr)
{
    auto r = runProgram(name, cart);
    INFO("test_" << name << ": run " << r.run << ", failed " << r.failed);
    REQUIRE(r.magic == sdktest::T_MAGIC_VALUE);
    REQUIRE(r.done == 1);
    INFO("unexpected trap: cause " << r.cause << ", epc 0x" << std::hex << r.epc);
    REQUIRE(r.cause == 0);
    INFO("first failed check id " << std::dec << r.first);
    REQUIRE(r.failed == 0);
}

} // namespace

TEST_CASE("SDK harness", "[sdk]")
{
    runSdkTest("harness");
}

TEST_CASE("SDK harness reports failures", "[sdk]")
{
    auto r = runProgram("harness_fail");
    REQUIRE(r.magic == sdktest::T_MAGIC_VALUE);
    REQUIRE(r.done == 1);
    REQUIRE(r.run == 2);
    REQUIRE(r.first == 42);
    REQUIRE(r.cause == 8);      // ecall from U
    REQUIRE(r.epc != 0);
    REQUIRE(r.failed == 2);     // the check, then the trap
}

TEST_CASE("SDK debug", "[sdk]")
{
    runSdkTest("debug");
}

TEST_CASE("SDK debug NDEBUG", "[sdk]")
{
    runSdkTest("debug_ndebug");
}

TEST_CASE("SDK mem", "[sdk]")
{
    runSdkTest("mem");
}

TEST_CASE("SDK fmt", "[sdk]")
{
    runSdkTest("fmt");
}

TEST_CASE("SDK text", "[sdk]")
{
    runSdkTest("text");
}

TEST_CASE("SDK fixed", "[sdk]")
{
    runSdkTest("fixed");
}

TEST_CASE("SDK rand", "[sdk]")
{
    runSdkTest("rand");
}

TEST_CASE("SDK time", "[sdk]")
{
    runSdkTest("time");
}

TEST_CASE("SDK thread", "[sdk]")
{
    runSdkTest("thread");
}

TEST_CASE("SDK oam", "[sdk]")
{
    runSdkTest("oam");
}

TEST_CASE("SDK oam NDEBUG", "[sdk]")
{
    runSdkTest("oam_ndebug");
}

namespace
{

// 8-byte asset header (all 0), then n bytes: byte i = (i & 0xFF) ^ x
std::vector<u8> assetData(u32 n, u8 x)
{
    std::vector<u8> d(8 + n, 0);
    for (u32 i = 0; i < n; ++i) {
        d[8 + i] = static_cast<u8>(i ^ x);
    }
    return d;
}

} // namespace

TEST_CASE("SDK asset", "[sdk]")
{
    // ids as the .equ of tests/sdk/test_asset.s; chunk 0 is the default RSCV
    test::CartBuilder b;
    b.chunks.push_back({"TILS", assetData(16, 0x00)});     // 1: 24 bytes
    b.chunks.push_back({"TMAP", assetData(0, 0x00)});      // 2: header only
    b.chunks.push_back({"TPAL", std::vector<u8>(4, 0x77)});  // 3: shorter than a header
    b.chunks.push_back({"SPRS", assetData(256, 0x00)});    // 4
    b.chunks.push_back({"FNTS", assetData(64, 0xF0)});     // 5
    b.chunks.push_back({"TILS", assetData(256, 0x00)});    // 6: 2 tiles
    const std::vector<u8> cart = b.build();
    runSdkTest("asset", &cart);
}

TEST_CASE("SDK asset without cartridge", "[sdk]")
{
    runSdkTest("asset_nocart");
}

namespace
{

// in_state block offsets (16 3.11), mirror of sdk/lib/input.s
constexpr u32 IN_FRAME = 0;
constexpr u32 IN_HELD = 4;
constexpr u32 IN_PREV = 48;
constexpr u32 IN_PRESSED = 92;
constexpr u32 IN_RELEASED = 136;
constexpr u32 IN_BLOCK_WORDS = 11;  // devices 0-6, then the 4 keyboard words

// x_log record of tests/sdk/test_input.s (words, see its header)
constexpr u32 X_RECORDS = 12;
constexpr u32 X_WORDS = 116;
constexpr u32 X_SNAP_B = 45;
constexpr u32 X_RES = 90;

// one input block: devices 0-6 and the 4 keyboard words
using Block = std::array<u32, IN_BLOCK_WORDS>;

// the held block the script of "SDK input" gives at record r (latch r + 1)
Block scriptHeld(u32 r)
{
    Block b{};
    if (r >= 2 && r <= 4) {
        b[0] |= PAD_A;
    }
    if (r == 6) {
        b[0] |= PAD_B;              // short press: set and cleared before the latch
    }
    if (r >= 1 && r <= 2) {
        b[4] |= MOUSE_BTN_LEFT;
    }
    if (r >= 9 && r <= 10) {
        b[6] |= GUN_TRIGGER;
    }
    if (r >= 3 && r <= 5) {
        b[7] |= 1u << 4;            // key 4
    }
    if (r >= 8 && r <= 9) {
        b[10] |= 1u << 31;          // key 127 = KEY_HELD3 bit 31
    }
    return b;
}

// sets the pending inputs before the frame whose latch gives record r
void scriptInputs(Input& in, u32 r)
{
    const Block b = scriptHeld(r);
    if (r == 6) {
        in.setPadState(0, PAD_B, 0, 0, 0);
        in.setPadState(0, 0, 0, 0, 0);
    } else {
        in.setPadState(0, b[0], 0, 0, 0);
    }
    in.setMouse(10, 10, true, false, b[4]);
    in.setGun(1, 20, 20, b[6]);
    in.setKeyHeld(4, (b[7] >> 4) & 1);
    in.setKeyHeld(127, b[10] >> 31);
}

} // namespace

TEST_CASE("SDK input", "[sdk]")
{
    const std::string name = "input";
    if (sdkPath(name, ".rscv").empty()) {
        SKIP("SDK test programs not built (no n32asm)");
    }
    Console c;
    REQUIRE(c.initialize());
    auto program = sdktest::load(c, sdkPath(name, ".rscv"), sdkPath(name, ".sym"));
    auto& in = c.getInput();
    in.setPadConnected(0, true, false);
    in.setKeyboardConnected(true);
    in.setMouseConnected(true);
    in.setGunConnected(1, true);

    // frame r: its latch gives record r; one more frame lets the program end
    for (u32 r = 0; r <= X_RECORDS; ++r) {
        scriptInputs(in, r);
        c.runFrame();
    }

    auto res = sdktest::readResult(c, program);
    INFO("test_input: run " << res.run << ", failed " << res.failed << ", first " << res.first);
    REQUIRE(res.magic == sdktest::T_MAGIC_VALUE);
    REQUIRE(res.done == 1);
    INFO("unexpected trap: cause " << res.cause << ", epc 0x" << std::hex << res.epc);
    REQUIRE(res.cause == 0);
    REQUIRE(res.failed == 0);

    const auto& mem = c.getMemory();
    const u32 log = program.sym.at("x_log");
    auto word = [&](u32 r, u32 w) { return mem.read32(log + (r * X_WORDS + w) * 4); };
    auto block = [&](u32 r, u32 snap, u32 at) {
        Block b{};
        for (u32 i = 0; i < IN_BLOCK_WORDS; ++i) {
            b[i] = word(r, snap + at / 4 + i);
        }
        return b;
    };

    Block prev{};
    u32 padAPressed = 0, padAReleased = 0, padBPressed = 0, padBReleased = 0;
    u32 key4Pressed = 0, key127Pressed = 0, mousePressed = 0, gunPressed = 0;
    for (u32 r = 0; r < X_RECORDS; ++r) {
        INFO("record " << r);
        const Block held = scriptHeld(r);
        Block pressed{}, released{}, zero{};
        for (u32 i = 0; i < IN_BLOCK_WORDS; ++i) {
            pressed[i] = held[i] & ~prev[i];
            released[i] = prev[i] & ~held[i];
        }

        // snapshot A: the whole in_state after the first in_update
        CHECK(word(r, IN_FRAME / 4) == r + 1);
        CHECK(block(r, 0, IN_HELD) == held);
        CHECK(block(r, 0, IN_PREV) == prev);
        CHECK(block(r, 0, IN_PRESSED) == pressed);
        CHECK(block(r, 0, IN_RELEASED) == released);

        // snapshot B: a second in_update of the same frame clears the edges only
        CHECK(word(r, X_SNAP_B + IN_FRAME / 4) == r + 1);
        CHECK(block(r, X_SNAP_B, IN_HELD) == held);
        CHECK(block(r, X_SNAP_B, IN_PREV) == prev);
        CHECK(block(r, X_SNAP_B, IN_PRESSED) == zero);
        CHECK(block(r, X_SNAP_B, IN_RELEASED) == zero);

        // routine results
        CHECK(word(r, X_RES + 0) == held[0]);
        CHECK(word(r, X_RES + 1) == pressed[0]);
        CHECK(word(r, X_RES + 2) == released[0]);
        CHECK(word(r, X_RES + 3) == held[4]);
        CHECK(word(r, X_RES + 4) == pressed[4]);
        CHECK(word(r, X_RES + 5) == released[4]);
        CHECK(word(r, X_RES + 6) == held[6]);
        CHECK(word(r, X_RES + 7) == pressed[6]);
        CHECK(word(r, X_RES + 8) == released[6]);
        CHECK(word(r, X_RES + 9) == ((held[7] >> 4) & 1));
        CHECK(word(r, X_RES + 10) == ((pressed[7] >> 4) & 1));
        CHECK(word(r, X_RES + 11) == ((released[7] >> 4) & 1));
        CHECK(word(r, X_RES + 12) == (held[10] >> 31));
        CHECK(word(r, X_RES + 13) == (pressed[10] >> 31));
        CHECK(word(r, X_RES + 14) == (released[10] >> 31));
        for (u32 w = X_RES + 15; w <= X_RES + 22; ++w) {
            CHECK(word(r, w) == 0);     // dev 7, dev -1, key 128, key -1
        }
        CHECK(word(r, X_RES + 23) == 0);    // in_pressed(0) after the second in_update
        CHECK(word(r, X_RES + 24) == 0);    // in_key_pressed(4) after the second in_update

        padAPressed += (word(r, X_RES + 1) & PAD_A) != 0;
        padAReleased += (word(r, X_RES + 2) & PAD_A) != 0;
        padBPressed += (word(r, X_RES + 1) & PAD_B) != 0;
        padBReleased += (word(r, X_RES + 2) & PAD_B) != 0;
        key4Pressed += word(r, X_RES + 10);
        key127Pressed += word(r, X_RES + 13);
        mousePressed += (word(r, X_RES + 4) & MOUSE_BTN_LEFT) != 0;
        gunPressed += (word(r, X_RES + 7) & GUN_TRIGGER) != 0;
        prev = held;
    }

    // the script's edges, each seen once
    CHECK((word(2, X_RES + 1) & PAD_A) != 0);
    CHECK((word(5, X_RES + 2) & PAD_A) != 0);
    CHECK(padAPressed == 1);
    CHECK(padAReleased == 1);
    CHECK((word(6, X_RES + 0) & PAD_B) != 0);   // short press: held for one update
    CHECK((word(6, X_RES + 1) & PAD_B) != 0);
    CHECK((word(7, X_RES + 2) & PAD_B) != 0);
    CHECK(padBPressed == 1);
    CHECK(padBReleased == 1);
    CHECK(key4Pressed == 1);
    CHECK(key127Pressed == 1);
    CHECK(mousePressed == 1);
    CHECK(gunPressed == 1);
}

TEST_CASE("SDK input race", "[sdk]")
{
    const std::string name = "input_race";
    if (sdkPath(name, ".rscv").empty()) {
        SKIP("SDK test programs not built (no n32asm)");
    }
    Console c;
    REQUIRE(c.initialize());
    auto program = sdktest::load(c, sdkPath(name, ".rscv"), sdkPath(name, ".sym"));
    auto& in = c.getInput();
    in.setPadConnected(0, true, false);
    in.setKeyboardConnected(true);

    // in_update is the first routine of input.s, in_held the second: a PC in
    // [in_update, in_held) at the latch is a latch inside in_update; a PC in
    // [in__update_read, in__update_new) is a latch between two device reads
    const u32 begin = program.sym.at("in_update");
    const u32 end = program.sym.at("in_held");
    const u32 readBegin = program.sym.at("in__update_read");
    const u32 readEnd = program.sym.at("in__update_new");
    REQUIRE(begin < readBegin);
    REQUIRE(readBegin < readEnd);
    REQUIRE(readEnd < end);
    const u32 done = program.sym.at("t_result") + sdktest::T_DONE;
    u32 inside = 0, insideRead = 0;
    for (u32 f = 0; f < 200 && c.getMemory().read32(done) == 0; ++f) {
        const u32 pattern = (f * 37 + 1) & 0x3FF;   // bits 0-9, a new value every frame
        in.setPadState(0, pattern, 0, 0, 0);
        for (u32 k = 0; k < 10; ++k) {
            in.setKeyHeld(k, (pattern >> k) & 1);
        }
        c.run((f * 53) % 199);      // moves the latch to another point of the loop
        c.runFrame();
        // the CPU stopped at the latch: thread 0's PC is where it will resume
        const u32 pc = c.getCPU().getThread(0).getPC();
        inside += pc >= begin && pc < end;
        insideRead += pc >= readBegin && pc < readEnd;
    }

    auto res = sdktest::readResult(c, program);
    const auto& mem = c.getMemory();
    INFO("test_input_race: run " << res.run << ", failed " << res.failed << ", first " << res.first
         << ", mismatches " << mem.read32(program.sym.at("x_mismatch"))
         << ", turns " << mem.read32(program.sym.at("x_loops")) << ", latches inside in_update " << inside << ", between two reads " << insideRead);
    REQUIRE(res.magic == sdktest::T_MAGIC_VALUE);
    REQUIRE(res.done == 1);
    INFO("unexpected trap: cause " << res.cause << ", epc 0x" << std::hex << res.epc);
    REQUIRE(res.cause == 0);
    REQUIRE(res.failed == 0);
    CHECK(inside >= 20);        // the race really happened
    CHECK(insideRead >= 5);     // ... and in the middle of the device reads
}
