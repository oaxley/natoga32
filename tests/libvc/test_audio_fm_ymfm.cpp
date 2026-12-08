#include <catch2/catch_all.hpp>

#include <array>
#include <cmath>
#include <vector>

#include "core/audio/fm_tables.h"
#include "core/audio/fm_voice.h"

#include "ymfm_opn.h"

using namespace vc;

// 10 step 7b: the FM voices against ymfm (10 3.7, decision 18). ymfm's YM2612 engine is driven through
// its registers on channel 0; its output is taken before the DAC stage (rshift 0, 14-bit clip), as
// 10 3.7 says. Our operator k (1-4, picture numbering) is YM2612 operator 5 - k.

namespace {

using YmEngine = ymfm::fm_engine_base<ymfm::opna_registers>;

// register slot of our operator k (0 = operator 1) on channel 0: YM op 4, 3, 2, 1
constexpr std::array<u32, 4> SLOT = { 0x0C, 0x04, 0x08, 0x00 };
// engine operator index of our operator k on channel 0 (ymfm operator_list(0, 6, 3, 9) = YM op 1-4)
constexpr std::array<u32, 4> ENGINE_OP = { 9, 3, 6, 0 };

// our algorithm -> YM2612 algorithm (10 3.7 table); -1 = no YM2612 equivalent
constexpr std::array<i32, 13> YM_ALGORITHM = { 0, 1, 2, 3, -1, -1, 4, -1, -1, 6, 5, -1, 7 };

// YM2612 master clock and sample rate (7,670,453 / 144)
constexpr double YM_RATE = 7'670'453.0 / 144;

struct Ym {
    ymfm::ymfm_interface intf;
    YmEngine engine{ intf };

    Ym() { engine.reset(); }

    void write(u32 reg, u32 value) { engine.write(static_cast<u16>(reg), static_cast<u8>(value)); }

    // the patch and the pitch on channel 0 (no key on); the LFO is always on, as ours
    void load(const FmParams& p, const FmPitch& pitch) {
        REQUIRE( YM_ALGORITHM[p.algorithm] >= 0 );
        for (u32 k = 0; k < 4; k++) {
            const FmOpParams& o = p.op[k];
            REQUIRE( o[FM_WAVEFORM] == 0 );
            const u32 s = SLOT[k];
            write(0x30 + s, o[FM_DT] << 4 | o[FM_MUL]);
            write(0x40 + s, o[FM_TL]);
            write(0x50 + s, o[FM_KS] << 6 | o[FM_AR]);
            write(0x60 + s, o[FM_AM] << 7 | o[FM_D1R]);
            write(0x70 + s, o[FM_D2R]);
            write(0x80 + s, o[FM_D1L] << 4 | o[FM_RR]);
            write(0x90 + s, 0);
        }
        write(0xB0, p.feedback << 3 | static_cast<u32>(YM_ALGORITHM[p.algorithm]));
        write(0xB4, 0xC0 | p.ams << 4 | p.pms);
        write(0x22, 0x08 | p.lfo_speed);
        write(0xA4, pitch.block << 3 | pitch.fnum >> 8);
        write(0xA0, pitch.fnum & 0xFF);
    }

    void keyOn() { write(0x28, 0xF0); }
    void keyOff() { write(0x28, 0x00); }

    // one YM2612 sample: clock, then the 14-bit channel 0 output
    i32 next() {
        engine.clock(1);
        YmEngine::output_data out;
        engine.output(out.clear(), 0, 8191, 1);
        return out.data[0];
    }

    u32 attenuation(u32 k) const { return engine.debug_operator(ENGINE_OP[k])->debug_eg_attenuation(); }
};

FmOpParams op(u32 mul, u32 dt, u32 tl, u32 ar, u32 d1r, u32 d2r, u32 d1l, u32 rr, u32 ks = 0, u32 am = 0) {
    return { 0, static_cast<u8>(mul), static_cast<u8>(dt), static_cast<u8>(tl), static_cast<u8>(ar),
             static_cast<u8>(d1r), static_cast<u8>(d2r), static_cast<u8>(d1l), static_cast<u8>(rr),
             static_cast<u8>(ks), static_cast<u8>(am) };
}

FmParams patch(u32 algorithm, u32 feedback, std::array<FmOpParams, 4> ops) {
    FmParams p;
    p.op = ops;
    p.algorithm = static_cast<u8>(algorithm);
    p.feedback = static_cast<u8>(feedback);
    return p;
}

} // namespace

