#include <catch2/catch_all.hpp>

#include <array>
#include <vector>

#include "audio_track_builder.h"
#include "core/audio/audio.h"
#include "core/audio/fm_voice.h"
#include "core/audio/macro.h"
#include "core/audio/track.h"
#include "vc/events.h"

using namespace vc;
using namespace vc::test;

// 10 step 8: FM channels in tracks (10 3.9, user 2026-12-06)

namespace {

constexpr u32 TRACK_AT = 0x1000;
constexpr u32 PATCH_AT = 0x8000;
constexpr u32 TICK = 960;                               //< samples per tick at 125 BPM
constexpr u32 A4_CELL = 58;                             //< cell note of note 57
constexpr u32 VOICE(u32 v, u32 reg) { return AUDIO_VOICE_BASE + v * AUDIO_VOICE_SIZE + reg; }
constexpr u32 PLAYER(u32 reg) { return AUDIO_PLAYER_BASE + reg; }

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

u32 play(Audio& a, Memory& mem) {
    wr(a, mem, PLAYER(PLAY_TRACK), TRACK_AT);
    wr(a, mem, PLAYER(PLAY_ORDER), 0);
    return wr(a, mem, PLAYER(PLAY_CTL), PLAY_CTL_PLAY);
}

u32 playError(const Audio& a) { return (rd(a, PLAYER(PLAY_STATUS)) >> 8) & 0xFF; }

// an operator at full level at once that holds: AR 31, no decay
FmOpParams loud() { return { 0, 1, 0, 0, 31, 0, 0, 0, 15, 0, 0 }; }
FmOpParams mute() { return { 0, 1, 0, 127, 31, 0, 0, 0, 15, 0, 0 }; }

// algorithm 12 (four carriers), operator `k` alone audible
FmParams single(u32 k = 0) {
    FmParams p;
    p.algorithm = 12;
    for (u32 i = 0; i < 4; i++) {
        p.op[i] = i == k ? loud() : mute();
    }
    return p;
}

// F FM channels, S sample channels, instrument 1 = `patch`, one pattern of `rows` rows
TrackBuilder fmTrack(const FmParams& patch, u32 rows, u32 fm = 1, u32 samples = 0) {
    TrackBuilder t;
    t.fm_channels = fm;
    t.sample_channels = samples;
    t.speed = 1;
    t.samples.push_back(fmInstrument(patch));
    t.pattern(0, rows);
    return t;
}

std::vector<i32> outputs(Audio& a, Memory& mem, size_t count) {
    std::vector<i32> out;
    for (size_t i = 0; i < count; i++) {
        a.step(mem);
        i16 frame[2];
        REQUIRE( a.takeSamples(frame, 1) == 1 );
        out.push_back(frame[0]);
    }
    return out;
}

i32 peak(const std::vector<i32>& s, size_t from = 0, size_t to = SIZE_MAX) {
    i32 m = 0;
    for (size_t i = from; i < std::min(to, s.size()); i++) {
        m = std::max(m, std::abs(s[i]));
    }
    return m;
}

// the same patch on a game FM voice: the reference output
struct GameFm {
    Memory mem;
    Audio a;
    explicit GameFm(const FmParams& p, u32 note, const std::vector<u8>& macros = {}, u32 macro_count = 0) {
        const auto bytes = fmInstrument(p, macro_count, macros).raw;
        for (size_t i = 0; i < bytes.size(); i++) {
            mem.write8(MMAP_AUDIO_RAM + PATCH_AT + static_cast<u32>(i), bytes[i]);
        }
        wr(a, mem, AUDIO_CLAIM, 1);
        wr(a, mem, VOICE(0, VOICE_INSTR), PATCH_AT);
        wr(a, mem, VOICE(0, VOICE_NOTE), note);
        wr(a, mem, VOICE(0, VOICE_KEY), VOICE_KEY_ON);
    }
};

} // namespace


