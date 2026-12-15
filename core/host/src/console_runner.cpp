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
 * @brief	Virtual Console - Basic Host Program
 */

// standard library headers
#include <iostream>
#include <memory>

// SDL
#include <SDL3/SDL.h>

// program-specific includes
#include "console_runner.h"
#include "audio_output.h"
#include "frame_pacer.h"
#include "input_router.h"
#include "shortcuts.h"


//----- constants

// frame rate of the console (60 fps), used when vsync is not available
constexpr uint32_t HOST_FRAMES_PER_SECOND = 60;

// the window shows the console framebuffer, scaled x2 with --superscalar
constexpr int WINDOW_SCALE_NORMAL = 1;
constexpr int WINDOW_SCALE_SUPERSCALAR = 2;


//----- ConsoleRunner

ConsoleRunner::ConsoleRunner(const HostConfig& config)
    : config_(config)
{
}

ConsoleRunner::~ConsoleRunner()
{
    memcard_.reset();
    if (console_) {
        vc_destroy(console_);
    }
}

bool ConsoleRunner::boot()
{
    console_ = vc_create();
    if (!console_ || !vc_initialize(console_)) {
        std::cerr << "Failed to initialize the console: "
                  << (console_ ? vc_getLastError(console_) : "out of memory") << "\n";
        return false;
    }

    if (!vc_loadRomFile(console_, config_.rombios.c_str())) {
        std::cerr << "Failed to load ROM: " << config_.rombios << ": "
                  << vc_getLastError(console_) << "\n";
        return false;
    }

    if (!config_.cartridge.empty() && !vc_loadCartridgeFile(console_, config_.cartridge.c_str())) {
        std::cerr << "Failed to load cartridge: " << config_.cartridge << ": "
                  << vc_getLastError(console_) << "\n";
        return false;
    }

    // the card is queued now and applied by the reset: in the slot at power-on
    memcard_ = std::make_unique<MemcardSlot>(console_, std::cerr);
    if (!config_.memcard.empty()
        && !memcard_->open(config_.memcard, config_.memcard_readonly, config_.memcard_size)) {
        return false;
    }

    vc_reset(console_);
    vc_resume(console_);
    return true;
}

int ConsoleRunner::run()
{
    if (!boot()) {
        return EXIT_FAILURE;
    }
    return config_.frames > 0 ? runHeadless() : runWindowed();
}

