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
 * @brief	Virtual Console - Audio chip: N32T track check and pitch helpers (10 3.9)
 */

// standard library headers
#include <algorithm>
#include <array>
#include <vector>

// program-specific headers
#include "core/audio/track.h"
#include "core/audio/audio.h"
#include "core/audio/note_table.h"
#include "core/audio/fm_voice.h"
#include "core/audio/macro.h"
#include "core/audio/sample_voice.h"
#include "core/memory.h"


namespace vc {

namespace {

constexpr u32 TRACK_VERSION = 1;
constexpr u32 FM_CHANNELS_MAX = 8;
constexpr u32 SAMPLE_CHANNELS_MAX = 16;
constexpr u32 ROWS_MAX = 256;
constexpr u32 ORDERS_MAX = 256;
constexpr u32 PATTERNS_MAX = 256;
constexpr u32 INSTRUMENTS_MAX = 255;
constexpr u32 CELL_VOLUME_MAX = 64;
constexpr u32 PERIOD_MIN = 28;
constexpr u32 PERIOD_MAX = 6848;
constexpr u64 PAL_CLOCK = 3'546'895;

// ProTracker 2.3D period tables, finetune 0..7 then -8..-1, notes C-1..B-3 (PT order)
constexpr std::array<std::array<u16, 36>, 16> PT_PERIODS = {{
    { 856,808,762,720,678,640,604,570,538,508,480,453, 428,404,381,360,339,320,302,285,269,254,240,226, 214,202,190,180,170,160,151,143,135,127,120,113 },
    { 850,802,757,715,674,637,601,567,535,505,477,450, 425,401,379,357,337,318,300,284,268,253,239,225, 213,201,189,179,169,159,150,142,134,126,119,113 },
    { 844,796,752,709,670,632,597,563,532,502,474,447, 422,398,376,355,335,316,298,282,266,251,237,224, 211,199,188,177,167,158,149,141,133,125,118,112 },
    { 838,791,746,704,665,628,592,559,528,498,470,444, 419,395,373,352,332,314,296,280,264,249,235,222, 209,198,187,176,166,157,148,140,132,125,118,111 },
    { 832,785,741,699,660,623,588,555,524,495,467,441, 416,392,370,350,330,312,294,278,262,247,233,220, 208,196,185,175,165,156,147,139,131,124,117,110 },
    { 826,779,736,694,655,619,584,551,520,491,463,437, 413,390,368,347,328,309,292,276,260,245,232,219, 206,195,184,174,164,155,146,138,130,123,116,109 },
    { 820,774,730,689,651,614,580,547,516,487,460,434, 410,387,365,345,325,307,290,274,258,244,230,217, 205,193,183,172,163,154,145,137,129,122,115,109 },
    { 814,768,725,684,646,610,575,543,513,484,457,431, 407,384,363,342,323,305,288,272,256,242,228,216, 204,192,181,171,161,152,144,136,128,121,114,108 },
    { 907,856,808,762,720,678,640,604,570,538,508,480, 453,428,404,381,360,339,320,302,285,269,254,240, 226,214,202,190,180,170,160,151,143,135,127,120 },
    { 900,850,802,757,715,675,636,601,567,535,505,477, 450,425,401,379,357,337,318,300,284,268,253,238, 225,212,200,189,179,169,159,150,142,134,126,119 },
    { 894,844,796,752,709,670,632,597,563,532,502,474, 447,422,398,376,355,335,316,298,282,266,251,237, 223,211,199,188,177,167,158,149,141,133,125,118 },
    { 887,838,791,746,704,665,628,592,559,528,498,470, 444,419,395,373,352,332,314,296,280,264,249,235, 222,209,198,187,176,166,157,148,140,132,125,118 },
    { 881,832,785,741,699,660,623,588,555,524,494,467, 441,416,392,370,350,330,312,294,278,262,247,233, 220,208,196,185,175,165,156,147,139,131,123,117 },
    { 875,826,779,736,694,655,619,584,551,520,491,463, 437,413,390,368,347,328,309,292,276,260,245,232, 219,206,195,184,174,164,155,146,138,130,123,116 },
    { 868,820,774,730,689,651,614,580,547,516,487,460, 434,410,387,365,345,325,307,290,274,258,244,230, 217,205,193,183,172,163,154,145,137,129,122,115 },
    { 862,814,768,725,684,646,610,575,543,513,484,457, 431,407,384,363,342,323,305,288,272,256,242,228, 216,203,192,181,171,161,152,144,136,128,121,114 },
}};

constexpr u32 PT_FIRST_NOTE = 36;                   //< PT C-1

u16 read16(const Memory& mem, u32 offset)
{
    return static_cast<u16>(audioRead8(mem, offset) | audioRead8(mem, offset + 1) << 8);
}

bool inside(const TrackInfo& info, u64 relative, u64 size)
{
    return relative + size <= info.length;
}

} // namespace


u32 checkTrack(const Memory& mem, u32 offset, TrackInfo& out)
{
    if (static_cast<u64>(offset) + TRACK_HEADER_SIZE > AUDIO_RAM_SIZE) {
        return AUDIO_ERR_RANGE;
    }
    if (audioRead32(mem, offset) != TRACK_MAGIC || audioRead8(mem, offset + 4) != TRACK_VERSION) {
        return AUDIO_ERR_DATA;
    }

    TrackInfo info;
    info.offset = offset;
    info.pitch_mode = audioRead8(mem, offset + 5);
    info.fm_channels = audioRead8(mem, offset + 6);
    info.sample_channels = audioRead8(mem, offset + 7);
    info.speed = audioRead8(mem, offset + 8);
    info.bpm = audioRead8(mem, offset + 9);
    info.orders = read16(mem, offset + 0x0A);
    info.patterns = read16(mem, offset + 0x0C);
    info.instruments = read16(mem, offset + 0x0E);
    info.order_offset = audioRead32(mem, offset + 0x10);
    info.pattern_offset = audioRead32(mem, offset + 0x14);
    info.instrument_offset = audioRead32(mem, offset + 0x18);
    info.length = audioRead32(mem, offset + 0x1C);

    if (info.pitch_mode > PITCH_MODE_AMIGA || info.fm_channels > FM_CHANNELS_MAX
        || info.sample_channels > SAMPLE_CHANNELS_MAX || info.channels() == 0
        || info.speed < 1 || info.speed > 31 || info.bpm < 32
        || info.orders < 1 || info.orders > ORDERS_MAX || info.patterns < 1 || info.patterns > PATTERNS_MAX
        || info.instruments > INSTRUMENTS_MAX) {
        return AUDIO_ERR_DATA;
    }
    if (static_cast<u64>(offset) + info.length > AUDIO_RAM_SIZE) {
        return AUDIO_ERR_RANGE;
    }
    const u32 pan_bytes = (info.channels() + 3) & ~3u;
    if (!inside(info, 0, TRACK_HEADER_SIZE + pan_bytes)
        || !inside(info, info.order_offset, info.orders)
        || !inside(info, info.pattern_offset, static_cast<u64>(info.patterns) * TRACK_PATTERN_ENTRY)
        || !inside(info, info.instrument_offset, static_cast<u64>(info.instruments) * 4)) {
        return AUDIO_ERR_DATA;
    }

    for (u32 i = 0; i < info.orders; i++) {
        if (trackOrder(mem, info, i) >= info.patterns) {
            return AUDIO_ERR_DATA;
        }
    }
    for (u32 i = 1; i <= info.instruments; i++) {
        const u32 relative = audioRead32(mem, offset + info.instrument_offset + 4 * (i - 1));
        if (!inside(info, relative, 4)) {
            return AUDIO_ERR_DATA;
        }
    }

    // every cell in range; note which channels kinds use each instrument
    std::vector<u8> used_by_fm(info.instruments + 1, 0);
    std::vector<u8> used_by_sample(info.instruments + 1, 0);
    for (u32 p = 0; p < info.patterns; p++) {
        const u32 entry = offset + info.pattern_offset + p * TRACK_PATTERN_ENTRY;
        const u32 relative = audioRead32(mem, entry);
        const u32 rows = read16(mem, entry + 4);
        if (rows < 1 || rows > ROWS_MAX || read16(mem, entry + 6) != 0
            || !inside(info, relative, static_cast<u64>(rows) * info.channels() * TRACK_CELL_SIZE)) {
            return AUDIO_ERR_DATA;
        }
        for (u32 row = 0; row < rows; row++) {
            for (u32 c = 0; c < info.channels(); c++) {
                const TrackCell cell = trackCell(mem, info, p, row, c);
                if (cell.note > CELL_NOTE_CUT || cell.instrument > info.instruments
                    || (cell.volume > CELL_VOLUME_MAX && cell.volume != CELL_VOLUME_NONE)) {
                    return AUDIO_ERR_DATA;
                }
                (c < info.fm_channels ? used_by_fm : used_by_sample)[cell.instrument] = 1;
            }
        }
    }

    // instruments of the right kind for the channels that use them, wholly inside the track
    for (u32 i = 1; i <= info.instruments; i++) {
        const u32 at = trackInstrument(mem, info, i);
        // the header, the data and the macros (10 3.9) all inside the track
        if (used_by_sample[i]) {
            SampleHeader header;
            if (readSampleHeader(mem, at, header) != AUDIO_ERR_OK) {
                return AUDIO_ERR_DATA;
            }
            u64 end = static_cast<u64>(at - offset) + SAMPLE_HEADER_SIZE
                    + static_cast<u64>(header.length) * (header.format + 1);
            if (header.macros > 0) {
                MacroSet set;
                u32 macros_end = 0;
                const u32 macros_at = (at + SAMPLE_HEADER_SIZE + header.length * (header.format + 1) + 3) & ~3u;
                readMacros(mem, macros_at, header.macros, false, set, macros_end);
                end = macros_end - offset;
            }
            if (end > info.length) {
                return AUDIO_ERR_DATA;
            }
        }
        if (used_by_fm[i]) {
            FmParams params;
            if (readFmPatch(mem, at, params) != AUDIO_ERR_OK) {
                return AUDIO_ERR_DATA;
            }
            MacroSet set;
            u32 end = 0;
            readMacros(mem, at + FM_PATCH_SIZE, params.macros, true, set, end);
            if (static_cast<u64>(end) - offset > info.length) {
                return AUDIO_ERR_DATA;
            }
        }
    }

    out = info;
    return AUDIO_ERR_OK;
}

u32 trackOrder(const Memory& mem, const TrackInfo& info, u32 position)
{
    return audioRead8(mem, info.offset + info.order_offset + position);
}

u32 trackPatternRows(const Memory& mem, const TrackInfo& info, u32 pattern)
{
    return read16(mem, info.offset + info.pattern_offset + pattern * TRACK_PATTERN_ENTRY + 4);
}

TrackCell trackCell(const Memory& mem, const TrackInfo& info, u32 pattern, u32 row, u32 channel)
{
    const u32 data = info.offset + audioRead32(mem, info.offset + info.pattern_offset + pattern * TRACK_PATTERN_ENTRY);
    const u32 at = data + (row * info.channels() + channel) * TRACK_CELL_SIZE;
    return TrackCell{ audioRead8(mem, at), audioRead8(mem, at + 1), audioRead8(mem, at + 2),
                      audioRead8(mem, at + 3), audioRead8(mem, at + 4) };
}

u32 trackInstrument(const Memory& mem, const TrackInfo& info, u32 instrument)
{
    return info.offset + audioRead32(mem, info.offset + info.instrument_offset + 4 * (instrument - 1));
}

u32 trackPan(const Memory& mem, const TrackInfo& info, u32 channel)
{
    const u32 stored = audioRead8(mem, info.offset + TRACK_HEADER_SIZE + channel);
    return stored == 255 ? 256 : stored;
}

u32 notePeriod(u32 note, i32 finetune)
{
    const auto& table = PT_PERIODS[static_cast<u32>(finetune) & 0xF];
    const i32 from_c1 = static_cast<i32>(note) - static_cast<i32>(PT_FIRST_NOTE);
    u32 period;
    if (from_c1 < 0) {
        const i32 octaves = (-from_c1 + 11) / 12;
        period = static_cast<u32>(table[static_cast<size_t>(from_c1 + 12 * octaves)]) << octaves;
    } else if (from_c1 < 36) {
        period = table[static_cast<size_t>(from_c1)];
    } else {
        const i32 octaves = (from_c1 - 24) / 12;
        period = table[static_cast<size_t>(from_c1 - 12 * octaves)] >> octaves;
    }
    return std::clamp(period, PERIOD_MIN, PERIOD_MAX);
}

u64 periodStep(u32 period)
{
    return (PAL_CLOCK << 32) / (static_cast<u64>(period) * AUDIO_SAMPLE_RATE);
}

i32 periodPitch128(u32 period)
{
    // x = 856 / period as 24.40; normalised to [2^31, 2^32) it is 2^q x NOTE_PITCH[r] / 2^31
    constexpr u32 C1_PERIOD = 856;
    constexpr u32 X_SHIFT = 40;
    period = std::clamp(period, PERIOD_MIN, PERIOD_MAX);
    u64 x = (static_cast<u64>(C1_PERIOD) << X_SHIFT) / period;
    i32 q = static_cast<i32>(NOTE_PITCH_SHIFT) - static_cast<i32>(X_SHIFT);   //< octaves above C-1
    while (x >= (u64{1} << (NOTE_PITCH_SHIFT + 1))) {          // periods <= 6848: x >= 2^37, shifts right only
        x >>= 1;
        ++q;
    }
    // the last table step at or below x, then the nearer of it and the next (2^32 past the table)
    const auto it = std::upper_bound(NOTE_PITCH.begin(), NOTE_PITCH.end(), static_cast<u32>(x));
    i32 r = static_cast<i32>(it - NOTE_PITCH.begin()) - 1;
    const u64 below = NOTE_PITCH[static_cast<size_t>(r)];
    const u64 above = r + 1 < NOTE_STEPS_PER_OCTAVE ? NOTE_PITCH[static_cast<size_t>(r + 1)] : u64{1} << 32;
    if (above - x < x - below) {
        ++r;
    }
    return static_cast<i32>(PT_FIRST_NOTE) * 128 + q * NOTE_STEPS_PER_OCTAVE + r;
}

} // namespace vc
