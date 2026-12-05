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
 * @brief	Virtual Console - Audio chip: FM operator implementation (10 3.7)
 *
 * The envelope generator, detune, key scaling and output stage follow the YM2612 as ymfm models it
 * (fm_operator::clock_envelope, compute_volume, opn_registers::cache_operator_data). The phase runs at
 * 48 kHz from the note table; the envelope is clocked by the virtual YM2612 sample clock (fm_voice).
 */

// program-specific headers
#include "core/audio/fm_operator.h"
#include "core/audio/fm_tables.h"
#include "core/audio/note_table.h"
#include "core/audio/sample_voice.h"

// standard library headers
#include <algorithm>


namespace vc {

namespace {

constexpr i32 A4_PITCH = 57 * 128;                  //< A-4 = 440 Hz, in 1/128 semitones above C-0
constexpr u32 A4_HZ = 440;
constexpr u32 FNUM_MAX = 0x7FF;
constexpr u32 BLOCK_MAX = 7;

// YM2612 F-number of C-0 per NOTE_PITCH unit: fnum = f x 2^21 / (7670453 / 144) at block 0, and
// f(C-0) = 440 / 32 x NOTE_PITCH[384] / 2^31 (C-0 is 4.75 octaves below A-4)
constexpr u64 FNUM_NUM = 55 * 144;                  //< 13.75 x 144 x 4 (the 4 cancels below)
constexpr u64 FNUM_DEN_SHIFT = 12;                  //< 2^21 / 4 / 2^31 = 2^-12

// rate with key scaling: 0 stays 0, else at most 63 (YM2612 effective_rate)
u32 effectiveRate(u32 raw, u32 ksr)
{
    return raw == 0 ? 0 : std::min<u32>(raw + ksr, 63);
}

} // namespace


FmPitch FmPitch::fromNote(i32 pitch128)
{
    FmPitch p;
    // 48 kHz step: the frequency of `pitch128` as cycles per output sample, 32.32
    p.step = samplePitchStep(A4_HZ, pitch128 - A4_PITCH);

    // the block / F-number a YM2612 driver would use: block = octave, F-number of C = 644
    i32 q = pitch128 / NOTE_STEPS_PER_OCTAVE;
    i32 r = pitch128 % NOTE_STEPS_PER_OCTAVE;
    if (r < 0) {
        r += NOTE_STEPS_PER_OCTAVE;
        q -= 1;
    }
    const u64 ratio = (static_cast<u64>(NOTE_PITCH[384]) * NOTE_PITCH[static_cast<size_t>(r)]) >> NOTE_PITCH_SHIFT;
    const u64 den = static_cast<u64>(FM_YM_MASTER_CLOCK) << FNUM_DEN_SHIFT;
    u64 fnum = (ratio * FNUM_NUM + den / 2) / den;          // F-number at block q, rounded
    const i32 block = std::clamp<i32>(q, 0, BLOCK_MAX);
    if (q < block) {
        fnum >>= std::min<i32>(block - q, 63);
    } else if (q > block) {
        fnum = q - block > 11 ? FNUM_MAX : std::min<u64>(fnum << (q - block), FNUM_MAX);
    }
    p.fnum = static_cast<u32>(std::min<u64>(fnum, FNUM_MAX));
    p.block = static_cast<u32>(block);

    // key code: block and F-number bit 10, plus F11 & (F10 | F9 | F8) | !F11 & F10 & F9 & F8 (YM2612)
    const u32 block_freq = p.block << 11 | p.fnum;
    p.keycode = ((block_freq >> 10) & 0xF) << 1 | ((0xFE80u >> ((block_freq >> 7) & 0xF)) & 1);
    return p;
}

void FmOperator::configure(const FmOpParams& params, const FmPitch& pitch)
{
    params_ = params;

    // detune in YM phase-step units (2^-20 cycle per YM sample) to 32-bit phase per 48 kHz sample
    const i64 dt = fmDetune(params[FM_DT], pitch.keycode);
    detune_ = dt * (i64{1} << 12) * FM_CLOCK_NUM / static_cast<i64>(FM_CLOCK_DEN);

    multiple_ = params[FM_MUL] * 2u;
    if (multiple_ == 0) {
        multiple_ = 1;
    }
    total_level_ = static_cast<u32>(params[FM_TL]) << 3;

    // 4-bit sustain level; 15 means 31
    sustain_ = params[FM_D1L];
    sustain_ |= (sustain_ + 1) & 0x10;
    sustain_ <<= 5;

    const u32 ksr = pitch.keycode >> (params[FM_KS] ^ 3);
    rate_[static_cast<u32>(FmEnvState::Attack)] = effectiveRate(params[FM_AR] * 2u, ksr);
    rate_[static_cast<u32>(FmEnvState::Decay)] = effectiveRate(params[FM_D1R] * 2u, ksr);
    rate_[static_cast<u32>(FmEnvState::Sustain)] = effectiveRate(params[FM_D2R] * 2u, ksr);
    rate_[static_cast<u32>(FmEnvState::Release)] = effectiveRate(params[FM_RR] * 4u + 2, ksr);
}

void FmOperator::keyOn()
{
    // a key on always restarts the note: attack from the current level, phase 0 (10 3.4)
    state_ = FmEnvState::Attack;
    phase_ = 0;
    if (rate_[static_cast<u32>(FmEnvState::Attack)] >= 62) {
        attenuation_ = 0;
    }
}

void FmOperator::keyOff()
{
    state_ = FmEnvState::Release;
}

void FmOperator::cut()
{
    state_ = FmEnvState::Release;
    attenuation_ = FM_ENV_MAX;
}

bool FmOperator::active() const
{
    // the level only falls outside the attack: past the quiet level the operator stays silent until
    // the next key on
    return state_ == FmEnvState::Attack || attenuation_ <= FM_ENV_QUIET;
}

void FmOperator::clockEnvelope(u32 counter)
{
    // attack -> decay -> sustain, checked before the step (YM2612: a sustain level of 0 skips the decay)
    if (state_ == FmEnvState::Attack && attenuation_ == 0) {
        state_ = FmEnvState::Decay;
    }
    if (state_ == FmEnvState::Decay && attenuation_ >= sustain_) {
        state_ = FmEnvState::Sustain;
    }

    const u32 rate = rate_[static_cast<u32>(state_)];
    const u32 rate_shift = rate >> 2;
    const u32 shifted = counter << rate_shift;
    if ((shifted & 0x7FF) != 0) {
        return;
    }
    const u32 index = (shifted >> (rate_shift <= 11 ? 11 : rate_shift)) & 7;
    const u32 increment = fmAttenuationIncrement(rate, index);

    if (state_ == FmEnvState::Attack) {
        // exponential attack; rates 62-63 only jump at key on
        if (rate < 62) {
            const i32 att = static_cast<i32>(attenuation_);
            attenuation_ = static_cast<u32>(att + ((~att * static_cast<i32>(increment)) >> 4));
        }
        return;
    }
    attenuation_ = std::min<u32>(attenuation_ + increment, FM_ENV_MAX);
}

u32 FmOperator::phaseStep(u64 voice_step) const
{
    // detune is added before the multiplier, as on the YM2612
    const i64 step = static_cast<i64>(voice_step) + detune_;
    const u64 base = step < 0 ? 0 : static_cast<u64>(step);
    return static_cast<u32>((base * multiple_) >> 1);
}

i32 FmOperator::output(u32 phase, u32 am_offset) const
{
    if (attenuation_ > FM_ENV_QUIET) {
        return 0;
    }
    u32 env = attenuation_;
    if (params_[FM_AM] != 0) {
        env += am_offset;
    }
    env = std::min<u32>(env + total_level_, FM_ENV_MAX);
    return fmWaveValue(params_[FM_WAVEFORM], phase, env);
}

i32 fmWaveValue(u32 waveform, u32 phase, u32 attenuation)
{
    const u32 entry = FM_WAVEFORMS[waveform & 3][phase & (FM_WAVE_LENGTH - 1)];
    const i32 value = static_cast<i32>(fmAttenuationToVolume((entry & 0x7FFF) + (attenuation << 2)));
    return (entry & FM_SIGN_BIT) ? -value : value;
}

} // namespace vc
