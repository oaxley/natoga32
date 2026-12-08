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
 * @brief	Virtual Console host - audio output implementation (10 3.14)
 */

// standard library headers
#include <iostream>

// SDL3
#include <SDL3/SDL.h>

// program-specific headers
#include "audio_output.h"


AudioOutput::~AudioOutput()
{
    close();
}

bool AudioOutput::open()
{
    close();
    const SDL_AudioSpec spec = { SDL_AUDIO_S16, AUDIO_OUTPUT_CHANNELS, AUDIO_OUTPUT_RATE };
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream_) {
        std::cerr << "No audio output (" << SDL_GetError() << "), running silent\n";
        return false;
    }
    // the device starts paused
    if (!SDL_ResumeAudioStreamDevice(stream_)) {
        std::cerr << "Audio device did not start (" << SDL_GetError() << "), running silent\n";
        close();
        return false;
    }
    return true;
}

void AudioOutput::close()
{
    if (stream_) {
        SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }
}

void AudioOutput::clear()
{
    if (stream_) {
        SDL_ClearAudioStream(stream_);
    }
}

int AudioOutput::framesToRun() const
{
    return stream_ ? consoleFramesToRun(SDL_GetAudioStreamQueued(stream_)) : 1;
}

void AudioOutput::pushFrame(VC_Console_t* console)
{
    if (stream_ && audioQueueTooLong(SDL_GetAudioStreamQueued(stream_))) {
        SDL_ClearAudioStream(stream_);
    }
    const size_t max_frames = buffer_.size() / AUDIO_OUTPUT_CHANNELS;
    size_t frames = 0;
    while ((frames = vc_getAudioSamples(console, buffer_.data(), max_frames)) > 0) {
        if (stream_) {
            SDL_PutAudioStreamData(stream_, buffer_.data(), static_cast<int>(frames * AUDIO_FRAME_BYTES));
        }
    }
}
