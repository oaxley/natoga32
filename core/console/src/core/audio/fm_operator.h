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
 * @brief	Virtual Console - Audio chip: FM operator (YM2612 operator and envelope, 10 3.7)
 */
#pragma once

// standard library headers
#include <array>

// program-specific headers
#include "vc/types.h"


namespace vc {

// operator fields of a patch, in N32F and VOICE_SET order (10 3.4, 3.7)
enum FmOpField : u32 {
    FM_WAVEFORM = 0, FM_MUL, FM_DT, FM_TL, FM_AR, FM_D1R, FM_D2R, FM_D1L, FM_RR, FM_KS, FM_AM, FM_OP_FIELDS
};

using FmOpParams = std::array<u8, FM_OP_FIELDS>;

// envelope phases, as VOICE_STATUS bits 16-17 show them
enum class FmEnvState : u32 { Attack = 0, Decay = 1, Sustain = 2, Release = 3 };

/// Pitch of an FM voice: the 48 kHz phase step from the note table, plus the YM2612 block / F-number
/// the same pitch would use, for the key code (detune, key scaling) and the LFO vibrato
struct FmPitch
{
    u64 step = 0;               //< cycles per output sample, 32.32 (only the low 32 bits count)
    u32 fnum = 0;               //< 11 bits
    u32 block = 0;              //< 3 bits
    u32 keycode = 0;            //< 5 bits

    /// Pitch of `pitch128` 1/128 semitones above C-0 (note 0), A-4 (note 57) = 440 Hz
    static FmPitch fromNote(i32 pitch128);
};

class FmOperator
{
public:
    /// New settings or a new pitch: rates, sustain level, detune, multiplier (YM2612 operator cache)
    void configure(const FmOpParams& params, const FmPitch& pitch);

    /// Key on: attack from the current level, phase 0 (an attack rate of 62-63 starts at full level)
    void keyOn();

    /// Key off: release (no change when already releasing)
    void keyOff();

    /// Silent at once
    void cut();

    /// One envelope clock; `counter` is the envelope counter (YM2612 env_counter >> 2)
    void clockEnvelope(u32 counter);

    /// Phase step for this output sample: the voice step and LFO vibrato already applied (32-bit phase)
    u32 phaseStep(u64 voice_step) const;

    void advancePhase(u32 step) { phase_ += step; }

    /// 10-bit phase index
    u32 phaseIndex() const { return phase_ >> 22; }

    /// Signed 14-bit output for the 10-bit phase `phase` (index + modulation) and the LFO tremolo
    i32 output(u32 phase, u32 am_offset) const;

    FmEnvState state() const { return state_; }
    u32 attenuation() const { return attenuation_; }

    /// Still audible: in the attack, or at or below the quiet level
    bool active() const;

private:
    FmOpParams params_{};
    std::array<u32, 4> rate_{};         //< effective 6-bit rate per envelope phase
    u32 sustain_ = 0;                   //< D1L as an attenuation
    u32 total_level_ = 0;               //< TL << 3
    i64 detune_ = 0;                    //< detune, in 32-bit phase units per output sample
    u32 multiple_ = 1;                  //< MUL x 2 (0 = x0.5)

    FmEnvState state_ = FmEnvState::Release;
    u32 attenuation_ = 0x3FF;           //< 4.6
    u32 phase_ = 0;                     //< 10.22 cycle
};

/// Waveform value: signed 14-bit output of waveform `waveform` at the 10-bit `phase` with the 4.6
/// envelope attenuation `attenuation` (10 3.7)
i32 fmWaveValue(u32 waveform, u32 phase, u32 attenuation);

} // namespace vc
