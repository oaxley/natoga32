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
 * @brief	SDL devices to the console input device, default assignment (12 3.9)
 */
#pragma once

// standard library headers
#include <array>
#include <cstdint>

// SDL
#include <SDL3/SDL.h>

// program-specific headers
#include <vc/vc.h>
#include <vc/hw.h>


/// Hands the SDL devices to libvc (12 3.9), default assignment: gamepads take controllers
/// 0-3 in the order they are connected (an unplugged one frees its controller), the system
/// keyboard and mouse are the keyboard and the mouse, no gun. The mapping file comes with 15.
class InputRouter
{
public:
    /// needs SDL_INIT_GAMEPAD; starts text input on the window and hides the pointer over it
    InputRouter(VC_Console_t* console, SDL_Window* window);
    ~InputRouter();

    InputRouter(const InputRouter&) = delete;
    InputRouter& operator=(const InputRouter&) = delete;

    /// one SDL event, before the frame runs
    void handleEvent(const SDL_Event& event);

    /// after the frame ran: rumble and mouse capture, the console's outputs
    void afterFrame();

private:
    struct Pad
    {
        SDL_Gamepad* gamepad = nullptr;
        SDL_JoystickID id = 0;
        uint32_t buttons = 0;
        int16_t axes[SDL_GAMEPAD_AXIS_COUNT] = {};
        uint32_t rumble = 0;            //< last value sent to the motors
    };

    void addGamepad(SDL_JoystickID id);
    void removeGamepad(SDL_JoystickID id);
    int padOf(SDL_JoystickID id) const;
    void sendPad(int n);

    void keyDown(const SDL_KeyboardEvent& key);
    void textInput(const char* text);
    void sendMouse();

    VC_Console_t* console_;
    SDL_Window* window_;
    std::array<Pad, vc::INPUT_PADS> pads_{};

    // keyboard: key position and repeat flag of the last key press, for its text event
    uint32_t last_usage_ = 0;
    bool last_repeat_ = false;

    // VC_INPUT_LOG set: gamepad events and outputs printed to stderr
    bool log_ = false;

    // mouse
    float mouse_wx_ = 0;
    float mouse_wy_ = 0;
    bool mouse_in_window_ = false;
    uint32_t mouse_buttons_ = 0;
    bool captured_ = false;
};
