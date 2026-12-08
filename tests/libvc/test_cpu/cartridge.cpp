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
 * @brief	Tests - cartridge device seen from the CPU: CH, CW, register page, thread state (07)
 */

#include <catch2/catch_all.hpp>

#include "cartridge_builder.h"
#include "instruction_test.h"
#include "core/cartridge/cartridge.h"
#include "core/cpu/csr.h"
#include "vc/exceptions.h"

using namespace vc;

namespace
{

constexpr u32 TRAP_HANDLER = 0x0000'0200;
constexpr u32 USER = MMAP_CODE + 0x400;         // U code, in .text

constexpr u32 LW_X3_X1  = 0x0000A183;           // LW x3, 0(x1)
constexpr u32 LH_X3_X1  = 0x00009183;           // LH x3, 0(x1)
constexpr u32 LB_X3_X1  = 0x00008183;           // LB x3, 0(x1)
constexpr u32 LBU_X3_X1 = 0x0000C183;           // LBU x3, 0(x1)
constexpr u32 SW_X2_X1  = 0x0020A023;           // SW x2, 0(x1)
constexpr u32 SB_X2_X1  = 0x00208023;           // SB x2, 0(x1)
constexpr u32 SW_X4_X1  = 0x0040A023;           // SW x4, 0(x1)
constexpr u32 LW_X3_X6  = 0x00032183;           // LW x3, 0(x6)
constexpr u32 MRET      = 0x3020'0073;

constexpr u32 ASSET_SIZE = 0x2000;              // the TILS asset (id 1)
constexpr u32 SELECT_1 = CART_ASSET_IN_USE | 1;
constexpr u32 SELECT_2 = CART_ASSET_IN_USE | 2;

/// Cartridge with two TILS assets: id 1 = 8 KiB counting pattern, id 2 = 16 bytes of 0xA0 + i
std::vector<u8> cartridgeFile()
{
    std::vector<u8> pattern(ASSET_SIZE);
    for (size_t i = 0; i < pattern.size(); ++i) {
        pattern[i] = static_cast<u8>(i);
    }
    std::vector<u8> second(16);
    for (size_t i = 0; i < second.size(); ++i) {
        second[i] = static_cast<u8>(0xA0 + i);
    }

    test::CartBuilder builder;
    builder.chunks.push_back({ "TILS", pattern, 0 });
    builder.chunks.push_back({ "TILS", second, 0 });
    return builder.build();
}

/// InstructionTest with a checked cartridge and a trap handler
struct CartridgeCpuTest : InstructionTest
{
    std::vector<u8> file = cartridgeFile();
    Cartridge cart;

    CartridgeCpuTest()
    {
        cart.insert(file);
        cart.check();
        cpu.setCartridge(&cart);
        writeCsr(CSR_MTVEC, TRAP_HANDLER);
    }

    /// run one instruction in M with x1 = addr and x2 = x2_value, return the address of the instruction
    u32 run(u32 instr, u32 addr, u32 x2_value = 0)
    {
        reset();                                    // the instruction goes at MMAP_CODE, PC = it, even after a trap
        setReg(1, addr);
        setReg(2, x2_value);
        loadInstruction(instr);
        u32 instr_addr = getPC();
        execute();
        return instr_addr;
    }

    /// same, in U: mret to USER, then the instruction at USER
    void runU(u32 instr, u32 addr, u32 x2_value = 0)
    {
        writeCsr(CSR_MEPC, USER);
        writeCsr(CSR_MSTATUS, 0);                   // MPP = U
        reset();
        loadInstruction(MRET);
        execute();
        REQUIRE(getCtx().getMode() == Mode::U);
        setReg(1, addr);
        setReg(2, x2_value);
        mem.write32(USER, instr);
        execute();
    }

    u32 cause() { return readCsr(CSR_MCAUSE); }
    u32 tval() { return readCsr(CSR_MTVAL); }
    CartThreadState& state(int tid = 0) { return getCtx(tid).getCartState(); }
};

}

