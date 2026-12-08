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
 * @brief	Virtual Console - Video chip: the composer (09 3.1, 3.4, 3.6-3.10)
 *
 * The picture is composed line by line into a line buffer (decision 51). Every
 * input is read at the start of the composition (decision 33); the raster table
 * changes a copy of the registers, matrices and palettes, thrown away at the end
 * (decision 54).
 */
// standard library headers
#include <algorithm>
#include <array>
#include <vector>

// program-specific headers
#include "core/video/video.h"
#include "core/memory/memory.h"


namespace vc {

namespace
{

constexpr u32 word(u32 offset) { return offset / 4; }
constexpr u32 bgWord(u32 n, u32 reg) { return word(BG_GROUP_BASE + n * BG_GROUP_SIZE + reg); }

// palette zone in RGB565 entries: sprite palettes, BG palettes, font palettes (09 3.4)
constexpr u32 PAL_WORDS = (VRAM_FONT_PAL + VRAM_FONT_PAL_SIZE - VRAM_SPRITE_PAL) / 4;   // 8,320
constexpr u32 PAL_SPRITE = 0;
constexpr u32 PAL_BG = VRAM_SPRITE_PAL_SIZE / 2;
constexpr u32 PAL_FONT4 = (VRAM_SPRITE_PAL_SIZE + VRAM_BG_PAL_SIZE) / 2;
constexpr u32 PAL_FONT8 = PAL_FONT4 + 16 * 16;
constexpr u32 AFFINE_WORDS = VRAM_AFFINE_SIZE / 4;                                     // 256
constexpr u32 RASTER_ENTRIES = VRAM_RASTER_SIZE / 8;                                   // 4,096
constexpr u32 OAM_ENTRIES = VRAM_OAM_SIZE / OAM_ENTRY_SIZE;                            // 2,048
constexpr u32 SPRITE_BLOCKS = VRAM_SPRITES_SIZE / 64;                                  // 8,192
constexpr u32 MAP_BYTES = 64 * 32 * 4;
constexpr u32 FONT_BYTES = VRAM_FONTS_SIZE / 4;

// maps of a BG layout, columns x rows (decision 19); 6-7 reserved = 0
constexpr u32 LAYOUT_COLS[8] = { 1, 2, 1, 2, 4, 1, 1, 1 };
constexpr u32 LAYOUT_ROWS[8] = { 1, 1, 2, 2, 1, 4, 1, 1 };

// sprite sizes [shape][size] (09 3.7)
constexpr u32 SPRITE_W[3][4] = { { 8, 16, 32, 64 }, { 16, 32, 32, 64 }, { 8, 8, 16, 32 } };
constexpr u32 SPRITE_H[3][4] = { { 8, 16, 32, 64 }, { 8, 8, 16, 32 }, { 16, 32, 32, 64 } };

constexpr i32 signExtend(u32 value, u32 bits)
{
    const u32 m = 1u << (bits - 1);
    value &= (1u << bits) - 1;
    return static_cast<i32>((value ^ m) - m);
}

constexpr i32 posMod(i64 v, i64 m)
{
    const i64 r = v % m;
    return static_cast<i32>(r < 0 ? r + m : r);
}

// per channel blending (09 3.9); mode 6, 7 = normal
u16 blend(u16 cs, u16 cd, u32 mode)
{
    if (mode == BLEND_NORMAL || mode > BLEND_SUB) {
        return cs;
    }
    const i32 s[3] = { cs >> 11, (cs >> 5) & 0x3F, cs & 0x1F };
    const i32 d[3] = { cd >> 11, (cd >> 5) & 0x3F, cd & 0x1F };
    const i32 cmax[3] = { 31, 63, 31 };
    i32 r[3];
    for (int i = 0; i < 3; i++) {
        switch (mode) {
            case BLEND_ALPHA25: r[i] = (s[i] + 3 * d[i]) >> 2; break;
            case BLEND_ALPHA50: r[i] = (s[i] + d[i]) >> 1; break;
            case BLEND_ALPHA75: r[i] = (3 * s[i] + d[i]) >> 2; break;
            case BLEND_ADD:     r[i] = std::min(d[i] + s[i], cmax[i]); break;
            default:            r[i] = std::max(d[i] - s[i], 0); break;      // BLEND_SUB
        }
    }
    return static_cast<u16>(r[0] << 11 | r[1] << 5 | r[2]);
}

// a selected sprite, decoded from its OAM entry at the start of the composition
struct SpriteEntry
{
    i32 x, y;                   //< top-left corner of the box
    u32 w, h;                   //< sprite size
    u32 bw, bh;                 //< box size (2W x 2H with affine double size)
    u32 flip, pal, index;
    bool blend_en;
    u32 blend_mode;
    bool affine;
    u32 matrix;
    u32 centre;
};

class Composer
{
public:
    Composer(Memory& mem, const VideoRegs& regs, u32 mode, u32 frame_counter) :
        mem_(mem), cpu_regs_(regs), regs_(regs), frame_(frame_counter)
    {
        const VideoSize size = videoModeSize(mode);
        width_ = size.width;
        height_ = size.height;

        // copies the raster table may change (decision 54)
        for (u32 i = 0; i < PAL_WORDS; i++) {
            pal_[i] = mem_.read32(VRAM_SPRITE_PAL + i * 4);
        }
        for (u32 i = 0; i < AFFINE_WORDS; i++) {
            affine_[i] = mem_.read32(VRAM_AFFINE + i * 4);
        }
        line_.resize(width_);
        for (auto& bl : bg_line_) {
            bl.resize(width_);
        }
    }

