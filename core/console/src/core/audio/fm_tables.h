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
 * @brief	Virtual Console - Audio chip: FM tables (YM2612 core and the 3.7 extensions)
 *
 * The YM2612 tables below (log-sine, exponent, envelope increments, detune, LFO) are the die-extracted
 * values published in the ymfm library (https://github.com/aaronsgiles/ymfm, src/ymfm_fm.ipp and
 * src/ymfm_opn.cpp), used as the reference of the FM core (10 3.7, decision 18):
 *
 *   BSD 3-Clause License
 *
 *   Copyright (c) 2021, Aaron Giles
 *   All rights reserved.
 *
 *   Redistribution and use in source and binary forms, with or without modification, are permitted
 *   provided that the following conditions are met:
 *
 *   1. Redistributions of source code must retain the above copyright notice, this list of conditions
 *      and the following disclaimer.
 *   2. Redistributions in binary form must reproduce the above copyright notice, this list of
 *      conditions and the following disclaimer in the documentation and/or other materials provided
 *      with the distribution.
 *   3. Neither the name of the copyright holder nor the names of its contributors may be used to
 *      endorse or promote products derived from this software without specific prior written
 *      permission.
 *
 *   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR
 *   IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND
 *   FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR
 *   CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 *   DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 *   DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
 *   IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT
 *   OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
#pragma once

// standard library headers
#include <array>

// program-specific headers
#include "vc/types.h"


