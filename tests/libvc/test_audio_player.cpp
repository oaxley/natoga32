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
 * @brief	Tests - audio chip track player: N32T check, playback, ticks, flow effects (10 3.5, 3.9)
 */

#include <catch2/catch_all.hpp>

#include "audio_track_builder.h"
#include "core/audio/audio.h"
#include "vc/events.h"

using namespace vc;
using namespace vc::test;

namespace {

constexpr u32 TRACK_AT = 0x1000;
constexpr i16 LEVEL = 6400;                         //< with volume v the output is 100 x v

constexpr u32 PLAYER(u32 n, u32 reg) { return AUDIO_PLAYER_BASE + n * AUDIO_PLAYER_SIZE + reg; }

u32 rd(const Audio& a, u32 offset) {
    u32 value = 0xDEAD'BEEF;
    REQUIRE( a.readRegister(offset, 4, value) );
    return value;
}

u32 wr(Audio& a, Memory& mem, u32 offset, u32 value) {
    u32 event = 0xDEAD'BEEF;
    REQUIRE( a.writeRegister(offset, 4, value, mem, event) );
    return event;
}

u32 play(Audio& a, Memory& mem, u32 n = 0, u32 track = TRACK_AT, u32 order = 0) {
    wr(a, mem, PLAYER(n, PLAY_TRACK), track);
    wr(a, mem, PLAYER(n, PLAY_ORDER), order);
    return wr(a, mem, PLAYER(n, PLAY_CTL), PLAY_CTL_PLAY);
}

u32 statusError(const Audio& a, u32 n = 0) { return (rd(a, PLAYER(n, PLAY_STATUS)) >> 8) & 0xFF; }

/// one sample channel, one looped constant instrument; row r sets the volume `volumes[r]`
/// (row 0 also plays the note)
TrackBuilder volumeTrack(const std::vector<u32>& volumes)
{
    TrackBuilder t;
    t.samples.push_back(constantSample(LEVEL));
    auto& rows = t.pattern(0, static_cast<u32>(volumes.size()));
    for (size_t r = 0; r < volumes.size(); r++) {
        rows[r][0].volume = volumes[r];
    }
    rows[0][0].note = 49;
    rows[0][0].instrument = 1;
    return t;
}

/// run `count` samples; returns the left values and the sample index of the first end (or -1)
struct Run { std::vector<i32> left; i64 ended_at = -1; u32 ended_mask = 0; };
Run run(Audio& a, Memory& mem, size_t count)
{
    Run r;
    for (size_t i = 0; i < count; i++) {
        const u32 ended = a.step(mem);
        if (ended != 0 && r.ended_at < 0) {
            r.ended_at = static_cast<i64>(i);
            r.ended_mask = ended;
        }
        i16 frame[2];
        REQUIRE( a.takeSamples(frame, 1) == 1 );
        r.left.push_back(frame[0]);
    }
    return r;
}

} // namespace