TEST_CASE("FM track: period to FM pitch (10 3.9 pitch mode 1)", "[audio][fmtrack]") {
    CHECK( periodPitch128(856) == 36 * 128 );
    CHECK( periodPitch128(428) == 48 * 128 );
    CHECK( periodPitch128(1712) == 24 * 128 );
    CHECK( periodPitch128(214) == 60 * 128 );
    i32 last = periodPitch128(28);
    for (u32 p = 29; p <= 6848; p++) {
        const i32 x = periodPitch128(p);
        CAPTURE(p);
        REQUIRE( x <= last );
        last = x;
    }
    // 1/128 semitone accuracy: 3546895 / 254 Hz is close to C-3 + 1536 log2(856 / 254)
    CHECK( std::abs(periodPitch128(254) - 7300) <= 1 );
}

TEST_CASE("FM track: a note plays as on a game voice (10 3.9)", "[audio][fmtrack]") {
    Memory mem;
    Audio a;
    TrackBuilder t = fmTrack(single(), 4);
    t.speed = 6;
    t.patterns[0][0][0] = { A4_CELL, 1 };
    t.write(mem, TRACK_AT);
    REQUIRE( play(a, mem) == 0 );
    const auto got = outputs(a, mem, 3 * TICK);

    GameFm g(single(), A4_CELL - 1);
    const auto want = outputs(g.a, g.mem, 3 * TICK);
    CHECK( peak(want) == 8168 << 2 );
    CHECK( got == want );
}

TEST_CASE("FM track: note off releases, cut silences (10 3.9)", "[audio][fmtrack]") {
    Memory mem;
    Audio a;
    FmParams p = single();
    p.op[0][FM_RR] = 1;                                 // a long release
    TrackBuilder t = fmTrack(p, 4);
    t.patterns[0][0][0] = { A4_CELL, 1 };
    t.patterns[0][1][0] = { CELL_NOTE_OFF };
    t.patterns[0][2][0] = { CELL_NOTE_CUT };
    t.write(mem, TRACK_AT);
    REQUIRE( play(a, mem) == 0 );

    outputs(a, mem, TICK);
    CHECK( ((rd(a, VOICE(0, VOICE_STATUS)) >> 16) & 3) != 3 );
    auto s = outputs(a, mem, TICK);                     // row 1: note off
    CHECK( ((rd(a, VOICE(0, VOICE_STATUS)) >> 16) & 3) == 3 );
    CHECK( (rd(a, VOICE(0, VOICE_STATUS)) & 1) == 1 );
    CHECK( peak(s, TICK - 100) > 0 );                   // still sounding in the release
    s = outputs(a, mem, 10);                            // row 2: cut
    CHECK( peak(s) == 0 );
    CHECK( (rd(a, VOICE(0, VOICE_STATUS)) & 1) == 0 );
}