// no SDL call here, so it works without a display
int ConsoleRunner::runHeadless()
{
    for (int i = 0; i < config_.frames; ++i) {
        vc_runFrame(console_);
        memcard_->afterFrame();
    }
    memcard_->quit();

    if (vc_getState(console_) == VC_STATE_ERROR) {
        std::cerr << "Console error: " << vc_getLastError(console_) << "\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

int ConsoleRunner::runWindowed()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
        return EXIT_FAILURE;
    }

    const int scale = config_.superscalar ? WINDOW_SCALE_SUPERSCALAR : WINDOW_SCALE_NORMAL;
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    int result = EXIT_FAILURE;

    do {
        window = SDL_CreateWindow("NATOGA32", VC_VIDEO_WIDTH * scale, VC_VIDEO_HEIGHT * scale, 0);
        if (!window) {
            std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << "\n";
            break;
        }

        renderer = SDL_CreateRenderer(window, nullptr);
        if (!renderer) {
            std::cerr << "SDL_CreateRenderer failed: " << SDL_GetError() << "\n";
            break;
        }
        // vsync paces the frames; without it, wait for the rest of each 1/60 s
        const bool vsync = SDL_SetRenderVSync(renderer, 1);
        if (!vsync) {
            std::cerr << "VSync unavailable (" << SDL_GetError() << "), using a timer at "
                      << HOST_FRAMES_PER_SECOND << " fps\n";
        }
        FramePacer pacer(HOST_FRAMES_PER_SECOND);

        // SDL devices to the console inputs, default assignment (12 3.9)
        auto input = std::make_unique<InputRouter>(console_, window);

        // sound: an SDL3 stream fed after each frame; no device = silent (10 3.14)
        AudioOutput audio;
        if (!config_.no_audio) {
            if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
                audio.open();
            } else {
                std::cerr << "No audio (" << SDL_GetError() << "), running silent\n";
            }
        }
        pacer.start(SDL_GetTicksNS());

        // the texture follows the screen mode: recreated when the size changes (09 decision 40)
        uint32_t tex_w = 0, tex_h = 0;
        bool texture_failed = false;

        // F12 prefix: F12 then Q quit, R reset, E card, F12 send F12 (13 3.10)
        ShortcutPrefix shortcuts(SDLK_F12, SDLK_Q, SDLK_R, SDLK_E);
        bool drop_text = false;     // the text of a swallowed key never reaches the console

        bool running = true;
        while (running) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                if (event.type == SDL_EVENT_KEY_DOWN) {
                    if (event.key.repeat) {
                        // the repeat of a key used by the prefix, held down, is swallowed too
                        drop_text = shortcuts.armed() || shortcuts.dropRepeat(event.key.scancode);
                        if (!drop_text) {
                            input->handleEvent(event);
                        }
                        continue;
                    }
                    const Shortcut action = shortcuts.keyDown(event.key.key, SDL_GetTicksNS());
                    drop_text = action != Shortcut::Pass;
                    if (action != Shortcut::Pass && action != Shortcut::SendF12) {
                        shortcuts.swallow(event.key.scancode);
                    }
                    switch (action) {
                        case Shortcut::Pass:
                        case Shortcut::SendF12:
                            input->handleEvent(event);
                            break;
                        case Shortcut::None:
                            std::cerr << "F12: Q quit, R reset, E card, F12 send F12\n";
                            break;
                        case Shortcut::Quit:
                            running = false;
                            break;
                        case Shortcut::Reset:
                            vc_reset(console_);
                            vc_resume(console_);
                            audio.clear();
                            break;
                        case Shortcut::Eject:
                            memcard_->toggleEject();
                            break;
                        case Shortcut::Cancelled:
                            break;
                    }
                    continue;
                }
                if (event.type == SDL_EVENT_KEY_UP) {
                    shortcuts.keyUp(event.key.scancode);
                }
                if (event.type == SDL_EVENT_TEXT_INPUT && (drop_text || shortcuts.armed())) {
                    continue;
                }
                if (event.type == SDL_EVENT_DROP_FILE) {
                    if (event.drop.data) {
                        memcard_->drop(event.drop.data);
                    }
                    continue;
                }
                input->handleEvent(event);
                if (event.type == SDL_EVENT_QUIT) {
                    running = false;
                }
            }
            shortcuts.tick(SDL_GetTicksNS());
            if (!running) {
                break;
            }

            // the sound queue says how many console frames this refresh needs (0, 1 or 2):
            // 60 console frames per second of sound, whatever the display rate (10 3.14)
            const int frames = audio.framesToRun();
            for (int f = 0; f < frames; ++f) {
                vc_runFrame(console_);
                memcard_->afterFrame();
                input->afterFrame();
                audio.pushFrame(console_);
            }

            uint32_t w = 0, h = 0;
            vc_getVideoSize(console_, &w, &h);
            if (w == 0 || h == 0) {
                w = VC_VIDEO_WIDTH;
                h = VC_VIDEO_HEIGHT;
            }
            if (!texture || w != tex_w || h != tex_h) {
                if (texture) {
                    SDL_DestroyTexture(texture);
                }
                texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB565,
                                            SDL_TEXTUREACCESS_STREAMING,
                                            static_cast<int>(w), static_cast<int>(h));
                if (!texture) {
                    std::cerr << "SDL_CreateTexture failed: " << SDL_GetError() << "\n";
                    texture_failed = true;
                    break;
                }
                SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
                tex_w = w;
                tex_h = h;
            }

            const uint16_t* fb = vc_getFramebuffer(console_);
            if (fb) {
                SDL_UpdateTexture(texture, nullptr, fb, static_cast<int>(w * sizeof(uint16_t)));
            }
            SDL_RenderClear(renderer);
            SDL_RenderTexture(renderer, texture, nullptr, nullptr);
            SDL_RenderPresent(renderer);

            if (!vsync) {
                const uint64_t delay = pacer.delayAfterFrame(SDL_GetTicksNS());
                if (delay > 0) {
                    SDL_DelayPrecise(delay);
                }
            }
        }
        input.reset();
        memcard_->quit();
        if (texture_failed) {
            break;
        }
        result = EXIT_SUCCESS;
    } while (false);

    if (texture) SDL_DestroyTexture(texture);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}
