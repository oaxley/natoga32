#include <catch2/catch_all.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <vector>

#include "core/audio/audio.h"
#include "core/audio/macro.h"
#include "core/memory/memory.h"

using namespace vc;

// 10 step 8: macros (10 3.9, decision 41), Furnace sequence rules

namespace {

constexpr u32 AT = 0x1000;

std::vector<u8> macroBytes(u32 target, std::vector<i32> values, u32 loop = MACRO_NONE, u32 release = MACRO_NONE) {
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

void put(Memory& mem, u32 at, const std::vector<u8>& bytes) {
    for (size_t i = 0; i < bytes.size(); i++) {
        mem.write8(MMAP_AUDIO_RAM + at + static_cast<u32>(i), bytes[i]);
    }
}

MacroSet one(u32 target, std::vector<i32> values, u32 loop = MACRO_NONE, u32 release = MACRO_NONE) {
    Memory mem;
    put(mem, AT, macroBytes(target, values, loop, release));
    MacroSet set;
    u32 end = 0;
    REQUIRE( readMacros(mem, AT, 1, true, set, end) == AUDIO_ERR_OK );
    return set;
}

// the volume after start, then after each of `steps` steps; `release_at` = index of the step before which
// release() is called (-1 = never)
std::vector<u32> volumes(const MacroSet& set, int steps, int release_at = -1) {
    MacroRunner r;
    r.start(set);
    std::vector<u32> out = { r.output().volume };
    for (int i = 0; i < steps; i++) {
        if (i == release_at) {
            r.release();
        }
        r.step();
        out.push_back(r.output().volume);
    }
    return out;
}

} // namespace

TEST_CASE("Macro format: fields checked, size padded to 4 (10 3.9)", "[audio][macro]") {
    Memory mem;
    MacroSet set;
    u32 end = 0;

    SECTION("largest valid macros") {
        std::vector<u8> all = macroBytes(MACRO_TL4, std::vector<i32>(64, 127), 63, 63);
        const auto vol = macroBytes(MACRO_VOLUME, { 0, 64 });
        const auto arp = macroBytes(MACRO_ARPEGGIO, { -128, 127, 0 });
        const auto pit = macroBytes(MACRO_PITCH, { -5, 4, 3, 2, 1 });
        all.insert(all.end(), vol.begin(), vol.end());
        all.insert(all.end(), arp.begin(), arp.end());
        all.insert(all.end(), pit.begin(), pit.end());
        put(mem, AT, all);
        REQUIRE( readMacros(mem, AT, 4, true, set, end) == AUDIO_ERR_OK );
        CHECK( set.count == 4 );
        CHECK( end == AT + 68 + 8 + 8 + 12 );
        CHECK( set.defs[0].target == MACRO_TL4 );
        CHECK( set.defs[0].length == 64 );
        CHECK( set.defs[2].values[0] == -128 );
        CHECK( set.defs[3].values[0] == -5 );
    }
    SECTION("padding: lengths 3, 4, 5") {
        put(mem, AT, macroBytes(MACRO_PITCH, { 1, 2, 3 }));
        REQUIRE( readMacros(mem, AT, 1, true, set, end) == AUDIO_ERR_OK );
        CHECK( end == AT + 8 );
        put(mem, AT, macroBytes(MACRO_PITCH, { 1, 2, 3, 4 }));
        REQUIRE( readMacros(mem, AT, 1, true, set, end) == AUDIO_ERR_OK );
        CHECK( end == AT + 8 );
        put(mem, AT, macroBytes(MACRO_PITCH, { 1, 2, 3, 4, 5 }));
        REQUIRE( readMacros(mem, AT, 1, true, set, end) == AUDIO_ERR_OK );
        CHECK( end == AT + 12 );
    }
    SECTION("zero macros") {
        REQUIRE( readMacros(mem, AT, 0, false, set, end) == AUDIO_ERR_OK );
        CHECK( set.count == 0 );
        CHECK( end == AT );
    }
    SECTION("bad fields: code 2") {
        struct Bad { std::vector<u8> bytes; bool fm; };
        const std::vector<Bad> bad = {
            { macroBytes(7, { 1 }), true },                         // target past TL4
            { macroBytes(MACRO_TL1, { 1 }), false },                // TL on a sample
            { { 0, 0, 255, 255 }, true },                           // length 0
            { macroBytes(MACRO_PITCH, std::vector<i32>(65, 0)), true },     // length 65
            { macroBytes(MACRO_PITCH, { 1, 2 }, 2), true },         // loop = length
            { macroBytes(MACRO_PITCH, { 1, 2 }, MACRO_NONE, 2), true },     // release = length
            { macroBytes(MACRO_VOLUME, { 65 }), true },             // volume past 64
            { macroBytes(MACRO_VOLUME, { -1 }), true },             // negative volume
            { macroBytes(MACRO_TL2, { 128 }), true },               // TL past 127 (as unsigned: -128)
        };
        for (size_t i = 0; i < bad.size(); i++) {
            Memory m;
            put(m, AT, bad[i].bytes);
            CAPTURE(i);
            CHECK( readMacros(m, AT, 1, bad[i].fm, set, end) == AUDIO_ERR_DATA );
        }
    }
    SECTION("past Audio RAM: code 1") {
        const u32 at = AUDIO_RAM_SIZE - 8;
        put(mem, at, { MACRO_PITCH, 8, 255, 255, 0, 0, 0, 0 });
        CHECK( readMacros(mem, at, 1, true, set, end) == AUDIO_ERR_RANGE );
        CHECK( readMacros(mem, AUDIO_RAM_SIZE - 2, 1, true, set, end) == AUDIO_ERR_RANGE );
    }
}

TEST_CASE("Macro runner: loop, release and hold as Furnace (10 3.9, decision 41)", "[audio][macro]") {
    SECTION("no loop, no release: holds the last value") {
        CHECK( volumes(one(MACRO_VOLUME, { 10, 20, 30, 40 }), 5) == std::vector<u32>{ 10, 20, 30, 40, 40, 40 } );
    }
    SECTION("loop 1") {
        CHECK( volumes(one(MACRO_VOLUME, { 10, 20, 30, 40 }, 1), 7)
               == std::vector<u32>{ 10, 20, 30, 40, 20, 30, 40, 20 } );
    }
    SECTION("release 2, no loop: sustains at the release point, then runs to the end (its value once more)") {
        CHECK( volumes(one(MACRO_VOLUME, { 10, 20, 30, 40 }, MACRO_NONE, 2), 6, 4)
               == std::vector<u32>{ 10, 20, 30, 30, 30, 30, 40 } );
    }
    SECTION("loop 0 before release 2: loops while held") {
        CHECK( volumes(one(MACRO_VOLUME, { 10, 20, 30, 40 }, 0, 2), 7, 5)
               == std::vector<u32>{ 10, 20, 30, 10, 20, 30, 30, 40 } );
    }
    SECTION("loop 3 after release 1: held at the release point, released runs and loops at the end") {
        CHECK( volumes(one(MACRO_VOLUME, { 10, 20, 30, 40 }, 3, 1), 7, 3)
               == std::vector<u32>{ 10, 20, 20, 20, 20, 30, 40, 40 } );
    }
    SECTION("loop at the release point: held there, loops from it after release") {
        CHECK( volumes(one(MACRO_VOLUME, { 10, 20, 30 }, 1, 1), 7, 3)
               == std::vector<u32>{ 10, 20, 20, 20, 20, 30, 20, 30 } );
    }
    SECTION("released before the release point: jumps to it") {
        CHECK( volumes(one(MACRO_VOLUME, { 10, 20, 30, 40, 50 }, MACRO_NONE, 3), 2, 0)
               == std::vector<u32>{ 10, 40, 50 } );
    }
    SECTION("a volume macro is flagged, the others give volume 64") {
        MacroRunner r;
        r.start(one(MACRO_VOLUME, { 10 }));
        CHECK( r.output().has_volume );
        r.start(one(MACRO_PITCH, { 1 }));
        CHECK( !r.output().has_volume );
        CHECK( r.output().volume == 64 );
    }
    SECTION("release point flag") {
        MacroRunner r;
        r.start(one(MACRO_VOLUME, { 10, 0 }, MACRO_NONE, 1));
        CHECK( r.hasReleasingVolume() );
        r.start(one(MACRO_VOLUME, { 10, 0 }));
        CHECK( !r.hasReleasingVolume() );
        r.start(one(MACRO_PITCH, { 10, 0 }, MACRO_NONE, 1));
        CHECK( !r.hasReleasingVolume() );
    }
}

TEST_CASE("Macro runner: pitch, arpeggio, TL values (10 3.9)", "[audio][macro]") {
    SECTION("pitch accumulates 1/16 semitone, clamped at 96 semitones") {
        MacroRunner r;
        r.start(one(MACRO_PITCH, { 16 }, 0));
        CHECK( r.output().pitch128 == 128 );
        r.step();
        CHECK( r.output().pitch128 == 256 );
        r.step();
        CHECK( r.output().pitch128 == 384 );
        for (int i = 0; i < 200; i++) {
            r.step();
        }
        CHECK( r.output().pitch128 == 96 * 128 );
        r.start(one(MACRO_PITCH, { -128 }, 0));
        for (int i = 0; i < 200; i++) {
            r.step();
        }
        CHECK( r.output().pitch128 == -96 * 128 );
    }
    SECTION("arpeggio replaces its offset") {
        MacroRunner r;
        r.start(one(MACRO_ARPEGGIO, { 0, 4, 7 }, 0));
        std::vector<i32> got = { r.output().pitch128 };
        for (int i = 0; i < 3; i++) {
            r.step();
            got.push_back(r.output().pitch128);
        }
        CHECK( got == std::vector<i32>{ 0, 512, 896, 0 } );
    }
    SECTION("arpeggio and pitch add") {
        Memory mem;
        auto b = macroBytes(MACRO_ARPEGGIO, { 12 });
        const auto p = macroBytes(MACRO_PITCH, { 8 });
        b.insert(b.end(), p.begin(), p.end());
        put(mem, AT, b);
        MacroSet set;
        u32 end = 0;
        REQUIRE( readMacros(mem, AT, 2, true, set, end) == AUDIO_ERR_OK );
        MacroRunner r;
        r.start(set);
        CHECK( r.output().pitch128 == 12 * 128 + 64 );
    }
    SECTION("TL of operator 2") {
        MacroRunner r;
        r.start(one(MACRO_TL2, { 0, 127, 64 }));
        CHECK( r.output().tl == std::array<i32, 4>{ -1, 0, -1, -1 } );
        r.step();
        CHECK( r.output().tl == std::array<i32, 4>{ -1, 127, -1, -1 } );
        r.step();
        CHECK( r.output().tl[1] == 64 );
    }
    SECTION("clear: no macro") {
        MacroRunner r;
        r.start(one(MACRO_VOLUME, { 10 }));
        r.clear();
        r.step();
        CHECK( !r.output().has_volume );
        CHECK( r.output().volume == 64 );
        CHECK( r.output().pitch128 == 0 );
    }
}


//----- macros on game voices: one step per 960 samples from the key on (10 3.9, decision 41)

#include "core/audio/fm_voice.h"

namespace {

constexpr u32 VOICE(u32 v, u32 reg) { return AUDIO_VOICE_BASE + v * AUDIO_VOICE_SIZE + reg; }
constexpr u32 SV = AUDIO_FM_VOICES;                 //< the first sample voice
constexpr u32 STEP = 960;

void wr(Audio& a, Memory& mem, u32 offset, u32 value) {
    u32 event = 0;
    REQUIRE( a.writeRegister(offset, 4, value, mem, event) );
}

// a 16-bit N32S at AT, 48 kHz at note 48, followed by `macros`
void putSample(Memory& mem, const std::vector<i32>& frames, u32 loop_length, u32 macro_count,
               const std::vector<u8>& macros) {
    const u32 at = MMAP_AUDIO_RAM + AT;
    mem.write32(at, SAMPLE_MAGIC);
    const u8 head[] = { 1, 1, 64, 48 };
    for (u32 i = 0; i < 4; i++) {
        mem.write8(at + 4 + i, head[i]);
    }
    mem.write32(at + 8, AUDIO_SAMPLE_RATE);
    mem.write32(at + 0x0C, static_cast<u32>(frames.size()));
    mem.write32(at + 0x10, 0);
    mem.write32(at + 0x14, loop_length);
    mem.write8(at + 0x18, static_cast<u8>(macro_count));
    for (u32 i = 0x19; i < 0x20; i++) {
        mem.write8(at + i, 0);
    }
    for (size_t i = 0; i < frames.size(); i++) {
        mem.write16(at + 0x20 + 2 * static_cast<u32>(i), static_cast<u16>(frames[i]));
    }
    put(mem, (AT + 0x20 + 2 * static_cast<u32>(frames.size()) + 3) & ~3u, macros);
}

struct Game {
    Memory mem;
    Audio a;

