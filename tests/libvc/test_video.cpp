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

#include "core/memory.h"
#include "core/video.h"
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
