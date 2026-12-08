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
 * @brief	Tests - builds small N32T tracks and N32S samples in Audio RAM (10 3.8, 3.9)
 */
#pragma once

// standard library headers
#include <algorithm>
#include <iterator>
#include <vector>

// program-specific headers
#include "core/audio/fm_voice.h"
#include "core/audio/sample_voice.h"
#include "core/audio/track.h"
#include "core/constants.h"
#include "core/memory/memory.h"

namespace vc::test {

struct BuiltSample
{
    std::vector<i16> frames;
    u32 format = 1;
    u32 volume = 64;
    u32 base_note = 48;
    u32 rate = 48'000;
    u32 loop_start = 0;
    u32 loop_length = 0;
    i32 finetune = 0;
    u32 magic = SAMPLE_MAGIC;
    u32 macro_count = 0;
    std::vector<u8> macros;         //< written after the data, 4-byte aligned
    std::vector<u8> raw;            //< when set: the instrument as is (an N32F patch), the rest ignored
};

struct BuiltCell
{
    u32 note = 0;
    u32 instrument = 0;
    u32 volume = CELL_VOLUME_NONE;
    u32 effect = 0;
    u32 param = 0;
};

/// A track as a list of patterns of rows of cells; write() lays it out as N32T
struct TrackBuilder
{
    u32 pitch_mode = 0;
    u32 fm_channels = 0;
    u32 sample_channels = 1;
    u32 speed = 1;
    u32 bpm = 125;
    std::vector<u32> pans;                              //< 0-256 per channel, default 128
    std::vector<u32> orders = { 0 };
    std::vector<std::vector<std::vector<BuiltCell>>> patterns;   //< [pattern][row][channel]
    std::vector<BuiltSample> samples;                   //< instruments 1..n

    // layout offsets, set by bytes()
    u32 order_offset = 0;
    u32 pattern_offset = 0;
    u32 instrument_offset = 0;
    std::vector<u32> pattern_data;
    std::vector<u32> instrument_data;

    u32 channels() const { return fm_channels + sample_channels; }

    /// pattern p with `rows` empty rows
    std::vector<std::vector<BuiltCell>>& pattern(size_t p, u32 rows)
    {
        if (patterns.size() <= p) {
            patterns.resize(p + 1);
        }
        patterns[p].assign(rows, std::vector<BuiltCell>(channels()));
        return patterns[p];
    }