    Game() { wr(a, mem, AUDIO_CLAIM, 0xFF'FFFF); }

    void keyOn(u32 v, u32 note = 48) {
        wr(a, mem, VOICE(v, VOICE_INSTR), AT);
        wr(a, mem, VOICE(v, VOICE_NOTE), note);
        wr(a, mem, VOICE(v, VOICE_KEY), VOICE_KEY_ON);
    }

    // the left channel of n samples (centre pan, full master: the voice value)
    std::vector<i32> run(u32 n) {
        std::vector<i32> out;
        std::array<i16, 2> frame{};
        for (u32 i = 0; i < n; i++) {
            a.step(mem);
            a.takeSamples(frame.data(), 1);
            out.push_back(frame[0]);
        }
        return out;
    }
};

// a constant 8000 that loops forever
const std::vector<i32> FLAT(16, 8000);

bool all(const std::vector<i32>& s, size_t from, size_t to, i32 value) {
    for (size_t i = from; i < to; i++) {
        if (s[i] != value) {
            UNSCOPED_INFO("sample " << i << " = " << s[i] << ", expected " << value);
            return false;
        }
    }
    return true;
}

i32 peak(const std::vector<i32>& s, size_t from, size_t to) {
    i32 m = 0;
    for (size_t i = from; i < to; i++) {
        m = std::max(m, std::abs(s[i]));
    }
    return m;
}

} // namespace

TEST_CASE("Macros on a game sample voice (10 3.9, decision 41)", "[audio][macro]") {
    Game g;

    SECTION("volume macro steps every 960 samples from the key on") {
        putSample(g.mem, FLAT, 16, 1, macroBytes(MACRO_VOLUME, { 64, 32, 16 }));
        g.keyOn(SV);
        const auto s = g.run(4 * STEP);
        CHECK( all(s, 0, STEP, 8000) );
        CHECK( all(s, STEP, 2 * STEP, 4000) );
        CHECK( all(s, 2 * STEP, 4 * STEP, 2000) );
    }
    SECTION("the macro multiplies VOICE_VOLUME") {
        putSample(g.mem, FLAT, 16, 1, macroBytes(MACRO_VOLUME, { 64, 32, 16 }));
        wr(g.a, g.mem, VOICE(SV, VOICE_VOLUME), 32);
        g.keyOn(SV);
        const auto s = g.run(3 * STEP);
        CHECK( all(s, 0, STEP, 4000) );
        CHECK( all(s, STEP, 2 * STEP, 2000) );
        CHECK( all(s, 2 * STEP, 3 * STEP, 1000) );
    }
    SECTION("key off runs the release part of a volume macro with a release point") {
        putSample(g.mem, FLAT, 16, 1, macroBytes(MACRO_VOLUME, { 64, 48, 0 }, MACRO_NONE, 1));
        g.keyOn(SV);
        auto s = g.run(3000);
        CHECK( all(s, 0, STEP, 8000) );
        CHECK( all(s, STEP, 3000, 6000) );
        wr(g.a, g.mem, VOICE(SV, VOICE_KEY), VOICE_KEY_OFF);
        s = g.run(3 * STEP);                        // samples 3000-5879; steps at 3840 and 4800
        CHECK( all(s, 0, 4800 - 3000, 6000) );
        CHECK( all(s, 4800 - 3000, 3 * STEP, 0) );
        // the release ended at 0: the voice stops (10 3.9)
        u32 status = 0;
        REQUIRE( g.a.readRegister(VOICE(SV, VOICE_STATUS), 4, status) );
        CHECK( (status & 1) == 0 );
    }
    SECTION("a release that ends above 0, or loops, keeps the voice") {
        for (const auto& m : { macroBytes(MACRO_VOLUME, { 64, 48, 8 }, MACRO_NONE, 1),
                               macroBytes(MACRO_VOLUME, { 64, 48, 0, 32 }, 2, 1) }) {
            Game h;
            putSample(h.mem, FLAT, 16, 1, m);
            h.keyOn(SV);
            h.run(STEP);
            wr(h.a, h.mem, VOICE(SV, VOICE_KEY), VOICE_KEY_OFF);
            h.run(6 * STEP);
            u32 status = 0;
            REQUIRE( h.a.readRegister(VOICE(SV, VOICE_STATUS), 4, status) );
            CHECK( (status & 1) == 1 );
        }
    }
    SECTION("held, a volume macro that reaches 0 keeps the voice") {
        putSample(g.mem, FLAT, 16, 1, macroBytes(MACRO_VOLUME, { 64, 0 }, MACRO_NONE, 1));
        g.keyOn(SV);
        g.run(4 * STEP);
        u32 status = 0;
        REQUIRE( g.a.readRegister(VOICE(SV, VOICE_STATUS), 4, status) );
        CHECK( (status & 1) == 1 );
    }
    SECTION("key off without a release point cuts") {
        putSample(g.mem, FLAT, 16, 1, macroBytes(MACRO_VOLUME, { 64, 48 }));
        g.keyOn(SV);
        g.run(100);
        wr(g.a, g.mem, VOICE(SV, VOICE_KEY), VOICE_KEY_OFF);
        CHECK( all(g.run(10), 0, 10, 0) );
    }
    SECTION("arpeggio macro: one octave up doubles the step") {
        std::vector<i32> ramp(4000);
        for (size_t i = 0; i < ramp.size(); i++) {
            ramp[i] = static_cast<i32>(i);
        }
        putSample(g.mem, ramp, 0, 1, macroBytes(MACRO_ARPEGGIO, { 0, 12 }));
        g.keyOn(SV);
        const auto s = g.run(STEP + 3);
        CHECK( s[STEP - 1] == static_cast<i32>(STEP - 1) );
        CHECK( s[STEP] == static_cast<i32>(STEP) );
        CHECK( s[STEP + 1] == static_cast<i32>(STEP + 2) );
        CHECK( s[STEP + 2] == static_cast<i32>(STEP + 4) );
    }
    SECTION("a key on after a cut restarts the macro") {
        putSample(g.mem, FLAT, 16, 1, macroBytes(MACRO_VOLUME, { 64, 32, 16 }));
        g.keyOn(SV);
        g.run(1500);
        wr(g.a, g.mem, VOICE(SV, VOICE_KEY), VOICE_KEY_CUT);
        g.keyOn(SV);
        const auto s = g.run(STEP + 1);
        CHECK( all(s, 0, STEP, 8000) );
        CHECK( s[STEP] == 4000 );
    }
    SECTION("a bad macro refuses the key on (code 2)") {
        putSample(g.mem, FLAT, 16, 1, macroBytes(MACRO_TL1, { 0 }));
        g.keyOn(SV);
        u32 error = 0;
        REQUIRE( g.a.readRegister(AUDIO_ERROR, 4, error) );
        CHECK( error == (AUDIO_ERR_DATA | SV << 8) );
        CHECK( all(g.run(10), 0, 10, 0) );
    }
}

TEST_CASE("Macros on a game FM voice (10 3.9)", "[audio][macro]") {
    Game g;
    // algorithm 12, operator 1 alone at full level, then a TL macro on operator 1
    const u32 base = MMAP_AUDIO_RAM + AT;
    g.mem.write32(base, FM_PATCH_MAGIC);
    const u8 header[] = { 1, 12, 0, 0, 0, 0, 1, 0 };
    for (u32 i = 0; i < 8; i++) {
        g.mem.write8(base + 4 + i, header[i]);
    }
    for (u32 k = 0; k < 4; k++) {
        const u8 op[12] = { 0, 1, 0, static_cast<u8>(k == 0 ? 0 : 127), 31, 0, 0, 0, 15, 0, 0, 0 };
        for (u32 f = 0; f < 12; f++) {
            g.mem.write8(base + FM_PATCH_HEADER_SIZE + k * FM_PATCH_OP_SIZE + f, op[f]);
        }
    }

    SECTION("TL macro on operator 1") {
        put(g.mem, AT + FM_PATCH_SIZE, macroBytes(MACRO_TL1, { 0, 127 }));
        g.keyOn(0, 57);
        const auto s = g.run(2 * STEP);
        CHECK( peak(s, 0, STEP) == 8168 << 2 );
        CHECK( peak(s, STEP, 2 * STEP) == 0 );
    }
    SECTION("key off: release of the operators and of the macros") {
        put(g.mem, AT + FM_PATCH_SIZE, macroBytes(MACRO_VOLUME, { 64, 0 }, MACRO_NONE, 0));
        g.mem.write8(base + FM_PATCH_HEADER_SIZE + FM_RR, 0);   // operator 1: a very slow release
        g.keyOn(0, 57);
        auto s = g.run(2 * STEP);
        CHECK( peak(s, 0, 2 * STEP) == 8168 << 2 );   // held at the release point
        wr(g.a, g.mem, VOICE(0, VOICE_KEY), VOICE_KEY_OFF);
        // samples 1920-4799: the operator still sounds, only the macro release (value 0) silences it
        s = g.run(3 * STEP);
        CHECK( peak(s, 0, STEP) > 8000 << 2 );
        CHECK( peak(s, STEP, 3 * STEP) == 0 );
    }
    SECTION("a refused key on, then a good one: the macros start fresh") {
        put(g.mem, AT + FM_PATCH_SIZE, macroBytes(7, { 0 }));
        g.keyOn(0, 57);
        CHECK( peak(g.run(10), 0, 10) == 0 );
        put(g.mem, AT + FM_PATCH_SIZE, macroBytes(MACRO_TL1, { 127, 0 }));
        g.keyOn(0, 57);
        const auto s = g.run(2 * STEP);
        CHECK( peak(s, 0, STEP) == 0 );
        CHECK( peak(s, STEP, 2 * STEP) == 8168 << 2 );
    }
    SECTION("a bad macro refuses the key on (code 2)") {
        put(g.mem, AT + FM_PATCH_SIZE, macroBytes(7, { 0 }));
        g.keyOn(0, 57);
        u32 error = 0;
        REQUIRE( g.a.readRegister(AUDIO_ERROR, 4, error) );
        CHECK( error == AUDIO_ERR_DATA );
    }
}
