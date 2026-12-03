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
 * @brief	SDL devices to the console input device (12 3.9)
 */

// standard library headers
#include <cstdio>
#include <cstdlib>

// program-specific headers
#include "input_router.h"
#include "input_codes.h"


namespace
{

// rumble lasts a little longer than a frame and is renewed each frame, so the motors stop
// by themselves if the host stalls (12 decision 11)
constexpr uint32_t RUMBLE_MS = 100;

// SDL standard layout to PAD_* bits; face buttons by position (12 decision 6)
uint32_t padBit(uint8_t button)
{
    switch (button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP:        return vc::PAD_UP;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:      return vc::PAD_DOWN;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT:      return vc::PAD_LEFT;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:     return vc::PAD_RIGHT;
        case SDL_GAMEPAD_BUTTON_SOUTH:          return vc::PAD_A;
        case SDL_GAMEPAD_BUTTON_EAST:           return vc::PAD_B;
        case SDL_GAMEPAD_BUTTON_WEST:           return vc::PAD_X;
        case SDL_GAMEPAD_BUTTON_NORTH:          return vc::PAD_Y;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:  return vc::PAD_L1;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return vc::PAD_R1;
        case SDL_GAMEPAD_BUTTON_LEFT_STICK:     return vc::PAD_L3;
        case SDL_GAMEPAD_BUTTON_RIGHT_STICK:    return vc::PAD_R3;
        case SDL_GAMEPAD_BUTTON_START:          return vc::PAD_START;
        case SDL_GAMEPAD_BUTTON_BACK:           return vc::PAD_SELECT;
        case SDL_GAMEPAD_BUTTON_GUIDE:          return vc::PAD_HOME;
        default:                                return 0;
    }
}

uint32_t mouseBit(uint8_t button)
{
    switch (button) {
        case SDL_BUTTON_LEFT:   return vc::MOUSE_BTN_LEFT;
        case SDL_BUTTON_RIGHT:  return vc::MOUSE_BTN_RIGHT;
        case SDL_BUTTON_MIDDLE: return vc::MOUSE_BTN_MIDDLE;
        case SDL_BUTTON_X1:     return vc::MOUSE_BTN_BACK;
        case SDL_BUTTON_X2:     return vc::MOUSE_BTN_FORWARD;
        default:                return 0;
    }
}

hostinput::Mods modsOf(SDL_Keymod mod)
{
    hostinput::Mods m;
    m.shift = (mod & SDL_KMOD_SHIFT) != 0;
    m.ctrl  = (mod & SDL_KMOD_CTRL) != 0;
    m.alt   = (mod & SDL_KMOD_ALT) != 0;
    m.gui   = (mod & SDL_KMOD_GUI) != 0;
    m.caps  = (mod & SDL_KMOD_CAPS) != 0;
    m.num   = (mod & SDL_KMOD_NUM) != 0;
    m.altgr = (mod & SDL_KMOD_MODE) != 0;
    return m;
}

} // namespace


InputRouter::InputRouter(VC_Console_t* console, SDL_Window* window)
    : console_(console), window_(window)
{
    log_ = std::getenv("VC_INPUT_LOG") != nullptr;
    vc_setKeyboardConnected(console_, true);
    vc_setMouseConnected(console_, true);
    SDL_StartTextInput(window_);
    SDL_HideCursor();
    // gamepads already plugged in come as SDL_EVENT_GAMEPAD_ADDED events
}

InputRouter::~InputRouter()
{
    for (Pad& pad : pads_) {
        if (pad.gamepad) {
            SDL_CloseGamepad(pad.gamepad);
        }
    }
    SDL_SetWindowRelativeMouseMode(window_, false);
    SDL_StopTextInput(window_);
    SDL_ShowCursor();
}