TEST_CASE("Audio FM vs ymfm: envelopes match tick for tick (10 3.7)", "[audio][ymfm]") {
    // every operator clocked as the YM2612 (envelope every third YM sample) gives the same attenuation
    // as ymfm after each YM sample: attack, decay, sustain, release, key scaling
    struct Case { FmParams p; u32 note; u32 key_off; u32 length; };
    const std::array<Case, 5> cases = {{
        { patch(0, 0, { op(1, 0, 0, 31, 12, 4, 6, 7), op(1, 0, 0, 20, 8, 2, 3, 5),
                        op(1, 0, 0, 14, 5, 9, 10, 9), op(1, 0, 0, 25, 18, 0, 1, 3) }), 57, 60'000, 120'000 },
        { patch(12, 0, { op(1, 0, 0, 10, 3, 1, 4, 2, 1), op(1, 0, 0, 22, 20, 11, 7, 12, 2),
                         op(1, 0, 0, 30, 16, 6, 2, 8, 3), op(1, 0, 0, 18, 0, 0, 0, 1, 3) }), 81, 40'000, 150'000 },
        { patch(6, 0, { op(1, 0, 0, 31, 31, 31, 15, 15), op(1, 0, 0, 1, 1, 1, 1, 0),
                        op(1, 0, 0, 5, 25, 3, 12, 6, 2), op(1, 0, 0, 27, 9, 14, 9, 11, 1) }), 21, 100'000, 160'000 },
        { patch(10, 0, { op(1, 0, 0, 28, 14, 7, 5, 4, 3), op(1, 0, 0, 16, 6, 5, 15, 10, 1),
                         op(1, 0, 0, 24, 2, 25, 8, 14, 2), op(1, 0, 0, 12, 11, 0, 3, 6) }), 100, 20'000, 80'000 },
        { patch(9, 0, { op(1, 0, 0, 8, 4, 2, 2, 1), op(1, 0, 0, 3, 7, 8, 6, 3, 3),
                        op(1, 0, 0, 19, 10, 12, 11, 13), op(1, 0, 0, 31, 22, 18, 14, 9, 1) }), 45, 90'000, 140'000 },
    }};
    for (size_t c = 0; c < cases.size(); c++) {
        const Case& cs = cases[c];
        const FmPitch pitch = FmPitch::fromNote(static_cast<i32>(cs.note) * 128);
        Ym ym;
        ym.load(cs.p, pitch);
        std::array<FmOperator, 4> ops;
        for (u32 k = 0; k < 4; k++) {
            ops[k].configure(cs.p.op[k], pitch);
            ops[k].keyOn();
        }
        ym.keyOn();
        u32 counter = 0;
        for (u32 t = 1; t <= cs.length; t++) {
            if (t == cs.key_off) {
                ym.keyOff();
                for (FmOperator& o : ops) {
                    o.keyOff();
                }
            }
            ym.next();
            if (t % 3 == 0) {
                ++counter;
                for (FmOperator& o : ops) {
                    o.clockEnvelope(counter);
                }
            }
            for (u32 k = 0; k < 4; k++) {
                if (ops[k].attenuation() != ym.attenuation(k)) {
                    CAPTURE(c, t, k, ops[k].attenuation(), ym.attenuation(k));
                    FAIL("envelope differs from ymfm");
                }
            }
        }
    }
}

