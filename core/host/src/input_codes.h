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
 * @brief	Host input rules without SDL: text codes, modifiers, picture coordinates, pad packing (12 3.3-3.5)
 */
#pragma once

// standard library headers
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

// program-specific headers
#include <vc/hw.h>


namespace hostinput {

using vc::u32;

//----- text entries (12 3.4.1)

// codes of the editing keys
constexpr uint8_t CODE_BACKSPACE = 8;
constexpr uint8_t CODE_TAB       = 9;
constexpr uint8_t CODE_ENTER     = 13;
constexpr uint8_t CODE_ESCAPE    = 27;
constexpr uint8_t CODE_UP        = 28;
constexpr uint8_t CODE_DOWN      = 29;
constexpr uint8_t CODE_LEFT      = 30;
constexpr uint8_t CODE_RIGHT     = 31;
constexpr uint8_t CODE_DELETE    = 127;
constexpr uint8_t CODE_HOME      = 128;
constexpr uint8_t CODE_END       = 129;
constexpr uint8_t CODE_PAGE_UP   = 130;
constexpr uint8_t CODE_PAGE_DOWN = 131;
constexpr uint8_t CODE_INSERT    = 132;
constexpr uint8_t CODE_F1        = 133;     // F1-F12: 133-144
constexpr uint8_t CODE_EURO      = 164;     // replaces the currency sign, as in ISO 8859-15

// code of a Unicode code point, or 0 when it is outside the table: ASCII printable,
// Latin-1 160-255 (but U+00A4, whose code is the euro), the euro sign
constexpr uint8_t charCode(char32_t cp)
{
    if (cp >= 32 && cp <= 126) {
        return static_cast<uint8_t>(cp);
    }
    if (cp == 0x20AC) {
        return CODE_EURO;
    }
    if (cp >= 160 && cp <= 255 && cp != 0xA4) {
        return static_cast<uint8_t>(cp);
    }
    return 0;
}

// codes of the characters of a UTF-8 string, in order; characters outside the table and
// malformed bytes are dropped
inline std::vector<uint8_t> textCodes(std::string_view utf8)
{
    std::vector<uint8_t> codes;
    size_t i = 0;
    while (i < utf8.size()) {
        const auto b0 = static_cast<uint8_t>(utf8[i]);
        size_t len = 0;
        char32_t cp = 0;
        if (b0 < 0x80)                { len = 1; cp = b0; }
        else if ((b0 & 0xE0) == 0xC0) { len = 2; cp = b0 & 0x1F; }
        else if ((b0 & 0xF0) == 0xE0) { len = 3; cp = b0 & 0x0F; }
        else if ((b0 & 0xF8) == 0xF0) { len = 4; cp = b0 & 0x07; }
        else                          { ++i; continue; }
        if (i + len > utf8.size()) {
            break;
        }
        bool ok = true;
        for (size_t k = 1; k < len; ++k) {
            const auto b = static_cast<uint8_t>(utf8[i + k]);
            if ((b & 0xC0) != 0x80) {
                ok = false;
                break;
            }
            cp = cp << 6 | (b & 0x3F);
        }
        if (!ok) {
            ++i;
            continue;
        }
        i += len;
        if (const uint8_t code = charCode(cp)) {
            codes.push_back(code);
        }
    }
    return codes;
}

// code of an editing key from its key position (USB HID usage id = SDL scancode), 0 if none
constexpr uint8_t editingKeyCode(u32 usage_id)
{
    switch (usage_id) {
        case 0x28: return CODE_ENTER;           // Return
        case 0x58: return CODE_ENTER;           // keypad Enter
        case 0x29: return CODE_ESCAPE;
        case 0x2A: return CODE_BACKSPACE;
        case 0x2B: return CODE_TAB;
        case 0x49: return CODE_INSERT;
        case 0x4A: return CODE_HOME;
        case 0x4B: return CODE_PAGE_UP;
        case 0x4C: return CODE_DELETE;
        case 0x4D: return CODE_END;
        case 0x4E: return CODE_PAGE_DOWN;
        case 0x4F: return CODE_RIGHT;
        case 0x50: return CODE_LEFT;
        case 0x51: return CODE_DOWN;
        case 0x52: return CODE_UP;
        default:
            break;
    }
    if (usage_id >= 0x3A && usage_id <= 0x45) {  // F1-F12
        return static_cast<uint8_t>(CODE_F1 + (usage_id - 0x3A));
    }
    return 0;
}

// Ctrl + letter: code 1-26 from the layout's key ('a'-'z', the SDL keycode), 0 otherwise
constexpr uint8_t ctrlLetterCode(u32 keycode)
{
    return (keycode >= 'a' && keycode <= 'z') ? static_cast<uint8_t>(keycode - 'a' + 1) : 0;
}

// modifiers held, as the host reports them
struct Mods
{
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    bool gui = false;
    bool caps = false;
    bool num = false;
    bool altgr = false;     //< the system reports AltGr (SDL_KMOD_MODE)
};

// AltGr carries neither Ctrl nor Alt (12 decision 18)
constexpr Mods withoutAltGr(Mods m)
{
    if (m.altgr) {
        m.ctrl = false;
        m.alt = false;
    }
    return m;
}

// KEY_MODS value
constexpr u32 keyModsBits(Mods m)
{
    m = withoutAltGr(m);
    return (m.shift ? vc::KEY_MOD_SHIFT : 0) | (m.ctrl ? vc::KEY_MOD_CTRL : 0)
         | (m.alt ? vc::KEY_MOD_ALT : 0) | (m.gui ? vc::KEY_MOD_GUI : 0)
         | (m.caps ? vc::KEY_MOD_CAPS : 0) | (m.num ? vc::KEY_MOD_NUM : 0);
}

// one text entry: code, modifier bits 8-11, repeat bit 12, key position bits 16-23
constexpr u32 textEntry(uint8_t code, Mods m, bool repeat, u32 usage_id)
{
    m = withoutAltGr(m);
    return code
         | (m.shift ? vc::KEY_ENTRY_SHIFT : 0) | (m.ctrl ? vc::KEY_ENTRY_CTRL : 0)
         | (m.alt ? vc::KEY_ENTRY_ALT : 0) | (m.gui ? vc::KEY_ENTRY_GUI : 0)
         | (repeat ? vc::KEY_ENTRY_REPEAT : 0)
         | (usage_id < vc::KEY_POSITIONS ? usage_id << vc::KEY_ENTRY_POS_SHIFT : 0);
}


//----- mouse (12 3.5)

struct PicturePoint
{
    int32_t x = 0;
    int32_t y = 0;
    bool inside = false;
};

// window coordinates to picture pixels; the picture fills the whole window (stretched)
inline PicturePoint windowToPicture(float wx, float wy, int win_w, int win_h, u32 pic_w, u32 pic_h)
{
    PicturePoint p;
    if (win_w <= 0 || win_h <= 0) {
        return p;
    }
    p.inside = wx >= 0 && wy >= 0 && wx < static_cast<float>(win_w) && wy < static_cast<float>(win_h);
    p.x = static_cast<int32_t>(std::floor(wx * static_cast<float>(pic_w) / static_cast<float>(win_w)));
    p.y = static_cast<int32_t>(std::floor(wy * static_cast<float>(pic_h) / static_cast<float>(win_h)));
    return p;
}


//----- controllers (12 3.3)

// stick register: X bits 0-15, Y bits 16-31 (SDL values, Y already positive down)
constexpr u32 packStick(int16_t x, int16_t y)
{
    return static_cast<uint16_t>(x) | static_cast<u32>(static_cast<uint16_t>(y)) << 16;
}

// SDL trigger 0-32767 to 0-255
constexpr u32 triggerByte(int16_t v)
{
    return v <= 0 ? 0 : static_cast<u32>(v) * 255 / 32767;
}

// triggers register: L2 bits 0-7, R2 bits 8-15
constexpr u32 packTriggers(int16_t l2, int16_t r2)
{
    return triggerByte(l2) | triggerByte(r2) << 8;
}

} // namespace hostinput