    u32 run(u32 target)
    {
        const u32 status = selectSprites();
        const bool raster = (cpu_regs_[word(RASTER_CTRL)] & RASTER_CTRL_EN) != 0;
        raster_next_ = 0;
        raster_last_line_ = 0;
        raster_done_ = !raster;

        auto out = mem_.memview<u16>(target, width_ * height_);
        for (u32 y = 0; y < height_; y++) {
            applyRaster(y);
            composeLine(y);
            std::copy(line_.begin(), line_.end(), out.begin() + y * width_);
        }
        return status;
    }

private:
    Memory& mem_;
    const VideoRegs& cpu_regs_;
    VideoRegs regs_;                                //< the CPU's values, changed by the raster table
    u32 frame_;
    u32 width_ = 0, height_ = 0;
    std::array<u32, PAL_WORDS> pal_ = {};
    std::array<u32, AFFINE_WORDS> affine_ = {};
    std::vector<u16> line_;

    struct BgPixel { u16 colour; u8 prio; bool opaque; };
    std::array<std::vector<BgPixel>, 4> bg_line_;
    std::array<std::vector<SpriteEntry>, 4> sprites_;   //< selected sprites of each group, in drawing order

    // window of the current line: [x0, x1), empty when the line is outside
    u32 x0_ = 0, x1_ = 0;

    u32 raster_next_ = 0;
    u32 raster_last_line_ = 0;
    bool raster_done_ = true;

    //----- palettes and matrices

    u16 colour(u32 index) const
    {
        const u32 w = pal_[index / 2];
        return static_cast<u16>((index & 1) ? w >> 16 : w);
    }

    void matrix(bool sprite, u32 n, i64 m[4]) const
    {
        const u32 base = (sprite ? AFFINE_WORDS / 2 : 0) + (n & 63) * 2;
        m[0] = static_cast<i16>(affine_[base] & 0xFFFF);
        m[1] = static_cast<i16>(affine_[base] >> 16);
        m[2] = static_cast<i16>(affine_[base + 1] & 0xFFFF);
        m[3] = static_cast<i16>(affine_[base + 1] >> 16);
    }

    //----- viewport (decision 50)

