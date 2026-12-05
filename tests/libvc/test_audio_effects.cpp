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
 * @brief	Tests - audio chip track player: ProTracker 2.3D effects (10 3.9). The expected values are
 *          worked out by hand from pt2-clone's pt2_replayer.c
 */

#include <catch2/catch_all.hpp>

#include "audio_track_builder.h"
#include "core/audio/audio.h"
#include "vc/events.h"

using namespace vc;
using namespace vc::test;

namespace {

constexpr u32 TRACK_AT = 0x1000;
constexpr u32 C1 = 37;                                  //< cell note of PT C-1 (note 36), period 856
constexpr u32 D1 = 39;                                  //< PT D-1, period 762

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

void play(Audio& a, Memory& mem) {
    wr(a, mem, AUDIO_PLAYER_BASE + PLAY_TRACK, TRACK_AT);
    wr(a, mem, AUDIO_PLAYER_BASE + PLAY_ORDER, 0);
    REQUIRE( wr(a, mem, AUDIO_PLAYER_BASE + PLAY_CTL, PLAY_CTL_PLAY) == 0 );
}

/// pitch mode 1, speed `speed`, one looped constant sample
TrackBuilder amigaTrack(u32 speed, u32 rows)
{
    TrackBuilder t;
    t.pitch_mode = PITCH_MODE_AMIGA;
    t.speed = speed;
    t.samples.push_back(constantSample(6400));
    t.pattern(0, rows);
    return t;
}

/// a non-looped ramp: frame i = 10 x i, 48 kHz at base note 48 (cell note 49 = 1 frame per sample)
BuiltSample rampSample(size_t frames = 3000)
{
    BuiltSample s;
    for (size_t i = 0; i < frames; i++) {
        s.frames.push_back(static_cast<i16>(10 * i));
    }
    return s;
}

struct Tick { i32 pitch; i32 volume; };

/// run the track tick by tick (960 samples at 125 BPM); channel 0's pitch and volume after each tick
std::vector<Tick> ticks(Audio& a, Memory& mem, size_t count)
{
    std::vector<Tick> out;
    for (size_t t = 0; t < count; t++) {
        const size_t samples = t == 0 ? 1 : 960;
        for (size_t i = 0; i < samples; i++) {
            a.step(mem);
        }
        std::vector<i16> drop(2 * a.pendingFrames());
        a.takeSamples(drop.data(), a.pendingFrames());
        const TrackChannel& ch = a.trackChannel(0, 0);
        out.push_back({ ch.out_pitch, ch.out_volume });
    }
    return out;
}

std::vector<i32> pitches(Audio& a, Memory& mem, size_t count)
{
    std::vector<i32> out;
    for (const Tick& t : ticks(a, mem, count)) {
        out.push_back(t.pitch);
    }
    return out;
}

std::vector<i32> volumes(Audio& a, Memory& mem, size_t count)
{
    std::vector<i32> out;
    for (const Tick& t : ticks(a, mem, count)) {
        out.push_back(t.volume);
    }
    return out;
}

/// left output of every sample from now on, `count` of them
std::vector<i32> outputs(Audio& a, Memory& mem, size_t count)
{
    std::vector<i32> out;
    for (size_t i = 0; i < count; i++) {
        a.step(mem);
        i16 frame[2];
        REQUIRE( a.takeSamples(frame, 1) == 1 );
        out.push_back(frame[0]);
    }
    return out;
}

using V = std::vector<i32>;

} // namespace


