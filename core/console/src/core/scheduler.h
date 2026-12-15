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
 * @brief	Virtual Console - Scheduler of the start-of-cycle device steps (08 I3)
 */
#pragma once

// standard library headers
#include <array>
#include <limits>

// program-specific headers
#include "vc/types.h"

namespace vc
{

// forward declarations
class Dma;
class Audio;
class Memcard;
class Memory;

/// no start-of-cycle work is due
constexpr u64 SCHED_NONE = std::numeric_limits<u64>::max();

struct SchedEvents {                 // events raised by one start-of-cycle step, in order
    std::array<u32, 16> list{};
    u32 count = 0;
    void push(u32 e) { list[count++] = e; }
};

/// the device steps made at the start of a cycle, before its instruction (01 3.5.1),
/// and the cap of an idle skip (never jump over one of them)
class Scheduler
{
public:
    void setDma(Dma* dma);
    void setAudio(Audio* audio);
    void setMemcard(Memcard* card);   // Task 5; declared now, a null pointer until then

    /// Start of cycle `cycle`, before its instruction (01 3.5.1): DMA ends <= cycle, then card ends
    /// <= cycle, then the audio sample when `cycle` is a sample cycle not yet made and !cpu_halted.
    void startOfCycle(u64 cycle, Memory& mem, bool cpu_halted, SchedEvents& out);

    /// First cycle > `cycle` at which startOfCycle has work (DMA end, card end, audio sample cycle); SCHED_NONE if none
    u64 nextDueCycle(u64 cycle) const;

private:
    Dma* dma_ = nullptr;
    Audio* audio_ = nullptr;
    Memcard* card_ = nullptr;
};

} // namespace vc
