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
 * @brief	Virtual Console - Audio chip: sample voice (N32S playback, 10 3.8)
 */
#pragma once

// program-specific headers
#include "vc/types.h"
#include "core/audio/macro.h"


namespace vc {

class Memory;

constexpr u32 SAMPLE_MAGIC = 0x5332'334E;           //< "N32S" little-endian
constexpr u32 FM_PATCH_MAGIC = 0x4632'334E;         //< "N32F" little-endian
constexpr u32 SAMPLE_HEADER_SIZE = 0x20;
constexpr u32 SAMPLE_RATE_MAX = 192'000;

/// Header of an N32S sample, copied at key on (10 3.8, decision 27)
struct SampleHeader
{
    u32 offset = 0;             //< of the header in Audio RAM; data at offset + SAMPLE_HEADER_SIZE
    u32 format = 0;             //< 0 = signed 8-bit, 1 = signed 16-bit
    u32 volume = 0;             //< default volume 0-64 (tracks)
    u32 base_note = 0;
    u32 rate = 0;               //< Hz at the base note
    u32 length = 0;             //< frames
    u32 loop_start = 0;
    u32 loop_length = 0;        //< 0 = no loop
    u32 macros = 0;
    i32 finetune = 0;           //< -8..7, 1/8 semitone
    MacroSet macro_set;         //< the macros after the data, 4-byte aligned (10 3.9)
    u32 end = 0;                //< Audio RAM offset just past the sample: data, then macros if any
};

/// Read and check the sample header at `offset` (10 3.6, 3.8): AUDIO_ERR_OK, RANGE (header or data
/// or macros past Audio RAM), DATA (magic, version, field, macro) or KIND (an FM patch)
u32 readSampleHeader(const Memory& mem, u32 offset, SampleHeader& header);

/// Output-sample step in frames, 32.32 fixed point, for a pitch of `cents128` 1/128 semitones above
/// the base note at `rate` Hz: rate x 2^(cents128 / 1536) / 48000, rounded down (10 3.8)
u64 samplePitchStep(u32 rate, i32 cents128);

/// `step` raised by `cents128` 1/128 semitones (track macros on a period step), rounded down, at most
/// 65,536 frames per sample
u64 scaleStep(u64 step, i32 cents128);

class SampleVoice
{
public:
    /// Start the sample at the header (restart if it sounds)
    void keyOn(const SampleHeader& header, u32 note_reg);

    /// Start the sample at frame `frame` (track player: 9xx, the loop after a 9xx past the end);
    /// the step is set by setStep
    void keyOnAt(const SampleHeader& header, u32 frame);

    /// Silent at once
    void cut() { sounding_ = false; }

    /// New VOICE_NOTE value: takes effect at the next sample
    void setNote(u32 note_reg);

    /// Macro pitch offset in 1/128 semitones, on top of VOICE_NOTE (10 3.9); reset by keyOn
    void setMacroPitch(i32 pitch128);

    /// Step set directly, 32.32 frames per output sample (track player: periods, slides)
    void setStep(u64 step) { step_ = step; }
    u64 step() const { return step_; }

    bool sounding() const { return sounding_; }

    /// VOICE_STATUS bits 16-17: 1 once the loop has wrapped (debug only)
    u32 loopState() const { return wrapped_ ? 1 : 0; }

    /// Mono value of this output sample (signed 16-bit range), then advance; 0 when silent
    i32 next(const Memory& mem);

private:
    SampleHeader header_;
    bool sounding_ = false;
    bool wrapped_ = false;
    u64 position_ = 0;          //< 32.32 frames
    u64 step_ = 0;
    u32 note_reg_ = 0;
    i32 macro_pitch_ = 0;

    i32 frame(const Memory& mem, u32 index) const;
};

} // namespace vc
