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
 * @brief	vchost F12 shortcut prefix (no SDL: key codes are given by the caller)
 */
#pragma once

// standard library headers
#include <cstdint>
#include <vector>


//----- Shortcut

// what the caller does with a key press
enum class Shortcut
{
    None,           // nothing to do (F12 armed the prefix, or no timeout yet)
    Pass,           // give the key to the console
    Quit,           // F12 Q
    Reset,          // F12 R
    Eject,          // F12 E: eject or insert the memory card
    SendF12,        // F12 F12: give F12 to the console
    Cancelled,      // other key after F12 (swallowed), or 2 s without a key
};


//----- ShortcutPrefix

// F12 arms the prefix; the next key decides. The key after F12 never reaches the console
class ShortcutPrefix
{
public:
    static constexpr uint64_t TIMEOUT_NS = 2'000'000'000;

    ShortcutPrefix(int key_f12, int key_q, int key_r, int key_e)
        : key_f12_(key_f12), key_q_(key_q), key_r_(key_r), key_e_(key_e)
    {
    }

    // a key went down at `now_ns`
    Shortcut keyDown(int key, uint64_t now_ns)
    {
        if (!armed_) {
            if (key == key_f12_) {
                armed_ = true;
                armed_at_ = now_ns;
                return Shortcut::None;
            }
            return Shortcut::Pass;
        }

        armed_ = false;
        if (key == key_q_) {
            return Shortcut::Quit;
        }
        if (key == key_r_) {
            return Shortcut::Reset;
        }
        if (key == key_e_) {
            return Shortcut::Eject;
        }
        if (key == key_f12_) {
            return Shortcut::SendF12;
        }
        return Shortcut::Cancelled;
    }

    // called once per loop: Cancelled once when armed for TIMEOUT_NS or more
    Shortcut tick(uint64_t now_ns)
    {
        if (armed_ && now_ns - armed_at_ >= TIMEOUT_NS) {
            armed_ = false;
            return Shortcut::Cancelled;
        }
        return Shortcut::None;
    }

    bool armed() const { return armed_; }

    //--- held keys: a key used by the prefix (F12, the decision key) stays swallowed until released,
    //    so its auto-repeat never reaches the console

    /// the key-down of `scancode` was not given to the console
    void swallow(int scancode)
    {
        for (int s : swallowed_) {
            if (s == scancode) {
                return;
            }
        }
        swallowed_.push_back(scancode);
    }

    /// true for a repeat of a swallowed key that is still held: drop it
    bool dropRepeat(int scancode) const
    {
        for (int s : swallowed_) {
            if (s == scancode) {
                return true;
            }
        }
        return false;
    }

    /// key-up: the key is no longer swallowed
    void keyUp(int scancode)
    {
        std::erase(swallowed_, scancode);
    }

private:
    std::vector<int> swallowed_;        //< scancodes held since a swallowed key-down

    int key_f12_;
    int key_q_;
    int key_r_;
    int key_e_;
    bool armed_ = false;
    uint64_t armed_at_ = 0;
};
