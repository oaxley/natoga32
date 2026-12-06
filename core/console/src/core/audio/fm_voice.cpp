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
 * @brief	Virtual Console - Audio chip: FM voice implementation (10 3.7)
 *
 * The operator wiring, feedback and LFO follow the YM2612 as ymfm models it (fm_channel::output_4op,
 * opn_registers::clock_noise_and_lfo, lfo_am_offset), extended to 13 algorithms and a per-voice LFO.
 */

// program-specific headers
#include "core/audio/fm_voice.h"
#include "core/audio/audio.h"
#include "core/audio/fm_tables.h"
#include "core/audio/sample_voice.h"

// standard library headers
#include <algorithm>


namespace vc {

namespace {

constexpr u32 FM_PATCH_VERSION = 1;
constexpr u32 FM_ALGORITHM_MAX = 12;
constexpr u32 FM_FEEDBACK_MAX = 7;
constexpr u32 FM_LFO_SPEED_MAX = 7;
constexpr u32 FM_PMS_MAX = 7;
constexpr u32 FM_AMS_MAX = 3;
constexpr u32 FM_MACROS_MAX = 4;
constexpr i32 FM_SUM_MIN = -8192;
constexpr i32 FM_SUM_MAX = 8191;

u32 noteOf(u32 note_reg) { return note_reg & 0x7F; }
i32 fineOf(u32 note_reg) { return static_cast<i16>(note_reg >> 16); }

} // namespace


u32 readFmPatch(const Memory& mem, u32 offset, FmParams& params)
{
    if (static_cast<u64>(offset) + FM_PATCH_SIZE > AUDIO_RAM_SIZE) {
        return AUDIO_ERR_RANGE;
    }
    const u32 magic = audioRead32(mem, offset);
    if (magic == SAMPLE_MAGIC) {
        return AUDIO_ERR_KIND;
    }
    if (magic != FM_PATCH_MAGIC || audioRead8(mem, offset + 4) != FM_PATCH_VERSION) {
        return AUDIO_ERR_DATA;
    }

    FmParams p;
    p.algorithm = audioRead8(mem, offset + 5);
    p.feedback = audioRead8(mem, offset + 6);
    p.lfo_speed = audioRead8(mem, offset + 7);
    p.pms = audioRead8(mem, offset + 8);
    p.ams = audioRead8(mem, offset + 9);
    p.macros = audioRead8(mem, offset + 0x0A);
    if (p.algorithm > FM_ALGORITHM_MAX || p.feedback > FM_FEEDBACK_MAX || p.lfo_speed > FM_LFO_SPEED_MAX
        || p.pms > FM_PMS_MAX || p.ams > FM_AMS_MAX || p.macros > FM_MACROS_MAX
        || audioRead8(mem, offset + 0x0B) != 0) {
        return AUDIO_ERR_DATA;
    }
    for (u32 k = 0; k < 4; k++) {
        const u32 at = offset + FM_PATCH_HEADER_SIZE + k * FM_PATCH_OP_SIZE;
        for (u32 f = 0; f < FM_OP_FIELDS; f++) {
            const u8 value = audioRead8(mem, at + f);
            if (value > FM_OP_MAX[f]) {
                return AUDIO_ERR_DATA;
            }
            p.op[k][f] = value;
        }
        if (audioRead8(mem, at + FM_OP_FIELDS) != 0) {         // reserved byte
            return AUDIO_ERR_DATA;
        }
    }
    // the macros after +0x3C are read and checked with the patch (10 3.9)
    u32 end = 0;
    const u32 code = readMacros(mem, offset + FM_PATCH_SIZE, p.macros, true, p.macro_set, end);
    if (code != AUDIO_ERR_OK) {
        return code;
    }
    params = p;
    return AUDIO_ERR_OK;
}


FmClock FmClockGen::next()
{
    // YM samples in this output sample: FM_CLOCK_NUM / FM_CLOCK_DEN on average, the remainder carried
    FmClock clock;
    accumulator_ += FM_CLOCK_NUM;
    while (accumulator_ >= FM_CLOCK_DEN) {
        accumulator_ -= FM_CLOCK_DEN;
        ++clock.ticks;
        // the YM2612 envelope runs every third sample
        if (++divider_ == 3) {
            divider_ = 0;
            ++env_counter_;
            clock.envelope = true;
            clock.env_counter = env_counter_;
        }
    }
    return clock;
}


i32 FmVoice::notePitch128(u32 note_reg)
{
    return static_cast<i32>(noteOf(note_reg)) * 128 + fineOf(note_reg);
}

void FmVoice::keyOn(const FmParams& params, i32 pitch128, i32 macro_pitch128, const std::array<i32, 4>& macro_tl)
{
    params_ = params;
    note_pitch_ = pitch128;
    macro_pitch_ = macro_pitch128;
    macro_tl_ = macro_tl;
    setPitch();
    for (FmOperator& op : ops_) {
        op.keyOn();
    }
    sounding_ = true;
}

void FmVoice::keyOff()
{
    for (FmOperator& op : ops_) {
        op.keyOff();
    }
}

void FmVoice::cut()
{
    for (FmOperator& op : ops_) {
        op.cut();
    }
    sounding_ = false;
}

void FmVoice::setNote(u32 note_reg)
{
    note_pitch_ = static_cast<i32>(noteOf(note_reg)) * 128 + fineOf(note_reg);
    setPitch();
}

void FmVoice::setPitch128(i32 pitch128)
{
    if (pitch128 != note_pitch_) {
        note_pitch_ = pitch128;
        setPitch();
    }
}

void FmVoice::setMacros(i32 pitch128, const std::array<i32, 4>& tl)
{
    if (pitch128 == macro_pitch_ && tl == macro_tl_) {
        return;
    }
    macro_pitch_ = pitch128;
    macro_tl_ = tl;
    setPitch();
}

void FmVoice::setPitch()
{
    pitch_ = FmPitch::fromNote(note_pitch_ + macro_pitch_);
    update();
}

void FmVoice::update()
{
    // a TL macro replaces the operator's TL (10 3.9)
    for (u32 k = 0; k < 4; k++) {
        FmOpParams op = params_.op[k];
        if (macro_tl_[k] >= 0) {
            op[FM_TL] = static_cast<u8>(macro_tl_[k]);
        }
        ops_[k].configure(op, pitch_);
    }
}

u32 FmVoice::envelopePhase() const
{
    return sounding_ ? static_cast<u32>(ops_[0].state()) : 0;
}

void FmVoice::lfoTick()
{
    // the YM2612 LFO: a 7-bit value from bit 8, stepped when the sub-counter passes the speed's divider
    const u32 subcount = lfo_counter_ & 0xFF;
    ++lfo_counter_;
    if (subcount >= FM_LFO_MAX_COUNT[params_.lfo_speed]) {
        lfo_counter_ += 0x101 - subcount;
    }
    // AM: triangle 0-63, the first half inverted
    lfo_am_ = (lfo_counter_ >> 8) & 0x3F;
    if (((lfo_counter_ >> 14) & 1) == 0) {
        lfo_am_ ^= 0x3F;
    }
    // PM: 5 bits from bit 10, reflected by bit 3, negated by bit 4
    i32 pm = static_cast<i32>((lfo_counter_ >> 10) & 7);
    if ((lfo_counter_ >> 13) & 1) {
        pm ^= 7;
    }
    lfo_pm_ = ((lfo_counter_ >> 14) & 1) ? -pm : pm;
}

void FmVoice::clockLfo(u32 ticks)
{
    for (u32 i = 0; i < ticks; i++) {
        lfoTick();
    }
}

i32 FmVoice::next(const FmClock& clock)
{
    clockLfo(clock.ticks);
    if (!sounding_) {
        return 0;
    }

    // feedback of operator 4 from its last two outputs (YM2612 operator 1)
    i32 fb_mod = 0;
    if (params_.feedback != 0) {
        fb_mod = (feedback_[0] + feedback_[1]) >> (10 - params_.feedback);
    }

    // AM offset of the voice: (raw << 1) >> shift, shift 7, 3, 1, 0 by AMS
    const u32 am_offset = (lfo_am_ << 1) >> ((1u << (params_.ams ^ 3)) - 1);

    // operators 4 to 1: each modulator adds half its output to the 10-bit phase (YM2612 opout >> 1)
    const FmAlgorithm& alg = FM_ALGORITHMS[params_.algorithm];
    std::array<i32, 4> out{};
    for (u32 n = 4; n-- > 0;) {
        i32 mod = 0;
        for (u32 m = 0; m < 4; m++) {
            if (alg.modulators[n] & (1u << m)) {
                mod += out[m];
            }
        }
        mod >>= 1;
        if (n == 3) {
            mod += fb_mod;
        }
        out[n] = ops_[n].output(ops_[n].phaseIndex() + static_cast<u32>(mod), am_offset);
    }
    feedback_[0] = feedback_[1];
    feedback_[1] = out[3];

    // carriers summed, clamped to 14 bits, then to the 16-bit range (10 3.7)
    i32 sum = 0;
    bool active = false;
    for (u32 k = 0; k < 4; k++) {
        if (alg.carriers & (1u << k)) {
            sum += out[k];
            active = active || ops_[k].active();
        }
    }
    const i32 value = std::clamp(sum, FM_SUM_MIN, FM_SUM_MAX) * 4;

    // advance: phase (with the LFO vibrato), then the envelope on its clocks
    u64 step = pitch_.step;
    if (params_.pms != 0 && pitch_.fnum != 0) {
        const i32 adjust = fmPmAdjustment(pitch_.fnum >> 4, params_.pms, lfo_pm_);
        const i64 scaled = static_cast<i64>(step) * (2 * static_cast<i64>(pitch_.fnum) + adjust)
                         / (2 * static_cast<i64>(pitch_.fnum));
        step = scaled < 0 ? 0 : static_cast<u64>(scaled);
    }
    for (FmOperator& op : ops_) {
        op.advancePhase(op.phaseStep(step));
        if (clock.envelope) {
            op.clockEnvelope(clock.env_counter);
        }
    }
    sounding_ = active;
    return value;
}

} // namespace vc
