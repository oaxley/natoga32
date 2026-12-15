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

// standard library headers
#include <algorithm>

// program-specific headers
#include "core/dma/dma.h"
#include "core/memory/memory.h"
#include "core/cartridge/cartridge.h"
#include "core/mpu/mpu.h"
#include "core/memcard/memcard.h"


namespace vc {

namespace
{

// registers of a channel group, by word index (08 3.2)
constexpr u32 REG_SRC        = DMA_SRC / 4;
constexpr u32 REG_SRC_OFFSET = DMA_SRC_OFFSET / 4;
constexpr u32 REG_DST        = DMA_DST / 4;
constexpr u32 REG_LEN        = DMA_LEN / 4;
constexpr u32 REG_CTL        = DMA_CTL / 4;
constexpr u32 REG_STATUS     = DMA_STATUS / 4;

constexpr u32 DMA_REGS_END   = DMA_CH_BASE + DMA_CHANNELS * DMA_CH_SIZE;

// end of the part of `zone` that holds `addr`: a stack slot is a guard, then a stack (05 3.5)
u64 partEnd(const zones::Zone& zone, u32 addr)
{
    if (!zone.own_stack) {
        return zone.end;
    }
    const u32 offset = addr - zone.start;
    const u32 slot = offset - offset % MMAP_STACK_SLOT_SIZE;
    const u32 part = (offset % MMAP_STACK_SLOT_SIZE < MMAP_STACK_GUARD_SIZE) ? MMAP_STACK_GUARD_SIZE : MMAP_STACK_SLOT_SIZE;
    return static_cast<u64>(zone.start) + slot + part;
}

// channels with a device on one side: 1 (memory card page buffer), 2 (MPU)
bool isDevice(u32 n)
{
    return n == DMA_CH_CARD || n == DMA_CH_MPU;
}

} // namespace


bool dmaRangeAllowed(u32 addr, u32 len, zones::Access kind, Mode mode, int tid)
{
    const u64 end = static_cast<u64>(addr) + len;
    if (end > 0x1'0000'0000ULL) {
        return false;                       // a range never wraps to address 0
    }

    // one check per zone part touched: the rights are the same over a part
    u64 at = addr;
    while (at < end) {
        const u32 a = static_cast<u32>(at);
        const zones::Zone* zone = zones::find(a);
        if (zone == nullptr || zone->device != zones::Device::Ram || !zones::allowed(a, kind, mode, tid)) {
            return false;
        }
        at = partEnd(*zone, a);
    }
    return true;
}


Dma::Dma()
{
    reset();
}

void Dma::reset()
{
    for (Channel& ch : channels_) {
        ch = Channel{};
    }
}

bool Dma::readRegister(u32 offset, u32 size, u32& value) const
{
    // 32-bit words only, page 0 only (I/O rules)
    if (size != 4 || offset % 4 != 0 || offset >= DMA_REGS_END) {
        return false;
    }
    if (offset == DMA_ID) {
        value = DMA_ID_VALUE;
        return true;
    }
    if (offset < DMA_CH_BASE) {
        return false;                       // reserved
    }

    const Channel& ch = channels_[(offset - DMA_CH_BASE) / DMA_CH_SIZE];
    switch ((offset - DMA_CH_BASE) % DMA_CH_SIZE / 4) {
        case REG_SRC:        value = ch.src; return true;
        case REG_SRC_OFFSET: value = ch.src_offset; return true;
        case REG_DST:        value = ch.dst; return true;
        case REG_LEN:        value = ch.len; return true;
        case REG_CTL:        value = ch.ctl; return true;
        case REG_STATUS:     value = (ch.busy ? DMA_STATUS_BUSY : 0) | (ch.error << DMA_STATUS_ERROR_SHIFT); return true;
        default:             return false;  // reserved words of the group
    }
}

bool Dma::writeRegister(u32 offset, u32 size, u32 value, const DmaStart& start_info, u32& event)
{
    event = 0;
    if (size != 4 || offset % 4 != 0 || offset < DMA_CH_BASE || offset >= DMA_REGS_END) {
        return false;                       // DMA_ID is read-only, the rest is reserved
    }

    const u32 n = (offset - DMA_CH_BASE) / DMA_CH_SIZE;
    Channel& ch = channels_[n];
    switch ((offset - DMA_CH_BASE) % DMA_CH_SIZE / 4) {
        case REG_SRC:        ch.src = value; return true;
        case REG_SRC_OFFSET: ch.src_offset = value; return true;
        case REG_DST:        ch.dst = value; return true;
        case REG_LEN:        ch.len = value; return true;
        case REG_CTL:
            // the start bit always reads 0; bit 0 = 0 starts nothing and checks nothing (08 3.3)
            ch.ctl = value & ~DMA_CTL_START;
            if (value & DMA_CTL_START) {
                const u32 code = start(n, start_info);
                // a refused start ends at once (08 3.3 step 3), except code 1: the running copy
                // has not ended, and the event would wake its waiters too early (user ruling 2026-12-03)
                if (code != 0 && code != DMA_ERR_BUSY) {
                    event = HW_DMA0 + n;
                }
            }
            return true;
        default:
            return false;                   // STATUS is read-only, the last two words are reserved
    }
}

u32 Dma::start(u32 n, const DmaStart& s)
{
    Channel& ch = channels_[n];

    // check 1: a start while busy does not disturb the running transfer, only its error code is set
    if (ch.busy) {
        ch.error = DMA_ERR_BUSY;
        return DMA_ERR_BUSY;
    }

    // the values of the start: later stores to the registers do not change the transfer
    const u32 src = ch.src;
    const u32 src_offset = ch.src_offset;
    const u32 dst = ch.dst;
    const u32 len = ch.len;
    const u32 ctl = ch.ctl;
    const bool to_device = (ctl & DMA_CTL_DIR) != 0;

    auto refuse = [&ch](u32 code) {
        ch.error = code;
        return code;
    };

    // check 1b: channel 1 is M only, by the mode of the thread (13 decision 8)
    if (n == DMA_CH_CARD && s.thread_mode == Mode::U) {
        return refuse(DMA_ERR_MODE);
    }

    // check 2: reserved bits and unused registers are 0
    if ((ctl & ~DMA_CTL_DIR) != 0) {
        return refuse(DMA_ERR_CTL);
    }
    if (n == DMA_CH_CART || n == DMA_CH_MEM) {
        if (to_device || (n == DMA_CH_MEM && src_offset != 0)) {
            return refuse(DMA_ERR_CTL);
        }
    } else if ((to_device && dst != 0) || (!to_device && src != 0)) {
        return refuse(DMA_ERR_CTL);
    }

    // check 3: the device of channel 1 (memory card, 13) or 2 (MPU, 11) is attached
    if ((n == DMA_CH_CARD && memcard_ == nullptr) || (n == DMA_CH_MPU && mpu_ == nullptr)) {
        return refuse(DMA_ERR_NO_DEVICE);
    }

    // check 4
    if (len == 0) {
        return refuse(DMA_ERR_ZERO_LEN);
    }

    if (n == DMA_CH_CART) {
        // checks 5, 6: by asset only (07 3.7)
        if (!s.cart.isValid() || src >= s.cart.assetCount()) {
            return refuse(DMA_ERR_ASSET);
        }
        if (static_cast<u64>(src_offset) + len > s.cart.assetRange(src).length) {
            return refuse(DMA_ERR_ASSET_END);
        }
    } else if ((!isDevice(n) || to_device) && !dmaRangeAllowed(src, len, zones::Access::Load, s.mode, s.tid)) {
        return refuse(DMA_ERR_SRC);         // check 7: the source is memory
    }

    // check 8: the destination is memory
    if ((!isDevice(n) || !to_device) && !dmaRangeAllowed(dst, len, zones::Access::Store, s.mode, s.tid)) {
        return refuse(DMA_ERR_DST);
    }

    // check 9: the device side inside one MPU memory, P as a destination only (11 3.9);
    // inside the page buffer (13 3.3)
    if (n == DMA_CH_MPU && !Mpu::deviceRange(src_offset, len, to_device)) {
        return refuse(DMA_ERR_DEVICE_RANGE);
    }
    if (n == DMA_CH_CARD && static_cast<u64>(src_offset) + len > MC_BLOCK_SIZE) {
        return refuse(DMA_ERR_DEVICE_RANGE);
    }

    // the whole source is read now (08 decision 4): for the MPU, after its instruction of the previous cycle
    ch.data.resize(len);
    if (n == DMA_CH_CART) {
        s.cart.readAsset(src, src_offset, ch.data);
    } else if (n == DMA_CH_MPU && !to_device) {
        mpu_->readDevice(src_offset, ch.data);
    } else if (n == DMA_CH_CARD && !to_device) {
        memcard_->readBuffer(src_offset, ch.data);
    } else {
        auto from = s.mem.memview<u8>(src, len);
        std::copy(from.begin(), from.end(), ch.data.begin());
    }

    ch.busy = true;
    ch.error = 0;
    ch.to_device = (isDevice(n) && to_device);
    ch.to = ch.to_device ? src_offset : dst;
    ch.end = s.cycle + DMA_SETUP_CYCLES + (static_cast<u64>(len) + DMA_BYTES_PER_CYCLE - 1) / DMA_BYTES_PER_CYCLE;
    return 0;
}

u64 Dma::nextEndCycle() const
{
    u64 next = DMA_NO_END;
    for (const Channel& ch : channels_) {
        if (ch.busy) {
            next = std::min(next, ch.end);
        }
    }
    return next;
}

u32 Dma::process(u64 cycle, Memory& mem)
{
    u32 ended = 0;
    for (u32 n = 0; n < DMA_CHANNELS; n++) {
        Channel& ch = channels_[n];
        if (!ch.busy || ch.end > cycle) {
            continue;
        }
        // the whole destination at once, in channel order (08 3.6)
        if (ch.to_device && n == DMA_CH_MPU) {
            mpu_->writeDevice(ch.to, ch.data);  // before the MPU instruction of this cycle (11 3.1)
        } else if (ch.to_device) {
            memcard_->writeBuffer(ch.to, ch.data); // before a card end of this cycle (13 3.3)
        } else {
            auto to = mem.memview<u8>(ch.to, ch.data.size());
            std::copy(ch.data.begin(), ch.data.end(), to.begin());
        }
        ch.data.clear();
        ch.data.shrink_to_fit();
        ch.busy = false;
        ch.to_device = false;
        ch.error = 0;
        ch.end = DMA_NO_END;
        ended |= 1u << n;
    }
    return ended;
}

} // namespace vc
