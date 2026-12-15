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
 * @brief	Tests - memory card device: format, registers, commands, CRC unit, changes, reset (13)
 */

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <catch2/catch_all.hpp>

#include "core/memcard/memcard.h"
#include "core/memcard/format.h"
#include "core/crc32.h"
#include "console.h"

using namespace vc;

namespace
{

constexpr size_t MIB = 1024 * 1024;
constexpr u32 PAGE1 = IO_PAGE_SIZE;             // slot offset of page 1
constexpr u32 SERIAL = 0x0A'2C'B1'3D & 0x3FFF'FFFF;

u16 get16(const std::vector<u8>& b, size_t off) { return static_cast<u16>(b[off] | b[off + 1] << 8); }
u32 get32(const std::vector<u8>& b, size_t off)
{
    return static_cast<u32>(b[off] | b[off + 1] << 8 | b[off + 2] << 16) | static_cast<u32>(b[off + 3]) << 24;
}

// formatted card of `mib` MiB, blocks 20-22 filled with distinct patterns
std::vector<u8> makeCard(size_t mib)
{
    std::vector<u8> img(mib * MIB);
    REQUIRE(formatMemcardImage(img, SERIAL, "TEST CARD", 0));
    for (u32 b = 20; b <= 22; ++b) {
        for (u32 i = 0; i < MC_BLOCK_SIZE; ++i) {
            img[b * MC_BLOCK_SIZE + i] = static_cast<u8>(i * 7 + b * 13 + (i >> 8));
        }
    }
    return img;
}

std::vector<u8> blockOf(const u8* img, u32 block)
{
    return std::vector<u8>(img + block * MC_BLOCK_SIZE, img + (block + 1) * MC_BLOCK_SIZE);
}

std::vector<u8> bufferOf(const Memcard& mc)
{
    std::vector<u8> out(MC_BLOCK_SIZE);
    mc.readBuffer(0, out);
    return out;
}

u32 rd(const Memcard& mc, u32 reg)
{
    u32 v = 0xDEAD'BEEF;
    REQUIRE(mc.readRegister(PAGE1 + reg, 4, Mode::M, v));
    return v;
}

// M store to a page-1 register; returns `event`
bool wr(Memcard& mc, u32 reg, u32 value, u64 cycle = 0)
{
    bool event = false;
    REQUIRE(mc.writeRegister(PAGE1 + reg, 4, value, Mode::M, cycle, event));
    return event;
}

u32 errorOf(const Memcard& mc) { return (rd(mc, MC_STATUS) >> MC_STATUS_ERROR_SHIFT) & 0xFF; }

// a device with `img` inserted and the change acknowledged
void insert(Memcard& mc, const std::vector<u8>& img, bool read_only = false)
{
    REQUIRE(mc.queueInsert(img.data(), img.size(), read_only));
    mc.frameBoundary();
    REQUIRE((rd(mc, MC_STATUS) & MC_STATUS_PRESENT) != 0);
    wr(mc, MC_COMMAND, MC_CMD_ACK);
    REQUIRE((rd(mc, MC_STATUS) & MC_STATUS_CHANGED) == 0);
}

void fillBuffer(Memcard& mc, u8 seed)
{
    std::vector<u8> data(MC_BLOCK_SIZE);
    for (u32 i = 0; i < MC_BLOCK_SIZE; ++i) {
        data[i] = static_cast<u8>(seed + i * 3);
    }
    mc.writeBuffer(0, data);
}

}


