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
 * @brief	Tests - helpers to build small video scenes in VRAM (09 section 5)
 */
#pragma once

#include "core/memory/memory.h"
#include "core/video/video.h"

namespace vc
{

/// fill size bytes at addr with a 16-bit value
inline void fillWords(Memory& mem, u32 addr, u32 size, u16 value)
{
    for (u32 i = 0; i < size; i += 2) {
        mem.write16(addr + i, value);
    }
}

/// a Memory and a Video chip, with helpers to write registers, VRAM content and read pixels
struct VideoScene
{
    Memory mem;
    Video video;
    u32 status = 0;

    void reg(u32 offset, u32 value) { REQUIRE(video.writeRegister(offset, 4, value)); }
    void bg(u32 n, u32 reg_offset, u32 value) { reg(BG_GROUP_BASE + n * BG_GROUP_SIZE + reg_offset, value); }

    /// compose one frame; returns the shown buffer
    u32 frame()
    {
        video.vblank(mem);
        return video.frontBuffer();
    }

    /// pixel (x, y) of the shown picture
    u16 pixel(u32 x, u32 y) const { return mem.read16(video.frontBuffer() + (y * video.width() + x) * 2); }

    //----- VRAM content

    void gpPixel(u32 x, u32 y, u16 c, u32 w = 640) { mem.write16(VRAM_GP + (y * w + x) * 2, c); }

    /// colour i of a BG palette (256 palettes of 16)
    void bgPal(u32 pal, u32 i, u16 c) { mem.write16(VRAM_BG_PAL + (pal * 16 + i) * 2, c); }
    /// colour i of a sprite palette (32 palettes of 256)
    void spPal(u32 pal, u32 i, u16 c) { mem.write16(VRAM_SPRITE_PAL + (pal * 256 + i) * 2, c); }
    /// colour i of a font palette: depth 0 = 16 palettes of 16, depth 1 = 16 palettes of 256 after them
    void fontPal(u32 depth, u32 pal, u32 i, u16 c)
    {
        mem.write16(VRAM_FONT_PAL + (depth ? 512 + (pal * 256 + i) * 2 : (pal * 16 + i) * 2), c);
    }

    /// set pixel (px, py) of global BG tile t (16x16 4bpp, left pixel in the low nibble)
    void tilePixel(u32 t, u32 px, u32 py, u32 v)
    {
        const u32 addr = VRAM_BG_TILES + t * 128 + py * 8 + px / 2;
        u8 b = mem.read8(addr);
        b = (px & 1) ? static_cast<u8>((b & 0x0F) | (v << 4)) : static_cast<u8>((b & 0xF0) | v);
        mem.write8(addr, b);
    }
    /// fill a whole BG tile with value v
    void tileFill(u32 t, u32 v)
    {
        for (u32 i = 0; i < 128; i++) {
            mem.write8(VRAM_BG_TILES + t * 128 + i, static_cast<u8>(v | (v << 4)));
        }
    }

    /// map entry (tx, ty) of map m (64 x 32 entries of 4 bytes)
    void mapEntry(u32 m, u32 tx, u32 ty, u32 entry) { mem.write32(VRAM_BG_MAPS + m * 0x2000 + (ty * 64 + tx) * 4, entry); }
    static u32 entry(u32 tile, u32 sheet = 0, u32 pal = 0, u32 flip = 0, u32 prio = 0)
    {
        return tile | sheet << MAP_SHEET_SHIFT | flip << MAP_FLIP_SHIFT | pal << MAP_PAL_SHIFT | prio << MAP_PRIO_SHIFT;
    }

    /// sprite block b (8x8 8bpp, 64 bytes)
    void blockPixel(u32 b, u32 px, u32 py, u8 v) { mem.write8(VRAM_SPRITES + (b % 8192) * 64 + py * 8 + px, v); }
    void blockFill(u32 b, u8 v)
    {
        for (u32 i = 0; i < 64; i++) {
            mem.write8(VRAM_SPRITES + (b % 8192) * 64 + i, v);
        }
    }

    /// OAM entry n, from its two words
    void oam(u32 n, u64 e)
    {
        mem.write32(VRAM_OAM + n * 8, static_cast<u32>(e));
        mem.write32(VRAM_OAM + n * 8 + 4, static_cast<u32>(e >> 32));
    }

    /// matrix n of the BG table (sprite = false) or the sprite table
    void matrix(bool sprite, u32 n, i16 pa, i16 pb, i16 pc, i16 pd)
    {
        const u32 a = VRAM_AFFINE + (sprite ? 512 : 0) + n * 8;
        mem.write16(a, static_cast<u16>(pa));
        mem.write16(a + 2, static_cast<u16>(pb));
        mem.write16(a + 4, static_cast<u16>(pc));
        mem.write16(a + 6, static_cast<u16>(pd));
    }
};

/// OAM entry builder (09 decision 31)
struct Sprite
{
    i32 x = 0, y = 0;
    u32 prio = 0, size = 0, shape = 0, pal = 0, flip = 0;
    u32 index = 0;
    bool enable = true;
    u32 blend = 0;                  //< enable bit + mode << 1
    bool affine = false;
    u32 matrix = 0;
    bool dbl = false;
    u32 centre = 0;

    u64 entry() const
    {
        u64 e = 0;
        e |= static_cast<u64>(static_cast<u32>(x) & OAM_X_MASK) << OAM_X_SHIFT;
        e |= static_cast<u64>(static_cast<u32>(y) & OAM_Y_MASK) << OAM_Y_SHIFT;
        e |= enable ? OAM_ENABLE : 0;
        e |= static_cast<u64>(flip) << OAM_FLIP_SHIFT;
        e |= static_cast<u64>(prio) << OAM_PRIO_SHIFT;
        e |= static_cast<u64>(size) << OAM_SIZE_SHIFT;
        e |= static_cast<u64>(shape) << OAM_SHAPE_SHIFT;
        e |= static_cast<u64>(pal) << OAM_PAL_SHIFT;
        e |= static_cast<u64>(blend) << OAM_BLEND_SHIFT;
        e |= static_cast<u64>((affine ? 1 : 0) | matrix << 1 | (dbl ? 1u << 7 : 0)) << OAM_AFFINE_SHIFT;
        e |= static_cast<u64>(index) << OAM_INDEX_SHIFT;
        e |= static_cast<u64>(centre) << OAM_CENTRE_SHIFT;
        return e;
    }
};

} // namespace vc
