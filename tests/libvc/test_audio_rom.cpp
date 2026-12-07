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
 * @brief	Tests - audio test ROM: the sound-effect voices over the music (10)
 */

#include <catch2/catch_all.hpp>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "console.h"
#include "core/memory.h"
#include "core/constants.h"
#include "cartridge_builder.h"

using namespace vc;

namespace
{

// the effect voices of the ROM: FM 5 and 6, sample 20 to 22 (FM 7 is the keys 1-8)
constexpr u32 FM_LASER = 5;
constexpr u32 FM_COIN = 6;
constexpr u32 S_BOOM = 20;
constexpr u32 S_ENGINE = 21;
constexpr u32 S_PAN = 22;

std::vector<u8> readFile(const char* path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return {};
    }
    return std::vector<u8>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

std::vector<u8> readAudioRom()
{
#ifdef VC_AUDIO_ROM_PATH
    return readFile(VC_AUDIO_ROM_PATH);
#else
    return {};
#endif
}

// a cartridge with one ATRK asset: the 8-byte asset header, then the N32T track
std::vector<u8> musicCartridge()
{
    std::vector<u8> asset(8, 0);
    const std::vector<u8> track = readFile(VC_MOD_EFFECTS_PATH);
    REQUIRE( !track.empty() );
    asset.insert(asset.end(), track.begin(), track.end());
    test::CartBuilder b;
    b.chunks.push_back({ "ATRK", asset, 0 });
    return b.build();
}

u32 reg(Console& c, u32 offset)
{
    u32 value = 0;
    REQUIRE( c.getAudio().readRegister(offset, 4, value) );
    return value;
}

u32 voiceReg(Console& c, u32 v, u32 offset)
{
    return reg(c, AUDIO_VOICE_BASE + v * AUDIO_VOICE_SIZE + offset);
}

std::string magic(Console& c, u32 offset)
{
    std::string s;
    for (u32 i = 0; i < 4; ++i) {
        s.push_back(static_cast<char>(c.getMemory().read8(MMAP_AUDIO_RAM + offset + i)));
    }
    return s;
}

void frames(Console& c, int n)
{
    for (int i = 0; i < n; ++i) {
        c.runFrame();
    }
}

} // namespace


TEST_CASE("Audio test ROM: sound-effect voices", "[rom][audio]") {
    const auto rom = readAudioRom();
    if (rom.empty()) {
        SKIP("audio test ROM not built (audio_rom target unavailable)");
    }
    Console c;
    REQUIRE( c.initialize() );
    REQUIRE( c.loadROM(rom.data(), rom.size()) );
    const auto cart = musicCartridge();
    REQUIRE( c.loadCartridge(cart.data(), cart.size()) );
    c.reset();
    c.resume();
    c.getInput().setKeyboardConnected(true);
    frames(c, 10);
    REQUIRE( c.getState() == ConsoleState::Running );
    const u32 play_voices = reg(c, AUDIO_PLAYER_BASE + PLAY_VOICES);
    REQUIRE( play_voices != 0 );                                   // the music plays

    SECTION("claims its effect voices and loads the effects") {
        REQUIRE( reg(c, AUDIO_ERROR) == 0 );
        for (u32 v : { FM_LASER, FM_COIN, 7u, S_BOOM, S_ENGINE, S_PAN }) {
            INFO("voice " << v);
            REQUIRE( ((voiceReg(c, v, VOICE_STATUS) >> 8) & 3) == 1 );  // owner: program
        }
        for (u32 at : { 0xF0100u, 0xF0200u, 0xF0300u, 0xF0400u }) {
            REQUIRE( magic(c, at) == "N32F" );
        }
        for (u32 at : { 0xF1000u, 0xF4000u, 0xF5000u }) {
            REQUIRE( magic(c, at) == "N32S" );
        }
        REQUIRE( (play_voices & 0x0070'00E0) == 0 );               // never the music's voices
    }
}
