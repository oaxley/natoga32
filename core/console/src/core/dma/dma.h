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
 * @brief	Virtual Console - DMA, 4 channels running alongside the CPU (08)
 */
#pragma once

// standard library headers
#include <array>
#include <limits>
#include <vector>

// program-specific headers
#include "vc/types.h"
#include "core/constants.h"
#include "core/cpu/cpu_thread.h"
#include "core/memory/zones.h"


namespace vc {

class Memory;
class Cartridge;
class Mpu;
class Memcard;

// "never": no channel is busy
constexpr u64 DMA_NO_END = std::numeric_limits<u64>::max();

// true when every byte of [addr, addr + len) is DMA memory (08 3.1) that `mode` may access with `kind`.
// A range past 0xFFFF_FFFF, a gap, a device zone (CH, CW, I/O) or one refused byte refuses the whole range (08 3.4)
bool dmaRangeAllowed(u32 addr, u32 len, zones::Access kind, Mode mode, int tid);

// what the CPU knows when a store to DMAn_CTL starts a channel (08 3.3)
struct DmaStart
{
    Mode mode;                  //< effective mode of the running thread (02 3.5): rights of the transfer
    Mode thread_mode;           //< mode of the running thread (channel 1 is M only, check 1b)
    int tid;                    //< running thread: its own stack is memory in U
    u64 cycle;                  //< global counter value after the starting store
    Memory& mem;                //< memory source, read at the start
    const Cartridge& cart;      //< channel 0 source
};

class Dma
{
public:
    Dma();

    /// Every channel idle, every register 0, nothing pending (08 3.9)
    void reset();

    /// Load of `size` bytes at `offset` of the DMA page 0; false = load access fault (08 3.2)
    bool readRegister(u32 offset, u32 size, u32& value) const;

    /// Store of `size` bytes at `offset`; false = store access fault. A store to DMAn_CTL with bit 0 = 1
    /// starts channel n: `event` is set to HW_DMAn when the start was refused (raised at once), else 0
    bool writeRegister(u32 offset, u32 size, u32 value, const DmaStart& start, u32& event);

    /// First end cycle of a busy channel, DMA_NO_END when none is busy
    u64 nextEndCycle() const;

    /// Apply every channel whose end cycle is <= `cycle`, in channel order (08 3.6).
    /// Returns a mask of the channels that ended (bit n = HW_DMAn to raise)
    u32 process(u64 cycle, Memory& mem);

    /// Device of channel 2 (11 3.9); nullptr = none, its starts fail with code 8
    void setMpu(Mpu* mpu) { mpu_ = mpu; }

    /// Device of channel 1, its page buffer (13 3.3); nullptr = none, its starts fail with code 8
    void setMemcard(Memcard* card) { memcard_ = card; }

    bool isBusy(u32 channel) const { return channels_[channel].busy; }
    u32 errorCode(u32 channel) const { return channels_[channel].error; }
    u64 endCycle(u32 channel) const { return channels_[channel].end; }

private:
    struct Channel
    {
        // registers as written by the CPU
        u32 src = 0;
        u32 src_offset = 0;
        u32 dst = 0;
        u32 len = 0;
        u32 ctl = 0;                //< without the start bit

        // transfer
        bool busy = false;
        u32 error = 0;              //< code of the last start (08 3.4)
        u64 end = DMA_NO_END;       //< end cycle while busy
        u32 to = 0;                 //< destination taken at the start: an address, or a device offset
        bool to_device = false;     //< channel 1 or 2 memory -> device: `to` is a device offset, the channel picks the device
        std::vector<u8> data;       //< source bytes read at the start
    };

    std::array<Channel, DMA_CHANNELS> channels_;
    Mpu* mpu_ = nullptr;
    Memcard* memcard_ = nullptr;

    // start channel n with the values of its registers; returns the error code, 0 = started
    u32 start(u32 n, const DmaStart& start);
};

} // namespace vc