    // the window clipped to the screen, from a set of registers; false when empty
    bool window(const VideoRegs& r, i32& wx0, i32& wy0, i32& wx1, i32& wy1) const
    {
        wx0 = 0;
        wy0 = 0;
        wx1 = static_cast<i32>(width_);
        wy1 = static_cast<i32>(height_);
        if ((r[word(VIDEO_CTRL)] & VIDEO_CTRL_VIEW_EN) == 0) {
            return true;
        }
        const u32 pos = r[word(VIEW_POS)];
        const u32 size = r[word(VIEW_SIZE)];
        const i32 vx = signExtend(pos >> 16, 16);
        const i32 vy = signExtend(pos & 0xFFFF, 16);
        wx0 = std::max(vx, 0);
        wy0 = std::max(vy, 0);
        wx1 = std::min(vx + static_cast<i32>(size >> 16), static_cast<i32>(width_));
        wy1 = std::min(vy + static_cast<i32>(size & 0xFFFF), static_cast<i32>(height_));
        return wx0 < wx1 && wy0 < wy1;
    }

    //----- raster table (09 3.4, decisions 51-54, 65)

    void applyRaster(u32 y)
    {
        while (!raster_done_ && raster_next_ < RASTER_ENTRIES) {
            const u32 w0 = mem_.read32(VRAM_RASTER + raster_next_ * 8);
            const u32 line = w0 & 0xFFFF;
            if (line == RASTER_END || line >= height_ || line < raster_last_line_) {
                raster_done_ = true;
                return;
            }
            if (line > y) {
                return;
            }
            rasterWrite(w0 >> 16, mem_.read32(VRAM_RASTER + raster_next_ * 8 + 4));
            raster_last_line_ = line;
            raster_next_++;
        }
        raster_done_ = true;
    }

    void rasterWrite(u32 target, u32 value)
    {
        const u32 index = target & 0x3FFF;
        switch (target >> 14) {
            case 0:     // video register
            {
                if (index >= VIDEO_REG_WORDS || index == word(VIDEO_MODE) || index == word(RASTER_CTRL)) {
                    return;
                }
                const u32 mask = videoWriteMask(index);
                if (mask == 0) {
                    return;
                }
                if (index == word(VIDEO_CTRL)) {
                    const u32 keep = VIDEO_CTRL_DB | VIDEO_CTRL_FB_SEL;
                    regs_[index] = (value & mask & ~keep) | (regs_[index] & keep);
                } else {
                    regs_[index] = value & mask;
                }
                return;
            }
            case 1:     // matrix tables
                if (index < AFFINE_WORDS) {
                    affine_[index] = value;
                }
                return;
            case 2:     // palettes
                if (index < PAL_WORDS) {
                    pal_[index] = value;
                }
                return;
            default:    // reserved
                return;
        }
    }

    //----- sprite selection (09 3.7, decisions 57-59, 66)

