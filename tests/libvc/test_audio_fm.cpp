#include <catch2/catch_all.hpp>

#include <array>
#include <cmath>
#include <vector>

#include "core/audio/audio.h"
#include "core/audio/fm_tables.h"
#include "core/audio/fm_voice.h"
#include "core/memory/memory.h"

using namespace vc;

// 10 step 7: FM voices (10 3.4, 3.7)

namespace {

constexpr u32 VOICE(u32 v, u32 reg) { return AUDIO_VOICE_BASE + v * AUDIO_VOICE_SIZE + reg; }
constexpr u32 PATCH_AT = 0x1000;
constexpr u32 A4 = 57;

u32 rd(const Audio& a, u32 offset) {
    u32 value = 0xDEAD'BEEF;
    REQUIRE( a.readRegister(offset, 4, value) );
    return value;
}

void wr(Audio& a, Memory& mem, u32 offset, u32 value) {
    u32 event = 0;
    REQUIRE( a.writeRegister(offset, 4, value, mem, event) );
}

u32 errorOf(u32 code, u32 voice) { return code | voice << 8; }

// an operator that sounds at full level at once and holds: AR 31, no decay, RR 15
FmOpParams loud(u32 waveform = 0, u32 mul = 1) {
    return { static_cast<u8>(waveform), static_cast<u8>(mul), 0, 0, 31, 0, 0, 0, 15, 0, 0 };
}

// an operator that never sounds
FmOpParams mute() {
    return { 0, 1, 0, 127, 31, 0, 0, 0, 15, 0, 0 };
}

FmParams patch(u32 algorithm, std::array<FmOpParams, 4> ops, u32 feedback = 0) {
    FmParams p;
    p.op = ops;
    p.algorithm = static_cast<u8>(algorithm);
    p.feedback = static_cast<u8>(feedback);
    return p;
}

void putPatch(Memory& mem, u32 at, const FmParams& p) {
    const u32 base = MMAP_AUDIO_RAM + at;
    mem.write32(base, FM_PATCH_MAGIC);
    const u8 header[] = { 1, p.algorithm, p.feedback, p.lfo_speed, p.pms, p.ams, p.macros, 0 };
    for (u32 i = 0; i < 8; i++) {
        mem.write8(base + 4 + i, header[i]);
    }
    for (u32 k = 0; k < 4; k++) {
        for (u32 f = 0; f < FM_PATCH_OP_SIZE; f++) {
            mem.write8(base + FM_PATCH_HEADER_SIZE + k * FM_PATCH_OP_SIZE + f, f < FM_OP_FIELDS ? p.op[k][f] : 0);
        }
    }
}

struct Fm {
    Memory mem;
    Audio a;

    Fm() { wr(a, mem, AUDIO_CLAIM, 0xFF); }

    void keyOn(u32 v, const FmParams& p, u32 note = A4) {
        putPatch(mem, PATCH_AT, p);
        wr(a, mem, VOICE(v, VOICE_INSTR), PATCH_AT);
        wr(a, mem, VOICE(v, VOICE_NOTE), note);
        wr(a, mem, VOICE(v, VOICE_KEY), VOICE_KEY_ON);
    }

