#include <catch2/catch_all.hpp>

#include <array>
#include <vector>

#include "core/audio/audio.h"
#include "core/audio/sample_voice.h"
#include "core/memory/memory.h"
#include "vc/hw.h"

using namespace vc;

// 10 step 9: the echo (10 3.10)

namespace {

constexpr u32 SAMPLE_AT = 0x1000;
constexpr u32 ECHO_AT = 0x8000;
constexpr u32 DELAY = 100;                                //< frames
constexpr u32 SV = AUDIO_FM_VOICES;                       //< the first sample voice
constexpr u32 VOICE(u32 v, u32 reg) { return AUDIO_VOICE_BASE + v * AUDIO_VOICE_SIZE + reg; }

void wr(Audio& a, Memory& mem, u32 offset, u32 value) {
    u32 event = 0;
    REQUIRE( a.writeRegister(offset, 4, value, mem, event) );
}

// a 16-bit N32S at SAMPLE_AT, 48 kHz at note 48 (one frame per output sample), no loop
void putSample(Memory& mem, const std::vector<i16>& frames) {
    const u32 at = MMAP_AUDIO_RAM + SAMPLE_AT;
    mem.write32(at, SAMPLE_MAGIC);
    const u8 head[] = { 1, 1, 64, 48 };
    for (u32 i = 0; i < 4; i++) {
        mem.write8(at + 4 + i, head[i]);
    }
    mem.write32(at + 8, AUDIO_SAMPLE_RATE);
    mem.write32(at + 0x0C, static_cast<u32>(frames.size()));
    mem.write32(at + 0x10, 0);
    mem.write32(at + 0x14, 0);
    for (u32 i = 0x18; i < SAMPLE_HEADER_SIZE; i++) {
        mem.write8(at + i, 0);
    }
    for (size_t f = 0; f < frames.size(); f++) {
        mem.write16(at + SAMPLE_HEADER_SIZE + 2 * static_cast<u32>(f), static_cast<u16>(frames[f]));
    }
}

struct Echo {
    Memory mem;
    Audio a;

    // an echo of DELAY frames at ECHO_AT, wet `wet`, feedback `feedback`
    Echo(u32 wet, i32 feedback) {
        wr(a, mem, ECHO_OFFSET, ECHO_AT);
        wr(a, mem, ECHO_LENGTH, 4 * DELAY);
        wr(a, mem, ECHO_WET, wet);
        wr(a, mem, ECHO_FEEDBACK, static_cast<u32>(feedback));
        wr(a, mem, AUDIO_CLAIM, 0xFF'FFFF);
    }

    // a one-frame impulse of `value` on sample voice SV, echo send `send`, pan `pan`
    void impulse(i16 value, bool send = true, u32 pan = 128) {
        putSample(mem, { value, 0, 0, 0, 0, 0, 0, 0 });
        wr(a, mem, VOICE(SV, VOICE_INSTR), SAMPLE_AT);
        wr(a, mem, VOICE(SV, VOICE_NOTE), 48);
        wr(a, mem, VOICE(SV, VOICE_PAN), pan);
        wr(a, mem, VOICE(SV, VOICE_FLAGS), send ? 1 : 0);
        wr(a, mem, VOICE(SV, VOICE_KEY), VOICE_KEY_ON);
    }

    std::vector<std::array<i32, 2>> run(u32 n) {
        std::vector<std::array<i32, 2>> out;
        for (u32 i = 0; i < n; i++) {
            a.step(mem);
            i16 frame[2];
            REQUIRE( a.takeSamples(frame, 1) == 1 );
            out.push_back({ frame[0], frame[1] });
        }
        return out;
    }
};

// index of the first non-zero left value
size_t first(const std::vector<std::array<i32, 2>>& s) {
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i][0] != 0) {
            return i;
        }
    }
    FAIL("no impulse");
    return 0;
}

} // namespace


TEST_CASE("Echo: an impulse repeats every ECHO_LENGTH / 4 samples (10 3.10)", "[audio][echo]") {
    SECTION("feedback 64: x 1/2 per repeat") {
        Echo e(256, 64);
        e.impulse(16000);
        const auto s = e.run(5 * DELAY);
        const size_t i = first(s);
        CHECK( s[i][0] == 16000 );
        CHECK( s[i + DELAY][0] == 16000 );
        CHECK( s[i + 2 * DELAY][0] == 8000 );
        CHECK( s[i + 3 * DELAY][0] == 4000 );
        CHECK( s[i + DELAY - 1][0] == 0 );
        CHECK( s[i + DELAY + 1][0] == 0 );
        CHECK( s[i + 2 * DELAY][1] == 8000 );               // both sides
    }
    SECTION("negative feedback inverts each repeat") {
        Echo e(256, -128);
        e.impulse(16000);
        const auto s = e.run(4 * DELAY);
        const size_t i = first(s);
        CHECK( s[i + DELAY][0] == 16000 );
        CHECK( s[i + 2 * DELAY][0] == -16000 );
        CHECK( s[i + 3 * DELAY][0] == 16000 );
    }
    SECTION("wet 128: the repeats at half level, the dry part unchanged") {
        Echo e(128, 0);
        e.impulse(16000);
        const auto s = e.run(3 * DELAY);
        const size_t i = first(s);
        CHECK( s[i][0] == 16000 );
        CHECK( s[i + DELAY][0] == 8000 );
        CHECK( s[i + 2 * DELAY][0] == 0 );                  // feedback 0: one repeat
    }
    SECTION("the master volume applies to the wet signal too") {
        Echo e(256, 0);
        wr(e.a, e.mem, AUDIO_MASTER, 128);
        e.impulse(16000);
        const auto s = e.run(2 * DELAY);
        const size_t i = first(s);
        CHECK( s[i][0] == 8000 );
        CHECK( s[i + DELAY][0] == 8000 );
    }
    SECTION("the echo input is after the pan: pan 0 echoes on the left only") {
        Echo e(256, 0);
        e.impulse(16000, true, 0);
        const auto s = e.run(2 * DELAY);
        const size_t i = first(s);
        CHECK( s[i + DELAY][0] == 16000 );
        CHECK( s[i + DELAY][1] == 0 );
    }
}