    u32 selectSprites()
    {
        for (auto& g : sprites_) {
            g.clear();
        }
        if ((cpu_regs_[word(VIDEO_CTRL)] & VIDEO_CTRL_SP_EN) == 0) {
            return 0;
        }

        i32 wx0, wy0, wx1, wy1;
        const bool visible = window(cpu_regs_, wx0, wy0, wx1, wy1);

        u32 remaining = SPRITE_BUDGET;
        u32 drawn = 0;
        bool over = false;
        for (u32 group = 0; group < 4 && !over; group++) {
            for (u32 n = 0; n < OAM_ENTRIES; n++) {
                const u32 lo = mem_.read32(VRAM_OAM + n * OAM_ENTRY_SIZE);
                const u32 hi = mem_.read32(VRAM_OAM + n * OAM_ENTRY_SIZE + 4);
                const u64 e = static_cast<u64>(hi) << 32 | lo;
                if ((lo & OAM_ENABLE) == 0 || ((e >> OAM_PRIO_SHIFT) & OAM_PRIO_MASK) != group) {
                    continue;
                }
                const u32 shape = (e >> OAM_SHAPE_SHIFT) & OAM_SHAPE_MASK;
                if (shape == 3) {
                    continue;                       // reserved shape: disabled entry
                }
                SpriteEntry s = decode(e, shape);

                // cost: the box clipped to the screen and the viewport, x 2 when affine
                u64 cost = 0;
                if (visible) {
                    const i64 cw = std::min<i64>(i64{s.x} + s.bw, wx1) - std::max<i64>(s.x, wx0);
                    const i64 ch = std::min<i64>(i64{s.y} + s.bh, wy1) - std::max<i64>(s.y, wy0);
                    if (cw > 0 && ch > 0) {
                        cost = static_cast<u64>(cw * ch) * (s.affine ? 2 : 1);
                    }
                }
                if (cost > remaining) {
                    over = true;
                    break;
                }
                remaining -= static_cast<u32>(cost);
                drawn++;
                sprites_[group].push_back(s);
            }
        }

        // inside a group the higher OAM number is drawn first (decision 31)
        for (auto& g : sprites_) {
            std::reverse(g.begin(), g.end());
        }
        const u32 used = (SPRITE_BUDGET - remaining) / 32;
        return (drawn & SPRITE_STATUS_DRAWN_MASK) | (over ? SPRITE_STATUS_OVER : 0) | used << SPRITE_STATUS_USED_SHIFT;
    }

    static SpriteEntry decode(u64 e, u32 shape)
    {
        SpriteEntry s{};
        const u32 size = (e >> OAM_SIZE_SHIFT) & OAM_SIZE_MASK;
        const u32 aff = (e >> OAM_AFFINE_SHIFT) & OAM_AFFINE_MASK;
        const u32 bl = (e >> OAM_BLEND_SHIFT) & OAM_BLEND_MASK;
        s.x = signExtend(static_cast<u32>(e >> OAM_X_SHIFT) & OAM_X_MASK, 11);
        s.y = signExtend(static_cast<u32>(e >> OAM_Y_SHIFT) & OAM_Y_MASK, 10);
        s.w = SPRITE_W[shape][size];
        s.h = SPRITE_H[shape][size];
        s.flip = (e >> OAM_FLIP_SHIFT) & OAM_FLIP_MASK;
        s.pal = (e >> OAM_PAL_SHIFT) & OAM_PAL_MASK;
        s.index = (e >> OAM_INDEX_SHIFT) & OAM_INDEX_MASK;
        s.blend_en = (bl & 1) != 0;
        s.blend_mode = bl >> 1;
        s.affine = (aff & 1) != 0;
        s.matrix = (aff >> 1) & 63;
        const bool dbl = s.affine && (aff & 0x80) != 0;
        s.bw = dbl ? 2 * s.w : s.w;
        s.bh = dbl ? 2 * s.h : s.h;
        s.centre = (e >> OAM_CENTRE_SHIFT) & OAM_CENTRE_MASK;
        return s;
    }

    //----- one line (09 3.1)

