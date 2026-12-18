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

#include <algorithm>
#include <catch2/catch_all.hpp>
#include <functional>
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

        // mounted and not changed: the second call answers from the mounted state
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


//----- mc_check: mount of a dirty card (13 3.12), byte-identical to n32card check --fix

namespace
{

constexpr size_t FAT_OFF = 4096;                // 16 MiB card: FAT from block 1, directory from block 3, data from block 19
constexpr size_t DIR_OFF = 3 * 4096;
constexpr size_t ENTRY_BYTES = 64;

// an edit window on a card image
struct Edit
{
    std::vector<u8>& v;

    size_t ent(u32 slot) const { return DIR_OFF + slot * ENTRY_BYTES; }
    void fat(u32 block, u32 value)
    {
        v[FAT_OFF + 2 * block] = static_cast<u8>(value);
        v[FAT_OFF + 2 * block + 1] = static_cast<u8>(value >> 8);
    }
    u32 getFat(u32 block) const { return v[FAT_OFF + 2 * block] | (static_cast<u32>(v[FAT_OFF + 2 * block + 1]) << 8); }
    void put8(u32 slot, u32 off, u8 value) { v[ent(slot) + off] = value; }
    void put16(u32 slot, u32 off, u32 value)
    {
        v[ent(slot) + off] = static_cast<u8>(value);
        v[ent(slot) + off + 1] = static_cast<u8>(value >> 8);
    }
    void put32(u32 slot, u32 off, u32 value) { put32le(v, ent(slot) + off, value); }
    void name(u32 slot, const std::string& n)
    {
        for (size_t i = 0; i < 32; ++i) {
            v[ent(slot) + 0x20 + i] = i < n.size() ? static_cast<u8>(n[i]) : 0;
        }
    }
    void copyEntry(u32 from, u32 to)
    {
        for (size_t i = 0; i < ENTRY_BYTES; ++i) {
            v[ent(to) + i] = v[ent(from) + i];
        }
    }
    void copyBlock(u32 from, u32 to)
    {
        for (size_t i = 0; i < 4096; ++i) {
            v[to * 4096 + i] = v[from * 4096 + i];
        }
    }
    void clearEntry(u32 slot)
    {
        for (size_t i = 0; i < ENTRY_BYTES; ++i) {
            v[ent(slot) + i] = 0;
        }
    }
    // dirty flag set, header CRC sealed
    void dirty(bool flag = true)
    {
        v[6] = flag ? (v[6] | 1) : (v[6] & ~1);
        put32le(v, 0x7C, crc32Of(v.data(), 0x7C));
    }
};

long firstDiff(const std::vector<u8>& a, const std::vector<u8>& b)
{
    if (a.size() != b.size()) {
        return -2;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i] != b[i]) {
            return static_cast<long>(i);
        }
    }
    return -1;
}

// boots on `broken`, mounts it with mc_info, and compares the card with what n32card check --fix leaves
// `dataStart` and `blocks` are the geometry of the card (16 MiB by default); `clean` = n32card check finds nothing left
void expectRepaired(const std::vector<u8>& broken, u32 dataStart = 19, u32 blocks = 4096, bool clean = true)
{
    REQUIRE(checkCard(broken) != 0);
    const auto expected = fixCard(broken);
    REQUIRE(expected.size() == broken.size());

    McRom r;
    r.boot(bootFile("memcard.n32"), broken);
    callInfo(r);
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);
    REQUIRE(r.read32(CR_CARD + CS_WAS_DIRTY) == 0);
    REQUIRE(r.read32(CR_MUTEX) == 0);
    const auto image = r.image();
    REQUIRE(firstDiff(image, expected) == -1);
    if (clean) {
        REQUIRE(checkCard(image) == 0);
    }
    REQUIRE(r.c.getMemcard().takeFlush());
    REQUIRE_FALSE(r.c.getMemcard().takeFlush());
    u32 free = 0;
    for (u32 b = dataStart; b < blocks; ++b) {
        free += image[FAT_OFF + 2 * b] == 0 && image[FAT_OFF + 2 * b + 1] == 0;
    }
    REQUIRE(r.read32(CR_CARD + CS_FREE) == free);
}

std::vector<u8> brokenCard()
{
    return cardWithFiles();                     // slot 0 SAVE1 block 19, slot 1 SAVE2 blocks 20-21, slot 2 OTHER block 22
}

} // namespace

