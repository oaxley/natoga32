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
// standard library headers
#include <algorithm>

// program-specific headers
#include "vc/events.h"
#include "core/constants.h"
#include "core/scheduler.h"
#include "core/dma/dma.h"
#include "core/audio/audio.h"

namespace vc
{

void Scheduler::setDma(Dma* dma)
{
    dma_ = dma;
}

void Scheduler::setAudio(Audio* audio)
{
    audio_ = audio;
}

void Scheduler::setMemcard(Memcard* card)
{
    card_ = card;
}

void Scheduler::startOfCycle(u64 cycle, Memory& mem, bool cpu_halted, SchedEvents& out)
{
    // the DMA transfers whose end cycle is reached (08 3.6)
    if (dma_ != nullptr && cycle >= dma_->nextEndCycle()) {
        const u32 ended = dma_->process(cycle, mem);
        for (u32 n = 0; n < DMA_CHANNELS; n++) {
            if (ended & (1u << n)) {
                out.push(HW_DMA0 + n);
            }
        }
    }

    // memory card ends: added by Task 5 (13)

    // the audio sample of this cycle when it is a sample cycle and the sample is not made yet (10 3.12);
    // a track end raises HW_AUDIOn at once (10 3.11). A halted CPU runs no cycle: no sample
    if (audio_ != nullptr && !cpu_halted && cycle % CYCLES_PER_SAMPLE == 0
        && audio_->sampleCount() <= cycle / CYCLES_PER_SAMPLE) {
        const u32 ended = audio_->step(mem);
        for (u32 n = 0; n < AUDIO_PLAYERS; n++) {
            if (ended & (1u << n)) {
                out.push(HW_AUDIO0 + n);
            }
        }
    }
}

u64 Scheduler::nextDueCycle(u64 cycle) const
{
    u64 due = SCHED_NONE;

    // never jump over a DMA end (08 3.5); startOfCycle applied every end <= cycle, so it is after it
    if (dma_ != nullptr) {
        const u64 end = dma_->nextEndCycle();
        if (end != DMA_NO_END) {
            due = std::min(due, end);
        }
    }

    // memory card ends: added by Task 5 (13)

    // never jump over an audio sample cycle (10 3.12)
    if (audio_ != nullptr) {
        due = std::min(due, (cycle / CYCLES_PER_SAMPLE + 1) * CYCLES_PER_SAMPLE);
    }
    return due;
}

} // namespace vc
