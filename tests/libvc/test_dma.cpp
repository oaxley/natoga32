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
 * @brief	Tests - DMA device: registers, checks, timing, end (08)
 */

#include <catch2/catch_all.hpp>

#include "core/dma/dma.h"
#include "core/memory/memory.h"
#include "core/cartridge/cartridge.h"
#include "core/mpu/mpu.h"
#include "core/memcard/memcard.h"
#include "cartridge_builder.h"

using namespace vc;

namespace
{

constexpr u32 ASSET_SIZE = 0x100;               // asset id 1: counting pattern

u32 reg(u32 channel, u32 r)
{
    return DMA_CH_BASE + channel * DMA_CH_SIZE + r;
}

std::vector<u8> cartridgeFile()
{
    std::vector<u8> pattern(ASSET_SIZE);
    for (size_t i = 0; i < pattern.size(); ++i) {
        pattern[i] = static_cast<u8>(i + 1);
    }
    test::CartBuilder builder;
    builder.chunks.push_back({ "TILS", pattern, 0 });
    return builder.build();
}

struct DmaTest
{
    Memory mem;
    Cartridge cart;
    Dma dma;

    // rights and time of the next start
    Mode mode = Mode::M;
    Mode thread_mode = Mode::M;
    int tid = 0;
    u64 cycle = 100;

    DmaTest()
    {
        cart.insert(cartridgeFile());
        cart.check();
    }

    DmaStart info()
    {
        return DmaStart{ mode, thread_mode, tid, cycle, mem, cart };
    }

    bool write(u32 offset, u32 value, u32 size = 4)
    {
        u32 event = 0;
        return dma.writeRegister(offset, size, value, info(), event);
    }

    u32 read(u32 offset)
    {
        u32 value = 0xDEAD;
        REQUIRE(dma.readRegister(offset, 4, value));
        return value;
    }

    /// fill the group of a channel and store `ctl`; returns the event raised by the store (0 = none)
    u32 start(u32 n, u32 src, u32 src_offset, u32 dst, u32 len, u32 ctl = DMA_CTL_START)
    {
        REQUIRE(write(reg(n, DMA_SRC), src));
        REQUIRE(write(reg(n, DMA_SRC_OFFSET), src_offset));
        REQUIRE(write(reg(n, DMA_DST), dst));
        REQUIRE(write(reg(n, DMA_LEN), len));
        u32 event = 0;
        REQUIRE(dma.writeRegister(reg(n, DMA_CTL), 4, ctl, info(), event));
        return event;
    }

    u32 error(u32 n)
    {
        return read(reg(n, DMA_STATUS)) >> DMA_STATUS_ERROR_SHIFT;
    }

    void fill(u32 addr, u32 len, u8 first)
    {
        for (u32 i = 0; i < len; ++i) {
            mem.write8(addr + i, static_cast<u8>(first + i));
        }
    }

    bool equals(u32 addr, u32 len, u8 first)
    {
        for (u32 i = 0; i < len; ++i) {
            if (mem.read8(addr + i) != static_cast<u8>(first + i)) {
                return false;
            }
        }
        return true;
    }

