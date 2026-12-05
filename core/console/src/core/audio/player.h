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
 * @brief	Virtual Console - Audio chip: track player state (10 3.5, 3.9)
 */
#pragma once

// standard library headers
#include <array>

// program-specific headers
#include "vc/types.h"
#include "core/constants.h"
#include "core/audio/sample_voice.h"
#include "core/audio/track.h"


namespace vc {

/// Samples per tick at 120000 / BPM with the remainder carried (10 3.5, decision 25)
constexpr u32 TICK_SAMPLES_PER_BPM = 120'000;

/// One channel of a playing track
struct TrackChannel
{
    u32 voice = 0;                  //< the voice the player took for this channel
    u32 instrument = 0;             //< last instrument set (1-based), 0 = none
    bool has_header = false;        //< `header` holds a checked sample header
    SampleHeader header;
    u32 note = 0;                   //< last note played, 0-95
    i32 finetune = 0;               //< -8..7
    u32 period = 0;                 //< pitch mode 1: Amiga period
    i32 cents = 0;                  //< pitch mode 0: 1/128 semitones above the sample base note
    u32 volume = 0;                 //< 0-64
};

/// Position and timing of a playing track
struct TrackState
{
    TrackInfo info;
    u32 tick = 0;                   //< tick of the current row
    bool started = false;           //< the first tick has run
    u32 samples_left = 0;           //< samples to the next tick
    u32 remainder = 0;              //< of 120000 / BPM
    bool jump = false;              //< Bxx / Dxx seen on this row
    u32 jump_position = 0;
    u32 jump_row = 0;
    std::array<TrackChannel, AUDIO_VOICES> channels{};
};

} // namespace vc
