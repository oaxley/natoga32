#include <catch2/catch_all.hpp>

#include "vc/vc.h"
#include "core/cpu/csr.h"
#include "core/constants.h"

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