    /// start a refused transfer and check the common rules: code, nothing written, idle, event at once
    void refused(u32 n, u32 src, u32 src_offset, u32 dst, u32 len, u32 code, u32 ctl = DMA_CTL_START)
    {
        // the first destination bytes that are plain RAM get a marker, checked again at the end
        const bool ram = dmaRangeAllowed(dst, 4, zones::Access::Store, Mode::M, tid);
        if (ram) {
            mem.write32(dst, 0x5A5A'5A5A);
        }
        const u32 event = start(n, src, src_offset, dst, len, ctl);
        CHECK(event == HW_DMA0 + n);
        CHECK(error(n) == code);
        CHECK_FALSE(dma.isBusy(n));
        CHECK(dma.nextEndCycle() == DMA_NO_END);
        dma.process(DMA_NO_END - 1, mem);
        if (ram) {
            CHECK(mem.read32(dst) == 0x5A5A'5A5A);
        }
    }
};

} // namespace


TEST_CASE("DMA register page", "[dma]") {
    DmaTest t;

    SECTION("reset values") {
        REQUIRE(t.read(DMA_ID) == DMA_ID_VALUE);
        for (u32 n = 0; n < DMA_CHANNELS; ++n) {
            for (u32 r = 0; r <= DMA_STATUS; r += 4) {
                REQUIRE(t.read(reg(n, r)) == 0);
            }
        }
    }

    SECTION("byte and half accesses fault") {
        u32 value = 0;
        REQUIRE_FALSE(t.dma.readRegister(DMA_ID, 1, value));
        REQUIRE_FALSE(t.dma.readRegister(reg(0, DMA_LEN), 2, value));
        REQUIRE_FALSE(t.write(reg(0, DMA_LEN), 1, 1));
        REQUIRE_FALSE(t.write(reg(0, DMA_LEN), 1, 2));
    }

    SECTION("reserved offsets fault") {
        u32 value = 0;
        for (u32 off : { 0x004u, 0x01Cu, reg(0, 0x18), reg(3, 0x1C), reg(4, 0), 0xFFCu }) {
            REQUIRE_FALSE(t.dma.readRegister(off, 4, value));
            REQUIRE_FALSE(t.write(off, 0));
        }
    }

    SECTION("DMA_ID and STATUS are read-only") {
        REQUIRE_FALSE(t.write(DMA_ID, 0));
        REQUIRE_FALSE(t.write(reg(2, DMA_STATUS), 0));
    }

    SECTION("registers keep their value; the start bit reads 0") {
        REQUIRE(t.write(reg(1, DMA_SRC), 0x1234));
        REQUIRE(t.write(reg(1, DMA_CTL), DMA_CTL_DIR));
        REQUIRE(t.read(reg(1, DMA_SRC)) == 0x1234);
        REQUIRE(t.read(reg(1, DMA_CTL)) == DMA_CTL_DIR);

        t.start(3, MMAP_HEAP, 0, MMAP_HEAP + 0x100, 8);
        REQUIRE(t.read(reg(3, DMA_CTL)) == 0);
        t.dma.process(t.dma.endCycle(3), t.mem);
        REQUIRE(t.read(reg(3, DMA_SRC)) == MMAP_HEAP);
        REQUIRE(t.read(reg(3, DMA_DST)) == MMAP_HEAP + 0x100);
        REQUIRE(t.read(reg(3, DMA_LEN)) == 8);
    }

    SECTION("CTL with bit 0 = 0 starts nothing and checks nothing") {
        REQUIRE(t.start(3, 0, 0, 0, 0, 0) == 0);
        REQUIRE(t.read(reg(3, DMA_STATUS)) == 0);
    }
}


TEST_CASE("DMA channel 3 copy and timing", "[dma]") {
    DmaTest t;
    const u32 src = MMAP_HEAP;
    const u32 dst = MMAP_HEAP + 0x2'0000;

    for (u32 len : { 1u, 3u, 4u, 5u, 0x1'0000u }) {
        DYNAMIC_SECTION("LEN = " << len) {
            t.fill(src, len, 0x10);
            REQUIRE(t.start(DMA_CH_MEM, src, 0, dst, len) == 0);

            const u64 end = t.cycle + DMA_SETUP_CYCLES + (len + 3) / 4;
            REQUIRE(t.dma.endCycle(DMA_CH_MEM) == end);
            REQUIRE(t.dma.nextEndCycle() == end);
            REQUIRE(t.read(reg(DMA_CH_MEM, DMA_STATUS)) == DMA_STATUS_BUSY);

            REQUIRE(t.dma.process(end - 1, t.mem) == 0);
            REQUIRE(t.mem.read8(dst) == 0);
            REQUIRE(t.dma.isBusy(DMA_CH_MEM));

            REQUIRE(t.dma.process(end, t.mem) == (1u << DMA_CH_MEM));
            REQUIRE(t.equals(dst, len, 0x10));
            REQUIRE(t.mem.read8(dst + len) == 0);
            REQUIRE(t.read(reg(DMA_CH_MEM, DMA_STATUS)) == 0);
            REQUIRE(t.dma.nextEndCycle() == DMA_NO_END);
        }
    }

    SECTION("the source is read at the start") {
        t.fill(src, 16, 0x10);
        t.start(DMA_CH_MEM, src, 0, dst, 16);
        t.fill(src, 16, 0x80);
        t.dma.process(t.dma.endCycle(DMA_CH_MEM), t.mem);
        REQUIRE(t.equals(dst, 16, 0x10));
    }

    SECTION("overlap forward and backward give the memmove result") {
        t.fill(src, 16, 0x10);
        t.start(DMA_CH_MEM, src, 0, src + 4, 16);
        t.dma.process(t.dma.endCycle(DMA_CH_MEM), t.mem);
        REQUIRE(t.equals(src + 4, 16, 0x10));

        t.fill(dst, 16, 0x40);
        t.start(DMA_CH_MEM, dst + 4, 0, dst, 12);
        t.dma.process(t.dma.endCycle(DMA_CH_MEM), t.mem);
        REQUIRE(t.equals(dst, 12, 0x44));
    }

    SECTION("a start while busy is refused, raises no event and leaves the transfer alone") {
        t.fill(src, 8, 0x10);
        t.start(DMA_CH_MEM, src, 0, dst, 8);
        const u64 end = t.dma.endCycle(DMA_CH_MEM);

        t.cycle += 1;
        REQUIRE(t.start(DMA_CH_MEM, src, 0, dst + 0x100, 0x1000) == 0);         // no event: the copy has not ended
        REQUIRE(t.read(reg(DMA_CH_MEM, DMA_STATUS)) == (DMA_STATUS_BUSY | DMA_ERR_BUSY << DMA_STATUS_ERROR_SHIFT));
        REQUIRE(t.dma.endCycle(DMA_CH_MEM) == end);

        t.dma.process(end, t.mem);
        REQUIRE(t.equals(dst, 8, 0x10));
        REQUIRE(t.mem.read8(dst + 0x100) == 0);
        REQUIRE(t.read(reg(DMA_CH_MEM, DMA_STATUS)) == 0);
    }

    SECTION("two channels ending at the same cycle are applied in channel order") {
        t.fill(src, 8, 0x10);
        t.fill(src + 0x100, 8, 0x50);
        t.start(DMA_CH_MEM, src + 0x100, 0, dst, 8);
        t.start(DMA_CH_CART, 1, 0, dst, 8);
        REQUIRE(t.dma.endCycle(0) == t.dma.endCycle(3));
        REQUIRE(t.dma.process(t.dma.endCycle(3), t.mem) == 0b1001);
        REQUIRE(t.equals(dst, 8, 0x50));                        // channel 3 wrote last
    }

    SECTION("reset drops a transfer in progress") {
        t.fill(src, 8, 0x10);
        t.start(DMA_CH_MEM, src, 0, dst, 8);
        t.dma.reset();
        REQUIRE_FALSE(t.dma.isBusy(DMA_CH_MEM));
        REQUIRE(t.dma.nextEndCycle() == DMA_NO_END);
        REQUIRE(t.dma.process(t.cycle + 100, t.mem) == 0);
        REQUIRE(t.mem.read8(dst) == 0);
        REQUIRE(t.read(reg(DMA_CH_MEM, DMA_SRC)) == 0);
    }
}


TEST_CASE("DMA channel 0 copies a cartridge asset", "[dma]") {
    DmaTest t;

    SECTION("part of an asset into RAM and into VRAM") {
        REQUIRE(t.start(DMA_CH_CART, 1, 0x10, MMAP_HEAP, 0x20) == 0);
        t.dma.process(t.dma.endCycle(0), t.mem);
        REQUIRE(t.equals(MMAP_HEAP, 0x20, 0x11));

        REQUIRE(t.start(DMA_CH_CART, 1, 0, MMAP_VIDEO_RAM + 0x100, ASSET_SIZE) == 0);
        t.dma.process(t.dma.endCycle(0), t.mem);
        REQUIRE(t.equals(MMAP_VIDEO_RAM + 0x100, ASSET_SIZE, 0x01));
    }

    SECTION("code 5: bad id, invalid cartridge") {
        t.refused(DMA_CH_CART, 2, 0, MMAP_HEAP, 4, DMA_ERR_ASSET);
        t.cart.eject();
        t.cart.check();
        t.refused(DMA_CH_CART, 0, 0, MMAP_HEAP, 4, DMA_ERR_ASSET);
    }

    SECTION("code 6: one byte past the asset") {
        REQUIRE(t.start(DMA_CH_CART, 1, 1, MMAP_HEAP, ASSET_SIZE - 1) == 0);
        t.dma.process(t.dma.endCycle(0), t.mem);
        t.refused(DMA_CH_CART, 1, 1, MMAP_HEAP, ASSET_SIZE, DMA_ERR_ASSET_END);
        t.refused(DMA_CH_CART, 1, 0xFFFF'FFFF, MMAP_HEAP, 2, DMA_ERR_ASSET_END);
    }
}


TEST_CASE("DMA errors", "[dma]") {
    DmaTest t;
    t.mem.write8(MMAP_HEAP + 0x1000, 0x77);

    SECTION("code 2: zero length") {
        t.refused(DMA_CH_MEM, MMAP_HEAP, 0, MMAP_HEAP + 0x1000, 0, DMA_ERR_ZERO_LEN);
    }

    SECTION("code 7: bad control") {
        t.refused(DMA_CH_MEM, MMAP_HEAP, 0, MMAP_HEAP + 0x1000, 4, DMA_ERR_CTL, DMA_CTL_START | 0x4);
        t.refused(DMA_CH_MEM, MMAP_HEAP, 0, MMAP_HEAP + 0x1000, 4, DMA_ERR_CTL, DMA_CTL_START | DMA_CTL_DIR);
        t.refused(DMA_CH_CART, 1, 0, MMAP_HEAP + 0x1000, 4, DMA_ERR_CTL, DMA_CTL_START | DMA_CTL_DIR);
        t.refused(DMA_CH_MEM, MMAP_HEAP, 4, MMAP_HEAP + 0x1000, 4, DMA_ERR_CTL);
        t.refused(DMA_CH_MPU, MMAP_HEAP, 0, MMAP_HEAP + 0x1000, 4, DMA_ERR_CTL);                 // SRC on device -> memory
        t.refused(DMA_CH_MPU, MMAP_HEAP, 0, MMAP_HEAP + 0x1000, 4, DMA_ERR_CTL, DMA_CTL_START | DMA_CTL_DIR); // DST on memory -> device
    }

    SECTION("code 8: no memory card device attached, no MPU attached") {
        t.refused(DMA_CH_CARD, 0, 0, MMAP_HEAP, 4, DMA_ERR_NO_DEVICE);
        t.refused(DMA_CH_MPU, MMAP_HEAP, 0, 0, 4, DMA_ERR_NO_DEVICE, DMA_CTL_START | DMA_CTL_DIR);
    }

    SECTION("code 10: channel 1 by a thread in U, even before the device checks") {
        t.thread_mode = Mode::U;
        t.mode = Mode::U;
        t.refused(DMA_CH_CARD, 0, 0, MMAP_HEAP, 0, DMA_ERR_MODE);
    }

    SECTION("check order: busy before everything else") {
        t.start(DMA_CH_MEM, MMAP_HEAP, 0, MMAP_HEAP + 0x100, 4);
        t.start(DMA_CH_MEM, 0, 4, 0, 0, DMA_CTL_START | 0x4);
        REQUIRE(t.error(DMA_CH_MEM) == DMA_ERR_BUSY);
    }

    SECTION("a refused start writes nothing; a new good start clears the code") {
        t.refused(DMA_CH_MEM, MMAP_HEAP, 0, MMAP_ROM_BOOT_LOADER, 4, DMA_ERR_DST);
        REQUIRE(t.mem.read8(MMAP_HEAP + 0x1000) == 0x77);
        REQUIRE(t.start(DMA_CH_MEM, MMAP_HEAP, 0, MMAP_HEAP + 0x100, 4) == 0);
        REQUIRE(t.read(reg(DMA_CH_MEM, DMA_STATUS)) == DMA_STATUS_BUSY);
    }
}


TEST_CASE("DMA rights in U", "[dma][privilege]") {
    DmaTest t;
    t.mode = Mode::U;
    t.thread_mode = Mode::U;
    t.tid = 2;
    const u32 heap = MMAP_HEAP;

    SECTION("allowed: heap, VRAM, Audio RAM, own stack, .text and .rodata as sources") {
        REQUIRE(t.start(DMA_CH_MEM, MMAP_CODE, 0, heap, 16) == 0);
        t.dma.process(DMA_NO_END - 1, t.mem);
        REQUIRE(t.start(DMA_CH_MEM, MMAP_RODATA, 0, MMAP_VIDEO_RAM, 16) == 0);
        t.dma.process(DMA_NO_END - 1, t.mem);
        REQUIRE(t.start(DMA_CH_MEM, MMAP_AUDIO_RAM, 0, STACK_BOTTOM(2), MMAP_THREAD_STACK_SIZE) == 0);
        t.dma.process(DMA_NO_END - 1, t.mem);
        REQUIRE(t.start(DMA_CH_MEM, MMAP_VIDEO_RAM + MMAP_VRAM_SIZE - 8, 0, heap, 16) == 0);    // VRAM into the heap
    }

    SECTION("destinations refused") {
        for (u32 dst : std::initializer_list<u32>{ MMAP_ROM_RAM, MMAP_ROM_BOOT_LOADER, MMAP_CART_HEADER, MMAP_CART_WINDOW, MMAP_CARD_RAM,
                         IO_BASE, IO_DMA, static_cast<u32>(MMAP_CARD_RAM + MMAP_CARD_RAM_SIZE), MMAP_CODE, MMAP_RODATA,
                         STACK_BOTTOM(1), STACK_BOTTOM(2) - 4 }) {
            CAPTURE(dst);
            t.refused(DMA_CH_MEM, heap, 0, dst, 4, DMA_ERR_DST);
        }
    }

    SECTION("a range that runs into a refused zone") {
        t.refused(DMA_CH_MEM, heap, 0, MMAP_CODE - 4, 8, DMA_ERR_DST);              // .data into .text
        t.refused(DMA_CH_MEM, heap, 0, STACK_TOP(2) - 4, 8, DMA_ERR_DST);           // own stack into the next guard
        t.refused(DMA_CH_MEM, MMAP_CARD_RAM + MMAP_CARD_RAM_SIZE - 4, 0, heap, 8, DMA_ERR_SRC);
    }

    SECTION("a range that wraps past 0xFFFF_FFFF") {
        t.refused(DMA_CH_MEM, heap, 0, 0xFFFF'FFF0, 0x20, DMA_ERR_DST);
        t.refused(DMA_CH_MEM, 0xFFFF'FFFC, 0, heap, 8, DMA_ERR_SRC);
    }

    SECTION("sources refused") {
        for (u32 src : { MMAP_ROM_RAM, MMAP_ROM_BOOT_LOADER, MMAP_CART_HEADER, MMAP_CART_WINDOW, IO_DMA, STACK_BOTTOM(0) }) {
            CAPTURE(src);
            t.refused(DMA_CH_MEM, src, 0, heap, 4, DMA_ERR_SRC);
        }
    }
}


TEST_CASE("DMA with a huge LEN is refused before any copy (08 3.4)", "[dma]") {
    DmaTest t;
    const Mode mode = GENERATE(Mode::M, Mode::U);
    t.mode = mode;
    t.thread_mode = mode;
    CAPTURE(mode == Mode::U);

    t.refused(DMA_CH_MEM, MMAP_HEAP, 0, MMAP_VIDEO_RAM, 0xFFFF'FFFF, DMA_ERR_SRC);
    t.refused(DMA_CH_MEM, MMAP_VIDEO_RAM, 0, MMAP_HEAP, 0xFFFF'FFFF, DMA_ERR_SRC);  // the source is checked first
    t.refused(DMA_CH_MEM, MMAP_HEAP, 0, MMAP_HEAP + 0x1000, 0x8000'0000, DMA_ERR_SRC);
    t.refused(DMA_CH_CART, 1, 0, MMAP_HEAP, 0xFFFF'FFFF, DMA_ERR_ASSET_END);
    t.refused(DMA_CH_CART, 1, 0x80, MMAP_HEAP, 0xFFFF'FF80, DMA_ERR_ASSET_END);        // offset + len wraps to 0
}


TEST_CASE("DMA rights in M", "[dma][privilege]") {
    DmaTest t;
    const u32 heap = MMAP_HEAP;

    SECTION("ROM RAM, Card RAM, every stack and the ROM as a source are allowed; Card RAM as a destination") {
        REQUIRE(t.start(DMA_CH_MEM, MMAP_ROM_BOOT_LOADER, 0, MMAP_ROM_RAM, 16) == 0);
        t.dma.process(DMA_NO_END - 1, t.mem);
        REQUIRE(t.start(DMA_CH_MEM, MMAP_CARD_RAM, 0, STACK_BOTTOM(5), 16) == 0);
        t.dma.process(DMA_NO_END - 1, t.mem);
        REQUIRE(t.start(DMA_CH_MEM, heap, 0, MMAP_CODE, 16) == 0);
        t.dma.process(DMA_NO_END - 1, t.mem);
        REQUIRE(t.start(DMA_CH_MEM, heap, 0, MMAP_CARD_RAM + MMAP_CARD_RAM_SIZE - 16, 16) == 0);  // Card RAM destination
    }

    SECTION("ROM as a destination, device zones and guards are still refused") {
        for (u32 dst : { MMAP_ROM_BOOT_LOADER, MMAP_CART_HEADER, MMAP_CART_WINDOW, IO_BASE, IO_DMA, IO_CARTRIDGE,
                         MMAP_STACK_BASE }) {
            CAPTURE(dst);
            t.refused(DMA_CH_MEM, heap, 0, dst, 4, DMA_ERR_DST);
        }
        t.refused(DMA_CH_MEM, MMAP_CART_HEADER, 0, heap, 4, DMA_ERR_SRC);
        t.refused(DMA_CH_MEM, MMAP_CART_WINDOW, 0, heap, 4, DMA_ERR_SRC);
    }
}


namespace
{

// a DMA with the MPU attached as the device of channel 2 (11 3.9)
struct DmaMpuTest : DmaTest
{
    Mpu mpu;

    DmaMpuTest()
    {
        dma.setMpu(&mpu);
    }

    // byte i of the device offset space, little-endian in the words (11 3.2)
    u8 deviceByte(u32 off)
    {
        if (off >= MPU_DEV_Y) {
            off -= MPU_DEV_Y;
            return static_cast<u8>(mpu.y()[off / 4] >> (8 * (off % 4)));
        }
        if (off >= MPU_DEV_X) {
            off -= MPU_DEV_X;
            return static_cast<u8>(mpu.x()[off / 4] >> (8 * (off % 4)));
        }
        return static_cast<u8>(mpu.p()[off / 8] >> (8 * (off % 8)));
    }

    // fill the X and Y words with a pattern
    void fillXY()
    {
        for (u32 i = 0; i < MPU_X_WORDS; ++i) {
            mpu.x()[i] = 0x1000'0000u + i * 0x0403'0201u;
            mpu.y()[i] = 0x2000'0000u + i * 0x0807'0605u;
        }
    }
};

constexpr u32 TO_MPU = DMA_CTL_START | DMA_CTL_DIR;

} // namespace


TEST_CASE("DMA channel 2: memory to the MPU memories, any alignment (11 3.9)", "[dma][mpu]") {
    DmaMpuTest t;
    const u32 base = GENERATE(MPU_DEV_P, MPU_DEV_X, MPU_DEV_Y);
    const u32 skew = GENERATE(0u, 1u, 3u, 5u);
    const u32 len = GENERATE(1u, 7u, 16u, 33u);
    CAPTURE(base, skew, len);

    t.fill(MMAP_HEAP + 1, len, 0x40);
    REQUIRE(t.start(DMA_CH_MPU, MMAP_HEAP + 1, base + 8 + skew, 0, len, TO_MPU) == 0);
    REQUIRE(t.dma.isBusy(DMA_CH_MPU));
    REQUIRE(t.dma.endCycle(DMA_CH_MPU) == t.cycle + DMA_SETUP_CYCLES + (len + 3) / 4);

    // a write to the source after the start does not change the copy (08 3.6)
    t.fill(MMAP_HEAP + 1, len, 0x90);
    REQUIRE(t.dma.process(t.dma.endCycle(DMA_CH_MPU) - 1, t.mem) == 0);
    REQUIRE(t.deviceByte(base + 8 + skew) == 0);                     // old content before the end
    REQUIRE(t.dma.process(t.dma.endCycle(DMA_CH_MPU), t.mem) == (1u << DMA_CH_MPU));
    for (u32 i = 0; i < len; ++i) {
        CAPTURE(i);
        REQUIRE(t.deviceByte(base + 8 + skew + i) == static_cast<u8>(0x40 + i));
    }
    REQUIRE(t.deviceByte(base + 8 + skew - 1) == 0);                 // nothing around
    REQUIRE(t.deviceByte(base + 8 + skew + len) == 0);
    REQUIRE(t.error(DMA_CH_MPU) == 0);
}

TEST_CASE("DMA channel 2: X and Y to memory, source read at the start (11 3.9)", "[dma][mpu]") {
    DmaMpuTest t;
    t.fillXY();
    const u32 base = GENERATE(MPU_DEV_X, MPU_DEV_Y);
    const u32 off = base + GENERATE(0u, 2u, 0x1'0000u - 7u);
    const u32 len = 7;
    CAPTURE(off);

    std::vector<u8> expected(len);
    for (u32 i = 0; i < len; ++i) {
        expected[i] = t.deviceByte(off + i);
    }
    REQUIRE(t.start(DMA_CH_MPU, 0, off, MMAP_HEAP + 3, len) == 0);
    t.mpu.x().fill(0);                                               // the MPU changes its memories after the start
    t.mpu.y().fill(0);
    t.dma.process(t.dma.endCycle(DMA_CH_MPU) - 1, t.mem);
    REQUIRE(t.mem.read8(MMAP_HEAP + 3) == 0);
    t.dma.process(t.dma.endCycle(DMA_CH_MPU), t.mem);
    for (u32 i = 0; i < len; ++i) {
        CAPTURE(i);
        REQUIRE(t.mem.read8(MMAP_HEAP + 3 + i) == expected[i]);
    }
}

TEST_CASE("DMA channel 2: device range, code 9 (11 3.9)", "[dma][mpu]") {
    DmaMpuTest t;
    // memory -> device
    t.refused(DMA_CH_MPU, MMAP_HEAP, MPU_DEV_P + MPU_DEV_P_SIZE - 1, 0, 2, DMA_ERR_DEVICE_RANGE, TO_MPU);  // past P
    t.refused(DMA_CH_MPU, MMAP_HEAP, MPU_DEV_P + MPU_DEV_P_SIZE, 0, 1, DMA_ERR_DEVICE_RANGE, TO_MPU);      // gap after P
    t.refused(DMA_CH_MPU, MMAP_HEAP, MPU_DEV_X + MPU_DEV_X_SIZE - 2, 0, 4, DMA_ERR_DEVICE_RANGE, TO_MPU);  // X into Y
    t.refused(DMA_CH_MPU, MMAP_HEAP, MPU_DEV_Y + MPU_DEV_Y_SIZE - 3, 0, 4, DMA_ERR_DEVICE_RANGE, TO_MPU);  // past Y
    t.refused(DMA_CH_MPU, MMAP_HEAP, MPU_DEV_Y + MPU_DEV_Y_SIZE, 0, 1, DMA_ERR_DEVICE_RANGE, TO_MPU);
    t.refused(DMA_CH_MPU, MMAP_HEAP, 0xFFFF'FFFF, 0, 2, DMA_ERR_DEVICE_RANGE, TO_MPU);                     // no wrap
    // device -> memory: P is a destination only
    t.refused(DMA_CH_MPU, 0, MPU_DEV_P, MMAP_HEAP, 4, DMA_ERR_DEVICE_RANGE);
    t.refused(DMA_CH_MPU, 0, MPU_DEV_X - 4, MMAP_HEAP, 8, DMA_ERR_DEVICE_RANGE);
    t.refused(DMA_CH_MPU, 0, MPU_DEV_Y + MPU_DEV_Y_SIZE - 1, MMAP_HEAP, 2, DMA_ERR_DEVICE_RANGE);
    // the whole last bytes of each memory are inside
    REQUIRE(t.start(DMA_CH_MPU, MMAP_HEAP, MPU_DEV_P + MPU_DEV_P_SIZE - 1, 0, 1, TO_MPU) == 0);
    t.dma.process(t.dma.endCycle(DMA_CH_MPU), t.mem);
    REQUIRE(t.start(DMA_CH_MPU, 0, MPU_DEV_Y + MPU_DEV_Y_SIZE - 4, MMAP_HEAP, 4) == 0);
    t.dma.process(t.dma.endCycle(DMA_CH_MPU), t.mem);
    REQUIRE(t.start(DMA_CH_MPU, MMAP_HEAP, MPU_DEV_X, 0, MPU_DEV_X_SIZE, TO_MPU) == 0);
    REQUIRE(t.dma.endCycle(DMA_CH_MPU) == t.cycle + DMA_SETUP_CYCLES + MPU_DEV_X_SIZE / 4);
}

TEST_CASE("DMA channel 2: check order (08 3.4)", "[dma][mpu]") {
    DmaMpuTest t;
    // 7 bad control before 9
    t.refused(DMA_CH_MPU, MMAP_HEAP, 0xFFFF'FFFF, 4, 4, DMA_ERR_CTL, TO_MPU);
    // 2 zero length before 9
    t.refused(DMA_CH_MPU, MMAP_HEAP, 0xFFFF'FFFF, 0, 0, DMA_ERR_ZERO_LEN, TO_MPU);
    // 3 memory source before 9 (memory -> device); 4 memory destination before 9 (device -> memory)
    t.refused(DMA_CH_MPU, IO_BASE, 0xFFFF'FFFF, 0, 4, DMA_ERR_SRC, TO_MPU);
    t.refused(DMA_CH_MPU, 0, 0xFFFF'FFFF, IO_BASE, 4, DMA_ERR_DST);
    // a device -> memory transfer never checks SRC as memory, a memory -> device one never checks DST
    REQUIRE(t.start(DMA_CH_MPU, 0, MPU_DEV_X, MMAP_HEAP, 4) == 0);
    t.dma.process(t.dma.endCycle(DMA_CH_MPU), t.mem);
    REQUIRE(t.start(DMA_CH_MPU, MMAP_HEAP, MPU_DEV_X, 0, 4, TO_MPU) == 0);
}

TEST_CASE("DMA reset drops a transfer to the MPU", "[dma][mpu]") {
    DmaMpuTest t;
    t.fill(MMAP_HEAP, 4, 1);
    REQUIRE(t.start(DMA_CH_MPU, MMAP_HEAP, MPU_DEV_X, 0, 4, TO_MPU) == 0);
    t.dma.reset();
    REQUIRE(t.dma.process(DMA_NO_END - 1, t.mem) == 0);
    REQUIRE(t.mpu.x()[0] == 0);
}


namespace
{

// a DMA with the memory card as the device of channel 1 (13 3.3)
struct DmaCardTest : DmaTest
{
    Memcard card;

    DmaCardTest()
    {
        dma.setMemcard(&card);
    }

    // fill the page buffer with first, first + 1, ...
    void fillBuffer(u8 first)
    {
        std::vector<u8> bytes(MC_BLOCK_SIZE);
        for (u32 i = 0; i < MC_BLOCK_SIZE; ++i) {
            bytes[i] = static_cast<u8>(first + i);
        }
        card.writeBuffer(0, bytes);
    }

    std::vector<u8> buffer()
    {
        std::vector<u8> bytes(MC_BLOCK_SIZE);
        card.readBuffer(0, bytes);
        return bytes;
    }
};

constexpr u32 TO_CARD = DMA_CTL_START | DMA_CTL_DIR;

} // namespace


TEST_CASE("DMA channel 1 buffer to RAM and RAM to buffer (13 3.3)", "[dma][memcard]") {
    DmaCardTest t;

    SECTION("the whole buffer to RAM, read at the start") {
        t.fillBuffer(0x20);
        REQUIRE(t.start(DMA_CH_CARD, 0, 0, MMAP_HEAP, MC_BLOCK_SIZE) == 0);
        const u64 end = t.cycle + DMA_SETUP_CYCLES + MC_BLOCK_SIZE / 4;
        REQUIRE(t.dma.endCycle(DMA_CH_CARD) == end);
        t.fillBuffer(0x90);                                 // changed after the start: not copied
        REQUIRE(t.dma.process(end - 1, t.mem) == 0);
        REQUIRE(t.mem.read8(MMAP_HEAP) == 0);
        REQUIRE(t.dma.process(end, t.mem) == (1u << DMA_CH_CARD));
        REQUIRE(t.equals(MMAP_HEAP, MC_BLOCK_SIZE, 0x20));
        REQUIRE(t.error(DMA_CH_CARD) == 0);
    }

    SECTION("the whole buffer from RAM, written at the end") {
        t.fill(MMAP_HEAP, MC_BLOCK_SIZE, 0x30);
        REQUIRE(t.start(DMA_CH_CARD, MMAP_HEAP, 0, 0, MC_BLOCK_SIZE, TO_CARD) == 0);
        const u64 end = t.cycle + DMA_SETUP_CYCLES + MC_BLOCK_SIZE / 4;
        REQUIRE(t.dma.endCycle(DMA_CH_CARD) == end);
        t.fill(MMAP_HEAP, MC_BLOCK_SIZE, 0x70);             // changed after the start: not copied
        REQUIRE(t.dma.process(end - 1, t.mem) == 0);
        REQUIRE(t.buffer()[0] == 0);
        REQUIRE(t.dma.process(end, t.mem) == (1u << DMA_CH_CARD));
        const auto buf = t.buffer();
        for (u32 i = 0; i < MC_BLOCK_SIZE; ++i) {
            CAPTURE(i);
            REQUIRE(buf[i] == static_cast<u8>(0x30 + i));
        }
    }

    SECTION("offset 100, 200 bytes both ways") {
        t.fillBuffer(0x01);
        REQUIRE(t.start(DMA_CH_CARD, 0, 100, MMAP_HEAP + 1, 200) == 0);
        REQUIRE(t.dma.endCycle(DMA_CH_CARD) == t.cycle + DMA_SETUP_CYCLES + 50);
        t.dma.process(t.dma.endCycle(DMA_CH_CARD), t.mem);
        REQUIRE(t.equals(MMAP_HEAP + 1, 200, 0x01 + 100));
        REQUIRE(t.mem.read8(MMAP_HEAP + 201) == 0);

        t.fill(MMAP_HEAP + 0x1000, 200, 0xA0);
        REQUIRE(t.start(DMA_CH_CARD, MMAP_HEAP + 0x1000, 100, 0, 200, TO_CARD) == 0);
        t.dma.process(t.dma.endCycle(DMA_CH_CARD), t.mem);
        const auto buf = t.buffer();
        REQUIRE(buf[99] == static_cast<u8>(0x01 + 99));     // untouched around
        REQUIRE(buf[300] == static_cast<u8>(0x01 + 300));
        for (u32 i = 0; i < 200; ++i) {
            CAPTURE(i);
            REQUIRE(buf[100 + i] == static_cast<u8>(0xA0 + i));
        }
    }

    SECTION("Card RAM as a destination and a source in M") {
        t.fillBuffer(0x05);
        REQUIRE(t.start(DMA_CH_CARD, 0, 0, MMAP_CARD_RAM, 64) == 0);
        t.dma.process(t.dma.endCycle(DMA_CH_CARD), t.mem);
        REQUIRE(t.equals(MMAP_CARD_RAM, 64, 0x05));
        REQUIRE(t.start(DMA_CH_CARD, MMAP_CARD_RAM, 0, 0, 64, TO_CARD) == 0);
    }
}

TEST_CASE("DMA channel 1 refused from U with code 10 (13 decision 8)", "[dma][memcard]") {
    DmaCardTest t;
    t.thread_mode = Mode::U;
    t.mode = Mode::U;
    t.refused(DMA_CH_CARD, 0, 0, MMAP_HEAP, 4, DMA_ERR_MODE);
    t.refused(DMA_CH_CARD, MMAP_HEAP, 0, 0, 4, DMA_ERR_MODE, TO_CARD);
}

TEST_CASE("DMA channel 1 under MPRV with MPP = U (13 3.3)", "[dma][memcard][privilege]") {
    DmaCardTest t;
    t.thread_mode = Mode::M;
    t.mode = Mode::U;                                       // effective mode: rights of a U access

    // the game heap is allowed both ways
    REQUIRE(t.start(DMA_CH_CARD, 0, 0, MMAP_HEAP, 16) == 0);
    t.dma.process(t.dma.endCycle(DMA_CH_CARD), t.mem);
    REQUIRE(t.start(DMA_CH_CARD, MMAP_HEAP, 0, 0, 16, TO_CARD) == 0);
    t.dma.process(t.dma.endCycle(DMA_CH_CARD), t.mem);

    // ROM RAM as a source, Card RAM as a destination are refused
    t.refused(DMA_CH_CARD, MMAP_ROM_RAM, 0, 0, 16, DMA_ERR_SRC, TO_CARD);
    t.refused(DMA_CH_CARD, 0, 0, MMAP_CARD_RAM, 16, DMA_ERR_DST);
}

TEST_CASE("DMA channel 1 device range, code 9 (13 3.3)", "[dma][memcard]") {
    DmaCardTest t;
    t.refused(DMA_CH_CARD, 0, 4000, MMAP_HEAP, 100, DMA_ERR_DEVICE_RANGE);
    t.refused(DMA_CH_CARD, 0, 0, MMAP_HEAP, MC_BLOCK_SIZE + 1, DMA_ERR_DEVICE_RANGE);
    t.refused(DMA_CH_CARD, MMAP_HEAP, 4000, 0, 100, DMA_ERR_DEVICE_RANGE, TO_CARD);
    t.refused(DMA_CH_CARD, MMAP_HEAP, 0, 0, MC_BLOCK_SIZE + 1, DMA_ERR_DEVICE_RANGE, TO_CARD);
    t.refused(DMA_CH_CARD, MMAP_HEAP, 0xFFFF'FFFF, 0, 2, DMA_ERR_DEVICE_RANGE, TO_CARD);   // no wrap
    // the last byte is inside
    REQUIRE(t.start(DMA_CH_CARD, 0, MC_BLOCK_SIZE - 1, MMAP_HEAP, 1) == 0);
}

TEST_CASE("DMA channel 1 works with no card in the slot (13 3.3)", "[dma][memcard]") {
    DmaCardTest t;                                          // the device is there, the slot is empty
    t.fill(MMAP_HEAP, 8, 0x40);
    REQUIRE(t.start(DMA_CH_CARD, MMAP_HEAP, 8, 0, 8, TO_CARD) == 0);
    t.dma.process(t.dma.endCycle(DMA_CH_CARD), t.mem);
    REQUIRE(t.buffer()[8] == 0x40);
    REQUIRE(t.start(DMA_CH_CARD, 0, 8, MMAP_HEAP + 0x100, 8) == 0);
    t.dma.process(t.dma.endCycle(DMA_CH_CARD), t.mem);
    REQUIRE(t.equals(MMAP_HEAP + 0x100, 8, 0x40));
}

TEST_CASE("DMA channel 1 without a card device, code 8", "[dma][memcard]") {
    DmaTest t;                                              // no setMemcard
    t.refused(DMA_CH_CARD, 0, 0, MMAP_HEAP, 4, DMA_ERR_NO_DEVICE);
    t.refused(DMA_CH_CARD, MMAP_HEAP, 0, 0, 4, DMA_ERR_NO_DEVICE, TO_CARD);
}

TEST_CASE("DMA reset drops a transfer to the page buffer", "[dma][memcard]") {
    DmaCardTest t;
    t.fill(MMAP_HEAP, 4, 1);
    REQUIRE(t.start(DMA_CH_CARD, MMAP_HEAP, 0, 0, 4, TO_CARD) == 0);
    t.dma.reset();
    REQUIRE(t.dma.process(DMA_NO_END - 1, t.mem) == 0);
    REQUIRE(t.buffer()[0] == 0);
}
