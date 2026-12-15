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
#pragma once

// standard library headers
#include <cstddef>
#include <cstdint>
#include <ostream>
#include <string>
#include <vector>

// program-specific includes
#include <vc/vc.h>


//----- card files

/// true for 16, 32, 64 or 128 MiB
bool memcardSizeOk(uint64_t bytes);

/// Read a whole card file; false (and `error` set) when unreadable or of a bad size
bool loadCardFile(const std::string& path, std::vector<uint8_t>& out, std::string& error);

/// Write a whole card file through a temporary file in the same directory + rename,
/// so the file on disk is always a whole image; false (and `error` set) on failure, no file left
bool saveCardFile(const std::string& path, const uint8_t* data, size_t size, std::string& error);

/// 5 random base62 digits, packed 6 bits each, the first one in bits 29-24
uint32_t randomMemcardSerial();


//----- MemcardSlot

/// The card files of the console slot: which file the card in the slot comes from, and which
/// file a card being removed goes back to. Read-only cards are never written
class MemcardSlot
{
public:
    explicit MemcardSlot(VC_Console_t* console, std::ostream& log);

    /// Load the card file (created formatted when missing, `size_mib` MiB) and insert it.
    /// false on an error (message in the log): bad size, unreadable, read-only and missing
    bool open(const std::string& path, bool read_only, int size_mib);

    /// After each frame: a FLUSH saves the card in the slot, a removed card is saved to its file
    void afterFrame();

    /// F12 E: card in the slot = remove it; empty slot with a known file = insert that file again.
    /// Does nothing while a removal is pending
    void toggleEject();

    /// A card file dropped on the window: replaces the card in the slot (saved to its own file),
    /// then becomes the current file. A bad file changes nothing
    void drop(const std::string& path);

    /// Quit: save the card in the slot (and a removed card not taken yet)
    void quit();

    /// true from a removal of a card in the slot until its image is given back
    bool pendingRemoval() const { return pending_ == Pending::Remove || pending_ == Pending::Replace; }

private:
    // change queued in the console, not seen applied yet
    enum class Pending { None, Insert, Remove, Replace };

    // follow the applied change: save a removed card, note the file now in the slot
    void collectChange();
    void saveSlotImage();
    /// false when the save failed (the caller must keep the removed image for a retry)
    bool save(const std::string& path, const uint8_t* data, size_t size);

    VC_Console_t* console_;
    std::ostream& log_;
    bool read_only_ = false;            //< --memcard-readonly, for every card inserted

    std::string slot_path_;             //< file of the card in the slot, empty with no card
    std::string last_path_;             //< current file: re-inserted by F12 E on an empty slot
    std::string pending_path_;          //< file of the card queued for insertion
    Pending pending_ = Pending::None;
    std::vector<uint8_t> pendingRemoved_;  //< removed image whose save failed, kept for a retry
};
