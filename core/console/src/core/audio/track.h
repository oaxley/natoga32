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
 * @brief	Virtual Console - Audio chip: N32T track format, its check, pitch helpers (10 3.9)
 */
#pragma once

// program-specific headers
#include "vc/types.h"


namespace vc {

class Memory;

constexpr u32 TRACK_MAGIC = 0x5432'334E;            //< "N32T" little-endian
constexpr u32 TRACK_HEADER_SIZE = 0x20;
constexpr u32 TRACK_CELL_SIZE = 5;
constexpr u32 TRACK_PATTERN_ENTRY = 8;

// pattern cell values (10 3.9)
constexpr u32 CELL_NOTE_NONE = 0;
constexpr u32 CELL_NOTE_OFF = 97;
constexpr u32 CELL_NOTE_CUT = 98;
constexpr u32 CELL_VOLUME_NONE = 255;

constexpr u32 PITCH_MODE_SEMITONES = 0;
constexpr u32 PITCH_MODE_AMIGA = 1;

/// Fields of a checked track header; offsets relative to the track start
struct TrackInfo
{
    u32 offset = 0;             //< of the track in Audio RAM
    u32 pitch_mode = 0;
    u32 fm_channels = 0;
    u32 sample_channels = 0;
    u32 speed = 0;
    u32 bpm = 0;
    u32 orders = 0;
    u32 patterns = 0;
    u32 instruments = 0;
    u32 order_offset = 0;
    u32 pattern_offset = 0;
    u32 instrument_offset = 0;
    u32 length = 0;

    u32 channels() const { return fm_channels + sample_channels; }
};

struct TrackCell
{
    u32 note = 0;               //< 0 none, 1-96 = note 0-95, 97 off, 98 cut
    u32 instrument = 0;         //< 1-255, 0 none
    u32 volume = CELL_VOLUME_NONE;
    u32 effect = 0;
    u32 param = 0;
};

/// The whole check at play (10 3.9): AUDIO_ERR_OK, RANGE (header or length past Audio RAM) or DATA
u32 checkTrack(const Memory& mem, u32 offset, TrackInfo& info);

/// Pattern number at order position `position`
u32 trackOrder(const Memory& mem, const TrackInfo& info, u32 position);

/// Row count of pattern `pattern`
u32 trackPatternRows(const Memory& mem, const TrackInfo& info, u32 pattern);

/// Cell of channel `channel` at `row` of `pattern`
TrackCell trackCell(const Memory& mem, const TrackInfo& info, u32 pattern, u32 row, u32 channel);

/// Offset in Audio RAM of instrument `instrument` (1-based)
u32 trackInstrument(const Memory& mem, const TrackInfo& info, u32 instrument);

/// Initial pan of channel `channel` (0-256)
u32 trackPan(const Memory& mem, const TrackInfo& info, u32 channel);

/// Amiga period of note 0-95 with a finetune -8..7: the ProTracker 2.3D tables for notes 36-71
/// (PT C-1 = note 36), halved or doubled per octave outside, clamped to 28..6848 (10 3.9)
u32 notePeriod(u32 note, i32 finetune);

/// Output-sample step in frames, 32.32, of an Amiga period: 3546895 / period Hz (PAL)
u64 periodStep(u32 period);

/// Pitch of the Amiga period `period` in 1/128 semitones for an FM channel: 36 x 128 + 1536 x log2(856 /
/// period), the nearest step of the note table (10 3.9 pitch mode 1)
i32 periodPitch128(u32 period);

} // namespace vc
