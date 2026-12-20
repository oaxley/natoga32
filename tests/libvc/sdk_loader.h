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
 * @brief	Tests - loads an SDK test program (tests/sdk/test_<name>.s) into a Console (16 5.3)
 *
 * Deviation from spec 5.3: the loader reads the .rscv and .sym files straight
 * from the assembler output, without n32pack and the .n32 file. The packed
 * path comes with the boot ROM tests in branch 3.
 */

#pragma once

#include <cstddef>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "vc/types.h"
#include "console.h"
#include "core/cpu/cpu.h"
#include "core/cpu/csr.h"
#include "core/memory/memory.h"

namespace sdktest {

using vc::u8;
using vc::u32;

// result block offsets, mirror of tests/sdk/sdk_test.inc
constexpr u32 T_MAGIC = 0;
constexpr u32 T_RUN = 4;
constexpr u32 T_FAILED = 8;
constexpr u32 T_FIRST = 12;
constexpr u32 T_DONE = 16;
constexpr u32 T_CAUSE = 20;
constexpr u32 T_EPC = 24;
constexpr u32 T_ARMED = 28;
constexpr u32 T_FAILS = 32;
constexpr u32 T_MSG = 36;
constexpr u32 T_RA = 40;
constexpr u32 T_SIZE = 44;
constexpr u32 T_MAGIC_VALUE = 0x5444'4B53;

// a whole file (throws when it cannot be read)
inline std::vector<u8> readFile(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        throw std::runtime_error("cannot open " + path);
    }
    return std::vector<u8>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

namespace detail {

inline u32 le32(const std::vector<u8>& b, size_t at)
{
    if (at + 4 > b.size()) {
        throw std::runtime_error("truncated chunk");
    }
    return u32(b[at]) | (u32(b[at + 1]) << 8) | (u32(b[at + 2]) << 16) | (u32(b[at + 3]) << 24);
}

// checks [len][type] and returns the data length; the data starts at 8
inline u32 chunkData(const std::vector<u8>& b, const char* type)
{
    if (b.size() < 12 || std::string(b.begin() + 4, b.begin() + 8) != type) {
        throw std::runtime_error(std::string("not a ") + type + " chunk");
    }
    u32 len = le32(b, 0);
    if (8 + size_t(len) > b.size()) {
        throw std::runtime_error("chunk length past the end of the file");
    }
    return len;
}

} // namespace detail

// dSYM chunk: [len]["dSYM"][count][entries][pad][crc] -> name -> address
inline std::map<std::string, u32> parseDsym(const std::vector<u8>& b)
{
    const size_t end = 8 + detail::chunkData(b, "dSYM");
    std::map<std::string, u32> sym;
    u32 count = detail::le32(b, 8);
    size_t at = 12;
    for (u32 i = 0; i < count; ++i) {
        u32 addr = detail::le32(b, at);
        size_t nameLen = size_t(b.at(at + 6)) | (size_t(b.at(at + 7)) << 8);
        if (at + 8 + nameLen > end) {
            throw std::runtime_error("dSYM entry past the end of the chunk");
        }
        sym[std::string(b.begin() + at + 8, b.begin() + at + 8 + nameLen)] = addr;
        at += 8 + ((nameLen + 3) & ~size_t(3));
    }
    return sym;
}

struct Section
{
    u8 kind;        // 1 text, 2 data, 3 rodata, 4 bss
    u32 load;
    u32 size;
    std::vector<u8> data;   // empty for bss
};

// RSCV chunk: [len]["RSCV"][sections][pad][crc]
inline std::vector<Section> parseRscv(const std::vector<u8>& b)
{
    const size_t end = 8 + detail::chunkData(b, "RSCV");
    std::vector<Section> sections;
    size_t at = 8;
    while (at + 12 <= end) {
        Section s{b[at], detail::le32(b, at + 4), detail::le32(b, at + 8), {}};
        at += 12;
        if (s.kind != 4) {
            if (at + s.size > end) {
                throw std::runtime_error("RSCV section past the end of the chunk");
            }
            s.data.assign(b.begin() + at, b.begin() + at + s.size);
            at += (size_t(s.size) + 3) & ~size_t(3);
        }
        sections.push_back(std::move(s));
    }
    return sections;
}

struct Program
{
    std::map<std::string, u32> sym;
};

// resets the console, writes the sections, starts thread 0 in U at t_main
// with mtvec = t_trap. No ROM is needed. With `cart`, that cartridge file is
// inserted before the reset, so the device sees it during the test.
inline Program load(vc::Console& c, const std::string& rscvPath, const std::string& symPath,
                    const std::vector<u8>* cart = nullptr)
{
    Program p{parseDsym(readFile(symPath))};
    auto sections = parseRscv(readFile(rscvPath));

    if (cart != nullptr && !c.loadCartridge(cart->data(), cart->size())) {
        throw std::runtime_error("cartridge refused by loadCartridge");
    }
    c.reset();
    auto& mem = c.getMemory();
    for (const auto& s : sections) {
        for (u32 i = 0; i < s.size; ++i) {
            mem.write8(s.load + i, s.kind == 4 ? 0 : s.data[i]);
        }
    }

    // sp = STACK_TOP(0) and mscratch = KSTACK_TOP(0) are set by the reset
    auto& cpu = c.getCPU();
    auto& thread = cpu.getThread(0);
    thread.setPC(p.sym.at("t_main"));
    thread.setMode(vc::Mode::U);
    cpu.pokeCSR(vc::CSR_MTVEC, p.sym.at("t_trap"), 0);
    c.resume();
    return p;
}

struct Result
{
    u32 magic, run, failed, first, done, cause, epc;
};

inline Result readResult(vc::Console& c, const Program& p)
{
    const auto& mem = c.getMemory();
    const u32 base = p.sym.at("t_result");
    return Result{mem.read32(base + T_MAGIC), mem.read32(base + T_RUN), mem.read32(base + T_FAILED),
                  mem.read32(base + T_FIRST), mem.read32(base + T_DONE), mem.read32(base + T_CAUSE),
                  mem.read32(base + T_EPC)};
}

// runs frames until T_DONE is set, at most maxFrames
inline Result runUntilDone(vc::Console& c, const Program& p, int maxFrames = 600)
{
    const u32 done = p.sym.at("t_result") + T_DONE;
    for (int frame = 0; frame < maxFrames && c.getMemory().read32(done) == 0; ++frame) {
        c.runFrame();
    }
    return readResult(c, p);
}

} // namespace sdktest
