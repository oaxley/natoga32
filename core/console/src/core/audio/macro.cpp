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
 * @brief	Virtual Console - Audio chip: instrument macros (10 3.9, decision 41)
 */

// program-specific headers
#include "core/audio/macro.h"
#include "core/audio/audio.h"
#include "core/memory/memory.h"

// standard library headers
#include <algorithm>


namespace vc {

namespace {

constexpr u32 MACRO_HEADER_SIZE = 4;
constexpr i32 TL_MAX = 127;
constexpr i32 PITCH_UNIT = 8;                       //< a pitch value is 1/16 semitone = 8 / 128
constexpr i32 SEMITONE = 128;
constexpr i32 PITCH_LIMIT = 96 * SEMITONE;

bool inRange(u32 target, i32 value)
{
    if (target == MACRO_VOLUME) {
        return value >= 0 && value <= static_cast<i32>(MACRO_VOLUME_MAX);
    }
    if (target >= MACRO_TL1) {
        return value >= 0 && value <= TL_MAX;
    }
    return true;
}

} // namespace


u32 readMacros(const Memory& mem, u32 offset, u32 count, bool fm, MacroSet& out, u32& end)
{
    MacroSet set;
    u64 at = offset;
    for (u32 m = 0; m < count; m++) {
        if (at + MACRO_HEADER_SIZE > AUDIO_RAM_SIZE) {
            return AUDIO_ERR_RANGE;
        }
        const u32 a = static_cast<u32>(at);
        MacroDef def;
        def.target = audioRead8(mem, a);
        def.length = audioRead8(mem, a + 1);
        def.loop = audioRead8(mem, a + 2);
        def.release = audioRead8(mem, a + 3);
        const u32 target_max = fm ? MACRO_TL4 : MACRO_PITCH;
        if (def.target > target_max || def.length < 1 || def.length > MACRO_LENGTH_MAX
            || (def.loop != MACRO_NONE && def.loop >= def.length)
            || (def.release != MACRO_NONE && def.release >= def.length)) {
            return AUDIO_ERR_DATA;
        }
        if (at + MACRO_HEADER_SIZE + def.length > AUDIO_RAM_SIZE) {
            return AUDIO_ERR_RANGE;
        }
        for (u32 i = 0; i < def.length; i++) {
            def.values[i] = static_cast<i8>(audioRead8(mem, a + MACRO_HEADER_SIZE + i));
            if (!inRange(def.target, def.values[i])) {
                return AUDIO_ERR_DATA;
            }
        }
        set.defs[m] = def;
        at += (MACRO_HEADER_SIZE + def.length + 3) & ~3u;
    }
    set.count = count;
    out = set;
    end = static_cast<u32>(at);
    return AUDIO_ERR_OK;
}


void MacroRunner::start(const MacroSet& set)
{
    set_ = set;
    pos_ = {};
    taken_ = {};
    released_ = false;
    arpeggio_ = 0;
    pitch_ = 0;
    output_ = MacroOutput{};
    step();
}

void MacroRunner::clear()
{
    set_ = MacroSet{};
    released_ = false;
    arpeggio_ = 0;
    pitch_ = 0;
    output_ = MacroOutput{};
}

bool MacroRunner::hasReleasingVolume() const
{
    for (u32 m = 0; m < set_.count; m++) {
        if (set_.defs[m].target == MACRO_VOLUME && set_.defs[m].release != MACRO_NONE) {
            return true;
        }
    }
    return false;
}

bool MacroRunner::releaseEnded() const
{
    if (!released_) {
        return false;
    }
    for (u32 m = 0; m < set_.count; m++) {
        const MacroDef& def = set_.defs[m];
        // the last value taken and no loop after the release point: the macro holds that value
        const bool loops = def.loop != MACRO_NONE && def.loop >= def.release;
        if (def.target == MACRO_VOLUME && def.release != MACRO_NONE && !loops
            && taken_[m] == def.length - 1u && def.values[def.length - 1] == 0) {
            return true;
        }
    }
    return false;
}

void MacroRunner::step()
{
    for (u32 m = 0; m < set_.count; m++) {
        const MacroDef& def = set_.defs[m];
        u32& pos = pos_[m];
        const bool has_release = def.release != MACRO_NONE;
        const bool has_loop = def.loop != MACRO_NONE;

        // Furnace doMacro, sequence type: release jump, value, sustain, end of the macro
        if (released_ && has_release && pos < def.release) {
            pos = def.release;
        }
        taken_[m] = pos;
        const i32 value = def.values[pos++];
        if (!released_ && has_release && pos > def.release) {
            pos = has_loop && def.loop < def.release ? def.loop : pos - 1;
        }
        if (pos >= def.length) {
            pos = has_loop && (!has_release || def.loop >= def.release) ? def.loop : pos - 1;
        }

        switch (def.target) {
            case MACRO_VOLUME:
                output_.has_volume = true;
                output_.volume = static_cast<u32>(value);
                break;
            case MACRO_ARPEGGIO:
                arpeggio_ = value * SEMITONE;
                break;
            case MACRO_PITCH:
                pitch_ = std::clamp(pitch_ + value * PITCH_UNIT, -PITCH_LIMIT, PITCH_LIMIT);
                break;
            default:
                output_.tl[def.target - MACRO_TL1] = value;
                break;
        }
    }
    output_.pitch128 = arpeggio_ + pitch_;
}

} // namespace vc