    // the left channel of n samples (centre pan, full volumes: left = the voice value)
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

i32 peak(const std::vector<i32>& s) {
    i32 m = 0;
    for (i32 v : s) {
        m = std::max(m, std::abs(v));
    }
    return m;
}

// rising zero crossings over the samples
u32 cycles(const std::vector<i32>& s) {
    u32 n = 0;
    for (size_t i = 1; i < s.size(); i++) {
        n += (s[i - 1] < 0 && s[i] >= 0) ? 1 : 0;
    }
    return n;
}

} // namespace

TEST_CASE("Audio FM: tables (10 3.7)", "[audio]") {
    // the YM2612 exponent: 0 dB = 8168, 6 dB per 0x100
    REQUIRE( FM_OUTPUT_PEAK == 8168 );
    REQUIRE( fmAttenuationToVolume(0) == 8168 );
    REQUIRE( fmAttenuationToVolume(0x100) == 4084 );
    REQUIRE( fmAttenuationToVolume(0x1000) == 0 );

    // sine: quarter table mirrored and negated; peak at index 255/256, zero-ish at 0
    REQUIRE( fmWaveValue(0, 0, 0) == fmAttenuationToVolume(0x859) );
    REQUIRE( fmWaveValue(0, 255, 0) == 8168 );
    REQUIRE( fmWaveValue(0, 256, 0) == 8168 );
    REQUIRE( fmWaveValue(0, 767, 0) == -8168 );
    for (u32 i = 0; i < 512; i++) {
        CAPTURE(i);
        REQUIRE( fmWaveValue(0, i + 512, 0) == -fmWaveValue(0, i, 0) );
        REQUIRE( fmWaveValue(0, 511 - i, 0) == fmWaveValue(0, i, 0) );
    }

    // square: full level, sign by half
    REQUIRE( fmWaveValue(1, 0, 0) == 8168 );
    REQUIRE( fmWaveValue(1, 511, 0) == 8168 );
    REQUIRE( fmWaveValue(1, 512, 0) == -8168 );

    // triangle and saw: within one log step (< 0.3 %) of the straight line
    for (u32 i = 0; i < FM_WAVE_LENGTH; i++) {
        CAPTURE(i);
        const u32 quarter = (i & 0x100) ? (~i & 0xFF) : (i & 0xFF);
        const double tri = (2.0 * quarter + 1) / 512 * 8168 * ((i & 0x200) ? -1 : 1);
        REQUIRE( std::abs(fmWaveValue(2, i, 0) - tri) <= std::max(1.0, std::abs(tri) * 0.003) );
        const double saw = (i < 512 ? (2.0 * i + 1) / 1024 : (2.0 * i + 1) / 1024 - 2) * 8168;
        REQUIRE( std::abs(fmWaveValue(3, i, 0) - saw) <= std::max(1.0, std::abs(saw) * 0.003) );
    }
    REQUIRE( fmWaveValue(2, 255, 0) == fmAttenuationToVolume(1) );   // 511/512 of full scale
    REQUIRE( fmWaveValue(3, 511, 0) == 8168 );
    REQUIRE( fmWaveValue(3, 512, 0) == -8168 );
}

TEST_CASE("Audio FM: one operator, algorithm 12, A-4 is a 440 Hz sine at full level (10 3.7)", "[audio]") {
    Fm f;
    f.keyOn(0, patch(12, { loud(), mute(), mute(), mute() }));
    REQUIRE( (rd(f.a, VOICE(0, VOICE_STATUS)) & 1) == 1 );
    REQUIRE( rd(f.a, AUDIO_ERROR) == 0 );

    const auto s = f.run(48'000);
    // the operator peak (8168, the YM2612 table) shifted left by 2
    REQUIRE( peak(s) == 8168 << 2 );
    REQUIRE( cycles(s) >= 439 );
    REQUIRE( cycles(s) <= 440 );

    // the step itself is exact to the note table: 440 / 48000 of a cycle
    const FmPitch p = FmPitch::fromNote(A4 * 128);
    REQUIRE( std::abs(static_cast<double>(p.step) / 4294967296.0 * 48000 - 440) < 1e-5 );
    // and the YM2612 block / F-number of A-4: block 4, 440 x 2^21 / (7670453 / 144) / 2^4 = 1082.7
    REQUIRE( p.block == 4 );
    REQUIRE( p.fnum == 1083 );

    // shape: a sine (each sample within 1 % of full scale of the ideal)
    for (u32 i = 0; i < 200; i++) {
        CAPTURE(i);
        const double ideal = std::sin(2 * M_PI * 440.0 * i / 48000) * (8168 << 2);
        REQUIRE( std::abs(s[i] - ideal) < 0.01 * 32768 );
    }
}

TEST_CASE("Audio FM: pitch follows the note and MUL (10 3.7)", "[audio]") {
    for (u32 mul : { 0u, 1u, 2u, 3u }) {
        Fm f;
        f.keyOn(0, patch(12, { loud(0, mul), mute(), mute(), mute() }), A4 - 12);        // 220 Hz
        const double expected = 220.0 * (mul == 0 ? 0.5 : mul);
        CAPTURE(mul);
        REQUIRE( std::abs(cycles(f.run(48'000)) - expected) <= 1 );
    }
}

TEST_CASE("Audio FM: each algorithm routes as the table (10 3.7)", "[audio]") {
    // carriers of each algorithm, operator k = bit k - 1
    const std::array<u32, 13> carriers = {
        0b0001, 0b0001, 0b0001, 0b0001, 0b0011, 0b0011, 0b0101, 0b0011, 0b0001, 0b0111, 0b0111, 0b0001, 0b1111
    };
    for (u32 alg = 0; alg < 13; alg++) {
        // one operator at a time sounds, the others muted: output only when it is a carrier
        for (u32 k = 0; k < 4; k++) {
            std::array<FmOpParams, 4> ops = { mute(), mute(), mute(), mute() };
            ops[k] = loud();
            Fm f;
            f.keyOn(0, patch(alg, ops));
            CAPTURE(alg, k);
            REQUIRE( peak(f.run(200)) == (((carriers[alg] >> k) & 1) ? 8168 << 2 : 0) );
        }
    }
}

TEST_CASE("Audio FM: modulators wire to the right operators (10 3.7)", "[audio]") {
    // reference: the carrier alone (a clean sine); a modulator changes the carrier's samples only
    // when it is wired to it, directly or through another operator
    const auto run = [](u32 alg, std::array<FmOpParams, 4> ops) {
        Fm f;
        f.keyOn(0, patch(alg, ops));
        return f.run(400);
    };
    // algorithm 0: 4->3->2->1. Op 1 alone vs op 1 with op 2 at full level: differs
    const auto clean = run(0, { loud(), mute(), mute(), mute() });
    REQUIRE( run(0, { loud(), loud(0, 2), mute(), mute() }) != clean );
    // algorithm 6: 2->1, 4->3; 1 and 3 out. Op 4 sounding changes op 3 only: op 1 + op 3 vs op 1 + op 3 + op 4
    const auto both = run(6, { loud(), mute(), loud(0, 2), mute() });
    const auto modulated = run(6, { loud(), mute(), loud(0, 2), loud(0, 3) });
    REQUIRE( modulated != both );
    // op 2 in algorithm 6 changes op 1, so (1 + 2 + 3) differs from (1 + 3) too
    REQUIRE( run(6, { loud(), loud(0, 3), loud(0, 2), mute() }) != both );
    // algorithm 12: no modulation, outputs add: 1 + 2 at the same pitch = twice one, clamped
    const auto one = run(12, { loud(), mute(), mute(), mute() });
    const auto two = run(12, { loud(), loud(), mute(), mute() });
    for (size_t i = 0; i < one.size(); i++) {
        CAPTURE(i);
        REQUIRE( two[i] == std::clamp(2 * (one[i] / 4), -8192, 8191) * 4 );
    }
}

TEST_CASE("Audio FM: feedback on operator 4 changes the waveform (10 3.7)", "[audio]") {
    // operator 4 is a carrier in algorithm 12 only; feedback 0 = a clean sine
    const auto run = [](u32 feedback) {
        Fm f;
        f.keyOn(0, patch(12, { mute(), mute(), mute(), loud() }, feedback));
        return f.run(400);
    };
    const auto clean = run(0);
    REQUIRE( peak(clean) == 8168 << 2 );
    std::vector<i32> last = clean;
    for (u32 fb = 1; fb <= 7; fb++) {
        CAPTURE(fb);
        const auto s = run(fb);
        REQUIRE( s != last );
        last = s;
    }
    // feedback on a modulator: algorithm 0, op 4 -> 3 -> 2 -> 1; op 4's feedback reaches op 1
    Fm f0, f7;
    f0.keyOn(0, patch(0, { loud(), mute(), mute(), mute() }, 0));
    f7.keyOn(0, patch(0, { loud(), mute(), mute(), mute() }, 7));
    REQUIRE( f0.run(200) == f7.run(200) );           // op 4 silent (TL 127): nothing to feed back
}

TEST_CASE("Audio FM: waveforms 1-3 at full level (10 3.7)", "[audio]") {
    for (u32 w : { 1u, 2u, 3u }) {
        Fm f;
        f.keyOn(0, patch(12, { loud(w), mute(), mute(), mute() }), A4 - 24);      // 110 Hz
        const auto s = f.run(4800);
        CAPTURE(w);
        REQUIRE( peak(s) == (w == 2 ? fmWaveValue(2, 255, 0) : 8168) << 2 );
        REQUIRE( std::abs(static_cast<i32>(cycles(s)) - 11) <= 1 );
        if (w == 1) {
            for (i32 v : s) {
                REQUIRE( std::abs(v) == 8168 << 2 );
            }
        }
    }
}

TEST_CASE("Audio FM: virtual YM2612 clock (10 3.7, decision 19)", "[audio]") {
    // over 48,000 output samples: 53,267 YM samples (7,670,453 / 144, rounded down), a third of them
    // envelope clocks
    FmClockGen gen;
    u64 ticks = 0;
    u64 env = 0;
    u32 last = 0;
    for (u32 i = 0; i < 48'000; i++) {
        const FmClock c = gen.next();
        REQUIRE( (c.ticks == 1 || c.ticks == 2) );
        ticks += c.ticks;
        if (c.envelope) {
            REQUIRE( c.env_counter == last + 1 );
            last = c.env_counter;
            ++env;
        }
    }
    REQUIRE( ticks == 7'670'453 / 144 );
    REQUIRE( env == ticks / 3 );
}

namespace {

// YM2612 samples for an operator envelope to reach `target` from key on (the YM reference timing:
// the same envelope clocked every third YM sample, at 7,670,453 / 144 Hz)
u64 ymSamplesTo(const FmOpParams& params, u32 target, bool release_at_start = false) {
    FmOperator op;
    op.configure(params, FmPitch::fromNote(A4 * 128));
    op.keyOn();
    if (release_at_start) {
        // full level first, then release
        while (op.attenuation() != 0) {
            op.clockEnvelope(1);
        }
        op.keyOff();
    }
    u32 counter = 0;
    for (u64 ym = 1; ym < 200'000'000; ym++) {
        if (ym % 3 == 0) {
            op.clockEnvelope(++counter);
            if (op.attenuation() >= target) {
                return ym;
            }
        }
    }
    return 0;
}

} // namespace

TEST_CASE("Audio FM: envelope times match the YM2612 within 0.1 % (10 3.7)", "[audio]") {
    // time to silence from full level, with a decay rate D1R, measured on the chip at 48 kHz, against
    // the same envelope clocked at the YM2612 rate
    for (u32 d1r : { 8u, 12u, 16u, 20u }) {
        FmOpParams p = loud();
        p[FM_D1R] = static_cast<u8>(d1r);
        p[FM_D1L] = 15;

        FmVoice voice;
        FmClockGen clock;
        voice.keyOn(patch(12, { p, mute(), mute(), mute() }), FmVoice::notePitch128(A4));
        u64 samples = 0;
        while (voice.op(0).active() && samples < 50'000'000) {
            voice.next(clock.next());
            ++samples;
        }
        // the operator stops once it passes the quiet level 0x380
        const u64 ym = ymSamplesTo(p, 0x381);
        REQUIRE( ym > 0 );
        const double expected = static_cast<double>(ym) * 48'000.0 * 144 / 7'670'453;
        CAPTURE(d1r, samples, expected);
        REQUIRE( std::abs(samples - expected) <= std::max(expected * 0.001, 2.0) );
    }
}

TEST_CASE("Audio FM: key off releases, cut is silent at once (10 3.4, 3.7)", "[audio]") {
    FmOpParams p = loud();
    p[FM_RR] = 8;
    Fm f;
    f.keyOn(0, patch(12, { p, mute(), mute(), mute() }));
    f.run(100);
    // VOICE_STATUS bits 16-17: envelope phase (decay -> sustain at D1L 0 and D1R 0)
    REQUIRE( ((rd(f.a, VOICE(0, VOICE_STATUS)) >> 16) & 3) == static_cast<u32>(FmEnvState::Sustain) );

    wr(f.a, f.mem, VOICE(0, VOICE_KEY), VOICE_KEY_OFF);
    REQUIRE( ((rd(f.a, VOICE(0, VOICE_STATUS)) >> 16) & 3) == static_cast<u32>(FmEnvState::Release) );
    const auto early = f.run(480);
    REQUIRE( peak(early) > 0 );                     // the release takes time
    REQUIRE( (rd(f.a, VOICE(0, VOICE_STATUS)) & 1) == 1 );
    const auto tail = f.run(48'000);
    REQUIRE( peak(std::vector<i32>(tail.end() - 100, tail.end())) == 0 );
    REQUIRE( (rd(f.a, VOICE(0, VOICE_STATUS)) & 1) == 0 );

    f.keyOn(0, patch(12, { p, mute(), mute(), mute() }));
    f.run(10);
    wr(f.a, f.mem, VOICE(0, VOICE_KEY), VOICE_KEY_CUT);
    REQUIRE( (rd(f.a, VOICE(0, VOICE_STATUS)) & 1) == 0 );
    REQUIRE( peak(f.run(10)) == 0 );
}

TEST_CASE("Audio FM: VOICE_SET and VOICE_NOTE act on the sounding note (10 3.4)", "[audio]") {
    Fm f;
    f.keyOn(0, patch(12, { loud(), mute(), mute(), mute() }));
    REQUIRE( peak(f.run(200)) == 8168 << 2 );
    // operator 1 TL 127: silent at once
    wr(f.a, f.mem, VOICE(0, VOICE_SET), (0x00 + FM_TL) << 24 | 127);
    REQUIRE( peak(f.run(200)) == 0 );
    // operator 2 TL 0: algorithm 12 makes it a carrier
    wr(f.a, f.mem, VOICE(0, VOICE_SET), (0x10 + FM_TL) << 24 | 0);
    REQUIRE( peak(f.run(200)) == 8168 << 2 );
    // algorithm 0: operator 2 becomes a modulator of the silent operator 1
    wr(f.a, f.mem, VOICE(0, VOICE_SET), 0x40u << 24 | 0);
    REQUIRE( peak(f.run(200)) == 0 );
    REQUIRE( rd(f.a, AUDIO_ERROR) == 0 );

    // VOICE_NOTE: an octave up doubles the frequency at the next sample
    Fm g;
    g.keyOn(0, patch(12, { loud(), mute(), mute(), mute() }), A4 - 12);
    REQUIRE( std::abs(static_cast<i32>(cycles(g.run(48'000))) - 220) <= 1 );
    wr(g.a, g.mem, VOICE(0, VOICE_NOTE), A4);
    REQUIRE( std::abs(static_cast<i32>(cycles(g.run(48'000))) - 440) <= 1 );
}

TEST_CASE("Audio FM: LFO vibrato and tremolo (10 3.7)", "[audio]") {
    FmParams p = patch(12, { loud(), mute(), mute(), mute() });
    const auto base = [&] { Fm f; f.keyOn(0, p); return f.run(4800); }();

    FmParams vib = p;
    vib.lfo_speed = 7;
    vib.pms = 7;
    Fm fv;
    fv.keyOn(0, vib);
    const auto sv = fv.run(4800);
    REQUIRE( sv != base );
    REQUIRE( peak(sv) == 8168 << 2 );               // vibrato keeps the level

    FmParams trem = p;
    trem.lfo_speed = 7;
    trem.ams = 3;
    trem.op[0][FM_AM] = 1;
    Fm ft;
    ft.keyOn(0, trem);
    const auto st = ft.run(4800);
    REQUIRE( st != base );
    // tremolo only lowers the level: full at the LFO's zero, about -4.7 dB at its top (AMS 3)
    REQUIRE( peak(st) <= 8168 << 2 );
    i32 lowest = 1 << 30;
    for (size_t at = 0; at + 110 <= st.size(); at += 110) {
        lowest = std::min(lowest, peak(std::vector<i32>(st.begin() + at, st.begin() + at + 110)));
    }
    REQUIRE( lowest < (8168 << 2) * 6 / 10 );
    REQUIRE( cycles(st) == cycles(base) );         // and keeps the pitch

    // AM enable off: no tremolo even with AMS 3
    trem.op[0][FM_AM] = 0;
    Fm fn;
    fn.keyOn(0, trem);
    REQUIRE( fn.run(4800) == base );
}

TEST_CASE("Audio FM: patch check at key on (10 3.6, 3.7)", "[audio]") {
    Fm f;
    const FmParams good = patch(4, { loud(), loud(), mute(), mute() }, 3);
    const auto keyOnCode = [&](u32 at) {
        wr(f.a, f.mem, AUDIO_ERROR, 0);
        wr(f.a, f.mem, VOICE(0, VOICE_INSTR), at);
        wr(f.a, f.mem, VOICE(0, VOICE_KEY), VOICE_KEY_ON);
        return rd(f.a, AUDIO_ERROR);
    };
    putPatch(f.mem, PATCH_AT, good);
    REQUIRE( keyOnCode(PATCH_AT) == 0 );
    REQUIRE( (rd(f.a, VOICE(0, VOICE_STATUS)) & 1) == 1 );

    // past the end of Audio RAM: code 1; exactly to the end is fine
    REQUIRE( keyOnCode(AUDIO_RAM_SIZE - FM_PATCH_SIZE + 1) == errorOf(AUDIO_ERR_RANGE, 0) );
    REQUIRE( (rd(f.a, VOICE(0, VOICE_STATUS)) & 1) == 0 );
    putPatch(f.mem, AUDIO_RAM_SIZE - FM_PATCH_SIZE, good);
    REQUIRE( keyOnCode(AUDIO_RAM_SIZE - FM_PATCH_SIZE) == 0 );

    // a sample: code 7
    f.mem.write32(MMAP_AUDIO_RAM + 0x3000, SAMPLE_MAGIC);
    REQUIRE( keyOnCode(0x3000) == errorOf(AUDIO_ERR_KIND, 0) );

    // bad data: code 2
    struct Patch { u32 at; u8 value; };
    for (Patch b : { Patch{ 0, 0x4F }, Patch{ 4, 2 }, Patch{ 5, 13 }, Patch{ 6, 8 }, Patch{ 7, 8 },
                     Patch{ 8, 8 }, Patch{ 9, 4 }, Patch{ 0x0A, 5 }, Patch{ 0x0B, 1 } }) {
        CAPTURE(b.at, b.value);
        putPatch(f.mem, PATCH_AT, good);
        f.mem.write8(MMAP_AUDIO_RAM + PATCH_AT + b.at, b.value);
        REQUIRE( keyOnCode(PATCH_AT) == errorOf(AUDIO_ERR_DATA, 0) );
    }
    // each operator field one past its range, and the reserved byte
    for (u32 k = 0; k < 4; k++) {
        for (u32 field = 0; field < FM_PATCH_OP_SIZE; field++) {
            CAPTURE(k, field);
            putPatch(f.mem, PATCH_AT, good);
            const u8 bad = field < FM_OP_FIELDS ? static_cast<u8>(FM_OP_MAX[field] + 1) : 1;
            f.mem.write8(MMAP_AUDIO_RAM + PATCH_AT + FM_PATCH_HEADER_SIZE + k * FM_PATCH_OP_SIZE + field, bad);
            REQUIRE( keyOnCode(PATCH_AT) == errorOf(AUDIO_ERR_DATA, 0) );
        }
    }
}

TEST_CASE("Audio FM: volume, pan and mute apply to FM voices (10 3.3)", "[audio]") {
    Fm f;
    f.keyOn(0, patch(12, { loud(), mute(), mute(), mute() }));
    wr(f.a, f.mem, VOICE(0, VOICE_VOLUME), 32);
    REQUIRE( peak(f.run(200)) == (8168 << 2) / 2 );
    wr(f.a, f.mem, AUDIO_MUTE, AUDIO_MUTE_FM);
    REQUIRE( peak(f.run(200)) == 0 );
    REQUIRE( (rd(f.a, VOICE(0, VOICE_STATUS)) & 1) == 1 );
}