void InputRouter::handleEvent(const SDL_Event& event)
{
    switch (event.type) {
        case SDL_EVENT_GAMEPAD_ADDED:
            addGamepad(event.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            removeGamepad(event.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            if (const int n = padOf(event.gbutton.which); n >= 0) {
                const uint32_t bit = padBit(event.gbutton.button);
                if (event.gbutton.down) {
                    pads_[n].buttons |= bit;
                } else {
                    pads_[n].buttons &= ~bit;
                }
                if (log_) {
                    std::fprintf(stderr, "[input] pad %d (id %u) button %d (%s) %s -> buttons %08X\n", n,
                                 static_cast<unsigned>(event.gbutton.which), event.gbutton.button,
                                 SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(event.gbutton.button)),
                                 event.gbutton.down ? "down" : "up", pads_[n].buttons);
                }
                sendPad(n);
            } else if (log_) {
                std::fprintf(stderr, "[input] button %d from unassigned id %u\n", event.gbutton.button,
                             static_cast<unsigned>(event.gbutton.which));
            }
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if (const int n = padOf(event.gaxis.which); n >= 0 && event.gaxis.axis < SDL_GAMEPAD_AXIS_COUNT) {
                pads_[n].axes[event.gaxis.axis] = event.gaxis.value;
                sendPad(n);
            }
            break;

        case SDL_EVENT_KEY_DOWN:
            if (event.key.scancode < vc::KEY_POSITIONS) {
                vc_setKeyHeld(console_, event.key.scancode, true);
            }
            vc_setKeyMods(console_, hostinput::keyModsBits(modsOf(event.key.mod)));
            keyDown(event.key);
            break;
        case SDL_EVENT_KEY_UP:
            if (event.key.scancode < vc::KEY_POSITIONS) {
                vc_setKeyHeld(console_, event.key.scancode, false);
            }
            vc_setKeyMods(console_, hostinput::keyModsBits(modsOf(event.key.mod)));
            break;
        case SDL_EVENT_TEXT_INPUT:
            textInput(event.text.text);
            break;

        case SDL_EVENT_MOUSE_MOTION:
            mouse_wx_ = event.motion.x;
            mouse_wy_ = event.motion.y;
            mouse_in_window_ = true;
            vc_addMouseMotion(console_, static_cast<int32_t>(event.motion.xrel),
                              static_cast<int32_t>(event.motion.yrel), 0);
            sendMouse();
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event.button.down) {
                mouse_buttons_ |= mouseBit(event.button.button);
            } else {
                mouse_buttons_ &= ~mouseBit(event.button.button);
            }
            sendMouse();
            break;
        case SDL_EVENT_MOUSE_WHEEL: {
            // positive = away from the user
            int32_t steps = event.wheel.integer_y;
            if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
                steps = -steps;
            }
            vc_addMouseMotion(console_, 0, 0, steps);
            break;
        }
        case SDL_EVENT_WINDOW_MOUSE_ENTER:
            mouse_in_window_ = true;
            sendMouse();
            break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            mouse_in_window_ = false;
            sendMouse();
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            // a capture only lasts while the window has the focus (12 decision 19)
            if (captured_) {
                SDL_SetWindowRelativeMouseMode(window_, false);
                captured_ = false;
                sendMouse();
            }
            break;
        default:
            break;
    }
}

