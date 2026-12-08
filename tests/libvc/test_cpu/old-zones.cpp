#include <catch2/catch_all.hpp>

#include "instruction_test.h"
#include "core/cpu/csr.h"
#include "vc/exceptions.h"

using namespace vc;

// the addresses of the removed CSR, register and thread control block zones (01 step 3) are plain memory:
// a program can read and write them, and this never changes the CPU state
TEST_CASE("Old CSR and thread zones are plain memory", "[cpu][memory]") {
    InstructionTest test;

    SECTION("a store to the old CSR zone does not change the CSR") {
        test.writeCsr(CSR_MTVEC, 0x0000'0200);
        test.mem.write32(0x0020'1000 + CSR_MTVEC * 4, 0xDEAD'BEEF);
        REQUIRE(test.readCsr(CSR_MTVEC) == 0x0000'0200);
    }

    SECTION("a store to the old register zone does not change the registers") {
        test.setReg(3, 0x1234);
        test.mem.write32(0x0020'5000 + 3 * 4, 0xDEAD'BEEF);
        REQUIRE(test.getReg(3) == 0x1234);
    }

    SECTION("a store to the old TCB zone does not change the thread state") {
        test.mem.write8(0x0020'5400, static_cast<u8>(ThreadState::Dead));
        REQUIRE(test.getCtx(0).getState() == ThreadState::Running);
    }
}
