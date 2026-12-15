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
 * @brief	vchost memory card: card files and the slot of the console (13 3.10)
 */

// standard library headers
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <system_error>

// program-specific includes
#include "memcard_file.h"

namespace fs = std::filesystem;


//----- constants

constexpr uint64_t MEMCARD_MIB = 1024 * 1024;

// base62 serial: 5 digits of 6 bits, the first one in bits 29-24 (docs/console/memory-card/format.md)
constexpr int SERIAL_DIGITS = 5;
constexpr int SERIAL_DIGIT_BITS = 6;
constexpr uint32_t SERIAL_BASE = 62;


//----- card files

bool memcardSizeOk(uint64_t bytes)
{
    return bytes == 16 * MEMCARD_MIB || bytes == 32 * MEMCARD_MIB
        || bytes == 64 * MEMCARD_MIB || bytes == 128 * MEMCARD_MIB;
}

bool loadCardFile(const std::string& path, std::vector<uint8_t>& out, std::string& error)
{
    std::error_code ec;
    const uintmax_t size = fs::file_size(path, ec);
    if (ec) {
        error = path + ": " + ec.message();
        return false;
    }
    if (!memcardSizeOk(size)) {
        error = path + ": " + std::to_string(size) + " bytes, a card is 16, 32, 64 or 128 MiB";
        return false;
    }

    std::ifstream in(path, std::ios::binary);
    std::vector<uint8_t> data(static_cast<size_t>(size));
    if (!in || !in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size))) {
        error = path + ": read failed";
        return false;
    }
    out = std::move(data);
    return true;
}

bool saveCardFile(const std::string& path, const uint8_t* data, size_t size, std::string& error)
{
    // temporary file in the same directory, so the rename stays on one file system
    const std::string temp = path + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            error = temp + ": cannot create the file";
            return false;
        }
        out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
        out.close();
        if (!out) {
            std::error_code ignored;
            fs::remove(temp, ignored);
            error = temp + ": write failed";
            return false;
        }
    }

    std::error_code ec;
    fs::rename(temp, path, ec);
    if (ec) {
        std::error_code ignored;
        fs::remove(temp, ignored);
        error = path + ": " + ec.message();
        return false;
    }
    return true;
}

uint32_t randomMemcardSerial()
{
    std::random_device rd;
    std::uniform_int_distribution<uint32_t> digit(0, SERIAL_BASE - 1);
    uint32_t serial = 0;
    for (int i = 0; i < SERIAL_DIGITS; ++i) {
        serial = (serial << SERIAL_DIGIT_BITS) | digit(rd);
    }
    return serial;
}


//----- MemcardSlot

MemcardSlot::MemcardSlot(VC_Console_t* console, std::ostream& log)
    : console_(console), log_(log)
{
}

bool MemcardSlot::open(const std::string& path, bool read_only, int size_mib)
{
    read_only_ = read_only;

    std::error_code ec;
    if (!fs::exists(path, ec)) {
        if (read_only) {
            log_ << "Memory card: " << path << ": missing file, cannot create a read-only card\n";
            return false;
        }
        std::vector<uint8_t> image(static_cast<size_t>(size_mib) * MEMCARD_MIB);
        if (!vc_formatMemcardImage(image.data(), image.size(), randomMemcardSerial(), "")) {
            log_ << "Memory card: cannot format a " << size_mib << " MiB card\n";
            return false;
        }
        std::string error;
        if (!saveCardFile(path, image.data(), image.size(), error)) {
            log_ << "Memory card: " << error << "\n";
            return false;
        }
        log_ << "Memory card: created " << path << " (" << size_mib << " MiB)\n";
    }

    std::vector<uint8_t> data;
    std::string error;
    if (!loadCardFile(path, data, error)) {
        log_ << "Memory card: " << error << "\n";
        return false;
    }
    if (!vc_insertMemcard(console_, data.data(), data.size(), read_only_)) {
        log_ << "Memory card: " << path << ": insert refused\n";
        return false;
    }
    pending_ = Pending::Insert;
    pending_path_ = path;
    last_path_ = path;
    return true;
}

void MemcardSlot::afterFrame()
{
    const bool flush = vc_takeMemcardFlush(console_);
    const bool applied = collectChange();

    // a change applied in this frame: the removed card was saved, the new one is unchanged
    if (flush && !applied) {
        saveSlotImage();
    }
}

void MemcardSlot::toggleEject()
{
    if (pending_ != Pending::None) {
        return;
    }
    if (!slot_path_.empty()) {
        vc_removeMemcard(console_);
        pending_ = Pending::Remove;
        log_ << "Memory card: " << slot_path_ << " ejected\n";
        return;
    }
    if (last_path_.empty()) {
        return;
    }

    std::vector<uint8_t> data;
    std::string error;
    if (!loadCardFile(last_path_, data, error)) {
        log_ << "Memory card: " << error << "\n";
        return;
    }
    if (vc_insertMemcard(console_, data.data(), data.size(), read_only_)) {
        pending_ = Pending::Insert;
        pending_path_ = last_path_;
        log_ << "Memory card: " << last_path_ << " inserted\n";
    }
}

void MemcardSlot::drop(const std::string& path)
{
    if (pending_ != Pending::None) {
        log_ << "Memory card: a card change is in progress, " << path << " ignored\n";
        return;
    }

    std::vector<uint8_t> data;
    std::string error;
    if (!loadCardFile(path, data, error)) {
        log_ << "Memory card: " << error << "\n";
        return;
    }

    const bool replace = !slot_path_.empty();
    if (replace) {
        vc_removeMemcard(console_);
    }
    if (!vc_insertMemcard(console_, data.data(), data.size(), read_only_)) {
        // cannot happen once the size is checked; the removal (if any) still goes on
        log_ << "Memory card: " << path << ": insert refused\n";
        pending_ = replace ? Pending::Remove : Pending::None;
        return;
    }
    pending_ = replace ? Pending::Replace : Pending::Insert;
    pending_path_ = path;
    last_path_ = path;
    log_ << "Memory card: " << path << " inserted\n";
}

void MemcardSlot::quit()
{
    // a removed card not taken yet goes to its file; a queued change not applied is dropped
    collectChange();
    saveSlotImage();
}

bool MemcardSlot::collectChange()
{
    bool applied = false;

    // the card that left the slot goes back to its own file
    size_t size = 0;
    if (const uint8_t* removed = vc_takeRemovedMemcard(console_, &size)) {
        save(slot_path_, removed, size);
        if (pending_ == Pending::Replace) {
            slot_path_ = pending_path_;
        } else {
            slot_path_.clear();
        }
        pending_ = Pending::None;
        applied = true;
    }

    // a card inserted in an empty slot
    if (pending_ == Pending::Insert && vc_getMemcardImage(console_, &size) != nullptr) {
        slot_path_ = pending_path_;
        pending_ = Pending::None;
        applied = true;
    }
    return applied;
}

void MemcardSlot::saveSlotImage()
{
    size_t size = 0;
    if (const uint8_t* image = vc_getMemcardImage(console_, &size); image && !slot_path_.empty()) {
        save(slot_path_, image, size);
    }
}

void MemcardSlot::save(const std::string& path, const uint8_t* data, size_t size)
{
    if (read_only_ || path.empty()) {
        return;
    }
    std::string error;
    if (!saveCardFile(path, data, size, error)) {
        log_ << "Memory card: save failed: " << error << "\n";
    }
}
