#include <algorithm>
#include <string>
#include <vector>

#include <catch2/catch_all.hpp>

#include "vc/vc.h"
#include "core/cpu/csr.h"
#include "core/constants.h"
#include "core/memory/memory.h"
#include "console.h"

// the host getters of 01 3.3, through the public C API only
TEST_CASE("Host thread getters and CSR access", "[host][cpu]") {
    VC_Console_t* console = vc_create();
    REQUIRE(console != nullptr);
    REQUIRE(vc_initialize(console));
    vc_reset(console);

    SECTION("CSR written by the host is read back for the thread asked") {
        vc_setCsr(console, 2, vc::CSR_MEPC, 0x1234);
        vc_setCsr(console, 3, vc::CSR_MEPC, 0x5678);

        REQUIRE(vc_getThreadCsr(console, 2, vc::CSR_MEPC) == 0x1234);
        REQUIRE(vc_getThreadCsr(console, 3, vc::CSR_MEPC) == 0x5678);
        REQUIRE(vc_getCurrentThreadId(console) == 0);
    }

    SECTION("a shared CSR gives the same value for every thread") {
        vc_setCsr(console, 0, vc::CSR_MTVEC, 0x0200);

        for (int tid = 0; tid < vc::THREADS_COUNT; tid++) {
            REQUIRE(vc_getThreadCsr(console, tid, vc::CSR_MTVEC) == 0x0200);
        }
    }

    SECTION("identification CSRs have the values of 01 3.2.1") {
        REQUIRE(vc_getThreadCsr(console, 0, vc::CSR_MISA) == vc::MISA_VALUE);
        REQUIRE(vc_getThreadCsr(console, 4, vc::CSR_MHARTID) == 4);
    }

    SECTION("setting a CSR never raises a trap: unknown and read-only numbers are ignored") {
        vc_setCsr(console, 0, 0x7C1, 0xFFFF);
        vc_setCsr(console, 0, vc::CSR_MISA, 0);
        REQUIRE(vc_getThreadCsr(console, 0, vc::CSR_MCAUSE) == 0);
        REQUIRE(vc_getThreadCsr(console, 0, vc::CSR_MISA) == vc::MISA_VALUE);
        REQUIRE(vc_getThreadCsr(console, 0, 0x7C1) == 0);
        REQUIRE(vc_getCpuState(console) == VC_CPU_RUNNING);
    }

    SECTION("out of range thread ids read 0") {
        REQUIRE(vc_getThreadWaitKey(console, 8) == 0);
        REQUIRE(vc_getThreadSleepUntil(console, -1) == 0);
        REQUIRE(vc_getThreadInstret(console, 99) == 0);
        REQUIRE(vc_getThreadCsr(console, 8, vc::CSR_MTVEC) == 0);
    }

    SECTION("the waitkey, sleep and instret getters start at 0") {
        REQUIRE(vc_getThreadWaitKey(console, 0) == 0);
        REQUIRE(vc_getThreadSleepUntil(console, 0) == 0);
        REQUIRE(vc_getThreadInstret(console, 0) == 0);
    }

    SECTION("setting the pc of a thread") {
        vc_setThreadPc(console, 5, 0x01A0'0040);
        REQUIRE(vc_getThreadPc(console, 5) == 0x01A0'0040);
    }

    vc_destroy(console);
}

//----- memory card (13 3.10, 15 3.9)

namespace
{

constexpr size_t MC_MIB = 1024 * 1024;

// a running console: ROM `j .` at 0x100 (a frame boundary only applies changes while running)
VC_Console_t* runningConsole()
{
    std::vector<uint8_t> rom(0x104, 0);
    rom[0x100] = 0x6F;                                      // j .
    VC_Console_t* console = vc_create();
    REQUIRE(console != nullptr);
    REQUIRE(vc_initialize(console));
    REQUIRE(vc_loadRomData(console, rom.data(), rom.size()));
    vc_reset(console);
    vc_resume(console);
    return console;
}

} // namespace

TEST_CASE("Host memory card calls", "[host-api][memcard]") {
    VC_Console_t* console = runningConsole();

    std::vector<uint8_t> img(16 * MC_MIB);
    REQUIRE(vc_formatMemcardImage(img.data(), img.size(), 0x1234, "HOST CARD"));

    SECTION("an inserted card is in the slot after the frame, unchanged") {
        size_t size = 99;
        REQUIRE(vc_getMemcardImage(console, &size) == nullptr);
        REQUIRE(size == 0);

        REQUIRE(vc_insertMemcard(console, img.data(), img.size(), false));
        vc_runFrame(console);
        const uint8_t* got = vc_getMemcardImage(console, &size);
        REQUIRE(got != nullptr);
        REQUIRE(size == 16 * MC_MIB);
        REQUIRE(std::equal(img.begin(), img.end(), got));
        REQUIRE_FALSE(vc_takeMemcardFlush(console));
    }

    SECTION("an insert of a bad size is refused") {
        REQUIRE_FALSE(vc_insertMemcard(console, img.data(), img.size() - 1, false));
        REQUIRE_FALSE(vc_insertMemcard(console, nullptr, img.size(), false));
        vc_runFrame(console);
        size_t size = 99;
        REQUIRE(vc_getMemcardImage(console, &size) == nullptr);
        REQUIRE(size == 0);
    }

    SECTION("a removed card is given back once, after the frame") {
        REQUIRE(vc_insertMemcard(console, img.data(), img.size(), true));
        vc_runFrame(console);
        vc_removeMemcard(console);
        size_t size = 99;
        REQUIRE(vc_takeRemovedMemcard(console, &size) == nullptr);
        REQUIRE(size == 0);
        vc_runFrame(console);
        REQUIRE(vc_getMemcardImage(console, &size) == nullptr);

        const uint8_t* removed = vc_takeRemovedMemcard(console, &size);
        REQUIRE(removed != nullptr);
        REQUIRE(size == 16 * MC_MIB);
        REQUIRE(std::equal(img.begin(), img.end(), removed));
        REQUIRE(vc_takeRemovedMemcard(console, &size) == nullptr);
        REQUIRE(size == 0);
    }

    vc_destroy(console);
}

TEST_CASE("Host memory card calls with a null or uninitialized console", "[host-api][memcard]") {
    std::vector<uint8_t> img(16 * MC_MIB);
    REQUIRE(vc_formatMemcardImage(img.data(), img.size(), 1, nullptr));
    VC_Console_t* blank = vc_create();
    REQUIRE(blank != nullptr);

    for (VC_Console_t* console : { static_cast<VC_Console_t*>(nullptr), blank }) {
        REQUIRE_FALSE(vc_insertMemcard(console, img.data(), img.size(), false));
        vc_removeMemcard(console);
        size_t size = 99;
        REQUIRE(vc_getMemcardImage(console, &size) == nullptr);
        REQUIRE(size == 0);
        REQUIRE_FALSE(vc_takeMemcardFlush(console));
        size = 99;
        REQUIRE(vc_takeRemovedMemcard(console, &size) == nullptr);
        REQUIRE(size == 0);
        REQUIRE(vc_getMemcardImage(console, nullptr) == nullptr);
        REQUIRE(vc_takeRemovedMemcard(console, nullptr) == nullptr);
    }
    vc_destroy(blank);
}

TEST_CASE("vc_formatMemcardImage refuses bad arguments", "[host-api][memcard]") {
    std::vector<uint8_t> img(16 * MC_MIB, 0xAA);
    const std::string label32(32, 'L');
    const std::string label33(33, 'L');

    REQUIRE_FALSE(vc_formatMemcardImage(img.data(), img.size(), 1, label33.c_str()));
    REQUIRE_FALSE(vc_formatMemcardImage(img.data(), img.size() - 1, 1, ""));
    REQUIRE_FALSE(vc_formatMemcardImage(img.data(), img.size(), 0x4000'0000, ""));
    REQUIRE_FALSE(vc_formatMemcardImage(nullptr, img.size(), 1, ""));
    REQUIRE(img[0] == 0xAA);                                // untouched
    REQUIRE(vc_formatMemcardImage(img.data(), img.size(), 1, label32.c_str()));
}

// DMA channel 1 is wired to the slot device of a real console: a start with no card is accepted (13 3.3).
// Through the internal Console object, as test_console.cpp does: libvc has no DMA call.
TEST_CASE("Console: DMA channel 1 has its device with an empty slot", "[host-api][memcard]") {
    vc::Console c;
    REQUIRE(c.initialize());
    c.getMemory().write32(vc::MMAP_HEAP, 0x1234'5678);

    vc::Dma& dma = c.getDma();
    const vc::u32 group = vc::DMA_CH_BASE + vc::DMA_CH_CARD * vc::DMA_CH_SIZE;
    vc::Cartridge no_cart;
    const vc::DmaStart start{ vc::Mode::M, vc::Mode::M, 0, c.getTotalCycles(), c.getMemory(), no_cart };
    vc::u32 event = 0;
    REQUIRE(dma.writeRegister(group + vc::DMA_SRC, 4, vc::MMAP_HEAP, start, event));
    REQUIRE(dma.writeRegister(group + vc::DMA_SRC_OFFSET, 4, 0, start, event));
    REQUIRE(dma.writeRegister(group + vc::DMA_LEN, 4, 4, start, event));
    REQUIRE(dma.writeRegister(group + vc::DMA_CTL, 4, vc::DMA_CTL_START | vc::DMA_CTL_DIR, start, event));
    REQUIRE(event == 0);
    REQUIRE(dma.errorCode(vc::DMA_CH_CARD) == 0);
    REQUIRE(dma.isBusy(vc::DMA_CH_CARD));
}
