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
 * @brief	Virtual Console - Audio chip: sample voice implementation (10 3.8)
 */

// program-specific headers
#include "core/audio/sample_voice.h"
#include "core/audio/audio.h"
#include "core/audio/note_table.h"
#include "core/memory/memory.h"


namespace vc {

namespace {

constexpr u32 SAMPLE_VERSION = 1;
constexpr u32 NOTE_MAX = 95;
constexpr u32 VOLUME_MAX = 64;
constexpr u32 MACROS_MAX = 4;
constexpr u64 STEP_MAX = u64{1} << 48;              //< 65,536 frames per output sample

// VOICE_NOTE: note bits 0-6, fine tune signed bits 16-31 (10 3.4)
u32 noteOf(u32 note_reg) { return note_reg & 0x7F; }
i32 fineOf(u32 note_reg) { return static_cast<i16>(note_reg >> 16); }

} // namespace


u32 readSampleHeader(const Memory& mem, u32 offset, SampleHeader& header)
{
    if (static_cast<u64>(offset) + SAMPLE_HEADER_SIZE > AUDIO_RAM_SIZE) {
        return AUDIO_ERR_RANGE;
    }
    const u32 magic = audioRead32(mem, offset);
    if (magic == FM_PATCH_MAGIC) {
        return AUDIO_ERR_KIND;
    }
    if (magic != SAMPLE_MAGIC || audioRead8(mem, offset + 4) != SAMPLE_VERSION) {
        return AUDIO_ERR_DATA;
    }

    SampleHeader h;
    h.offset = offset;
    h.format = audioRead8(mem, offset + 5);
    h.volume = audioRead8(mem, offset + 6);
    h.base_note = audioRead8(mem, offset + 7);
    h.rate = audioRead32(mem, offset + 8);
    h.length = audioRead32(mem, offset + 0x0C);
    h.loop_start = audioRead32(mem, offset + 0x10);
    h.loop_length = audioRead32(mem, offset + 0x14);
    h.macros = audioRead8(mem, offset + 0x18);
    h.finetune = static_cast<i8>(audioRead8(mem, offset + 0x19));
    bool reserved_zero = true;
    for (u32 i = 0x1A; i < SAMPLE_HEADER_SIZE; i++) {
        reserved_zero = reserved_zero && audioRead8(mem, offset + i) == 0;
    }

    if (h.format > 1 || h.volume > VOLUME_MAX || h.base_note > NOTE_MAX || h.rate == 0 || h.rate > SAMPLE_RATE_MAX
        || static_cast<u64>(h.loop_start) + h.loop_length > h.length || h.macros > MACROS_MAX
        || h.finetune < -8 || h.finetune > 7 || !reserved_zero) {
        return AUDIO_ERR_DATA;
    }
    // the data must be inside Audio RAM, then the macros after them, 4-byte aligned (10 3.9)
    const u64 data_end = static_cast<u64>(offset) + SAMPLE_HEADER_SIZE + static_cast<u64>(h.length) * (h.format + 1);
    if (data_end > AUDIO_RAM_SIZE) {
        return AUDIO_ERR_RANGE;
    }
    h.end = static_cast<u32>(data_end);
    if (h.macros > 0) {
        const u64 macros_at = (data_end + 3) & ~u64{3};
        if (macros_at >= AUDIO_RAM_SIZE) {
            return AUDIO_ERR_RANGE;
        }
        const u32 code = readMacros(mem, static_cast<u32>(macros_at), h.macros, false, h.macro_set, h.end);
        if (code != AUDIO_ERR_OK) {
            return code;
        }
    }
    header = h;
    return AUDIO_ERR_OK;
}

u64 samplePitchStep(u32 rate, i32 cents128)
{
    // cents128 = q x 1536 + r, 0 <= r < 1536: ratio = NOTE_PITCH[r] / 2^31 x 2^q
    i32 q = cents128 / NOTE_STEPS_PER_OCTAVE;
    i32 r = cents128 % NOTE_STEPS_PER_OCTAVE;
    if (r < 0) {
        r += NOTE_STEPS_PER_OCTAVE;
        q -= 1;
    }
    // step = rate x NOTE_PITCH[r] x 2^(q + 1) / 48000 (the 2^32 of 32.32 and the 2^-31 of the table)
    // 64-bit only: base < 2^18 x 2^32 = 2^50, and AUDIO_SAMPLE_RATE < 2^16
    const u64 base = static_cast<u64>(rate) * NOTE_PITCH[static_cast<size_t>(r)];
    const i32 shift = q + 1;
    if (shift < 0) {
        // the divisor 48000 x 2^-shift is above any base past 2^47
        return -shift > 47 ? 0 : base / (static_cast<u64>(AUDIO_SAMPLE_RATE) << -shift);
    }
    // floor(base x 2^s / D) = (base / D) x 2^s + floor((base % D) x 2^s / D), each part exact
    if (shift > 47) {
        return STEP_MAX;
    }
    const u64 whole = base / AUDIO_SAMPLE_RATE;
    if (whole > (STEP_MAX >> shift)) {
        return STEP_MAX;
    }
    const u64 step = (whole << shift) + (((base % AUDIO_SAMPLE_RATE) << shift) / AUDIO_SAMPLE_RATE);
    return step > STEP_MAX ? STEP_MAX : step;
}

u64 scaleStep(u64 step, i32 cents128)
{
    if (cents128 == 0) {
        return step;
    }
    i32 q = cents128 / NOTE_STEPS_PER_OCTAVE;
    i32 r = cents128 % NOTE_STEPS_PER_OCTAVE;
    if (r < 0) {
        r += NOTE_STEPS_PER_OCTAVE;
        q -= 1;
    }
    // step x NOTE_PITCH[r] / 2^31 in two 64-bit parts (step <= 2^48: high < 2^32, low < 2^16)
    const u64 ratio = NOTE_PITCH[static_cast<size_t>(r)];
    const u64 high = step >> 16;
    const u64 low = step & 0xFFFF;
    u64 scaled = ((high * ratio) >> 15) + ((low * ratio) >> 31);
    if (q < 0) {
        scaled = -q > 63 ? 0 : scaled >> -q;
    } else {
        scaled = q > 16 || scaled > (STEP_MAX >> q) ? STEP_MAX : scaled << q;
    }
    return scaled > STEP_MAX ? STEP_MAX : scaled;
}

void SampleVoice::keyOn(const SampleHeader& header, u32 note_reg)
{
    header_ = header;
    position_ = 0;
    wrapped_ = false;
    sounding_ = header.length > 0;
    macro_pitch_ = 0;
    setNote(note_reg);
}

void SampleVoice::keyOnAt(const SampleHeader& header, u32 frame)
{
    header_ = header;
    position_ = static_cast<u64>(frame) << 32;
    wrapped_ = false;
    const u32 end = header.loop_length > 0 ? header.loop_start + header.loop_length : header.length;
    sounding_ = frame < end;
}

void SampleVoice::setNote(u32 note_reg)
{
    // pitch mode 0: the sample finetune adds finetune x 16 to the fine tune (10 3.8); the macros add theirs
    note_reg_ = note_reg;
    const i32 cents128 = (static_cast<i32>(noteOf(note_reg)) - static_cast<i32>(header_.base_note)) * 128
                       + fineOf(note_reg) + header_.finetune * 16 + macro_pitch_;
    step_ = samplePitchStep(header_.rate, cents128);
}

void SampleVoice::setMacroPitch(i32 pitch128)
{
    if (pitch128 != macro_pitch_) {
        macro_pitch_ = pitch128;
        setNote(note_reg_);
    }
}

i32 SampleVoice::frame(const Memory& mem, u32 index) const
{
    const u32 data = header_.offset + SAMPLE_HEADER_SIZE;
    if (header_.format == 0) {
        return static_cast<i32>(static_cast<i8>(audioRead8(mem, data + index))) * 256;
    }
    const u32 at = data + 2 * index;
    return static_cast<i16>(audioRead8(mem, at) | audioRead8(mem, at + 1) << 8);
}

i32 SampleVoice::next(const Memory& mem)
{
    if (!sounding_) {
        return 0;
    }
    const bool looped = header_.loop_length > 0;
    const u32 end = looped ? header_.loop_start + header_.loop_length : header_.length;

    // linear interpolation between the frame and the next one (loop start, or 0 past the end)
    const u32 index = static_cast<u32>(position_ >> 32);
    const u64 fraction = position_ & 0xFFFF'FFFF;
    const i32 a = frame(mem, index);
    const i32 b = index + 1 < end ? frame(mem, index + 1) : looped ? frame(mem, header_.loop_start) : 0;
    const i32 value = a + static_cast<i32>((static_cast<i64>(b - a) * static_cast<i64>(fraction)) >> 32);

    // advance; a loop wraps by its length, no loop ends silent
    position_ += step_;
    if ((position_ >> 32) >= end) {
        if (looped) {
            const u64 start = static_cast<u64>(header_.loop_start) << 32;
            const u64 span = static_cast<u64>(header_.loop_length) << 32;
            position_ = start + (position_ - start) % span;
            wrapped_ = true;
        } else {
            sounding_ = false;
        }
    }
    return value;
}

} // namespace vc
