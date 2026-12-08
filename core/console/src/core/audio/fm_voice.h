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
 * @brief	Virtual Console - Audio chip: FM voice (4 operators, 13 algorithms, LFO; N32F patch, 10 3.7)
 */
#pragma once

// standard library headers
#include <array>

// program-specific headers
#include "vc/types.h"
#include "core/audio/fm_operator.h"
#include "core/audio/macro.h"


namespace vc {

class Memory;

constexpr u32 FM_PATCH_HEADER_SIZE = 0x0C;
constexpr u32 FM_PATCH_OP_SIZE = 12;
constexpr u32 FM_PATCH_SIZE = FM_PATCH_HEADER_SIZE + 4 * FM_PATCH_OP_SIZE;     //< 0x3C; macros follow

// largest value of each operator field: waveform, MUL, DT, TL, AR, D1R, D2R, D1L, RR, KS, AM (10 3.7)
constexpr FmOpParams FM_OP_MAX = { 3, 15, 7, 127, 31, 31, 31, 15, 15, 3, 1 };

/// Settings of an FM patch: the voice's copy, changed by VOICE_SET (10 3.4, 3.7)
struct FmParams
{
    static constexpr u32 OP_FIELDS = FM_OP_FIELDS;
    std::array<FmOpParams, 4> op{};     //< operators 1-4 (picture numbering, 10 3.7)
    u8 algorithm = 0;
    u8 feedback = 0;
    u8 lfo_speed = 0;
    u8 pms = 0;
    u8 ams = 0;
    u8 macros = 0;
    MacroSet macro_set;                 //< the macros after +0x3C (10 3.9)
    u32 end = 0;                        //< Audio RAM offset just past the patch and its macros
};

/// Read and check the N32F patch at `offset` (10 3.6, 3.7): AUDIO_ERR_OK, RANGE (past Audio RAM), DATA
/// (magic, version, field, macro) or KIND (a sample)
u32 readFmPatch(const Memory& mem, u32 offset, FmParams& params);

/// The virtual YM2612 clock for one output sample: YM samples elapsed and the envelope clock (10 3.7)
struct FmClock
{
    u32 ticks = 0;              //< YM2612 samples in this output sample (1 or 2)
    bool envelope = false;      //< an envelope clock falls in this output sample
    u32 env_counter = 0;        //< its counter
};

/// Runs the YM2612 sample clock (7,670,453 / 144 Hz) against the 48 kHz output, exactly
class FmClockGen
{
public:
    FmClock next();

private:
    u32 accumulator_ = 0;
    u32 divider_ = 0;           //< envelope clock every 3 YM samples
    u32 env_counter_ = 0;
};

class FmVoice
{
public:
    /// Copy the patch and start the 4 envelopes from the attack (restart if it sounds). The pitch
    /// (`pitch128` in 1/128 semitones) and the first macro output are set before the envelopes start:
    /// the attack rate includes key scaling (10 3.7, 3.9)
    void keyOn(const FmParams& params, i32 pitch128, i32 macro_pitch128 = 0,
               const std::array<i32, 4>& macro_tl = { -1, -1, -1, -1 });

    /// VOICE_NOTE value as 1/128 semitones
    static i32 notePitch128(u32 note_reg);

    /// Release phase of the 4 envelopes
    void keyOff();

    /// Silent at once
    void cut();

    /// New VOICE_NOTE value: takes effect at the next sample
    void setNote(u32 note_reg);

    /// Pitch in 1/128 semitones (track channels: the period-like pitch converted, 10 3.9)
    void setPitch128(i32 pitch128);

    /// Macro output (10 3.9): pitch offset in 1/128 semitones, TL of operators 1-4 (-1 = the patch's);
    /// reset by keyOn
    void setMacros(i32 pitch128, const std::array<i32, 4>& tl);

    /// The patch copy (VOICE_SET); call update() after a change
    FmParams& params() { return params_; }
    const FmParams& params() const { return params_; }

    /// Apply the patch copy to the sounding note
    void update();

    bool sounding() const { return sounding_; }

    /// VOICE_STATUS bits 16-17: envelope phase of operator 1, 0 when silent (debug only)
    u32 envelopePhase() const;

    /// LFO position, kept when the voice is freed
    u32 lfoCounter() const { return lfo_counter_; }
    void setLfoCounter(u32 counter) { lfo_counter_ = counter; }

    /// Advance the LFO only (a silent or paused voice)
    void clockLfo(u32 ticks);

    /// Mono value of this output sample (signed 16-bit range), then advance; 0 when silent
    i32 next(const FmClock& clock);

    /// Operator `k` (0 = operator 1), for tests
    const FmOperator& op(u32 k) const { return ops_[k]; }

private:
    FmParams params_;
    std::array<FmOperator, 4> ops_;
    FmPitch pitch_;
    i32 note_pitch_ = 0;                //< VOICE_NOTE in 1/128 semitones
    i32 macro_pitch_ = 0;
    std::array<i32, 4> macro_tl_{ -1, -1, -1, -1 };
    bool sounding_ = false;
    std::array<i32, 2> feedback_{};     //< last two outputs of operator 4
    u32 lfo_counter_ = 0;
    u32 lfo_am_ = 0;
    i32 lfo_pm_ = 0;

    void lfoTick();
    void setPitch();
};

} // namespace vc