namespace vc {

// the YM2612 sample clock: 7,670,453 Hz / 144 (about 53,267 Hz); the envelope and LFO counters advance
// by FM_CLOCK_NUM / FM_CLOCK_DEN YM samples per 48 kHz output sample, exactly (10 3.7, decision 19)
constexpr u32 FM_YM_MASTER_CLOCK = 7'670'453;
constexpr u32 FM_CLOCK_NUM = FM_YM_MASTER_CLOCK;
constexpr u32 FM_CLOCK_DEN = 144 * 48'000;

constexpr u32 FM_WAVE_LENGTH = 1024;            //< 10-bit phase to the tables
constexpr u32 FM_SIGN_BIT = 0x8000;             //< waveform entry: bit 15 = negative half
constexpr u32 FM_ENV_MAX = 0x3FF;               //< envelope attenuation, 4.6 (10 bits)
constexpr u32 FM_ENV_QUIET = 0x380;             //< above it an operator gives 0

// |sin| of a quarter wave as a 4.8 log attenuation (YM2612 die values)
constexpr std::array<u16, 256> FM_SIN_TABLE = {
    0x859,0x6c3,0x607,0x58b,0x52e,0x4e4,0x4a6,0x471,0x443,0x41a,0x3f5,0x3d3,0x3b5,0x398,0x37e,0x365,
    0x34e,0x339,0x324,0x311,0x2ff,0x2ed,0x2dc,0x2cd,0x2bd,0x2af,0x2a0,0x293,0x286,0x279,0x26d,0x261,
    0x256,0x24b,0x240,0x236,0x22c,0x222,0x218,0x20f,0x206,0x1fd,0x1f5,0x1ec,0x1e4,0x1dc,0x1d4,0x1cd,
    0x1c5,0x1be,0x1b7,0x1b0,0x1a9,0x1a2,0x19b,0x195,0x18f,0x188,0x182,0x17c,0x177,0x171,0x16b,0x166,
    0x160,0x15b,0x155,0x150,0x14b,0x146,0x141,0x13c,0x137,0x133,0x12e,0x129,0x125,0x121,0x11c,0x118,
    0x114,0x10f,0x10b,0x107,0x103,0x0ff,0x0fb,0x0f8,0x0f4,0x0f0,0x0ec,0x0e9,0x0e5,0x0e2,0x0de,0x0db,
    0x0d7,0x0d4,0x0d1,0x0cd,0x0ca,0x0c7,0x0c4,0x0c1,0x0be,0x0bb,0x0b8,0x0b5,0x0b2,0x0af,0x0ac,0x0a9,
    0x0a7,0x0a4,0x0a1,0x09f,0x09c,0x099,0x097,0x094,0x092,0x08f,0x08d,0x08a,0x088,0x086,0x083,0x081,
    0x07f,0x07d,0x07a,0x078,0x076,0x074,0x072,0x070,0x06e,0x06c,0x06a,0x068,0x066,0x064,0x062,0x060,
    0x05e,0x05c,0x05b,0x059,0x057,0x055,0x053,0x052,0x050,0x04e,0x04d,0x04b,0x04a,0x048,0x046,0x045,
    0x043,0x042,0x040,0x03f,0x03e,0x03c,0x03b,0x039,0x038,0x037,0x035,0x034,0x033,0x031,0x030,0x02f,
    0x02e,0x02d,0x02b,0x02a,0x029,0x028,0x027,0x026,0x025,0x024,0x023,0x022,0x021,0x020,0x01f,0x01e,
    0x01d,0x01c,0x01b,0x01a,0x019,0x018,0x017,0x017,0x016,0x015,0x014,0x014,0x013,0x012,0x011,0x011,
    0x010,0x00f,0x00f,0x00e,0x00d,0x00d,0x00c,0x00c,0x00b,0x00a,0x00a,0x009,0x009,0x008,0x008,0x007,
    0x007,0x007,0x006,0x006,0x005,0x005,0x005,0x004,0x004,0x004,0x003,0x003,0x003,0x002,0x002,0x002,
    0x002,0x001,0x001,0x001,0x001,0x001,0x001,0x001,0x000,0x000,0x000,0x000,0x000,0x000,0x000,0x000
};

// exponent table: 10-bit mantissas with the implied 0x400 bit, shifted left by 2, in reverse order
// (YM2612 die values); entry 0 = 8168, the largest operator output
#define VC_FM_X(a) static_cast<u16>(((a) | 0x400) << 2)
constexpr std::array<u16, 256> FM_POWER_TABLE = {
    VC_FM_X(0x3fa),VC_FM_X(0x3f5),VC_FM_X(0x3ef),VC_FM_X(0x3ea),VC_FM_X(0x3e4),VC_FM_X(0x3df),VC_FM_X(0x3da),VC_FM_X(0x3d4),
    VC_FM_X(0x3cf),VC_FM_X(0x3c9),VC_FM_X(0x3c4),VC_FM_X(0x3bf),VC_FM_X(0x3b9),VC_FM_X(0x3b4),VC_FM_X(0x3ae),VC_FM_X(0x3a9),
    VC_FM_X(0x3a4),VC_FM_X(0x39f),VC_FM_X(0x399),VC_FM_X(0x394),VC_FM_X(0x38f),VC_FM_X(0x38a),VC_FM_X(0x384),VC_FM_X(0x37f),
    VC_FM_X(0x37a),VC_FM_X(0x375),VC_FM_X(0x370),VC_FM_X(0x36a),VC_FM_X(0x365),VC_FM_X(0x360),VC_FM_X(0x35b),VC_FM_X(0x356),
    VC_FM_X(0x351),VC_FM_X(0x34c),VC_FM_X(0x347),VC_FM_X(0x342),VC_FM_X(0x33d),VC_FM_X(0x338),VC_FM_X(0x333),VC_FM_X(0x32e),
    VC_FM_X(0x329),VC_FM_X(0x324),VC_FM_X(0x31f),VC_FM_X(0x31a),VC_FM_X(0x315),VC_FM_X(0x310),VC_FM_X(0x30b),VC_FM_X(0x306),
    VC_FM_X(0x302),VC_FM_X(0x2fd),VC_FM_X(0x2f8),VC_FM_X(0x2f3),VC_FM_X(0x2ee),VC_FM_X(0x2e9),VC_FM_X(0x2e5),VC_FM_X(0x2e0),
    VC_FM_X(0x2db),VC_FM_X(0x2d6),VC_FM_X(0x2d2),VC_FM_X(0x2cd),VC_FM_X(0x2c8),VC_FM_X(0x2c4),VC_FM_X(0x2bf),VC_FM_X(0x2ba),
    VC_FM_X(0x2b5),VC_FM_X(0x2b1),VC_FM_X(0x2ac),VC_FM_X(0x2a8),VC_FM_X(0x2a3),VC_FM_X(0x29e),VC_FM_X(0x29a),VC_FM_X(0x295),
    VC_FM_X(0x291),VC_FM_X(0x28c),VC_FM_X(0x288),VC_FM_X(0x283),VC_FM_X(0x27f),VC_FM_X(0x27a),VC_FM_X(0x276),VC_FM_X(0x271),
    VC_FM_X(0x26d),VC_FM_X(0x268),VC_FM_X(0x264),VC_FM_X(0x25f),VC_FM_X(0x25b),VC_FM_X(0x257),VC_FM_X(0x252),VC_FM_X(0x24e),
    VC_FM_X(0x249),VC_FM_X(0x245),VC_FM_X(0x241),VC_FM_X(0x23c),VC_FM_X(0x238),VC_FM_X(0x234),VC_FM_X(0x230),VC_FM_X(0x22b),
    VC_FM_X(0x227),VC_FM_X(0x223),VC_FM_X(0x21e),VC_FM_X(0x21a),VC_FM_X(0x216),VC_FM_X(0x212),VC_FM_X(0x20e),VC_FM_X(0x209),
    VC_FM_X(0x205),VC_FM_X(0x201),VC_FM_X(0x1fd),VC_FM_X(0x1f9),VC_FM_X(0x1f5),VC_FM_X(0x1f0),VC_FM_X(0x1ec),VC_FM_X(0x1e8),
    VC_FM_X(0x1e4),VC_FM_X(0x1e0),VC_FM_X(0x1dc),VC_FM_X(0x1d8),VC_FM_X(0x1d4),VC_FM_X(0x1d0),VC_FM_X(0x1cc),VC_FM_X(0x1c8),
    VC_FM_X(0x1c4),VC_FM_X(0x1c0),VC_FM_X(0x1bc),VC_FM_X(0x1b8),VC_FM_X(0x1b4),VC_FM_X(0x1b0),VC_FM_X(0x1ac),VC_FM_X(0x1a8),
    VC_FM_X(0x1a4),VC_FM_X(0x1a0),VC_FM_X(0x19c),VC_FM_X(0x199),VC_FM_X(0x195),VC_FM_X(0x191),VC_FM_X(0x18d),VC_FM_X(0x189),
    VC_FM_X(0x185),VC_FM_X(0x181),VC_FM_X(0x17e),VC_FM_X(0x17a),VC_FM_X(0x176),VC_FM_X(0x172),VC_FM_X(0x16f),VC_FM_X(0x16b),
    VC_FM_X(0x167),VC_FM_X(0x163),VC_FM_X(0x160),VC_FM_X(0x15c),VC_FM_X(0x158),VC_FM_X(0x154),VC_FM_X(0x151),VC_FM_X(0x14d),
    VC_FM_X(0x149),VC_FM_X(0x146),VC_FM_X(0x142),VC_FM_X(0x13e),VC_FM_X(0x13b),VC_FM_X(0x137),VC_FM_X(0x134),VC_FM_X(0x130),
    VC_FM_X(0x12c),VC_FM_X(0x129),VC_FM_X(0x125),VC_FM_X(0x122),VC_FM_X(0x11e),VC_FM_X(0x11b),VC_FM_X(0x117),VC_FM_X(0x114),
    VC_FM_X(0x110),VC_FM_X(0x10c),VC_FM_X(0x109),VC_FM_X(0x106),VC_FM_X(0x102),VC_FM_X(0x0ff),VC_FM_X(0x0fb),VC_FM_X(0x0f8),
    VC_FM_X(0x0f4),VC_FM_X(0x0f1),VC_FM_X(0x0ed),VC_FM_X(0x0ea),VC_FM_X(0x0e7),VC_FM_X(0x0e3),VC_FM_X(0x0e0),VC_FM_X(0x0dc),
    VC_FM_X(0x0d9),VC_FM_X(0x0d6),VC_FM_X(0x0d2),VC_FM_X(0x0cf),VC_FM_X(0x0cc),VC_FM_X(0x0c8),VC_FM_X(0x0c5),VC_FM_X(0x0c2),
    VC_FM_X(0x0be),VC_FM_X(0x0bb),VC_FM_X(0x0b8),VC_FM_X(0x0b5),VC_FM_X(0x0b1),VC_FM_X(0x0ae),VC_FM_X(0x0ab),VC_FM_X(0x0a8),
    VC_FM_X(0x0a4),VC_FM_X(0x0a1),VC_FM_X(0x09e),VC_FM_X(0x09b),VC_FM_X(0x098),VC_FM_X(0x094),VC_FM_X(0x091),VC_FM_X(0x08e),
    VC_FM_X(0x08b),VC_FM_X(0x088),VC_FM_X(0x085),VC_FM_X(0x082),VC_FM_X(0x07e),VC_FM_X(0x07b),VC_FM_X(0x078),VC_FM_X(0x075),
    VC_FM_X(0x072),VC_FM_X(0x06f),VC_FM_X(0x06c),VC_FM_X(0x069),VC_FM_X(0x066),VC_FM_X(0x063),VC_FM_X(0x060),VC_FM_X(0x05d),
    VC_FM_X(0x05a),VC_FM_X(0x057),VC_FM_X(0x054),VC_FM_X(0x051),VC_FM_X(0x04e),VC_FM_X(0x04b),VC_FM_X(0x048),VC_FM_X(0x045),
    VC_FM_X(0x042),VC_FM_X(0x03f),VC_FM_X(0x03c),VC_FM_X(0x039),VC_FM_X(0x036),VC_FM_X(0x033),VC_FM_X(0x030),VC_FM_X(0x02d),
    VC_FM_X(0x02a),VC_FM_X(0x028),VC_FM_X(0x025),VC_FM_X(0x022),VC_FM_X(0x01f),VC_FM_X(0x01c),VC_FM_X(0x019),VC_FM_X(0x016),
    VC_FM_X(0x014),VC_FM_X(0x011),VC_FM_X(0x00e),VC_FM_X(0x00b),VC_FM_X(0x008),VC_FM_X(0x006),VC_FM_X(0x003),VC_FM_X(0x000)
};
#undef VC_FM_X

constexpr u32 FM_OUTPUT_PEAK = FM_POWER_TABLE[0];      //< 8168: one operator at full level

/// 5.8 log attenuation to a 13-bit linear volume (YM2612 exponent stage)
constexpr u32 fmAttenuationToVolume(u32 attenuation)
{
    const u32 shift = attenuation >> 8;
    return shift >= 16 ? 0 : static_cast<u32>(FM_POWER_TABLE[attenuation & 0xFF]) >> shift;
}

// envelope increments: 6-bit rate x 3-bit step index -> 4-bit increment (YM2612)
constexpr std::array<u32, 64> FM_INCREMENT_TABLE = {
    0x00000000, 0x00000000, 0x10101010, 0x10101010,
    0x10101010, 0x10101010, 0x11101110, 0x11101110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x11111111, 0x21112111, 0x21212121, 0x22212221,
    0x22222222, 0x42224222, 0x42424242, 0x44424442,
    0x44444444, 0x84448444, 0x84848484, 0x88848884,
    0x88888888, 0x88888888, 0x88888888, 0x88888888
};

constexpr u32 fmAttenuationIncrement(u32 rate, u32 index)
{
    return (FM_INCREMENT_TABLE[rate] >> (4 * index)) & 0xF;
}

// detune in YM phase-step units, by 5-bit key code and DT bits 0-1 (DT bit 2 = negative)
constexpr std::array<std::array<u8, 4>, 32> FM_DETUNE_TABLE = {{
    { 0,  0,  1,  2 },  { 0,  0,  1,  2 },  { 0,  0,  1,  2 },  { 0,  0,  1,  2 },
    { 0,  1,  2,  2 },  { 0,  1,  2,  3 },  { 0,  1,  2,  3 },  { 0,  1,  2,  3 },
    { 0,  1,  2,  4 },  { 0,  1,  3,  4 },  { 0,  1,  3,  4 },  { 0,  1,  3,  5 },
    { 0,  2,  4,  5 },  { 0,  2,  4,  6 },  { 0,  2,  4,  6 },  { 0,  2,  5,  7 },
    { 0,  2,  5,  8 },  { 0,  3,  6,  8 },  { 0,  3,  6,  9 },  { 0,  3,  7, 10 },
    { 0,  4,  8, 11 },  { 0,  4,  8, 12 },  { 0,  4,  9, 13 },  { 0,  5, 10, 14 },
    { 0,  5, 11, 16 },  { 0,  6, 12, 17 },  { 0,  6, 13, 19 },  { 0,  7, 14, 20 },
    { 0,  8, 16, 22 },  { 0,  8, 16, 22 },  { 0,  8, 16, 22 },  { 0,  8, 16, 22 }
}};

constexpr i32 fmDetune(u32 detune, u32 keycode)
{
    const i32 value = FM_DETUNE_TABLE[keycode][detune & 3];
    return (detune & 4) ? -value : value;
}

// LFO vibrato: 2 shifts applied to the top 7 F-number bits, by PMS and |raw PM| (YM2612, as Nuked)
constexpr std::array<std::array<u8, 8>, 8> FM_PM_SHIFTS = {{
    { 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77 },
    { 0x77, 0x77, 0x77, 0x77, 0x72, 0x72, 0x72, 0x72 },
    { 0x77, 0x77, 0x77, 0x72, 0x72, 0x72, 0x17, 0x17 },
    { 0x77, 0x77, 0x72, 0x72, 0x17, 0x17, 0x12, 0x12 },
    { 0x77, 0x77, 0x72, 0x17, 0x17, 0x17, 0x12, 0x07 },
    { 0x77, 0x77, 0x17, 0x12, 0x07, 0x07, 0x02, 0x01 },
    { 0x77, 0x77, 0x17, 0x12, 0x07, 0x07, 0x02, 0x01 },
    { 0x77, 0x77, 0x17, 0x12, 0x07, 0x07, 0x02, 0x01 }
}};

/// F-number change (in units of F-number x 2) for the top 7 F-number bits, PMS and the raw LFO PM
constexpr i32 fmPmAdjustment(u32 fnum_bits, u32 pms, i32 raw_pm)
{
    const u32 abs_pm = static_cast<u32>(raw_pm < 0 ? -raw_pm : raw_pm);
    const u32 shifts = FM_PM_SHIFTS[pms][abs_pm & 7];
    i32 adjust = static_cast<i32>((fnum_bits >> (shifts & 0xF)) + (fnum_bits >> (shifts >> 4)));
    if (pms > 5) {
        adjust <<= pms - 5;
    }
    adjust >>= 2;
    return raw_pm < 0 ? -adjust : adjust;
}

// LFO divider by speed 0-7 (the 8 YM2612 frequencies)
constexpr std::array<u8, 8> FM_LFO_MAX_COUNT = { 109, 78, 72, 68, 63, 45, 9, 6 };

//----- waveforms (10 3.7): 1,024 entries of 4.8 log attenuation, bit 15 = negative

namespace fm_detail {

// smallest attenuation whose volume is nearest to num / den (the exponent table is non-increasing)
constexpr u16 attenuationFor(u32 num, u32 den)
{
    u32 low = 0;
    u32 high = 0xFFF;
    while (low < high) {
        const u32 mid = (low + high) / 2;
        if (fmAttenuationToVolume(mid) * den <= num) {
            high = mid;
        } else {
            low = mid + 1;
        }
    }
    // low = first attenuation at or below the target; the one before may be nearer
    if (low > 0) {
        const u64 below = static_cast<u64>(num) - static_cast<u64>(fmAttenuationToVolume(low)) * den;
        const u64 above = static_cast<u64>(fmAttenuationToVolume(low - 1)) * den - num;
        if (above <= below) {
            return static_cast<u16>(low - 1);
        }
    }
    return static_cast<u16>(low);
}

constexpr std::array<std::array<u16, FM_WAVE_LENGTH>, 4> makeWaveforms()
{
    std::array<std::array<u16, FM_WAVE_LENGTH>, 4> w{};
    for (u32 i = 0; i < FM_WAVE_LENGTH; i++) {
        const u16 sign = (i & 0x200) ? FM_SIGN_BIT : 0;
        // 0 sine: the YM2612 quarter table, mirrored by bit 8, negated by bit 9
        const u32 quarter = (i & 0x100) ? (~i & 0xFF) : (i & 0xFF);
        w[0][i] = static_cast<u16>(FM_SIN_TABLE[quarter] | sign);
        // 1 square: full level
        w[1][i] = sign;
        // 2 triangle: |value| = (2j + 1) / 512 on each quarter, mirrored like the sine
        w[2][i] = static_cast<u16>(attenuationFor((2 * quarter + 1) * FM_OUTPUT_PEAK, 512) | sign);
        // 3 saw: rises from 0 to +1 on the first half, from -1 to 0 on the second
        const u32 saw = (i < 512) ? 2 * i + 1 : 2048 - (2 * i + 1);
        w[3][i] = static_cast<u16>(attenuationFor(saw * FM_OUTPUT_PEAK, 1024) | sign);
    }
    return w;
}

} // namespace fm_detail

constexpr std::array<std::array<u16, FM_WAVE_LENGTH>, 4> FM_WAVEFORMS = fm_detail::makeWaveforms();

//----- algorithms (10 3.7): operators 1-4 as in the picture, index 0 = operator 1

struct FmAlgorithm
{
    std::array<u8, 4> modulators;   //< bit k = operator k + 1 modulates this operator
    u8 carriers;                    //< bit k = operator k + 1 goes to the output
};

constexpr u8 OP1 = 1, OP2 = 2, OP3 = 4, OP4 = 8;

constexpr std::array<FmAlgorithm, 13> FM_ALGORITHMS = {{
    { { OP2, OP3, OP4, 0 }, OP1 },                      //  0: 4->3->2->1->out
    { { OP2, OP3 | OP4, 0, 0 }, OP1 },                  //  1: 3->2, 4->2, 2->1->out
    { { OP2 | OP4, OP3, 0, 0 }, OP1 },                  //  2: 3->2->1, 4->1
    { { OP2 | OP3, 0, OP4, 0 }, OP1 },                  //  3: 4->3->1, 2->1
    { { 0, OP3, OP4, 0 }, OP1 | OP2 },                  //  4: 4->3->2; 1, 2 out
    { { OP3, OP3, OP4, 0 }, OP1 | OP2 },                //  5: 4->3, 3->1, 3->2; 1, 2 out
    { { OP2, 0, OP4, 0 }, OP1 | OP3 },                  //  6: 2->1, 4->3; 1, 3 out
    { { 0, OP3 | OP4, 0, 0 }, OP1 | OP2 },              //  7: 3->2, 4->2; 1, 2 out
    { { OP2 | OP3 | OP4, 0, 0, 0 }, OP1 },              //  8: 2, 3, 4->1
    { { 0, 0, OP4, 0 }, OP1 | OP2 | OP3 },              //  9: 4->3; 1, 2, 3 out
    { { OP4, OP4, OP4, 0 }, OP1 | OP2 | OP3 },          // 10: 4->1, 4->2, 4->3; 1, 2, 3 out
    { { OP2 | OP3, OP4, OP4, 0 }, OP1 },                // 11: 4->2, 4->3, 2->1, 3->1
    { { 0, 0, 0, 0 }, OP1 | OP2 | OP3 | OP4 },          // 12: no modulation, all out
}};

} // namespace vc
