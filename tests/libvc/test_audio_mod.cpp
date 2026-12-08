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
 * @brief	Tests - a MOD converted by n32pack, played by the chip, against ProTracker 2.3D (10 section 5).
 *          tests/data/mod_effects.n32t is written by n32pack's TestModEffectsGolden (effectsMod there);
 *          the expected values are worked out by hand from pt2-clone's pt2_replayer.c
 */

#include <catch2/catch_all.hpp>

#include <fstream>
#include <iterator>
#include <vector>

#include "core/audio/audio.h"
#include "core/memory/memory.h"

using namespace vc;

namespace {

constexpr u32 TRACK_AT = 0x4000;

std::vector<u8> readFixture()
{
    std::ifstream file(VC_MOD_EFFECTS_PATH, std::ios::binary);
    REQUIRE( file.good() );
    return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
}

u32 wr(Audio& a, Memory& mem, u32 offset, u32 value) {
    u32 event = 0;
    REQUIRE( a.writeRegister(offset, 4, value, mem, event) );
    return event;
}

u32 rd(const Audio& a, u32 offset) {
    u32 value = 0;
    REQUIRE( a.readRegister(offset, 4, value) );
    return value;
}

} // namespace


TEST_CASE("MOD: a converted track plays as ProTracker 2.3D (10 3.9, section 5)", "[audio][player][mod]") {
    const std::vector<u8> track = readFixture();
    Audio a;
    Memory mem;
    for (size_t i = 0; i < track.size(); i++) {
        mem.write8(MMAP_AUDIO_RAM + TRACK_AT + static_cast<u32>(i), track[i]);
    }
    wr(a, mem, AUDIO_PLAYER_BASE + PLAY_TRACK, TRACK_AT);
    REQUIRE( wr(a, mem, AUDIO_PLAYER_BASE + PLAY_CTL, PLAY_CTL_PLAY) == 0 );
    REQUIRE( rd(a, AUDIO_PLAYER_BASE + PLAY_VOICES) == 0xF00 );            // 4 channels
    REQUIRE( rd(a, AUDIO_PLAYER_BASE + PLAY_TEMPO) == (125 | 6 << 8) );
    REQUIRE( rd(a, AUDIO_VOICE_BASE + 9 * AUDIO_VOICE_SIZE + VOICE_PAN) == 192 );

    // channel 0, 6 ticks a row: the period sent to the voice, then the volume
    struct Row { std::vector<i32> period; i32 volume; };
    const std::vector<Row> expected = {
        { { 428, 339, 285, 428, 339, 285 }, 48 },          // C-2 047 arpeggio
        { { 428, 425, 422, 419, 416, 413 }, 48 },          // 103
        { { 413, 418, 423, 428, 433, 438 }, 48 },          // 205
        { { 438, 434, 430, 426, 422, 418 }, 48 },          // D-2 304: toward 381
        { { 418, 418, 422, 426, 429, 429 }, 48 },          // 446 vibrato
        { { 418, 418, 418, 418, 418, 418 }, -1 },          // A02 (volumes below)
        { { 418, 418, 418, 418, 418, 418 }, 38 },          // E60
        { { 418, 418, 418, 418, 418, 418 }, 38 },          // E61: back to row 6 once
        { { 418, 418, 418, 418, 418, 418 }, 38 },
        { { 418, 418, 418, 418, 418, 418 }, 38 },
        { { 418, 418, 217, 217, 217, 217 }, 64 },          // C-3 finetune -2 (217), ED2
        { { 217, 217, 217, 217, 217, 217 }, 64 },          // E93
        { { 217, 217, 217, 217, 217, 217 }, 64 },          // 980: past the end, the loop
        { { 217, 217, 217, 217, 217, 217 }, 64 },          // E85: marker 5
        { { 217, 217, 217, 217, 217, 217 }, 64 },          // D10: position 1, row 10
        { { 217, 217, 217, 217, 217, 217 }, 64 },          // B02: past the order list
    };
    const std::vector<i32> slide_volumes = { 48, 46, 44, 42, 40, 38 };

    size_t tick = 0;
    for (size_t r = 0; r < expected.size(); r++) {
        for (size_t t = 0; t < 6; t++, tick++) {
            for (size_t i = 0; i < (tick == 0 ? 1u : 960u); i++) {
                REQUIRE( a.step(mem) == 0 );
            }
            const TrackChannel& ch = a.trackChannel(0, 0);
            CAPTURE(r, t);
            REQUIRE( ch.out_pitch == expected[r].period[t] );
            REQUIRE( ch.out_volume == (expected[r].volume < 0 ? slide_volumes[t] : expected[r].volume) );
            REQUIRE( a.trackChannel(0, 1).out_volume == 64 );
        }
        if (r == 13) {
            REQUIRE( rd(a, AUDIO_PLAYER_BASE + PLAY_MARKER) == 5 );
        }
        if (r == 15) {
            REQUIRE( (rd(a, AUDIO_PLAYER_BASE + PLAY_STATUS) >> 16) == (10u << 8 | 1u) );   // position 1, row 10
        }
    }
    // the end: 16 rows x 6 ticks x 960 samples
    u32 ended = 0;
    for (int i = 0; i < 960 && ended == 0; i++) {
        ended = a.step(mem);
        if (ended) {
            REQUIRE( i == 959 );
        }
    }
    REQUIRE( ended == 1 );
}