TEST_CASE("FM track: effects 0x10-0x18 change the channel's patch (10 3.9)", "[audio][fmtrack]") {
    Memory mem;
    Audio a;

    SECTION("TL lasts over a note, an instrument restores it") {
        TrackBuilder t = fmTrack(single(), 5);
        t.patterns[0][0][0] = { A4_CELL, 1 };
        t.patterns[0][1][0] = { 0, 0, CELL_VOLUME_NONE, 0x10, 127 };
        t.patterns[0][2][0] = { A4_CELL };
        t.patterns[0][3][0] = { 0, 1 };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        CHECK( peak(outputs(a, mem, TICK)) == 8168 << 2 );
        CHECK( peak(outputs(a, mem, TICK)) == 0 );
        CHECK( peak(outputs(a, mem, TICK)) == 0 );
        CHECK( peak(outputs(a, mem, TICK)) == 8168 << 2 );
    }
    SECTION("TL of operator 2 (0x11) leaves operator 1") {
        TrackBuilder t = fmTrack(single(), 2);
        t.patterns[0][0][0] = { A4_CELL, 1, CELL_VOLUME_NONE, 0x11, 127 };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        CHECK( peak(outputs(a, mem, TICK)) == 8168 << 2 );
    }
    SECTION("0x15 switches the algorithm") {
        TrackBuilder t = fmTrack(single(1), 2);         // operator 2 alone: a carrier in algorithm 12 only
        t.patterns[0][0][0] = { A4_CELL, 1 };
        t.patterns[0][1][0] = { 0, 0, CELL_VOLUME_NONE, 0x15, 0 };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        CHECK( peak(outputs(a, mem, TICK)) == 8168 << 2 );
        CHECK( peak(outputs(a, mem, TICK), 10) == 0 );
    }
    SECTION("0x14, 0x16-0x18 reach the patch; values out of range do nothing") {
        TrackBuilder t = fmTrack(single(), 6);
        t.patterns[0][0][0] = { A4_CELL, 1, CELL_VOLUME_NONE, 0x14, 5 };
        t.patterns[0][1][0] = { 0, 0, CELL_VOLUME_NONE, 0x16, 7 };
        t.patterns[0][2][0] = { 0, 0, CELL_VOLUME_NONE, 0x17, 3 };
        t.patterns[0][3][0] = { 0, 0, CELL_VOLUME_NONE, 0x18, 2 };
        t.patterns[0][4][0] = { 0, 0, CELL_VOLUME_NONE, 0x14, 8 };
        t.patterns[0][5][0] = { 0, 0, CELL_VOLUME_NONE, 0x10, 128 };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        outputs(a, mem, 6 * TICK);
        const FmParams& got = a.trackChannel(0, 0).patch;
        CHECK( got.feedback == 5 );
        CHECK( got.lfo_speed == 7 );
        CHECK( got.pms == 3 );
        CHECK( got.ams == 2 );
        CHECK( got.op[0][FM_TL] == 0 );
    }
    SECTION("an FM effect on a sample channel does nothing") {
        TrackBuilder t;
        t.speed = 1;
        t.samples.push_back(constantSample(8000));
        t.pattern(0, 2);
        t.patterns[0][0][0] = { 49, 1 };
        t.patterns[0][1][0] = { 0, 0, CELL_VOLUME_NONE, 0x10, 127 };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        const auto s = outputs(a, mem, 2 * TICK);
        CHECK( s[10] == 8000 );
        CHECK( s[TICK + 10] == 8000 );
    }
}

TEST_CASE("FM track: slides and pitch mode 1 (10 3.9)", "[audio][fmtrack]") {
    SECTION("1xx in mode 0: 1/16 semitone per unit and tick") {
        Memory mem;
        Audio a;
        TrackBuilder t = fmTrack(single(), 1);
        t.speed = 2;
        t.patterns[0][0][0] = { A4_CELL, 1, CELL_VOLUME_NONE, 0x1, 16 };   // one semitone up at tick 1
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        const auto got = outputs(a, mem, 2 * TICK);

        GameFm g(single(), A4_CELL - 1);
        auto want = outputs(g.a, g.mem, TICK);
        wr(g.a, g.mem, VOICE(0, VOICE_NOTE), A4_CELL);
        const auto rest = outputs(g.a, g.mem, TICK);
        want.insert(want.end(), rest.begin(), rest.end());
        CHECK( got == want );
    }
    SECTION("mode 1: period 856 sounds as note 36 in mode 0") {
        std::array<std::vector<i32>, 2> out;
        for (u32 mode = 0; mode < 2; mode++) {
            Memory mem;
            Audio a;
            TrackBuilder t = fmTrack(single(), 2);
            t.pitch_mode = mode;
            t.patterns[0][0][0] = { 37, 1 };
            t.write(mem, TRACK_AT);
            REQUIRE( play(a, mem) == 0 );
            out[mode] = outputs(a, mem, 2 * TICK);
        }
        CHECK( peak(out[0]) == 8168 << 2 );
        CHECK( out[0] == out[1] );
    }
    SECTION("mode 1: the period limits still sound") {
        for (u32 note : { 1u, 96u }) {
            Memory mem;
            Audio a;
            TrackBuilder t = fmTrack(single(), 4);
            t.pitch_mode = PITCH_MODE_AMIGA;
            t.speed = 3;
            t.patterns[0][0][0] = { note, 1 };
            t.write(mem, TRACK_AT);
            REQUIRE( play(a, mem) == 0 );
            CAPTURE(note);
            CHECK( peak(outputs(a, mem, 3 * TICK)) > 8168 );
        }
    }
}

