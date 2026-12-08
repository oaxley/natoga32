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
 * @brief	Tests - Video chip: registers, buffers, modes (09 3.3, 3.5)
 */

#include <catch2/catch_all.hpp>

#include "core/memory/memory.h"
#include "core/video/video.h"
#include "video_scene.h"

using namespace vc;

TEST_CASE("Video: register reset values (09 3.3)", "[video]") {
    Video v;
    u32 value = 0xDEAD;

    REQUIRE(v.readRegister(VIDEO_ID, 4, value));
    REQUIRE(value == VIDEO_ID_VALUE);
    REQUIRE(value == 0x0001'0100);
    REQUIRE(v.readRegister(GP_KEY, 4, value));
    REQUIRE(value == 0xF81F);

    for (u32 off : { VIDEO_CTRL, VIDEO_MODE, VIDEO_STATUS, VIDEO_BACKDROP, VIEW_POS, VIEW_SIZE,
                     TEXT_CTRL, TEXT_FIRST_ROW, RASTER_CTRL, AFFINE_CTRL, SPRITE_STATUS }) {
        CAPTURE(off);
        REQUIRE(v.readRegister(off, 4, value));
        REQUIRE(value == 0);
    }
    for (u32 n = 0; n < 4; n++) {
        for (u32 reg : { BG_CTRL, BG_DX, BG_DY, BG_TILEMAP, BG_AFFINE, BG_CENTER }) {
            REQUIRE(v.readRegister(BG_GROUP_BASE + n * BG_GROUP_SIZE + reg, 4, value));
            REQUIRE(value == 0);
        }
    }
    REQUIRE(v.frontBuffer() == VRAM_FB_A);
    REQUIRE(v.width() == 640);
    REQUIRE(v.height() == 384);
    REQUIRE(v.frameCounter() == 0);
}

TEST_CASE("Video: register access rules (09 3.3, decisions 60, 62)", "[video]") {
    Video v;
    u32 value = 0;

    SECTION("stores to read-only registers fault") {
        REQUIRE_FALSE(v.writeRegister(VIDEO_ID, 4, 1));
        REQUIRE_FALSE(v.writeRegister(VIDEO_STATUS, 4, 1));
        REQUIRE_FALSE(v.writeRegister(SPRITE_STATUS, 4, 1));
    }

    SECTION("reserved offsets fault, on load and store") {
        for (u32 off : { 0x034u, 0x038u, 0x03Cu, BG_GROUP_BASE + 0x18, BG_GROUP_BASE + 3 * BG_GROUP_SIZE + 0x1C,
                         0x0C0u, 0x7FCu, IO_PAGE_SIZE, IO_PAGE_SIZE + VIDEO_CTRL }) {
            CAPTURE(off);
            REQUIRE_FALSE(v.readRegister(off, 4, value));
            REQUIRE_FALSE(v.writeRegister(off, 4, 0));
        }
    }

    SECTION("words only") {
        REQUIRE_FALSE(v.readRegister(VIDEO_ID, 1, value));
        REQUIRE_FALSE(v.readRegister(VIDEO_ID, 2, value));
        REQUIRE_FALSE(v.writeRegister(VIDEO_CTRL, 2, 1));
    }

    SECTION("reserved bits are written 0") {
        REQUIRE(v.writeRegister(VIDEO_CTRL, 4, 0xFFFF'FFFF));
        REQUIRE(v.readRegister(VIDEO_CTRL, 4, value));
        REQUIRE(value == 0xFF);
        REQUIRE(v.writeRegister(VIDEO_BACKDROP, 4, 0x1234'5678));
        REQUIRE(v.readRegister(VIDEO_BACKDROP, 4, value));
        REQUIRE(value == 0x5678);
        REQUIRE(v.writeRegister(BG_GROUP_BASE + BG_TILEMAP, 4, 0xFF));
        REQUIRE(v.readRegister(BG_GROUP_BASE + BG_TILEMAP, 4, value));
        REQUIRE(value == 0xF);
        REQUIRE(v.writeRegister(BG_GROUP_BASE + 2 * BG_GROUP_SIZE + BG_CTRL, 4, 0xFFFF'FFFF));
        REQUIRE(v.readRegister(BG_GROUP_BASE + 2 * BG_GROUP_SIZE + BG_CTRL, 4, value));
        REQUIRE(value == 0xFFF);
        REQUIRE(v.writeRegister(TEXT_CTRL, 4, 0xFFFF'FFFF));
        REQUIRE(v.readRegister(TEXT_CTRL, 4, value));
        REQUIRE(value == 0x7F);
    }

    SECTION("a reserved field value is read back as written") {
        const u32 ctrl = 7u << VIDEO_CTRL_GP_POS_SHIFT;          // GP_POS 7
        REQUIRE(v.writeRegister(VIDEO_CTRL, 4, ctrl));
        REQUIRE(v.readRegister(VIDEO_CTRL, 4, value));
        REQUIRE(value == ctrl);
        REQUIRE(v.writeRegister(TEXT_CTRL, 4, 3u << TEXT_CTRL_SIZE_SHIFT));
        REQUIRE(v.readRegister(TEXT_CTRL, 4, value));
        REQUIRE(value == 3u << TEXT_CTRL_SIZE_SHIFT);
    }

    SECTION("reset puts every register back") {
        v.writeRegister(VIDEO_CTRL, 4, 0xFF);
        v.writeRegister(GP_KEY, 4, 0);
        v.reset();
        REQUIRE(v.readRegister(VIDEO_CTRL, 4, value));
        REQUIRE(value == 0);
        REQUIRE(v.readRegister(GP_KEY, 4, value));
        REQUIRE(value == GP_KEY_RESET);
    }
}

TEST_CASE("Video: pure framebuffer mode writes nothing (decision 4)", "[video]") {
    Memory mem;
    Video v;
    fillWords(mem, VRAM_FB_A, VRAM_FB_A_SIZE, 0x1234);
    fillWords(mem, VRAM_FB_B, VRAM_FB_B_SIZE, 0x5678);
    v.writeRegister(VIDEO_BACKDROP, 4, 0x001F);            // no layer on: the backdrop is not used

    v.vblank(mem);
    REQUIRE(mem.read16(VRAM_FB_A) == 0x1234);
    REQUIRE(mem.read16(VRAM_FB_A + VRAM_FB_A_SIZE - 2) == 0x1234);
    REQUIRE(mem.read16(VRAM_FB_B) == 0x5678);
    REQUIRE(v.frameCounter() == 1);

    // double buffering with every layer off: only the swap
    v.writeRegister(VIDEO_CTRL, 4, VIDEO_CTRL_DB);
    v.vblank(mem);
    REQUIRE(v.frontBuffer() == VRAM_FB_B);
    REQUIRE(mem.read16(VRAM_FB_B) == 0x5678);
}

TEST_CASE("Video: buffers (decisions 5, 61)", "[video]") {
    Memory mem;
    Video v;
    u32 status = 0;

    SECTION("DB = 0, FB_SEL = 1 shows B from the next vblank") {
        v.writeRegister(VIDEO_CTRL, 4, VIDEO_CTRL_FB_SEL);
        REQUIRE(v.frontBuffer() == VRAM_FB_A);
        v.vblank(mem);
        REQUIRE(v.frontBuffer() == VRAM_FB_B);
        REQUIRE(v.readRegister(VIDEO_STATUS, 4, status));
        REQUIRE(status == VIDEO_STATUS_FRONT);
        v.vblank(mem);
        REQUIRE(v.frontBuffer() == VRAM_FB_B);
    }

    SECTION("DB = 1 alternates FRONT and composes into the other buffer") {
        v.writeRegister(VIDEO_CTRL, 4, VIDEO_CTRL_DB | VIDEO_CTRL_SP_EN | VIDEO_CTRL_FB_SEL);   // FB_SEL ignored
        v.writeRegister(VIDEO_BACKDROP, 4, 0x07E0);
        v.vblank(mem);
        REQUIRE(v.frontBuffer() == VRAM_FB_B);
        REQUIRE(mem.read16(VRAM_FB_B) == 0x07E0);
        REQUIRE(mem.read16(VRAM_FB_A) == 0);

        v.writeRegister(VIDEO_BACKDROP, 4, 0x001F);
        v.vblank(mem);
        REQUIRE(v.frontBuffer() == VRAM_FB_A);
        REQUIRE(mem.read16(VRAM_FB_A) == 0x001F);
        REQUIRE(mem.read16(VRAM_FB_B) == 0x07E0);
        v.vblank(mem);
        REQUIRE(v.frontBuffer() == VRAM_FB_B);
    }

    SECTION("DB 1 -> 0: the buffer of FB_SEL from the next vblank") {
        v.writeRegister(VIDEO_CTRL, 4, VIDEO_CTRL_DB);
        v.vblank(mem);
        REQUIRE(v.frontBuffer() == VRAM_FB_B);
        v.writeRegister(VIDEO_CTRL, 4, 0);
        REQUIRE(v.frontBuffer() == VRAM_FB_B);
        v.vblank(mem);
        REQUIRE(v.frontBuffer() == VRAM_FB_A);
    }

    SECTION("DB = 0 with layers on composes into the shown buffer") {
        v.writeRegister(VIDEO_CTRL, 4, VIDEO_CTRL_SP_EN);
        v.writeRegister(VIDEO_BACKDROP, 4, 0xF800);
        v.vblank(mem);
        REQUIRE(v.frontBuffer() == VRAM_FB_A);
        REQUIRE(mem.read16(VRAM_FB_A) == 0xF800);
    }
}

TEST_CASE("Video: modes (decisions 37-39)", "[video]") {
    Memory mem;
    Video v;
    const VideoSize sizes[] = { { 640, 384 }, { 320, 192 }, { 480, 288 }, { 800, 480 } };

    for (u32 mode = 0; mode < 4; mode++) {
        CAPTURE(mode);
        fillWords(mem, VRAM_FB_A, VRAM_FB_A_SIZE, 0xAAAA);
        v.writeRegister(VIDEO_MODE, 4, mode);
        v.writeRegister(VIDEO_CTRL, 4, VIDEO_CTRL_SP_EN);
        v.writeRegister(VIDEO_BACKDROP, 4, 0x1111);

        // taken at the next vblank
        REQUIRE(v.width() == (mode == 0 ? 640u : v.width()));
        v.vblank(mem);
        REQUIRE(v.width() == sizes[mode].width);
        REQUIRE(v.height() == sizes[mode].height);

        // W x H pixels packed at the start of the buffer, nothing after
        const u32 n = sizes[mode].width * sizes[mode].height;
        REQUIRE(mem.read16(VRAM_FB_A + (n - 1) * 2) == 0x1111);
        if (n * 2 < VRAM_FB_A_SIZE) {
            REQUIRE(mem.read16(VRAM_FB_A + n * 2) == 0xAAAA);
        }
    }

    // the 800 x 480 picture fits its 768 KiB zone
    REQUIRE(VIDEO_MODE3_W * VIDEO_MODE3_H * 2 <= VRAM_FB_A_SIZE);
}

//----- composer (09 4 step 4)

namespace
{
constexpr u16 RED = 0xF800, GREEN = 0x07E0, BLUE = 0x001F, WHITE = 0xFFFF, BACK = 0x1111;

/// a scene in mode 0 with a backdrop colour
struct Scene : VideoScene
{
    Scene() { reg(VIDEO_BACKDROP, BACK); }

    /// BG n on, map n, palette entry 1 of palette n = colour; tile t filled with 1
    void simpleBg(u32 n, u16 c, u32 t, u32 extra_ctrl = 0)
    {
        bg(n, BG_CTRL, BG_CTRL_EN | extra_ctrl);
        bg(n, BG_TILEMAP, n);
        bgPal(n, 1, c);
        tileFill(t, 1);
    }
    /// sprite block b filled with v, sprite palette 0 colour v = c
    void spColour(u8 v, u16 c) { spPal(0, v, c); }
};
}

TEST_CASE("Video composer: backdrop and GP (09 3.1, decisions 8-10)", "[video][compose]") {
    Scene s;
    s.reg(VIDEO_CTRL, VIDEO_CTRL_GP_EN);
    fillWords(s.mem, VRAM_GP, 640 * 384 * 2, GP_KEY_RESET);       // all key: transparent
    s.gpPixel(10, 5, RED);
    s.frame();
    REQUIRE(s.pixel(0, 0) == BACK);
    REQUIRE(s.pixel(10, 5) == RED);
    REQUIRE(s.pixel(639, 383) == BACK);

    SECTION("GP_KEY is the transparent colour") {
        s.reg(GP_KEY, RED);
        s.frame();
        REQUIRE(s.pixel(10, 5) == BACK);
        REQUIRE(s.pixel(0, 0) == GP_KEY_RESET);
    }

    SECTION("GP at each GP_POS against the BGs") {
        // BG3 .. BG0 opaque at (10, 5)? BG k covers only column 10 + k
        for (u32 n = 0; n < 4; n++) {
            s.simpleBg(n, static_cast<u16>(0x100 + n), 1 + n);
            s.mapEntry(n, 0, 0, Scene::entry(1 + n, 0, n));
            s.bg(n, BG_DX, static_cast<u32>(-static_cast<i32>(10 << 16)));   // tile 0 covers x 10..25
        }
        for (u32 pos = 0; pos <= 4; pos++) {
            CAPTURE(pos);
            s.reg(VIDEO_CTRL, VIDEO_CTRL_GP_EN | pos << VIDEO_CTRL_GP_POS_SHIFT);
            s.frame();
            // the GP pixel is above BGk when GP comes after it: GP_POS > 3 - k
            // BG0 is drawn last of the BGs: GP shows only with GP_POS 4
            REQUIRE(s.pixel(10, 5) == (pos == 4 ? RED : 0x100));
        }
        // reserved GP_POS 7 = 0
        s.reg(VIDEO_CTRL, VIDEO_CTRL_GP_EN | 7u << VIDEO_CTRL_GP_POS_SHIFT);
        s.frame();
        REQUIRE(s.pixel(10, 5) == 0x100);
        // only BG3 on: GP above it from GP_POS 1
        for (u32 n = 0; n < 3; n++) {
            s.bg(n, BG_CTRL, 0);
        }
        s.reg(VIDEO_CTRL, VIDEO_CTRL_GP_EN | 1u << VIDEO_CTRL_GP_POS_SHIFT);
        s.frame();
        REQUIRE(s.pixel(10, 5) == RED);
        s.reg(VIDEO_CTRL, VIDEO_CTRL_GP_EN);
        s.frame();
        REQUIRE(s.pixel(10, 5) == 0x103);
    }
}

TEST_CASE("Video composer: plain BGs (09 3.6, decisions 18-22, 67)", "[video][compose]") {
    Scene s;
    s.simpleBg(0, RED, 1);

    SECTION("global tile 0 is skipped, tile 0 of sheet 1 is drawn") {
        s.tileFill(0, 1);
        s.tileFill(256, 1);
        s.mapEntry(0, 0, 0, Scene::entry(0));
        s.mapEntry(0, 1, 0, Scene::entry(0, 1));
        s.frame();
        REQUIRE(s.pixel(0, 0) == BACK);
        REQUIRE(s.pixel(16, 0) == RED);
    }

    SECTION("nibble order, flips and per-tile palette") {
        s.tileFill(2, 0);
        s.tilePixel(2, 0, 0, 1);            // left pixel = low nibble
        s.tilePixel(2, 1, 0, 2);
        s.bgPal(0, 2, GREEN);
        s.bgPal(5, 1, BLUE);
        s.mapEntry(0, 0, 0, Scene::entry(2));
        s.mapEntry(0, 1, 0, Scene::entry(2, 0, 0, 1));    // H flip
        s.mapEntry(0, 2, 0, Scene::entry(2, 0, 0, 2));    // V flip
        s.mapEntry(0, 3, 0, Scene::entry(2, 0, 5, 3));    // both, palette 5
        s.frame();
        REQUIRE(s.pixel(0, 0) == RED);
        REQUIRE(s.pixel(1, 0) == GREEN);
        REQUIRE(s.pixel(2, 0) == BACK);
        REQUIRE(s.mem.read8(VRAM_BG_TILES + 2 * 128) == 0x21);
        REQUIRE(s.pixel(16 + 15, 0) == RED);
        REQUIRE(s.pixel(16 + 14, 0) == GREEN);
        REQUIRE(s.pixel(32, 15) == RED);
        REQUIRE(s.pixel(32, 0) == BACK);
        REQUIRE(s.pixel(48 + 15, 15) == BLUE);
    }

    SECTION("scroll: negative and fractional DX / DY, wrap") {
        s.mapEntry(0, 0, 0, Scene::entry(1));
        s.bg(0, BG_DX, static_cast<u32>(-(5 << 16) + 0x8000));     // -4.5: floor -> -5
        s.bg(0, BG_DY, 3u << 16);
        s.frame();
        REQUIRE(s.pixel(5, 0) == RED);                  // map x 0 at screen x 5
        REQUIRE(s.pixel(4, 0) == BACK);
        REQUIRE(s.pixel(20, 12) == RED);                // map y 15
        REQUIRE(s.pixel(20, 13) == BACK);
        // wrap: map x 1023 shows at screen x 4 (map is 1024 wide)
        s.mapEntry(0, 63, 0, Scene::entry(1));
        s.frame();
        REQUIRE(s.pixel(4, 0) == RED);
        // wrap in y: y = 383 + 3 = 386 < 512, map row 24; DY = 500 -> screen y 12 shows map y 512 = 0
        s.bg(0, BG_DY, 500u << 16);
        s.frame();
        REQUIRE(s.pixel(5, 12) == RED);
        REQUIRE(s.pixel(5, 11) == BACK);
    }

    SECTION("map layouts and the pool wrapping modulo 16") {
        struct L { u32 layout, cols, rows; };
        for (L l : { L{0, 1, 1}, L{1, 2, 1}, L{2, 1, 2}, L{3, 2, 2}, L{4, 4, 1}, L{5, 1, 4}, L{6, 1, 1} }) {
            CAPTURE(l.layout);
            Scene t;
            t.simpleBg(0, RED, 1, l.layout << BG_CTRL_SIZE_SHIFT);
            t.bg(0, BG_TILEMAP, 14);
            // last map of the layout: map 14 + cols * rows - 1 (mod 16), its tile (0, 0)
            const u32 last = (14 + l.cols * l.rows - 1) % 16;
            t.mapEntry(last, 0, 0, Scene::entry(1));
            // show the point (1024 * (cols - 1), 512 * (rows - 1)) at the screen origin
            t.bg(0, BG_DX, (1024 * (l.cols - 1)) << 16);
            t.bg(0, BG_DY, (512 * (l.rows - 1)) << 16);
            t.frame();
            REQUIRE(t.pixel(0, 0) == RED);
            // the size wraps: the next tile to the right of the layout's end is map 14 again
            t.mapEntry(14, 0, 0, Scene::entry(1));
            t.bg(0, BG_DX, (1024 * l.cols - 16) << 16);
            t.bg(0, BG_DY, (512 * l.rows - 16) << 16);
            t.frame();
            REQUIRE(t.pixel(16, 16) == RED);
        }
    }
}

TEST_CASE("Video composer: tile priorities against sprite groups (09 3.1)", "[video][compose]") {
    // at (0, 0): a BG0 tile of priority p and a sprite of group g; the sprite is above when g < ... see 3.1
    for (u32 p = 0; p < 4; p++) {
        for (u32 g = 0; g < 4; g++) {
            CAPTURE(p, g);
            Scene s;
            s.simpleBg(0, RED, 1);
            s.mapEntry(0, 0, 0, Scene::entry(1, 0, 0, 0, p));
            s.reg(VIDEO_CTRL, VIDEO_CTRL_SP_EN);
            s.blockFill(0, 1);
            s.spColour(1, GREEN);
            Sprite sp;
            sp.prio = g;
            s.oam(0, sp.entry());
            s.frame();
            // pass of tiles p: 2 (p = 0) or 2 + 2p; pass of SPg: 9 - 2g
            const bool sprite_on_top = 9 - 2 * g > (p == 0 ? 2 : 2 + 2 * p);
            REQUIRE(s.pixel(0, 0) == (sprite_on_top ? GREEN : RED));
        }
    }
}

TEST_CASE("Video composer: BG affine (09 3.6, 3.8)", "[video][compose]") {
    Scene s;
    s.simpleBg(0, RED, 1, BG_CTRL_AFFINE);
    s.mapEntry(0, 0, 0, Scene::entry(1));          // map pixels (0..15, 0..15) red

    SECTION("identity = plain scroll, in 8.8 and 4.12") {
        s.matrix(false, 0, 0x100, 0, 0, 0x100);
        s.bg(0, BG_DX, static_cast<u32>(-(5 << 16)));
        s.frame();
        REQUIRE(s.pixel(5, 0) == RED);
        REQUIRE(s.pixel(20, 15) == RED);
        REQUIRE(s.pixel(4, 0) == BACK);
        REQUIRE(s.pixel(21, 0) == BACK);
        s.reg(AFFINE_CTRL, AFFINE_CTRL_BG_412);
        s.matrix(false, 0, 0x1000, 0, 0, 0x1000);
        s.frame();
        REQUIRE(s.pixel(5, 0) == RED);
        REQUIRE(s.pixel(21, 0) == BACK);
    }

    SECTION("zoom x 2 (matrix 0.5) in 8.8 and 4.12") {
        s.matrix(false, 0, 0x80, 0, 0, 0x80);
        s.frame();
        REQUIRE(s.pixel(31, 31) == RED);
        REQUIRE(s.pixel(32, 0) == BACK);
        s.reg(AFFINE_CTRL, AFFINE_CTRL_BG_412);
        s.matrix(false, 0, 0x800, 0, 0, 0x800);
        s.frame();
        REQUIRE(s.pixel(31, 31) == RED);
        REQUIRE(s.pixel(0, 32) == BACK);
    }

    SECTION("90 degree rotation around a custom negative centre, wrap and clip") {
        // pa = cos 90 = 0, pb = sin = 1, pc = -1, pd = 0: X = y - cy, Y = -(x - cx)
        s.matrix(false, 3, 0, 0x100, -0x100, 0);
        s.bg(0, BG_AFFINE, 3);
        s.bg(0, BG_CTRL, BG_CTRL_EN | BG_CTRL_AFFINE | BG_CTRL_CLIP | 3u << BG_CTRL_CENTER_SHIFT);
        s.bg(0, BG_CENTER, static_cast<u32>(100) << 16 | static_cast<u16>(-4));    // (100, -4)
        s.frame();
        // screen (100, -4 + 0..15) -> X = 0..15, Y = 0 : red; screen (100 - k, y): Y = k
        REQUIRE(s.pixel(100, 0) == RED);                // X = 4, Y = 0
        REQUIRE(s.pixel(86, 11) == RED);                // X = 15, Y = 14
        REQUIRE(s.pixel(101, 0) == BACK);               // Y = -1: clipped
        REQUIRE(s.pixel(84, 0) == BACK);                // Y = 16
        // wrap: Y = -1 is map row 511 (tile row 31)
        s.mapEntry(0, 0, 31, Scene::entry(1));
        s.bg(0, BG_CTRL, BG_CTRL_EN | BG_CTRL_AFFINE | 3u << BG_CTRL_CENTER_SHIFT);
        s.frame();
        REQUIRE(s.pixel(101, 0) == RED);
        s.bg(0, BG_CTRL, BG_CTRL_EN | BG_CTRL_AFFINE | BG_CTRL_CLIP | 3u << BG_CTRL_CENTER_SHIFT);
        s.frame();
        REQUIRE(s.pixel(101, 0) == BACK);
    }

    SECTION("centre selectors: top-middle and left-middle with a zoom") {
        s.matrix(false, 0, 0x200, 0, 0, 0x200);         // x 0.5 on screen
        s.bg(0, BG_CTRL, BG_CTRL_EN | BG_CTRL_AFFINE | BG_CTRL_CLIP | 1u << BG_CTRL_CENTER_SHIFT);
        s.frame();
        // X = 2 (x - 320): map x 0..15 at screen 320..327
        REQUIRE(s.pixel(320, 0) == RED);
        REQUIRE(s.pixel(327, 7) == RED);
        REQUIRE(s.pixel(328, 0) == BACK);
        REQUIRE(s.pixel(319, 0) == BACK);
        s.bg(0, BG_CTRL, BG_CTRL_EN | BG_CTRL_AFFINE | BG_CTRL_CLIP | 2u << BG_CTRL_CENTER_SHIFT);
        s.frame();
        REQUIRE(s.pixel(0, 192) == RED);
        REQUIRE(s.pixel(7, 199) == RED);
        REQUIRE(s.pixel(0, 191) == BACK);
    }
}

TEST_CASE("Video composer: plain sprites (09 3.7)", "[video][compose]") {
    Scene s;
    s.reg(VIDEO_CTRL, VIDEO_CTRL_SP_EN);
    s.spColour(1, RED);
    s.spColour(2, GREEN);
    s.spColour(3, BLUE);

    SECTION("the 12 sizes") {
        const u32 W[3][4] = { { 8, 16, 32, 64 }, { 16, 32, 32, 64 }, { 8, 8, 16, 32 } };
        const u32 H[3][4] = { { 8, 16, 32, 64 }, { 8, 8, 16, 32 }, { 16, 32, 32, 64 } };
        for (u32 b = 0; b < 64; b++) {
            s.blockFill(b, 1);
        }
        for (u32 shape = 0; shape < 3; shape++) {
            for (u32 size = 0; size < 4; size++) {
                CAPTURE(shape, size);
                Sprite sp;
                sp.x = 100;
                sp.y = 100;
                sp.shape = shape;
                sp.size = size;
                s.oam(0, sp.entry());
                s.frame();
                REQUIRE(s.pixel(100, 100) == RED);
                REQUIRE(s.pixel(100 + W[shape][size] - 1, 100 + H[shape][size] - 1) == RED);
                REQUIRE(s.pixel(100 + W[shape][size], 100) == BACK);
                REQUIRE(s.pixel(100, 100 + H[shape][size]) == BACK);
                REQUIRE(s.pixel(99, 99) == BACK);
            }
        }
        // reserved shape: disabled
        Sprite sp;
        sp.shape = 3;
        s.oam(0, sp.entry());
        s.frame();
        REQUIRE(s.pixel(0, 0) == BACK);
    }

    SECTION("1D block layout, wrap past block 8191, flips") {
        // 16 x 16 sprite at index 8191: blocks 8191, 0 (top), 1, 2 (bottom)
        s.blockFill(8191, 1);
        s.blockFill(0, 2);
        s.blockFill(1, 3);
        s.blockFill(2, 0);
        s.blockPixel(2, 7, 7, 1);
        Sprite sp;
        sp.size = 1;
        sp.index = 8191;
        s.oam(0, sp.entry());
        s.frame();
        REQUIRE(s.pixel(0, 0) == RED);
        REQUIRE(s.pixel(8, 0) == GREEN);
        REQUIRE(s.pixel(0, 8) == BLUE);
        REQUIRE(s.pixel(8, 8) == BACK);
        REQUIRE(s.pixel(15, 15) == RED);
        sp.flip = 3;
        s.oam(0, sp.entry());
        s.frame();
        REQUIRE(s.pixel(15, 15) == RED);
        REQUIRE(s.pixel(7, 15) == GREEN);
        REQUIRE(s.pixel(15, 7) == BLUE);
        REQUIRE(s.pixel(0, 0) == RED);
        sp.flip = 1;
        s.oam(0, sp.entry());
        s.frame();
        REQUIRE(s.pixel(15, 0) == RED);
        REQUIRE(s.pixel(7, 0) == GREEN);
    }

    SECTION("signed X / Y partly off every edge") {
        s.blockFill(0, 1);
        s.blockFill(1, 1);
        s.blockFill(2, 1);
        s.blockFill(3, 1);
        Sprite sp;
        sp.size = 1;
        sp.x = -8;
        sp.y = -8;
        s.oam(0, sp.entry());
        sp.x = 632;
        sp.y = 376;
        s.oam(1, sp.entry());
        s.frame();
        REQUIRE(s.pixel(0, 0) == RED);
        REQUIRE(s.pixel(7, 7) == RED);
        REQUIRE(s.pixel(8, 0) == BACK);
        REQUIRE(s.pixel(639, 383) == RED);
        REQUIRE(s.pixel(631, 383) == BACK);
        REQUIRE((s.video.readRegister(SPRITE_STATUS, 4, s.status), s.status & SPRITE_STATUS_DRAWN_MASK) == 2);
    }

    SECTION("group order and OAM order inside a group") {
        s.blockFill(0, 1);
        s.blockFill(1, 2);
        s.blockFill(2, 3);
        Sprite a, b, c;
        a.index = 0;
        a.prio = 1;
        b.index = 1;
        b.prio = 1;
        c.index = 2;
        c.prio = 0;
        s.oam(5, a.entry());
        s.oam(9, b.entry());
        s.frame();
        REQUIRE(s.pixel(0, 0) == RED);             // lower OAM number on top
        s.oam(7, c.entry());
        s.frame();
        REQUIRE(s.pixel(0, 0) == BLUE);            // SP0 above SP1
    }
}

TEST_CASE("Video composer: affine sprites (09 3.7)", "[video][compose]") {
    Scene s;
    s.reg(VIDEO_CTRL, VIDEO_CTRL_SP_EN);
    s.spColour(1, RED);
    s.spColour(2, GREEN);
    // 16 x 16 sprite: left half red (blocks 0, 2), right half green (1, 3)
    s.blockFill(0, 1);
    s.blockFill(2, 1);
    s.blockFill(1, 2);
    s.blockFill(3, 2);
    Sprite sp;
    sp.x = 100;
    sp.y = 100;
    sp.size = 1;
    sp.affine = true;
    sp.matrix = 2;

    SECTION("identity draws the plain sprite") {
        s.matrix(true, 2, 0x100, 0, 0, 0x100);
        s.oam(0, sp.entry());
        s.frame();
        REQUIRE(s.pixel(100, 100) == RED);
        REQUIRE(s.pixel(115, 115) == GREEN);
        REQUIRE(s.pixel(116, 100) == BACK);
    }

    SECTION("180 degree rotation around the middle, double size, then flip") {
        s.matrix(true, 2, -0x100, 0, 0, -0x100);
        sp.centre = 3;
        s.oam(0, sp.entry());
        s.frame();
        // around (108, 108): sx = 8 - (x - 108) -> x = 100 is sx 16 (outside), x = 101 sx 15 green
        REQUIRE(s.pixel(101, 101) == GREEN);
        REQUIRE(s.pixel(115, 115) == RED);
        REQUIRE(s.pixel(100, 100) == BACK);
        // double size: box 32 x 32 at (100, 100), centre (116, 116)
        sp.dbl = true;
        s.oam(0, sp.entry());
        s.frame();
        REQUIRE(s.pixel(109, 109) == GREEN);           // sx = 8 + 7 = 15
        REQUIRE(s.pixel(123, 123) == RED);             // sx = 8 - 7 = 1
        REQUIRE(s.pixel(108, 108) == BACK);
        // flip H after the matrix lookup: colours swap
        sp.flip = 1;
        s.oam(0, sp.entry());
        s.frame();
        REQUIRE(s.pixel(109, 109) == RED);
        REQUIRE(s.pixel(123, 123) == GREEN);
    }

    SECTION("centre values 0-2 with a 180 degree rotation") {
        s.matrix(true, 2, -0x100, 0, 0, -0x100);
        sp.centre = 0;                                  // around (100, 100): only x = y = 100 maps inside
        s.oam(0, sp.entry());
        s.frame();
        REQUIRE(s.pixel(100, 100) == RED);
        REQUIRE(s.pixel(101, 100) == BACK);
        sp.centre = 1;                                  // top-middle: (108, 100)
        s.oam(0, sp.entry());
        s.frame();
        REQUIRE(s.pixel(101, 100) == GREEN);
        REQUIRE(s.pixel(101, 101) == BACK);
        sp.centre = 2;                                  // left-middle: (100, 108)
        s.oam(0, sp.entry());
        s.frame();
        REQUIRE(s.pixel(100, 101) == RED);
        REQUIRE(s.pixel(101, 101) == BACK);
    }
}

TEST_CASE("Video composer: sprite budget (09 3.7, decisions 57-59, 66)", "[video][compose]") {
    Scene s;
    s.reg(VIDEO_CTRL, VIDEO_CTRL_SP_EN);
    s.spColour(1, RED);
    for (u32 b = 0; b < 64; b++) {
        s.blockFill(b, 1);
    }
    // 64 x 64 sprites cost 4,096; 468 of them = 1,916,928, remaining 3,072
    Sprite big;
    big.size = 3;
    auto status = [&] { u32 v = 0; s.video.readRegister(SPRITE_STATUS, 4, v); return v; };

    SECTION("exact fit, then one pixel over") {
        for (u32 n = 0; n < 468; n++) {
            s.oam(n, big.entry());
        }
        Sprite last;            // 48 x 64 = 3,072: tall 32 x 64 + wide 16 x... use 3 sprites 32 x 32
        last.size = 2;          // 32 x 32 = 1,024
        last.x = 200;
        for (u32 n = 468; n < 471; n++) {
            s.oam(n, last.entry());
        }
        s.frame();
        REQUIRE(status() == (471u | (SPRITE_BUDGET / 32) << SPRITE_STATUS_USED_SHIFT));
        REQUIRE(s.pixel(200, 0) == RED);

        // one pixel over: 8 x 8 sprite at x = -7 costs 8
        Sprite one;
        one.x = 300;
        s.oam(470, one.entry());       // 64 instead of 1,024: fits
        Sprite extra;
        extra.size = 2;
        extra.x = 400;
        s.oam(471, extra.entry());     // 1,024 > 1,024 - 64
        s.frame();
        const u32 st = status();
        REQUIRE((st & SPRITE_STATUS_DRAWN_MASK) == 471);
        REQUIRE((st & SPRITE_STATUS_OVER) != 0);
        REQUIRE(s.pixel(400, 0) == BACK);
        REQUIRE(s.pixel(300, 0) == RED);
    }

    SECTION("front to back: an SP3 sprite is dropped before an SP0 one") {
        for (u32 n = 0; n < 469; n++) {
            Sprite e = big;
            e.prio = n == 0 ? 3 : 0;
            e.x = n == 0 ? 500 : 0;
            s.oam(n, e.entry());
        }
        s.frame();
        REQUIRE((status() & SPRITE_STATUS_DRAWN_MASK) == 468);
        REQUIRE((status() & SPRITE_STATUS_OVER) != 0);
        REQUIRE(s.pixel(500, 0) == BACK);
        REQUIRE(s.pixel(0, 0) == RED);
    }

    SECTION("affine x 2, clipping to the screen, cost 0, viewport") {
        Sprite a = big;
        a.affine = true;
        a.dbl = true;                   // 128 x 128 box x 2 = 32,768
        s.matrix(true, 0, 0x100, 0, 0, 0x100);
        s.oam(0, a.entry());
        Sprite off = big;
        off.x = -32;                    // 32 x 64 visible = 2,048
        s.oam(1, off.entry());
        Sprite gone = big;
        gone.y = -200;                  // cost 0
        s.oam(2, gone.entry());
        s.frame();
        REQUIRE(status() == (3u | ((32768 + 2048) / 32) << SPRITE_STATUS_USED_SHIFT));

        // viewport (10, 10) 20 x 20: sprite 1 box x -32..31 y 0..63 -> 20 x 20; sprite 0 -> 20 x 20 x 2
        s.reg(VIDEO_CTRL, VIDEO_CTRL_SP_EN | VIDEO_CTRL_VIEW_EN);
        s.reg(VIEW_POS, 10u << 16 | 10);
        s.reg(VIEW_SIZE, 20u << 16 | 20);
        s.frame();
        REQUIRE(status() == (3u | ((800 + 400) / 32) << SPRITE_STATUS_USED_SHIFT));
    }

    SECTION("sprites off: SPRITE_STATUS 0") {
        s.oam(0, big.entry());
        s.frame();
        REQUIRE(status() != 0);
        s.reg(VIDEO_CTRL, VIDEO_CTRL_GP_EN);
        s.frame();
        REQUIRE(status() == 0);
    }
}

TEST_CASE("Video composer: blending (09 3.9)", "[video][compose]") {
    Scene s;
    s.reg(VIDEO_CTRL, VIDEO_CTRL_SP_EN);
    s.reg(VIDEO_BACKDROP, 0x8410);          // R 16, G 32, B 16
    s.blockFill(0, 1);
    s.blockPixel(0, 0, 0, 0);               // one transparent pixel
    s.spPal(0, 1, 0x8410);
    Sprite sp;
    sp.blend = 1;
    struct C { u32 mode; u16 src, dst, out; };
    const C cases[] = {
        { BLEND_NORMAL,  0x1234, 0x8410, 0x1234 },
        { BLEND_ALPHA25, 0xFFFF, 0x0000, static_cast<u16>(7 << 11 | 15 << 5 | 7) },
        { BLEND_ALPHA50, 0xFFFF, 0x0000, static_cast<u16>(15 << 11 | 31 << 5 | 15) },
        { BLEND_ALPHA75, 0xFFFF, 0x0000, static_cast<u16>(23 << 11 | 47 << 5 | 23) },
        { BLEND_ADD,     0xFFFF, 0x8410, 0xFFFF },
        { BLEND_ADD,     0x0821, 0xF7DE, 0xFFFF },          // each channel max - 1 + 1, no spill
        { BLEND_ADD,     0x0821, 0xFFFF, 0xFFFF },          // saturates per channel
        { BLEND_SUB,     0xFFFF, 0x8410, 0x0000 },
        { BLEND_SUB,     0x0821, 0x0000, 0x0000 },          // no borrow across channels
        { BLEND_SUB,     0x0821, 0xFFFF, 0xF7DE },
        { 6,             0x1234, 0x8410, 0x1234 },
        { 7,             0x1234, 0x8410, 0x1234 },
    };
    for (const C& c : cases) {
        CAPTURE(c.mode, c.src, c.dst);
        s.reg(VIDEO_BACKDROP, c.dst);
        s.spPal(0, 1, c.src);
        sp.blend = 1 | c.mode << 1;
        s.oam(0, sp.entry());
        s.frame();
        REQUIRE(s.pixel(1, 0) == c.out);
        REQUIRE(s.pixel(0, 0) == c.dst);    // transparent: unblended
    }

    SECTION("enable bit off = normal; BG blending") {
        sp.blend = BLEND_ADD << 1;
        s.reg(VIDEO_BACKDROP, 0x0001);
        s.spPal(0, 1, 0x0001);
        s.oam(0, sp.entry());
        s.frame();
        REQUIRE(s.pixel(1, 0) == 0x0001);

        s.reg(VIDEO_CTRL, 0);
        s.simpleBg(0, 0x0001, 1, BG_CTRL_BLEND_EN | BLEND_ADD << BG_CTRL_BLEND_SHIFT);
        s.mapEntry(0, 0, 0, Scene::entry(1));
        s.frame();
        REQUIRE(s.pixel(0, 0) == 0x0002);
        REQUIRE(s.pixel(16, 0) == 0x0001);
    }
}

TEST_CASE("Video composer: text layer (09 3.10)", "[video][compose]") {
    Scene s;
    auto cell = [&](u32 cols, u32 row, u32 col, u16 v) { s.mem.write16(VRAM_TEXT + (row * cols + col) * 2, v); };

    SECTION("4bpp 8x8 glyphs, palette, grid, first row wrap, inverse") {
        s.reg(TEXT_CTRL, TEXT_CTRL_EN | 1u << TEXT_CTRL_FONT_SHIFT);
        const u32 glyph = VRAM_FONTS + 0x1'0000 + 'A' * 32;
        s.mem.write8(glyph, 0x21);                  // (0, 0) = 1, (1, 0) = 2
        s.fontPal(0, 3, 1, RED);
        s.fontPal(0, 3, 2, GREEN);
        s.fontPal(0, 3, 15, BLUE);
        s.fontPal(0, 3, 13, WHITE);
        cell(80, 0, 0, static_cast<u16>('A' | 3 << TEXT_CELL_PAL_SHIFT));
        cell(80, 47, 79, static_cast<u16>('A' | 3 << TEXT_CELL_PAL_SHIFT));
        s.frame();
        REQUIRE(s.pixel(0, 0) == RED);
        REQUIRE(s.pixel(1, 0) == GREEN);
        REQUIRE(s.pixel(2, 0) == BACK);
        REQUIRE(s.pixel(632, 376) == RED);
        // first row 47 + 48: buffer row 47 at the top
        s.reg(TEXT_FIRST_ROW, 95);
        s.frame();
        REQUIRE(s.pixel(632, 0) == RED);
        REQUIRE(s.pixel(0, 8) == RED);
        // inverse: 15 - v; value 0 becomes 15 (opaque)
        s.reg(TEXT_FIRST_ROW, 0);
        cell(80, 0, 0, static_cast<u16>('A' | 3 << TEXT_CELL_PAL_SHIFT | TEXT_CELL_INVERSE));
        s.frame();
        REQUIRE(s.pixel(0, 0) == 0);                // 14: palette entry 14 is 0
        REQUIRE(s.pixel(1, 0) == WHITE);
        REQUIRE(s.pixel(2, 0) == BLUE);
    }

    SECTION("8bpp 16x16 glyphs in blocks, grid in mode 1") {
        s.reg(VIDEO_MODE, 1);
        s.reg(TEXT_CTRL, TEXT_CTRL_EN | TEXT_CTRL_DEPTH | TEXT_CTRL_SIZE_16 << TEXT_CTRL_SIZE_SHIFT);
        const u32 glyph = VRAM_FONTS + 7 * 256;
        s.mem.write8(glyph + 64 + 3 * 8 + 2, 200);  // block 1 (top-right), pixel (2, 3) -> glyph (10, 3)
        s.fontPal(1, 0, 200, GREEN);
        cell(20, 11, 19, 7);                         // 320 / 16 = 20 columns, 12 rows
        s.frame();
        REQUIRE(s.pixel(19 * 16 + 10, 11 * 16 + 3) == GREEN);
        REQUIRE(s.pixel(19 * 16 + 9, 11 * 16 + 3) == BACK);
    }

    SECTION("reserved glyph size draws 8x8") {
        s.reg(TEXT_CTRL, TEXT_CTRL_EN | 3u << TEXT_CTRL_SIZE_SHIFT);
        s.mem.write8(VRAM_FONTS + 'B' * 32, 0x01);
        s.fontPal(0, 0, 1, RED);
        cell(80, 1, 1, 'B');
        s.frame();
        REQUIRE(s.pixel(8, 8) == RED);
    }

    SECTION("blink at frame counts 0, 31, 32, 63, 64") {
        s.reg(TEXT_CTRL, TEXT_CTRL_EN);
        s.mem.write8(VRAM_FONTS + 'B' * 32, 0x01);
        s.fontPal(0, 0, 1, RED);
        cell(80, 0, 0, static_cast<u16>('B' | TEXT_CELL_BLINK));
        for (u32 f = 0; f <= 64; f++) {
            s.frame();                              // composed with counter f
            if (f == 0 || f == 31 || f == 64) {
                REQUIRE(s.pixel(0, 0) == RED);
            }
            if (f == 32 || f == 63) {
                REQUIRE(s.pixel(0, 0) == BACK);
            }
        }
    }

    SECTION("both places") {
        s.reg(VIDEO_CTRL, VIDEO_CTRL_SP_EN);
        s.blockFill(0, 1);
        s.spColour(1, GREEN);
        Sprite sp;
        sp.prio = 3;
        s.oam(0, sp.entry());
        s.mem.write8(VRAM_FONTS + 'B' * 32, 0x01);
        s.fontPal(0, 0, 1, RED);
        cell(80, 0, 0, 'B');
        s.reg(TEXT_CTRL, TEXT_CTRL_EN);
        s.frame();
        REQUIRE(s.pixel(0, 0) == GREEN);            // above BG0 and GP, under every sprite
        s.reg(TEXT_CTRL, TEXT_CTRL_EN | TEXT_CTRL_PLACE);
        s.frame();
        REQUIRE(s.pixel(0, 0) == RED);
    }
}

TEST_CASE("Video composer: viewport (decision 50)", "[video][compose]") {
    Scene s;
    s.reg(VIDEO_CTRL, VIDEO_CTRL_GP_EN);
    fillWords(s.mem, VRAM_GP, 640 * 384 * 2, RED);
    s.reg(VIEW_POS, static_cast<u32>(static_cast<u16>(-10)) << 16 | 20);
    s.reg(VIEW_SIZE, 30u << 16 | 5);

    s.frame();
    REQUIRE(s.pixel(0, 0) == RED);                  // off: every pixel

    s.reg(VIDEO_CTRL, VIDEO_CTRL_GP_EN | VIDEO_CTRL_VIEW_EN);
    s.frame();
    REQUIRE(s.pixel(0, 20) == RED);                 // partly off screen: x -10..19, y 20..24
    REQUIRE(s.pixel(19, 24) == RED);
    REQUIRE(s.pixel(20, 20) == BACK);
    REQUIRE(s.pixel(0, 25) == BACK);
    REQUIRE(s.pixel(0, 19) == BACK);

    s.reg(VIEW_SIZE, 0u << 16 | 5);                 // width 0: backdrop only
    s.frame();
    REQUIRE(s.pixel(0, 20) == BACK);
}

TEST_CASE("Video composer: raster table (09 3.4, decisions 51-54, 65, 66)", "[video][compose]") {
    Scene s;
    u32 next = 0;
    auto entry = [&](u32 line, u32 target, u32 value) {
        s.mem.write32(VRAM_RASTER + next * 8, line | target << 16);
        s.mem.write32(VRAM_RASTER + next * 8 + 4, value);
        next++;
    };
    auto end = [&] { entry(RASTER_END, 0, 0); };
    const u32 REG = 0, MAT = 1u << 14, PAL = 2u << 14;
    s.reg(RASTER_CTRL, RASTER_CTRL_EN);
    s.simpleBg(0, RED, 1);
    for (u32 tx = 0; tx < 64; tx++) {
        for (u32 ty = 0; ty < 32; ty++) {
            s.mapEntry(0, tx, ty, Scene::entry(tx == 0 ? 1 : 0));
        }
    }

    SECTION("per-line scroll, same-line entries in order, next frame clean, CPU values") {
        const u32 dx = REG | (BG_GROUP_BASE + BG_DX) / 4;
        entry(10, dx, static_cast<u32>(-(100 << 16)));
        entry(20, dx, static_cast<u32>(-(200 << 16)));
        entry(20, dx, static_cast<u32>(-(300 << 16)));
        end();
        s.frame();
        REQUIRE(s.pixel(0, 9) == RED);
        REQUIRE(s.pixel(100, 10) == RED);
        REQUIRE(s.pixel(0, 10) == BACK);
        REQUIRE(s.pixel(300, 20) == RED);
        REQUIRE(s.pixel(300, 383) == RED);
        u32 v = 1;
        REQUIRE(s.video.readRegister(BG_GROUP_BASE + BG_DX, 4, v));
        REQUIRE(v == 0);
        s.reg(RASTER_CTRL, 0);
        s.frame();
        REQUIRE(s.pixel(0, 383) == RED);
    }

    SECTION("per-line palette word and matrix per line") {
        entry(5, PAL | (VRAM_BG_PAL - VRAM_SPRITE_PAL) / 4, static_cast<u32>(GREEN) << 16);  // palette 0 entry 1
        entry(8, MAT | 0, 0x0000'0100);             // BG matrix 0: pa = 1, pb = 0
        entry(8, MAT | 1, 0x0100'0000);             // pc = 0, pd = 1
        end();
        s.bg(0, BG_CTRL, BG_CTRL_EN | BG_CTRL_AFFINE | BG_CTRL_CLIP);      // zero matrix: everything is map (0, 0)
        s.frame();
        REQUIRE(s.pixel(300, 0) == RED);
        REQUIRE(s.pixel(300, 5) == GREEN);
        REQUIRE(s.pixel(300, 8) == BACK);           // identity from line 8
        REQUIRE(s.pixel(3, 8) == GREEN);
        REQUIRE(s.mem.read16(VRAM_BG_PAL + 2) == RED);
    }

    SECTION("end markers and skipped targets") {
        const u32 back = REG | VIDEO_BACKDROP / 4;
        entry(4, back, GREEN);
        entry(3, back, BLUE);                       // out of order: ends the table
        entry(6, back, WHITE);
        s.frame();
        REQUIRE(s.pixel(100, 4) == GREEN);
        REQUIRE(s.pixel(100, 6) == GREEN);

        next = 0;
        entry(4, back, GREEN);
        entry(384, back, BLUE);                     // past the mode
        entry(390, back, WHITE);
        s.frame();
        REQUIRE(s.pixel(100, 383) == GREEN);

        next = 0;
        entry(0, REG | VIDEO_MODE / 4, 1);
        entry(0, REG | RASTER_CTRL / 4, 0);
        entry(0, REG | 0x034 / 4, 1);
        entry(0, (3u << 14) | 0, 1);
        entry(0, PAL | 8320, 1);
        entry(0, MAT | 256, 1);
        entry(1, back, BLUE);
        end();
        s.frame();
        REQUIRE(s.video.width() == 640);
        REQUIRE(s.pixel(100, 0) == BACK);
        REQUIRE(s.pixel(100, 1) == BLUE);
    }

    SECTION("a VIDEO_CTRL entry keeps DB / FB_SEL; viewport through the table") {
        s.reg(VIDEO_CTRL, VIDEO_CTRL_DB);
        entry(2, REG | VIDEO_CTRL / 4, VIDEO_CTRL_VIEW_EN | VIDEO_CTRL_FB_SEL);
        end();
        s.reg(VIEW_POS, 0);
        s.reg(VIEW_SIZE, 640u << 16 | 3);
        s.frame();
        REQUIRE(s.video.frontBuffer() == VRAM_FB_B);
        REQUIRE(s.pixel(0, 1) == RED);
        REQUIRE(s.pixel(0, 2) == RED);
        REQUIRE(s.pixel(0, 3) == BACK);
        s.frame();
        REQUIRE(s.video.frontBuffer() == VRAM_FB_A);
    }

    SECTION("the budget ignores raster changes") {
        s.reg(VIDEO_CTRL, VIDEO_CTRL_SP_EN);
        Sprite sp;
        s.oam(0, sp.entry());
        entry(0, REG | VIDEO_CTRL / 4, VIDEO_CTRL_SP_EN | VIDEO_CTRL_VIEW_EN);   // view size 0
        end();
        s.frame();
        u32 st = 0;
        s.video.readRegister(SPRITE_STATUS, 4, st);
        REQUIRE(st == (1u | (64 / 32) << SPRITE_STATUS_USED_SHIFT));
    }
}
