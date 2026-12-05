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
 * @brief	Virtual Console host - audio output: the console samples to an SDL3 stream (10 3.14)
 */
#pragma once

// standard library headers
#include <cstddef>
#include <cstdint>
#include <vector>

// program-specific headers
#include <vc/vc.h>

struct SDL_AudioStream;


//----- constants

constexpr int AUDIO_OUTPUT_RATE = 48'000;                   // AUDIO_SAMPLE_RATE
constexpr int AUDIO_OUTPUT_CHANNELS = 2;
constexpr size_t AUDIO_FRAME_BYTES = AUDIO_OUTPUT_CHANNELS * sizeof(int16_t);
constexpr size_t AUDIO_FRAMES_PER_VIDEO_FRAME = 800;
constexpr size_t AUDIO_MAX_QUEUED_FRAMES = 4 * AUDIO_FRAMES_PER_VIDEO_FRAME;   // 3,200 (decision 32)

// More than AUDIO_MAX_QUEUED_FRAMES waiting in the stream: the host clears it before the next push,
// so the latency stays at about 67 ms after a stall (10 3.14). A negative count (SDL error) keeps it
inline bool audioQueueTooLong(int queued_bytes)
{
    return queued_bytes > static_cast<int>(AUDIO_MAX_QUEUED_FRAMES * AUDIO_FRAME_BYTES);
}


//----- AudioOutput
//
// Opens the default playback device as an S16 stereo 48 kHz stream. After each vc_runFrame,
// pushFrame() moves the frame's samples from the console to the stream; SDL's thread plays
// them. No device (or a failed open): the host runs silent, the samples are still taken.
class AudioOutput
{
public:
    AudioOutput() = default;
    ~AudioOutput();

    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    // open the device; false = silent (the reason goes to stderr). Needs SDL_INIT_AUDIO
    bool open();
    void close();
    bool isOpen() const { return stream_ != nullptr; }

    // take every pending sample from the console and queue them (or drop them when silent)
    void pushFrame(VC_Console_t* console);

    // drop what is queued and not played yet (console reset)
    void clear();

private:
    SDL_AudioStream* stream_ = nullptr;
    std::vector<int16_t> buffer_ = std::vector<int16_t>(2 * AUDIO_FRAMES_PER_VIDEO_FRAME * 2);
};
