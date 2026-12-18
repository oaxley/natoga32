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
 * @brief	Tests - Memory card in the boot ROM: n32card wrappers, Card RAM names and a console
 *          booted on tests/cartridge/boot/memcard.s (13 3.11-3.15)
 */
#pragma once

// standard library headers
#include <sys/wait.h>
#include <unistd.h>
#include <catch2/catch_all.hpp>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

// program-specific headers
#include "console.h"
#include "core/memcard/memcard.h"
#include "core/memory/memory.h"
#include "vc/types.h"

namespace mc {

using vc::i32;
using vc::u8;
using vc::u16;
using vc::u32;
using vc::u64;

//----- Card RAM and ROM state, rom/rom.inc (13 3.11)

constexpr u32 CARD_RAM = 0x0027'0000;
constexpr u32 CR_FAT = CARD_RAM + 0x00000;
constexpr u32 CR_DIR = CARD_RAM + 0x10000;
constexpr u32 CR_ZERO = CARD_RAM + 0x20000;
constexpr u32 CR_WORK = CARD_RAM + 0x21000;
constexpr u32 CR_CARD = CARD_RAM + 0x22000;
constexpr u32 CR_GAME = CARD_RAM + 0x22100;
constexpr u32 CR_HANDLES = CARD_RAM + 0x22200;
constexpr u32 CR_MUTEX = CARD_RAM + 0x22300;
constexpr u32 CR_NAME = CARD_RAM + 0x22400;
constexpr u32 CR_HEADER = CARD_RAM + 0x23000;
constexpr u32 CR_SEEN1 = CARD_RAM + 0x24000;
constexpr u32 CR_SEEN2 = CARD_RAM + 0x25000;

constexpr u32 CS_MOUNTED = 0x00;
constexpr u32 CS_WP = 0x04;
constexpr u32 CS_BLOCKS = 0x08;
constexpr u32 CS_FAT_BLOCKS = 0x0C;
constexpr u32 CS_DIR_START = 0x10;
constexpr u32 CS_DATA_START = 0x14;
constexpr u32 CS_FREE = 0x18;
constexpr u32 CS_DIRTY_SET = 0x1C;
constexpr u32 CS_WAS_DIRTY = 0x20;
constexpr u32 CS_DEV_ERR = 0x24;

constexpr u32 CR_STAGE = CARD_RAM + 0x28000;    // 4 staging blocks of 4 KiB, one per handle

// a handle, from CR_HANDLES + h * 64 (rom/rom.inc)
constexpr u32 MC_HANDLE_SIZE = 64;
constexpr u32 HS_MODE = 0x00;
constexpr u32 HS_STALE = 0x04;
constexpr u32 HS_SLOT = 0x08;
constexpr u32 HS_SIZE = 0x0C;
constexpr u32 HS_FIRST = 0x10;
constexpr u32 HS_LAST = 0x14;
constexpr u32 HS_CRC = 0x18;
constexpr u32 HS_TYPE = 0x1C;
constexpr u32 HS_NAME = 0x20;

constexpr u32 GS_ID = 0x00;
constexpr u32 GS_MCRD_COUNT = 0x08;
constexpr u32 GS_INIT = 0x0C;
constexpr u32 GS_MCRD = 0x10;

// ROM state block at vc::ROMRAM_STATE (rom/rom.inc)
constexpr u32 RS_BOOT_STATE = 0x00;
constexpr u32 BOOT_RUNNING = 1;

//----- tests/cartridge/boot/memcard.s: the mailboxes (go, nr, a0-a3, result, done count)

constexpr u32 MAILBOX = 0x0140'0000;
constexpr u32 MAILBOX_SIZE = 0x20;
constexpr u32 MB_GO = 0x00;
constexpr u32 MB_NR = 0x04;
constexpr u32 MB_A0 = 0x08;
constexpr u32 MB_A1 = 0x0C;
constexpr u32 MB_A2 = 0x10;
constexpr u32 MB_A3 = 0x14;
constexpr u32 MB_RESULT = 0x18;
constexpr u32 MB_DONE = 0x1C;
constexpr u32 GAME_BUFFERS = 0x0100'0000;       // 2 MiB of .bss

//----- files

inline std::vector<u8> readFile(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return {};
    }
    return std::vector<u8>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

inline void writeFile(const std::string& path, const std::vector<u8>& data)
{
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

// the boot ROM image (empty when not built)
inline std::vector<u8> romImage()
{
#if defined(VC_ROMBIOS_PATH)
    return readFile(VC_ROMBIOS_PATH);
#else
    return {};
#endif
}

// a boot test game, like "memcard.n32" or "memcard.rscv" (empty when not built)
inline std::vector<u8> bootFile(const std::string& name)
{
#if defined(VC_BOOT_GAMES_DIR)
    return readFile(std::string(VC_BOOT_GAMES_DIR) + "/" + name);
#else
    (void)name;
    return {};
#endif
}

// true when the n32card tool and its temporary directory are known
inline bool n32cardAvailable()
{
#if defined(VC_N32CARD_EXE) && defined(VC_MEMCARD_TMP_DIR)
    return access(VC_N32CARD_EXE, X_OK) == 0;
#else
    return false;
#endif
}

#if defined(VC_N32CARD_EXE) && defined(VC_MEMCARD_TMP_DIR)

namespace detail
{

inline std::string quote(const std::string& s)
{
    std::string out = "'";
    for (char ch : s) {
        if (ch == '\'') {
            out += "'\\''";
        } else {
            out += ch;
        }
    }
    return out + "'";
}

// a temporary file of VC_MEMCARD_TMP_DIR, removed with the object
struct TmpFile
{
    std::string path;

    TmpFile()
    {
        static int counter = 0;
        path = std::string(VC_MEMCARD_TMP_DIR) + "/mc_" + std::to_string(getpid()) + "_" + std::to_string(counter++);
    }
    ~TmpFile() { std::remove(path.c_str()); }
    TmpFile(const TmpFile&) = delete;
    TmpFile& operator=(const TmpFile&) = delete;
};

inline std::string hexId(u64 id)
{
    char text[24];
    std::snprintf(text, sizeof(text), "0x%016llX", static_cast<unsigned long long>(id));
    return text;
}

} // namespace detail

#endif

//----- n32card (13 3.9)

// runs n32card with `args`; returns stdout and stderr, the exit code in `exitCode`
inline std::string n32card(const std::vector<std::string>& args, int* exitCode)
{
    std::string out;
    int code = -1;
#if defined(VC_N32CARD_EXE) && defined(VC_MEMCARD_TMP_DIR)
    std::string cmd = detail::quote(VC_N32CARD_EXE);
    for (const auto& a : args) {
        cmd += " " + detail::quote(a);
    }
    cmd += " 2>&1";
    if (FILE* p = popen(cmd.c_str(), "r")) {
        char buf[512];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), p)) > 0) {
            out.append(buf, n);
        }
        int status = pclose(p);
        code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    }
