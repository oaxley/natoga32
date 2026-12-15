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
 * @brief	Virtual Console - memory card image formatting (13 3.9)
 */

// standard library headers
#include <algorithm>
#include <cstring>

// program-specific headers
#include "core/memcard/format.h"
#include "core/crc32.h"


namespace vc {

namespace
{

constexpr size_t BLOCK_SIZE = 4096;
constexpr size_t MIB = 1024 * 1024;
constexpr size_t LABEL_SIZE = 32;
constexpr u16 DIR_BLOCKS = 16;
constexpr u16 FAT_RESERVED = 0xFFFE;

// header offsets (docs/console/memory-card/format.md)
constexpr size_t H_MAGIC = 0x00;
constexpr size_t H_VERSION = 0x04;
constexpr size_t H_TYPE = 0x05;
constexpr size_t H_SERIAL = 0x08;
constexpr size_t H_BLOCKS = 0x0C;
constexpr size_t H_FREE = 0x0E;
constexpr size_t H_FAT_START = 0x10;
constexpr size_t H_FAT_COUNT = 0x12;
constexpr size_t H_DIR_START = 0x14;
constexpr size_t H_DIR_COUNT = 0x16;
constexpr size_t H_DATA_START = 0x18;
constexpr size_t H_NEXT_SEQ = 0x1C;
constexpr size_t H_DATE = 0x20;
constexpr size_t H_LABEL = 0x24;
constexpr size_t H_CRC = 0x7C;

struct Layout
{
    size_t mib;
    u8 type;
    u16 blocks;
    u16 fat_blocks;
    u16 dir_start;
    u16 data_start;
};

// the four card sizes (13 3.9)
constexpr Layout LAYOUTS[] = {
    {16, 0, 4096, 2, 3, 19},
    {32, 1, 8192, 4, 5, 21},
    {64, 2, 16384, 8, 9, 25},
    {128, 3, 32768, 16, 17, 33},
};

constexpr std::string_view BASE62 = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";

void put16(std::span<u8> b, size_t off, u16 v)
{
    b[off] = static_cast<u8>(v);
    b[off + 1] = static_cast<u8>(v >> 8);
}

void put32(std::span<u8> b, size_t off, u32 v)
{
    for (size_t i = 0; i < 4; ++i) {
        b[off + i] = static_cast<u8>(v >> (8 * i));
    }
}

}

bool formatMemcardImage(std::span<u8> image, u32 serial, std::string_view label, u32 date)
{
    const Layout* layout = nullptr;
    for (const Layout& l : LAYOUTS) {
        if (image.size() == l.mib * MIB) {
            layout = &l;
        }
    }
    if (layout == nullptr || (serial >> 30) != 0 || label.size() > LABEL_SIZE) {
        return false;
    }

    std::fill(image.begin(), image.end(), u8{0});
    std::memcpy(&image[H_MAGIC], "N32M", 4);
    image[H_VERSION] = 0x10;
    image[H_TYPE] = layout->type;
    put32(image, H_SERIAL, serial);
    put16(image, H_BLOCKS, layout->blocks);
    put16(image, H_FREE, static_cast<u16>(layout->blocks - layout->data_start));
    put16(image, H_FAT_START, 1);
    put16(image, H_FAT_COUNT, layout->fat_blocks);
    put16(image, H_DIR_START, layout->dir_start);
    put16(image, H_DIR_COUNT, DIR_BLOCKS);
    put16(image, H_DATA_START, layout->data_start);
    put32(image, H_NEXT_SEQ, 1);
    put32(image, H_DATE, date);
    std::copy(label.begin(), label.end(), image.begin() + H_LABEL);
    put32(image, H_CRC, crc32(image.first(H_CRC)));

    // FAT: the header, FAT and directory blocks are reserved
    for (size_t b = 0; b < layout->data_start; ++b) {
        put16(image, BLOCK_SIZE + 2 * b, FAT_RESERVED);
    }
    return true;
}

u32 packMemcardSerial(std::string_view text)
{
    if (text.size() != 5) {
        return 0xFFFF'FFFF;
    }
    u32 v = 0;
    for (char c : text) {
        const size_t d = BASE62.find(c);
        if (d == std::string_view::npos) {
            return 0xFFFF'FFFF;
        }
        v = v << 6 | static_cast<u32>(d);
    }
    return v;
}

}