TEST_CASE("Effects: pitch, pitch mode 1 (10 3.9, PT 2.3D)", "[audio][player][effects]") {
    Audio a;
    Memory mem;
    TrackBuilder t = amigaTrack(4, 4);
    auto& rows = t.patterns[0];

    SECTION("0xy arpeggio: base, +x, +y semitones by tick") {
        rows[0][0] = BuiltCell{ C1, 1, CELL_VOLUME_NONE, 0x0, 0x37 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( pitches(a, mem, 5) == V{ 856, 720, 570, 856, 856 } );
    }
    SECTION("1xx / 2xx slides from tick 1; E1x / E2x on tick 0 only") {
        rows[0][0] = BuiltCell{ C1, 1, CELL_VOLUME_NONE, 0x1, 0x10 };
        rows[1][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0x2, 0x08 };
        rows[2][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0xE, 0x13 };
        rows[3][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0xE, 0x25 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( pitches(a, mem, 16) == V{ 856, 840, 824, 808,  808, 816, 824, 832,  829, 829, 829, 829,
                                           834, 834, 834, 834 } );
    }
    SECTION("slides go past ProTracker's 113..856, clamped to 28..6848") {
        rows[0][0] = BuiltCell{ C1, 1, CELL_VOLUME_NONE, 0x2, 0xFF };
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( pitches(a, mem, 4) == V{ 856, 1111, 1366, 1621 } );
        t.speed = 31;
        rows[0][0] = BuiltCell{ 85, 1, CELL_VOLUME_NONE, 0x1, 0x20 };      // note 84: 856 >> 4 = 53
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( pitches(a, mem, 3) == V{ 53, 28, 28 } );
    }
    SECTION("3xx tone portamento: the note is not triggered, slides to it, memory") {
        rows[0][0] = BuiltCell{ C1, 1 };
        rows[1][0] = BuiltCell{ D1, 0, CELL_VOLUME_NONE, 0x3, 0x20 };
        rows[2][0] = BuiltCell{ C1, 0, CELL_VOLUME_NONE, 0x3, 0x00 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( pitches(a, mem, 12) == V{ 856, 856, 856, 856,  856, 824, 792, 762,  762, 794, 826, 856 } );
    }
    SECTION("E3x glissando: tone portamento in semitones") {
        rows[0][0] = BuiltCell{ C1, 1, CELL_VOLUME_NONE, 0xE, 0x31 };
        rows[1][0] = BuiltCell{ D1, 0, CELL_VOLUME_NONE, 0x3, 0x20 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( pitches(a, mem, 8) == V{ 856, 856, 856, 856,  856, 808, 762, 762 } );
    }
    SECTION("4xy vibrato: sine, from tick 1, position kept between rows; E4x waveforms") {
        rows[0][0] = BuiltCell{ C1, 1, CELL_VOLUME_NONE, 0x4, 0x48 };
        rows[1][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0x4, 0x00 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        // positions 0, 16, 32 then 48, 64, 80: sine 0, 0x61, 0xB4, 0xEB, 0xFF, 0xEB, x 8 >> 7
        REQUIRE( pitches(a, mem, 8) == V{ 856, 856, 862, 867,  856, 870, 871, 870 } );

        rows[0][0].param = 0xF8;                        // speed 15: position + 60 a tick
        rows[1][0] = BuiltCell{};
        t.write(mem, TRACK_AT);
        play(a, mem);
        // positions 0, 60, 120: sine index 0, 15 (0xFD), 30 (0x31)
        REQUIRE( pitches(a, mem, 5) == V{ 856, 856, 871, 859, 856 } );

        t.patterns[0][0][0] = BuiltCell{ C1, 1, CELL_VOLUME_NONE, 0xE, 0x42 };    // square
        t.patterns[0][1][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0x4, 0xF8 };
        t.patterns[0][2][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0x4, 0x00 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        // square: 255 x 8 >> 7 = 15, + below position 128 (0, 60, 120), - from it (180); row 2 goes on
        REQUIRE( pitches(a, mem, 10) == V{ 856, 856, 856, 856,  856, 871, 871, 871,  856, 841 } );
    }
    SECTION("E5x finetune for the note; the sample finetune by default") {
        rows[0][0] = BuiltCell{ C1, 1, CELL_VOLUME_NONE, 0xE, 0x5F };
        rows[1][0] = BuiltCell{ C1, 1 };
        t.samples[0].finetune = 7;
        t.write(mem, TRACK_AT);
        play(a, mem);
        const V p = pitches(a, mem, 5);
        REQUIRE( p[0] == 862 );
        REQUIRE( p[4] == 814 );
    }
}

TEST_CASE("Effects: pitch mode 0 counts 1/16 semitone per unit (10 3.9)", "[audio][player][effects]") {
    Audio a;
    Memory mem;
    TrackBuilder t;
    t.speed = 3;
    t.samples.push_back(constantSample(6400));
    auto& rows = t.pattern(0, 2);
    rows[0][0] = BuiltCell{ 49, 1, CELL_VOLUME_NONE, 0x1, 0x02 };
    rows[1][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0x0, 0x0C };
    t.write(mem, TRACK_AT);
    play(a, mem);
    const i32 base = -48 * 128;
    // 2 x 1/16 semitone = 16 x 1/128 a tick; then the arpeggio from the note at or above the slid pitch
    // (ProTracker's table search: 48.25 -> 49), an octave above on tick 2
    REQUIRE( pitches(a, mem, 6) == V{ base, base - 16, base - 32,  base - 32, -49 * 128, -(49 + 12) * 128 } );
}

TEST_CASE("Effects: volume (10 3.9, PT 2.3D)", "[audio][player][effects]") {
    Audio a;
    Memory mem;
    TrackBuilder t = amigaTrack(4, 4);
    auto& rows = t.patterns[0];

    SECTION("Axy slides from tick 1, x first; 5xy and 6xy slide too; EAx / EBx on tick 0") {
        rows[0][0] = BuiltCell{ C1, 1, 32, 0xA, 0x04 };
        rows[1][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0xA, 0xF1 };
        rows[2][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0xE, 0xA9 };
        rows[3][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0x6, 0x0F };
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( volumes(a, mem, 16) == V{ 32, 28, 24, 20,  20, 35, 50, 64,  64, 64, 64, 64,  64, 49, 34, 19 } );
    }
    SECTION("EBx, 5xy") {
        rows[0][0] = BuiltCell{ C1, 1, 10, 0xE, 0xB4 };
        rows[1][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0x5, 0x20 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( volumes(a, mem, 8) == V{ 6, 6, 6, 6,  6, 8, 10, 12 } );
    }
    SECTION("7xy tremolo from tick 1, around the volume, clamped; the volume itself does not change") {
        rows[0][0] = BuiltCell{ C1, 1, 32, 0x7, 0x48 };
        rows[1][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0x0, 0x00 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        // positions 0, 16, 32: sine 0, 0x61, 0xB4 x 8 >> 6
        REQUIRE( volumes(a, mem, 5) == V{ 32, 32, 44, 54, 32 } );
    }
    SECTION("ECx cuts the volume on tick x; Cxx above 64 is 64") {
        rows[0][0] = BuiltCell{ C1, 1, CELL_VOLUME_NONE, 0xE, 0xC2 };
        rows[1][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0xC, 0x50 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( volumes(a, mem, 5) == V{ 64, 64, 0, 0, 64 } );
    }
}

TEST_CASE("Effects: triggers, offsets, pan (10 3.9, PT 2.3D)", "[audio][player][effects]") {
    Audio a;
    Memory mem;
    TrackBuilder t;
    t.speed = 4;
    t.samples.push_back(rampSample());
    auto& rows = t.pattern(0, 2);

    SECTION("9xx starts at xx x 256 frames; the offset is kept and adds up for later notes") {
        rows[0][0] = BuiltCell{ 49, 1, CELL_VOLUME_NONE, 0x9, 0x02 };
        rows[1][0] = BuiltCell{ 49, 0, CELL_VOLUME_NONE, 0x9, 0x00 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        const V out = outputs(a, mem, 4000);
        REQUIRE( out[0] == 5120 );
        REQUIRE( out[1] == 5130 );
        // row 1: 9 00 reuses 02, from n_start already moved twice (ProTracker): 1536
        REQUIRE( out[3840] == 15360 );
    }
    SECTION("9xx past the end: silent without a loop, the loop with one") {
        rows[0][0] = BuiltCell{ 49, 1, CELL_VOLUME_NONE, 0x9, 0x10 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( outputs(a, mem, 10) == V(10, 0) );

        t.samples[0].loop_start = 100;
        t.samples[0].loop_length = 50;
        t.write(mem, TRACK_AT);
        play(a, mem);
        const V out = outputs(a, mem, 3);
        REQUIRE( out == V{ 1000, 1010, 1020 } );
    }
    SECTION("an instrument with no note: volume and finetune, no restart, the offset reset") {
        t.speed = 2;
        rows[0][0] = BuiltCell{ 49, 1, 20, 0x9, 0x01 };
        rows[1][0] = BuiltCell{ 0, 1 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        const V out = outputs(a, mem, 2000);
        REQUIRE( out[1919] == ((256 + 1919) * 10 * 20 >> 6) );
        REQUIRE( out[1920] == (256 + 1920) * 10 );
    }
    SECTION("EDx delays the note to tick x; E9x retriggers every x ticks") {
        rows[0][0] = BuiltCell{ 49, 1, CELL_VOLUME_NONE, 0xE, 0xD2 };
        rows[1][0] = BuiltCell{ 49, 1, CELL_VOLUME_NONE, 0xE, 0x92 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        const V out = outputs(a, mem, 3840 + 2000);
        REQUIRE( (out[0] == 0 && out[1919] == 0) );
        REQUIRE( (out[1920] == 0 && out[1921] == 10 && out[3839] == 19190) );
        // row 1: the note on tick 0, retriggered on tick 2 (not on tick 0)
        REQUIRE( (out[3840] == 0 && out[3841] == 10 && out[5759] == 19190 && out[5760] == 0) );
    }
    SECTION("EDx with no note does nothing; 8xx sets the pan (FF = 256)") {
        t.speed = 2;
        rows[0][0] = BuiltCell{ 49, 1, CELL_VOLUME_NONE, 0x8, 0x00 };
        rows[1][0] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0xE, 0xD1 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        const V out = outputs(a, mem, 1920 + 10);
        REQUIRE( rd(a, AUDIO_VOICE_BASE + 8 * AUDIO_VOICE_SIZE + VOICE_PAN) == 0 );
        REQUIRE( out[1925] == 19250 );
        t.patterns[0][0][0].param = 0xFF;
        t.write(mem, TRACK_AT);
        play(a, mem);
        outputs(a, mem, 1);
        REQUIRE( rd(a, AUDIO_VOICE_BASE + 8 * AUDIO_VOICE_SIZE + VOICE_PAN) == 256 );
    }
}

TEST_CASE("Effects: E6x loops and EEx pattern delay (10 3.9, PT 2.3D)", "[audio][player][effects]") {
    Audio a;
    Memory mem;
    TrackBuilder t;
    t.samples.push_back(constantSample(6400));
    auto rowVolumes = [&](size_t rows) {
        V v;
        for (const Tick& tk : ticks(a, mem, rows)) {
            v.push_back(tk.volume);
        }
        return v;
    };

    SECTION("E60 marks, E6x plays the part x more times") {
        auto& rows = t.pattern(0, 3);
        rows[0][0] = BuiltCell{ 49, 1, 10, 0xE, 0x60 };
        rows[1][0] = BuiltCell{ 0, 0, 20, 0xE, 0x62 };
        rows[2][0] = BuiltCell{ 0, 0, 30 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( rowVolumes(7) == V{ 10, 20, 10, 20, 10, 20, 30 } );
    }
    SECTION("EEx repeats the row x more times, without reading it again") {
        auto& rows = t.pattern(0, 2);
        rows[0][0] = BuiltCell{ 49, 1, 10, 0xE, 0xE2 };
        rows[1][0] = BuiltCell{ 0, 0, 20, 0xA, 0x10 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( rowVolumes(4) == V{ 10, 10, 10, 20 } );
        // the end after 4 rows of one tick
        const V rest = outputs(a, mem, 960);
        REQUIRE( (rest[958] == 2000 && rest[959] == 0) );
    }
    SECTION("EEx: tick effects run on the repeated rows (speed 2)") {
        t.speed = 2;
        auto& rows = t.pattern(0, 1);
        rows[0][0] = BuiltCell{ 49, 1, 10, 0xA, 0x10 };
        rows.push_back({ BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0xE, 0xE1 } });
        rows.push_back({ BuiltCell{} });
        rows[1][0].effect = 0xE;
        t.write(mem, TRACK_AT);
        play(a, mem);
        // row 0: 10, 11; row 1 (EE1, no slide): 11 x 4 ticks; row 2
        REQUIRE( rowVolumes(7) == V{ 10, 11, 11, 11, 11, 11, 11 } );
    }
}