TEST_CASE("Echo: send flag, mute, off (10 3.10)", "[audio][echo]") {
    SECTION("a voice without the echo flag has no echo") {
        Echo e(256, 64);
        e.impulse(16000, false);
        const auto s = e.run(3 * DELAY);
        const size_t i = first(s);
        for (size_t k = i + 1; k < s.size(); k++) {
            REQUIRE( s[k][0] == 0 );
        }
    }
    SECTION("echo mute removes the wet signal, the buffer still runs") {
        Echo e(256, 64);
        wr(e.a, e.mem, AUDIO_MUTE, AUDIO_MUTE_ECHO);
        e.impulse(16000);
        auto s = e.run(DELAY + 50);
        const size_t i = first(s);
        CHECK( s[i + DELAY][0] == 0 );
        wr(e.a, e.mem, AUDIO_MUTE, 0);
        const auto more = e.run(2 * DELAY);
        s.insert(s.end(), more.begin(), more.end());
        CHECK( s[i + 2 * DELAY][0] == 8000 );
    }
    SECTION("a muted voice does not reach the echo input either") {
        Echo e(256, 64);
        e.impulse(16000);
        wr(e.a, e.mem, AUDIO_MUTE, AUDIO_MUTE_SAMPLE);
        const auto s = e.run(3 * DELAY);
        for (const auto& f : s) {
            REQUIRE( f[0] == 0 );
        }
    }
    SECTION("ECHO_LENGTH 0: no echo, Audio RAM untouched") {
        Echo e(256, 64);
        wr(e.a, e.mem, ECHO_LENGTH, 0);
        e.mem.write32(MMAP_AUDIO_RAM + ECHO_AT, 0x1234'5678);
        e.impulse(16000);
        const auto s = e.run(2 * DELAY);
        const size_t i = first(s);
        CHECK( s[i + DELAY][0] == 0 );
        CHECK( e.mem.read32(MMAP_AUDIO_RAM + ECHO_AT) == 0x1234'5678 );
    }
}

TEST_CASE("Echo: the buffer is Audio RAM (10 3.10)", "[audio][echo]") {
    SECTION("a frame stored by the game plays at its position; left and right apart") {
        Echo e(256, 0);
        e.mem.write16(MMAP_AUDIO_RAM + ECHO_AT, static_cast<u16>(1000));
        e.mem.write16(MMAP_AUDIO_RAM + ECHO_AT + 2, static_cast<u16>(-2000));
        e.mem.write16(MMAP_AUDIO_RAM + ECHO_AT + 4 * 7, static_cast<u16>(300));
        const auto s = e.run(DELAY + 1);
        CHECK( s[0][0] == 1000 );
        CHECK( s[0][1] == -2000 );
        CHECK( s[7][0] == 300 );
        CHECK( s[7][1] == 0 );
        CHECK( s[DELAY][0] == 0 );                          // feedback 0, no input: the frame was cleared
    }
    SECTION("ECHO_OFFSET written: the position restarts at the buffer start") {
        Echo e(256, 0);
        e.run(37);
        e.mem.write16(MMAP_AUDIO_RAM + ECHO_AT, static_cast<u16>(1234));
        wr(e.a, e.mem, ECHO_OFFSET, ECHO_AT);
        const auto s = e.run(1);
        CHECK( s[0][0] == 1234 );
    }
    SECTION("writes stay inside the buffer; the position wraps") {
        Echo e(256, 64);
        e.mem.write32(MMAP_AUDIO_RAM + ECHO_AT - 4, 0xAAAA'AAAA);
        e.mem.write32(MMAP_AUDIO_RAM + ECHO_AT + 4 * DELAY, 0x5555'5555);
        e.impulse(16000);
        const auto s = e.run(5 * DELAY);
        const size_t i = first(s);
        CHECK( s[i + 4 * DELAY][0] == 2000 );
        CHECK( e.mem.read32(MMAP_AUDIO_RAM + ECHO_AT - 4) == 0xAAAA'AAAA );
        CHECK( e.mem.read32(MMAP_AUDIO_RAM + ECHO_AT + 4 * DELAY) == 0x5555'5555 );
    }
    SECTION("the stored frame is clipped to 16 bits") {
        // the impulse plays at the first sample, on echo position 0, where the game stored 30000
        Echo e(0, 127);
        e.mem.write16(MMAP_AUDIO_RAM + ECHO_AT, static_cast<u16>(30000));
        e.mem.write16(MMAP_AUDIO_RAM + ECHO_AT + 2, static_cast<u16>(-30000));
        e.impulse(30000);
        const auto s = e.run(1);
        CHECK( s[0][0] == 30000 );                          // wet 0: the dry impulse only
        // 30000 + 30000 x 127 / 128 = 59765 -> 32767; right: 30000 - 29765 = 235
        CHECK( static_cast<i16>(e.mem.read16(MMAP_AUDIO_RAM + ECHO_AT)) == 32767 );
        CHECK( static_cast<i16>(e.mem.read16(MMAP_AUDIO_RAM + ECHO_AT + 2)) == 30000 + ((-30000 * 127) >> 7) );
    }
}
