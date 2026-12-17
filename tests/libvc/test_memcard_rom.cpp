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
 * @brief	Tests - Memory card in the boot ROM: Card RAM, boot hook, syscalls (13 3.11-3.15)
 */

#include <catch2/catch_all.hpp>
#include <string>
#include <vector>

#include "cartridge_builder.h"
#include "memcard_rom.h"

using namespace mc;

namespace
{

constexpr u64 GAME_ID = 0x1111'2222'3333'4444ull;
constexpr u64 MCRD_1 = 0x5555'6666'7777'8888ull;
constexpr u64 MCRD_2 = 0x9999'AAAA'BBBB'CCCCull;

u64 read64(const vc::Memory& mem, u32 addr)
{
    return static_cast<u64>(mem.read32(addr)) | (static_cast<u64>(mem.read32(addr + 4)) << 32);
}

std::vector<u8> ids(u32 count, u64 first)
{
    std::vector<u8> d;
    for (u32 i = 0; i < count; ++i) {
        for (u32 b = 0; b < 8; ++b) {
            d.push_back(static_cast<u8>((first + i) >> (8 * b)));
        }
    }
    return d;
}

// the sections of memcard.rscv: the chunk file of n32asm is length, "RSCV", the sections, CRC
std::vector<u8> memcardSections()
{
    auto file = bootFile("memcard.rscv");
    REQUIRE(file.size() > 12);
    const u32 length = test::get32(file, 0);
    REQUIRE(file.size() == 12 + test::align4(length));
    return std::vector<u8>(file.begin() + 8, file.begin() + 8 + length);
}

// the memcard test game with the given ID and MCRD content (no MCRD chunk when `mcrd` is empty)
std::vector<u8> memcardCart(u64 id, const std::vector<u8>& mcrd)
{
    test::CartBuilder b;
    b.setRscv(memcardSections());
    b.setEntry(0x01A0'0000);
    b.setGameId(id);
    if (!mcrd.empty()) {
        b.chunks.push_back({ "MCRD", mcrd, 0 });
    }
    return b.build();
}

bool romBuilt()
{
    return !romImage().empty() && !bootFile("memcard.n32").empty();
}

} // namespace


TEST_CASE("mc_boot_init: game ID and MCRD from the cartridge", "[memcard][rom]")
{
    if (!romBuilt()) {
        SKIP("boot ROM or boot test games not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"));
    const auto& mem = r.c.getMemory();
    REQUIRE(read64(mem, CR_GAME + GS_ID) == GAME_ID);
    REQUIRE(mem.read32(CR_GAME + GS_MCRD_COUNT) == 2);
    REQUIRE(read64(mem, CR_GAME + GS_MCRD) == MCRD_1);
    REQUIRE(read64(mem, CR_GAME + GS_MCRD + 8) == MCRD_2);
    REQUIRE(mem.read32(CR_GAME + GS_INIT) == 1);
    REQUIRE(mem.read32(CR_CARD + CS_MOUNTED) == 0);
    REQUIRE(mem.read32(CR_MUTEX) == 0);
    for (u32 off = 0; off < 256; off += 4) {
        REQUIRE(mem.read32(CR_HANDLES + off) == 0);
    }
}

TEST_CASE("mc_boot_init: no ID, no MCRD, malformed MCRD", "[memcard][rom]")
{
    if (!romBuilt() || bootFile("memcard.rscv").empty()) {
        SKIP("boot ROM or boot test games not built");
    }

    SECTION("no game ID, no MCRD") {
        McRom r;
        r.boot(memcardCart(0, {}));
        const auto& mem = r.c.getMemory();
        REQUIRE(read64(mem, CR_GAME + GS_ID) == 0);
        REQUIRE(mem.read32(CR_GAME + GS_MCRD_COUNT) == 0);
        REQUIRE(mem.read32(CR_GAME + GS_INIT) == 1);
    }

    SECTION("MCRD of 12 bytes is not a multiple of 8") {
        McRom r;
        r.boot(memcardCart(GAME_ID, std::vector<u8>(12, 0x11)));
        const auto& mem = r.c.getMemory();
        REQUIRE(read64(mem, CR_GAME + GS_ID) == GAME_ID);
        REQUIRE(mem.read32(CR_GAME + GS_MCRD_COUNT) == 0);
        REQUIRE(mem.read32(CR_GAME + GS_INIT) == 1);
    }

    SECTION("MCRD of 17 IDs is too long") {
        McRom r;
        r.boot(memcardCart(GAME_ID, ids(17, 0x100)));
        const auto& mem = r.c.getMemory();
        REQUIRE(mem.read32(CR_GAME + GS_MCRD_COUNT) == 0);
        REQUIRE(mem.read32(CR_GAME + GS_INIT) == 1);
    }

    SECTION("MCRD of 16 IDs") {
        McRom r;
        r.boot(memcardCart(GAME_ID, ids(16, 0x100)));
        const auto& mem = r.c.getMemory();
        REQUIRE(mem.read32(CR_GAME + GS_MCRD_COUNT) == 16);
        REQUIRE(read64(mem, CR_GAME + GS_MCRD) == 0x100);
        REQUIRE(read64(mem, CR_GAME + GS_MCRD + 15 * 8) == 0x10F);
    }
}

TEST_CASE("boot without a game does not touch Card RAM", "[memcard][rom]")
{
    if (romImage().empty()) {
        SKIP("boot ROM not built");
    }

    auto rom = romImage();
    vc::Console c;
    REQUIRE(c.initialize());
    REQUIRE(c.loadROM(rom.data(), rom.size()));
    c.reset();
    c.resume();
    for (int frame = 0; frame < 20; ++frame) {
        c.runFrame();
    }
    REQUIRE(c.getMemory().read32(vc::ROMRAM_STATE + RS_BOOT_STATE) != BOOT_RUNNING);
    REQUIRE(c.getMemory().read32(CR_GAME + GS_INIT) == 0);
}

TEST_CASE("n32card helpers: makeCard and checkCard", "[memcard][rom]")
{
    if (!n32cardAvailable()) {
        SKIP("n32card not built");
    }

    auto img = makeCard(16, { { GAME_ID, "SAVE1", 1, std::vector<u8>(5000, 0x42) } });
    REQUIRE(img.size() == 16u * 1024 * 1024);
    std::string out;
    REQUIRE(checkCard(img, &out) == 0);
    auto back = exportFile(img, GAME_ID, "SAVE1");
    REQUIRE(back.has_value());
    REQUIRE(*back == std::vector<u8>(5000, 0x42));
}