TEST_CASE("check: dirty card, repaired like n32card check --fix", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto img = brokenCard();
    Edit e{ img };
    // the layout of cardWithFiles: SAVE1 slot 0 block 19, SAVE2 slot 1 blocks 20-21, OTHER slot 2 block 22
    REQUIRE(e.getFat(19) == 0xFFFF);
    REQUIRE(e.getFat(20) == 21);
    REQUIRE(e.getFat(21) == 0xFFFF);
    REQUIRE(e.getFat(22) == 0xFFFF);

    SECTION("dirty only") {
        e.dirty();
        expectRepaired(img);
    }

    SECTION("entry state 1 (being written)") {
        e.put8(1, 0, 1);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("entry state 7") {
        e.put8(0, 0, 7);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("type 0") {
        e.put8(2, 1, 0);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("type 5 and type 0x80") {
        e.put8(0, 1, 5);
        e.put8(1, 1, 0x80);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("name: first byte 0") {
        e.put8(1, 0x20, 0);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("name: a 0 then a non-0 byte") {
        e.put8(0, 0x20 + 5, 0);
        e.put8(0, 0x20 + 9, 'x');
        e.dirty();
        expectRepaired(img);
    }

}

TEST_CASE("check: broken chains, repaired like n32card check --fix", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto img = brokenCard();
    Edit e{ img };
    // the layout of cardWithFiles: SAVE1 slot 0 block 19, SAVE2 slot 1 blocks 20-21, OTHER slot 2 block 22
    REQUIRE(e.getFat(19) == 0xFFFF);
    REQUIRE(e.getFat(20) == 21);
    REQUIRE(e.getFat(21) == 0xFFFF);
    REQUIRE(e.getFat(22) == 0xFFFF);

    SECTION("chain: first block out of range (below the data)") {
        e.put16(0, 2, 5);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("chain: first block out of range (past the card)") {
        e.put16(2, 2, 4096);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("chain: link to a block out of range") {
        e.fat(20, 4500);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("chain: FAT link to a free block") {
        e.fat(20, 30);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("chain: FAT entry of a block free") {
        e.fat(20, 0);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("chain: reserved entry in the chain") {
        e.fat(20, 0xFFFE);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("chain: a loop") {
        e.fat(21, 20);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("chain: one block short") {
        e.fat(20, 0xFFFF);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("chain: one block too long") {
        e.fat(19, 22);                          // SAVE1 (1 byte) now 2 blocks, sharing 22 with OTHER
        e.dirty();
        expectRepaired(img);
    }

    SECTION("chain: first not 0 for size 0") {
        e.put32(2, 4, 0);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("chain: first 0 for a size > 0") {
        e.put16(0, 2, 0);
        e.dirty();
        expectRepaired(img);
    }

}

TEST_CASE("check: shared blocks, duplicates, orphans, repaired like n32card check --fix", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto img = brokenCard();
    Edit e{ img };
    // the layout of cardWithFiles: SAVE1 slot 0 block 19, SAVE2 slot 1 blocks 20-21, OTHER slot 2 block 22
    REQUIRE(e.getFat(19) == 0xFFFF);
    REQUIRE(e.getFat(20) == 21);
    REQUIRE(e.getFat(21) == 0xFFFF);
    REQUIRE(e.getFat(22) == 0xFFFF);

    SECTION("two files sharing a block: both freed") {
        e.put16(2, 2, 21);                      // OTHER (10 bytes) starts on the last block of SAVE2
        e.dirty();
        expectRepaired(img);
    }

    SECTION("duplicate key, seq 5 and 9: 9 kept") {
        e.copyEntry(0, 3);
        e.put32(0, 0x10, 5);
        e.put32(3, 0x10, 9);
        e.put16(3, 2, 23);                      // its own block, same data
        e.fat(23, 0xFFFF);
        e.copyBlock(19, 23);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("duplicate key, equal seq: the lower slot is kept") {
        e.copyEntry(0, 5);
        e.put16(5, 2, 23);
        e.fat(23, 0xFFFF);
        e.copyBlock(19, 23);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("duplicate key, the higher slot has the higher seq") {
        e.copyEntry(1, 7);
        e.put32(1, 0x10, 3);
        e.put32(7, 0x10, 40);
        e.put16(7, 2, 23);
        e.fat(23, 24);
        e.fat(24, 0xFFFF);
        e.copyBlock(20, 23);
        e.copyBlock(21, 24);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("orphan blocks") {
        e.fat(40, 41);
        e.fat(41, 0xFFFF);
        e.fat(100, 0xFFFF);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("a reserved FAT entry cleared to 0") {
        e.fat(0, 0);
        e.fat(18, 0);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("a reserved FAT entry holding a link") {
        e.fat(2, 20);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("everything at once") {
        e.put8(0, 0, 1);
        e.fat(21, 20);
        e.fat(50, 51);
        e.fat(51, 0xFFFF);
        e.fat(1, 0);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("the free count and the next sequence of the header are wrong") {
        e.put32(0, 0x10, 77);
        img[0x0E] = 3;
        img[0x0F] = 0;
        put32le(img, 0x1C, 2);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("a clean card: no check, nothing written") {
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        callInfo(r);
        REQUIRE(r.image() == img);
        REQUIRE_FALSE(r.c.getMemcard().takeFlush());
    }
}

TEST_CASE("check: write-protected card", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto img = brokenCard();
    Edit e{ img };
    e.put8(1, 0, 1);                            // SAVE2 being written
    e.dirty();

    McRom r;
    r.boot(bootFile("memcard.n32"), img, true);
    auto f = cardFields16();
    f.flags = 7;
    f.files = 1;                                // SAVE2 is gone in the caches
    f.freeBytes = (4077 - 1 - 1) * 4096;        // its two blocks are free again
    f.freeEntries = 1022;
    REQUIRE(callInfo(r) == expectedMcInfo(f));
    REQUIRE(r.image() == img);                  // nothing written
    REQUIRE_FALSE(r.c.getMemcard().takeFlush());
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);
    REQUIRE(r.read32(CR_CARD + CS_FREE) == 4075);
}


//----- mc_list and the argument checks (13 3.14, 3.15)

namespace
{

constexpr u32 SYS_MC_LIST = 0x104;
constexpr u32 LIST_BUF = GAME_BUFFERS + 0x400;
constexpr i32 ERR_NO_CARD = -1;
constexpr i32 ERR_FORMAT = -2;
constexpr i32 ERR_NOT_FOUND = -3;
constexpr i32 ERR_NO_ID = -11;
constexpr i32 ERR_REFUSED = -12;

// own files a (slot 0) and b (slot 2), another owner's file in slot 1, a file of MCRD entry 2 in slot 3
std::vector<u8> listCard()
{
    return makeCard(16, { { GAME_ID, "a", 1, std::vector<u8>(100, 0x11) },
                          { 0x0123'4567'89AB'CDEFull, "other", 1, std::vector<u8>(10, 0x22) },
                          { GAME_ID, "b", 2, std::vector<u8>(5000, 0x33) },
                          { MCRD_2, "shared", 3, std::vector<u8>(7, 0x44) } });
}

std::vector<u8> slotBytes(const std::vector<u8>& img, u32 slot)
{
    const size_t off = DIR_OFF + slot * ENTRY_BYTES;
    return std::vector<u8>(img.begin() + off, img.begin() + off + ENTRY_BYTES);
}

void fillList(McRom& r)
{
    r.writeBytes(LIST_BUF, std::vector<u8>(ENTRY_BYTES, 0xEE));
}

}

TEST_CASE("mc_list: own files, MCRD files, end of the list", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto img = listCard();
    McRom r;
    r.boot(bootFile("memcard.n32"), img);

    fillList(r);
    REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 0) == 0);
    REQUIRE(r.readBytes(LIST_BUF, ENTRY_BYTES) == slotBytes(img, 0));
    REQUIRE(r.read32(CR_MUTEX) == 0);
    REQUIRE(r.readBytes(LIST_BUF, 2)[0] == 2);              // state valid, type 1
    REQUIRE(r.readBytes(LIST_BUF, 2)[1] == 1);

    fillList(r);
    REQUIRE(r.call(0, SYS_MC_LIST, 1, LIST_BUF, 0) == 0);
    REQUIRE(r.readBytes(LIST_BUF, ENTRY_BYTES) == slotBytes(img, 2));
    REQUIRE(r.readBytes(LIST_BUF, 2)[1] == 2);

    fillList(r);
    REQUIRE(r.call(0, SYS_MC_LIST, 2, LIST_BUF, 0) == ERR_NOT_FOUND);
    REQUIRE(r.readBytes(LIST_BUF, ENTRY_BYTES) == std::vector<u8>(ENTRY_BYTES, 0xEE));
    REQUIRE(r.read32(CR_MUTEX) == 0);

    fillList(r);
    REQUIRE(r.call(0, SYS_MC_LIST, 0xFFFF'FFFF, LIST_BUF, 0) == ERR_NOT_FOUND);
    REQUIRE(r.readBytes(LIST_BUF, ENTRY_BYTES) == std::vector<u8>(ENTRY_BYTES, 0xEE));

    // MCRD entry 2 (src 2): its file in slot 3
    fillList(r);
    REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 2) == 0);
    REQUIRE(r.readBytes(LIST_BUF, ENTRY_BYTES) == slotBytes(img, 3));
    fillList(r);
    REQUIRE(r.call(0, SYS_MC_LIST, 1, LIST_BUF, 2) == ERR_NOT_FOUND);

    // MCRD entry 1 (src 1) has no file
    fillList(r);
    REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 1) == ERR_NOT_FOUND);
    REQUIRE(r.readBytes(LIST_BUF, ENTRY_BYTES) == std::vector<u8>(ENTRY_BYTES, 0xEE));

    // src past the list
    REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 3) == ERR_REFUSED);
    REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 17) == ERR_REFUSED);
    REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 0xFFFF'FFFF) == ERR_REFUSED);
    REQUIRE(r.image() == img);
    REQUIRE_FALSE(r.c.getMemcard().takeFlush());
}

TEST_CASE("mc_list: errors and their order", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    SECTION("no card: NO_CARD") {
        McRom r;
        r.boot(bootFile("memcard.n32"));
        fillList(r);
        REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 0) == ERR_NO_CARD);
        REQUIRE(r.readBytes(LIST_BUF, ENTRY_BYTES) == std::vector<u8>(ENTRY_BYTES, 0xEE));
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("unformatted card: FORMAT") {
        McRom r;
        r.boot(bootFile("memcard.n32"), std::vector<u8>(16u * 1024 * 1024, 0));
        REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 0) == ERR_FORMAT);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("src 3 without a card: REFUSED, no mount") {
        McRom r;
        r.boot(bootFile("memcard.n32"));
        REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 3) == ERR_REFUSED);
    }

    SECTION("game without an ID: NO_ID, with a card and without") {
        McRom r;
        r.boot(memcardCart(0, {}), listCard());
        REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 0) == ERR_NO_ID);
        REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 5) == ERR_NO_ID);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);       // no mount

        McRom none;
        none.boot(memcardCart(0, {}));
        REQUIRE(none.call(0, SYS_MC_LIST, 0, LIST_BUF, 0) == ERR_NO_ID);
    }

    SECTION("dirty card and a bad src: REFUSED, the image is unchanged (no check ran)") {
        auto img = listCard();
        Edit e{ img };
        e.put8(1, 0, 1);
        e.dirty();
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 3) == ERR_REFUSED);
        REQUIRE(r.image() == img);
        REQUIRE_FALSE(r.c.getMemcard().takeFlush());
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("dirty card, good src: the check runs first, the repaired list is returned") {
        auto img = listCard();
        Edit e{ img };
        e.put8(0, 0, 1);                        // a: being written, dropped by the check
        e.dirty();
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        const auto fixed = fixCard(img);
        fillList(r);
        REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 0) == 0);
        REQUIRE(r.readBytes(LIST_BUF, ENTRY_BYTES) == slotBytes(fixed, 2));
        REQUIRE(r.call(0, SYS_MC_LIST, 1, LIST_BUF, 0) == ERR_NOT_FOUND);
    }

    SECTION("a pointer the game cannot write is fatal") {
        McRom r;
        r.boot(bootFile("memcard.n32"), listCard());
        r.start(0, SYS_MC_LIST, 0, vc::ROMRAM_STATE, 0);
        for (int frame = 0; frame < 10; ++frame) {
            r.c.runFrame();
        }
        REQUIRE(vc::readScreenText(r.c.getFramebuffer(), 0, r.c.getMemory()) == "SYSTEM ERROR");
        REQUIRE(vc::readScreenText(r.c.getFramebuffer(), 1, r.c.getMemory()) == "CAUSE  07  STORE FAULT");
    }
}


//----- coverage added after the review of mc_check: duplicate order, high slots and blocks, big cards, bad data CRC

TEST_CASE("check: duplicate keys, the lower slot has the higher seq", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto img = brokenCard();
    Edit e{ img };

    SECTION("slot 0 seq 9, slot 3 seq 5: slot 0 kept") {
        e.copyEntry(0, 3);
        e.put32(0, 0x10, 9);
        e.put32(3, 0x10, 5);
        e.put16(3, 2, 23);
        e.fat(23, 0xFFFF);
        e.copyBlock(19, 23);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("three entries, seq 5 / 9 / 9: the lower of the two 9 kept") {
        e.copyEntry(0, 3);
        e.copyEntry(0, 5);
        e.put32(0, 0x10, 5);
        e.put32(3, 0x10, 9);
        e.put32(5, 0x10, 9);
        e.put16(3, 2, 23);
        e.put16(5, 2, 24);
        e.fat(23, 0xFFFF);
        e.fat(24, 0xFFFF);
        e.copyBlock(19, 23);
        e.copyBlock(19, 24);
        e.dirty();
        expectRepaired(img);
    }

    SECTION("three entries, seq 9 / 5 / 9: slot 0 kept") {
        e.copyEntry(0, 3);
        e.copyEntry(0, 5);
        e.put32(0, 0x10, 9);
        e.put32(3, 0x10, 5);
        e.put32(5, 0x10, 9);
        e.put16(3, 2, 23);
        e.put16(5, 2, 24);
        e.fat(23, 0xFFFF);
        e.fat(24, 0xFFFF);
        e.copyBlock(19, 23);
        e.copyBlock(19, 24);
        e.dirty();
        expectRepaired(img);
    }
}

namespace
{

// true when block `blk` of the two images differs
bool blockDiffers(const std::vector<u8>& a, const std::vector<u8>& b, u32 blk)
{
    return !std::equal(a.begin() + blk * 4096, a.begin() + (blk + 1) * 4096, b.begin() + blk * 4096);
}

}

TEST_CASE("check: high FAT and directory blocks of a 16 MiB card", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto img = brokenCard();
    Edit e{ img };

    SECTION("orphan at block 3000 (FAT cache block 1, card block 2)") {
        e.fat(3000, 3001);
        e.fat(3001, 0xFFFF);
        e.dirty();
        REQUIRE(blockDiffers(img, fixCard(img), 2));     // FAT cache block 1 is rewritten
        expectRepaired(img);
    }

    SECTION("orphan at a block >= 2048 and an entry freed in slot 70 (directory block 1)") {
        e.fat(2100, 0xFFFF);
        e.copyEntry(0, 70);
        e.put8(70, 0, 1);                       // being written: freed, with its block
        e.put16(70, 2, 2200);
        e.fat(2200, 0xFFFF);
        e.name(70, "late");
        e.dirty();
        const auto fixed = fixCard(img);
        REQUIRE(blockDiffers(img, fixed, 2));            // FAT cache block 1
        REQUIRE(blockDiffers(img, fixed, 4));            // directory block 1
        expectRepaired(img);
    }

    SECTION("entry freed in slot 1000 (directory block 15) and an orphan at block 4095") {
        e.copyEntry(1, 1000);
        e.put8(1000, 0, 7);
        e.name(1000, "last");
        e.fat(4095, 0xFFFF);
        e.dirty();
        const auto fixed = fixCard(img);
        REQUIRE(blockDiffers(img, fixed, 2));
        REQUIRE(blockDiffers(img, fixed, 3 + 15));       // directory block 15
        expectRepaired(img);
    }
}

TEST_CASE("check: 128 MiB card", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto img = makeCard(128, { { GAME_ID, "SAVE1", 1, std::vector<u8>(5000, 0x42) } });
    Edit e{ img };
    e.fat(32767, 0xFFFF);                       // an orphan on the last block
    e.fat(20000, 20001);
    e.fat(20001, 0xFFFF);
    e.dirty();
    expectRepaired(img, 33, 32768);
}

TEST_CASE("check: a file with a wrong data CRC is kept, never repaired", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto img = brokenCard();
    Edit e{ img };
    img[19 * 4096] ^= 0xFF;                     // SAVE1's data no longer matches its CRC
    e.dirty();
    REQUIRE(checkCard(img) != 0);

    const auto expected = fixCard(img);
    REQUIRE(checkCard(expected) != 0);          // n32card reports the bad CRC and leaves it
    REQUIRE(expected[DIR_OFF] == 2);            // the entry is kept
    REQUIRE(expected[FAT_OFF + 2 * 19] == 0xFF);

    McRom r;
    r.boot(bootFile("memcard.n32"), img);
    callInfo(r);
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);
    REQUIRE(r.read32(CR_CARD + CS_WAS_DIRTY) == 0);
    REQUIRE(firstDiff(r.image(), expected) == -1);
    REQUIRE(r.read32(CR_MUTEX) == 0);
}


//----- mc_load (0x102, 13 3.15)

namespace
{

constexpr u32 SYS_MC_LOAD = 0x102;
constexpr u32 LOAD_NAME = GAME_BUFFERS;
constexpr u32 LOAD_BUF = GAME_BUFFERS + 0x10000;
constexpr i32 ERR_CORRUPT = -6;
constexpr i32 ERR_SMALL = -13;
constexpr i32 ERR_ARG = -8;
constexpr u8 FILL = 0xA5;

std::vector<u8> pattern(size_t n, u32 seed)
{
    std::vector<u8> d(n);
    u32 x = seed * 2654435761u + 12345u;
    for (size_t i = 0; i < n; ++i) {
        x = x * 1664525u + 1013904223u;
        d[i] = static_cast<u8>(x >> 24);
    }
    return d;
}

// buffer of `n` bytes at LOAD_BUF set to 0xA5, plus a guard after it
void fillBuf(McRom& r, size_t n)
{
    r.writeBytes(LOAD_BUF, std::vector<u8>(n + 16, FILL));
}

// the call with the name written at LOAD_NAME
i32 load(McRom& r, const std::string& name, u32 max, u32 src = 0, u32 buf = LOAD_BUF)
{
    r.writeName(LOAD_NAME, name);
    return r.call(0, SYS_MC_LOAD, LOAD_NAME, buf, max, src);
}

// one file "x" of `size` bytes: blocks 19 and up
std::vector<u8> oneFileCard(size_t size, u32 seed = 1)
{
    return makeCard(16, { { GAME_ID, "x", 1, pattern(size, seed) } });
}

void expectCrash(McRom& r, const std::string& cause, u32 addr)
{
    for (int frame = 0; frame < 10; ++frame) {
        r.c.runFrame();
    }
    const u16* fb = r.c.getFramebuffer();
    const auto& mem = r.c.getMemory();
    REQUIRE(vc::readScreenText(fb, 0, mem) == "SYSTEM ERROR");
    REQUIRE(vc::readScreenText(fb, 1, mem) == cause);
    REQUIRE(vc::readScreenText(fb, 2, mem) == "THREAD 0");
    char line[32];
    std::snprintf(line, sizeof(line), "%-7s%08X", "ADDR", addr);
    REQUIRE(vc::readScreenText(fb, 4, mem) == line);
}

} // namespace

TEST_CASE("mc_load: file sizes, bytes and CRC", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const std::vector<std::pair<std::string, size_t>> files = {
        { "s1", 1 }, { "s4095", 4095 }, { "s4096", 4096 }, { "s4097", 4097 }, { "s64k", 65536 }, { "empty", 0 }
    };
    std::vector<CardFile> cf;
    u32 seed = 10;
    for (const auto& f : files) {
        cf.push_back({ GAME_ID, f.first, 1, pattern(f.second, seed++) });
    }
    const auto img = makeCard(16, cf);
    McRom r;
    r.boot(bootFile("memcard.n32"), img);

    for (size_t i = 0; i < files.size(); ++i) {
        INFO(files[i].first);
        const size_t n = files[i].second;
        fillBuf(r, n);
        REQUIRE(load(r, files[i].first, 65536) == static_cast<i32>(n));
        REQUIRE(r.readBytes(LOAD_BUF, static_cast<u32>(n)) == cf[i].data);
        REQUIRE(r.readBytes(LOAD_BUF + static_cast<u32>(n), 16) == std::vector<u8>(16, FILL));
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }
    REQUIRE(r.image() == img);
    REQUIRE_FALSE(r.c.getMemcard().takeFlush());
}

TEST_CASE("mc_load: max length and SMALL", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto data = pattern(5000, 3);
    McRom r;
    r.boot(bootFile("memcard.n32"), makeCard(16, { { GAME_ID, "x", 1, data } }));

    fillBuf(r, 5000);
    REQUIRE(load(r, "x", 5000) == 5000);
    REQUIRE(r.readBytes(LOAD_BUF, 5000) == data);

    fillBuf(r, 5000);
    REQUIRE(load(r, "x", 4999) == ERR_SMALL);
    REQUIRE(r.readBytes(LOAD_BUF, 5016) == std::vector<u8>(5016, FILL));
    REQUIRE(r.read32(CR_MUTEX) == 0);
    REQUIRE(load(r, "x", 0) == ERR_SMALL);
    REQUIRE(load(r, "x", 0xFFFF'FFFF) == 5000);
    REQUIRE(r.readBytes(LOAD_BUF, 5000) == data);
}

TEST_CASE("mc_load: empty file touches nothing", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"), makeCard(16, { { GAME_ID, "e", 1, {} } }));
    fillBuf(r, 64);
    REQUIRE(load(r, "e", 0) == 0);
    REQUIRE(r.readBytes(LOAD_BUF, 80) == std::vector<u8>(80, FILL));
    REQUIRE(r.read32(CR_MUTEX) == 0);
}

TEST_CASE("mc_load: corruption", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto run = [](const std::vector<u8>& img, size_t size) {
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        fillBuf(r, size);
        const i32 res = load(r, "x", 0x10000);
        REQUIRE(r.read32(CR_MUTEX) == 0);
        return res;
    };
    const auto good = oneFileCard(9000);        // blocks 19, 20, 21
    REQUIRE(run(good, 9000) == 9000);

    SECTION("a data byte flipped: first, middle, last block") {
        for (size_t off : { size_t(19 * 4096 + 5), size_t(20 * 4096 + 4095), size_t(21 * 4096 + 9000 - 8192 - 1) }) {
            auto img = good;
            img[off] ^= 0x01;
            REQUIRE(run(img, 9000) == ERR_CORRUPT);
        }
    }

    SECTION("a byte past the end of the file in its last block is not part of the CRC") {
        auto img = good;
        img[21 * 4096 + 9000 - 8192] ^= 0xFF;
        REQUIRE(run(img, 9000) == 9000);
    }

    SECTION("the CRC of the entry is wrong") {
        auto img = good;
        Edit e{ img };
        e.put32(0, 0x14, 0x1234'5678);
        e.dirty(false);
        REQUIRE(run(img, 9000) == ERR_CORRUPT);
    }

    SECTION("chains broken on a clean card: the call returns CORRUPT") {
        struct Case { const char* what; u32 block; u32 value; };
        const Case cases[] = {
            { "link below the data", 19, 5 },
            { "link to a free block", 19, 0 },
            { "link to a reserved value", 19, 0xFFFE },
            { "link past the card", 19, 0xFFF0 },
            { "link to the card size", 20, 4096 },
            { "loop on itself", 20, 20 },
            { "loop back", 20, 19 },
            { "end too early", 19, 0xFFFF },
            { "end of the chain too late", 21, 22 },
            { "free last link", 21, 0 },
        };
        for (const auto& c : cases) {
            INFO(c.what);
            auto img = good;
            Edit e{ img };
            e.fat(c.block, c.value);
            e.dirty(false);
            REQUIRE(run(img, 9000) == ERR_CORRUPT);
        }
        // an entry whose first block is out of range, or 0 for a file with data
        for (u32 first : { 0u, 3u, 4095u + 1u, 0xFFFFu }) {
            auto img = good;
            Edit e{ img };
            e.put16(0, 2, first);
            e.dirty(false);
            REQUIRE(run(img, 9000) == ERR_CORRUPT);
        }
    }

    SECTION("the flipped file leaves the card unchanged") {
        auto img = good;
        img[19 * 4096] ^= 0x80;
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(load(r, "x", 0x10000) == ERR_CORRUPT);
        REQUIRE(r.image() == img);
        REQUIRE_FALSE(r.c.getMemcard().takeFlush());
    }
}

TEST_CASE("mc_load: owners and src", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto own = pattern(3000, 1);
    const auto m1 = pattern(5000, 2);
    const auto hi = pattern(100, 3);
    const auto lo = pattern(200, 4);
    const auto other = pattern(300, 5);
    const auto img = makeCard(16, { { GAME_ID ^ (1ull << 40), "x", 1, hi },
                                    { GAME_ID ^ 1ull, "x", 1, lo },
                                    { GAME_ID, "x", 1, own },
                                    { MCRD_1, "x", 1, m1 },
                                    { 0x0123'4567'89AB'CDEFull, "other", 1, other },
                                    { MCRD_1 ^ (1ull << 63), "y", 1, hi },
                                    { MCRD_1 ^ 2ull, "z", 1, hi } });
    McRom r;
    r.boot(bootFile("memcard.n32"), img);

    SECTION("src 0 is the own file, not one whose owner differs in the high or the low word") {
        fillBuf(r, 3000);
        REQUIRE(load(r, "x", 0x10000, 0) == 3000);
        REQUIRE(r.readBytes(LOAD_BUF, 3000) == own);
    }

    SECTION("src 1 is the file of the first MCRD ID, with the same name") {
        fillBuf(r, 5000);
        REQUIRE(load(r, "x", 0x10000, 1) == 5000);
        REQUIRE(r.readBytes(LOAD_BUF, 5000) == m1);
        REQUIRE(r.readBytes(LOAD_BUF + 5000, 16) == std::vector<u8>(16, FILL));
        REQUIRE(load(r, "y", 0x10000, 1) == ERR_NOT_FOUND);
        REQUIRE(load(r, "z", 0x10000, 1) == ERR_NOT_FOUND);
    }

    SECTION("src 2: an ID without a file") {
        REQUIRE(load(r, "x", 0x10000, 2) == ERR_NOT_FOUND);
    }

    SECTION("another owner's file is not found") {
        REQUIRE(load(r, "other", 0x10000, 0) == ERR_NOT_FOUND);
        REQUIRE(load(r, "other", 0x10000, 1) == ERR_NOT_FOUND);
        REQUIRE(load(r, "missing", 0x10000, 0) == ERR_NOT_FOUND);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("the name is compared in full") {
        REQUIRE(load(r, "xx", 0x10000) == ERR_NOT_FOUND);
        REQUIRE(load(r, "X", 0x10000) == ERR_NOT_FOUND);
        REQUIRE(load(r, "w", 0x10000) == ERR_NOT_FOUND);
    }
}

TEST_CASE("mc_load / mc_list: an own entry being written is not valid", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto img = makeCard(16, { { GAME_ID, "w", 1, pattern(100, 1) }, { GAME_ID, "ok", 1, pattern(50, 2) } });
    Edit e{ img };
    e.put8(0, 0, 1);                            // ENT_WRITING
    e.dirty(false);                             // clean card: no check drops the entry
    REQUIRE(img[DIR_OFF] == 1);
    McRom r;
    r.boot(bootFile("memcard.n32"), img);

    REQUIRE(load(r, "w", 0x10000) == ERR_NOT_FOUND);
    r.writeBytes(LIST_BUF, std::vector<u8>(ENTRY_BYTES, 0xEE));
    REQUIRE(r.call(0, SYS_MC_LIST, 0, LIST_BUF, 0) == 0);
    REQUIRE(r.readBytes(LIST_BUF, ENTRY_BYTES) == slotBytes(img, 1));
    REQUIRE(r.call(0, SYS_MC_LIST, 1, LIST_BUF, 0) == ERR_NOT_FOUND);
    fillBuf(r, 50);
    REQUIRE(load(r, "ok", 0x10000) == 50);
}

TEST_CASE("mc_load: names", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const std::string long32(32, 'N');
    const auto data = pattern(40, 9);
    McRom r;
    r.boot(bootFile("memcard.n32"), makeCard(16, { { GAME_ID, long32, 1, data } }));

    SECTION("32 bytes then 0: found") {
        fillBuf(r, 40);
        REQUIRE(load(r, long32, 100) == 40);
        REQUIRE(r.readBytes(LOAD_BUF, 40) == data);
    }

    SECTION("32 bytes then a non-0 byte: 33 characters, ARG, no mount") {
        std::vector<u8> n(32, 'N');
        n.push_back('N');
        n.push_back(0);
        r.writeBytes(LOAD_NAME, n);
        REQUIRE(r.call(0, SYS_MC_LOAD, LOAD_NAME, LOAD_BUF, 100, 0) == ERR_ARG);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("empty name: ARG") {
        REQUIRE(load(r, "", 100) == ERR_ARG);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
    }
}

TEST_CASE("mc_load: errors and their order", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    SECTION("no card: NO_CARD, buffer untouched") {
        McRom r;
        r.boot(bootFile("memcard.n32"));
        fillBuf(r, 16);
        REQUIRE(load(r, "x", 100) == ERR_NO_CARD);
        REQUIRE(r.readBytes(LOAD_BUF, 32) == std::vector<u8>(32, FILL));
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("unformatted card: FORMAT") {
        McRom r;
        r.boot(bootFile("memcard.n32"), std::vector<u8>(16u * 1024 * 1024, 0));
        REQUIRE(load(r, "x", 100) == ERR_FORMAT);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("bad src, good name: REFUSED, no mount") {
        McRom r;
        r.boot(bootFile("memcard.n32"), oneFileCard(10));
        REQUIRE(load(r, "x", 100, 3) == ERR_REFUSED);
        REQUIRE(load(r, "x", 100, 0xFFFF'FFFF) == ERR_REFUSED);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("bad src and bad name: ARG first") {
        McRom r;
        r.boot(bootFile("memcard.n32"), oneFileCard(10));
        REQUIRE(load(r, "", 100, 3) == ERR_ARG);
    }

    SECTION("game without an ID: NO_ID before the name is read") {
        McRom r;
        r.boot(memcardCart(0, {}), oneFileCard(10));
        REQUIRE(load(r, "x", 100) == ERR_NO_ID);
        REQUIRE(load(r, "", 100, 5) == ERR_NO_ID);
        REQUIRE(r.call(0, SYS_MC_LOAD, vc::ROMRAM_STATE, LOAD_BUF, 100, 0) == ERR_NO_ID);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
    }

    SECTION("a dirty card is checked before the lookup") {
        auto img = makeCard(16, { { GAME_ID, "a", 1, pattern(100, 1) }, { GAME_ID, "b", 1, pattern(50, 2) } });
        Edit e{ img };
        e.put8(0, 0, 1);
        e.dirty();
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(load(r, "a", 100) == ERR_NOT_FOUND);
        fillBuf(r, 50);
        REQUIRE(load(r, "b", 100) == 50);
    }

    SECTION("a name pointer the game cannot read: LOAD FAULT") {
        McRom r;
        r.boot(bootFile("memcard.n32"), oneFileCard(10));
        r.start(0, SYS_MC_LOAD, vc::ROMRAM_STATE, LOAD_BUF, 100, 0);
        expectCrash(r, "CAUSE  05  LOAD FAULT", vc::ROMRAM_STATE);
    }

    SECTION("a buffer the game cannot write: DMA REFUSED") {
        McRom r;
        r.boot(bootFile("memcard.n32"), oneFileCard(10));
        r.writeName(LOAD_NAME, "x");
        r.start(0, SYS_MC_LOAD, LOAD_NAME, vc::ROMRAM_STATE, 100, 0);
        expectCrash(r, "CAUSE  04  DMA REFUSED", vc::ROMRAM_STATE);
    }
}

//----- mc_save (0x101), mc_delete (0x103) (13 3.13, 3.15)

namespace
{

constexpr u32 SYS_MC_SAVE = 0x101;
constexpr u32 SYS_MC_DELETE = 0x103;
constexpr u32 SAVE_NAME = GAME_BUFFERS;
constexpr u32 SAVE_BUF = GAME_BUFFERS + 0x10000;
constexpr i32 ERR_FULL = -4;
constexpr i32 ERR_DIR_FULL = -5;
constexpr i32 ERR_CHANGED = -9;
constexpr i32 ERR_WP = -10;
constexpr i32 ERR_IO = -15;

// the data is copied to SAVE_BUF (nothing is copied when `copy` is false: the call must not read it)
i32 save(McRom& r, const std::string& name, u32 type, const std::vector<u8>& data, bool copy = true)
{
    r.writeName(SAVE_NAME, name);
    if (copy) {
        r.writeBytes(SAVE_BUF, data);
    }
    return r.call(0, SYS_MC_SAVE, SAVE_NAME, type, SAVE_BUF, static_cast<u32>(data.size()), 3000);
}

i32 del(McRom& r, const std::string& name)
{
    r.writeName(SAVE_NAME, name);
    return r.call(0, SYS_MC_DELETE, SAVE_NAME);
}

u32 freeBlocks(const std::vector<u8>& img, u32 dataStart = 19, u32 blocks = 4096)
{
    u32 n = 0;
    for (u32 b = dataStart; b < blocks; ++b) {
        n += img[FAT_OFF + 2 * b] == 0 && img[FAT_OFF + 2 * b + 1] == 0;
    }
    return n;
}

// after a change: one FLUSH, the image as expected, a clean card, the mutex free, the free count right
void expectChange(McRom& r, const std::vector<u8>& expected)
{
    const auto image = r.image();
    REQUIRE(image.size() == expected.size());
    REQUIRE(firstDiff(image, expected) == -1);
    REQUIRE(checkCard(image) == 0);
    REQUIRE(r.c.getMemcard().takeFlush());
    REQUIRE_FALSE(r.c.getMemcard().takeFlush());
    REQUIRE(r.read32(CR_MUTEX) == 0);
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);
    REQUIRE(r.read32(CR_CARD + CS_FREE) == freeBlocks(image));
}

// after a refused call: the card untouched, no FLUSH, the mutex free
void expectUntouched(McRom& r, const std::vector<u8>& img)
{
    REQUIRE(firstDiff(r.image(), img) == -1);
    REQUIRE_FALSE(r.c.getMemcard().takeFlush());
    REQUIRE(r.read32(CR_MUTEX) == 0);
}

} // namespace

TEST_CASE("mc_save: new files of every size, like n32card import", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const std::vector<std::pair<std::string, size_t>> files = {
        { "z0", 0 }, { "z1", 1 }, { "z4095", 4095 }, { "z4096", 4096 }, { "z4097", 4097 }, { "z64k", 65536 }
    };
    auto expected = cardWithFiles();
    McRom r;
    r.boot(bootFile("memcard.n32"), expected);

    u32 seed = 40;
    for (const auto& f : files) {
        INFO(f.first);
        const auto data = pattern(f.second, seed++);
        expected = importFile(expected, { GAME_ID, f.first, 1, data });
        REQUIRE(save(r, f.first, 1, data) == 0);
        expectChange(r, expected);
        fillBuf(r, f.second);
        REQUIRE(load(r, f.first, 65536) == static_cast<i32>(f.second));
        REQUIRE(r.readBytes(LOAD_BUF, static_cast<u32>(f.second)) == data);
        REQUIRE(exportFile(r.image(), GAME_ID, f.first).value() == data);
    }
}

TEST_CASE("mc_save: replacing a file, smaller then larger, like n32card import", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto expected = makeCard(16, { { GAME_ID, "a", 1, pattern(8192, 1) },
                                   { GAME_ID, "x", 1, pattern(5000, 2) },
                                   { 0x0123'4567'89AB'CDEFull, "x", 1, pattern(4096, 3) },
                                   { GAME_ID, "b", 2, pattern(10, 4) } });
    McRom r;
    r.boot(bootFile("memcard.n32"), expected);

    const std::vector<size_t> sizes = { 100, 20000, 0, 4096, 9000 };
    u32 seed = 50;
    for (size_t n : sizes) {
        INFO(n);
        const auto data = pattern(n, seed++);
        expected = importFile(expected, { GAME_ID, "x", 3, data });
        REQUIRE(save(r, "x", 3, data) == 0);
        expectChange(r, expected);
        fillBuf(r, n);
        REQUIRE(load(r, "x", 65536) == static_cast<i32>(n));
        REQUIRE(r.readBytes(LOAD_BUF, static_cast<u32>(n)) == data);
    }
    REQUIRE(exportFile(r.image(), 0x0123'4567'89AB'CDEFull, "x").value() == pattern(4096, 3));
}

TEST_CASE("mc_save: types 4, 0x80 and 0xFF are accepted, bad types are ARG", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = cardWithFiles();
    SECTION("accepted") {
        auto expected = start;
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        for (u32 t : { 4u, 0x80u, 0xFFu }) {
            INFO(t);
            const auto data = pattern(300, t);
            expected = importFile(expected, { GAME_ID, "t" + std::to_string(t), static_cast<u8>(t), data });
            REQUIRE(save(r, "t" + std::to_string(t), t, data) == 0);
            expectChange(r, expected);
        }
    }

    SECTION("refused: nothing mounted, nothing written") {
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        for (u32 t : { 0u, 5u, 0x7Fu, 0x100u, 0x101u, 0x180u, 0xFFFF'FF80u, 0xFFFF'FFFFu, 0x8000'0001u }) {
            INFO(t);
            REQUIRE(save(r, "t", t, pattern(10, 1)) == ERR_ARG);
            REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
            expectUntouched(r, start);
        }
    }
}

TEST_CASE("mc_delete: like n32card rm; a missing file is NOT_FOUND", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto expected = makeCard(16, { { GAME_ID, "a", 1, pattern(8192, 1) },
                                   { GAME_ID, "b", 1, pattern(5000, 2) },
                                   { 0x0123'4567'89AB'CDEFull, "b", 1, pattern(4096, 3) },
                                   { GAME_ID, "e", 1, {} },
                                   { GAME_ID, "c", 2, pattern(10, 4) } });
    McRom r;
    r.boot(bootFile("memcard.n32"), expected);

    REQUIRE(del(r, "nope") == ERR_NOT_FOUND);
    expectUntouched(r, expected);
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);

    for (const char* name : { "b", "e", "a" }) {
        INFO(name);
        expected = removeFile(expected, GAME_ID, name);
        REQUIRE(del(r, name) == 0);
        expectChange(r, expected);
        REQUIRE(del(r, name) == ERR_NOT_FOUND);
        expectUntouched(r, expected);
        REQUIRE(load(r, name, 100) == ERR_NOT_FOUND);
    }
    REQUIRE(exportFile(r.image(), 0x0123'4567'89AB'CDEFull, "b").value() == pattern(4096, 3));

    // the freed slot and blocks are the next ones used
    const auto data = pattern(9000, 9);
    expected = importFile(expected, { GAME_ID, "n", 1, data });
    REQUIRE(save(r, "n", 1, data) == 0);
    expectChange(r, expected);
}

TEST_CASE("mc_save, mc_delete: write-protected card", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = cardWithFiles();
    McRom r;
    r.boot(bootFile("memcard.n32"), start, true);
    REQUIRE(save(r, "new", 1, pattern(100, 1)) == ERR_WP);
    expectUntouched(r, start);
    REQUIRE(save(r, "SAVE1", 1, pattern(100, 1)) == ERR_WP);
    expectUntouched(r, start);
    REQUIRE(del(r, "SAVE1") == ERR_WP);
    expectUntouched(r, start);
    REQUIRE(del(r, "nope") == ERR_WP);
    expectUntouched(r, start);
    REQUIRE(save(r, "new", 0, pattern(100, 1)) == ERR_ARG);
    REQUIRE(save(r, "new", 0x100, pattern(100, 1)) == ERR_ARG);
    REQUIRE(save(r, "", 1, pattern(100, 1)) == ERR_ARG);
    expectUntouched(r, start);
    REQUIRE(r.read32(CR_CARD + CS_WP) == 1);
}

TEST_CASE("mc_save: FULL counts the blocks of the old file as used", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    SECTION("a new file one block too big, and a length of 4 GiB - 1") {
        const auto start = makeCard(16, { { GAME_ID, "seven", 1, pattern(7 * 4096, 1) } });
        REQUIRE(freeBlocks(start) == 4070);
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        REQUIRE(save(r, "big", 1, std::vector<u8>(4071u * 4096u), false) == ERR_FULL);
        expectUntouched(r, start);
        REQUIRE(r.read32(CR_CARD + CS_FREE) == 4070);
        r.writeName(SAVE_NAME, "big");
        REQUIRE(r.call(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, 0xFFFF'FFFFu) == ERR_FULL);
        expectUntouched(r, start);
        REQUIRE(r.call(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, 0xFFFF'F001u) == ERR_FULL);
        REQUIRE(r.call(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, 0x8000'0000u) == ERR_FULL);
        expectUntouched(r, start);
    }

    SECTION("a replace: the old file's 10 blocks stay used, 15 free") {
        auto start = makeCard(16, { { GAME_ID, "x", 1, pattern(10 * 4096, 1) },
                                    { GAME_ID, "filler", 1, pattern(4052u * 4096u, 2) } });
        REQUIRE(freeBlocks(start) == 15);
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        REQUIRE(save(r, "x", 1, std::vector<u8>(16u * 4096u), false) == ERR_FULL);
        expectUntouched(r, start);
        REQUIRE(save(r, "x", 1, std::vector<u8>(15u * 4096u + 1u), false) == ERR_FULL);
        expectUntouched(r, start);

        const auto data = pattern(15 * 4096, 3);       // exactly the 15 free blocks
        const auto expected = importFile(start, { GAME_ID, "x", 1, data });
        REQUIRE(save(r, "x", 1, data) == 0);
        expectChange(r, expected);
        REQUIRE(r.read32(CR_CARD + CS_FREE) == 10);
    }
}

TEST_CASE("mc_save: a length of 0 never touches the buffer", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = cardWithFiles();
    const auto expected = importFile(start, { GAME_ID, "empty", 1, {} });
    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    r.writeName(SAVE_NAME, "empty");
    REQUIRE(r.call(0, SYS_MC_SAVE, SAVE_NAME, 1, 0x0020'8000, 0) == 0);
    expectChange(r, expected);
}

TEST_CASE("mc_save: DIR_FULL with 1,024 entries", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    // 1,024 empty files written into the directory (made by hand: one n32card import each is too slow)
    auto card = makeCard(16, {});
    Edit e{ card };
    for (u32 slot = 0; slot < 1024; ++slot) {
        e.put8(slot, 0, 2);
        e.put8(slot, 1, 1);
        e.put32(slot, 0x08, 0xAAAA'0000u + slot);
        e.put32(slot, 0x0C, 0x5555'0000u);
        e.put32(slot, 0x10, slot + 1);
        e.name(slot, "f" + std::to_string(slot));
    }
    put32le(card, 0x1C, 1025);
    e.dirty(false);
    std::string report;
    REQUIRE(checkCard(card, &report) == 0);

    McRom r;
    r.boot(bootFile("memcard.n32"), card);
    REQUIRE(save(r, "new", 1, pattern(100, 1)) == ERR_DIR_FULL);
    expectUntouched(r, card);
    REQUIRE(save(r, "new", 1, {}) == ERR_DIR_FULL);
    expectUntouched(r, card);
    r.writeName(SAVE_NAME, "new");
    REQUIRE(r.call(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, 0xFFFF'FFFFu) == ERR_FULL);     // FULL comes first

    // a replace needs a free entry too (the old one stays until the commit)
    r.writeName(SAVE_NAME, "f5");
    REQUIRE(r.call(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, 0) == ERR_DIR_FULL);
    expectUntouched(r, card);
}

TEST_CASE("mc_save, mc_delete: arguments and their order", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = cardWithFiles();
    SECTION("game without an ID: NO_ID before anything") {
        McRom r;
        r.boot(memcardCart(0, {}), start);
        REQUIRE(save(r, "x", 1, pattern(10, 1)) == ERR_NO_ID);
        REQUIRE(save(r, "", 0, pattern(10, 1)) == ERR_NO_ID);
        REQUIRE(del(r, "SAVE1") == ERR_NO_ID);
        REQUIRE(r.call(0, SYS_MC_DELETE, vc::ROMRAM_STATE) == ERR_NO_ID);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
        expectUntouched(r, start);
    }

    SECTION("names: 32 bytes accepted, 33 and empty refused, no mount") {
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        const std::string n32(32, 'n');
        auto expected = importFile(start, { GAME_ID, n32, 1, pattern(5, 1) });
        REQUIRE(save(r, n32, 1, pattern(5, 1)) == 0);
        expectChange(r, expected);

        REQUIRE(save(r, std::string(33, 'n'), 1, pattern(5, 1)) == ERR_ARG);
        REQUIRE(save(r, "", 1, pattern(5, 1)) == ERR_ARG);
        REQUIRE(save(r, "", 0, pattern(5, 1)) == ERR_ARG);
        REQUIRE(del(r, std::string(33, 'n')) == ERR_ARG);
        REQUIRE(del(r, "") == ERR_ARG);
        expectUntouched(r, expected);
        REQUIRE(del(r, n32) == 0);
        expectChange(r, removeFile(expected, GAME_ID, n32));
    }

    SECTION("bad arguments never mount") {
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        REQUIRE(save(r, "", 1, pattern(5, 1)) == ERR_ARG);
        REQUIRE(save(r, "x", 9, pattern(5, 1)) == ERR_ARG);
        REQUIRE(del(r, "") == ERR_ARG);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
    }

    SECTION("no card, unformatted card") {
        McRom r;
        r.boot(bootFile("memcard.n32"));
        REQUIRE(save(r, "x", 1, pattern(5, 1)) == ERR_NO_CARD);
        REQUIRE(del(r, "x") == ERR_NO_CARD);
        REQUIRE(r.read32(CR_MUTEX) == 0);
        McRom u;
        u.boot(bootFile("memcard.n32"), std::vector<u8>(16u * 1024 * 1024, 0));
        REQUIRE(save(u, "x", 1, pattern(5, 1)) == ERR_FORMAT);
        REQUIRE(del(u, "x") == ERR_FORMAT);
        REQUIRE(u.read32(CR_MUTEX) == 0);
    }

    SECTION("a dirty card is checked first, then the change is made on the repaired card") {
        auto img = start;
        Edit e{ img };
        e.put8(1, 0, 1);                        // SAVE2 half written
        e.dirty();
        const auto repaired = fixCard(img);
        const auto expected = importFile(repaired, { GAME_ID, "SAVE1", 1, pattern(7000, 1) });
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(save(r, "SAVE1", 1, pattern(7000, 1)) == 0);
        expectChange(r, expected);
    }

    SECTION("a buffer the game cannot read: DMA REFUSED") {
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        r.writeName(SAVE_NAME, "x");
        r.start(0, SYS_MC_SAVE, SAVE_NAME, 1, vc::ROMRAM_STATE, 10);
        expectCrash(r, "CAUSE  03  DMA REFUSED", vc::ROMRAM_STATE);
    }

    SECTION("a name pointer the game cannot read: LOAD FAULT") {
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        r.start(0, SYS_MC_SAVE, vc::ROMRAM_STATE, 1, SAVE_BUF, 10);
        expectCrash(r, "CAUSE  05  LOAD FAULT", vc::ROMRAM_STATE);
    }
}

TEST_CASE("mc_save: the dirty flag set at the start of a change stays set", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = cardWithFiles();
    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    callInfo(r);
    r.c.getMemory().write32(CR_CARD + CS_WAS_DIRTY, 1);       // as if the flag were set at the start (B2: open handles)

    auto expected = importFile(start, { GAME_ID, "n", 1, pattern(6000, 1) });
    Edit e{ expected };
    e.dirty();
    REQUIRE(save(r, "n", 1, pattern(6000, 1)) == 0);
    REQUIRE(firstDiff(r.image(), expected) == -1);
    REQUIRE(r.c.getMemcard().takeFlush());

    auto expected2 = removeFile(start, GAME_ID, "SAVE1");
    Edit e2{ expected2 };
    e2.dirty();
    McRom d;
    d.boot(bootFile("memcard.n32"), start);
    callInfo(d);
    d.c.getMemory().write32(CR_CARD + CS_WAS_DIRTY, 1);
    REQUIRE(del(d, "SAVE1") == 0);
    REQUIRE(firstDiff(d.image(), expected2) == -1);
    REQUIRE(d.c.getMemcard().takeFlush());
    REQUIRE(d.read32(CR_MUTEX) == 0);
}

TEST_CASE("mc_save, mc_delete: the card removed during the writes", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = cardWithFiles();
    for (int frames : { 0, 1, 2, 4 }) {
        INFO(frames);
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        callInfo(r);
        r.writeName(SAVE_NAME, "big");
        r.writeBytes(SAVE_BUF, pattern(400 * 4096, 7));
        r.start(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, 400 * 4096);
        for (int f = 0; f < frames; ++f) {
            r.c.runFrame();
        }
        REQUIRE_FALSE(r.done(0));
        const bool swap = (frames & 1) != 0;       // swapped or removed: both CHANGED (13 3.15)
        if (swap) {
            REQUIRE(r.c.getMemcard().queueInsert(start.data(), start.size(), false));
        } else {
            r.c.getMemcard().queueRemove();
        }
        for (int f = 0; f < 3000 && !r.done(0); ++f) {
            r.c.runFrame();
        }
        REQUIRE(r.done(0));
        REQUIRE(r.result(0) == ERR_CHANGED);
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
    }
}

TEST_CASE("mc_save: two threads, one after the other", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = cardWithFiles();
    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    const auto d1 = pattern(9000, 1);
    const auto d2 = pattern(5000, 2);
    r.writeName(SAVE_NAME, "t0");
    r.writeName(SAVE_NAME + 0x100, "t1");
    r.writeBytes(SAVE_BUF, d1);
    r.writeBytes(SAVE_BUF + 0x10000, d2);
    r.start(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, 9000);
    r.start(1, SYS_MC_SAVE, SAVE_NAME + 0x100, 1, SAVE_BUF + 0x10000, 5000);
    for (int f = 0; f < 3000 && !(r.done(0) && r.done(1)); ++f) {
        r.c.runFrame();
    }
    REQUIRE(r.done(0));
    REQUIRE(r.done(1));
    REQUIRE(r.result(0) == 0);
    REQUIRE(r.result(1) == 0);
    const auto image = r.image();
    REQUIRE(checkCard(image) == 0);
    REQUIRE(exportFile(image, GAME_ID, "t0").value() == d1);
    REQUIRE(exportFile(image, GAME_ID, "t1").value() == d2);
    REQUIRE(r.read32(CR_MUTEX) == 0);
}

TEST_CASE("mc_save: a call that waits for the mutex leaves the name of the running save alone", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = cardWithFiles();
    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    const auto data = pattern(40 * 4096, 5);
    r.writeName(SAVE_NAME, "saved");
    r.writeName(SAVE_NAME + 0x100, "SAVE1");
    r.writeBytes(SAVE_BUF, data);
    r.start(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, 40 * 4096);
    for (int f = 0; f < 2; ++f) {
        r.c.runFrame();
    }
    REQUIRE_FALSE(r.done(0));
    r.start(1, SYS_MC_LOAD, SAVE_NAME + 0x100, GAME_BUFFERS + 0x80000, 100, 0);      // reads another name while the save runs
    for (int f = 0; f < 3000 && !(r.done(0) && r.done(1)); ++f) {
        r.c.runFrame();
    }
    REQUIRE(r.done(0));
    REQUIRE(r.done(1));
    REQUIRE(r.result(0) == 0);
    REQUIRE(r.result(1) == 1);
    const auto image = r.image();
    std::string rep;
    const int chk = checkCard(image, &rep);
    INFO(rep);
    REQUIRE(chk == 0);
    REQUIRE(exportFile(image, GAME_ID, "saved").value() == data);
    REQUIRE(exportFile(image, GAME_ID, "SAVE1").value() == std::vector<u8>(1, 0x11));
}

//----- robustness (13 5): crashes, card changes, threads, stacks

namespace
{

constexpr u32 TRAP_FRAME_BYTES = 128;

// runs the machine to the end of the call of `mailbox`, stopping at the end of each card command; after each
// WRITE end `onWrite(k)` (k from 1) is called, it returns false to stop. Returns the number of WRITEs seen
template <class F>
int stepWrites(McRom& r, u32 mailbox, F&& onWrite)
{
    auto& card = r.c.getMemcard();
    int writes = 0;
    for (long i = 0; i < 600000 && !r.done(mailbox); ++i) {
        const u32 cmd = card.runningCommand();
        if (cmd == 0) {
            r.c.run(100);
            continue;
        }
        const u64 end = card.nextEndCycle();
        const u64 now = r.c.getTotalCycles();
        r.c.run(end > now ? static_cast<u32>(end - now) : 1);
        while (card.isBusy() && card.runningCommand() == cmd) {
            r.c.run(1);
        }
        if (cmd == vc::MC_CMD_WRITE) {
            ++writes;
            if (!onWrite(writes)) {
                break;
            }
        }
    }
    return writes;
}

// the machine after a reset on the card `image` (modelled by a fresh console: a reset re-runs mc_boot_init): boots, mounts (check, repair) with mc_info; returns the card
std::vector<u8> remount(const std::vector<u8>& image)
{
    McRom r;
    r.boot(bootFile("memcard.n32"), image);
    callInfo(r);
    return r.image();
}

using OptData = std::optional<std::vector<u8>>;

using Step = std::function<void(McRom&)>;      // starts a call on mailbox 0

struct SeqRun
{
    int writes = 0;                 // WRITEs of the whole sequence
    std::vector<u8> last;           // the remounted card after the last WRITE
    std::vector<i32> results;       // the result of each call
    std::vector<u8> finalImage;     // the card at the end of the sequence
};

// a crash after each WRITE of a sequence of calls: `begin` of each step starts the call, the card is remounted by a fresh console after
// every WRITE (k from 1, over the whole sequence) and `check(image, k)` looks at it. Every call ends with its own result
SeqRun crashAfterEachWriteOf(McRom& r, const std::vector<Step>& steps, const std::function<void(const std::vector<u8>&, int)>& check)
{
    SeqRun run;
    bool first = true;
    for (const auto& begin : steps) {
        if (!first) {
            r.c.runFrame();         // the worker sleeps until the next vblank: the call starts right after it, as for the first one
        }
        first = false;
        begin(r);
        const int before = run.writes;
        run.writes += stepWrites(r, 0, [&](int k) {
            INFO("crash after WRITE " << before + k);
            const auto image = remount(r.image());
            std::string rep;
            const int chk = checkCard(image, &rep);
            INFO(rep);
            REQUIRE(chk == 0);
            check(image, before + k);
            run.last = image;
            return true;
        });
        for (int f = 0; f < 600 && !r.done(0); ++f) {
            r.c.runFrame();
        }
        REQUIRE(r.done(0));
        run.results.push_back(r.result(0));
    }
    run.finalImage = r.image();
    return run;
}

// the same for one call: the file `name` is `oldData` or `newData`, the file "keep" is untouched; the last WRITE leaves the new state.
// Returns the number of WRITEs
int crashAfterEachWrite(const std::vector<u8>& start, const Step& begin, const std::string& name,
                        const OptData& oldData, const OptData& newData, const std::vector<u8>& keep)
{
    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    const auto run = crashAfterEachWriteOf(r, { begin }, [&](const std::vector<u8>& image, int) {
        const auto file = exportFile(image, GAME_ID, name);
        REQUIRE((file == oldData || file == newData));
        REQUIRE(exportFile(image, GAME_ID, "keep").value() == keep);
    });
    REQUIRE(exportFile(run.last, GAME_ID, name) == newData);       // the last WRITE leaves the new state
    REQUIRE(run.results[0] == 0);
    REQUIRE(exportFile(run.finalImage, GAME_ID, name) == newData);
    return run.writes;
}

} // namespace

TEST_CASE("robustness: crash after each block write of a save", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto oldData = pattern(3 * 4096, 1);
    const auto keep = pattern(5000, 9);
    const auto start = makeCard(16, { { GAME_ID, "f", 1, oldData }, { GAME_ID, "keep", 1, keep } });

    SECTION("replace f (3 blocks) with 2 blocks")
    {
        const auto newData = pattern(2 * 4096, 2);
        const int n = crashAfterEachWrite(start, [&](McRom& r) {
            r.writeName(SAVE_NAME, "f");
            r.writeBytes(SAVE_BUF, newData);
            r.start(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, static_cast<u32>(newData.size()));
        }, "f", oldData, newData, keep);
        REQUIRE(n == 8);
    }

    SECTION("new file g")
    {
        const auto newData = pattern(2 * 4096 + 100, 3);
        const int n = crashAfterEachWrite(start, [&](McRom& r) {
            r.writeName(SAVE_NAME, "g");
            r.writeBytes(SAVE_BUF, newData);
            r.start(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, static_cast<u32>(newData.size()));
        }, "g", std::nullopt, newData, keep);
        REQUIRE(n > 4);
    }

    SECTION("mc_delete of f")
    {
        const int n = crashAfterEachWrite(start, [&](McRom& r) {
            r.writeName(SAVE_NAME, "f");
            r.start(0, SYS_MC_DELETE, SAVE_NAME);
        }, "f", oldData, std::nullopt, keep);
        REQUIRE(n > 2);
    }
}

TEST_CASE("robustness: card swapped or removed during a save", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto oldData = pattern(3 * 4096, 1);
    const auto start = makeCard(16, { { GAME_ID, "f", 1, oldData } });
    const auto cardB = cardWithFiles();
    const auto big = pattern(64 * 1024, 4);

    for (const std::string name : { "f", "g" }) {
        INFO(name);
        const OptData before = name == "f" ? OptData(oldData) : std::nullopt;

        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        r.writeName(SAVE_NAME, name);
        r.writeBytes(SAVE_BUF, big);

        SECTION("swapped for another card")
        {
            r.start(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, static_cast<u32>(big.size()));
            stepWrites(r, 0, [&](int k) {
                if (k == 3) {
                    REQUIRE(r.c.getMemcard().queueInsert(cardB.data(), cardB.size(), false));
                    r.c.getMemcard().frameBoundary();       // the boundary of a frame that ends between two commands
                    return false;
                }
                return true;
            });
            for (int f = 0; f < 600 && !r.done(0); ++f) {
                r.c.runFrame();
            }
            REQUIRE(r.done(0));
            REQUIRE(r.result(0) == ERR_CHANGED);
            REQUIRE(r.read32(CR_MUTEX) == 0);
            REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);

            const auto* removed = r.c.getMemcard().takeRemoved();
            REQUIRE(removed != nullptr);
            const auto fixed = fixCard(*removed);
            REQUIRE(checkCard(fixed) == 0);
            REQUIRE(exportFile(fixed, GAME_ID, name) == before);

            REQUIRE(firstDiff(r.image(), cardB) == -1);
            const auto info = callInfo(r);
            REQUIRE(info[0] == 3);
            REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);
            REQUIRE(firstDiff(r.image(), cardB) == -1);
        }

        SECTION("removed, then put back")
        {
            r.start(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, static_cast<u32>(big.size()));
            stepWrites(r, 0, [&](int k) {
                if (k == 3) {
                    r.c.getMemcard().queueRemove();
                    r.c.getMemcard().frameBoundary();
                    return false;
                }
                return true;
            });
            for (int f = 0; f < 600 && !r.done(0); ++f) {
                r.c.runFrame();
            }
            REQUIRE(r.done(0));
            REQUIRE(r.result(0) == ERR_CHANGED);
            REQUIRE(r.read32(CR_MUTEX) == 0);
            REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);

            const auto* removed = r.c.getMemcard().takeRemoved();
            REQUIRE(removed != nullptr);
            const std::vector<u8> back = *removed;
            REQUIRE(r.c.getMemcard().queueInsert(back.data(), back.size(), false));
            for (int f = 0; f < 3; ++f) {
                r.c.runFrame();
            }
            callInfo(r);
            const auto image = r.image();
            REQUIRE(checkCard(image) == 0);
            REQUIRE(exportFile(image, GAME_ID, name) == before);
        }
    }
}

TEST_CASE("robustness: two threads save at once", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithFiles());
    const auto a = pattern(40 * 1024, 11);
    const auto b = pattern(40 * 1024, 12);
    r.writeName(SAVE_NAME, "a");
    r.writeName(SAVE_NAME + 0x100, "b");
    r.writeBytes(SAVE_BUF, a);
    r.writeBytes(SAVE_BUF + 0x10000, b);
    r.start(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, static_cast<u32>(a.size()));
    r.start(1, SYS_MC_SAVE, SAVE_NAME + 0x100, 1, SAVE_BUF + 0x10000, static_cast<u32>(b.size()));
    for (int f = 0; f < 3000 && !(r.done(0) && r.done(1)); ++f) {
        r.c.runFrame();
    }
    REQUIRE(r.done(0));
    REQUIRE(r.done(1));
    REQUIRE(r.result(0) == 0);
    REQUIRE(r.result(1) == 0);
    const auto image = r.image();
    std::string rep;
    const int chk = checkCard(image, &rep);
    INFO(rep);
    REQUIRE(chk == 0);
    REQUIRE(exportFile(image, GAME_ID, "a").value() == a);
    REQUIRE(exportFile(image, GAME_ID, "b").value() == b);
    REQUIRE(r.read32(CR_MUTEX) == 0);
}

TEST_CASE("robustness: a broken stack canary during a save", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto oldData = pattern(3 * 4096, 1);
    const auto start = makeCard(16, { { GAME_ID, "f", 1, oldData } });
    const auto big = pattern(64 * 1024, 4);

    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    r.writeName(SAVE_NAME, "f");
    r.writeBytes(SAVE_BUF, big);
    r.start(1, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, static_cast<u32>(big.size()));
    stepWrites(r, 1, [&](int) {
        REQUIRE(r.read32(vc::STACK_BOTTOM(1)) == vc::STACK_CANARY_VALUE);
        r.c.getMemory().write32(vc::STACK_BOTTOM(1), 0);
        return false;
    });
    for (int frame = 0; frame < 10; ++frame) {
        r.c.runFrame();
    }
    const u16* fb = r.c.getFramebuffer();
    const auto& mem = r.c.getMemory();
    REQUIRE(vc::readScreenText(fb, 0, mem) == "SYSTEM ERROR");
    REQUIRE(vc::readScreenText(fb, 1, mem) == "CAUSE  26  STACK OVERFLOW");

    const auto image = remount(r.image());
    std::string rep;
    const int chk = checkCard(image, &rep);
    INFO(rep);
    REQUIRE(chk == 0);
    const auto file = exportFile(image, GAME_ID, "f");
    REQUIRE((file == OptData(oldData) || file == OptData(big)));
}

TEST_CASE("robustness: kernel stack depth of a save", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto start = cardWithFiles();
    Edit e{ start };
    e.dirty();
    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    const u32 base = vc::ROMRAM_KSTACKS;
    const u32 limit = vc::KSTACK_TOP(0) - TRAP_FRAME_BYTES;
    for (u32 a = base; a < limit; a += 4) {
        r.c.getMemory().write32(a, 0xDEAD'BEEF);
    }
    const auto big = pattern(64 * 1024, 4);
    REQUIRE(save(r, "SAVE1", 1, big) == 0);
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);
    u32 intact = 0;
    while (base + intact < limit && r.read32(base + intact) == 0xDEAD'BEEF) {
        intact += 4;
    }
    INFO(intact);
    REQUIRE(intact >= 1024);
}

TEST_CASE("robustness: a card removed in the middle of mc_load", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const u32 size = 300 * 4096;
    const auto start = makeCard(16, { { GAME_ID, "big", 1, pattern(size, 3) } });
    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    r.writeName(LOAD_NAME, "big");
    r.start(0, SYS_MC_LOAD, LOAD_NAME, LOAD_BUF, size, 0);
    for (int f = 0; f < 2; ++f) {
        r.c.runFrame();
    }
    REQUIRE_FALSE(r.done(0));
    r.c.getMemcard().queueRemove();
    for (int f = 0; f < 3000 && !r.done(0); ++f) {
        r.c.runFrame();
    }
    REQUIRE(r.done(0));
    REQUIRE(r.result(0) == ERR_CHANGED);
    REQUIRE(r.read32(CR_MUTEX) == 0);
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
    REQUIRE(load(r, "big", size) == ERR_NO_CARD);
}

TEST_CASE("robustness: write-protected card, mc_save of 0xFFFFFFFF bytes is WP", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = cardWithFiles();
    McRom r;
    r.boot(bootFile("memcard.n32"), start, true);
    r.writeName(SAVE_NAME, "n");
    REQUIRE(r.call(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, 0xFFFF'FFFF, 3000) == ERR_WP);
    expectUntouched(r, start);
}

TEST_CASE("robustness: a game buffer refused after the first block", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = makeCard(16, { { GAME_ID, "x", 1, pattern(2 * 4096, 5) } });
    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    const u32 buf = GAME_BUFFERS + 0x1F'F000;       // block 0 in the .bss, block 1 above it
    r.writeName(LOAD_NAME, "x");
    r.start(0, SYS_MC_LOAD, LOAD_NAME, buf, 2 * 4096, 0);
    for (int f = 0; f < 600 && !r.done(0); ++f) {
        r.c.runFrame();
    }
    expectCrash(r, "CAUSE  04  DMA REFUSED", buf + 4096);
}

//----- mc_create (0x105), mc_write (0x106): handles and streams (13 3.15)

namespace
{

// the blocks of the chain of a handle in the FAT cache; the last link must be FAT_END
std::vector<u32> handleChain(const McRom& r, u32 h)
{
    std::vector<u32> chain;
    u32 b = handleField(const_cast<McRom&>(r), h, HS_FIRST);
    while (b != 0 && b != 0xFFFF && chain.size() < 5000) {
        chain.push_back(b);
        b = r.c.getMemory().read16(CR_FAT + 2 * b);
    }
    REQUIRE(b == 0xFFFF);
    return chain;
}

// a 16 MiB card with `entries` empty files (made by hand), the directory otherwise full
std::vector<u8> cardWithEntries(u32 entries)
{
    auto card = makeCard(16, {});
    Edit e{ card };
    for (u32 slot = 0; slot < entries; ++slot) {
        e.put8(slot, 0, 2);
        e.put8(slot, 1, 1);
        e.put32(slot, 0x08, 0xAAAA'0000u + slot);
        e.put32(slot, 0x0C, 0x5555'0000u);
        e.put32(slot, 0x10, slot + 1);
        e.name(slot, "f" + std::to_string(slot));
    }
    put32le(card, 0x1C, entries + 1);
    e.dirty(false);
    REQUIRE(checkCard(card) == 0);
    return card;
}

std::vector<u8> sliceOf(const std::vector<u8>& v, size_t from, size_t n)
{
    return std::vector<u8>(v.begin() + static_cast<long>(from), v.begin() + static_cast<long>(from + n));
}

} // namespace

TEST_CASE("mc_create: a handle, the dirty header, a reserved slot", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = cardWithFiles();
    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    REQUIRE(create(r, "strm", 4) == 0);
    REQUIRE(r.read32(CR_MUTEX) == 0);
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);

    REQUIRE(handleField(r, 0, HS_MODE) == 1);
    REQUIRE(handleField(r, 0, HS_STALE) == 0);
    REQUIRE(handleField(r, 0, HS_SLOT) == 3);              // the lowest free slot
    REQUIRE(handleField(r, 0, HS_SIZE) == 0);
    REQUIRE(handleField(r, 0, HS_FIRST) == 0);
    REQUIRE(handleField(r, 0, HS_LAST) == 0);
    REQUIRE(handleField(r, 0, HS_CRC) == 0);
    REQUIRE(handleField(r, 0, HS_TYPE) == 4);
    REQUIRE(r.readBytes(CR_HANDLES + HS_NAME, 5) == std::vector<u8>{ 's', 't', 'r', 'm', 0 });
    REQUIRE(handleField(r, 1, HS_MODE) == 0);

    // the card: the dirty flag is on it (step 1), the slot is not valid on it, nothing else changed
    const auto image = r.image();
    REQUIRE((image[6] & 1) == 1);
    REQUIRE(image[DIR_OFF + 3 * ENTRY_BYTES] <= 1);
    REQUIRE(lsCard(image).find("strm") == std::string::npos);
    REQUIRE(r.read32(CR_DIR + 3 * ENTRY_BYTES) == 1);      // ENT_WRITING in the cache (byte 0)
    REQUIRE(r.read32(CR_CARD + CS_DIRTY_SET) == 0);        // not touched: nothing to flush
    auto expected = start;
    expected[6] |= 1;
    for (size_t i = 0x7C; i < 0x80; ++i) {
        expected[i] = image[i];                            // the header CRC
    }
    REQUIRE(firstDiff(image, expected) == -1);
}

TEST_CASE("mc_create: four handles, then NO_HANDLE before any card access", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = cardWithFiles();
    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    for (u32 h = 0; h < 4; ++h) {
        REQUIRE(create(r, "s" + std::to_string(h)) == static_cast<i32>(h));
        REQUIRE(handleField(r, h, HS_SLOT) == 3 + h);
    }
    REQUIRE(create(r, "s4") == ERR_NO_HANDLE);
    REQUIRE(r.read32(CR_MUTEX) == 0);
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);

    // no card: the fifth is still NO_HANDLE (no mount, so no stale either)
    r.c.getMemcard().queueRemove();
    for (int f = 0; f < 3; ++f) {
        r.c.runFrame();
    }
    REQUIRE(create(r, "s4") == ERR_NO_HANDLE);
    REQUIRE(handleField(r, 0, HS_STALE) == 0);
    REQUIRE(handleField(r, 3, HS_STALE) == 0);
}

TEST_CASE("mc_create: errors and their order", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = cardWithFiles();
    SECTION("game without an ID: NO_ID before anything") {
        McRom r;
        r.boot(memcardCart(0, {}), start);
        REQUIRE(create(r, "x") == ERR_NO_ID);
        REQUIRE(create(r, "", 0) == ERR_NO_ID);
        REQUIRE(r.call(0, SYS_MC_CREATE, vc::ROMRAM_STATE, 1) == ERR_NO_ID);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
        expectUntouched(r, start);
    }

    SECTION("name, then type: ARG, no mount") {
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        REQUIRE(create(r, "") == ERR_ARG);
        REQUIRE(create(r, std::string(33, 'n')) == ERR_ARG);
        REQUIRE(create(r, "x", 0) == ERR_ARG);
        REQUIRE(create(r, "x", 5) == ERR_ARG);
        REQUIRE(create(r, "x", 0x7F) == ERR_ARG);
        REQUIRE(create(r, "x", 0x100) == ERR_ARG);
        REQUIRE(create(r, "", 0) == ERR_ARG);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
        expectUntouched(r, start);
        REQUIRE(create(r, std::string(32, 'n'), 0xFF) == 0);
    }

    SECTION("a bad argument comes before NO_HANDLE") {
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        for (u32 h = 0; h < 4; ++h) {
            REQUIRE(create(r, "s" + std::to_string(h)) == static_cast<i32>(h));
        }
        REQUIRE(create(r, "", 1) == ERR_ARG);
        REQUIRE(create(r, "x", 0) == ERR_ARG);
        REQUIRE(create(r, "x", 1) == ERR_NO_HANDLE);
    }

    SECTION("write-protected card: WP, the image unchanged, no handle") {
        McRom r;
        r.boot(bootFile("memcard.n32"), start, true);
        REQUIRE(create(r, "x") == ERR_WP);
        expectUntouched(r, start);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
        REQUIRE(create(r, "x", 0) == ERR_ARG);
    }

    SECTION("no card, unformatted card") {
        McRom r;
        r.boot(bootFile("memcard.n32"));
        REQUIRE(create(r, "x") == ERR_NO_CARD);
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
        McRom u;
        u.boot(bootFile("memcard.n32"), std::vector<u8>(16u * 1024 * 1024, 0));
        REQUIRE(create(u, "x") == ERR_FORMAT);
        REQUIRE(u.read32(CR_MUTEX) == 0);
    }

    SECTION("a buffer the game cannot read for the name: LOAD FAULT") {
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        r.start(0, SYS_MC_CREATE, vc::ROMRAM_STATE, 1);
        expectCrash(r, "CAUSE  05  LOAD FAULT", vc::ROMRAM_STATE);
    }
}

TEST_CASE("mc_create: DIR_FULL with 1,024 entries, the last slot with 1,023", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    SECTION("1,024 entries") {
        const auto card = cardWithEntries(1024);
        McRom r;
        r.boot(bootFile("memcard.n32"), card);
        REQUIRE(create(r, "new") == ERR_DIR_FULL);
        expectUntouched(r, card);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
    }

    SECTION("1,023 entries: the first create takes the last slot, the second is DIR_FULL") {
        const auto card = cardWithEntries(1023);
        McRom r;
        r.boot(bootFile("memcard.n32"), card);
        REQUIRE(create(r, "a") == 0);
        REQUIRE(handleField(r, 0, HS_SLOT) == 1023);
        REQUIRE(create(r, "b") == ERR_DIR_FULL);
        REQUIRE(handleField(r, 1, HS_MODE) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }
}

TEST_CASE("mc_write: one call, every length", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    for (u32 len : { 1u, 4095u, 4096u, 4097u, 10000u }) {
        INFO(len);
        const auto data = pattern(len, len);
        McRom r;
        r.boot(bootFile("memcard.n32"), makeCard(16, {}));
        REQUIRE(create(r, "w") == 0);
        const u32 freeBefore = r.read32(CR_CARD + CS_FREE);
        REQUIRE(writeH(r, 0, data) == static_cast<i32>(len));
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);
        REQUIRE(handleField(r, 0, HS_SIZE) == len);

        const u32 blocks = (len + 4095) / 4096;
        const auto chain = handleChain(r, 0);
        REQUIRE(chain.size() == blocks);
        REQUIRE(chain.front() == 19);
        REQUIRE(handleField(r, 0, HS_LAST) == chain.back());
        REQUIRE(r.read32(CR_CARD + CS_FREE) == freeBefore - blocks);

        // the full blocks are on the card, the rest is staged
        const auto image = r.image();
        for (u32 i = 0; i < len / 4096; ++i) {
            REQUIRE(sliceOf(image, chain[i] * 4096ull, 4096) == sliceOf(data, i * 4096ull, 4096));
        }
        const u32 staged = len % 4096;
        if (staged != 0) {
            REQUIRE(r.readBytes(CR_STAGE, staged) == sliceOf(data, len - staged, staged));
        }
        REQUIRE((image[6] & 1) == 1);
    }
}

TEST_CASE("mc_write: pieces, the CRC goes on across the calls", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto all = pattern(9000, 77);
    McRom r;
    r.boot(bootFile("memcard.n32"), makeCard(16, {}));
    REQUIRE(create(r, "w") == 0);
    REQUIRE(writeH(r, 0, sliceOf(all, 0, 3000)) == 3000);
    REQUIRE(handleField(r, 0, HS_CRC) == 0);
    REQUIRE(handleField(r, 0, HS_SIZE) == 3000);
    REQUIRE(r.readBytes(CR_STAGE, 3000) == sliceOf(all, 0, 3000));

    REQUIRE(writeH(r, 0, sliceOf(all, 3000, 3000)) == 3000);
    REQUIRE(handleField(r, 0, HS_SIZE) == 6000);
    auto chain = handleChain(r, 0);
    REQUIRE(chain.size() == 2);
    auto image = r.image();
    REQUIRE(sliceOf(image, chain[0] * 4096ull, 4096) == sliceOf(all, 0, 4096));
    REQUIRE(handleField(r, 0, HS_CRC) == vc::crc32(std::span<const u8>(all.data(), 4096)));
    REQUIRE(r.readBytes(CR_STAGE, 1904) == sliceOf(all, 4096, 1904));
    REQUIRE(image[chain[1] * 4096ull] == 0);                // the second block is not written yet

    REQUIRE(writeH(r, 0, sliceOf(all, 6000, 3000)) == 3000);
    REQUIRE(handleField(r, 0, HS_SIZE) == 9000);
    chain = handleChain(r, 0);
    REQUIRE(chain.size() == 3);
    image = r.image();
    REQUIRE(sliceOf(image, chain[1] * 4096ull, 4096) == sliceOf(all, 4096, 4096));
    REQUIRE(handleField(r, 0, HS_CRC) == vc::crc32(std::span<const u8>(all.data(), 8192)));
    REQUIRE(r.readBytes(CR_STAGE, 808) == sliceOf(all, 8192, 808));
}

TEST_CASE("mc_write: lengths near 2^32, length 0, the handle checks", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"), makeCard(16, {}));
    REQUIRE(create(r, "w") == 0);

    SECTION("0xFFFFFFFF on an empty file and on one with bytes: FULL, nothing written") {
        REQUIRE(r.call(0, SYS_MC_WRITE, 0, HANDLE_BUF, 0xFFFF'FFFFu, 0, 3000) == ERR_FULL);
        REQUIRE(handleField(r, 0, HS_SIZE) == 0);
        REQUIRE(writeH(r, 0, pattern(100, 1)) == 100);
        REQUIRE(r.call(0, SYS_MC_WRITE, 0, HANDLE_BUF, 0xFFFF'FFFFu, 0, 3000) == ERR_FULL);
        REQUIRE(r.call(0, SYS_MC_WRITE, 0, HANDLE_BUF, 0xFFFF'FF9Cu, 0, 3000) == ERR_FULL);      // size + length = 2^32
        REQUIRE(handleField(r, 0, HS_SIZE) == 100);
        REQUIRE(handleChain(r, 0).size() == 1);
        REQUIRE(r.readBytes(CR_STAGE, 100) == pattern(100, 1));
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("length 0 never reads the buffer") {
        REQUIRE(r.call(0, SYS_MC_WRITE, 0, vc::ROMRAM_STATE, 0, 0, 3000) == 0);
        REQUIRE(handleField(r, 0, HS_SIZE) == 0);
        REQUIRE(handleField(r, 0, HS_FIRST) == 0);
        REQUIRE(writeH(r, 0, pattern(10, 1)) == 10);
        REQUIRE(r.call(0, SYS_MC_WRITE, 0, vc::ROMRAM_STATE, 0, 0, 3000) == 0);
        REQUIRE(handleField(r, 0, HS_SIZE) == 10);
    }

    SECTION("handle 4, 0xFFFFFFFF and a free handle are ARG") {
        REQUIRE(r.call(0, SYS_MC_WRITE, 4, HANDLE_BUF, 10, 0, 3000) == ERR_ARG);
        REQUIRE(r.call(0, SYS_MC_WRITE, 0xFFFF'FFFFu, HANDLE_BUF, 10, 0, 3000) == ERR_ARG);
        REQUIRE(r.call(0, SYS_MC_WRITE, 1, HANDLE_BUF, 10, 0, 3000) == ERR_ARG);
        REQUIRE(r.call(0, SYS_MC_WRITE, 1, HANDLE_BUF, 0, 0, 3000) == ERR_ARG);
        REQUIRE(r.call(0, SYS_MC_WRITE, 4, vc::ROMRAM_STATE, 0xFFFF'FFFFu, 0, 3000) == ERR_ARG);
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(handleField(r, 0, HS_SIZE) == 0);
    }

    SECTION("a read handle is ARG") {
        r.c.getMemory().write32(CR_HANDLES + 64 + HS_MODE, 2);
        REQUIRE(r.call(0, SYS_MC_WRITE, 1, HANDLE_BUF, 10, 0, 3000) == ERR_ARG);
    }

    SECTION("a buffer the game cannot read: DMA REFUSED") {
        r.start(0, SYS_MC_WRITE, 0, vc::ROMRAM_STATE, 10);
        expectCrash(r, "CAUSE  03  DMA REFUSED", vc::ROMRAM_STATE);
    }
}

TEST_CASE("mc_write: handle number checked before the mount", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"));
    REQUIRE(r.call(0, SYS_MC_WRITE, 0, HANDLE_BUF, 10, 0, 3000) == ERR_ARG);
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
    REQUIRE(r.read32(CR_MUTEX) == 0);
}

TEST_CASE("mc_write: FULL is all or nothing", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto card = makeCard(16, { { GAME_ID, "filler", 1, pattern(4074u * 4096u, 2) } });
    REQUIRE(freeBlocks(card) == 3);
    McRom r;
    r.boot(bootFile("memcard.n32"), card);
    REQUIRE(create(r, "w") == 0);
    REQUIRE(writeH(r, 0, pattern(3 * 4096, 5)) == 3 * 4096);
    REQUIRE(r.read32(CR_CARD + CS_FREE) == 0);
    REQUIRE(writeH(r, 0, pattern(1, 6)) == ERR_FULL);
    REQUIRE(handleField(r, 0, HS_SIZE) == 12288);
    REQUIRE(writeH(r, 0, {}) == 0);
    REQUIRE(handleField(r, 0, HS_SIZE) == 12288);
    REQUIRE(r.read32(CR_MUTEX) == 0);
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);

    // a call that needs one block more than there is writes nothing
    McRom q;
    q.boot(bootFile("memcard.n32"), card);
    REQUIRE(create(q, "w") == 0);
    REQUIRE(writeH(q, 0, pattern(3 * 4096 + 1, 5)) == ERR_FULL);
    REQUIRE(handleField(q, 0, HS_SIZE) == 0);
    REQUIRE(handleField(q, 0, HS_FIRST) == 0);
    REQUIRE(q.read32(CR_CARD + CS_FREE) == 3);
    REQUIRE(writeH(q, 0, pattern(100, 5)) == 100);
    REQUIRE(writeH(q, 0, pattern(3 * 4096 - 99, 5)) == ERR_FULL);       // 2 blocks + 1 byte: 4 > 3
    REQUIRE(handleField(q, 0, HS_SIZE) == 100);
    REQUIRE(writeH(q, 0, pattern(3 * 4096 - 100, 5)) == 3 * 4096 - 100);
}

TEST_CASE("mc_write: a free count that is too high is IO and unmounts the card", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto card = makeCard(16, { { GAME_ID, "filler", 1, pattern(4074u * 4096u, 2) } });
    McRom r;
    r.boot(bootFile("memcard.n32"), card);
    REQUIRE(create(r, "w") == 0);
    REQUIRE(writeH(r, 0, pattern(3 * 4096, 5)) == 3 * 4096);
    REQUIRE(r.read32(CR_CARD + CS_FREE) == 0);
    r.c.getMemory().write32(CR_CARD + CS_FREE, 5);              // wrong: no block is free
    REQUIRE(writeH(r, 0, pattern(1, 6)) == ERR_IO);
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
    REQUIRE(r.read32(CR_MUTEX) == 0);
    REQUIRE(handleField(r, 0, HS_STALE) == 0);                  // staled by the next mount
    REQUIRE(writeH(r, 0, pattern(1, 7)) == ERR_CHANGED);
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);
    REQUIRE(r.read32(CR_CARD + CS_FREE) == 3);
    REQUIRE(handleField(r, 0, HS_STALE) == static_cast<u32>(ERR_CHANGED));
    REQUIRE(closeH(r, 0) == ERR_CHANGED);
}

TEST_CASE("mc_write: a card change makes the handle stale at the next mount", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = makeCard(16, {});
    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    REQUIRE(create(r, "w") == 0);
    REQUIRE(writeH(r, 0, pattern(10, 1)) == 10);
    REQUIRE(r.c.getMemcard().queueInsert(start.data(), start.size(), false));
    for (int f = 0; f < 3; ++f) {
        r.c.runFrame();
    }
    REQUIRE(writeH(r, 0, pattern(10, 2)) == ERR_CHANGED);
    REQUIRE(handleField(r, 0, HS_STALE) == static_cast<u32>(ERR_CHANGED));
    REQUIRE(handleField(r, 0, HS_MODE) == 1);
    REQUIRE(handleField(r, 0, HS_SIZE) == 10);
    REQUIRE(r.read32(CR_MUTEX) == 0);
}

//----- mc_close (0x109) of a created file: the commit (13 3.13, 3.15)

namespace
{

u32 le32(const std::vector<u8>& v, size_t off)
{
    return v[off] | (static_cast<u32>(v[off + 1]) << 8) | (static_cast<u32>(v[off + 2]) << 16) | (static_cast<u32>(v[off + 3]) << 24);
}

// the lines of n32card ls that end with the name
size_t lsCount(const std::vector<u8>& img, const std::string& name)
{
    std::string text = lsCard(img);
    size_t n = 0;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        eol = eol == std::string::npos ? text.size() : eol;
        const std::string line = text.substr(pos, eol - pos);
        if (line.size() > name.size() && line.compare(line.size() - name.size() - 1, std::string::npos, " " + name) == 0) {
            ++n;
        }
        pos = eol + 1;
    }
    return n;
}

// the line of n32card ls for the name
std::string lsLine(const std::vector<u8>& img, const std::string& name)
{
    std::string text = lsCard(img);
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        eol = eol == std::string::npos ? text.size() : eol;
        const std::string line = text.substr(pos, eol - pos);
        if (line.size() > name.size() && line.compare(line.size() - name.size() - 1, std::string::npos, " " + name) == 0) {
            return line;
        }
        pos = eol + 1;
    }
    return {};
}

// a stream of `data` in `piece`-byte calls (0: one call)
void writeAll(McRom& r, u32 h, const std::vector<u8>& data, size_t piece)
{
    if (piece == 0 || data.empty()) {
        REQUIRE(writeH(r, h, data) == static_cast<i32>(data.size()));
        return;
    }
    for (size_t off = 0; off < data.size(); off += piece) {
        const size_t n = std::min(piece, data.size() - off);
        REQUIRE(writeH(r, h, sliceOf(data, off, n)) == static_cast<i32>(n));
    }
}

} // namespace

TEST_CASE("mc_close: a created file, every size, one call and pieces", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    for (u32 piece : { 0u, 1000u }) {
        for (size_t len : { size_t{ 0 }, size_t{ 1 }, size_t{ 4096 }, size_t{ 4097 }, size_t{ 65536 } }) {
            INFO("piece " << piece << " length " << len);
            const auto data = pattern(len, 90 + static_cast<u32>(len));
            const auto start = cardWithFiles();
            McRom r;
            r.boot(bootFile("memcard.n32"), start);
            REQUIRE(create(r, "strm", 1) == 0);
            writeAll(r, 0, data, piece);
            REQUIRE_FALSE(r.c.getMemcard().takeFlush());
            REQUIRE(closeH(r, 0) == 0);

            REQUIRE(r.read32(CR_MUTEX) == 0);
            REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);
            REQUIRE(handleField(r, 0, HS_MODE) == 0);
            const auto image = r.image();
            REQUIRE(checkCard(image) == 0);
            REQUIRE((image[6] & 1) == 0);
            REQUIRE(r.c.getMemcard().takeFlush());
            REQUIRE_FALSE(r.c.getMemcard().takeFlush());
            REQUIRE(r.read32(CR_CARD + CS_FREE) == freeBlocks(image));
            REQUIRE(freeBlocks(image) == freeBlocks(start) - static_cast<u32>((len + 4095) / 4096));

            const auto back = exportFile(image, GAME_ID, "strm");
            REQUIRE(back.has_value());
            REQUIRE(*back == data);
            const std::string line = lsLine(image, "strm");
            REQUIRE(line.find("save") != std::string::npos);
            REQUIRE(line.find(" " + std::to_string(len) + " ") != std::string::npos);

            fillBuf(r, len);
            REQUIRE(load(r, "strm", 65536) == static_cast<i32>(len));
            REQUIRE(r.readBytes(LOAD_BUF, static_cast<u32>(len)) == data);
        }
    }
}

TEST_CASE("mc_close: replaces an existing file, the old content is readable until then", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto oldData = pattern(3 * 4096, 11);
    const auto newData = pattern(2 * 4096, 12);
    const auto start = makeCard(16, { { GAME_ID, "f", 1, oldData } });
    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    const u32 freeAtStart = le32(callInfo(r), 0x0C);

    REQUIRE(create(r, "f", 1) == 0);
    writeAll(r, 0, newData, 0);
    fillBuf(r, oldData.size());
    REQUIRE(load(r, "f", 3 * 4096) == 3 * 4096);
    REQUIRE(r.readBytes(LOAD_BUF, 3 * 4096) == oldData);

    REQUIRE(closeH(r, 0) == 0);
    const auto image = r.image();
    REQUIRE(checkCard(image) == 0);
    REQUIRE(*exportFile(image, GAME_ID, "f") == newData);
    REQUIRE(lsCount(image, "f") == 1);
    REQUIRE(le32(callInfo(r), 0x0C) == freeAtStart + 3 * 4096 - 2 * 4096);
    REQUIRE(freeBlocks(image) == freeBlocks(start) + 1);
    REQUIRE(r.read32(CR_CARD + CS_FREE) == freeBlocks(image));
}

TEST_CASE("mc_close: a change made while a stream is open keeps the header dirty until the close", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithFiles());
    const auto all = pattern(5000, 21);
    REQUIRE(create(r, "s", 1) == 0);
    writeAll(r, 0, all, 0);
    REQUIRE(save(r, "a", 1, pattern(100, 22)) == 0);
    REQUIRE((r.image()[6] & 1) == 1);                       // mc_save did not clear the flag
    REQUIRE(del(r, "SAVE1") == 0);
    REQUIRE((r.image()[6] & 1) == 1);                       // nor did mc_delete

    REQUIRE(closeH(r, 0) == 0);
    const auto image = r.image();
    REQUIRE((image[6] & 1) == 0);
    REQUIRE(checkCard(image) == 0);
    REQUIRE(*exportFile(image, GAME_ID, "s") == all);
    REQUIRE(*exportFile(image, GAME_ID, "a") == pattern(100, 22));
    REQUIRE_FALSE(exportFile(image, GAME_ID, "SAVE1").has_value());
}

TEST_CASE("mc_close: an mc_save between two writes does not reuse the stream's blocks", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto first = pattern(8192, 31);
    const auto second = pattern(8192, 32);
    const auto other = pattern(8192, 33);
    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithFiles());
    REQUIRE(create(r, "s", 1) == 0);
    REQUIRE(writeH(r, 0, first) == 8192);
    REQUIRE(save(r, "a", 1, other) == 0);
    REQUIRE(writeH(r, 0, second) == 8192);
    REQUIRE(closeH(r, 0) == 0);

    auto both = first;
    both.insert(both.end(), second.begin(), second.end());
    const auto image = r.image();
    REQUIRE(checkCard(image) == 0);
    REQUIRE(*exportFile(image, GAME_ID, "s") == both);
    REQUIRE(*exportFile(image, GAME_ID, "a") == other);
}

TEST_CASE("mc_close: MC_CRC is restored by mc_write after another call used it", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto all = pattern(10000, 41);
    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithFiles());
    REQUIRE(create(r, "s", 1) == 0);
    REQUIRE(writeH(r, 0, sliceOf(all, 0, 5000)) == 5000);   // one full block written, 904 bytes staged
    REQUIRE(handleField(r, 0, HS_CRC) == vc::crc32(std::span<const u8>(all.data(), 4096)));

    REQUIRE(save(r, "a", 1, pattern(9000, 42)) == 0);       // MC_CRC now runs over another file
    fillBuf(r, 5000);
    REQUIRE(load(r, "SAVE2", 5000) == 5000);               // and over a third one
    REQUIRE(handleField(r, 0, HS_CRC) == vc::crc32(std::span<const u8>(all.data(), 4096)));

    REQUIRE(writeH(r, 0, sliceOf(all, 5000, 5000)) == 5000);   // a second full block, 1808 bytes staged
    REQUIRE(handleField(r, 0, HS_CRC) == vc::crc32(std::span<const u8>(all.data(), 8192)));
    REQUIRE(closeH(r, 0) == 0);

    const auto image = r.image();
    REQUIRE(checkCard(image) == 0);
    REQUIRE(*exportFile(image, GAME_ID, "s") == all);
    REQUIRE(*exportFile(image, GAME_ID, "a") == pattern(9000, 42));
}

TEST_CASE("mc_close: two creates of the same name, the last closed wins", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const std::vector<u8> aaaa{ 'A', 'A', 'A', 'A' };
    const std::vector<u8> bbbb{ 'B', 'B', 'B', 'B' };
    for (bool h1First : { true, false }) {
        INFO("h1 closed first: " << h1First);
        McRom r;
        r.boot(bootFile("memcard.n32"), cardWithFiles());
        REQUIRE(create(r, "d", 1) == 0);
        REQUIRE(create(r, "d", 1) == 1);
        REQUIRE(writeH(r, 0, aaaa) == 4);
        REQUIRE(writeH(r, 1, bbbb) == 4);
        REQUIRE(closeH(r, h1First ? 1 : 0) == 0);
        REQUIRE((r.image()[6] & 1) == 1);                   // the other stream is still open
        REQUIRE(closeH(r, h1First ? 0 : 1) == 0);

        const auto image = r.image();
        REQUIRE(checkCard(image) == 0);
        REQUIRE((image[6] & 1) == 0);
        REQUIRE(lsCount(image, "d") == 1);
        REQUIRE(*exportFile(image, GAME_ID, "d") == (h1First ? aaaa : bbbb));
        REQUIRE(r.read32(CR_CARD + CS_FREE) == freeBlocks(image));
    }
}

TEST_CASE("mc_close: mc_save of the same name while a create is open, then the close", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto streamed = pattern(6000, 51);
    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithFiles());
    REQUIRE(create(r, "d", 1) == 0);
    writeAll(r, 0, streamed, 0);
    REQUIRE(save(r, "d", 1, pattern(300, 52)) == 0);
    REQUIRE(*exportFile(r.image(), GAME_ID, "d") == pattern(300, 52));
    REQUIRE(closeH(r, 0) == 0);

    const auto image = r.image();
    REQUIRE(checkCard(image) == 0);
    REQUIRE(lsCount(image, "d") == 1);
    REQUIRE(*exportFile(image, GAME_ID, "d") == streamed);
    REQUIRE(r.read32(CR_CARD + CS_FREE) == freeBlocks(image));
}

TEST_CASE("mc_close: FULL in the middle of a stream, the close keeps the bytes written before", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto card = makeCard(16, { { GAME_ID, "filler", 1, pattern(4074u * 4096u, 2) } });
    REQUIRE(freeBlocks(card) == 3);

    SECTION("whole blocks") {
        const auto data = pattern(3 * 4096, 5);
        McRom r;
        r.boot(bootFile("memcard.n32"), card);
        REQUIRE(create(r, "w", 1) == 0);
        REQUIRE(writeH(r, 0, data) == 3 * 4096);
        REQUIRE(writeH(r, 0, pattern(1, 6)) == ERR_FULL);
        REQUIRE(closeH(r, 0) == 0);
        const auto image = r.image();
        REQUIRE(checkCard(image) == 0);
        REQUIRE(*exportFile(image, GAME_ID, "w") == data);
        REQUIRE(freeBlocks(image) == 0);
    }

    SECTION("a staged block") {
        const auto data = pattern(3 * 4096 - 100, 5);
        McRom r;
        r.boot(bootFile("memcard.n32"), card);
        REQUIRE(create(r, "w", 1) == 0);
        REQUIRE(writeH(r, 0, data) == static_cast<i32>(data.size()));
        REQUIRE(writeH(r, 0, pattern(200, 6)) == ERR_FULL);
        REQUIRE(closeH(r, 0) == 0);
        const auto image = r.image();
        REQUIRE(checkCard(image) == 0);
        REQUIRE(*exportFile(image, GAME_ID, "w") == data);
        REQUIRE(r.read32(CR_CARD + CS_FREE) == freeBlocks(image));
    }
}

TEST_CASE("mc_close: bad handles are ARG, a handle closes once", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithFiles());
    REQUIRE(closeH(r, 0) == ERR_ARG);                      // free
    REQUIRE(closeH(r, 4) == ERR_ARG);
    REQUIRE(closeH(r, 0xFFFF'FFFFu) == ERR_ARG);
    REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);          // no mount for a bad handle
    REQUIRE(r.read32(CR_MUTEX) == 0);

    REQUIRE(create(r, "x", 1) == 0);
    REQUIRE(closeH(r, 1) == ERR_ARG);
    REQUIRE(closeH(r, 0) == 0);
    REQUIRE(closeH(r, 0) == ERR_ARG);
    REQUIRE(handleField(r, 0, HS_MODE) == 0);
    REQUIRE(create(r, "y", 1) == 0);                       // the handle is free again
    REQUIRE(r.read32(CR_MUTEX) == 0);
}

TEST_CASE("mc_close: a stale handle or a read handle is freed without touching the card", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    SECTION("card changed: CHANGED, freed, nothing written") {
        const auto start = cardWithFiles();
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        REQUIRE(create(r, "s", 1) == 0);
        REQUIRE(writeH(r, 0, pattern(5000, 61)) == 5000);
        const auto other = makeCard(16, {});
        REQUIRE(r.c.getMemcard().queueInsert(other.data(), other.size(), false));
        for (int f = 0; f < 3; ++f) {
            r.c.runFrame();
        }
        REQUIRE(closeH(r, 0) == ERR_CHANGED);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
        REQUIRE(firstDiff(r.image(), other) == -1);
        REQUIRE_FALSE(r.c.getMemcard().takeFlush());
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(closeH(r, 0) == ERR_ARG);
    }

    SECTION("card removed: the mount fails, the handle is stale, CHANGED") {
        McRom r;
        r.boot(bootFile("memcard.n32"), cardWithFiles());
        REQUIRE(create(r, "s", 1) == 0);
        r.c.getMemcard().queueRemove();
        for (int f = 0; f < 3; ++f) {
            r.c.runFrame();
        }
        REQUIRE(closeH(r, 0) == ERR_CHANGED);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
        REQUIRE_FALSE(r.c.getMemcard().takeFlush());
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(closeH(r, 0) == ERR_ARG);
    }

    SECTION("a write handle already stale: CHANGED, freed, no mount") {
        const auto start = cardWithFiles();
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        REQUIRE(create(r, "s", 1) == 0);
        REQUIRE(writeH(r, 0, pattern(10, 62)) == 10);
        const auto other = makeCard(16, {});
        REQUIRE(r.c.getMemcard().queueInsert(other.data(), other.size(), false));
        for (int f = 0; f < 3; ++f) {
            r.c.runFrame();
        }
        REQUIRE(writeH(r, 0, pattern(10, 63)) == ERR_CHANGED);
        REQUIRE(handleField(r, 0, HS_STALE) == static_cast<u32>(ERR_CHANGED));
        REQUIRE(closeH(r, 0) == ERR_CHANGED);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
        REQUIRE(firstDiff(r.image(), other) == -1);
        REQUIRE_FALSE(r.c.getMemcard().takeFlush());
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(closeH(r, 0) == ERR_ARG);
    }

    SECTION("a read handle: 0, the card is not read") {
        const auto start = cardWithFiles();
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        REQUIRE(openH(r, "SAVE2") == 0);
        REQUIRE(handleField(r, 0, HS_MODE) == 2);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);
        r.c.getMemcard().queueRemove();
        for (int f = 0; f < 3; ++f) {
            r.c.runFrame();
        }
        REQUIRE(closeH(r, 0) == 0);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(closeH(r, 0) == ERR_ARG);
    }
}

TEST_CASE("mc_close: the header keeps the dirty flag CS_WAS_DIRTY says", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    auto start = cardWithFiles();
    Edit{ start }.dirty();

    SECTION("a dirty card checked at the mount is clean after the close") {
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        REQUIRE(create(r, "s", 1) == 0);
        REQUIRE(r.read32(CR_CARD + CS_WAS_DIRTY) == 0);
        REQUIRE(writeH(r, 0, pattern(10, 71)) == 10);
        REQUIRE(closeH(r, 0) == 0);
        const auto image = r.image();
        REQUIRE((image[6] & 1) == 0);
        REQUIRE(checkCard(image) == 0);
        REQUIRE(*exportFile(image, GAME_ID, "s") == pattern(10, 71));
    }

    SECTION("CS_WAS_DIRTY set: the dirty flag stays") {
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        REQUIRE(create(r, "s", 1) == 0);
        r.c.getMemory().write32(CR_CARD + CS_WAS_DIRTY, 1);
        REQUIRE(closeH(r, 0) == 0);
        REQUIRE((r.image()[6] & 1) == 1);
    }
}

//----- mc_open (0x107), mc_read (0x108) (13 3.15)

namespace
{

constexpr size_t BIG = 3 * 4096 + 100;

// the card has "x" of `size` bytes (blocks 19 and up) and, after it, the other files
std::vector<u8> cardWithX(const std::vector<u8>& data)
{
    return makeCard(16, { { GAME_ID, "x", 1, data }, { MCRD_1, "x", 1, pattern(70, 9) }, { GAME_ID, "e", 1, {} } });
}

void fillOut(McRom& r, size_t n)
{
    r.writeBytes(HANDLE_OUT, std::vector<u8>(n + 16, FILL));
}

} // namespace

TEST_CASE("mc_open, mc_read: a file of 3 blocks and 100 bytes, in one call and in pieces", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto data = pattern(BIG, 81);
    const auto img = cardWithX(data);
    McRom r;
    r.boot(bootFile("memcard.n32"), img);
    const i32 h = openH(r, "x");
    REQUIRE(h == 0);
    REQUIRE(r.read32(CR_MUTEX) == 0);
    REQUIRE(handleField(r, 0, HS_MODE) == 2);
    REQUIRE(handleField(r, 0, HS_STALE) == 0);
    REQUIRE(handleField(r, 0, HS_SIZE) == BIG);
    REQUIRE(handleField(r, 0, HS_FIRST) == 19);
    REQUIRE(handleField(r, 0, HS_SLOT) == 0);
    REQUIRE(handleField(r, 1, HS_MODE) == 0);

    std::vector<u8> out;
    SECTION("all in one call") {
        fillOut(r, BIG);
        REQUIRE(readH(r, 0, 0, static_cast<u32>(BIG), &out) == static_cast<i32>(BIG));
        REQUIRE(out == data);
        REQUIRE(r.readBytes(HANDLE_OUT + BIG, 16) == std::vector<u8>(16, FILL));
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("pieces of 1000 at increasing offsets") {
        std::vector<u8> all;
        for (size_t off = 0; off < BIG; off += 1000) {
            const size_t want = std::min<size_t>(1000, BIG - off);
            REQUIRE(readH(r, 0, static_cast<u32>(off), 1000, &out) == static_cast<i32>(want));
            all.insert(all.end(), out.begin(), out.end());
        }
        REQUIRE(all == data);
    }

    SECTION("a piece that crosses a block") {
        REQUIRE(readH(r, 0, 4000, 200, &out) == 200);
        REQUIRE(out == sliceOf(data, 4000, 200));
        REQUIRE(readH(r, 0, 4096, 4096, &out) == 4096);
        REQUIRE(out == sliceOf(data, 4096, 4096));
        REQUIRE(readH(r, 0, 5, 3 * 4096, &out) == 3 * 4096);
        REQUIRE(out == sliceOf(data, 5, 3 * 4096));
        REQUIRE(readH(r, 0, 3 * 4096 - 1, 3, &out) == 3);
        REQUIRE(out == sliceOf(data, 3 * 4096 - 1, 3));
    }

    SECTION("past the end: the bytes up to the end, then 0") {
        fillOut(r, 1000);
        REQUIRE(readH(r, 0, 12300, 1000, &out) == 88);
        REQUIRE(out == sliceOf(data, 12300, 88));
        REQUIRE(r.readBytes(HANDLE_OUT + 88, 16) == std::vector<u8>(16, FILL));
        REQUIRE(readH(r, 0, static_cast<u32>(BIG), 10, &out) == 0);
        REQUIRE(readH(r, 0, static_cast<u32>(BIG) + 1, 10, &out) == 0);
        REQUIRE(r.readBytes(HANDLE_OUT + 88, 16) == std::vector<u8>(16, FILL));
    }

    SECTION("lengths and offsets near 2^32: 0, the buffer untouched") {
        fillOut(r, 0x2000);
        REQUIRE(readH(r, 0, 0xFFFF'F000u, 0x2000, &out) == 0);
        REQUIRE(readH(r, 0, 0xFFFF'FFFFu, 0xFFFF'FFFFu, &out) == 0);
        REQUIRE(r.readBytes(HANDLE_OUT, 0x2000) == std::vector<u8>(0x2000, FILL));
        REQUIRE(readH(r, 0, 12000, 0xFFFF'FFFFu, &out) == static_cast<i32>(BIG - 12000));
        REQUIRE(out == sliceOf(data, 12000, BIG - 12000));
    }

    SECTION("length 0 never reads or writes the buffer") {
        REQUIRE(r.call(0, SYS_MC_READ, 0, 10, vc::ROMRAM_STATE, 0, 3000) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    // reading never changes the card
    REQUIRE(r.image() == img);
    REQUIRE_FALSE(r.c.getMemcard().takeFlush());
}

TEST_CASE("mc_open, mc_read: an empty file", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithX(pattern(10, 1)));
    REQUIRE(openH(r, "e") == 0);
    REQUIRE(handleField(r, 0, HS_SIZE) == 0);
    fillOut(r, 16);
    REQUIRE(readH(r, 0, 0, 100) == 0);
    REQUIRE(readH(r, 0, 5, 100) == 0);
    REQUIRE(r.readBytes(HANDLE_OUT, 16) == std::vector<u8>(16, FILL));
    REQUIRE(closeH(r, 0) == 0);
}

TEST_CASE("mc_open: owners, src and errors", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto data = pattern(BIG, 82);
    const auto img = cardWithX(data);

    SECTION("src 1 is the file of the first MCRD ID") {
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(openH(r, "x", 1) == 0);
        REQUIRE(handleField(r, 0, HS_SIZE) == 70);
        std::vector<u8> out;
        REQUIRE(readH(r, 0, 0, 100, &out) == 70);
        REQUIRE(out == pattern(70, 9));
    }

    SECTION("src 3: REFUSED, no mount, no handle") {
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(openH(r, "x", 3) == ERR_REFUSED);
        REQUIRE(openH(r, "x", 0xFFFF'FFFFu) == ERR_REFUSED);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("the name is read first: ARG before REFUSED") {
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(openH(r, "", 3) == ERR_ARG);
        REQUIRE(openH(r, std::string(33, 'a')) == ERR_ARG);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("a cart without an ID: NO_ID before anything") {
        McRom r;
        r.boot(memcardCart(0, {}), img);
        REQUIRE(openH(r, "x") == ERR_NO_ID);
        REQUIRE(openH(r, "", 5) == ERR_NO_ID);
        REQUIRE(r.call(0, SYS_MC_OPEN, vc::ROMRAM_STATE, 0) == ERR_NO_ID);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("a missing name, another owner's file: NOT_FOUND, no handle") {
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(openH(r, "nope") == ERR_NOT_FOUND);
        REQUIRE(openH(r, "xx") == ERR_NOT_FOUND);
        REQUIRE(openH(r, "x", 2) == ERR_NOT_FOUND);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("four handles, then NO_HANDLE") {
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        for (u32 h = 0; h < 4; ++h) {
            REQUIRE(openH(r, "x") == static_cast<i32>(h));
        }
        REQUIRE(openH(r, "x") == ERR_NO_HANDLE);
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(closeH(r, 2) == 0);
        REQUIRE(openH(r, "e") == 2);
    }

    SECTION("no card, unformatted card") {
        McRom r;
        r.boot(bootFile("memcard.n32"));
        REQUIRE(openH(r, "x") == ERR_NO_CARD);
        McRom f;
        f.boot(bootFile("memcard.n32"), std::vector<u8>(16u * 1024 * 1024, 0));
        REQUIRE(openH(f, "x") == ERR_FORMAT);
        REQUIRE(f.read32(CR_MUTEX) == 0);
    }

    SECTION("a file being written by the game is NOT_FOUND") {
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(create(r, "w") == 0);
        REQUIRE(writeH(r, 0, pattern(10, 1)) == 10);
        REQUIRE(openH(r, "w") == ERR_NOT_FOUND);
        REQUIRE(handleField(r, 1, HS_MODE) == 0);
        REQUIRE(openH(r, "x") == 1);
    }
}

TEST_CASE("mc_open: a broken chain on a clean card is CORRUPT at open", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    struct Case { const char* what; u32 block; u32 value; };
    const Case cases[] = {
        { "link below the data", 19, 5 },
        { "link to a free block", 19, 0 },
        { "loop back", 20, 19 },
        { "end too early", 19, 0xFFFF },
        { "end of the chain too late", 22, 23 },
    };
    for (const auto& c : cases) {
        INFO(c.what);
        auto img = cardWithX(pattern(BIG, 83));
        Edit e{ img };
        e.fat(c.block, c.value);
        e.dirty(false);
        McRom r;
        r.boot(bootFile("memcard.n32"), img);
        REQUIRE(openH(r, "x") == ERR_CORRUPT);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(r.image() == img);
    }
}

TEST_CASE("mc_read: no CRC, a flipped byte is read; mc_load says CORRUPT", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto data = pattern(BIG, 84);
    auto img = cardWithX(data);
    img[20 * 4096 + 7] ^= 0x40;
    McRom r;
    r.boot(bootFile("memcard.n32"), img);
    REQUIRE(openH(r, "x") == 0);
    std::vector<u8> out;
    REQUIRE(readH(r, 0, 0, static_cast<u32>(BIG), &out) == static_cast<i32>(BIG));
    auto expected = data;
    expected[4096 + 7] ^= 0x40;
    REQUIRE(out == expected);
    REQUIRE(load(r, "x", 0x10000) == ERR_CORRUPT);
}

TEST_CASE("mc_read, mc_write: the handle checks and the modes", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithX(pattern(BIG, 85)));
    REQUIRE(openH(r, "x") == 0);
    REQUIRE(create(r, "w") == 1);

    SECTION("mc_read: 4, 0xFFFFFFFF, a free handle, a write handle are ARG") {
        REQUIRE(r.call(0, SYS_MC_READ, 4, 0, HANDLE_OUT, 10, 3000) == ERR_ARG);
        REQUIRE(r.call(0, SYS_MC_READ, 0xFFFF'FFFFu, 0, HANDLE_OUT, 10, 3000) == ERR_ARG);
        REQUIRE(r.call(0, SYS_MC_READ, 2, 0, HANDLE_OUT, 10, 3000) == ERR_ARG);
        REQUIRE(r.call(0, SYS_MC_READ, 1, 0, HANDLE_OUT, 10, 3000) == ERR_ARG);
        REQUIRE(r.call(0, SYS_MC_READ, 1, 0, vc::ROMRAM_STATE, 0, 3000) == ERR_ARG);
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(handleField(r, 1, HS_SIZE) == 0);
    }

    SECTION("mc_write on a read handle is ARG") {
        REQUIRE(r.call(0, SYS_MC_WRITE, 0, HANDLE_BUF, 10, 0, 3000) == ERR_ARG);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("a closed read handle is ARG") {
        REQUIRE(closeH(r, 0) == 0);
        REQUIRE(r.call(0, SYS_MC_READ, 0, 0, HANDLE_OUT, 10, 3000) == ERR_ARG);
    }
}

TEST_CASE("mc_read: a card change makes the read handle stale", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto img = cardWithX(pattern(BIG, 86));
    McRom r;
    r.boot(bootFile("memcard.n32"), img);
    REQUIRE(openH(r, "x") == 0);
    REQUIRE(r.c.getMemcard().queueInsert(img.data(), img.size(), false));
    for (int f = 0; f < 3; ++f) {
        r.c.runFrame();
    }
    fillOut(r, 100);
    REQUIRE(readH(r, 0, 0, 100) == ERR_CHANGED);
    REQUIRE(handleField(r, 0, HS_STALE) == static_cast<u32>(ERR_CHANGED));
    REQUIRE(handleField(r, 0, HS_MODE) == 2);
    REQUIRE(r.readBytes(HANDLE_OUT, 16) == std::vector<u8>(16, FILL));
    REQUIRE(readH(r, 0, 0, 100) == ERR_CHANGED);            // stays stale until the close
    REQUIRE(closeH(r, 0) == 0);
    REQUIRE(r.read32(CR_MUTEX) == 0);
}

TEST_CASE("mc_read: a buffer the game cannot write: DMA REFUSED", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithX(pattern(BIG, 87)));
    REQUIRE(openH(r, "x") == 0);
    r.start(0, SYS_MC_READ, 0, 0, vc::ROMRAM_STATE, 100);
    expectCrash(r, "CAUSE  04  DMA REFUSED", vc::ROMRAM_STATE);
}

//----- stale handles, handles that outlive their thread (13 3.15, design 14)

namespace
{

// the card is swapped for `img` and the frames that apply it have run
void swapCard(McRom& r, const std::vector<u8>& img)
{
    REQUIRE(r.c.getMemcard().queueInsert(img.data(), img.size(), false));
    for (int f = 0; f < 3; ++f) {
        r.c.runFrame();
    }
}

} // namespace

TEST_CASE("stale handles: a replaced or deleted file makes its read handles STALE", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithX(pattern(BIG, 90)));
    REQUIRE(openH(r, "x") == 0);

    SECTION("mc_save of the same name") {
        REQUIRE(save(r, "x", 1, pattern(50, 91)) == 0);
        REQUIRE(handleField(r, 0, HS_STALE) == static_cast<u32>(ERR_STALE));
        fillOut(r, 100);
        REQUIRE(readH(r, 0, 0, 100) == ERR_STALE);
        REQUIRE(r.readBytes(HANDLE_OUT, 16) == std::vector<u8>(16, FILL));
        REQUIRE(handleField(r, 0, HS_MODE) == 2);
        REQUIRE(closeH(r, 0) == 0);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(closeH(r, 0) == ERR_ARG);
        REQUIRE(*exportFile(r.image(), GAME_ID, "x") == pattern(50, 91));
    }

    SECTION("mc_delete") {
        REQUIRE(del(r, "x") == 0);
        REQUIRE(readH(r, 0, 0, 100) == ERR_STALE);
        REQUIRE(closeH(r, 0) == 0);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
        REQUIRE(checkCard(r.image()) == 0);
    }

    SECTION("a created file of the same name, closed") {
        REQUIRE(create(r, "x", 1) == 1);
        REQUIRE(writeH(r, 1, pattern(300, 92)) == 300);
        REQUIRE(readH(r, 0, 0, 100) == 100);                // not yet: the old file is still there
        REQUIRE(closeH(r, 1) == 0);
        REQUIRE(handleField(r, 0, HS_STALE) == static_cast<u32>(ERR_STALE));
        REQUIRE(readH(r, 0, 0, 100) == ERR_STALE);
        REQUIRE(closeH(r, 0) == 0);
        REQUIRE(*exportFile(r.image(), GAME_ID, "x") == pattern(300, 92));
    }

    SECTION("another file dropped: the handle is untouched") {
        REQUIRE(del(r, "e") == 0);
        REQUIRE(handleField(r, 0, HS_STALE) == 0);
        REQUIRE(readH(r, 0, 0, 100) == 100);
    }
}

TEST_CASE("stale handles: only the replaced file's handles", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto f = pattern(BIG, 93);
    const auto g = pattern(5000, 94);
    McRom r;
    r.boot(bootFile("memcard.n32"), makeCard(16, { { GAME_ID, "f", 1, f }, { GAME_ID, "g", 1, g } }));
    REQUIRE(openH(r, "f") == 0);
    REQUIRE(openH(r, "g") == 1);
    REQUIRE(openH(r, "g") == 2);
    REQUIRE(save(r, "g", 1, pattern(10, 95)) == 0);
    std::vector<u8> out;
    REQUIRE(readH(r, 0, 0, static_cast<u32>(f.size()), &out) == static_cast<i32>(f.size()));
    REQUIRE(out == f);
    REQUIRE(readH(r, 1, 0, 100) == ERR_STALE);
    REQUIRE(readH(r, 2, 0, 100) == ERR_STALE);
    REQUIRE(handleField(r, 0, HS_STALE) == 0);
    REQUIRE(closeH(r, 1) == 0);
    REQUIRE(closeH(r, 2) == 0);
    REQUIRE(closeH(r, 0) == 0);
    REQUIRE(r.read32(CR_MUTEX) == 0);
}

TEST_CASE("stale handles: a stale read handle returns its code at any offset and length", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto img = cardWithX(pattern(BIG, 96));
    McRom r;
    r.boot(bootFile("memcard.n32"), img);
    REQUIRE(openH(r, "x") == 0);
    REQUIRE(openH(r, "x") == 1);

    SECTION("card swapped: CHANGED") {
        swapCard(r, makeCard(16, { { GAME_ID, "y", 1, pattern(10, 1) } }));
        REQUIRE(readH(r, 0, static_cast<u32>(BIG), 10) == ERR_CHANGED);     // offset = size
        REQUIRE(readH(r, 0, static_cast<u32>(BIG) + 5, 10) == ERR_CHANGED);
        REQUIRE(readH(r, 0, 0xFFFF'F000u, 0x2000) == ERR_CHANGED);
        REQUIRE(readH(r, 0, 0, 0) == ERR_CHANGED);
        REQUIRE(readH(r, 1, 10, 0) == ERR_CHANGED);
    }

    SECTION("replaced: STALE") {
        REQUIRE(save(r, "x", 1, pattern(20, 97)) == 0);
        REQUIRE(readH(r, 0, static_cast<u32>(BIG), 10) == ERR_STALE);
        REQUIRE(readH(r, 0, static_cast<u32>(BIG) + 5, 10) == ERR_STALE);
        REQUIRE(readH(r, 0, 0, 0) == ERR_STALE);
        REQUIRE(readH(r, 1, 5, 0) == ERR_STALE);
        REQUIRE(readH(r, 1, 30, 10) == ERR_STALE);
    }
    REQUIRE(r.read32(CR_MUTEX) == 0);
}

TEST_CASE("stale handles: a stale handle stays stale after a new mount", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto img = cardWithX(pattern(BIG, 98));
    McRom r;
    r.boot(bootFile("memcard.n32"), img);
    REQUIRE(openH(r, "x") == 0);
    REQUIRE(save(r, "x", 1, pattern(20, 99)) == 0);
    swapCard(r, img);
    REQUIRE(readH(r, 0, 0, 10) == ERR_STALE);               // not CHANGED
    REQUIRE(handleField(r, 0, HS_STALE) == static_cast<u32>(ERR_STALE));
    REQUIRE(closeH(r, 0) == 0);
}

TEST_CASE("stale handles: a card swapped, both kinds of handle are CHANGED; the write handle closes CHANGED, without a write", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto start = cardWithX(pattern(BIG, 100));
    const auto other = makeCard(16, { { GAME_ID, "o", 1, pattern(700, 101) } });
    McRom r;
    r.boot(bootFile("memcard.n32"), start);
    REQUIRE(openH(r, "x") == 0);
    REQUIRE(create(r, "s", 1) == 1);
    REQUIRE(writeH(r, 1, pattern(5000, 102)) == 5000);
    swapCard(r, other);
    REQUIRE(readH(r, 0, 0, 100) == ERR_CHANGED);
    REQUIRE(writeH(r, 1, pattern(10, 103)) == ERR_CHANGED);
    REQUIRE(closeH(r, 1) == ERR_CHANGED);                   // the write handle: the file was not saved
    REQUIRE(closeH(r, 0) == 0);
    REQUIRE(handleField(r, 0, HS_MODE) == 0);
    REQUIRE(handleField(r, 1, HS_MODE) == 0);
    REQUIRE(firstDiff(r.image(), other) == -1);
    REQUIRE(r.read32(CR_MUTEX) == 0);

    const auto* removed = r.c.getMemcard().takeRemoved();
    REQUIRE(removed != nullptr);
    const auto fixed = fixCard(*removed);
    REQUIRE(checkCard(fixed) == 0);
    REQUIRE_FALSE(exportFile(fixed, GAME_ID, "s").has_value());
    REQUIRE(*exportFile(fixed, GAME_ID, "x") == pattern(BIG, 100));
}

TEST_CASE("stale handles: the card removed", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithX(pattern(BIG, 104)));
    REQUIRE(openH(r, "x") == 0);
    REQUIRE(create(r, "s", 1) == 1);
    r.c.getMemcard().queueRemove();
    for (int f = 0; f < 3; ++f) {
        r.c.runFrame();
    }

    SECTION("mc_read on a valid read handle is NO_CARD; a bad handle is ARG before the mount") {
        REQUIRE(readH(r, 0, 0, 100) == ERR_NO_CARD);
        REQUIRE(r.call(0, SYS_MC_READ, 4, 0, HANDLE_OUT, 10, 3000) == ERR_ARG);
        REQUIRE(r.call(0, SYS_MC_READ, 3, 0, HANDLE_OUT, 10, 3000) == ERR_ARG);     // a free handle
        REQUIRE(r.call(0, SYS_MC_READ, 1, 0, HANDLE_OUT, 10, 3000) == ERR_ARG);     // a write handle
        REQUIRE(r.call(0, SYS_MC_READ, 0xFFFF'FFFFu, 0, HANDLE_OUT, 10, 3000) == ERR_ARG);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }

    SECTION("mc_close of an open create is CHANGED, of a read handle 0") {
        REQUIRE(closeH(r, 1) == ERR_CHANGED);
        REQUIRE(handleField(r, 1, HS_MODE) == 0);
        REQUIRE(closeH(r, 0) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }
}

TEST_CASE("handles and threads: a stream written by two threads", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto a = pattern(5000, 110);
    const auto b = pattern(5000, 111);
    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithFiles());
    REQUIRE(create(r, "t", 1, 1) == 0);                     // thread 1
    REQUIRE(writeH(r, 0, a, 1) == 5000);
    REQUIRE(r.call(1, 0xFFFF'FFFFu, 0) == 0);               // thread 1 ends
    REQUIRE(r.read32(MAILBOX + MAILBOX_SIZE + MB_DONE) == 3);
    REQUIRE(handleField(r, 0, HS_MODE) == 1);
    REQUIRE(handleField(r, 0, HS_STALE) == 0);

    REQUIRE(writeH(r, 0, b) == 5000);                       // thread 0 goes on
    REQUIRE(closeH(r, 0) == 0);
    auto all = a;
    all.insert(all.end(), b.begin(), b.end());
    const auto image = r.image();
    REQUIRE(checkCard(image) == 0);
    REQUIRE(*exportFile(image, GAME_ID, "t") == all);
    REQUIRE(r.read32(CR_MUTEX) == 0);
}

TEST_CASE("handles and threads: a create never closed, its thread gone", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithFiles());
    REQUIRE(create(r, "t", 1, 1) == 0);
    REQUIRE(writeH(r, 0, pattern(5000, 112), 1) == 5000);
    REQUIRE(r.call(1, 0xFFFF'FFFFu, 0) == 0);
    for (int f = 0; f < 5; ++f) {
        r.c.runFrame();
    }
    REQUIRE(handleField(r, 0, HS_MODE) == 1);               // a thread's death frees nothing
    REQUIRE(r.read32(CR_MUTEX) == 0);

    const auto image = remount(r.image());                  // reset and remount
    REQUIRE(checkCard(image) == 0);
    REQUIRE_FALSE(exportFile(image, GAME_ID, "t").has_value());
    REQUIRE(exportFile(image, GAME_ID, "SAVE2").has_value());
}

//----- robustness of streams (13 5): sizes, crashes, threads, stack, card changes during mc_close

namespace
{

// `data` in calls of `piece` bytes with mc_write; every call must return its length
void streamPieces(McRom& r, u32 h, const std::vector<u8>& data, size_t from, size_t to, size_t piece)
{
    for (size_t off = from; off < to; off += piece) {
        const size_t n = std::min(piece, to - off);
        REQUIRE(writeH(r, h, sliceOf(data, off, n)) == static_cast<i32>(n));
    }
}

} // namespace

TEST_CASE("robustness: streaming 1 MiB", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const size_t total = 1024 * 1024 + 1;
    const auto data = pattern(total, 120);

    for (const bool pieces : { false, true }) {
        INFO((pieces ? "first 64 KiB in pieces of 4,097 bytes" : "16 calls of 64 KiB and one of 1 byte"));
        const auto start = cardWithFiles();
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        REQUIRE(create(r, "big", 1) == 0);
        size_t done = 0;
        if (pieces) {
            streamPieces(r, 0, data, 0, 65536, 4097);
            done = 65536;
        }
        streamPieces(r, 0, data, done, 1024 * 1024, 65536);
        streamPieces(r, 0, data, 1024 * 1024, total, 1);
        REQUIRE(closeH(r, 0) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(handleField(r, 0, HS_MODE) == 0);

        const auto image = r.image();
        std::string rep;
        const int chk = checkCard(image, &rep);
        INFO(rep);
        REQUIRE(chk == 0);
        REQUIRE(freeBlocks(image) == freeBlocks(start) - 257);
        const auto back = exportFile(image, GAME_ID, "big");
        REQUIRE(back.has_value());
        REQUIRE(back->size() == total);
        REQUIRE(*back == data);

        fillBuf(r, 16);
        REQUIRE(load(r, "big", static_cast<u32>(total)) == static_cast<i32>(total));
        REQUIRE(r.readBytes(LOAD_BUF, static_cast<u32>(total)) == data);
    }
}

TEST_CASE("robustness: crash after each block write of a stream", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto oldData = pattern(3 * 4096, 1);
    const auto keep = pattern(5000, 9);
    const auto start = makeCard(16, { { GAME_ID, "f", 1, oldData }, { GAME_ID, "keep", 1, keep } });
    const auto p1 = pattern(5000, 130);
    const auto p2 = pattern(5000, 131);
    auto newData = p1;
    newData.insert(newData.end(), p2.begin(), p2.end());
    const auto aData = pattern(300, 132);

    for (const bool withSave : { false, true }) {
        INFO((withSave ? "with an mc_save of a between the two writes" : "create, write, write, close"));
        std::vector<Step> steps;
        steps.push_back([&](McRom& r) {
            r.writeName(HANDLE_NAME, "f");
            r.start(0, SYS_MC_CREATE, HANDLE_NAME, 1);
        });
        steps.push_back([&](McRom& r) {
            r.writeBytes(HANDLE_BUF, p1);
            r.start(0, SYS_MC_WRITE, 0, HANDLE_BUF, static_cast<u32>(p1.size()));
        });
        if (withSave) {
            steps.push_back([&](McRom& r) {
                r.writeName(SAVE_NAME, "a");
                r.writeBytes(SAVE_BUF, aData);
                r.start(0, SYS_MC_SAVE, SAVE_NAME, 1, SAVE_BUF, static_cast<u32>(aData.size()));
            });
        }
        steps.push_back([&](McRom& r) {
            r.writeBytes(HANDLE_BUF, p2);
            r.start(0, SYS_MC_WRITE, 0, HANDLE_BUF, static_cast<u32>(p2.size()));
        });
        steps.push_back([&](McRom& r) { r.start(0, SYS_MC_CLOSE, 0); });

        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        const auto run = crashAfterEachWriteOf(r, steps, [&](const std::vector<u8>& image, int) {
            const auto f = exportFile(image, GAME_ID, "f");
            REQUIRE((f == OptData(oldData) || f == OptData(newData)));
            REQUIRE(exportFile(image, GAME_ID, "keep").value() == keep);
            const auto a = exportFile(image, GAME_ID, "a");
            REQUIRE((!a.has_value() || *a == aData));
            REQUIRE((withSave || !a.has_value()));
        });
        REQUIRE(run.writes > 4);
        for (const i32 res : run.results) {
            REQUIRE(res >= 0);
        }
        REQUIRE(run.results.back() == 0);
        REQUIRE(r.result(0) == 0);
        REQUIRE(exportFile(run.last, GAME_ID, "f") == OptData(newData));
        REQUIRE(exportFile(run.last, GAME_ID, "keep").value() == keep);
        REQUIRE(exportFile(run.last, GAME_ID, "a") == (withSave ? OptData(aData) : std::nullopt));
        REQUIRE(exportFile(run.finalImage, GAME_ID, "f") == OptData(newData));
        REQUIRE(r.read32(CR_MUTEX) == 0);
    }
}

TEST_CASE("robustness: two threads stream at once", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto x = pattern(40 * 1024, 140);
    const auto y = pattern(40 * 1024, 141);
    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithFiles());

    const auto bothDone = [&] {
        for (int f = 0; f < 3000 && !(r.done(0) && r.done(1)); ++f) {
            r.c.runFrame();
        }
        REQUIRE(r.done(0));
        REQUIRE(r.done(1));
    };

    r.writeName(HANDLE_NAME, "x");
    r.writeName(HANDLE_NAME + 0x100, "y");
    r.start(0, SYS_MC_CREATE, HANDLE_NAME, 1);
    r.start(1, SYS_MC_CREATE, HANDLE_NAME + 0x100, 1);
    bothDone();
    const i32 hx = r.result(0);
    const i32 hy = r.result(1);
    REQUIRE(hx >= 0);
    REQUIRE(hy >= 0);
    REQUIRE(hx != hy);

    const u32 bufX = HANDLE_BUF;
    const u32 bufY = HANDLE_BUF + 0x20000;
    for (size_t off = 0; off < x.size(); off += 10 * 1024) {
        r.writeBytes(bufX, sliceOf(x, off, 10 * 1024));
        r.writeBytes(bufY, sliceOf(y, off, 10 * 1024));
        r.start(0, SYS_MC_WRITE, static_cast<u32>(hx), bufX, 10 * 1024);
        r.start(1, SYS_MC_WRITE, static_cast<u32>(hy), bufY, 10 * 1024);
        bothDone();
        REQUIRE(r.result(0) == 10 * 1024);
        REQUIRE(r.result(1) == 10 * 1024);
    }
    r.start(0, SYS_MC_CLOSE, static_cast<u32>(hx));
    r.start(1, SYS_MC_CLOSE, static_cast<u32>(hy));
    bothDone();
    REQUIRE(r.result(0) == 0);
    REQUIRE(r.result(1) == 0);

    const auto image = r.image();
    std::string rep;
    const int chk = checkCard(image, &rep);
    INFO(rep);
    REQUIRE(chk == 0);
    REQUIRE(exportFile(image, GAME_ID, "x").value() == x);
    REQUIRE(exportFile(image, GAME_ID, "y").value() == y);
    REQUIRE(r.read32(CR_MUTEX) == 0);
}

TEST_CASE("robustness: kernel stack depth of mc_write and mc_close", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithFiles());
    const u32 base = vc::ROMRAM_KSTACKS;
    const u32 limit = vc::KSTACK_TOP(0) - TRAP_FRAME_BYTES;
    for (u32 a = base; a < limit; a += 4) {
        r.c.getMemory().write32(a, 0xDEAD'BEEF);
    }
    const auto big = pattern(64 * 1024, 142);
    REQUIRE(create(r, "SAVE1", 1) == 0);                    // a replace: the close drops the old file
    REQUIRE(writeH(r, 0, big) == static_cast<i32>(big.size()));
    REQUIRE(closeH(r, 0) == 0);
    REQUIRE(*exportFile(r.image(), GAME_ID, "SAVE1") == big);
    REQUIRE(openH(r, "SAVE1") == 0);
    REQUIRE(readH(r, 0, 0, 65536) == 65536);
    REQUIRE(closeH(r, 0) == 0);
    u32 intact = 0;
    while (base + intact < limit && r.read32(base + intact) == 0xDEAD'BEEF) {
        intact += 4;
    }
    INFO(intact);
    REQUIRE(intact >= 1024);
}

TEST_CASE("robustness: the card swapped or removed during the commit of mc_close", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    // The card model has no way to inject an IO error: only CHANGED (swap, removal) is covered here.
    const auto oldData = pattern(3 * 4096, 1);
    const auto keep = pattern(5000, 9);
    const auto start = makeCard(16, { { GAME_ID, "f", 1, oldData }, { GAME_ID, "keep", 1, keep } });
    const auto cardB = makeCard(16, { { GAME_ID, "f", 1, pattern(100, 5) } });
    const auto p1 = pattern(5000, 150);
    const auto p2 = pattern(5000, 151);
    auto newData = p1;
    newData.insert(newData.end(), p2.begin(), p2.end());

    // cutAt = 0: no cut, only counts the WRITEs of the close
    const auto scenario = [&](int cutAt, bool remove) -> int {
        McRom r;
        r.boot(bootFile("memcard.n32"), start);
        REQUIRE(create(r, "f", 1) == 0);
        REQUIRE(writeH(r, 0, p1) == 5000);
        REQUIRE(writeH(r, 0, p2) == 5000);
        r.start(0, SYS_MC_CLOSE, 0);
        bool cut = false;
        const int writes = stepWrites(r, 0, [&](int k) {
            if (k != cutAt) {
                return true;
            }
            if (remove) {
                r.c.getMemcard().queueRemove();
            } else {
                REQUIRE(r.c.getMemcard().queueInsert(cardB.data(), cardB.size(), false));
            }
            r.c.getMemcard().frameBoundary();
            cut = true;
            return false;
        });
        for (int f = 0; f < 600 && !r.done(0); ++f) {
            r.c.runFrame();
        }
        REQUIRE(r.done(0));
        if (cutAt == 0) {
            REQUIRE(r.result(0) == 0);
            return writes;
        }
        REQUIRE(cut);
        INFO("cut after WRITE " << cutAt << (remove ? ", removed" : ", swapped"));
        const i32 res = r.result(0);
        REQUIRE((res == ERR_CHANGED || res == 0));
        REQUIRE(handleField(r, 0, HS_MODE) == 0);
        REQUIRE(r.read32(CR_MUTEX) == 0);
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == (res == 0 ? 1u : 0u));

        const auto* removed = r.c.getMemcard().takeRemoved();
        REQUIRE(removed != nullptr);
        const auto fixed = fixCard(*removed);
        std::string rep;
        const int chk = checkCard(fixed, &rep);
        INFO(rep);
        REQUIRE(chk == 0);
        const auto f = exportFile(fixed, GAME_ID, "f");
        REQUIRE((f == OptData(oldData) || f == OptData(newData)));
        REQUIRE(exportFile(fixed, GAME_ID, "keep").value() == keep);

        if (remove) {
            const std::vector<u8> back = *removed;
            REQUIRE(r.c.getMemcard().queueInsert(back.data(), back.size(), false));
            for (int fr = 0; fr < 3; ++fr) {
                r.c.runFrame();
            }
        } else {
            REQUIRE(firstDiff(r.image(), cardB) == -1);     // the new card is untouched
        }
        callInfo(r);                                        // the card is mounted again
        REQUIRE(r.read32(CR_CARD + CS_MOUNTED) == 1);
        if (remove) {
            const auto image = r.image();
            REQUIRE(checkCard(image) == 0);
            const auto g = exportFile(image, GAME_ID, "f");
            REQUIRE((g == OptData(oldData) || g == OptData(newData)));
        } else {
            REQUIRE(firstDiff(r.image(), cardB) == -1);
        }
        REQUIRE(r.read32(CR_MUTEX) == 0);
        return writes;
    };

    const int total = scenario(0, false);
    REQUIRE(total >= 3);
    for (int k = 1; k <= total; ++k) {
        scenario(k, false);
        scenario(k, true);
    }
}

TEST_CASE("stale handles: a CHANGED read handle stays CHANGED when its slot is dropped", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto cardB = makeCard(16, { { GAME_ID, "x", 1, pattern(BIG, 160) } });
    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithX(pattern(BIG, 161)));
    REQUIRE(openH(r, "x") == 0);
    swapCard(r, cardB);
    REQUIRE(save(r, "x", 1, pattern(50, 162)) == 0);        // mounts (CHANGED), then drops x of the new card
    REQUIRE(handleField(r, 0, HS_STALE) == static_cast<u32>(ERR_CHANGED));
    REQUIRE(readH(r, 0, 0, 100) == ERR_CHANGED);
    REQUIRE(closeH(r, 0) == 0);
    REQUIRE(*exportFile(r.image(), GAME_ID, "x") == pattern(50, 162));
    REQUIRE(r.read32(CR_MUTEX) == 0);
}

TEST_CASE("stale handles: an open write handle is untouched by a drop", "[memcard][rom]")
{
    if (!mcInfoReady()) {
        SKIP("boot ROM, boot test games or n32card not built");
    }

    const auto p1 = pattern(5000, 170);
    const auto p2 = pattern(3000, 171);
    McRom r;
    r.boot(bootFile("memcard.n32"), cardWithFiles());
    REQUIRE(create(r, "s", 1) == 0);
    REQUIRE(writeH(r, 0, p1) == 5000);

    REQUIRE(save(r, "SAVE1", 1, pattern(40, 172)) == 0);    // replace of another file
    REQUIRE(handleField(r, 0, HS_STALE) == 0);
    REQUIRE(del(r, "SAVE2") == 0);                          // delete of another file
    REQUIRE(handleField(r, 0, HS_STALE) == 0);
    REQUIRE(save(r, "s", 1, pattern(60, 173)) == 0);        // a file named s on the card, then replaced and deleted
    REQUIRE(handleField(r, 0, HS_STALE) == 0);
    REQUIRE(save(r, "s", 1, pattern(70, 174)) == 0);
    REQUIRE(handleField(r, 0, HS_STALE) == 0);
    REQUIRE(del(r, "s") == 0);
    REQUIRE(handleField(r, 0, HS_STALE) == 0);

    REQUIRE(writeH(r, 0, p2) == 3000);
    REQUIRE(closeH(r, 0) == 0);
    auto all = p1;
    all.insert(all.end(), p2.begin(), p2.end());
    const auto image = r.image();
    std::string rep;
    const int chk = checkCard(image, &rep);
    INFO(rep);
    REQUIRE(chk == 0);
    REQUIRE(*exportFile(image, GAME_ID, "s") == all);
    REQUIRE(*exportFile(image, GAME_ID, "SAVE1") == pattern(40, 172));
    REQUIRE_FALSE(exportFile(image, GAME_ID, "SAVE2").has_value());
    REQUIRE(r.read32(CR_MUTEX) == 0);
}
