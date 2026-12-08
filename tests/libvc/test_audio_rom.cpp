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
#include <algorithm>
#include <iterator>
#include <string>
#include <vector>

#include "console.h"
#include "core/memory/memory.h"
#include "core/constants.h"
#include "cartridge_builder.h"
#include "audio_track_builder.h"

using namespace vc;

namespace
{

// the effect voices of the ROM: FM 5 and 6, sample 20 to 22 (FM 7 is the keys 1-8)
constexpr u32 FM_LASER = 5;
constexpr u32 FM_COIN = 6;
constexpr u32 S_BOOM = 20;
constexpr u32 S_ENGINE = 21;
constexpr u32 S_PAN = 22;

// HID usage ids of the keys
constexpr u32 HID_Q = 20;
constexpr u32 HID_W = 26;
constexpr u32 HID_T = 23;
constexpr u32 HID_Y = 28;
constexpr u32 HID_J = 13;
constexpr u32 HID_U = 24;
constexpr u32 HID_I = 12;
constexpr u32 HID_SPACE = 44;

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
std::vector<u8> musicCartridge(std::vector<u8> track = readFile(VC_MOD_EFFECTS_PATH))
{
    std::vector<u8> asset(8, 0);
    REQUIRE( !track.empty() );
    asset.insert(asset.end(), track.begin(), track.end());
    ::test::CartBuilder b;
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

bool sounding(Console& c, u32 v)
{
    return (voiceReg(c, v, VOICE_STATUS) & 1) != 0;
}

i32 macroPitch(Console& c, u32 v)
{
    return c.getAudio().voiceMacros(v).output().pitch128;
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

void hold(Console& c, u32 key, bool held)
{
    c.getInput().setKeyHeld(key, held);
}

// press for `held` frames, then release
void press(Console& c, u32 key, int held)
{
    hold(c, key, true);
    frames(c, held);
    hold(c, key, false);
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

    // the program sees a key one frame after it is latched; a macro steps every 960 samples (1.2 frames)

    SECTION("Q: coin, arpeggio 0 -> +7 -> +12 on FM 6") {
        hold(c, HID_Q, true);
        frames(c, 2);
        hold(c, HID_Q, false);
        REQUIRE( sounding(c, FM_COIN) );
        bool seen7 = false;
        for (int i = 0; i < 15; ++i) {
            seen7 = seen7 || macroPitch(c, FM_COIN) == 7 * 128;
            frames(c, 1);
        }
        REQUIRE( seen7 );
        REQUIRE( macroPitch(c, FM_COIN) == 12 * 128 );           // the last value holds
    }

    SECTION("Q pressed again while it sounds: the coin starts again") {
        press(c, HID_Q, 2);
        frames(c, 15);
        REQUIRE( macroPitch(c, FM_COIN) == 12 * 128 );
        press(c, HID_Q, 2);
        REQUIRE( macroPitch(c, FM_COIN) < 12 * 128 );            // the arpeggio from its start
        REQUIRE( reg(c, AUDIO_ERROR) == 0 );
    }

    SECTION("W: laser, the pitch macro dives 24 semitones on FM 5") {
        press(c, HID_W, 2);
        REQUIRE( sounding(c, FM_LASER) );
        i32 last = macroPitch(c, FM_LASER);
        int falls = 0;
        for (int i = 0; i < 25; ++i) {
            frames(c, 1);
            const i32 now = macroPitch(c, FM_LASER);
            REQUIRE( now <= last );
            falls += now < last ? 1 : 0;
            last = now;
        }
        REQUIRE( falls >= 10 );
        REQUIRE( last == -24 * 128 );
    }

    SECTION("T: explosion sounds while held, fades out after the key off") {
        hold(c, HID_T, true);
        frames(c, 20);
        REQUIRE( sounding(c, S_BOOM) );                         // the loop holds it
        hold(c, HID_T, false);
        frames(c, 3);
        REQUIRE( sounding(c, S_BOOM) );                         // the release part runs
        frames(c, 40);
        REQUIRE_FALSE( sounding(c, S_BOOM) );                   // ends on volume 0: stopped
    }

    SECTION("Y: engine sounds while held, stops at the key off") {
        hold(c, HID_Y, true);
        frames(c, 20);
        REQUIRE( sounding(c, S_ENGINE) );
        hold(c, HID_Y, false);
        frames(c, 3);
        REQUIRE_FALSE( sounding(c, S_ENGINE) );                 // no volume macro: the key off cuts
    }

    SECTION("Q and T together: both sound") {
        hold(c, HID_Q, true);
        hold(c, HID_T, true);
        frames(c, 3);
        REQUIRE( sounding(c, FM_COIN) );
        REQUIRE( sounding(c, S_BOOM) );
        hold(c, HID_Q, false);
        hold(c, HID_T, false);
    }

    SECTION("J: jump, the code slides the note of FM 6 up for 14 frames, then a key off") {
        press(c, HID_J, 2);
        REQUIRE( sounding(c, FM_COIN) );
        u32 last = voiceReg(c, FM_COIN, VOICE_NOTE) >> 16;
        int rises = 0;
        for (int i = 0; i < 20; ++i) {
            frames(c, 1);
            const u32 fine = voiceReg(c, FM_COIN, VOICE_NOTE) >> 16;
            REQUIRE( fine >= last );
            rises += fine > last ? 1 : 0;
            last = fine;
        }
        REQUIRE( rises >= 13 );
        REQUIRE( last >= 14 * 8 );                              // 8/128 semitone per frame
        frames(c, 60);
        REQUIRE_FALSE( sounding(c, FM_COIN) );                  // released and faded
    }

    SECTION("U: pan sweep, the sound goes from the left to the right") {
        press(c, HID_SPACE, 2);                                 // the music paused: only the sweep
        frames(c, 2);
        press(c, HID_U, 2);
        REQUIRE( sounding(c, S_PAN) );
        std::vector<i16> buf(2 * 4096);
        auto balance = [&](int n) {                             // right energy / left energy over n frames
            while (c.getAudio().takeSamples(buf.data(), 4096) != 0) {
            }                                                   // drop what came before
            double l = 0, r = 0;
            for (int i = 0; i < n; ++i) {
                c.runFrame();
                const size_t k = c.getAudio().takeSamples(buf.data(), 4096);
                for (size_t j = 0; j < k; ++j) {
                    l += double(buf[2 * j]) * buf[2 * j];
                    r += double(buf[2 * j + 1]) * buf[2 * j + 1];
                }
            }
            return (r + 1) / (l + 1);
        };
        const double start = balance(8);
        frames(c, 44);
        const double end = balance(8);
        REQUIRE( start < 0.25 );
        REQUIRE( end > 4.0 );
        frames(c, 20);
        REQUIRE_FALSE( sounding(c, S_PAN) );                    // keyed off at the end of the sweep
        press(c, HID_SPACE, 2);                                 // the music again
    }

    SECTION("I: wah, VOICE_SET sweeps the modulator of FM 5 while held") {
        press(c, HID_SPACE, 2);                                 // the music paused: only the wah
        hold(c, HID_I, true);
        frames(c, 3);
        REQUIRE( sounding(c, FM_LASER) );
        // the brightness (sign changes per frame) follows the TL of the modulator, 0 <-> 60 by 2 a frame
        std::vector<i16> buf(2 * 4096);
        int lo = 1 << 30, hi = 0;
        for (int i = 0; i < 60; ++i) {
            while (c.getAudio().takeSamples(buf.data(), 4096) != 0) {
            }
            c.runFrame();
            const size_t k = c.getAudio().takeSamples(buf.data(), 4096);
            int changes = 0;
            for (size_t j = 1; j < k; ++j) {
                changes += (buf[2 * j] < 0) != (buf[2 * j - 2] < 0) ? 1 : 0;
            }
            lo = std::min(lo, changes);
            hi = std::max(hi, changes);
        }
        REQUIRE( hi >= lo + 4 );
        hold(c, HID_I, false);
        frames(c, 60);
        REQUIRE_FALSE( sounding(c, FM_LASER) );
        press(c, HID_SPACE, 2);
    }

    SECTION("J released at once, U pressed twice: nothing stuck") {
        press(c, HID_J, 1);
        press(c, HID_U, 2);
        REQUIRE( sounding(c, FM_COIN) );
        REQUIRE( sounding(c, S_PAN) );
        frames(c, 10);
        press(c, HID_U, 2);
        frames(c, 140);
        REQUIRE_FALSE( sounding(c, FM_COIN) );
        REQUIRE_FALSE( sounding(c, S_PAN) );
    }

    SECTION("I held, W pressed, I released: the laser keeps FM 5") {
        hold(c, HID_I, true);
        frames(c, 4);
        press(c, HID_W, 2);
        hold(c, HID_I, false);
        frames(c, 2);
        REQUIRE( sounding(c, FM_LASER) );
        REQUIRE( ((voiceReg(c, FM_LASER, VOICE_STATUS) >> 16) & 3) != 3 );  // not in release: the wah left it
        REQUIRE( voiceReg(c, FM_LASER, VOICE_NOTE) == 84 );         // the laser's note
    }

    SECTION("J sliding, Q pressed: the coin takes FM 6, the slide stops") {
        press(c, HID_J, 2);
        frames(c, 3);
        REQUIRE( (voiceReg(c, FM_COIN, VOICE_NOTE) >> 16) > 0 );   // sliding
        press(c, HID_Q, 2);
        frames(c, 15);
        REQUIRE( voiceReg(c, FM_COIN, VOICE_NOTE) == 72 );          // the coin's note, fine tune 0
        REQUIRE( sounding(c, FM_COIN) );
    }

    SECTION("Q and W together: both FM effects sound") {
        hold(c, HID_Q, true);
        hold(c, HID_W, true);
        frames(c, 3);
        REQUIRE( sounding(c, FM_COIN) );
        REQUIRE( sounding(c, FM_LASER) );
        hold(c, HID_Q, false);
        hold(c, HID_W, false);
    }

    // in every section: no error, and the music kept its voices
    frames(c, 2);
    REQUIRE( reg(c, AUDIO_ERROR) == 0 );
    const u32 voices = reg(c, AUDIO_PLAYER_BASE + PLAY_VOICES);
    REQUIRE( (voices & 0x0070'00E0) == 0 );
    if ((reg(c, AUDIO_PLAYER_BASE + PLAY_STATUS) & 3) == 1) {       // still playing (the track is short)
        REQUIRE( voices == play_voices );
    }
}

TEST_CASE("Audio test ROM: a 16-channel track takes the sample-effect voices", "[rom][audio]") {
    const auto rom = readAudioRom();
    if (rom.empty()) {
        SKIP("audio test ROM not built (audio_rom target unavailable)");
    }
    // 16 sample channels, each holding a looped note
    vc::test::TrackBuilder t;
    t.sample_channels = 16;
    vc::test::BuiltSample sample;
    sample.frames.assign(64, 40);
    sample.loop_length = 64;
    t.samples.push_back(sample);
    auto& rows = t.pattern(0, 64);
    for (u32 ch = 0; ch < 16; ++ch) {
        rows[0][ch] = vc::test::BuiltCell{ 49, 1 };
    }
    Console c;
    REQUIRE( c.initialize() );
    REQUIRE( c.loadROM(rom.data(), rom.size()) );
    const auto cart = musicCartridge(t.bytes());
    REQUIRE( c.loadCartridge(cart.data(), cart.size()) );
    c.reset();
    c.resume();
    c.getInput().setKeyboardConnected(true);
    frames(c, 10);
    REQUIRE( c.getState() == ConsoleState::Running );
    REQUIRE( (reg(c, AUDIO_PLAYER_BASE + PLAY_STATUS) & 3) == 1 );     // playing
    REQUIRE( reg(c, AUDIO_PLAYER_BASE + PLAY_VOICES) == 0x00FF'FF00 ); // every sample voice
    REQUIRE( (reg(c, AUDIO_CLAIM) & 0x00FF'FF00) == 0 );               // the ROM gave its samples up
    REQUIRE( (reg(c, AUDIO_CLAIM) & 0xE0) == 0xE0 );                    // it keeps FM 5-7

    // the sample effects do nothing; the FM ones still play
    press(c, HID_T, 2);
    press(c, HID_Y, 2);
    press(c, HID_U, 2);
    press(c, HID_Q, 2);
    REQUIRE( sounding(c, FM_COIN) );
    REQUIRE( reg(c, AUDIO_ERROR) == 0 );
    REQUIRE( reg(c, AUDIO_PLAYER_BASE + PLAY_VOICES) == 0x00FF'FF00 );
}
