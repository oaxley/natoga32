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
 * @brief	Virtual Console - memory card device (13 3.2-3.8)
 */

// standard library headers
#include <algorithm>
#include <cassert>
#include <cstring>

// program-specific headers
#include "core/memcard/memcard.h"
#include "core/crc32.h"


namespace vc {

namespace
{

constexpr size_t MIB = 1024 * 1024;
constexpr u32 MC_REGS_END = 0x018;      // page 1: 0x018-0xFFF fault

}

bool memcardSizeValid(size_t bytes)
{
    return bytes == 16 * MIB || bytes == 32 * MIB || bytes == 64 * MIB || bytes == 128 * MIB;
}

Memcard::Memcard()
{
    reset();
}

void Memcard::reset()
{
    // a queued change is applied at the reset (13 3.7)
    if (pending_ != Pending::None) {
        applyChange();
    }
    busy_ = false;
    command_ = 0;
    end_ = MC_NO_END;
    error_ = 0;
    block_ = 0;
    length_ = MC_BLOCK_SIZE;
    crc_ = 0;
    buffer_.fill(0);
    changed_ = present_;
}

bool Memcard::readRegister(u32 offset, u32 size, Mode mode, u32& value) const
{
    if (size != 4 || (offset % 4) != 0) {
        return false;
    }
    // page 0: MC_ID only, U and M
    if (offset < IO_PAGE_SIZE) {
        if (offset != MC_ID) {
            return false;
        }
        value = MC_ID_VALUE;
        return true;
    }
    // page 1: M only
    offset -= IO_PAGE_SIZE;
    if (mode != Mode::M || offset >= MC_REGS_END) {
        return false;
    }
    switch (offset) {
        case MC_STATUS:  value = status(); break;
        case MC_COMMAND: value = 0; break;
        case MC_BLOCK:   value = block_; break;
        case MC_BLOCKS:  value = present_ ? blocks_ : 0; break;
        case MC_LENGTH:  value = length_; break;
        case MC_CRC:     value = crc_; break;
        default:         return false;
    }
    return true;
}

bool Memcard::writeRegister(u32 offset, u32 size, u32 value, Mode mode, u64 cycle, bool& event)
{
    event = false;
    if (size != 4 || (offset % 4) != 0 || offset < IO_PAGE_SIZE) {
        return false;
    }
    offset -= IO_PAGE_SIZE;
    if (mode != Mode::M || offset >= MC_REGS_END) {
        return false;
    }

    switch (offset) {
        case MC_BLOCK:
            if ((value >> 16) != 0) {
                return false;
            }
            block_ = value;
            return true;

        case MC_LENGTH:
            if (value == 0 || value > MC_BLOCK_SIZE) {
                return false;
            }
            length_ = value;
            return true;

        case MC_CRC:
            crc_ = value;
            return true;

        case MC_COMMAND:
            break;

        default:            // MC_STATUS, MC_BLOCKS: read-only
            return false;
    }

    // ACK: immediate, never fails, accepted while busy (13 3.4)
    if (value == MC_CMD_ACK) {
        changed_ = false;
        error_ = 0;
        return true;
    }
    // a start while busy is ignored
    if (busy_) {
        return true;
    }

    // checks in order (13 3.5)
    u32 code = 0;
    const bool transfer = value == MC_CMD_READ || value == MC_CMD_WRITE;
    if (value < MC_CMD_READ || value > MC_CMD_ACK) {
        code = MC_DEV_ERR_COMMAND;
    } else if (!present_) {
        code = MC_DEV_ERR_NO_CARD;
    } else if (transfer && block_ >= blocks_) {
        code = MC_DEV_ERR_BLOCK;
    } else if (transfer && changed_) {
        code = MC_DEV_ERR_CHANGED;
    } else if (value == MC_CMD_WRITE && write_protected_) {
        code = MC_DEV_ERR_WP;
    }
    if (code != 0) {
        error_ = code;
        event = true;
        return true;
    }

    // start
    busy_ = true;
    error_ = 0;
    command_ = value;
    command_block_ = block_;
    u64 duration = MC_FLUSH_CYCLES;
    if (value == MC_CMD_READ) {
        duration = MC_READ_CYCLES;
    } else if (value == MC_CMD_WRITE) {
        duration = MC_WRITE_CYCLES;
        write_copy_ = buffer_;
    }
    end_ = cycle + duration;
    return true;
}

bool Memcard::process(u64 cycle)
{
    if (!busy_ || end_ > cycle) {
        return false;
    }
    const size_t base = static_cast<size_t>(command_block_) * MC_BLOCK_SIZE;
    switch (command_) {
        case MC_CMD_READ:
            std::memcpy(buffer_.data(), image_.data() + base, MC_BLOCK_SIZE);
            crc_ = crc32(std::span<const u8>(buffer_.data(), length_), crc_);
            break;
        case MC_CMD_WRITE:
            std::memcpy(image_.data() + base, write_copy_.data(), MC_BLOCK_SIZE);
            crc_ = crc32(std::span<const u8>(write_copy_.data(), length_), crc_);
            break;
        default:            // FLUSH: nothing to write on a write-protected card
            if (!write_protected_) {
                flush_request_ = true;
            }
            break;
    }
    busy_ = false;
    command_ = 0;
    end_ = MC_NO_END;
    return true;
}

void Memcard::frameBoundary()
{
    // a command is never cut: the change waits for a boundary after its end (13 3.7)
    if (pending_ != Pending::None && !busy_) {
        applyChange();
    }
}

bool Memcard::queueInsert(const u8* data, size_t size, bool read_only)
{
    if (data == nullptr || !memcardSizeValid(size)) {
        return false;
    }
    pending_image_.assign(data, data + size);
    pending_read_only_ = read_only;
    pending_ = Pending::Insert;
    return true;
}

void Memcard::queueRemove()
{
    pending_image_.clear();
    pending_image_.shrink_to_fit();
    pending_ = Pending::Remove;
}

const u8* Memcard::image(size_t& size) const
{
    size = present_ ? image_.size() : 0;
    return present_ ? image_.data() : nullptr;
}

bool Memcard::takeFlush()
{
    const bool request = flush_request_;
    flush_request_ = false;
    return request;
}

const std::vector<u8>* Memcard::takeRemoved()
{
    if (!has_removed_) {
        taken_ = std::vector<u8>();         // the previous image is freed at the next call (13 3.10)
        return nullptr;
    }
    taken_ = std::move(removed_);
    removed_ = std::vector<u8>();
    has_removed_ = false;
    return &taken_;
}

void Memcard::readBuffer(u32 offset, std::span<u8> out) const
{
    assert(offset <= MC_BLOCK_SIZE && out.size() <= MC_BLOCK_SIZE - offset);
    std::memcpy(out.data(), buffer_.data() + offset, out.size());
}

void Memcard::writeBuffer(u32 offset, std::span<const u8> in)
{
    assert(offset <= MC_BLOCK_SIZE && in.size() <= MC_BLOCK_SIZE - offset);
    std::memcpy(buffer_.data() + offset, in.data(), in.size());
}

void Memcard::applyChange()
{
    // the card leaving the slot goes to "removed" (replaces an untaken one)
    if (present_) {
        removed_ = std::move(image_);
        image_ = std::vector<u8>();
        has_removed_ = true;
    }
    if (pending_ == Pending::Insert) {
        image_ = std::move(pending_image_);
        present_ = true;
        write_protected_ = pending_read_only_;
        blocks_ = static_cast<u32>(image_.size() / MC_BLOCK_SIZE);
    } else {
        present_ = false;
        write_protected_ = false;
        blocks_ = 0;
    }
    pending_image_ = std::vector<u8>();
    pending_ = Pending::None;
    changed_ = true;
}

u32 Memcard::status() const
{
    u32 s = error_ << MC_STATUS_ERROR_SHIFT;
    s |= present_ ? MC_STATUS_PRESENT : 0;
    s |= busy_ ? MC_STATUS_BUSY : 0;
    s |= changed_ ? MC_STATUS_CHANGED : 0;
    s |= write_protected_ ? MC_STATUS_WP : 0;
    return s;
}

}