void InputRouter::afterFrame()
{
    // rumble: renewed each frame while non-zero, stopped once when it goes back to 0
    for (uint32_t n = 0; n < pads_.size(); ++n) {
        Pad& pad = pads_[n];
        if (!pad.gamepad) {
            continue;
        }
        const uint32_t value = vc_getPadRumble(console_, n);
        if (log_ && value != pad.rumble) {
            std::fprintf(stderr, "[input] pad %u rumble %04X\n", n, value);
        }
        if (value != 0 || pad.rumble != 0) {
            const auto heavy = static_cast<Uint16>((value & 0xFF) * 257);
            const auto light = static_cast<Uint16>(((value >> 8) & 0xFF) * 257);
            SDL_RumbleGamepad(pad.gamepad, heavy, light, value != 0 ? RUMBLE_MS : 0);
        }
        pad.rumble = value;
    }

    // capture: follows the program's request while the window has the focus
    const bool want = vc_getMouseCapture(console_)
                   && (SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0;
    if (want != captured_) {
        if (SDL_SetWindowRelativeMouseMode(window_, want)) {
            captured_ = want;
            sendMouse();
        }
    }
}


//----- gamepads

void InputRouter::addGamepad(SDL_JoystickID id)
{
    if (padOf(id) >= 0) {
        return;
    }
    for (uint32_t n = 0; n < pads_.size(); ++n) {
        if (pads_[n].gamepad) {
            continue;
        }
        SDL_Gamepad* gp = SDL_OpenGamepad(id);
        if (!gp) {
            return;
        }
        pads_[n] = {};
        pads_[n].gamepad = gp;
        pads_[n].id = id;
        const bool rumble = SDL_GetBooleanProperty(SDL_GetGamepadProperties(gp),
                                                   SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false);
        vc_setPadConnected(console_, n, true, rumble);
        if (log_) {
            std::fprintf(stderr, "[input] gamepad '%s' (id %u) -> controller %u, rumble %d\n",
                         SDL_GetGamepadName(gp), static_cast<unsigned>(id), n, rumble ? 1 : 0);
        }
        sendPad(static_cast<int>(n));
        return;
    }
    // a fifth gamepad is ignored
}

void InputRouter::removeGamepad(SDL_JoystickID id)
{
    const int n = padOf(id);
    if (n < 0) {
        return;
    }
    SDL_CloseGamepad(pads_[n].gamepad);
    pads_[n] = {};
    vc_setPadConnected(console_, static_cast<uint32_t>(n), false, false);
}

int InputRouter::padOf(SDL_JoystickID id) const
{
    for (size_t n = 0; n < pads_.size(); ++n) {
        if (pads_[n].gamepad && pads_[n].id == id) {
            return static_cast<int>(n);
        }
    }
    return -1;
}

void InputRouter::sendPad(int n)
{
    const Pad& p = pads_[n];
    // raw sticks, no dead zone (12 decision 9); L2 / R2 bits come from the triggers in libvc
    vc_setPadState(console_, static_cast<uint32_t>(n), p.buttons,
                   hostinput::packStick(p.axes[SDL_GAMEPAD_AXIS_LEFTX], p.axes[SDL_GAMEPAD_AXIS_LEFTY]),
                   hostinput::packStick(p.axes[SDL_GAMEPAD_AXIS_RIGHTX], p.axes[SDL_GAMEPAD_AXIS_RIGHTY]),
                   hostinput::packTriggers(p.axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER],
                                           p.axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER]));
}


//----- keyboard text (12 3.4.1)

void InputRouter::keyDown(const SDL_KeyboardEvent& key)
{
    const uint32_t usage = key.scancode;
    last_usage_ = usage < vc::KEY_POSITIONS ? usage : 0;
    last_repeat_ = key.repeat;

    const hostinput::Mods mods = modsOf(key.mod);
    if (const uint8_t code = hostinput::editingKeyCode(usage)) {
        vc_queueKeyChar(console_, hostinput::textEntry(code, mods, key.repeat, usage));
        return;
    }
    // Ctrl + letter gives 1-26 when the press gives no character: Ctrl without Alt or AltGr
    // (Ctrl + Alt can be AltGr on Windows, and that gives a character)
    if (mods.ctrl && !mods.alt && !mods.altgr) {
        if (const uint8_t code = hostinput::ctrlLetterCode(key.key)) {
            vc_queueKeyChar(console_, hostinput::textEntry(code, mods, key.repeat, usage));
        }
    }
}

void InputRouter::textInput(const char* text)
{
    // a typed character carries no Ctrl / Alt when it came with AltGr or Ctrl + Alt (decision 18)
    hostinput::Mods mods = modsOf(SDL_GetModState());
    if (mods.ctrl && mods.alt) {
        mods.altgr = true;
    }
    const auto codes = hostinput::textCodes(text);
    // the key position is known when the press gave one character
    const uint32_t usage = codes.size() == 1 ? last_usage_ : 0;
    for (uint8_t code : codes) {
        vc_queueKeyChar(console_, hostinput::textEntry(code, mods, last_repeat_, usage));
    }
    if (mods.altgr) {
        vc_setKeyMods(console_, hostinput::keyModsBits(mods));
    }
    last_usage_ = 0;
}


//----- mouse (12 3.5)

void InputRouter::sendMouse()
{
    int win_w = 0, win_h = 0;
    SDL_GetWindowSize(window_, &win_w, &win_h);
    uint32_t pic_w = 0, pic_h = 0;
    vc_getVideoSize(console_, &pic_w, &pic_h);
    const hostinput::PicturePoint p = hostinput::windowToPicture(mouse_wx_, mouse_wy_, win_w, win_h, pic_w, pic_h);
    vc_setMouse(console_, p.x, p.y, mouse_in_window_ && p.inside, captured_, mouse_buttons_);
}
