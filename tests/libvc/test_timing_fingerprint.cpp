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
 * @brief	Tests - timing fingerprint of the test programs (hidden, no assertion)
 *
 * Prints one line per program: name, total cycles, CRC-32 of the whole RAM,
 * audio sample count and CRC-32 of the audio output (the mixed stereo samples
 * taken after every frame) after 600 frames. Run before and after a timing refactor,
 * the outputs must be identical.
 */

#include <catch2/catch_all.hpp>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

#include "console.h"
#include "core/memory/memory.h"
#include "core/cpu/cpu.h"
#include "core/constants.h"
#include "core/crc32.h"
#include "cartridge_builder.h"

using namespace vc;

namespace
{

constexpr int FINGERPRINT_FRAMES = 600;

[[maybe_unused]] std::vector<u8> readFile(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return {};
    }
    return std::vector<u8>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// boots `rom` (with `cart` when not empty), runs the frames, prints the fingerprint line
// `start`: Start is pressed on pad 0 after 10 frames (skips the boot splash)
// `keyboard`: a keyboard is connected before the run
[[maybe_unused]] void fingerprint(const std::string& name, const std::vector<u8>& rom, const std::vector<u8>& cart,
                                  bool start, bool keyboard)
{
    if (rom.empty()) {
        std::printf("%s missing\n", name.c_str());
        return;
    }
    Console c;
    if (!c.initialize()) {
        std::printf("%s init-failed\n", name.c_str());
        return;
    }
    if (!cart.empty() && !c.loadCartridge(cart.data(), cart.size())) {
        std::printf("%s cart-failed\n", name.c_str());
        return;
    }
    if (!c.loadROM(rom.data(), rom.size())) {
        std::printf("%s rom-failed\n", name.c_str());
        return;
    }
    c.reset();
    c.resume();
    if (keyboard) {
        c.getInput().setKeyboardConnected(true);
    }
    std::vector<i16> buf(2 * 4096);                     // stereo frames
    u32 audio_crc = 0;
    for (int frame = 0; frame < FINGERPRINT_FRAMES; ++frame) {
        if (start && frame == 10) {
            c.getInput().setPadConnected(0, true, false);
            c.getInput().setPadState(0, PAD_START, 0, 0, 0);
        }
        c.runFrame();
        size_t n;
        while ((n = c.getAudio().takeSamples(buf.data(), 4096)) != 0) {
            audio_crc = crc32(std::span<const u8>(reinterpret_cast<const u8*>(buf.data()), n * 2 * sizeof(i16)),
                              audio_crc);
        }
    }
    auto ram = c.getMemory().memview<const u8>(0, MMAP_RAM_SIZE);
    std::printf("%s %llu %08X %llu %08X\n", name.c_str(),
                static_cast<unsigned long long>(c.getCPU().getTotalCycles()), crc32(ram),
                static_cast<unsigned long long>(c.getAudio().sampleCount()), audio_crc);
}

} // namespace


TEST_CASE("timing fingerprint", "[.][fingerprint]") {
#ifdef VC_ROMBIOS_PATH
    const auto bios = readFile(VC_ROMBIOS_PATH);
    fingerprint("rombios", bios, {}, false, false);
#ifdef VC_BOOT_GAMES_DIR
    for (const char* game : { "entry", "crash", "sys", "mpuc", "module", "modgame" }) {
        const auto cart = readFile(std::string(VC_BOOT_GAMES_DIR) + "/" + game + ".n32");
        if (cart.empty()) {
            std::printf("rombios+%s missing\n", game);
            continue;
        }
        fingerprint(std::string("rombios+") + game, bios, cart, true, false);
    }
#endif
#endif

#ifdef VC_AUDIO_ROM_PATH
    {
        // the ROM plays the music of a cartridge with one ATRK asset (as test_audio_rom.cpp)
        const auto track = readFile(VC_MOD_EFFECTS_PATH);
        std::vector<u8> asset(8, 0);
        asset.insert(asset.end(), track.begin(), track.end());
        ::test::CartBuilder b;
        b.chunks.push_back({ "ATRK", asset, 0 });
        fingerprint("audio_rom", readFile(VC_AUDIO_ROM_PATH), b.build(), false, true);
    }
#endif

#ifdef VC_INPUTS_ROM_PATH
    fingerprint("inputs_rom", readFile(VC_INPUTS_ROM_PATH), {}, false, true);
#endif
}
