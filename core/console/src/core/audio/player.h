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
 *
 * The replay follows ProTracker 2.3D (pt2-clone's pt2_replayer.c): the channel fields mirror its
 * n_* variables. The pitch is kept "period-like" (higher = lower pitch) so the ProTracker code ports
 * as is: the Amiga period in pitch mode 1, minus the pitch in 1/128 semitones (note x 128 +
 * finetune x 16) in pitch mode 0, where every ProTracker period amount counts x 8 (1/16 semitone).
 */
#pragma once

// standard library headers
#include <array>

// program-specific headers
#include "vc/types.h"
#include "core/constants.h"
#include "core/audio/fm_voice.h"
#include "core/audio/sample_voice.h"
#include "core/audio/track.h"


namespace vc {

/// Samples per tick at 120000 / BPM with the remainder carried (10 3.5, decision 25)
constexpr u32 TICK_SAMPLES_PER_BPM = 120'000;

/// One channel of a playing track
struct TrackChannel
{
    u32 voice = 0;                  //< the voice the player took for this channel
    bool sample_channel = false;

    // instrument (PT n_start / n_length)
    bool has_header = false;        //< `header` holds a checked sample header
    SampleHeader header;
    u32 start = 0;                  //< first frame played at a trigger (9xx moves it)
    u32 remaining = 0;              //< frames from `start` to the end, for 9xx
    bool past_end = false;          //< a 9xx went past the end: a trigger plays the loop only
    bool has_patch = false;         //< FM channels: `patch` holds a checked N32F patch
    FmParams patch;                 //< the channel's copy: effects 0x10-0x18 change it until the next
                                    //< instrument number (10 3.9)

    // the row being played (PT n_note, n_cmd)
    u32 note = 0;                   //< cell note: 0 none, 1-96, 97 off, 98 cut
    u32 effect = 0;
    u32 param = 0;

    i32 finetune = 0;               //< -8..7
    i32 pitch = 0;                  //< period-like pitch of the note (PT n_period)
    i32 out_pitch = 0;              //< period-like pitch last sent to the voice (PT Paula period)
    i32 volume = 64;                //< PT n_volume, 0-64
    i32 out_volume = 64;            //< volume last sent to the voice (tremolo)

    // effect memory
    i32 wanted = 0;                 //< tone portamento target
    bool has_wanted = false;
    bool porta_up = false;          //< PT n_toneportdirec: the pitch goes up (period down)
    u32 porta_speed = 0;
    u32 vibrato_cmd = 0;            //< speed << 4 | depth
    u8 vibrato_pos = 0;
    u32 tremolo_cmd = 0;
    u8 tremolo_pos = 0;
    u32 wave_control = 0;           //< bits 0-3 vibrato, 4-7 tremolo (E4x, E7x)
    u32 glissando = 0;              //< E3x
    u32 sample_offset = 0;          //< last 9xx parameter
    u32 loop_row = 0;               //< E60
    u32 loop_count = 0;

    // actions for the voice at the end of the tick
    bool trigger = false;           //< restart the sample from `trigger_start`
    u32 trigger_start = 0;
    bool trigger_past_end = false;
    bool cut = false;               //< silence the voice (cut cell)
    bool key_off = false;           //< note-off cell: FM release, a sample is cut (10 3.9)
    bool patch_changed = false;     //< `patch` changed: send it to the FM voice
    bool pan_set = false;           //< 8xx
    u32 pan = 0;
};

/// Position and timing of a playing track (PT tickReplayer globals)
struct TrackState
{
    TrackInfo info;
    u32 position = 0;               //< of the row being played
    u32 row = 0;
    u32 tick = 0;                   //< tick of the current row
    bool started = false;           //< the first tick has run
    u32 samples_left = 0;           //< samples to the next tick
    u32 remainder = 0;              //< of 120000 / BPM
    u32 pending_bpm = 0;            //< Fxx BPM, used from the next tick (PT CIA delay); 0 = none

    // the next row to read (PT song->row, modPos)
    u32 next_row = 0;
    u32 next_position = 0;
    bool ending = false;            //< the order list ran past its end: the track ends at the next row

    // flow (PT pBreakPosition, pBreakFlag, posJumpAssert, pattDelTime, pattDelTime2, doStopSong)
    u32 break_row = 0;
    bool loop_break = false;        //< E6x jumps back
    bool position_jump = false;     //< Bxx or Dxx
    bool has_jump_target = false;   //< Bxx: the position to go to
    u32 jump_target = 0;
    u32 pattern_delay = 0;
    u32 pattern_delay_left = 0;
    bool stop = false;              //< F00

    // requests for the player registers
    u32 new_speed = 0;              //< Fxx speed, 0 = none
    bool has_marker = false;
    u32 marker = 0;

    std::array<TrackChannel, AUDIO_VOICES> channels{};
};

/// The ProTracker 2.3D replay of one channel (player.cpp); tick 0 of a row read from the pattern
void replayRow(TrackChannel& ch, TrackState& song, const TrackCell& cell);

/// A tick with no row read: ticks 1+ of a row and the repeated tick 0s of a pattern delay
void replayTick(TrackChannel& ch, TrackState& song);

/// FM pitch in 1/128 semitones for the period-like pitch `pitch` (pitch mode of `info`)
i32 fmPitch(const TrackInfo& info, i32 pitch);

/// Step of the voice for the period-like pitch `pitch` (pitch mode of `info`, sample `header`), raised by
/// the macro pitch `macro128` (1/128 semitones). Mode 0 adds it to the note, as a game voice does; mode 1
/// scales the period's step (10 3.9)
u64 replayStep(const TrackInfo& info, const SampleHeader& header, i32 pitch, i32 macro128 = 0);

} // namespace vc
