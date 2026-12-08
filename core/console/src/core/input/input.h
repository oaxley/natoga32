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
 * @brief	Virtual Console - input device: 4 controllers, keyboard, mouse, 2 light guns (12)
 */
#pragma once

// standard library headers
#include <array>
#include <deque>

// program-specific headers
#include "vc/types.h"
#include "core/constants.h"


namespace vc {

/// The input device (12). The host writes a pending state through the setters, at any time;
/// latch() copies it into the registers once per frame, at vblank (12 3.1). The CPU only sees
/// the registers: the run depends only on the pending state at each latch.
class Input
{
public:
    Input();

    /// Every register at its reset value; the pending state is kept, except the queued
    /// characters, which are dropped (12 3.7)
    void reset();

    /// Copy the pending state into the registers (12 3.1). `width` x `height` is the picture
    /// of the display mode: mouse and gun positions are clamped to it
    void latch(u32 width, u32 height);

    /// Load of `size` bytes at `offset` of the input page 0; false = load access fault.
    /// A load of KEY_CHAR removes the entry it returns (12 3.4.1)
    bool readRegister(u32 offset, u32 size, u32& value);

    /// Store of `size` bytes at `offset`; false = store access fault (only PADn_RUMBLE,
    /// KEY_STATUS and MOUSE_CTRL take stores)
    bool writeRegister(u32 offset, u32 size, u32 value);

    //----- pending state, written by the host (12 3.9)

    void setPadConnected(u32 n, bool connected, bool can_rumble);
    /// Whole state of controller n in the register formats of 12 3.3; the L2 / R2 pressed
    /// bits are computed from the triggers, the caller's bits 10-11 are ignored
    void setPadState(u32 n, u32 buttons, u32 stick_l, u32 stick_r, u32 triggers);

    void setKeyboardConnected(bool connected);
    /// usage_id 0-127; other ids are ignored (modifiers go through setKeyMods)
    void setKeyHeld(u32 usage_id, bool held);
    void setKeyMods(u32 mods);
    /// Append one text entry (12 3.4.1); a code of 0 is ignored. Past KEY_PENDING_MAX
    /// entries, the entry is dropped and the overflow is set at the next latch
    void queueKeyChar(u32 entry);

    void setMouseConnected(bool connected);
    /// Position in picture pixels (clamped at the latch), pointer inside the picture,
    /// capture granted by the host, buttons bits 0-4
    void setMouse(i32 x, i32 y, bool inside, bool captured, u32 buttons);
    /// Movement and wheel steps since the last call, summed until the latch
    void addMouseMotion(i32 dx, i32 dy, i32 wheel);

    void setGunConnected(u32 g, bool connected);
    /// Position in picture pixels, buttons: GUN_TRIGGER / GUN_A / GUN_B and GUN_OFFSCREEN
    void setGun(u32 g, i32 x, i32 y, u32 buttons);

    //----- outputs, read by the host after a frame

    u32 padRumble(u32 n) const { return pads_[n].rumble; }
    bool mouseCaptureRequested() const { return (mouse_ctrl_ & MOUSE_CTRL_CAPTURE) != 0; }

    //----- for tests and the debugger
    u32 frame() const { return frame_; }
    u32 keyCount() const { return static_cast<u32>(key_buffer_.size()); }

private:
    // pending state of one controller (12 3.3)
    struct PendingPad
    {
        bool connected = false;
        bool can_rumble = false;
        u32 buttons = 0;            //< held now
        u32 pressed = 0;            //< pressed since the last latch (12 decision 16)
        u32 stick_l = 0;
        u32 stick_r = 0;
        u32 triggers = 0;
    };

    // registers of one controller
    struct Pad
    {
        u32 buttons = 0;
        u32 stick_l = 0;
        u32 stick_r = 0;
        u32 triggers = 0;
        u32 status = 0;
        u32 rumble = 0;
    };

    struct PendingGun
    {
        bool connected = false;
        i32 x = 0;
        i32 y = 0;
        u32 buttons = 0;
        u32 pressed = 0;
    };

    struct Gun
    {
        u32 pos = 0;
        u32 buttons = 0;
        u32 status = 0;
    };

    // pending state
    std::array<PendingPad, INPUT_PADS> pending_pads_{};
    bool pending_kb_connected_ = false;
    std::array<u32, 4> pending_held_{};
    std::array<u32, 4> pending_held_pressed_{};
    u32 pending_mods_ = 0;
    std::deque<u32> pending_chars_;
    bool pending_char_overflow_ = false;
    bool pending_mouse_connected_ = false;
    i32 pending_mouse_x_ = 0;
    i32 pending_mouse_y_ = 0;
    bool pending_mouse_inside_ = false;
    bool pending_mouse_captured_ = false;
    u32 pending_mouse_buttons_ = 0;
    u32 pending_mouse_pressed_ = 0;
    i64 pending_dx_ = 0;
    i64 pending_dy_ = 0;
    i64 pending_wheel_ = 0;
    std::array<PendingGun, INPUT_GUNS> pending_guns_{};

    // registers
    u32 connected_ = 0;
    u32 frame_ = 0;
    std::array<Pad, INPUT_PADS> pads_{};
    std::array<u32, 4> key_held_{};
    std::deque<u32> key_buffer_;
    bool key_overflow_ = false;
    u32 key_mods_ = 0;
    u32 mouse_pos_ = 0;
    u32 mouse_delta_ = 0;
    u32 mouse_buttons_ = 0;
    u32 mouse_status_ = 0;
    u32 mouse_ctrl_ = 0;
    std::array<Gun, INPUT_GUNS> guns_{};
};

} // namespace vc
