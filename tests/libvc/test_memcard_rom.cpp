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
#include "core/constants.h"
#include "memcard_rom.h"
#include "rom_screen.h"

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

// the memcard test game with the given ID and MCRD content (no MCRD chunk when `mcrd` is empty,
// unless `emptyMcrd`: then a chunk of length 0)
std::vector<u8> memcardCart(u64 id, const std::vector<u8>& mcrd, bool emptyMcrd = false)
{
    test::CartBuilder b;
    b.setRscv(memcardSections());
    b.setEntry(0x01A0'0000);
    b.setGameId(id);
    if (!mcrd.empty() || emptyMcrd) {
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

    // Card RAM holds garbage at reset: the boot hook clears what must be 0
    McRom r;
    r.poisonCardRam = true;
    r.boot(bootFile("memcard.n32"));
    const auto& mem = r.c.getMemory();
    for (u32 off = 0; off < 4096; off += 4) {
        REQUIRE(mem.read32(CR_ZERO + off) == 0);
    }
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

    SECTION("MCRD of length 0 is no MCRD") {
        McRom r;
        r.boot(memcardCart(GAME_ID, {}, true));
        const auto& mem = r.c.getMemory();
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


//----- mc_info (13 3.12, 3.15)

namespace
{

constexpr u32 SYS_MC_INFO = 0x100;
constexpr u32 INFO_BUF = GAME_BUFFERS;
constexpr u32 INFO_BUF2 = GAME_BUFFERS + 0x100;
constexpr u32 MC_ERR_NO_CARD = 0xFFFF'FFFF;
constexpr u32 OWN_ID_LO = 0x3333'4444;

// serial of n32card: 5 base62 characters, 6 bits each, the first one on top
u32 packSerial(const std::string& s)
{
    const std::string digits = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    u32 v = 0;
    for (char ch : s) {
        v = (v << 6) | static_cast<u32>(digits.find(ch));
    }
    return v;
}

u32 crc32Of(const u8* p, size_t n)
{
    u32 c = 0xFFFF'FFFF;
    for (size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int b = 0; b < 8; ++b) {
            c = (c >> 1) ^ (0xEDB8'8320u & (0u - (c & 1)));
        }
    }
    return ~c;
}

void put32le(std::vector<u8>& v, size_t off, u32 value)
{
    for (u32 b = 0; b < 4; ++b) {
        v[off + b] = static_cast<u8>(value >> (8 * b));
    }
}

struct InfoFields
{
    u32 flags = 0;
    u32 serial = 0;
    u32 blocks = 0;
    u32 freeBytes = 0;
    u32 files = 0;
    u32 freeEntries = 0;
    std::string label;
};

std::vector<u8> expectedMcInfo(const InfoFields& f)
{
    std::vector<u8> v(64, 0);
    put32le(v, 0x00, f.flags);
    put32le(v, 0x04, f.serial);
    put32le(v, 0x08, f.blocks);
    put32le(v, 0x0C, f.freeBytes);
    put32le(v, 0x10, f.files);
    put32le(v, 0x14, f.freeEntries);
    for (size_t i = 0; i < f.label.size(); ++i) {
        v[0x18 + i] = static_cast<u8>(f.label[i]);
    }
    return v;
}

// the 64 bytes written by mc_info (the buffer starts full of 0xEE: every byte must be written)
std::vector<u8> callInfo(McRom& r, u32 buf = INFO_BUF, u32 mailbox = 0)
{
    r.writeBytes(buf, std::vector<u8>(64, 0xEE));
    REQUIRE(r.call(mailbox, SYS_MC_INFO, buf) == 0);
    REQUIRE(r.read32(CR_MUTEX) == 0);
    return r.readBytes(buf, 64);
}

std::vector<u8> cardWithFiles(int mib = 16)
{
    return makeCard(mib, { { GAME_ID, "SAVE1", 1, std::vector<u8>(1, 0x11) },
                           { GAME_ID, "SAVE2", 1, std::vector<u8>(5000, 0x22) },
                           { 0x0123'4567'89AB'CDEFull, "OTHER", 1, std::vector<u8>(10, 0x33) } });
}

InfoFields cardFields16()
{
    InfoFields f;
    f.flags = 3;
    f.serial = packSerial("AB12z");
    f.blocks = 4096;
    f.freeBytes = (4077 - 1 - 2 - 1) * 4096;
    f.files = 2;
    f.freeEntries = 1021;
    f.label = "ROM TEST";
    return f;
}

bool mcInfoReady()
{
    return romBuilt() && !bootFile("memcard.rscv").empty() && n32cardAvailable();
}

} // namespace

TEST_CASE("mc_info: card present, formatted", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    SECTION("16 MiB card, 2 own files and 1 of another owner") {
        McRom r;
        r.boot(bootFile("memcard.n32"), cardWithFiles());
        REQUIRE(callInfo(r) == expectedMcInfo(cardFields16()));
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);
        REQUIRE(r.read32(CR_CARD + CS_WP) == 0);
        REQUIRE(r.read32(CR_CARD + CS_BLOCKS) == 4096);
        REQUIRE(r.read32(CR_CARD + CS_FAT_BLOCKS) == 2);
        REQUIRE(r.read32(CR_CARD + CS_DIR_START) == 3);
        REQUIRE(r.read32(CR_CARD + CS_DATA_START) == 19);
        REQUIRE(r.read32(CR_CARD + CS_FREE) == 4073);
        REQUIRE(r.read32(CR_CARD + CS_WAS_DIRTY) == 0);

        // mounted and not changed: the second call needs no card command
        REQUIRE(callInfo(r) == expectedMcInfo(cardFields16()));
        REQUIRE(callInfo(r, INFO_BUF2, 1) == expectedMcInfo(cardFields16()));
    }

    SECTION("write-protected card: flags 7") {
        McRom r;
        r.boot(bootFile("memcard.n32"), cardWithFiles(), true);
        auto f = cardFields16();
        f.flags = 7;
        REQUIRE(callInfo(r) == expectedMcInfo(f));
        REQUIRE(r.read32(CR_CARD + CS_WP) == 1);
    }

    SECTION("128 MiB card") {
        McRom r;
        r.boot(bootFile("memcard.n32"), makeCard(128, {}));
        InfoFields f;
        f.flags = 3;
        f.serial = packSerial("AB12z");
        f.blocks = 32768;
        f.freeBytes = (32768 - 33) * 4096;
        f.files = 0;
        f.freeEntries = 1024;
        f.label = "ROM TEST";
        REQUIRE(callInfo(r) == expectedMcInfo(f));
    }

    SECTION("game without an ID: no own files, the other fields as usual") {
        McRom r;
        r.boot(memcardCart(0, {}), cardWithFiles());
        auto f = cardFields16();
        f.files = 0;
        REQUIRE(callInfo(r) == expectedMcInfo(f));
    }

    SECTION("a card swapped between two calls: the second call shows the new card") {
        McRom r;
        r.boot(bootFile("memcard.n32"), cardWithFiles());
        REQUIRE(callInfo(r) == expectedMcInfo(cardFields16()));

        auto other = makeCard(32, {});
        REQUIRE(r.c.getMemcard().queueInsert(other.data(), other.size(), false));
        r.c.runFrame();
        InfoFields f;
        f.flags = 3;
        f.serial = packSerial("AB12z");
        f.blocks = 8192;
        f.freeBytes = (8192 - 21) * 4096;
        f.files = 0;
        f.freeEntries = 1024;
        f.label = "ROM TEST";
        REQUIRE(callInfo(r) == expectedMcInfo(f));
        REQUIRE(r.read32(CR_CARD + CS_BLOCKS) == 8192);
    }

    SECTION("the card removed: flags 0, then not mounted") {
        McRom r;
        r.boot(bootFile("memcard.n32"), cardWithFiles());
        REQUIRE(callInfo(r) == expectedMcInfo(cardFields16()));
        r.c.getMemcard().queueRemove();
        r.c.runFrame();
        REQUIRE(callInfo(r) == expectedMcInfo({}));
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
    }

    SECTION("two threads call at once: serialized by the mutex") {
        McRom r;
        r.boot(bootFile("memcard.n32"), cardWithFiles());
        r.writeBytes(INFO_BUF, std::vector<u8>(64, 0xEE));
        r.writeBytes(INFO_BUF2, std::vector<u8>(64, 0xEE));
        r.start(0, SYS_MC_INFO, INFO_BUF);
        r.start(1, SYS_MC_INFO, INFO_BUF2);
        for (int frame = 0; frame < 600 && !(r.done(0) && r.done(1)); ++frame) {
            r.c.runFrame();
        }
        REQUIRE(r.done(0));
        REQUIRE(r.done(1));
        REQUIRE(r.result(0) == 0);
        REQUIRE(r.result(1) == 0);
        REQUIRE(r.readBytes(INFO_BUF, 64) == expectedMcInfo(cardFields16()));
        REQUIRE(r.readBytes(INFO_BUF2, 64) == expectedMcInfo(cardFields16()));
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }
}

TEST_CASE("mc_info: no card, not formatted", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    SECTION("no card: flags 0, the rest 0") {
        McRom r;
        r.boot(bootFile("memcard.n32"));
        REQUIRE(callInfo(r) == expectedMcInfo({}));
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
    }

    InfoFields present;
    present.flags = 1;

    SECTION("all-zero image") {
        McRom r;
        r.boot(bootFile("memcard.n32"), std::vector<u8>(16u * 1024 * 1024, 0));
        REQUIRE(callInfo(r) == expectedMcInfo(present));
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
    }

    SECTION("a header byte changed: bad CRC") {
        auto img = makeCard(16, {});
        img[0x25] ^= 0x01;
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(callInfo(r) == expectedMcInfo(present));
    }

    SECTION("CRC re-sealed but reserved1 = 1") {
        auto img = makeCard(16, {});
        img[0x1A] = 1;
        put32le(img, 0x7C, crc32Of(img.data(), 0x7C));
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(callInfo(r) == expectedMcInfo(present));
    }

    SECTION("CRC re-sealed but reserved2 not 0") {
        auto img = makeCard(16, {});
        img[0x50] = 7;
        put32le(img, 0x7C, crc32Of(img.data(), 0x7C));
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(callInfo(r) == expectedMcInfo(present));
    }

    SECTION("CRC re-sealed but the layout does not match the type") {
        auto img = makeCard(16, {});
        img[0x12] = 3;                              // FAT count
        put32le(img, 0x7C, crc32Of(img.data(), 0x7C));
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(callInfo(r) == expectedMcInfo(present));
    }

    SECTION("a 16 MiB header on a 32 MiB image: the size rule") {
        auto img = makeCard(16, {});
        img.resize(32u * 1024 * 1024, 0);
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(callInfo(r) == expectedMcInfo(present));
    }

    SECTION("write-protected, not formatted: present and WP") {
        McRom r;
        r.boot(bootFile("memcard.n32"), std::vector<u8>(16u * 1024 * 1024, 0), true);
        InfoFields f;
        f.flags = 5;
        REQUIRE(callInfo(r) == expectedMcInfo(f));
    }
}

TEST_CASE("mc_info: a pointer the game cannot write is fatal", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithFiles());
    r.start(0, SYS_MC_INFO, vc::ROMRAM_STATE);
    for (int frame = 0; frame < 10; ++frame) {
        r.c.runFrame();
    }

    const u16* fb = r.c.getFramebuffer();
    const auto& mem = r.c.getMemory();
    REQUIRE(vc::readScreenText(fb, 0, mem) == "SYSTEM ERROR");
    REQUIRE(vc::readScreenText(fb, 1, mem) == "CAUSE  07  STORE FAULT");
    REQUIRE(vc::readScreenText(fb, 2, mem) == "THREAD 0");
    char addr[32];
    std::snprintf(addr, sizeof(addr), "%-7s%08X", "ADDR", static_cast<u32>(vc::ROMRAM_STATE));
    REQUIRE(vc::readScreenText(fb, 4, mem) == addr);
}
