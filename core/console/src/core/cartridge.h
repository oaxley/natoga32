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
 * @brief	Virtual Console - Cartridge format constants and validation header
 */
#pragma once

// standard library headers
#include <span>
#include <vector>

// program-specific headers
#include "vc/types.h"
#include "core/constants.h"


namespace vc {

class Memory;

//----- file format constants

constexpr u32 CART_HEADER_SIZE = 16;
constexpr u32 CART_IHDR_SIZE = 64;
constexpr u32 CART_INDX_ENTRY_SIZE = 16;
constexpr u32 CART_INDX_MAX_ENTRIES = 4091;      // (64 KiB of CH - 80) / 16 (07 3.2)
constexpr u8 CART_FORMAT_VERSION = 0x10;
constexpr u64 CART_MAX_SIZE = 256ull << 20;

//----- Cartridge Header zone (CH) offsets (07 3.3)

constexpr u32 CH_HEADER = 0x0000;
constexpr u32 CH_IHDR = 0x0010;
constexpr u32 CH_INDX = 0x0050;
static_assert(CH_INDX + CART_INDX_MAX_ENTRIES * CART_INDX_ENTRY_SIZE <= MMAP_CART_HEADER_SIZE, "INDX must fit in CH");

//----- register page: page 0 of the cartridge I/O slot (07 3.4)

constexpr u32 CART_ID = IO_CARTRIDGE + 0x000;
constexpr u32 CART_STATUS = IO_CARTRIDGE + 0x004;
constexpr u32 CART_ASSET = IO_CARTRIDGE + 0x008;
constexpr u32 CART_WINDOW_POS = IO_CARTRIDGE + 0x00C;
constexpr u32 CART_INDX_COUNT = IO_CARTRIDGE + 0x010;

constexpr u32 CART_ID_VALUE = 0x0006'0100;                // device code 6, version 1.0 (05 3.6)
constexpr u32 CART_ASSET_IN_USE = 1u << 31;
constexpr u32 CART_ASSET_ID_MASK = 0x0FFF;
constexpr u32 CART_WINDOW_POS_MASK = 0xFFFF;
constexpr u32 CART_WINDOW_STEP = 0x1000;                  // the window moves in 4 KiB steps (07 3.5)

//----- status register bits

constexpr u32 CART_STATUS_PRESENT = 1u << 0;
constexpr u32 CART_STATUS_VALID = 1u << 1;
// the error code is stored in bits 8-15

//----- validation

enum class CartError : u8 {
    None = 0,
    BadMagic = 1,
    BadVersion = 2,
    HeaderCrc = 3,
    BadSize = 4,
    BadIhdr = 5,
    IhdrCrc = 6,
    BadIndx = 7,
    IndxCrc = 8,
    IndxTooBig = 9,
    BadIend = 10,
    BadChunk = 11,
    IndxMismatch = 12,
    BadFlags = 13
};

/// Validate a cartridge file; returns the first error found, in check order
CartError checkCartridge(std::span<const u8> file);

//----- cartridge device

/// Cartridge selection of one thread, kept in the CPU thread context (07 3.6)
struct CartThreadState
{
    u32 asset = 0;              //< value of CART_ASSET: bit 31 = in use, bits 0-11 = id
    u16 window_pos = 0;         //< value of CART_WINDOW_POS, in 4 KiB steps
};

/// Place of an asset in the file
struct AssetRange
{
    u32 offset = 0;             //< file offset of the chunk data
    u32 length = 0;
};

class Cartridge
{
public:
    /// Store a copy of the file; it is checked on the next check()
    void insert(std::span<const u8> file);
    /// Take over the file without copying it; it is checked on the next check()
    void insert(std::vector<u8>&& file);
    void eject();

    bool isPresent() const;
    size_t size() const;

    /// Check the file and set the state of the device (status, valid, INDX count); nothing is copied (07 3.1)
    void check();

    /// Result of the last check()
    bool isValid() const;
    u32 status() const;
    u32 assetCount() const;
    /// Range of a valid asset id (id < assetCount(), cartridge valid)
    AssetRange assetRange(u32 id) const;

    /// Raw file byte, for the host; 0 beyond the end or when absent
    u8 read8(u32 offset) const;

    /// Byte of the CH zone; 0 when not valid or past INDX (07 3.3)
    u8 readHeader(u32 offset) const;

    /// Load of `size` bytes at `offset` of CW for a thread (07 3.5); false = load access fault
    bool readWindow(const CartThreadState& thread, u32 offset, u32 size, u32& value) const;

    /// Register page (07 3.4): `offset` in the cartridge I/O slot, `size` in bytes; false = access fault
    bool readRegister(const CartThreadState& thread, u32 offset, u32 size, u32& value) const;
    bool writeRegister(CartThreadState& thread, u32 offset, u32 size, u32 value) const;

    /// DMA source (07 3.7): true when [offset, offset + length) lies in asset `id` of a valid cartridge
    bool checkAssetRead(u32 id, u32 offset, u32 length) const;
    /// Copy a checked range of an asset; does nothing when checkAssetRead() refuses it
    void readAsset(u32 id, u32 offset, std::span<u8> dst) const;

private:
    std::vector<u8> file_;
    bool present_ = false;
    bool valid_ = false;
    u32 status_ = 0;
    u32 indx_count_ = 0;
};

}