    void composeLine(u32 y)
    {
        const u16 backdrop = static_cast<u16>(regs_[word(VIDEO_BACKDROP)]);
        std::fill(line_.begin(), line_.end(), backdrop);

        i32 wx0, wy0, wx1, wy1;
        if (!window(regs_, wx0, wy0, wx1, wy1) || static_cast<i32>(y) < wy0 || static_cast<i32>(y) >= wy1) {
            return;                                 // outside the viewport: backdrop only
        }
        x0_ = static_cast<u32>(wx0);
        x1_ = static_cast<u32>(wx1);

        const u32 ctrl = regs_[word(VIDEO_CTRL)];
        bool bg_on[4];
        for (u32 n = 0; n < 4; n++) {
            bg_on[n] = (regs_[bgWord(n, BG_CTRL)] & BG_CTRL_EN) != 0;
            if (bg_on[n]) {
                bgFetchLine(n, y);
            }
        }

        // pass 2: BG3 -> BG0, priority 0 tiles, with GP at GP_POS (decision 9)
        u32 gp_pos = (ctrl >> VIDEO_CTRL_GP_POS_SHIFT) & VIDEO_CTRL_GP_POS_MASK;
        if (gp_pos > 4) {
            gp_pos = 0;                             // reserved value = 0 (decision 62)
        }
        const bool gp_on = (ctrl & VIDEO_CTRL_GP_EN) != 0;
        for (u32 k = 0; k <= 4; k++) {
            if (gp_on && gp_pos == k) {
                drawGp(y);
            }
            if (k < 4 && bg_on[3 - k]) {
                drawBg(3 - k, 0);
            }
        }

        const u32 text = regs_[word(TEXT_CTRL)];
        const bool text_on = (text & TEXT_CTRL_EN) != 0;
        if (text_on && (text & TEXT_CTRL_PLACE) == 0) {
            drawText(y);
        }

        // passes 3-9: SP3, tiles 1, SP2, tiles 2, SP1, tiles 3, SP0
        const bool sp_on = (ctrl & VIDEO_CTRL_SP_EN) != 0;
        for (u32 group = 3; ; group--) {
            if (sp_on) {
                drawSprites(group, y);
            }
            if (group == 0) {
                break;
            }
            const u32 prio = 4 - group;
            for (u32 n = 4; n-- > 0; ) {
                if (bg_on[n]) {
                    drawBg(n, prio);
                }
            }
        }

        if (text_on && (text & TEXT_CTRL_PLACE) != 0) {
            drawText(y);
        }
    }

    //----- GP (decisions 8-10)

    void drawGp(u32 y)
    {
        const u16 key = static_cast<u16>(regs_[word(GP_KEY)]);
        const u32 row = VRAM_GP + y * width_ * 2;
        for (u32 x = x0_; x < x1_; x++) {
            const u16 c = mem_.read16(row + x * 2);
            if (c != key) {
                line_[x] = c;
            }
        }
    }

    //----- backgrounds (09 3.6)

    void bgFetchLine(u32 n, u32 y)
    {
        const u32 ctrl = regs_[bgWord(n, BG_CTRL)];
        const u32 layout = (ctrl >> BG_CTRL_SIZE_SHIFT) & BG_CTRL_SIZE_MASK;
        const u32 cols = LAYOUT_COLS[layout];
        const i64 pw = cols * 64 * 16;
        const i64 ph = LAYOUT_ROWS[layout] * 32 * 16;
        const u32 first_map = regs_[bgWord(n, BG_TILEMAP)];
        const i32 dx = static_cast<i32>(regs_[bgWord(n, BG_DX)]);
        const i32 dy = static_cast<i32>(regs_[bgWord(n, BG_DY)]);
        auto& out = bg_line_[n];

        const bool affine = (ctrl & BG_CTRL_AFFINE) != 0;
        const bool clip = (ctrl & BG_CTRL_CLIP) != 0;
        i64 m[4] = { 0, 0, 0, 0 };
        i64 cx = 0, cy = 0, scale = 1;
        if (affine) {
            matrix(false, regs_[bgWord(n, BG_AFFINE)], m);
            const u32 f = (regs_[word(AFFINE_CTRL)] & AFFINE_CTRL_BG_412) ? 12 : 8;
            scale = i64{1} << (16 - f);
            switch ((ctrl >> BG_CTRL_CENTER_SHIFT) & BG_CTRL_CENTER_MASK) {
                case 0: break;
                case 1: cx = width_ / 2; break;
                case 2: cy = height_ / 2; break;
                default:
                {
                    const u32 c = regs_[bgWord(n, BG_CENTER)];
                    cx = signExtend(c >> 16, 16);
                    cy = signExtend(c & 0xFFFF, 16);
                    break;
                }
            }
        }

        for (u32 x = x0_; x < x1_; x++) {
            i64 xb, yb;
            if (affine) {
                const i64 X = (m[0] * (x - cx) + m[1] * (static_cast<i64>(y) - cy)) * scale + dx;
                const i64 Y = (m[2] * (x - cx) + m[3] * (static_cast<i64>(y) - cy)) * scale + dy;
                xb = X >> 16;
                yb = Y >> 16;
                if (xb < 0 || xb >= pw || yb < 0 || yb >= ph) {
                    if (clip) {
                        out[x] = { 0, 0, false };
                        continue;
                    }
                }
            } else {
                xb = static_cast<i64>(x) + (dx >> 16);
                yb = static_cast<i64>(y) + (dy >> 16);
            }
            const u32 px = static_cast<u32>(posMod(xb, pw));
            const u32 py = static_cast<u32>(posMod(yb, ph));
            out[x] = bgPixel(first_map, cols, px, py);
        }
    }