TEST_CASE("Cartridge Header zone (CH)", "[cpu][cartridge]") {
    CartridgeCpuTest test;

    SECTION("lw, lh, lb read the file header") {
        test.run(LW_X3_X1, MMAP_CART_HEADER);
        REQUIRE(test.getReg(3) == 0x32334E7F);
        REQUIRE(test.deltaPC() == 4);

        test.run(LH_X3_X1, MMAP_CART_HEADER + 2);
        REQUIRE(test.getReg(3) == 0x3233);

        test.run(LB_X3_X1, MMAP_CART_HEADER);
        REQUIRE(test.getReg(3) == 0x7F);
    }

    SECTION("IHDR at +0x10, INDX at +0x50") {
        test.run(LW_X3_X1, MMAP_CART_HEADER + CH_IHDR);
        REQUIRE(test.getReg(3) == test::get32(test.file, test::chunkOffset(test.file, 0) + 8));

        test.run(LW_X3_X1, MMAP_CART_HEADER + CH_INDX);
        REQUIRE(test.getReg(3) == 0x5643'5352);                 // "RSCV", asset 0
        test.run(LW_X3_X1, MMAP_CART_HEADER + CH_INDX + 16 + 12);
        REQUIRE(test.getReg(3) == ASSET_SIZE);                  // length of asset 1
    }

    SECTION("reads 0 past INDX") {
        test.setReg(3, 0x1234);
        test.run(LW_X3_X1, MMAP_CART_HEADER + CH_INDX + 3 * 16);
        REQUIRE(test.getReg(3) == 0);
        test.run(LW_X3_X1, MMAP_CART_HEADER + MMAP_CART_HEADER_SIZE - 4);
        REQUIRE(test.getReg(3) == 0);
        REQUIRE(test.cause() == 0);
    }

    SECTION("reads 0 with no cartridge and with an invalid one") {
        test.cpu.setCartridge(nullptr);
        test.run(LW_X3_X1, MMAP_CART_HEADER);
        REQUIRE(test.getReg(3) == 0);

        auto bad = test.file;
        bad[0] = 0;
        test.cart.insert(bad);
        test.cart.check();
        test.cpu.setCartridge(&test.cart);
        test.run(LW_X3_X1, MMAP_CART_HEADER + 4);
        REQUIRE(test.getReg(3) == 0);
        REQUIRE(test.cause() == 0);
    }

    SECTION("store: cause 7, fetch: cause 1, misaligned: cause 4") {
        test.run(SW_X2_X1, MMAP_CART_HEADER, 0xDEAD'BEEF);
        REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
        REQUIRE(test.tval() == MMAP_CART_HEADER);

        test.run(LW_X3_X1, MMAP_CART_HEADER + 2);
        REQUIRE(test.cause() == CPU_LOAD_ADDRESS_MISALIGNED);

        test.getCtx().setPC(MMAP_CART_HEADER + 0x100);
        test.execute();
        REQUIRE(test.cause() == CPU_INSTRUCTION_ACCESS_FAULT);
        REQUIRE(test.tval() == MMAP_CART_HEADER + 0x100);
        REQUIRE(test.getPC() == TRAP_HANDLER);
    }
}

TEST_CASE("Cartridge register page", "[cpu][cartridge]") {
    CartridgeCpuTest test;

    SECTION("CART_ID, CART_STATUS, CART_INDX_COUNT with a valid cartridge") {
        test.run(LW_X3_X1, CART_REG_ID);
        REQUIRE(test.getReg(3) == 0x0006'0100);
        test.run(LW_X3_X1, CART_REG_STATUS);
        REQUIRE(test.getReg(3) == 3);
        test.run(LW_X3_X1, CART_REG_INDX_COUNT);
        REQUIRE(test.getReg(3) == 3);
        REQUIRE(test.cause() == 0);
    }

    SECTION("with no cartridge and with an invalid one") {
        test.cpu.setCartridge(nullptr);
        test.run(LW_X3_X1, CART_REG_STATUS);
        REQUIRE(test.getReg(3) == 0);
        test.run(LW_X3_X1, CART_REG_ID);
        REQUIRE(test.getReg(3) == 0x0006'0100);

        auto bad = test.file;
        bad[0] = 0;
        test.cart.insert(bad);
        test.cart.check();
        test.cpu.setCartridge(&test.cart);
        test.run(LW_X3_X1, CART_REG_STATUS);
        REQUIRE(test.getReg(3) == (1u | (1u << 8)));
        test.run(LW_X3_X1, CART_REG_INDX_COUNT);
        REQUIRE(test.getReg(3) == 0);
    }

    SECTION("a store to a read-only register: cause 7") {
        auto reg = GENERATE(CART_REG_ID, CART_REG_STATUS, CART_REG_INDX_COUNT);
        test.run(SW_X2_X1, reg, 5);
        REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
        REQUIRE(test.tval() == reg);
    }

    SECTION("lw / sw only, used offsets only, page 0 only, cartridge slot only") {
        test.run(LB_X3_X1, CART_REG_STATUS);
        REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
        test.run(SB_X2_X1, CART_REG_ASSET, 0);
        REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
        test.run(LW_X3_X1, IO_CARTRIDGE + 0x14);
        REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
        test.run(LW_X3_X1, IO_CARTRIDGE + IO_PAGE_SIZE);
        REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
        test.run(SW_X2_X1, IO_CARTRIDGE + IO_PAGE_SIZE + 8, 0);
        REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
        test.run(LW_X3_X1, IO_BASE);                            // free slot
        REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
        REQUIRE(test.tval() == IO_BASE);
    }

    SECTION("a fetch in the I/O region: cause 1") {
        test.getCtx().setPC(CART_REG_ID);
        test.execute();
        REQUIRE(test.cause() == CPU_INSTRUCTION_ACCESS_FAULT);
    }

    SECTION("CART_ASSET: select a valid id, the position goes back to 0") {
        test.state().window_pos = 7;
        test.run(SW_X2_X1, CART_REG_ASSET, SELECT_1);
        REQUIRE(test.cause() == 0);
        REQUIRE(test.state().asset == SELECT_1);
        REQUIRE(test.state().window_pos == 0);
        test.run(LW_X3_X1, CART_REG_ASSET);
        REQUIRE(test.getReg(3) == SELECT_1);
    }

    SECTION("CART_ASSET: refused values leave the register unchanged") {
        test.state().asset = SELECT_1;
        auto value = GENERATE(CART_ASSET_IN_USE | 3, CART_ASSET_IN_USE | 0x1000 | 1, 0x0000'0001u);
        test.run(SW_X2_X1, CART_REG_ASSET, value);
        REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
        REQUIRE(test.tval() == CART_REG_ASSET);
        REQUIRE(test.state().asset == SELECT_1);
    }

    SECTION("CART_ASSET: bit 31 with no cartridge or an invalid one faults, deselect is accepted") {
        test.cpu.setCartridge(nullptr);
        test.run(SW_X2_X1, CART_REG_ASSET, CART_ASSET_IN_USE);
        REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);

        test.writeCsr(CSR_MCAUSE, 0);
        test.state().asset = SELECT_1;
        test.run(SW_X2_X1, CART_REG_ASSET, 0);
        REQUIRE(test.cause() == 0);
        REQUIRE(test.state().asset == 0);
    }

    SECTION("CART_WINDOW_POS: bits 0-15 stored, bits 16-31 fault") {
        test.run(SW_X2_X1, CART_REG_WINDOW_POS, 0xFFFF);
        REQUIRE(test.state().window_pos == 0xFFFF);
        test.run(LW_X3_X1, CART_REG_WINDOW_POS);
        REQUIRE(test.getReg(3) == 0xFFFF);
        REQUIRE(test.cause() == 0);

        test.run(SW_X2_X1, CART_REG_WINDOW_POS, 0x1'0000);
        REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);
        REQUIRE(test.state().window_pos == 0xFFFF);
    }
}

TEST_CASE("Cartridge Window zone (CW)", "[cpu][cartridge]") {
    CartridgeCpuTest test;
    test.state().asset = SELECT_1;

    SECTION("first and last bytes of the asset") {
        test.run(LW_X3_X1, MMAP_CART_WINDOW);
        REQUIRE(test.getReg(3) == 0x0302'0100);
        test.run(LBU_X3_X1, MMAP_CART_WINDOW + ASSET_SIZE - 1);
        REQUIRE(test.getReg(3) == 0xFF);
        test.run(LB_X3_X1, MMAP_CART_WINDOW + 0x90);
        REQUIRE(test.getReg(3) == 0xFFFF'FF90);
        REQUIRE(test.cause() == 0);
    }

    SECTION("first byte past the asset, and a lw ending past it: cause 5, rd unchanged") {
        test.setReg(3, 0x1234);
        test.run(LBU_X3_X1, MMAP_CART_WINDOW + ASSET_SIZE);
        REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
        REQUIRE(test.tval() == MMAP_CART_WINDOW + ASSET_SIZE);
        REQUIRE(test.getReg(3) == 0x1234);

        test.state().asset = SELECT_2;                          // 16 bytes
        test.run(LW_X3_X1, MMAP_CART_WINDOW + 16);
        REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
    }

    SECTION("no asset selected: cause 5") {
        test.state().asset = 0;
        test.run(LBU_X3_X1, MMAP_CART_WINDOW);
        REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);
        REQUIRE(test.getPC() == TRAP_HANDLER);
    }

    SECTION("a position p reads p x 4096 further") {
        test.state().window_pos = 1;
        test.run(LW_X3_X1, MMAP_CART_WINDOW + 4);
        REQUIRE(test.getReg(3) == 0x0706'0504);                 // asset offset 0x1004
        test.run(LBU_X3_X1, MMAP_CART_WINDOW + 0x1000);
        REQUIRE(test.cause() == CPU_LOAD_ACCESS_FAULT);         // asset offset 0x2000
    }

    SECTION("store: cause 7, fetch: cause 1") {
        test.run(SW_X2_X1, MMAP_CART_WINDOW, 1);
        REQUIRE(test.cause() == CPU_STORE_ACCESS_FAULT);

        test.getCtx().setPC(MMAP_CART_WINDOW);
        test.execute();
        REQUIRE(test.cause() == CPU_INSTRUCTION_ACCESS_FAULT);
        REQUIRE(test.tval() == MMAP_CART_WINDOW);
    }

    SECTION("the old window address is Audio RAM now, not the cartridge") {
        test.setReg(3, 0x1234);
        test.run(LW_X3_X1, 0x0036'0000);
        REQUIRE(test.cause() == 0);
        REQUIRE(test.getReg(3) == 0);
    }
}

TEST_CASE("Cartridge state per thread", "[cpu][cartridge]") {
    CartridgeCpuTest test;

    SECTION("is cleared at reset") {
        REQUIRE(test.state().asset == 0);
        REQUIRE(test.state().window_pos == 0);
    }

    SECTION("two threads read their own asset, with yield.t between the loads") {
        // thread 0 selects asset 1, creates thread 1 and gives it the CPU
        test.setReg(1, CART_REG_ASSET);
        test.setReg(4, SELECT_1);
        test.setReg(6, MMAP_CART_WINDOW);
        test.setReg(3, MMAP_CODE + 0x100);
        test.loadInstruction(SW_X4_X1);
        test.loadInstruction(0x0001810b);       // NEW.T x2, x3
        test.loadInstruction(0x0000100b);       // YIELD.T
        test.execute(3);
        REQUIRE(test.cpu.getCurrentThreadID() == 1);
        REQUIRE(test.state(1).asset == 0);      // a new thread starts with nothing selected

        // thread 1 selects asset 2, reads, gives the CPU back
        test.setReg(1, CART_REG_ASSET, 1);
        test.setReg(4, SELECT_2, 1);
        test.setReg(6, MMAP_CART_WINDOW, 1);
        test.loadInstruction(SW_X4_X1, 0x100, 1);
        test.loadInstruction(LW_X3_X6, 0x100, 1);
        test.loadInstruction(0x0000100b, 0x100, 1);
        test.execute(3);
        REQUIRE(test.cpu.getCurrentThreadID() == 0);

        // thread 0 reads again
        test.loadInstruction(LW_X3_X6);
        test.execute();

        REQUIRE(test.getReg(3, 1) == 0xA3A2'A1A0);
        REQUIRE(test.getReg(3, 0) == 0x0302'0100);
        REQUIRE(test.state(0).asset == SELECT_1);
        REQUIRE(test.state(1).asset == SELECT_2);
        REQUIRE(test.cause() == 0);
    }

    SECTION("a reused slot starts with nothing selected") {
        test.state(1).asset = SELECT_2;
        test.state(1).window_pos = 3;

        test.setReg(3, MMAP_CODE + 0x100);
        test.loadInstruction(0x0001810b);       // NEW.T x2, x3
        test.execute();

        REQUIRE(test.getReg(2) == 1);
        REQUIRE(test.state(1).asset == 0);
        REQUIRE(test.state(1).window_pos == 0);
    }
}

TEST_CASE("Cartridge zones: U and M behave the same", "[cpu][cartridge][privilege]") {
    struct Case { const char* name; u32 instr; u32 addr; u32 x2; u32 cause; };
    const Case cases[] = {
        { "CH load",            LW_X3_X1, MMAP_CART_HEADER,             0, 0 },
        { "CH store",           SW_X2_X1, MMAP_CART_HEADER,             0, CPU_STORE_ACCESS_FAULT },
        { "CW load",            LW_X3_X1, MMAP_CART_WINDOW,             0, 0 },
        { "CW past the asset",  LW_X3_X1, MMAP_CART_WINDOW + ASSET_SIZE, 0, CPU_LOAD_ACCESS_FAULT },
        { "CW store",           SW_X2_X1, MMAP_CART_WINDOW,             0, CPU_STORE_ACCESS_FAULT },
        { "CART_STATUS load",   LW_X3_X1, CART_REG_STATUS,                  0, 0 },
        { "CART_STATUS store",  SW_X2_X1, CART_REG_STATUS,                  0, CPU_STORE_ACCESS_FAULT },
        { "CART_ASSET store",   SW_X2_X1, CART_REG_ASSET,                   SELECT_2, 0 },
        { "CART_ASSET bad id",  SW_X2_X1, CART_REG_ASSET,                   CART_ASSET_IN_USE | 9, CPU_STORE_ACCESS_FAULT },
        { "page 1",             LW_X3_X1, IO_CARTRIDGE + IO_PAGE_SIZE,  0, CPU_LOAD_ACCESS_FAULT },
    };
    auto c = GENERATE_REF(Catch::Generators::from_range(std::begin(cases), std::end(cases)));
    CAPTURE(c.name);

    CartridgeCpuTest m;
    m.state().asset = SELECT_1;
    m.run(c.instr, c.addr, c.x2);

    CartridgeCpuTest u;
    u.state().asset = SELECT_1;
    u.runU(c.instr, c.addr, c.x2);

    REQUIRE(m.cause() == c.cause);
    REQUIRE(u.cause() == c.cause);
    REQUIRE(m.getReg(3) == u.getReg(3));
    REQUIRE(m.state().asset == u.state().asset);
}
