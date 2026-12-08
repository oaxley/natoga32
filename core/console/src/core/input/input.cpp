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
 * @brief	Virtual Console - input device (12)
 */

// standard library headers
#include <algorithm>

// program-specific headers
#include "core/input/input.h"


namespace vc {

namespace
{

// 16-bit packing of a signed value, saturated at +/-32,767 (12 3.5)
u32 saturate16(i64 v)
{
    return static_cast<u16>(static_cast<i16>(std::clamp<i64>(v, -32767, 32767)));
}

// X in bits 0-15, Y in bits 16-31, each clamped to the picture (12 3.5)
u32 clampedPos(i32 x, i32 y, u32 width, u32 height)
{
    const i64 cx = std::clamp<i64>(x, 0, width > 0 ? width - 1 : 0);
    const i64 cy = std::clamp<i64>(y, 0, height > 0 ? height - 1 : 0);
    return static_cast<u32>(cx) | static_cast<u32>(cy) << 16;
}

} // namespace


Input::Input()
{
    reset();
}

void Input::reset()
{
    // registers: nothing connected, buffer empty, overflow 0, frame 0, rumble 0 (12 3.7)
    connected_ = 0;
    frame_ = 0;
    pads_ = {};
    key_held_ = {};
    key_buffer_.clear();
    key_overflow_ = false;
    key_mods_ = 0;
    mouse_pos_ = 0;
    mouse_delta_ = 0;
    mouse_buttons_ = 0;
    mouse_status_ = 0;
    mouse_ctrl_ = 0;
    guns_ = {};

    // the devices stay plugged in: the pending state is kept, except the characters typed
    // before the reset and not latched
    pending_chars_.clear();
    pending_char_overflow_ = false;
}

void Input::latch(u32 width, u32 height)
{
    connected_ = 0;

    // controllers: a whole-frame snapshot; a disconnected one reads 0, except RUMBLE (12 3.3)
    for (u32 n = 0; n < INPUT_PADS; ++n) {
        PendingPad& p = pending_pads_[n];
        Pad& r = pads_[n];
        const u32 rumble = r.rumble;
        r = {};
        r.rumble = rumble;
        if (p.connected) {
            connected_ |= 1u << n;
            r.buttons = (p.buttons | p.pressed) & PAD_BUTTONS_MASK;
            r.stick_l = p.stick_l;
            r.stick_r = p.stick_r;
            r.triggers = p.triggers;
            r.status = PAD_STATUS_CONNECTED | (p.can_rumble ? PAD_STATUS_RUMBLE : 0);
        }
        p.pressed = 0;
    }

    // keyboard: held keys and modifiers; the characters reported since the last latch are
    // appended in order, those that do not fit are dropped and set the overflow (12 3.4.1)
    key_held_ = {};
    key_mods_ = 0;
    if (pending_kb_connected_) {
        connected_ |= INPUT_CONN_KEYBOARD;
        for (size_t w = 0; w < key_held_.size(); ++w) {
            key_held_[w] = pending_held_[w] | pending_held_pressed_[w];
        }
        key_mods_ = pending_mods_ & KEY_MODS_MASK;
        for (u32 entry : pending_chars_) {
            if (key_buffer_.size() < KEY_BUFFER_SIZE) {
                key_buffer_.push_back(entry);
            } else {
                key_overflow_ = true;
            }
        }
        if (pending_char_overflow_) {
            key_overflow_ = true;
        }
    }
    pending_held_pressed_ = {};
    pending_chars_.clear();
    pending_char_overflow_ = false;

    // mouse: position clamped to the picture, kept while outside or captured; the movement
    // and the wheel summed since the last latch (12 3.5)
    if (pending_mouse_connected_) {
        connected_ |= INPUT_CONN_MOUSE;
        if (pending_mouse_inside_ && !pending_mouse_captured_) {
            mouse_pos_ = clampedPos(pending_mouse_x_, pending_mouse_y_, width, height);
        }
        mouse_delta_ = saturate16(pending_dx_) | saturate16(pending_dy_) << 16;
        mouse_buttons_ = ((pending_mouse_buttons_ | pending_mouse_pressed_) & MOUSE_BTN_MASK)
                       | saturate16(pending_wheel_) << MOUSE_WHEEL_SHIFT;
        mouse_status_ = MOUSE_STATUS_CONNECTED
                      | (pending_mouse_inside_ ? MOUSE_STATUS_INSIDE : 0)
                      | (pending_mouse_captured_ ? MOUSE_STATUS_CAPTURED : 0);
    } else {
        mouse_pos_ = 0;
        mouse_delta_ = 0;
        mouse_buttons_ = 0;
        mouse_status_ = 0;
    }
    pending_mouse_pressed_ = 0;
    pending_dx_ = 0;
    pending_dy_ = 0;
    pending_wheel_ = 0;

    // guns: off screen keeps the last position (12 3.6)
    for (u32 g = 0; g < INPUT_GUNS; ++g) {
        PendingGun& p = pending_guns_[g];
        Gun& r = guns_[g];
        if (p.connected) {
            connected_ |= 1u << (INPUT_CONN_GUN_SHIFT + g);
            const bool offscreen = (p.buttons & GUN_OFFSCREEN) != 0;
            if (!offscreen) {
                r.pos = clampedPos(p.x, p.y, width, height);
            }
            r.buttons = ((p.buttons | p.pressed) & GUN_BTN_MASK) | (offscreen ? GUN_OFFSCREEN : 0);
            r.status = GUN_STATUS_CONNECTED;
        } else {
            r = {};
        }
        p.pressed = 0;
    }

    ++frame_;
}

bool Input::readRegister(u32 offset, u32 size, u32& value)
{
    // 32-bit words only, page 0 only (I/O rules)
    if (size != 4 || offset % 4 != 0 || offset >= INPUT_REGS_END) {
        return false;
    }

    switch (offset) {
        case INPUT_ID:        value = INPUT_ID_VALUE; return true;
        case INPUT_CONNECTED: value = connected_; return true;
        case INPUT_FRAME:     value = frame_; return true;
        case KEY_HELD0:
        case KEY_HELD1:
        case KEY_HELD2:
        case KEY_HELD3:       value = key_held_[(offset - KEY_HELD0) / 4]; return true;
        case KEY_CHAR:
            // the oldest entry, removed by the read; 0 when the buffer is empty (12 3.4.1)
            value = 0;
            if (!key_buffer_.empty()) {
                value = key_buffer_.front();
                key_buffer_.pop_front();
            }
            return true;
        case KEY_STATUS:
            value = static_cast<u32>(key_buffer_.size())
                  | (key_overflow_ ? KEY_STATUS_OVERFLOW : 0)
                  | ((connected_ & INPUT_CONN_KEYBOARD) ? KEY_STATUS_CONNECTED : 0);
            return true;
        case KEY_MODS:        value = key_mods_; return true;
        case MOUSE_POS:       value = mouse_pos_; return true;
        case MOUSE_DELTA:     value = mouse_delta_; return true;
        case MOUSE_BUTTONS:   value = mouse_buttons_; return true;
        case MOUSE_STATUS:    value = mouse_status_; return true;
        case MOUSE_CTRL:      value = mouse_ctrl_; return true;
        default:
            break;
    }

    if (offset >= INPUT_PAD_BASE && offset < INPUT_PAD_BASE + INPUT_PADS * INPUT_PAD_SIZE) {
        const Pad& pad = pads_[(offset - INPUT_PAD_BASE) / INPUT_PAD_SIZE];
        switch ((offset - INPUT_PAD_BASE) % INPUT_PAD_SIZE) {
            case PAD_BUTTONS:  value = pad.buttons; return true;
            case PAD_STICK_L:  value = pad.stick_l; return true;
            case PAD_STICK_R:  value = pad.stick_r; return true;
            case PAD_TRIGGERS: value = pad.triggers; return true;
            case PAD_STATUS:   value = pad.status; return true;
            case PAD_RUMBLE:   value = pad.rumble; return true;
            default:           return false;    // reserved words of the group
        }
    }
    if (offset >= INPUT_GUN_BASE) {
        const Gun& gun = guns_[(offset - INPUT_GUN_BASE) / INPUT_GUN_SIZE];
        switch ((offset - INPUT_GUN_BASE) % INPUT_GUN_SIZE) {
            case GUN_POS:     value = gun.pos; return true;
            case GUN_BUTTONS: value = gun.buttons; return true;
            case GUN_STATUS:  value = gun.status; return true;
            default:          return false;
        }
    }
    return false;                           // reserved
}

bool Input::writeRegister(u32 offset, u32 size, u32 value)
{
    if (size != 4 || offset % 4 != 0 || offset >= INPUT_REGS_END) {
        return false;
    }
    if (offset == KEY_STATUS) {
        // bit 8 = 1 clears the overflow; the other bits are ignored
        if (value & KEY_STATUS_OVERFLOW) {
            key_overflow_ = false;
        }
        return true;
    }
    if (offset == MOUSE_CTRL) {
        mouse_ctrl_ = value & MOUSE_CTRL_CAPTURE;
        return true;
    }
    if (offset >= INPUT_PAD_BASE && offset < INPUT_PAD_BASE + INPUT_PADS * INPUT_PAD_SIZE
        && (offset - INPUT_PAD_BASE) % INPUT_PAD_SIZE == PAD_RUMBLE) {
        pads_[(offset - INPUT_PAD_BASE) / INPUT_PAD_SIZE].rumble = value & PAD_RUMBLE_MASK;
        return true;
    }
    return false;                           // read-only or reserved
}


//----- pending state

void Input::setPadConnected(u32 n, bool connected, bool can_rumble)
{
    if (n >= INPUT_PADS) {
        return;
    }
    pending_pads_[n].connected = connected;
    pending_pads_[n].can_rumble = connected && can_rumble;
}

void Input::setPadState(u32 n, u32 buttons, u32 stick_l, u32 stick_r, u32 triggers)
{
    if (n >= INPUT_PADS) {
        return;
    }
    PendingPad& p = pending_pads_[n];
    triggers &= 0xFFFF;
    // L2 / R2 pressed at a trigger value >= 128 (12 decision 8)
    buttons &= PAD_BUTTONS_MASK & ~(PAD_L2 | PAD_R2);
    if ((triggers & 0xFF) >= PAD_TRIGGER_PRESSED) {
        buttons |= PAD_L2;
    }
    if ((triggers >> 8) >= PAD_TRIGGER_PRESSED) {
        buttons |= PAD_R2;
    }
    p.buttons = buttons;
    p.pressed |= buttons;
    p.stick_l = stick_l;
    p.stick_r = stick_r;
    p.triggers = triggers;
}

void Input::setKeyboardConnected(bool connected)
{
    pending_kb_connected_ = connected;
}

void Input::setKeyHeld(u32 usage_id, bool held)
{
    if (usage_id >= KEY_POSITIONS) {
        return;
    }
    const u32 bit = 1u << (usage_id % 32);
    u32& word = pending_held_[usage_id / 32];
    if (held) {
        word |= bit;
        pending_held_pressed_[usage_id / 32] |= bit;
    } else {
        word &= ~bit;
    }
}

void Input::setKeyMods(u32 mods)
{
    pending_mods_ = mods & KEY_MODS_MASK;
}

void Input::queueKeyChar(u32 entry)
{
    entry &= KEY_ENTRY_MASK;
    if ((entry & KEY_ENTRY_CODE_MASK) == 0) {
        return;                             // code 0 is never an entry
    }
    if (pending_chars_.size() >= KEY_PENDING_MAX) {
        pending_char_overflow_ = true;
        return;
    }
    pending_chars_.push_back(entry);
}

void Input::setMouseConnected(bool connected)
{
    pending_mouse_connected_ = connected;
}

void Input::setMouse(i32 x, i32 y, bool inside, bool captured, u32 buttons)
{
    pending_mouse_x_ = x;
    pending_mouse_y_ = y;
    pending_mouse_inside_ = inside;
    pending_mouse_captured_ = captured;
    pending_mouse_buttons_ = buttons & MOUSE_BTN_MASK;
    pending_mouse_pressed_ |= pending_mouse_buttons_;
}

void Input::addMouseMotion(i32 dx, i32 dy, i32 wheel)
{
    pending_dx_ += dx;
    pending_dy_ += dy;
    pending_wheel_ += wheel;
}

void Input::setGunConnected(u32 g, bool connected)
{
    if (g < INPUT_GUNS) {
        pending_guns_[g].connected = connected;
    }
}

void Input::setGun(u32 g, i32 x, i32 y, u32 buttons)
{
    if (g >= INPUT_GUNS) {
        return;
    }
    PendingGun& p = pending_guns_[g];
    p.x = x;
    p.y = y;
    p.buttons = buttons & (GUN_BTN_MASK | GUN_OFFSCREEN);
    p.pressed |= buttons & GUN_BTN_MASK;
}

} // namespace vc