    BgPixel bgPixel(u32 first_map, u32 cols, u32 px, u32 py) const
    {
        const u32 tx = px / 16;
        const u32 ty = py / 16;
        const u32 map = (first_map + (ty / 32) * cols + tx / 64) % 16;
        const u32 entry = mem_.read32(VRAM_BG_MAPS + map * MAP_BYTES + ((ty % 32) * 64 + tx % 64) * 4);

        const u32 tile = (entry & MAP_TILE_MASK) | ((entry >> MAP_SHEET_SHIFT) & MAP_SHEET_MASK) << 8;
        if (tile == 0) {
            return { 0, 0, false };                 // the empty tile (decision 67)
        }
        const u32 flip = (entry >> MAP_FLIP_SHIFT) & MAP_FLIP_MASK;
        u32 ix = px % 16;
        u32 iy = py % 16;
        if (flip & 1) {
            ix = 15 - ix;
        }
        if (flip & 2) {
            iy = 15 - iy;
        }
        const u8 b = mem_.read8(VRAM_BG_TILES + tile * 128 + iy * 8 + ix / 2);
        const u32 v = (ix & 1) ? b >> 4 : b & 0xF;
        if (v == 0) {
            return { 0, 0, false };
        }
        const u32 pal = (entry >> MAP_PAL_SHIFT) & MAP_PAL_MASK;
        const u8 prio = static_cast<u8>((entry >> MAP_PRIO_SHIFT) & MAP_PRIO_MASK);
        return { colour(PAL_BG + pal * 16 + v), prio, true };
    }

    void drawBg(u32 n, u32 prio)
    {
        const u32 ctrl = regs_[bgWord(n, BG_CTRL)];
        const bool blend_en = (ctrl & BG_CTRL_BLEND_EN) != 0;
        const u32 mode = (ctrl >> BG_CTRL_BLEND_SHIFT) & BG_CTRL_BLEND_MASK;
        const auto& src = bg_line_[n];
        for (u32 x = x0_; x < x1_; x++) {
            if (src[x].opaque && src[x].prio == prio) {
                line_[x] = blend_en ? blend(src[x].colour, line_[x], mode) : src[x].colour;
            }
        }
    }

    //----- sprites (09 3.7)

