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
 * @brief	Tests - read the text of a boot ROM screen (crash and stop screens, 14 3.8)
 */
#pragma once

#include <string>

#include "core/memory/memory.h"
#include "core/constants.h"

namespace vc
{

// geometry of the crash screen text: font 8x8 drawn x2, line n at (16, 16 + 20 * n)
constexpr u32 ROM_SCREEN_TEXT_X = 16;
constexpr u32 ROM_SCREEN_TEXT_Y = 16;
constexpr u32 ROM_SCREEN_LINE_STEP = 20;
constexpr u32 ROM_SCREEN_TEXT_COLOR = 0xFFFF;

// address of the ROM font in the ROM header (14 3.14)
constexpr u32 ROM_HEADER_FONT = 0x18;

// geometry of the stop screens: line 1 at (48, 310), PRESS RESET at (48, 330) (14 3.3)
constexpr u32 ROM_STOP_TEXT_X = 48;
constexpr u32 ROM_STOP_LINE1_Y = 310;
constexpr u32 ROM_STOP_LINE2_Y = 330;
constexpr u32 ROM_STOP_TEXT_COLOR = 0xCE5A;

// the text drawn in `color` from (x, top): each 16x16 cell is compared with the 256 glyphs
// of the ROM font, scaled x2; an empty cell is a space, a cell that matches no glyph is '?'.
// The trailing spaces are removed
inline std::string readScreenTextAt(const u16* fb, u32 x, u32 top, u16 color, const Memory& mem)
{
    const u32 font = mem.read32(ROM_HEADER_FONT);
    std::string text;

    for (u32 x0 = x; x0 + 16 <= VIDEO_WIDTH; x0 += 16) {
        // the cell as 8 rows of 8 bits (bit 0 = leftmost pixel); every 2x2 block must be even
        u8 rows[8] = {};
        bool even = true;
        for (u32 r = 0; r < 16; ++r) {
            for (u32 c = 0; c < 16; ++c) {
                const bool set = fb[(top + r) * VIDEO_WIDTH + x0 + c] == color;
                const bool first = (rows[r / 2] >> (c / 2)) & 1;
                if (r % 2 == 0 && c % 2 == 0) {
                    rows[r / 2] |= static_cast<u8>(set) << (c / 2);
                } else if (set != first) {
                    even = false;
                }
            }
        }

        char found = '?';
        if (even) {
            // printable ASCII first, then the Latin-1 upper half (several codes share a glyph)
            for (u32 code = 32; code < 256; ++code) {
                if (code >= 127 && code < 160) {
                    continue;
                }
                bool same = true;
                for (u32 i = 0; i < 8 && same; ++i) {
                    same = mem.read8(font + code * 8 + i) == rows[i];
                }
                if (same) {
                    found = static_cast<char>(code);
                    break;
                }
            }
        }
        text += found;
    }

    text.erase(text.find_last_not_of(' ') + 1);
    return text;
}

// the text of a crash screen line (14 3.8)
inline std::string readScreenText(const u16* fb, u32 line, const Memory& mem)
{
    return readScreenTextAt(fb, ROM_SCREEN_TEXT_X, ROM_SCREEN_TEXT_Y + line * ROM_SCREEN_LINE_STEP,
                            ROM_SCREEN_TEXT_COLOR, mem);
}

// the text of a stop screen line: 1 = the message, 2 = PRESS RESET (14 3.3)
inline std::string readStopText(const u16* fb, u32 line, const Memory& mem)
{
    return readScreenTextAt(fb, ROM_STOP_TEXT_X, line == 1 ? ROM_STOP_LINE1_Y : ROM_STOP_LINE2_Y,
                            ROM_STOP_TEXT_COLOR, mem);
}

} // namespace vc