TEST_CASE("FM track: the check at play (10 3.9)", "[audio][fmtrack]") {
    Memory mem;
    Audio a;

    SECTION("a bad field of an FM-used patch: code 2") {
        FmParams p = single();
        p.algorithm = 13;
        TrackBuilder t = fmTrack(p, 1);
        t.patterns[0][0][0] = { A4_CELL, 1 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        CHECK( playError(a) == AUDIO_ERR_DATA );
    }
    SECTION("a bad macro of an FM-used patch: code 2") {
        TrackBuilder t = fmTrack(single(), 1);
        t.samples[0] = fmInstrument(single(), 1, { 7, 1, 255, 255, 0, 0, 0, 0 });
        t.patterns[0][0][0] = { A4_CELL, 1 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        CHECK( playError(a) == AUDIO_ERR_DATA );
    }
    SECTION("patch macros past the track end: code 2, nothing claimed") {
        TrackBuilder t = fmTrack(single(), 1);
        t.samples[0] = fmInstrument(single(), 2, { MACRO_PITCH, 1, 255, 255, 1, 0, 0, 0 });
        t.patterns[0][0][0] = { A4_CELL, 1 };
        const u32 length = t.write(mem, TRACK_AT);
        // a valid second macro right after the track: in Audio RAM, outside the track
        const u8 second[] = { MACRO_PITCH, 1, 255, 255, 1, 0, 0, 0 };
        for (u32 i = 0; i < 8; i++) {
            mem.write8(MMAP_AUDIO_RAM + TRACK_AT + length + i, second[i]);
        }
        play(a, mem);
        CHECK( playError(a) == AUDIO_ERR_DATA );
        CHECK( rd(a, AUDIO_FREE) == AUDIO_VOICE_MASK );
    }
    SECTION("sample macros past the track end: code 2") {
        TrackBuilder t;
        t.samples.push_back(constantSample(8000, 4));
        t.samples[0].macro_count = 2;
        t.samples[0].macros = { MACRO_PITCH, 1, 255, 255, 1, 0, 0, 0 };
        t.pattern(0, 1);
        t.patterns[0][0][0] = { 49, 1 };
        const u32 length = t.write(mem, TRACK_AT);
        const u8 second[] = { MACRO_PITCH, 1, 255, 255, 1, 0, 0, 0 };
        for (u32 i = 0; i < 8; i++) {
            mem.write8(MMAP_AUDIO_RAM + TRACK_AT + length + i, second[i]);
        }
        play(a, mem);
        CHECK( playError(a) == AUDIO_ERR_DATA );
    }
    SECTION("a sample on an FM channel: code 2") {
        TrackBuilder t;
        t.fm_channels = 1;
        t.sample_channels = 0;
        t.samples.push_back(constantSample(8000));
        t.pattern(0, 1);
        t.patterns[0][0][0] = { A4_CELL, 1 };
        t.write(mem, TRACK_AT);
        play(a, mem);
        CHECK( playError(a) == AUDIO_ERR_DATA );
    }
    SECTION("a mixed track plays both kinds") {
        TrackBuilder t = fmTrack(single(), 2, 1, 1);
        t.samples.push_back(constantSample(4000));
        t.pans = { 0, 256 };                            // FM left, sample right
        t.patterns[0][0][0] = { A4_CELL, 1 };
        t.patterns[0][0][1] = { 49, 2 };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        std::vector<i32> left, right;
        for (u32 i = 0; i < TICK; i++) {
            a.step(mem);
            i16 frame[2];
            a.takeSamples(frame, 1);
            left.push_back(frame[0]);
            right.push_back(frame[1]);
        }
        CHECK( peak(left) == 8168 << 2 );
        CHECK( right[100] == 4000 );
    }
}


//----- macros on track channels: one step per tick (10 3.9, decision 41)

namespace {

std::vector<u8> macro(u32 target, std::vector<i32> values, u32 loop = MACRO_NONE, u32 release = MACRO_NONE) {
    std::vector<u8> b = { static_cast<u8>(target), static_cast<u8>(values.size()), static_cast<u8>(loop),
                          static_cast<u8>(release) };
    for (i32 v : values) {
        b.push_back(static_cast<u8>(v));
    }
    while (b.size() % 4) {
        b.push_back(0);
    }
    return b;
}

// one sample channel, a constant 8000 with `macros`, speed `speed`, `rows` rows; row 0 plays the note
TrackBuilder macroTrack(const std::vector<u8>& macros, u32 speed, u32 rows) {
    TrackBuilder t;
    t.speed = speed;
    t.samples.push_back(constantSample(8000));
    t.samples[0].macro_count = 1;
    t.samples[0].macros = macros;
    t.pattern(0, rows);
    t.patterns[0][0][0] = { 49, 1 };
    return t;
}

// the value in the middle of each of `count` ticks
std::vector<i32> perTick(Audio& a, Memory& mem, size_t count) {
    std::vector<i32> out;
    for (size_t t = 0; t < count; t++) {
        out.push_back(outputs(a, mem, TICK)[TICK / 2]);
    }
    return out;
}

} // namespace

TEST_CASE("Track macros: volume, one step per tick (10 3.9, decision 41)", "[audio][fmtrack][macro]") {
    Memory mem;
    Audio a;

    SECTION("volume macro steps per tick, not per row") {
        macroTrack(macro(MACRO_VOLUME, { 64, 32 }), 3, 2).write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        CHECK( perTick(a, mem, 4) == std::vector<i32>{ 8000, 4000, 4000, 4000 } );
    }
    SECTION("the channel volume times the macro") {
        TrackBuilder t = macroTrack(macro(MACRO_VOLUME, { 64, 32 }), 1, 2);
        t.patterns[0][0][0].effect = 0xC;
        t.patterns[0][0][0].param = 32;
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        CHECK( perTick(a, mem, 2) == std::vector<i32>{ 4000, 2000 } );
    }
    SECTION("a new note restarts the macro") {
        TrackBuilder t = macroTrack(macro(MACRO_VOLUME, { 64, 32 }), 1, 3);
        t.patterns[0][2][0] = { 49 };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        CHECK( perTick(a, mem, 3) == std::vector<i32>{ 8000, 4000, 8000 } );
    }
    SECTION("pattern delay ticks step the macro") {
        TrackBuilder t = macroTrack(macro(MACRO_VOLUME, { 64, 48, 32, 16 }), 1, 2);
        t.patterns[0][0][0].effect = 0xE;
        t.patterns[0][0][0].param = 0xE2;
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        CHECK( perTick(a, mem, 4) == std::vector<i32>{ 8000, 6000, 4000, 2000 } );
    }
    SECTION("note off runs the release of a volume macro with a release point") {
        TrackBuilder t = macroTrack(macro(MACRO_VOLUME, { 64, 48, 0 }, MACRO_NONE, 1), 1, 5);
        t.patterns[0][2][0] = { CELL_NOTE_OFF };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        CHECK( perTick(a, mem, 5) == std::vector<i32>{ 8000, 6000, 6000, 0, 0 } );
    }
    SECTION("note off without a release point cuts") {
        TrackBuilder t = macroTrack(macro(MACRO_VOLUME, { 64, 48 }), 1, 4);
        t.patterns[0][2][0] = { CELL_NOTE_OFF };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        CHECK( perTick(a, mem, 3) == std::vector<i32>{ 8000, 6000, 0 } );
    }
}

TEST_CASE("Track macros: pitch on samples and FM (10 3.9)", "[audio][fmtrack][macro]") {
    SECTION("arpeggio on a sample, both pitch modes: an octave doubles the step") {
        for (u32 mode = 0; mode < 2; mode++) {
            Memory mem;
            Audio a;
            TrackBuilder t;
            t.pitch_mode = mode;
            t.speed = 2;
            BuiltSample ramp;
            for (i32 i = 0; i < 8000; i++) {
                ramp.frames.push_back(static_cast<i16>(i));
            }
            ramp.macro_count = 1;
            ramp.macros = macro(MACRO_ARPEGGIO, { 0, 12 });
            t.samples.push_back(ramp);
            t.pattern(0, 1);
            t.patterns[0][0][0] = { mode == 0 ? 49u : 73u, 1 };              // 1 frame / sample, period 107
            t.write(mem, TRACK_AT);
            REQUIRE( play(a, mem) == 0 );
            const auto s = outputs(a, mem, 2 * TICK);
            CAPTURE(mode);
            // the advance over each tick (the first sample of a tick plays the previous position)
            const i32 first = s[TICK - 1] - s[1];
            const i32 second = s[2 * TICK - 1] - s[TICK + 1];
            CHECK( first > 500 );
            CHECK( std::abs(second - 2 * first) <= 4 );
        }
    }
    SECTION("arpeggio on an FM channel: the note of each tick") {
        Memory mem;
        Audio a;
        TrackBuilder t = fmTrack(single(), 1);
        t.speed = 3;
        t.samples[0] = fmInstrument(single(), 1, macro(MACRO_ARPEGGIO, { 0, 7 }, 0));
        t.patterns[0][0][0] = { A4_CELL, 1 };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        const auto got = outputs(a, mem, 3 * TICK);

        GameFm g(single(), A4_CELL - 1);
        auto want = outputs(g.a, g.mem, TICK);
        for (u32 note : { A4_CELL - 1 + 7, A4_CELL - 1 }) {
            wr(g.a, g.mem, VOICE(0, VOICE_NOTE), note);
            const auto more = outputs(g.a, g.mem, TICK);
            want.insert(want.end(), more.begin(), more.end());
        }
        CHECK( got == want );
    }
    SECTION("TL macro on an FM channel") {
        Memory mem;
        Audio a;
        TrackBuilder t = fmTrack(single(), 1);
        t.speed = 2;
        t.samples[0] = fmInstrument(single(), 1, macro(MACRO_TL1, { 0, 127 }));
        t.patterns[0][0][0] = { A4_CELL, 1 };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        CHECK( peak(outputs(a, mem, TICK)) == 8168 << 2 );
        CHECK( peak(outputs(a, mem, TICK)) == 0 );
    }
}


//----- review of step 8: an FM key on at its final pitch (the attack rate includes key scaling)

TEST_CASE("FM key on uses the final pitch (10 3.9, review)", "[audio][fmtrack]") {
    // AR 28-30 with KS 3: rate >= 62 (instant attack) only at a high key code
    auto patch = [](u8 ar) {
        FmParams p = single();
        p.op[0][FM_AR] = ar;
        p.op[0][FM_KS] = 3;
        return p;
    };
    SECTION("a track channel sounds as a game voice") {
        for (u8 ar : { 28, 29, 30 }) {
            CAPTURE(static_cast<u32>(ar));
            Memory mem;
            Audio a;
            TrackBuilder t = fmTrack(patch(ar), 4);
            t.speed = 6;
            t.patterns[0][0][0] = { 85, 1 };            // note 84
            t.write(mem, TRACK_AT);
            REQUIRE( play(a, mem) == 0 );
            const auto got = outputs(a, mem, 2 * TICK);
            GameFm g(patch(ar), 84);
            const auto want = outputs(g.a, g.mem, 2 * TICK);
            CHECK( peak(want) > 8168 );
            CHECK( got == want );
        }
    }
    SECTION("a game voice keys on with its first arpeggio value") {
        for (u8 ar : { 28, 29, 30 }) {
            CAPTURE(static_cast<u32>(ar));
            GameFm g(patch(ar), 0, macro(MACRO_ARPEGGIO, { 84 }), 1);
            GameFm h(patch(ar), 84);
            const auto want = outputs(h.a, h.mem, TICK);
            CHECK( peak(want) > 8168 );
            CHECK( outputs(g.a, g.mem, TICK) == want );
        }
    }
}

TEST_CASE("Track macros: cut then a new note, pitch macro (10 3.9, review)", "[audio][fmtrack][macro]") {
    SECTION("a cut cell, then a note: the macro starts from its first value") {
        Memory mem;
        Audio a;
        TrackBuilder t = macroTrack(macro(MACRO_VOLUME, { 64, 32 }), 1, 4);
        t.patterns[0][1][0] = { CELL_NOTE_CUT };
        t.patterns[0][2][0] = { 49 };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        CHECK( perTick(a, mem, 4) == std::vector<i32>{ 8000, 0, 8000, 4000 } );
    }
    SECTION("pitch macro on an FM channel: 16 x 1/16 semitone = one semitone") {
        Memory mem;
        Audio a;
        TrackBuilder t = fmTrack(single(), 1);
        t.speed = 2;
        t.samples[0] = fmInstrument(single(), 1, macro(MACRO_PITCH, { 0, 16 }));
        t.patterns[0][0][0] = { A4_CELL, 1 };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        const auto got = outputs(a, mem, 2 * TICK);

        GameFm g(single(), A4_CELL - 1);
        auto want = outputs(g.a, g.mem, TICK);
        wr(g.a, g.mem, VOICE(0, VOICE_NOTE), A4_CELL);
        const auto rest = outputs(g.a, g.mem, TICK);
        want.insert(want.end(), rest.begin(), rest.end());
        CHECK( got == want );
    }
}

TEST_CASE("scaleStep and periodPitch128 at their limits (10 3.9, review)", "[audio][fmtrack]") {
    constexpr u64 STEP_LIMIT = u64{1} << 48;
    CHECK( scaleStep(12345, 0) == 12345 );
    CHECK( scaleStep(u64{1} << 32, 1536) == u64{1} << 33 );
    CHECK( scaleStep(u64{1} << 32, -1536) == u64{1} << 31 );
    CHECK( scaleStep(STEP_LIMIT, 96 * 128 * 2) == STEP_LIMIT );
    CHECK( scaleStep(1, -96 * 128 * 2) == 0 );
    CHECK( scaleStep(u64{1} << 33, 96 * 128 * 2) == STEP_LIMIT );          // 2^49 clamped
    CHECK( scaleStep(u64{1} << 20, 96 * 128 * 2) == u64{1} << 36 );
    // 36 x 128 + 1536 log2(856 / p): 12186.8 at 28, 0 at 6848
    CHECK( periodPitch128(6848) == 0 );
    CHECK( std::abs(periodPitch128(28) - 12187) <= 1 );
    CHECK( periodPitch128(1) == periodPitch128(28) );
    CHECK( periodPitch128(100000) == 0 );
}

TEST_CASE("Track macros: a trigger that plays nothing clears the macros (review)", "[audio][fmtrack][macro]") {
    Memory mem;
    Audio a;
    // a 2-frame sample with no loop and a looped volume macro; row 1: 9xx past the end, no sound
    TrackBuilder t;
    t.speed = 1;
    BuiltSample s;
    s.frames = { 8000, 8000 };
    s.macro_count = 1;
    s.macros = macro(MACRO_VOLUME, { 64, 0 }, MACRO_NONE, 0);
    t.samples.push_back(s);
    t.pattern(0, 3);
    t.patterns[0][0][0] = { 49, 1 };
    t.patterns[0][1][0] = { 49, 0, CELL_VOLUME_NONE, 0x9, 1 };
    t.write(mem, TRACK_AT);
    REQUIRE( play(a, mem) == 0 );
    outputs(a, mem, TICK);
    outputs(a, mem, TICK);
    CHECK( !a.voiceMacros(AUDIO_FM_VOICES).hasReleasingVolume() );
}

TEST_CASE("Track macros: retrigger, delay, note off with E9x (10 3.9, review)", "[audio][fmtrack][macro]") {
    Memory mem;
    Audio a;

    SECTION("E9x restarts the macro at each retrigger") {
        TrackBuilder t = macroTrack(macro(MACRO_VOLUME, { 64, 48, 32 }), 4, 1);
        t.patterns[0][0][0].effect = 0xE;
        t.patterns[0][0][0].param = 0x92;                // retrigger every 2 ticks
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        CHECK( perTick(a, mem, 4) == std::vector<i32>{ 8000, 6000, 8000, 6000 } );
    }
    SECTION("EDx: the old macro steps until the delayed note restarts it") {
        TrackBuilder t = macroTrack(macro(MACRO_VOLUME, { 64, 48, 32, 16 }), 4, 2);
        t.patterns[0][1][0] = { 49, 0, CELL_VOLUME_NONE, 0xE, 0xD2 };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        CHECK( perTick(a, mem, 8) == std::vector<i32>{ 8000, 6000, 4000, 2000, 2000, 2000, 8000, 6000 } );
    }
    SECTION("FM: note off with E9x on the same row is not undone at tick 0") {
        FmParams p = single();
        p.op[0][FM_RR] = 15;                             // a fast release
        TrackBuilder t = fmTrack(p, 3);
        t.speed = 6;
        t.patterns[0][0][0] = { A4_CELL, 1 };
        t.patterns[0][1][0] = { CELL_NOTE_OFF, 0, CELL_VOLUME_NONE, 0xE, 0x99 };  // E99: no later retrigger
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        outputs(a, mem, 6 * TICK + 1);                   // row 1, tick 0 has run
        CHECK( ((rd(a, VOICE(0, VOICE_STATUS)) >> 16) & 3) == 3 );
        const auto rest = outputs(a, mem, 5 * TICK - 1);  // the rest of row 1: released, never retriggered
        CHECK( peak(rest, 4 * TICK) == 0 );
    }
    SECTION("a sample released to 0 by its volume macro stops") {
        TrackBuilder t = macroTrack(macro(MACRO_VOLUME, { 64, 48, 0 }, MACRO_NONE, 1), 1, 5);
        t.patterns[0][2][0] = { CELL_NOTE_OFF };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        perTick(a, mem, 3);
        CHECK( (rd(a, VOICE(AUDIO_FM_VOICES, VOICE_STATUS)) & 1) == 1 );
        perTick(a, mem, 1);
        CHECK( (rd(a, VOICE(AUDIO_FM_VOICES, VOICE_STATUS)) & 1) == 0 );
    }
}

TEST_CASE("Track macros: sample pitch macro in both modes (10 3.9, review)", "[audio][fmtrack][macro]") {
    // a ramp sample; the macro adds +16 (one semitone) at tick 1. Mode 0 must sound exactly as a game
    // voice whose note goes up a semitone; mode 1 as the period of the semitone above (scaled step).
    BuiltSample ramp;
    for (i32 i = 0; i < 30000; i++) {
        ramp.frames.push_back(static_cast<i16>(i));
    }
    ramp.rate = 8363;                                    // a rate where the two roundings differ
    ramp.macro_count = 1;
    ramp.macros = macro(MACRO_PITCH, { 0, 16 }, 1);      // +1 semitone per tick from tick 1 (loop)
    SECTION("mode 0: exactly the cents of the note plus the macro") {
        Memory mem;
        Audio a;
        TrackBuilder t;
        t.speed = 1;
        t.samples.push_back(ramp);
        t.pattern(0, 4);
        t.patterns[0][0][0] = { 49, 1 };
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        outputs(a, mem, TICK + 1);                       // tick 1 has run: macro +16
        const SampleHeader& h = a.trackChannel(0, 0).header;
        CHECK( a.voiceStep(AUDIO_FM_VOICES) == samplePitchStep(h.rate, (48 - static_cast<i32>(h.base_note)) * 128 + 128) );
        CHECK( a.voiceStep(AUDIO_FM_VOICES) != scaleStep(samplePitchStep(h.rate, 0), 128) );   // the test bites
    }
    SECTION("mode 1: the period's step raised by the macro") {
        Memory mem;
        Audio a;
        TrackBuilder t;
        t.pitch_mode = PITCH_MODE_AMIGA;
        t.speed = 1;
        t.samples.push_back(ramp);
        t.pattern(0, 4);
        t.patterns[0][0][0] = { 37, 1 };                 // period 856
        t.write(mem, TRACK_AT);
        REQUIRE( play(a, mem) == 0 );
        outputs(a, mem, TICK + 1);
        CHECK( a.voiceStep(AUDIO_FM_VOICES) == scaleStep(periodStep(856), 128) );
    }
}