#else
    (void)args;
#endif
    if (exitCode) {
        *exitCode = code;
    }
    return out;
}

struct CardFile
{
    u64 owner;
    std::string name;
    u8 type;
    std::vector<u8> data;
};

#if defined(VC_N32CARD_EXE) && defined(VC_MEMCARD_TMP_DIR)

// n32card import of `file` into the image in `card`
inline void importInto(const std::string& card, const CardFile& file)
{
    detail::TmpFile in;
    writeFile(in.path, file.data);
    int code = 0;
    std::string out = n32card({ "import", card, detail::hexId(file.owner), file.name,
                                std::to_string(file.type), in.path }, &code);
    INFO(out);
    REQUIRE(code == 0);
}

#endif

// a card of `mib` MiB, formatted by n32card, with `files` imported in that order
inline std::vector<u8> makeCard(int mib, const std::vector<CardFile>& files)
{
#if defined(VC_N32CARD_EXE) && defined(VC_MEMCARD_TMP_DIR)
    detail::TmpFile card;
    int code = 0;
    std::string out = n32card({ "format", card.path, "--size", std::to_string(mib), "--serial", "AB12z",
                                "--label", "ROM TEST", "--date", "0" }, &code);
    INFO(out);
    REQUIRE(code == 0);
    for (const auto& f : files) {
        importInto(card.path, f);
    }
    return readFile(card.path);
#else
    (void)mib;
    (void)files;
    return {};
#endif
}

// n32card check of an image: its exit code (0 = clean); the report in `out`
inline int checkCard(const std::vector<u8>& img, std::string* out = nullptr)
{
#if defined(VC_N32CARD_EXE) && defined(VC_MEMCARD_TMP_DIR)
    detail::TmpFile card;
    writeFile(card.path, img);
    int code = 0;
    std::string text = n32card({ "check", card.path }, &code);
    if (out) {
        *out = text;
    }
    return code;
#else
    (void)img;
    (void)out;
    return -1;
#endif
}

// the content of a file of the image, nullopt when it is not there
inline std::optional<std::vector<u8>> exportFile(const std::vector<u8>& img, u64 owner, const std::string& name)
{
#if defined(VC_N32CARD_EXE) && defined(VC_MEMCARD_TMP_DIR)
    detail::TmpFile card;
    detail::TmpFile outFile;
    writeFile(card.path, img);
    int code = 0;
    n32card({ "export", card.path, detail::hexId(owner), name, outFile.path }, &code);
    if (code != 0) {
        return std::nullopt;
    }
    return readFile(outFile.path);
#else
    (void)img;
    (void)owner;
    (void)name;
    return std::nullopt;
#endif
}