    void drawSprites(u32 group, u32 y)
    {
        const u32 f = (regs_[word(AFFINE_CTRL)] & AFFINE_CTRL_SP_412) ? 12 : 8;
        const i32 iy = static_cast<i32>(y);
        for (const SpriteEntry& s : sprites_[group]) {
            if (iy < s.y || iy >= s.y + static_cast<i32>(s.bh)) {
                continue;
            }
            const i32 bx0 = std::max(s.x, static_cast<i32>(x0_));
            const i32 bx1 = std::min(s.x + static_cast<i32>(s.bw), static_cast<i32>(x1_));
            if (bx0 >= bx1) {
                continue;
            }

            i64 m[4] = { 0, 0, 0, 0 };
            i64 cx = s.x, cy = s.y, ox = 0, oy = 0;
            if (s.affine) {
                matrix(true, s.matrix, m);
                if (s.centre & 1) {
                    cx += s.bw / 2;
                    ox = s.w / 2;
                }
                if (s.centre & 2) {
                    cy += s.bh / 2;
                    oy = s.h / 2;
                }
            }

            for (i32 x = bx0; x < bx1; x++) {
                i64 sx, sy;
                if (s.affine) {
                    sx = (m[0] * (x - cx) + m[1] * (iy - cy) + (ox << f)) >> f;
                    sy = (m[2] * (x - cx) + m[3] * (iy - cy) + (oy << f)) >> f;
                    if (sx < 0 || sx >= s.w || sy < 0 || sy >= s.h) {
                        continue;
                    }
                } else {
                    sx = x - s.x;
                    sy = iy - s.y;
                }
                if (s.flip & 1) {
                    sx = s.w - 1 - sx;
                }
                if (s.flip & 2) {
                    sy = s.h - 1 - sy;
                }
                const u32 block = (s.index + static_cast<u32>(sy / 8) * (s.w / 8) + static_cast<u32>(sx / 8)) % SPRITE_BLOCKS;
                const u8 v = mem_.read8(VRAM_SPRITES + block * 64 + static_cast<u32>(sy % 8) * 8 + static_cast<u32>(sx % 8));
                if (v == 0) {
                    continue;
                }
                const u16 c = colour(PAL_SPRITE + s.pal * 256 + v);
                line_[x] = s.blend_en ? blend(c, line_[x], s.blend_mode) : c;
            }
        }
    }

    //----- text layer (09 3.10)

    void drawText(u32 y)
    {
        const u32 ctrl = regs_[word(TEXT_CTRL)];
        u32 size_field = (ctrl >> TEXT_CTRL_SIZE_SHIFT) & TEXT_CTRL_SIZE_MASK;
        if (size_field == 3) {
            size_field = 0;                         // reserved value = 0 (decision 62)
        }
        const u32 g = 8u << size_field;
        const bool deep = (ctrl & TEXT_CTRL_DEPTH) != 0;
        const u32 font = (ctrl >> TEXT_CTRL_FONT_SHIFT) & TEXT_CTRL_FONT_MASK;
        const u32 cols = width_ / g;
        const u32 rows = height_ / g;
        const u32 glyph_bytes = deep ? g * g : g * g / 2;
        const u32 font_base = VRAM_FONTS + font * FONT_BYTES;
        const bool blink_hidden = ((frame_ / 32) % 2) == 1;

        const u32 r = y / g;
        const u32 gy = y % g;
        const u32 buffer_row = (r + regs_[word(TEXT_FIRST_ROW)] % rows) % rows;

        for (u32 x = x0_; x < x1_; x++) {
            const u32 c = x / g;
            const u32 gx = x % g;
            const u16 cell = mem_.read16(VRAM_TEXT + (buffer_row * cols + c) * 2);
            if ((cell & TEXT_CELL_BLINK) && blink_hidden) {
                continue;
            }
            const u32 glyph = font_base + (cell & 0xFF) * glyph_bytes;
            const u32 pal = (cell >> TEXT_CELL_PAL_SHIFT) & TEXT_CELL_PAL_MASK;
            u32 v;
            if (deep) {
                const u32 block = (gy / 8) * (g / 8) + gx / 8;
                v = mem_.read8(glyph + block * 64 + (gy % 8) * 8 + gx % 8);
                if (cell & TEXT_CELL_INVERSE) {
                    v = 255 - v;
                }
            } else {
                const u8 b = mem_.read8(glyph + gy * (g / 2) + gx / 2);
                v = (gx & 1) ? b >> 4 : b & 0xF;
                if (cell & TEXT_CELL_INVERSE) {
                    v = 15 - v;
                }
            }
            if (v == 0) {
                continue;
            }
            line_[x] = colour(deep ? PAL_FONT8 + pal * 256 + v : PAL_FONT4 + pal * 16 + v);
        }
    }
};

}

u32 videoCompose(Memory& mem, const VideoRegs& regs, u32 mode, u32 frame_counter, u32 target)
{
    Composer composer(mem, regs, mode, frame_counter);
    return composer.run(target);
}

} // namespace vc
