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
 *
 * The step follows Furnace's sequence macros (macroInt.cpp, DivMacroStruct::doMacro, type 0, the last
 * value held), with the release point jumped to at key off.
 */
#pragma once

// standard library headers
#include <array>

// program-specific headers
#include "vc/types.h"


namespace vc {

class Memory;

enum MacroTarget : u8 {
    MACRO_VOLUME = 0, MACRO_ARPEGGIO, MACRO_PITCH, MACRO_TL1, MACRO_TL2, MACRO_TL3, MACRO_TL4
};

constexpr u32 MACRO_COUNT_MAX = 4;
constexpr u32 MACRO_LENGTH_MAX = 64;
constexpr u32 MACRO_NONE = 255;                     //< no loop / no release point
constexpr u32 MACRO_VOLUME_MAX = 64;
constexpr u32 MACRO_STEP_SAMPLES = 960;             //< one step of a game voice's macros (50 Hz)

/// One macro as stored (10 3.9)
struct MacroDef
{
    u8 target = 0;
    u8 length = 0;
    u8 loop = MACRO_NONE;
    u8 release = MACRO_NONE;
    std::array<i8, MACRO_LENGTH_MAX> values{};
};

/// The macros of an instrument, copied at key on
struct MacroSet
{
    std::array<MacroDef, MACRO_COUNT_MAX> defs{};
    u32 count = 0;
};

/// Read and check `count` macros at `offset` (10 3.9): AUDIO_ERR_OK, RANGE (past Audio RAM) or DATA
/// (a field; a TL target when `fm` is false). `end` = the offset after them, 4-byte aligned
u32 readMacros(const Memory& mem, u32 offset, u32 count, bool fm, MacroSet& out, u32& end);

/// What the macros give to the voice after the last step
struct MacroOutput
{
    bool has_volume = false;
    u32 volume = MACRO_VOLUME_MAX;              //< multiplies the channel volume, / 64 (decision 41)
    i32 pitch128 = 0;                           //< arpeggio + accumulated pitch, 1/128 semitones
    std::array<i32, 4> tl{ -1, -1, -1, -1 };    //< TL of operators 1-4, -1 = the patch's
};

class MacroRunner
{
public:
    /// Key on: every macro from its start, then its first value
    void start(const MacroSet& set);

    /// Key off: the macros run their release part
    void release() { released_ = true; }

    /// One step (a tick, or 960 samples for a game voice)
    void step();

    /// No macro (cut, freed voice)
    void clear();

    /// A volume macro with a release point: key off runs it instead of cutting a sample
    bool hasReleasingVolume() const;

    /// Released, and a volume macro with a release point has played to its end and holds 0: the voice
    /// is silent for good and stops (10 3.9)
    bool releaseEnded() const;

    const MacroOutput& output() const { return output_; }

private:
    MacroSet set_;
    std::array<u32, MACRO_COUNT_MAX> pos_{};
    std::array<u32, MACRO_COUNT_MAX> taken_{};      //< position of the last value taken
    bool released_ = false;
    i32 arpeggio_ = 0;
    i32 pitch_ = 0;
    MacroOutput output_;
};

} // namespace vc
