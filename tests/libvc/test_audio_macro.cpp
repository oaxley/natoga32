#include <catch2/catch_all.hpp>

#include <vector>

#include "core/audio/audio.h"
#include "core/audio/macro.h"
#include "core/memory.h"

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
