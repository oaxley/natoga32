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
 * @brief	Virtual Console - memory card device: registers, page buffer, commands (13)
 */
#pragma once

// standard library headers
#include <array>
#include <cstddef>
#include <limits>
#include <span>
#include <vector>

// program-specific headers
#include "vc/types.h"
#include "core/constants.h"
#include "core/cpu/cpu_thread.h"


namespace vc {

// "never": no command is running
constexpr u64 MC_NO_END = std::numeric_limits<u64>::max();

/// true for an image of 16, 32, 64 or 128 MiB (13 3.7)
bool memcardSizeValid(size_t bytes);

class Memcard
{
public:
    /// Empty slot, reset state
    Memcard();

    /// Reset (13 3.8): a pending change is applied first, a running command is dropped
    void reset();

    /// Load of `size` bytes at `offset` of the slot (0x0000-0x1FFF: page 0 then page 1),
    /// `mode` = effective mode. false = load access fault (13 3.2)
    bool readRegister(u32 offset, u32 size, Mode mode, u32& value) const;

    /// Store of `size` bytes at `offset` of the slot; false = store access fault. `cycle` = global counter
    /// value after the store; `event` is set when HW_MEMCARD must be raised at once (refused command)
    bool writeRegister(u32 offset, u32 size, u32 value, Mode mode, u64 cycle, bool& event);

    /// End cycle of the running command, MC_NO_END when not busy
    u64 nextEndCycle() const { return busy_ ? end_ : MC_NO_END; }

    /// Apply the end of the running command if its end cycle is <= `cycle`; true = raise HW_MEMCARD (13 3.4)
    bool process(u64 cycle);

    bool isBusy() const { return busy_; }

    /// Command being executed (MC_CMD_*), 0 when not busy; for tests only: the register file never shows it
    u32 runningCommand() const { return busy_ ? command_ : 0; }

    /// Frame boundary of a frame that ran: apply the queued change unless a command runs (13 3.7)
    void frameBoundary();

    //----- host side (libvc, 13 3.10)

    /// Queue the insertion of a card (copy of `data`); false on a bad size, nothing queued
    bool queueInsert(const u8* data, size_t size, bool read_only);

    /// Queue the removal of the card
    void queueRemove();

    /// Image of the card in the slot, nullptr with no card
    const u8* image(size_t& size) const;

    /// true once per FLUSH that ended on a writable card
    bool takeFlush();

    /// Moves the removed image to an internal buffer kept until the next call; nullptr if none
    const std::vector<u8>* takeRemoved();

    //----- page buffer, for DMA channel 1 (13 3.3)

    void readBuffer(u32 offset, std::span<u8> out) const;
    void writeBuffer(u32 offset, std::span<const u8> in);

private:
    enum class Pending : u8 { None, Insert, Remove };

    void applyChange();
    u32 status() const;

    // card in the slot
    std::vector<u8> image_;
    bool present_ = false;
    bool write_protected_ = false;
    u32 blocks_ = 0;

    // registers and command state
    bool busy_ = false;
    bool changed_ = false;
    u32 error_ = 0;
    u32 block_ = 0;
    u32 length_ = MC_BLOCK_SIZE;
    u32 crc_ = 0;
    u32 command_ = 0;               //< running command
    u32 command_block_ = 0;         //< MC_BLOCK recorded at the start
    u64 end_ = MC_NO_END;

    std::array<u8, MC_BLOCK_SIZE> buffer_{};
    std::array<u8, MC_BLOCK_SIZE> write_copy_{};   //< page buffer taken at the start of a WRITE

    // host side
    bool flush_request_ = false;
    Pending pending_ = Pending::None;
    std::vector<u8> pending_image_;
    bool pending_read_only_ = false;
    bool has_removed_ = false;
    std::vector<u8> removed_;
    std::vector<u8> taken_;
};

}