TEST_CASE("format matches the layout table", "[memcard]")
{
    struct Row { size_t mib; u8 type; u16 blocks, fat_blocks, dir_start, data_start; };
    const Row rows[] = {
        {16, 0, 4096, 2, 3, 19},
        {32, 1, 8192, 4, 5, 21},
        {64, 2, 16384, 8, 9, 25},
        {128, 3, 32768, 16, 17, 33},
    };
    for (const Row& r : rows) {
        CAPTURE(r.mib);
        std::vector<u8> img(r.mib * MIB, 0xAA);
        REQUIRE(formatMemcardImage(img, SERIAL, "TEST CARD", 0x1234'5678));
        CHECK(std::memcmp(img.data(), "N32M", 4) == 0);
        CHECK(img[0x04] == 0x10);
        CHECK(img[0x05] == r.type);
        CHECK(get16(img, 0x06) == 0);
        CHECK(get32(img, 0x08) == SERIAL);
        CHECK(get16(img, 0x0C) == r.blocks);
        CHECK(get16(img, 0x0E) == r.blocks - r.data_start);
        CHECK(get16(img, 0x10) == 1);
        CHECK(get16(img, 0x12) == r.fat_blocks);
        CHECK(get16(img, 0x14) == r.dir_start);
        CHECK(get16(img, 0x16) == 16);
        CHECK(get16(img, 0x18) == r.data_start);
        CHECK(get16(img, 0x1A) == 0);
        CHECK(get32(img, 0x1C) == 1);
        CHECK(get32(img, 0x20) == 0x1234'5678);
        CHECK(std::string(reinterpret_cast<const char*>(&img[0x24]), 9) == "TEST CARD");
        CHECK(img[0x24 + 9] == 0);
        CHECK(std::all_of(img.begin() + 0x44, img.begin() + 0x7C, [](u8 x) { return x == 0; }));
        CHECK(get32(img, 0x7C) == crc32(std::span<const u8>(img.data(), 0x7C)));
        CHECK(std::all_of(img.begin() + 0x80, img.begin() + MC_BLOCK_SIZE, [](u8 x) { return x == 0; }));
        for (u32 b = 0; b < r.data_start; ++b) {
            CHECK(get16(img, MC_BLOCK_SIZE + 2 * b) == 0xFFFE);
        }
        CHECK(get16(img, MC_BLOCK_SIZE + 2 * r.data_start) == 0);
        CHECK(std::all_of(img.begin() + MC_BLOCK_SIZE + 2 * r.data_start, img.end(), [](u8 x) { return x == 0; }));
    }

    std::vector<u8> bad(16 * MIB - 1);
    CHECK_FALSE(formatMemcardImage(bad, SERIAL, "", 0));
    std::vector<u8> img(16 * MIB);
    CHECK_FALSE(formatMemcardImage(img, 0x4000'0000, "", 0));
    CHECK_FALSE(formatMemcardImage(img, SERIAL, std::string(33, 'x'), 0));
    CHECK(formatMemcardImage(img, SERIAL, std::string(32, 'x'), 0));

    CHECK(packMemcardSerial("AB12z") == ((10u << 24) | (11u << 18) | (1u << 12) | (2u << 6) | 61u));
    CHECK(packMemcardSerial("AB12") == 0xFFFF'FFFF);
    CHECK(packMemcardSerial("AB-12") == 0xFFFF'FFFF);
}

TEST_CASE("registers", "[memcard]")
{
    Memcard mc;
    u32 v = 0;
    bool event = false;

    // page 0: MC_ID load only
    REQUIRE(mc.readRegister(MC_ID, 4, Mode::U, v));
    CHECK(v == 0x0005'0100);
    REQUIRE(mc.readRegister(MC_ID, 4, Mode::M, v));
    CHECK(v == MC_ID_VALUE);
    CHECK_FALSE(mc.readRegister(0x004, 4, Mode::M, v));
    CHECK_FALSE(mc.readRegister(0x004, 4, Mode::U, v));
    CHECK_FALSE(mc.writeRegister(MC_ID, 4, 0, Mode::M, 0, event));
    CHECK_FALSE(mc.writeRegister(MC_ID, 4, 0, Mode::U, 0, event));
    CHECK_FALSE(mc.readRegister(MC_ID, 1, Mode::M, v));

    // page 1 from U faults, load and store
    for (u32 reg : {MC_STATUS, MC_COMMAND, MC_BLOCK, MC_BLOCKS, MC_LENGTH, MC_CRC}) {
        CAPTURE(reg);
        CHECK_FALSE(mc.readRegister(PAGE1 + reg, 4, Mode::U, v));
        CHECK_FALSE(mc.writeRegister(PAGE1 + reg, 4, 0, Mode::U, 0, event));
    }

    // lb / sb, misaligned, past the registers
    CHECK_FALSE(mc.readRegister(PAGE1 + MC_BLOCK, 1, Mode::M, v));
    CHECK_FALSE(mc.writeRegister(PAGE1 + MC_BLOCK, 1, 0, Mode::M, 0, event));
    CHECK_FALSE(mc.readRegister(PAGE1 + MC_BLOCK + 2, 4, Mode::M, v));
    CHECK_FALSE(mc.readRegister(PAGE1 + 0x018, 4, Mode::M, v));
    CHECK_FALSE(mc.writeRegister(PAGE1 + 0x018, 4, 0, Mode::M, 0, event));

    // read-only registers
    CHECK_FALSE(mc.writeRegister(PAGE1 + MC_STATUS, 4, 0, Mode::M, 0, event));
    CHECK_FALSE(mc.writeRegister(PAGE1 + MC_BLOCKS, 4, 0, Mode::M, 0, event));

    // reset values
    CHECK(rd(mc, MC_STATUS) == 0);
    CHECK(rd(mc, MC_COMMAND) == 0);
    CHECK(rd(mc, MC_BLOCK) == 0);
    CHECK(rd(mc, MC_BLOCKS) == 0);
    CHECK(rd(mc, MC_LENGTH) == 4096);
    CHECK(rd(mc, MC_CRC) == 0);

    // MC_BLOCK bits 16-31
    wr(mc, MC_BLOCK, 0xFFFF);
    CHECK(rd(mc, MC_BLOCK) == 0xFFFF);
    CHECK_FALSE(mc.writeRegister(PAGE1 + MC_BLOCK, 4, 0x1'0000, Mode::M, 0, event));
    CHECK(rd(mc, MC_BLOCK) == 0xFFFF);

    // MC_LENGTH 1-4096
    CHECK_FALSE(mc.writeRegister(PAGE1 + MC_LENGTH, 4, 0, Mode::M, 0, event));
    CHECK_FALSE(mc.writeRegister(PAGE1 + MC_LENGTH, 4, 4097, Mode::M, 0, event));
    CHECK(rd(mc, MC_LENGTH) == 4096);
    wr(mc, MC_LENGTH, 1);
    CHECK(rd(mc, MC_LENGTH) == 1);
    wr(mc, MC_LENGTH, 4096);
    CHECK(rd(mc, MC_LENGTH) == 4096);

    // MC_CRC load / store
    wr(mc, MC_CRC, 0x1234'5678);
    CHECK(rd(mc, MC_CRC) == 0x1234'5678);

    // a reset restores the values
    mc.reset();
    CHECK(rd(mc, MC_BLOCK) == 0);
    CHECK(rd(mc, MC_CRC) == 0);
}

TEST_CASE("READ duration exact", "[memcard]")
{
    const std::vector<u8> img = makeCard(16);
    Memcard mc;
    insert(mc, img);

    const u64 c = 123'456;
    wr(mc, MC_BLOCK, 20);
    CHECK_FALSE(wr(mc, MC_COMMAND, MC_CMD_READ, c));
    CHECK(mc.isBusy());
    CHECK(rd(mc, MC_STATUS) == (MC_STATUS_PRESENT | MC_STATUS_BUSY));
    CHECK(mc.nextEndCycle() == c + MC_READ_CYCLES);

    const std::vector<u8> before = bufferOf(mc);
    CHECK_FALSE(mc.process(c + 9'999));
    CHECK(mc.isBusy());
    CHECK(bufferOf(mc) == before);

    CHECK(mc.process(c + 10'000));
    CHECK_FALSE(mc.isBusy());
    CHECK(mc.nextEndCycle() == MC_NO_END);
    CHECK(bufferOf(mc) == blockOf(img.data(), 20));
    CHECK(rd(mc, MC_STATUS) == MC_STATUS_PRESENT);
    CHECK_FALSE(mc.process(c + 20'000));
}

TEST_CASE("WRITE duration exact and uses the buffer at its start", "[memcard]")
{
    const std::vector<u8> img = makeCard(16);
    Memcard mc;
    insert(mc, img);

    fillBuffer(mc, 0x40);
    const std::vector<u8> old_buffer = bufferOf(mc);
    const u64 c = 5'000;
    wr(mc, MC_BLOCK, 21);
    CHECK_FALSE(wr(mc, MC_COMMAND, MC_CMD_WRITE, c));
    CHECK(mc.nextEndCycle() == c + MC_WRITE_CYCLES);
    fillBuffer(mc, 0x99);                       // after the start: not written

    size_t size = 0;
    CHECK_FALSE(mc.process(c + 39'999));
    CHECK(blockOf(mc.image(size), 21) == blockOf(img.data(), 21));

    CHECK(mc.process(c + 40'000));
    const u8* now = mc.image(size);
    CHECK(size == img.size());
    CHECK(blockOf(now, 21) == old_buffer);
    CHECK(blockOf(now, 20) == blockOf(img.data(), 20));
    CHECK(blockOf(now, 22) == blockOf(img.data(), 22));
}

TEST_CASE("errors in order", "[memcard]")
{
    const std::vector<u8> img = makeCard(16);

    auto refused = [](Memcard& mc, u32 command, u32 code) {
        const std::vector<u8> buffer = bufferOf(mc);
        size_t size = 0;
        const u8* p = mc.image(size);
        const std::vector<u8> image = p ? std::vector<u8>(p, p + size) : std::vector<u8>();
        CHECK(wr(mc, MC_COMMAND, command, 100));
        CHECK_FALSE(mc.isBusy());
        CHECK(mc.nextEndCycle() == MC_NO_END);
        CHECK(errorOf(mc) == code);
        CHECK(bufferOf(mc) == buffer);
        p = mc.image(size);
        CHECK((p ? std::vector<u8>(p, p + size) : std::vector<u8>()) == image);
        CHECK_FALSE(mc.process(1'000'000));
    };

    SECTION("no card: bad command first, then no card") {
        Memcard mc;
        refused(mc, 9, MC_DEV_ERR_COMMAND);
        refused(mc, 0, MC_DEV_ERR_COMMAND);
        refused(mc, MC_CMD_READ, MC_DEV_ERR_NO_CARD);
        refused(mc, MC_CMD_WRITE, MC_DEV_ERR_NO_CARD);
        refused(mc, MC_CMD_FLUSH, MC_DEV_ERR_NO_CARD);
    }
    SECTION("block out of range") {
        Memcard mc;
        insert(mc, img);
        fillBuffer(mc, 1);
        wr(mc, MC_BLOCK, 4096);
        refused(mc, MC_CMD_READ, MC_DEV_ERR_BLOCK);
        refused(mc, MC_CMD_WRITE, MC_DEV_ERR_BLOCK);
    }
    SECTION("changed: READ and WRITE refused, FLUSH accepted") {
        Memcard mc;
        REQUIRE(mc.queueInsert(img.data(), img.size(), false));
        mc.frameBoundary();
        wr(mc, MC_BLOCK, 20);
        refused(mc, MC_CMD_READ, MC_DEV_ERR_CHANGED);
        refused(mc, MC_CMD_WRITE, MC_DEV_ERR_CHANGED);
        CHECK_FALSE(wr(mc, MC_COMMAND, MC_CMD_FLUSH, 0));
        CHECK(mc.isBusy());
        CHECK(errorOf(mc) == 0);
    }
    SECTION("write-protected: WRITE refused, READ accepted") {
        Memcard mc;
        insert(mc, img, true);
        CHECK((rd(mc, MC_STATUS) & MC_STATUS_WP) != 0);
        fillBuffer(mc, 7);
        wr(mc, MC_BLOCK, 20);
        refused(mc, MC_CMD_WRITE, MC_DEV_ERR_WP);
        CHECK_FALSE(wr(mc, MC_COMMAND, MC_CMD_READ, 0));
        CHECK(mc.isBusy());
        CHECK(errorOf(mc) == 0);
    }
    SECTION("a successful start clears the error code") {
        Memcard mc;
        insert(mc, img);
        refused(mc, 7, MC_DEV_ERR_COMMAND);
        CHECK_FALSE(wr(mc, MC_COMMAND, MC_CMD_FLUSH, 0));
        CHECK(errorOf(mc) == 0);
    }
}

TEST_CASE("store while busy ignored, ACK accepted while busy", "[memcard]")
{
    const std::vector<u8> img = makeCard(16);
    Memcard mc;
    insert(mc, img);

    wr(mc, MC_BLOCK, 20);
    CHECK_FALSE(wr(mc, MC_COMMAND, MC_CMD_READ, 1'000));
    const u64 end = mc.nextEndCycle();

    // ignored: no error, no event, same end
    CHECK_FALSE(wr(mc, MC_COMMAND, MC_CMD_WRITE, 2'000));
    CHECK_FALSE(wr(mc, MC_COMMAND, 9, 2'000));
    CHECK_FALSE(wr(mc, MC_COMMAND, MC_CMD_FLUSH, 2'000));
    CHECK(mc.nextEndCycle() == end);
    CHECK(errorOf(mc) == 0);
    CHECK(mc.isBusy());

    // a change waits for the end of the command; then ACK while busy
    REQUIRE(mc.queueInsert(img.data(), img.size(), false));
    mc.frameBoundary();
    CHECK((rd(mc, MC_STATUS) & MC_STATUS_CHANGED) == 0);
    CHECK(mc.process(end));
    mc.frameBoundary();
    CHECK((rd(mc, MC_STATUS) & MC_STATUS_CHANGED) != 0);

    wr(mc, MC_COMMAND, MC_CMD_FLUSH, 3'000);
    CHECK(mc.isBusy());
    CHECK_FALSE(wr(mc, MC_COMMAND, MC_CMD_ACK, 3'001));
    CHECK((rd(mc, MC_STATUS) & MC_STATUS_CHANGED) == 0);
    CHECK(mc.isBusy());
    CHECK(mc.nextEndCycle() == 3'000 + MC_FLUSH_CYCLES);

    // ACK with no card never fails
    Memcard empty;
    CHECK(wr(empty, MC_COMMAND, 9, 0));
    CHECK(errorOf(empty) == MC_DEV_ERR_COMMAND);
    CHECK_FALSE(wr(empty, MC_COMMAND, MC_CMD_ACK, 0));
    CHECK(errorOf(empty) == 0);
    CHECK(rd(empty, MC_STATUS) == 0);
}

TEST_CASE("CRC unit", "[memcard]")
{
    const std::vector<u8> img = makeCard(16);
    Memcard mc;
    insert(mc, img);

    SECTION("MC_LENGTH 100") {
        wr(mc, MC_LENGTH, 100);
        wr(mc, MC_BLOCK, 20);
        wr(mc, MC_COMMAND, MC_CMD_READ, 0);
        REQUIRE(mc.process(MC_READ_CYCLES));
        CHECK(rd(mc, MC_CRC) == crc32(std::span<const u8>(img.data() + 20 * MC_BLOCK_SIZE, 100)));
    }
    SECTION("three READs chained") {
        u64 c = 0;
        const u32 lengths[] = {4096, 4096, 10};
        std::vector<u8> all;
        for (u32 i = 0; i < 3; ++i) {
            wr(mc, MC_LENGTH, lengths[i]);
            wr(mc, MC_BLOCK, 20 + i);
            wr(mc, MC_COMMAND, MC_CMD_READ, c);
            c += MC_READ_CYCLES;
            REQUIRE(mc.process(c));
            const u8* b = img.data() + (20 + i) * MC_BLOCK_SIZE;
            all.insert(all.end(), b, b + lengths[i]);
        }
        REQUIRE(all.size() == 8'202);
        CHECK(rd(mc, MC_CRC) == crc32(all));
    }
    SECTION("WRITE counts the copy") {
        fillBuffer(mc, 0x21);
        const std::vector<u8> copy = bufferOf(mc);
        wr(mc, MC_CRC, 0);
        wr(mc, MC_LENGTH, 200);
        wr(mc, MC_BLOCK, 30);
        wr(mc, MC_COMMAND, MC_CMD_WRITE, 0);
        fillBuffer(mc, 0x77);
        REQUIRE(mc.process(MC_WRITE_CYCLES));
        CHECK(rd(mc, MC_CRC) == crc32(std::span<const u8>(copy.data(), 200)));
    }
    SECTION("failed command, FLUSH and ACK leave it") {
        wr(mc, MC_CRC, 0xCAFE'F00D);
        wr(mc, MC_BLOCK, 9'999);
        CHECK(wr(mc, MC_COMMAND, MC_CMD_READ, 0));
        CHECK(wr(mc, MC_COMMAND, 0, 0));
        wr(mc, MC_COMMAND, MC_CMD_FLUSH, 0);
        REQUIRE(mc.process(MC_FLUSH_CYCLES));
        wr(mc, MC_COMMAND, MC_CMD_ACK, 0);
        CHECK(rd(mc, MC_CRC) == 0xCAFE'F00D);
    }
}

TEST_CASE("reset drops a WRITE in progress", "[memcard]")
{
    const std::vector<u8> img = makeCard(16);
    Memcard mc;
    insert(mc, img);

    fillBuffer(mc, 0x55);
    wr(mc, MC_BLOCK, 20);
    wr(mc, MC_LENGTH, 16);
    wr(mc, MC_CRC, 1);
    wr(mc, MC_COMMAND, MC_CMD_WRITE, 0);
    REQUIRE(mc.isBusy());

    mc.reset();
    CHECK_FALSE(mc.isBusy());
    CHECK(mc.nextEndCycle() == MC_NO_END);
    CHECK_FALSE(mc.process(MC_WRITE_CYCLES * 2));
    size_t size = 0;
    CHECK(blockOf(mc.image(size), 20) == blockOf(img.data(), 20));
    CHECK(rd(mc, MC_STATUS) == (MC_STATUS_PRESENT | MC_STATUS_CHANGED));
    CHECK(rd(mc, MC_BLOCKS) == 4096);
    CHECK(rd(mc, MC_BLOCK) == 0);
    CHECK(rd(mc, MC_LENGTH) == 4096);
    CHECK(rd(mc, MC_CRC) == 0);
    CHECK(bufferOf(mc) == std::vector<u8>(MC_BLOCK_SIZE, 0));

    // no card: changed stays 0
    Memcard empty;
    empty.reset();
    CHECK(rd(empty, MC_STATUS) == 0);
}

TEST_CASE("insert refused on a bad size", "[memcard]")
{
    CHECK(memcardSizeValid(16 * MIB));
    CHECK(memcardSizeValid(32 * MIB));
    CHECK(memcardSizeValid(64 * MIB));
    CHECK(memcardSizeValid(128 * MIB));
    CHECK_FALSE(memcardSizeValid(0));
    CHECK_FALSE(memcardSizeValid(16 * MIB - 1));
    CHECK_FALSE(memcardSizeValid(48 * MIB));

    std::vector<u8> bad(16 * MIB - 1);
    Memcard mc;
    CHECK_FALSE(mc.queueInsert(bad.data(), bad.size(), false));
    mc.frameBoundary();
    CHECK(rd(mc, MC_STATUS) == 0);
    size_t size = 1;
    CHECK(mc.image(size) == nullptr);
}

TEST_CASE("pending changes: insert, swap, remove", "[memcard]")
{
    const std::vector<u8> a = makeCard(16);
    std::vector<u8> b(32 * MIB);
    REQUIRE(formatMemcardImage(b, SERIAL, "B", 0));
    Memcard mc;

    // nothing applied before the frame boundary
    REQUIRE(mc.queueInsert(a.data(), a.size(), false));
    CHECK(rd(mc, MC_STATUS) == 0);
    mc.frameBoundary();
    CHECK(rd(mc, MC_STATUS) == (MC_STATUS_PRESENT | MC_STATUS_CHANGED));
    CHECK(rd(mc, MC_BLOCKS) == 4096);
    CHECK(mc.takeRemoved() == nullptr);

    // swap: the old card goes to "removed"
    wr(mc, MC_COMMAND, MC_CMD_ACK);
    REQUIRE(mc.queueInsert(b.data(), b.size(), true));
    mc.frameBoundary();
    CHECK(rd(mc, MC_STATUS) == (MC_STATUS_PRESENT | MC_STATUS_CHANGED | MC_STATUS_WP));
    CHECK(rd(mc, MC_BLOCKS) == 8192);
    const std::vector<u8>* removed = mc.takeRemoved();
    REQUIRE(removed != nullptr);
    CHECK(*removed == a);
    CHECK(mc.takeRemoved() == nullptr);

    // remove + insert in one frame: last call wins
    mc.queueRemove();
    REQUIRE(mc.queueInsert(a.data(), a.size(), false));
    mc.frameBoundary();
    CHECK(rd(mc, MC_BLOCKS) == 4096);

    // remove
    wr(mc, MC_COMMAND, MC_CMD_ACK);
    mc.queueRemove();
    mc.frameBoundary();
    CHECK(rd(mc, MC_STATUS) == MC_STATUS_CHANGED);
    CHECK(rd(mc, MC_BLOCKS) == 0);
    size_t size = 1;
    CHECK(mc.image(size) == nullptr);
    removed = mc.takeRemoved();
    REQUIRE(removed != nullptr);
    CHECK(*removed == a);

    // a pending change is applied at reset
    REQUIRE(mc.queueInsert(b.data(), b.size(), false));
    mc.reset();
    CHECK(rd(mc, MC_STATUS) == (MC_STATUS_PRESENT | MC_STATUS_CHANGED));
    CHECK(rd(mc, MC_BLOCKS) == 8192);
}

TEST_CASE("FLUSH -> takeFlush once", "[memcard]")
{
    const std::vector<u8> img = makeCard(16);
    Memcard mc;
    insert(mc, img);
    CHECK_FALSE(wr(mc, MC_COMMAND, MC_CMD_FLUSH, 10));
    CHECK_FALSE(mc.process(10 + MC_FLUSH_CYCLES - 1));
    CHECK_FALSE(mc.takeFlush());
    CHECK(mc.process(10 + MC_FLUSH_CYCLES));
    CHECK(mc.takeFlush());
    CHECK_FALSE(mc.takeFlush());
}

TEST_CASE("FLUSH on WP card -> takeFlush false", "[memcard]")
{
    const std::vector<u8> img = makeCard(16);
    Memcard mc;
    insert(mc, img, true);
    CHECK_FALSE(wr(mc, MC_COMMAND, MC_CMD_FLUSH, 10));
    CHECK(mc.isBusy());
    CHECK(mc.process(10 + MC_FLUSH_CYCLES));
    CHECK_FALSE(mc.takeFlush());
}

#ifdef VC_N32CARD_IMAGES_DIR
TEST_CASE("formatMemcardImage equals n32card format", "[memcard]")
{
    for (size_t mib : {16, 128}) {
        CAPTURE(mib);
        const std::string path = std::string(VC_N32CARD_IMAGES_DIR) + "/n32card_" + std::to_string(mib) + ".n32m";
        std::ifstream file(path, std::ios::binary);
        REQUIRE(file.good());
        const std::vector<u8> expected((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        std::vector<u8> img(mib * MIB);
        REQUIRE(formatMemcardImage(img, packMemcardSerial("AB12z"), "TEST CARD", 0));
        REQUIRE(expected.size() == img.size());
        // offset of the first different byte (not the vectors: Catch would print 128 MiB)
        const auto diff = std::mismatch(expected.begin(), expected.end(), img.begin());
        CHECK(static_cast<size_t>(diff.first - expected.begin()) == img.size());
    }
}
#endif

TEST_CASE("page buffer offsets", "[memcard]")
{
    Memcard mc;
    const std::vector<u8> in = {1, 2, 3, 4, 5};
    mc.writeBuffer(4091, in);
    std::vector<u8> out(5);
    mc.readBuffer(4091, out);
    CHECK(out == in);
}

TEST_CASE("takeRemoved returning nullptr frees the previous image (13 3.10)", "[memcard]")
{
    const std::vector<u8> img = makeCard(16);
    Memcard mc;
    insert(mc, img);
    mc.queueRemove();
    mc.frameBoundary();
    const std::vector<u8>* removed = mc.takeRemoved();
    REQUIRE(removed != nullptr);
    CHECK(removed->size() == img.size());
    CHECK(mc.takeRemoved() == nullptr);
    CHECK(removed->empty());            // the buffer the pointer named is freed by the next call
}


//----- the card in the console loop (13 3.7, 3.8)

namespace
{

constexpr u32 OP_J_SELF = 0x0000006F;           // j .

// ROM: `code` at RESET_DEFAULT_ADDR
std::vector<u8> makeRom(const std::vector<u32>& code)
{
    std::vector<u8> rom(0x100 + code.size() * 4, 0);
    for (size_t i = 0; i < code.size(); ++i) {
        for (size_t b = 0; b < 4; ++b) {
            rom[0x100 + i * 4 + b] = static_cast<u8>(code[i] >> (8 * b));
        }
    }
    return rom;
}

// M: ACK, MC_BLOCK = 20, sleep 290,000 cycles, then WRITE (ends 40,000 cycles later), then j .
std::vector<u8> makeWriteRom()
{
    return makeRom({
        0x080092B7,     // lui   t0, 0x08009          (page 1 of the memory card slot)
        0x00400313,     // addi  t1, zero, 4          (MC_CMD_ACK)
        0x0062A223,     // sw    t1, 4(t0)            (MC_COMMAND)
        0x01400313,     // addi  t1, zero, 20
        0x0062A423,     // sw    t1, 8(t0)            (MC_BLOCK)
        0x000475B7,     // lui   a1, 0x47
        0xCD058593,     // addi  a1, a1, -816         (a1 = 290,000)
        0x00B0400B,     // sleep.t zero, a1
        0x00200313,     // addi  t1, zero, 2          (MC_CMD_WRITE)
        0x0062A223,     // sw    t1, 4(t0)            (MC_COMMAND)
        OP_J_SELF,
    });
}

void startConsole(Console& c, const std::vector<u8>& rom)
{
    REQUIRE(c.initialize());
    REQUIRE(c.loadROM(rom.data(), rom.size()));
    c.reset();
    c.resume();
}

u32 status(const Console& c) { return rd(c.getMemcard(), MC_STATUS); }

void ack(Console& c)
{
    bool event = false;
    REQUIRE(c.getMemcard().writeRegister(PAGE1 + MC_COMMAND, 4, MC_CMD_ACK, Mode::M, c.getTotalCycles(), event));
}

}

TEST_CASE("Console: an insert is applied at the frame boundary only (13 3.7)", "[memcard][console]")
{
    const std::vector<u8> img = makeCard(16);
    Console c;
    startConsole(c, makeRom({ OP_J_SELF }));

    REQUIRE(c.getMemcard().queueInsert(img.data(), img.size(), false));
    c.run(CYCLES_PER_FRAME - 1);
    CHECK(status(c) == 0);
    c.runFrame();
    CHECK(status(c) == (MC_STATUS_PRESENT | MC_STATUS_CHANGED));
}

TEST_CASE("Console: a paused console applies nothing (13 3.7)", "[memcard][console]")
{
    const std::vector<u8> img = makeCard(16);
    Console c;
    startConsole(c, makeRom({ OP_J_SELF }));

    REQUIRE(c.getMemcard().queueInsert(img.data(), img.size(), false));
    c.pause();
    c.runFrame();
    CHECK(status(c) == 0);
    c.resume();
    c.runFrame();
    CHECK(status(c) == (MC_STATUS_PRESENT | MC_STATUS_CHANGED));
}

TEST_CASE("Console: a change waits past a long WRITE (13 3.7)", "[memcard][console]")
{
    const std::vector<u8> img = makeCard(16);
    Console c;
    REQUIRE(c.initialize());
    REQUIRE(c.getMemcard().queueInsert(img.data(), img.size(), false));
    const auto rom = makeWriteRom();
    REQUIRE(c.loadROM(rom.data(), rom.size()));
    c.reset();                                          // applies the insert
    c.resume();
    fillBuffer(c.getMemcard(), 0x5A);
    std::vector<u8> written(MC_BLOCK_SIZE);
    c.getMemcard().readBuffer(0, written);
    REQUIRE(written != blockOf(img.data(), 20));

    // the WRITE starts ~10,000 cycles before the first boundary; the remove is queued before it
    c.getMemcard().queueRemove();
    c.runFrame();
    CHECK(c.getMemcard().isBusy());
    CHECK(c.getMemcard().nextEndCycle() > c.getTotalCycles());
    CHECK((status(c) & MC_STATUS_PRESENT) != 0);        // not applied at that boundary
    CHECK(c.getMemcard().takeRemoved() == nullptr);

    c.runFrame();
    CHECK_FALSE(c.getMemcard().isBusy());
    CHECK(status(c) == MC_STATUS_CHANGED);              // applied at the next one
    const std::vector<u8>* removed = c.getMemcard().takeRemoved();
    REQUIRE(removed != nullptr);
    CHECK(blockOf(removed->data(), 20) == written);
    CHECK(blockOf(removed->data(), 21) == blockOf(img.data(), 21));
}

TEST_CASE("Console: reset drops the WRITE, applies the removal (13 3.8)", "[memcard][console]")
{
    const std::vector<u8> img = makeCard(16);
    Console c;
    REQUIRE(c.initialize());
    REQUIRE(c.getMemcard().queueInsert(img.data(), img.size(), false));
    const auto rom = makeWriteRom();
    REQUIRE(c.loadROM(rom.data(), rom.size()));
    c.reset();
    c.resume();
    fillBuffer(c.getMemcard(), 0x5A);

    c.run(295'000);
    REQUIRE(c.getMemcard().isBusy());
    c.getMemcard().queueRemove();
    c.reset();
    CHECK_FALSE(c.getMemcard().isBusy());
    CHECK(status(c) == 0);                              // no card: changed = 0 after a reset (13 3.8)
    const std::vector<u8>* removed = c.getMemcard().takeRemoved();
    REQUIRE(removed != nullptr);
    CHECK(blockOf(removed->data(), 20) == blockOf(img.data(), 20));   // the dropped WRITE never landed
}

TEST_CASE("Console: remove + insert in one frame, both applied (13 3.7)", "[memcard][console]")
{
    const std::vector<u8> a = makeCard(16);
    std::vector<u8> b(32 * MIB);
    REQUIRE(formatMemcardImage(b, SERIAL, "B", 0));
    Console c;
    startConsole(c, makeRom({ OP_J_SELF }));
    REQUIRE(c.getMemcard().queueInsert(a.data(), a.size(), false));
    c.runFrame();
    ack(c);
    REQUIRE(status(c) == MC_STATUS_PRESENT);

    c.getMemcard().queueRemove();
    REQUIRE(c.getMemcard().queueInsert(b.data(), b.size(), false));
    c.runFrame();
    CHECK(status(c) == (MC_STATUS_PRESENT | MC_STATUS_CHANGED));
    CHECK(rd(c.getMemcard(), MC_BLOCKS) == 8192);
    const std::vector<u8>* removed = c.getMemcard().takeRemoved();
    REQUIRE(removed != nullptr);
    CHECK(*removed == a);
}

TEST_CASE("Console: reset applies a pending insert (13 3.8)", "[memcard][console]")
{
    const std::vector<u8> img = makeCard(16);
    Console c;
    startConsole(c, makeRom({ OP_J_SELF }));
    REQUIRE(c.getMemcard().queueInsert(img.data(), img.size(), false));
    c.reset();
    CHECK(status(c) == (MC_STATUS_PRESENT | MC_STATUS_CHANGED));
    CHECK(rd(c.getMemcard(), MC_BLOCKS) == 4096);
}