namespace {

struct Compare { double error; double level; };

// our voice at 48 kHz against ymfm at its own rate. Each output sample of ours is matched with the
// ymfm output at the same phase of the note (ymfm linearly interpolated): the two clocks differ, the
// pitch differs by the F-number rounding (< 0.05 %). Returns the RMS difference / RMS of ymfm.
Compare compareVoice(const FmParams& p, u32 note, u32 samples, u32 key_off) {
    const FmPitch pitch = FmPitch::fromNote(static_cast<i32>(note) * 128);

    FmVoice voice;
    FmClockGen clock;
    voice.keyOn(p, FmVoice::notePitch128(note));
    std::vector<double> ours;
    for (u32 i = 0; i < samples; i++) {
        if (i == key_off) {
            voice.keyOff();
        }
        ours.push_back(voice.next(clock.next()));
    }

    // ymfm: as many YM samples as the same number of note cycles, plus margin
    const double ym_step = static_cast<double>((pitch.fnum << pitch.block) >> 1);         // 2^-20 cycle
    const double our_step = static_cast<double>(pitch.step & 0xFFFF'FFFFu) / 4294967296.0;  // cycles
    const double ratio = our_step * 1048576.0 / ym_step;    // YM samples per output sample, same phase
    const u32 ym_samples = static_cast<u32>(samples * ratio) + 4;
    const u32 ym_key_off = static_cast<u32>(std::lround(key_off * YM_RATE / 48'000.0));
    Ym ym;
    ym.load(p, pitch);
    ym.keyOn();
    std::vector<double> ref;
    for (u32 j = 0; j < ym_samples; j++) {
        if (j == ym_key_off) {
            ym.keyOff();
        }
        ref.push_back(ym.next() * 4.0);
    }

    // ymfm sample j is at phase (j + 1) x step (clocked before its output); ours i at i x step
    double err = 0;
    double level = 0;
    for (u32 i = 0; i < samples; i++) {
        const double x = i * ratio - 1;
        double r = 0;
        if (x >= 0) {
            const auto j = static_cast<size_t>(x);
            const double f = x - static_cast<double>(j);
            r = ref[j] * (1 - f) + ref[j + 1] * f;
        }
        err += (ours[i] - r) * (ours[i] - r);
        level += r * r;
    }
    return { std::sqrt(err / samples), std::sqrt(level / samples) };
}

} // namespace

TEST_CASE("Audio FM vs ymfm: YM2612 patches sound the same (10 3.7, decision 18)", "[audio][ymfm]") {
    struct Case { const char* name; FmParams p; u32 note; };
    FmParams lfo = patch(6, 2, { op(1, 0, 4, 31, 4, 2, 3, 6, 0, 1), op(2, 3, 30, 31, 6, 3, 4, 7),
                                 op(1, 0, 6, 31, 5, 1, 2, 5, 0, 1), op(3, 5, 28, 31, 8, 2, 5, 7) });
    lfo.lfo_speed = 5;
    lfo.pms = 4;
    lfo.ams = 2;
    const std::array<Case, 9> cases = {{
        { "alg 0 bass, fb 5", patch(0, 5, { op(1, 0, 0, 31, 6, 2, 4, 8), op(1, 3, 28, 31, 10, 4, 6, 8),
                                            op(2, 7, 35, 31, 12, 3, 5, 8), op(1, 0, 32, 31, 14, 5, 7, 8) }), 33 },
        { "alg 1, fb 3", patch(1, 3, { op(1, 0, 2, 28, 5, 1, 3, 7), op(1, 1, 30, 31, 9, 2, 5, 7),
                                       op(3, 2, 38, 31, 11, 3, 6, 7), op(1, 6, 36, 30, 8, 2, 4, 7) }), 45 },
        { "alg 2, fb 6", patch(2, 6, { op(1, 0, 0, 31, 4, 1, 2, 6), op(2, 0, 33, 31, 8, 2, 4, 6),
                                       op(1, 4, 40, 31, 12, 3, 6, 6), op(4, 1, 34, 31, 6, 2, 3, 6) }), 45 },
        { "alg 3, fb 4", patch(3, 4, { op(1, 0, 0, 31, 7, 3, 5, 9, 1), op(1, 0, 29, 31, 9, 2, 4, 9, 1),
                                       op(5, 2, 42, 31, 13, 4, 7, 9, 2), op(2, 5, 31, 31, 10, 3, 5, 9, 2) }), 57 },
        { "alg 6 (YM 4), fb 7", patch(6, 7, { op(1, 0, 3, 31, 5, 2, 3, 7), op(1, 2, 26, 31, 7, 3, 4, 7),
                                              op(2, 0, 5, 31, 6, 2, 3, 7), op(1, 6, 30, 31, 9, 3, 5, 7) }), 45 },
        { "alg 9 (YM 6), fb 2", patch(9, 2, { op(1, 0, 10, 31, 4, 1, 2, 6), op(2, 0, 12, 31, 5, 2, 3, 6),
                                              op(4, 3, 14, 31, 6, 2, 3, 6), op(1, 0, 25, 31, 8, 3, 5, 6) }), 57 },
        { "alg 10 (YM 5), fb 6", patch(10, 6, { op(1, 0, 14, 31, 4, 1, 2, 6), op(2, 5, 15, 31, 5, 2, 3, 6),
                                                op(3, 2, 17, 31, 6, 2, 3, 6), op(1, 0, 24, 31, 8, 3, 5, 6) }), 45 },
        { "alg 12 (YM 7) organ", patch(12, 0, { op(1, 0, 12, 31, 2, 0, 1, 5), op(2, 0, 14, 31, 2, 0, 1, 5),
                                                op(4, 0, 16, 31, 2, 0, 1, 5), op(8, 0, 18, 31, 2, 0, 1, 5) }), 45 },
        { "LFO vibrato + tremolo", lfo, 57 },
    }};
    // Tolerance: RMS difference < 3 % of the ymfm RMS. Measured (2026-12-06): 0.3-0.7 % for every patch
    // except "alg 10, fb 6" at 2.1 %. The gap is the 48 kHz rate (10 3.7): feedback uses the last two
    // outputs, one output sample apart, a larger phase step than at 53.27 kHz; algorithm 10 sends that
    // operator to 3 carriers (the same patch at feedback 3: 0.7 %). Mutants found by this test: feedback
    // shift off by one (up to 10 %), a decay rate off by one (11 %, and the envelope test above).
    for (const Case& cs : cases) {
        const Compare r = compareVoice(cs.p, cs.note, 24'000, 16'000);
        CAPTURE(cs.name, r.error, r.level, r.error / r.level);
        REQUIRE( r.level > 1000 );
        REQUIRE( r.error / r.level < 0.03 );
    }
}