// n32card ls of an image
inline std::string lsCard(const std::vector<u8>& img)
{
#if defined(VC_N32CARD_EXE) && defined(VC_MEMCARD_TMP_DIR)
    detail::TmpFile card;
    writeFile(card.path, img);
    int code = 0;
    return n32card({ "ls", card.path }, &code);
#else
    (void)img;
    return {};
#endif
}

// the image after n32card check --fix
inline std::vector<u8> fixCard(const std::vector<u8>& img)
{
#if defined(VC_N32CARD_EXE) && defined(VC_MEMCARD_TMP_DIR)
    detail::TmpFile card;
    writeFile(card.path, img);
    int code = 0;
    n32card({ "check", card.path, "--fix" }, &code);
    return readFile(card.path);
#else
    return img;
#endif
}

// the image with `file` imported (replaced when it exists)
inline std::vector<u8> importFile(const std::vector<u8>& img, const CardFile& file)
{
#if defined(VC_N32CARD_EXE) && defined(VC_MEMCARD_TMP_DIR)
    detail::TmpFile card;
    writeFile(card.path, img);
    importInto(card.path, file);
    return readFile(card.path);
#else
    (void)file;
    return img;
#endif
}

// the image without the file
inline std::vector<u8> removeFile(const std::vector<u8>& img, u64 owner, const std::string& name)
{
#if defined(VC_N32CARD_EXE) && defined(VC_MEMCARD_TMP_DIR)
    detail::TmpFile card;
    writeFile(card.path, img);
    int code = 0;
    n32card({ "rm", card.path, detail::hexId(owner), name }, &code);
    return readFile(card.path);
#else
    (void)owner;
    (void)name;
    return img;
#endif
}

//----- a console running the memcard test game

struct McRom
{
    vc::Console c;
    bool poisonCardRam = false;     // fills Card RAM with 0xA5 right after the reset: a warm reset keeps nothing it can rely on