    std::vector<u8> bytes()
    {
        std::vector<u8> out(TRACK_HEADER_SIZE, 0);
        auto put8 = [&](u32 at, u32 v) { out[at] = static_cast<u8>(v); };
        auto put16 = [&](u32 at, u32 v) { put8(at, v & 0xFF); put8(at + 1, v >> 8); };
        auto put32 = [&](u32 at, u32 v) { put16(at, v & 0xFFFF); put16(at + 2, v >> 16); };
        auto grow = [&](size_t size) { const u32 at = static_cast<u32>(out.size()); out.resize(out.size() + size, 0); return at; };
        auto align = [&]() { while (out.size() % 4) out.push_back(0); };

        const u32 pan_at = grow(channels());
        for (u32 c = 0; c < channels(); c++) {
            const u32 pan = c < pans.size() ? pans[c] : 128;
            put8(pan_at + c, pan == 256 ? 255 : pan);
        }
        align();
        order_offset = grow(orders.size());
        for (size_t i = 0; i < orders.size(); i++) {
            put8(order_offset + static_cast<u32>(i), orders[i]);
        }
        align();
        pattern_offset = grow(patterns.size() * TRACK_PATTERN_ENTRY);
        instrument_offset = grow(samples.size() * 4);
        pattern_data.clear();
        for (size_t p = 0; p < patterns.size(); p++) {
            const u32 at = grow(patterns[p].size() * channels() * TRACK_CELL_SIZE);
            pattern_data.push_back(at);
            put32(pattern_offset + static_cast<u32>(p) * TRACK_PATTERN_ENTRY, at);
            put16(pattern_offset + static_cast<u32>(p) * TRACK_PATTERN_ENTRY + 4, static_cast<u32>(patterns[p].size()));
            u32 cell_at = at;
            for (const auto& row : patterns[p]) {
                for (const BuiltCell& cell : row) {
                    put8(cell_at, cell.note);
                    put8(cell_at + 1, cell.instrument);
                    put8(cell_at + 2, cell.volume);
                    put8(cell_at + 3, cell.effect);
                    put8(cell_at + 4, cell.param);
                    cell_at += TRACK_CELL_SIZE;
                }
            }
        }
        align();
        instrument_data.clear();
        for (size_t i = 0; i < samples.size(); i++) {
            const BuiltSample& s = samples[i];
            if (!s.raw.empty()) {
                const u32 at = grow(s.raw.size());
                instrument_data.push_back(at);
                put32(instrument_offset + 4 * static_cast<u32>(i), at);
                std::copy(s.raw.begin(), s.raw.end(), out.begin() + at);
                align();
                continue;
            }
            const u32 at = grow(SAMPLE_HEADER_SIZE + s.frames.size() * (s.format + 1));
            instrument_data.push_back(at);
            put32(instrument_offset + 4 * static_cast<u32>(i), at);
            put32(at, s.magic);
            put8(at + 4, 1);
            put8(at + 5, s.format);
            put8(at + 6, s.volume);
            put8(at + 7, s.base_note);
            put32(at + 8, s.rate);
            put32(at + 0x0C, static_cast<u32>(s.frames.size()));
            put32(at + 0x10, s.loop_start);
            put32(at + 0x14, s.loop_length);
            put8(at + 0x18, s.macro_count);
            put8(at + 0x19, static_cast<u32>(s.finetune));
            for (size_t f = 0; f < s.frames.size(); f++) {
                if (s.format == 0) {
                    put8(at + SAMPLE_HEADER_SIZE + static_cast<u32>(f), static_cast<u32>(s.frames[f]));
                } else {
                    put16(at + SAMPLE_HEADER_SIZE + 2 * static_cast<u32>(f), static_cast<u16>(s.frames[f]));
                }
            }
            align();
            out.insert(out.end(), s.macros.begin(), s.macros.end());
            align();
        }

        put32(0, TRACK_MAGIC);
        put8(4, 1);
        put8(5, pitch_mode);
        put8(6, fm_channels);
        put8(7, sample_channels);
        put8(8, speed);
        put8(9, bpm);
        put16(0x0A, static_cast<u32>(orders.size()));
        put16(0x0C, static_cast<u32>(patterns.size()));
        put16(0x0E, static_cast<u32>(samples.size()));
        put32(0x10, order_offset);
        put32(0x14, pattern_offset);
        put32(0x18, instrument_offset);
        put32(0x1C, static_cast<u32>(out.size()));
        return out;
    }

    /// lay the track out at `offset` of Audio RAM; returns its length
    u32 write(Memory& mem, u32 offset)
    {
        const auto data = bytes();
        for (size_t i = 0; i < data.size(); i++) {
            mem.write8(MMAP_AUDIO_RAM + offset + static_cast<u32>(i), data[i]);
        }
        return static_cast<u32>(data.size());
    }
};

/// An N32F patch (10 3.7) followed by `macros` (`macro_count` of them), as a track instrument
inline BuiltSample fmInstrument(const FmParams& p, u32 macro_count = 0, const std::vector<u8>& macros = {})
{
    BuiltSample s;
    s.raw.assign(FM_PATCH_SIZE, 0);
    const u32 magic = FM_PATCH_MAGIC;
    for (u32 i = 0; i < 4; i++) {
        s.raw[i] = static_cast<u8>(magic >> (8 * i));
    }
    const u8 header[] = { 1, p.algorithm, p.feedback, p.lfo_speed, p.pms, p.ams, static_cast<u8>(macro_count), 0 };
    std::copy(std::begin(header), std::end(header), s.raw.begin() + 4);
    for (u32 k = 0; k < 4; k++) {
        for (u32 f = 0; f < FM_OP_FIELDS; f++) {
            s.raw[FM_PATCH_HEADER_SIZE + k * FM_PATCH_OP_SIZE + f] = p.op[k][f];
        }
    }
    s.raw.insert(s.raw.end(), macros.begin(), macros.end());
    return s;
}

/// A constant 16-bit looped sample at 48 kHz, base note 48
inline BuiltSample constantSample(i16 value, size_t frames = 64)
{
    BuiltSample s;
    s.frames.assign(frames, value);
    s.loop_length = static_cast<u32>(frames);
    return s;
}

} // namespace vc::test