TEST_CASE("Track check at play: codes 1, 2, 6 and the event (10 3.6, 3.9)", "[audio][player]") {
    Audio a;
    Memory mem;
    TrackBuilder t = volumeTrack({ 64 });
    t.write(mem, TRACK_AT);
    TrackInfo info;
    REQUIRE( checkTrack(mem, TRACK_AT, info) == AUDIO_ERR_OK );
    REQUIRE( info.channels() == 1 );

    auto refused = [&](u32 code) {
        REQUIRE( play(a, mem) == HW_AUDIO0 );
        REQUIRE( statusError(a) == code );
        REQUIRE( (rd(a, PLAYER(0, PLAY_STATUS)) & 3) == 0 );
        REQUIRE( rd(a, AUDIO_FREE) == 0x00FF'FFFF );
    };
    auto patch8 = [&](u32 at, u32 value) { mem.write8(MMAP_AUDIO_RAM + TRACK_AT + at, static_cast<u8>(value)); };
    auto patch32 = [&](u32 at, u32 value) { mem.write32(MMAP_AUDIO_RAM + TRACK_AT + at, value); };

    SECTION("bad magic, version, header fields: code 2") {
        struct P { u32 at; u32 value; };
        for (P p : { P{ 0, 0 }, P{ 4, 2 }, P{ 5, 2 }, P{ 6, 9 }, P{ 7, 17 }, P{ 8, 0 }, P{ 8, 32 }, P{ 9, 31 } }) {
            CAPTURE(p.at, p.value);
            t.write(mem, TRACK_AT);
            patch8(p.at, p.value);
            refused(AUDIO_ERR_DATA);
        }
        t.write(mem, TRACK_AT);
        patch8(7, 0);                                   // F + S = 0
        refused(AUDIO_ERR_DATA);
    }
    SECTION("length past Audio RAM: code 1; header past Audio RAM: code 1") {
        patch32(0x1C, AUDIO_RAM_SIZE);
        refused(AUDIO_ERR_RANGE);
        wr(a, mem, PLAYER(0, PLAY_TRACK), AUDIO_RAM_SIZE - 0x10);
        REQUIRE( wr(a, mem, PLAYER(0, PLAY_CTL), PLAY_CTL_PLAY) == HW_AUDIO0 );
        REQUIRE( statusError(a) == AUDIO_ERR_RANGE );
    }
    SECTION("order entry past the pattern count: code 2") {
        patch8(t.order_offset, 1);
        refused(AUDIO_ERR_DATA);
    }
    SECTION("pattern data past the track, bad row count, reserved bytes: code 2") {
        patch32(t.pattern_offset, 0x10000);
        refused(AUDIO_ERR_DATA);
        t.write(mem, TRACK_AT);
        patch8(t.pattern_offset + 4, 0);
        refused(AUDIO_ERR_DATA);
        t.write(mem, TRACK_AT);
        patch8(t.pattern_offset + 6, 1);
        refused(AUDIO_ERR_DATA);
    }
    SECTION("bad cells: note 99, instrument past the count, volume 65: code 2") {
        for (u32 field : { 0u, 1u, 2u }) {
            t.write(mem, TRACK_AT);
            patch8(t.pattern_data[0] + field, field == 0 ? 99 : field == 1 ? 2 : 65);
            refused(AUDIO_ERR_DATA);
        }
    }
    SECTION("instrument offset past the track: code 2") {
        patch32(t.instrument_offset, 0x10000);
        refused(AUDIO_ERR_DATA);
    }
    SECTION("an FM patch on a sample channel; sample data past the track: code 2") {
        patch32(t.instrument_data[0], FM_PATCH_MAGIC);
        refused(AUDIO_ERR_DATA);
        t.write(mem, TRACK_AT);
        patch32(0x1C, t.instrument_data[0] + SAMPLE_HEADER_SIZE + 2);
        refused(AUDIO_ERR_DATA);
    }
    SECTION("PLAY_ORDER past the order count: code 6") {
        REQUIRE( play(a, mem, 0, TRACK_AT, 1) == HW_AUDIO0 );
        REQUIRE( statusError(a) == AUDIO_ERR_VALUE );
    }
    SECTION("an unused bad instrument is not checked, unknown effects are accepted") {
        t.samples.push_back(constantSample(1));
        t.samples[1].magic = 0;
        t.patterns[0][0][0].effect = 0x7E;
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        REQUIRE( statusError(a) == 0 );
    }
}

TEST_CASE("Player: a hand-made track gives the expected samples (10 3.5, section 5)", "[audio][player]") {
    Audio a;
    Memory mem;
    TrackBuilder t;
    t.sample_channels = 2;
    t.pans = { 0, 256 };
    t.samples.push_back(constantSample(1000));
    t.samples.push_back(constantSample(-3000));
    auto& rows = t.pattern(0, 3);
    rows[0][0] = BuiltCell{ 49, 1 };
    rows[1][1] = BuiltCell{ 49, 2, 32 };
    rows[2][0] = BuiltCell{ CELL_NOTE_CUT };
    t.write(mem, TRACK_AT);

    REQUIRE( play(a, mem) == 0 );
    REQUIRE( rd(a, PLAYER(0, PLAY_STATUS)) == 1 );
    REQUIRE( rd(a, PLAYER(0, PLAY_VOICES)) == 0x300 );
    REQUIRE( rd(a, PLAYER(0, PLAY_TEMPO)) == (125 | 1 << 8) );
    REQUIRE( rd(a, AUDIO_FREE) == (0x00FF'FFFFu & ~0x300u) );
    REQUIRE( rd(a, AUDIO_VOICE_BASE + 9 * AUDIO_VOICE_SIZE + VOICE_PAN) == 256 );
    REQUIRE( (rd(a, AUDIO_VOICE_BASE + 8 * AUDIO_VOICE_SIZE + VOICE_STATUS) & 0xF00) == 0x200 );

    std::vector<i16> out(2 * 4000);
    for (int i = 0; i < 4000; i++) {
        a.step(mem);
    }
    REQUIRE( a.takeSamples(out.data(), 4000) == 4000 );
    auto L = [&](int i) { return out[2 * i]; };
    auto R = [&](int i) { return out[2 * i + 1]; };
    // row 0 (samples 0-959): channel 0 hard left at 1000
    REQUIRE( (L(0) == 1000 && R(0) == 0 && L(959) == 1000 && R(959) == 0) );
    // row 1: channel 1 hard right at -3000 x 32 / 64
    REQUIRE( (L(960) == 1000 && R(960) == -1500 && R(1919) == -1500) );
    // row 2: channel 0 cut
    REQUIRE( (L(1920) == 0 && R(1920) == -1500) );
    // the end, at sample 2880: voices freed, silent, stopped, error 0
    REQUIRE( (L(2880) == 0 && R(2880) == 0) );
    // past the last position: position = order count, row 0
    REQUIRE( rd(a, PLAYER(0, PLAY_STATUS)) == (1u << 16) );
    REQUIRE( rd(a, PLAYER(0, PLAY_VOICES)) == 0 );
    REQUIRE( rd(a, AUDIO_FREE) == 0x00FF'FFFF );
}

TEST_CASE("Player: tick lengths and the end event (10 3.5, decision 25)", "[audio][player]") {
    Audio a;
    Memory mem;

    SECTION("960 samples at 125 BPM, the end at the sample after the last tick") {
        TrackBuilder t = volumeTrack({ 64, 64, 64 });
        t.speed = 2;
        t.write(mem, TRACK_AT);
        play(a, mem, 3);
        const Run r = run(a, mem, 6000);
        REQUIRE( r.ended_at == 3 * 2 * 960 );
        REQUIRE( r.ended_mask == 1u << 3 );
        REQUIRE( r.left[5759] == LEVEL );
        REQUIRE( r.left[5760] == 0 );
    }
    SECTION("127 BPM: 944 / 945 samples, exact on average") {
        std::vector<u32> volumes(127, 64);
        TrackBuilder t = volumeTrack(volumes);
        t.bpm = 127;
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( run(a, mem, 120'001).ended_at == 120'000 );

        TrackBuilder two = volumeTrack({ 64, 64 });
        two.bpm = 127;
        two.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( run(a, mem, 2000).ended_at == 944 + 945 );
    }
    SECTION("the row and position in PLAY_STATUS") {
        TrackBuilder t = volumeTrack({ 64, 64 });
        t.orders = { 0, 0, 0 };
        t.write(mem, TRACK_AT);
        play(a, mem, 0, TRACK_AT, 1);
        run(a, mem, 961);
        REQUIRE( rd(a, PLAYER(0, PLAY_STATUS)) == (1u | 1u << 16 | 1u << 24) );
        run(a, mem, 960);
        REQUIRE( rd(a, PLAYER(0, PLAY_STATUS)) == (1u | 2u << 16) );
        REQUIRE( run(a, mem, 2000).ended_at == 959 + 960 );
    }
}

TEST_CASE("Player: flow effects Bxx, Dxx, Fxx, marker (10 3.9)", "[audio][player]") {
    Audio a;
    Memory mem;
    auto rowValues = [&](size_t rows) {
        const Run r = run(a, mem, rows * 960);
        std::vector<i32> values;
        for (size_t i = 0; i < rows; i++) {
            values.push_back(r.left[i * 960] / 100);
        }
        return values;
    };

    SECTION("Bxx back: loops forever, no event") {
        TrackBuilder t = volumeTrack({ 10, 20, 30 });
        t.patterns[0][2][0].effect = 0x0B;
        t.patterns[0][2][0].param = 0;
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( rowValues(7) == std::vector<i32>{ 10, 20, 30, 10, 20, 30, 10 } );
        REQUIRE( run(a, mem, 100'000).ended_at == -1 );
    }
    SECTION("Dxx: next position at row xx; Bxx + Dxx on a row: that position at that row") {
        TrackBuilder t = volumeTrack({ 10, 20, 30, 40 });
        t.orders = { 0, 0 };
        t.patterns[0][1][0].effect = 0x0D;
        t.patterns[0][1][0].param = 3;
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( rowValues(3) == std::vector<i32>{ 10, 20, 40 } );
        // position 1 row 3, then the row 1 break again: past the order list = end
        const Run r = run(a, mem, 3000);
        REQUIRE( r.ended_at == 0 );

        t.patterns[0][1][0] = BuiltCell{ 0, 0, 20, 0x0B, 0 };
        t.sample_channels = 2;
        for (auto& row : t.patterns[0]) {
            row.resize(2);
        }
        t.patterns[0][1][1] = BuiltCell{ 0, 0, CELL_VOLUME_NONE, 0x0D, 2 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( rowValues(5) == std::vector<i32>{ 10, 20, 30, 40, 10 } );
    }
    SECTION("a break past the pattern end starts the next pattern at row 0; a jump past the end ends") {
        TrackBuilder t = volumeTrack({ 10, 20 });
        t.orders = { 0, 0 };
        t.patterns[0][0][0].effect = 0x0D;
        t.patterns[0][0][0].param = 9;
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( rowValues(2) == std::vector<i32>{ 10, 10 } );

        t.patterns[0][0][0].effect = 0x0B;
        t.patterns[0][0][0].param = 5;
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( run(a, mem, 2000).ended_at == 960 );
    }
    SECTION("F speed, F BPM, F00 ends the track") {
        TrackBuilder t = volumeTrack({ 10, 20, 30 });
        t.patterns[0][0][0].effect = 0x0F;
        t.patterns[0][0][0].param = 3;
        t.patterns[0][1][0].effect = 0x0F;
        t.patterns[0][1][0].param = 250;
        t.write(mem, TRACK_AT);
        play(a, mem);
        // BPM 250 from the tick after the first of its row (ProTracker CIA delay): 4 ticks of 960, 5 of 480
        REQUIRE( run(a, mem, 7000).ended_at == 4 * 960 + 5 * 480 );
        REQUIRE( rd(a, PLAYER(0, PLAY_TEMPO)) == (250 | 3 << 8) );

        t.patterns[0][1][0].param = 0;
        t.write(mem, TRACK_AT);
        play(a, mem);
        const Run r = run(a, mem, 6000);
        REQUIRE( r.ended_at == 3 * 960 );
        REQUIRE( r.left[3 * 960] == 0 );
    }
    SECTION("marker: PLAY_MARKER, 0 at play; volume effect Cxx") {
        TrackBuilder t = volumeTrack({ 10, 20 });
        t.patterns[0][1][0].effect = 0x1F;
        t.patterns[0][1][0].param = 0xA5;
        t.patterns[0][0][0].effect = 0x0C;
        t.patterns[0][0][0].param = 50;
        t.patterns[0][0][0].volume = CELL_VOLUME_NONE;
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( rd(a, PLAYER(0, PLAY_MARKER)) == 0 );
        REQUIRE( rowValues(2) == std::vector<i32>{ 50, 20 } );
        REQUIRE( rd(a, PLAYER(0, PLAY_MARKER)) == 0xA5 );
        play(a, mem);
        REQUIRE( rd(a, PLAYER(0, PLAY_MARKER)) == 0 );
    }
}

TEST_CASE("Player: voices, restart, refusal, pause, tempo, volume (10 3.5)", "[audio][player]") {
    Audio a;
    Memory mem;
    TrackBuilder t = volumeTrack({ 64, 64, 64, 64 });
    t.sample_channels = 3;
    for (auto& row : t.patterns[0]) {
        row.resize(3);
    }
    t.write(mem, TRACK_AT);

    SECTION("the lowest free voices; a player never takes a game voice") {
        wr(a, mem, AUDIO_CLAIM, (1u << 8) | (1u << 10));
        REQUIRE( play(a, mem, 1) == 0 );
        REQUIRE( rd(a, PLAYER(1, PLAY_VOICES)) == ((1u << 9) | (1u << 11) | (1u << 12)) );
        REQUIRE( rd(a, AUDIO_VOICE_BASE + 11 * AUDIO_VOICE_SIZE + VOICE_STATUS) == (0x200u | 1u << 10) );
    }
    SECTION("too few voices: code 3, event, nothing claimed, the playing track goes on") {
        REQUIRE( play(a, mem, 0) == 0 );
        run(a, mem, 100);
        wr(a, mem, AUDIO_CLAIM, 0x00FF'FF00u & ~0x700u & ~(3u << 22));     // 2 sample voices left
        REQUIRE( play(a, mem, 1) == HW_AUDIO1 );
        REQUIRE( statusError(a, 1) == AUDIO_ERR_VOICES );
        REQUIRE( rd(a, PLAYER(1, PLAY_VOICES)) == 0 );
        REQUIRE( rd(a, AUDIO_FREE) == ((3u << 22) | 0xFFu) );

        // a refused restart of player 0 changes nothing (decision 33)
        wr(a, mem, PLAYER(0, PLAY_ORDER), 5);
        REQUIRE( wr(a, mem, PLAYER(0, PLAY_CTL), PLAY_CTL_PLAY) == HW_AUDIO0 );
        REQUIRE( statusError(a, 0) == AUDIO_ERR_VALUE );
        REQUIRE( (rd(a, PLAYER(0, PLAY_STATUS)) & 3) == 1 );
        REQUIRE( rd(a, PLAYER(0, PLAY_VOICES)) == 0x700 );
        REQUIRE( run(a, mem, 4000).ended_at == 4 * 960 - 100 );
    }
    SECTION("play while playing restarts; its own voices count as free") {
        wr(a, mem, AUDIO_CLAIM, 0x00FF'FF00u & ~0x700u);                    // only its 3 voices left
        REQUIRE( play(a, mem, 0) == 0 );
        run(a, mem, 1500);
        REQUIRE( play(a, mem, 0) == 0 );
        REQUIRE( rd(a, PLAYER(0, PLAY_VOICES)) == 0x700 );
        REQUIRE( rd(a, PLAYER(0, PLAY_STATUS)) == 1 );
        REQUIRE( run(a, mem, 4000).ended_at == 4 * 960 );
    }
    SECTION("pause: silent, voices kept, the clock stops; resume continues the same tick") {
        play(a, mem, 0);
        run(a, mem, 1000);
        REQUIRE( wr(a, mem, PLAYER(0, PLAY_CTL), PLAY_CTL_PAUSE) == 0 );
        REQUIRE( (rd(a, PLAYER(0, PLAY_STATUS)) & 3) == 2 );
        const Run paused = run(a, mem, 5000);
        REQUIRE( paused.ended_at == -1 );
        REQUIRE( paused.left[0] == 0 );
        REQUIRE( rd(a, PLAYER(0, PLAY_VOICES)) == 0x700 );
        // PLAY_TEMPO is accepted while paused
        wr(a, mem, PLAYER(0, PLAY_TEMPO), 125 | 1 << 8);
        REQUIRE( rd(a, AUDIO_ERROR) == 0 );
        REQUIRE( wr(a, mem, PLAYER(0, PLAY_CTL), PLAY_CTL_RESUME) == 0 );
        const Run resumed = run(a, mem, 4000);
        REQUIRE( resumed.left[0] == LEVEL );
        REQUIRE( resumed.ended_at == 4 * 960 - 1000 );
    }
    SECTION("stop: voices freed, no event") {
        play(a, mem, 2);
        run(a, mem, 10);
        REQUIRE( wr(a, mem, PLAYER(2, PLAY_CTL), PLAY_CTL_STOP) == 0 );
        REQUIRE( rd(a, AUDIO_FREE) == 0x00FF'FFFF );
        REQUIRE( run(a, mem, 5000).ended_at == -1 );
    }
    SECTION("PLAY_TEMPO while playing: from the next tick; bad value code 6") {
        play(a, mem, 0);
        run(a, mem, 10);
        wr(a, mem, PLAYER(0, PLAY_TEMPO), 250 | 2 << 8);
        REQUIRE( rd(a, PLAYER(0, PLAY_TEMPO)) == (250 | 2 << 8) );
        // the current tick keeps its 960 samples; then 8 ticks of 480 minus the first of them
        REQUIRE( run(a, mem, 6000).ended_at == 950 + 480 + 3 * 2 * 480 );
        play(a, mem, 0);
        wr(a, mem, PLAYER(0, PLAY_TEMPO), 31);
        REQUIRE( rd(a, AUDIO_ERROR) == (AUDIO_ERR_VALUE | 0xFF00u) );
        REQUIRE( rd(a, PLAYER(0, PLAY_TEMPO)) == (125 | 1 << 8) );
    }
    SECTION("PLAY_VOLUME scales the player's voices") {
        play(a, mem, 0);
        wr(a, mem, PLAYER(0, PLAY_VOLUME), 64);
        REQUIRE( run(a, mem, 1).left[0] == LEVEL / 4 );
    }
}

TEST_CASE("Track pitch: sample default volume, finetune, pitch modes 0 and 1 (10 3.8, 3.9)", "[audio][player]") {
    SECTION("ProTracker periods") {
        REQUIRE( notePeriod(36, 0) == 856 );
        REQUIRE( notePeriod(71, 0) == 113 );
        REQUIRE( notePeriod(48, 0) == 428 );
        REQUIRE( notePeriod(36, -8) == 907 );
        REQUIRE( notePeriod(36, 7) == 814 );
        REQUIRE( notePeriod(36, -1) == 862 );
        REQUIRE( notePeriod(24, 0) == 1712 );
        REQUIRE( notePeriod(72, 0) == 107 );        // C one octave above PT C-3 (214)
        REQUIRE( notePeriod(0, 0) == 6848 );
        REQUIRE( notePeriod(95, 0) == 28 );
        REQUIRE( notePeriod(0, -8) == 6848 );       // 907 x 8, clamped
        REQUIRE( periodStep(856) == (u64{3'546'895} << 32) / (856u * 48'000u) );
    }

    Audio a;
    Memory mem;
    TrackBuilder t;
    BuiltSample s;
    for (i16 i = 0; i < 400; i++) {
        s.frames.push_back(static_cast<i16>(50 * i));
    }
    s.volume = 32;
    s.rate = 24'000;
    t.samples.push_back(s);
    auto& rows = t.pattern(0, 1);
    rows[0][0] = BuiltCell{ 61, 1 };                // note 60 = base + 12 at half rate: 1 frame per sample

    SECTION("mode 0: note table, sample default volume") {
        t.write(mem, TRACK_AT);
        play(a, mem);
        const Run r = run(a, mem, 300);
        for (size_t i = 0; i < 300; i++) {
            REQUIRE( r.left[i] == static_cast<i32>(25 * i) );
        }
    }
    SECTION("mode 0: the sample finetune counts (x16)") {
        t.samples[0].finetune = -8;
        rows[0][0].note = 62;                       // +13 semitones - 1 semitone
        t.write(mem, TRACK_AT);
        play(a, mem);
        REQUIRE( run(a, mem, 300).left[299] == 25 * 299 );
    }
    SECTION("mode 1: 3546895 / period whatever the rate and base note") {
        t.pitch_mode = 1;
        rows[0][0].note = 37;                       // note 36 = PT C-1, period 856
        t.write(mem, TRACK_AT);
        play(a, mem);
        const u64 step = periodStep(856);
        const Run r = run(a, mem, 300);
        for (size_t i = 0; i < 300; i++) {
            const u64 pos = step * i;
            const i64 frame = static_cast<i64>(pos >> 32);
            const i32 value = static_cast<i32>(50 * frame + ((50 * static_cast<i64>(pos & 0xFFFF'FFFF)) >> 32));
            REQUIRE( r.left[i] == value / 2 );
        }
    }
}