    // loads the ROM and `cart`, queues `card` (none when empty) so the reset applies it, then skips the
    // splash with Start: the game is entered
    void boot(const std::vector<u8>& cart, const std::vector<u8>& card = {}, bool wp = false)
    {
        auto rom = romImage();
        REQUIRE(c.initialize());
        REQUIRE(c.loadCartridge(cart.data(), cart.size()));
        REQUIRE(c.loadROM(rom.data(), rom.size()));
        if (!card.empty()) {
            REQUIRE(c.getMemcard().queueInsert(card.data(), card.size(), wp));
        }
        c.reset();
        if (poisonCardRam) {
            for (u32 off = 0; off < 0x30000; off += 4) {
                c.getMemory().write32(CARD_RAM + off, 0xA5A5'A5A5);
            }
        }
        c.resume();
        REQUIRE(c.getCartridgeStatus() == 3);

        // the small game is loaded in the first splash frames
        for (int frame = 0; frame < 10; ++frame) {
            c.runFrame();
        }
        c.getInput().setPadConnected(0, true, false);
        c.getInput().setPadState(0, vc::PAD_START, 0, 0, 0);
        for (int frame = 0; frame < 5 && c.getMemory().read32(vc::ROMRAM_STATE + RS_BOOT_STATE) != BOOT_RUNNING; ++frame) {
            c.runFrame();
        }
        c.getInput().setPadState(0, 0, 0, 0, 0);
        REQUIRE(c.getMemory().read32(vc::ROMRAM_STATE + RS_BOOT_STATE) == BOOT_RUNNING);
    }

    // writes a call into a mailbox and sets its go word; does not wait
    void start(u32 mailbox, u32 nr, u32 a0, u32 a1 = 0, u32 a2 = 0, u32 a3 = 0)
    {
        auto& mem = c.getMemory();
        const u32 mb = MAILBOX + mailbox * MAILBOX_SIZE;
        mem.write32(mb + MB_NR, nr);
        mem.write32(mb + MB_A0, a0);
        mem.write32(mb + MB_A1, a1);
        mem.write32(mb + MB_A2, a2);
        mem.write32(mb + MB_A3, a3);
        mem.write32(mb + MB_RESULT, 0xFFFF'FFFF);
        mem.write32(mb + MB_GO, 1);
    }

    // true once the call of the mailbox is done (go cleared)
    bool done(u32 mailbox) const
    {
        return c.getMemory().read32(MAILBOX + mailbox * MAILBOX_SIZE + MB_GO) == 0;
    }

    i32 result(u32 mailbox) const
    {
        return static_cast<i32>(c.getMemory().read32(MAILBOX + mailbox * MAILBOX_SIZE + MB_RESULT));
    }

    // a call, run frame by frame until it is done; returns its result
    i32 call(u32 mailbox, u32 nr, u32 a0, u32 a1 = 0, u32 a2 = 0, u32 a3 = 0, int maxFrames = 600)
    {
        start(mailbox, nr, a0, a1, a2, a3);
        for (int frame = 0; frame < maxFrames && !done(mailbox); ++frame) {
            c.runFrame();
        }
        REQUIRE(done(mailbox));
        return result(mailbox);
    }

    // a zero-padded name in game memory
    void writeName(u32 addr, const std::string& name)
    {
        auto& mem = c.getMemory();
        for (size_t i = 0; i <= name.size(); ++i) {
            mem.write8(addr + static_cast<u32>(i), i < name.size() ? static_cast<u8>(name[i]) : 0);
        }
    }

    void writeBytes(u32 addr, const std::vector<u8>& data)
    {
        auto& mem = c.getMemory();
        for (size_t i = 0; i < data.size(); ++i) {
            mem.write8(addr + static_cast<u32>(i), data[i]);
        }
    }

    std::vector<u8> readBytes(u32 addr, u32 n) const
    {
        std::vector<u8> out(n);
        for (u32 i = 0; i < n; ++i) {
            out[i] = c.getMemory().read8(addr + i);
        }
        return out;
    }

    u32 read32(u32 addr) const { return c.getMemory().read32(addr); }

    // copy of the image in the slot
    std::vector<u8> image() const
    {
        size_t size = 0;
        const u8* data = c.getMemcard().image(size);
        return data ? std::vector<u8>(data, data + size) : std::vector<u8>();
    }
};

//----- the stream calls (13 3.15): handles, mc_create, mc_write, mc_open, mc_read, mc_close

constexpr u32 SYS_MC_CREATE = 0x105;
constexpr u32 SYS_MC_WRITE = 0x106;
constexpr u32 SYS_MC_OPEN = 0x107;
constexpr u32 SYS_MC_READ = 0x108;
constexpr u32 SYS_MC_CLOSE = 0x109;
constexpr i32 ERR_NO_HANDLE = -7;
constexpr i32 ERR_STALE = -14;

constexpr u32 HANDLE_NAME = GAME_BUFFERS + 0x20000;     // a name per mailbox, 0x100 apart
constexpr u32 HANDLE_BUF = GAME_BUFFERS + 0x40000;      // the bytes of mc_write
constexpr u32 HANDLE_OUT = GAME_BUFFERS + 0x80000;      // the bytes of mc_read

inline i32 create(McRom& r, const std::string& name, u32 type = 1, u32 mailbox = 0)
{
    r.writeName(HANDLE_NAME + mailbox * 0x100, name);
    return r.call(mailbox, SYS_MC_CREATE, HANDLE_NAME + mailbox * 0x100, type, 0, 0, 3000);
}

// `data` is copied to HANDLE_BUF, then mc_write
inline i32 writeH(McRom& r, u32 h, const std::vector<u8>& data, u32 mailbox = 0)
{
    r.writeBytes(HANDLE_BUF, data);
    return r.call(mailbox, SYS_MC_WRITE, h, HANDLE_BUF, static_cast<u32>(data.size()), 0, 3000);
}

inline i32 openH(McRom& r, const std::string& name, u32 src = 0, u32 mailbox = 0)
{
    r.writeName(HANDLE_NAME + mailbox * 0x100, name);
    return r.call(mailbox, SYS_MC_OPEN, HANDLE_NAME + mailbox * 0x100, src, 0, 0, 3000);
}

// mc_read into HANDLE_OUT; the bytes read are copied to `out` when the result is above 0
inline i32 readH(McRom& r, u32 h, u32 offset, u32 len, std::vector<u8>* out = nullptr)
{
    const i32 n = r.call(0, SYS_MC_READ, h, offset, HANDLE_OUT, len, 3000);
    if (out) {
        *out = n > 0 ? r.readBytes(HANDLE_OUT, static_cast<u32>(n)) : std::vector<u8>();
    }
    return n;
}

inline i32 closeH(McRom& r, u32 h)
{
    return r.call(0, SYS_MC_CLOSE, h, 0, 0, 0, 3000);
}

inline u32 handleField(McRom& r, u32 h, u32 field)
{
    return r.read32(CR_HANDLES + h * MC_HANDLE_SIZE + field);
}

} // namespace mc
