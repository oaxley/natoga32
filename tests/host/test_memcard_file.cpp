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
 * @brief	Tests - vchost memory card file and slot (13 3.10)
 */

#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include <catch2/catch_all.hpp>

#include "vc/vc.h"
#include "memcard_file.h"

namespace fs = std::filesystem;

namespace
{

constexpr uint64_t MIB = 1024 * 1024;

// a fresh directory under the system temp dir, removed at the end of the test
struct TempDir
{
    fs::path path;

    TempDir()
    {
        std::random_device rd;
        path = fs::temp_directory_path() / ("vctests_memcard_" + std::to_string(rd()));
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    std::string file(const char* name) const { return (path / name).string(); }
};

std::vector<uint8_t> readFile(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void writeFile(const std::string& path, const std::vector<uint8_t>& data)
{
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

std::vector<uint8_t> formattedCard(uint32_t serial, uint64_t size = 16 * MIB)
{
    std::vector<uint8_t> img(size);
    REQUIRE(vc_formatMemcardImage(img.data(), img.size(), serial, "TEST"));
    return img;
}

void putWord(std::vector<uint8_t>& rom, size_t at, uint32_t word)
{
    for (int i = 0; i < 4; ++i) {
        rom[at + i] = static_cast<uint8_t>(word >> (8 * i));
    }
}

// a running console. `flush` = the ROM waits for a card, sends one FLUSH, then loops (j .);
// otherwise the ROM only loops
VC_Console_t* runningConsole(bool flush, bool reset = true)
{
    std::vector<uint8_t> rom(0x120, 0);
    if (flush) {
        putWord(rom, 0x100, 0x080092B7);    // lui  t0, 0x08009      (memory card slot, page 1)
        putWord(rom, 0x104, 0x0002A303);    // lw   t1, 0(t0)        MC_STATUS
        putWord(rom, 0x108, 0x00137313);    // andi t1, t1, 1        present
        putWord(rom, 0x10C, 0xFE030CE3);    // beqz t1, -8
        putWord(rom, 0x110, 0x00300393);    // li   t2, 3            MC_CMD_FLUSH
        putWord(rom, 0x114, 0x0072A223);    // sw   t2, 4(t0)        MC_COMMAND
        putWord(rom, 0x118, 0x0000006F);    // j .
    } else {
        putWord(rom, 0x100, 0x0000006F);    // j .
    }
    VC_Console_t* console = vc_create();
    REQUIRE(console != nullptr);
    REQUIRE(vc_initialize(console));
    REQUIRE(vc_loadRomData(console, rom.data(), rom.size()));
    if (reset) {
        vc_reset(console);
        vc_resume(console);
    }
    return console;
}

// frames run as vchost does: afterFrame after each one
void runFrames(VC_Console_t* console, MemcardSlot& slot, int n)
{
    for (int i = 0; i < n; ++i) {
        vc_runFrame(console);
        slot.afterFrame();
    }
}

std::vector<uint8_t> slotImage(VC_Console_t* console)
{
    size_t size = 0;
    const uint8_t* img = vc_getMemcardImage(console, &size);
    return img ? std::vector<uint8_t>(img, img + size) : std::vector<uint8_t>();
}

} // namespace

TEST_CASE("memcardSizeOk accepts the 4 card sizes only", "[host][memcard]") {
    REQUIRE(memcardSizeOk(16 * MIB));
    REQUIRE(memcardSizeOk(32 * MIB));
    REQUIRE(memcardSizeOk(64 * MIB));
    REQUIRE(memcardSizeOk(128 * MIB));
    REQUIRE_FALSE(memcardSizeOk(16 * MIB + 1));
    REQUIRE_FALSE(memcardSizeOk(0));
    REQUIRE_FALSE(memcardSizeOk(100));
}

TEST_CASE("loadCardFile refuses a missing or badly sized file", "[host][memcard]") {
    TempDir dir;
    std::vector<uint8_t> data;
    std::string error;

    SECTION("missing file") {
        REQUIRE_FALSE(loadCardFile(dir.file("none.n32m"), data, error));
        REQUIRE_FALSE(error.empty());
    }
    SECTION("100-byte file") {
        writeFile(dir.file("small.n32m"), std::vector<uint8_t>(100, 0));
        REQUIRE_FALSE(loadCardFile(dir.file("small.n32m"), data, error));
        REQUIRE_FALSE(error.empty());
    }
}

TEST_CASE("saveCardFile fails cleanly in a missing directory", "[host][memcard]") {
    TempDir dir;
    const std::vector<uint8_t> img = formattedCard(1);
    const fs::path missing = dir.path / "no_such_dir";
    std::string error;

    REQUIRE_FALSE(saveCardFile((missing / "card.n32m").string(), img.data(), img.size(), error));
    REQUIRE_FALSE(error.empty());
    REQUIRE_FALSE(fs::exists(missing));
    REQUIRE(fs::is_empty(dir.path));
}

TEST_CASE("saveCardFile and loadCardFile round trip", "[host][memcard]") {
    TempDir dir;
    const std::vector<uint8_t> img = formattedCard(0x1234, 32 * MIB);
    std::string error;

    REQUIRE(saveCardFile(dir.file("card.n32m"), img.data(), img.size(), error));
    std::vector<uint8_t> back;
    REQUIRE(loadCardFile(dir.file("card.n32m"), back, error));
    REQUIRE((back == img));
    // only the card file is left (the temporary file was renamed)
    REQUIRE(std::distance(fs::directory_iterator(dir.path), fs::directory_iterator()) == 1);
}

TEST_CASE("randomMemcardSerial gives 5 base62 digits", "[host][memcard]") {
    for (int i = 0; i < 100; ++i) {
        const uint32_t serial = randomMemcardSerial();
        REQUIRE((serial >> 30) == 0);
        for (int d = 0; d < 5; ++d) {
            REQUIRE(((serial >> (6 * d)) & 0x3F) < 62);
        }
    }
}

TEST_CASE("MemcardSlot creates a missing card file", "[host][memcard]") {
    TempDir dir;
    VC_Console_t* console = runningConsole(false);
    std::ostringstream log;
    MemcardSlot slot(console, log);

    SECTION("writable: a formatted 16 MiB card") {
        REQUIRE(slot.open(dir.file("new.n32m"), false, 16));
        const std::vector<uint8_t> file = readFile(dir.file("new.n32m"));
        REQUIRE(file.size() == 16 * MIB);
        REQUIRE(std::memcmp(file.data(), "N32M", 4) == 0);
        runFrames(console, slot, 2);
        REQUIRE((slotImage(console) == file));
    }
    SECTION("the size asked is used") {
        REQUIRE(slot.open(dir.file("new.n32m"), false, 64));
        REQUIRE(fs::file_size(dir.file("new.n32m")) == 64 * MIB);
    }
    SECTION("read-only: refused, no file") {
        REQUIRE_FALSE(slot.open(dir.file("new.n32m"), true, 16));
        REQUIRE(log.str().find("cannot create a read-only card") != std::string::npos);
        REQUIRE_FALSE(fs::exists(dir.file("new.n32m")));
    }
    SECTION("an existing file with a bad size is refused") {
        writeFile(dir.file("bad.n32m"), std::vector<uint8_t>(100, 0));
        REQUIRE_FALSE(slot.open(dir.file("bad.n32m"), false, 16));
        REQUIRE_FALSE(log.str().empty());
    }
    vc_destroy(console);
}

TEST_CASE("MemcardSlot ejects, saves and re-inserts the card", "[host][memcard]") {
    TempDir dir;
    VC_Console_t* console = runningConsole(false);
    std::ostringstream log;
    MemcardSlot slot(console, log);
    const std::string path = dir.file("card.n32m");

    REQUIRE(slot.open(path, false, 16));
    const std::vector<uint8_t> original = readFile(path);
    runFrames(console, slot, 2);
    REQUIRE_FALSE(slotImage(console).empty());

    // the file is gone from the disk: the eject writes it back
    fs::remove(path);
    slot.toggleEject();
    REQUIRE(slot.pendingRemoval());
    runFrames(console, slot, 1);
    REQUIRE_FALSE(slot.pendingRemoval());
    REQUIRE(slotImage(console).empty());
    REQUIRE((readFile(path) == original));

    // second F12 E: the same file goes back in
    slot.toggleEject();
    runFrames(console, slot, 1);
    REQUIRE((slotImage(console) == original));
    vc_destroy(console);
}

TEST_CASE("MemcardSlot: F12 E does nothing while a removal is pending", "[host][memcard]") {
    TempDir dir;
    VC_Console_t* console = runningConsole(false);
    std::ostringstream log;
    MemcardSlot slot(console, log);

    REQUIRE(slot.open(dir.file("card.n32m"), false, 16));
    runFrames(console, slot, 2);
    slot.toggleEject();
    slot.toggleEject();         // ignored: no re-insert queued
    REQUIRE(slot.pendingRemoval());
    runFrames(console, slot, 2);
    REQUIRE(slotImage(console).empty());
    vc_destroy(console);
}

TEST_CASE("MemcardSlot: a dropped card replaces the one in the slot", "[host][memcard]") {
    TempDir dir;
    VC_Console_t* console = runningConsole(false);
    std::ostringstream log;
    MemcardSlot slot(console, log);
    const std::string first = dir.file("first.n32m");
    const std::string second = dir.file("second.n32m");
    const std::vector<uint8_t> second_img = formattedCard(2, 32 * MIB);
    writeFile(second, second_img);

    REQUIRE(slot.open(first, false, 16));
    const std::vector<uint8_t> first_img = readFile(first);
    runFrames(console, slot, 2);

    SECTION("good file: the first card is saved, the second becomes current") {
        fs::remove(first);
        slot.drop(second);
        runFrames(console, slot, 1);
        REQUIRE((readFile(first) == first_img));
        REQUIRE((slotImage(console) == second_img));

        // the dropped file is now the current one: quit saves it
        fs::remove(second);
        slot.quit();
        REQUIRE((readFile(second) == second_img));
        REQUIRE((readFile(first) == first_img));
    }
    SECTION("bad-size file: nothing changes") {
        const std::string bad = dir.file("bad.n32m");
        writeFile(bad, std::vector<uint8_t>(100, 0));
        slot.drop(bad);
        REQUIRE_FALSE(slot.pendingRemoval());
        runFrames(console, slot, 1);
        REQUIRE((slotImage(console) == first_img));
        REQUIRE(fs::file_size(bad) == 100);
    }
    SECTION("dropping the card already in the slot changes nothing (C2)") {
        // the dropped file is the current one: no eject to removed_, no reload from disk
        slot.drop(first);
        REQUIRE_FALSE(slot.pendingRemoval());
        runFrames(console, slot, 1);
        REQUIRE((slotImage(console) == first_img));
        // quit still writes the first card to its own file
        slot.quit();
        REQUIRE((readFile(first) == first_img));
    }
    SECTION("unreadable (missing) file: nothing changes") {
        slot.drop(dir.file("none.n32m"));
        runFrames(console, slot, 1);
        REQUIRE((slotImage(console) == first_img));
        REQUIRE_FALSE(log.str().empty());
    }
    vc_destroy(console);
}

TEST_CASE("MemcardSlot: a FLUSH saves the card file", "[host][memcard]") {
    TempDir dir;
    VC_Console_t* console = runningConsole(true);
    std::ostringstream log;
    MemcardSlot slot(console, log);
    const std::string path = dir.file("card.n32m");

    REQUIRE(slot.open(path, false, 16));
    const std::vector<uint8_t> original = readFile(path);
    fs::remove(path);

    // frame 1: the card goes in at its boundary; frame 2: the ROM sends FLUSH
    runFrames(console, slot, 3);
    REQUIRE(vc_getState(console) != VC_STATE_ERROR);
    REQUIRE((readFile(path) == original));
    vc_destroy(console);
}

TEST_CASE("MemcardSlot never writes a read-only card", "[host][memcard]") {
    TempDir dir;
    VC_Console_t* console = runningConsole(true);
    std::ostringstream log;
    MemcardSlot slot(console, log);
    const std::string path = dir.file("card.n32m");
    const std::vector<uint8_t> img = formattedCard(7);
    writeFile(path, img);
    const auto mtime = fs::last_write_time(path);

    REQUIRE(slot.open(path, true, 16));
    runFrames(console, slot, 3);            // FLUSH sent (no request on a write-protected card)
    REQUIRE_FALSE(slotImage(console).empty());
    slot.toggleEject();
    runFrames(console, slot, 1);
    REQUIRE(slotImage(console).empty());
    slot.toggleEject();
    runFrames(console, slot, 1);
    slot.quit();

    REQUIRE(fs::last_write_time(path) == mtime);
    REQUIRE((readFile(path) == img));
    vc_destroy(console);
}

TEST_CASE("MemcardSlot::quit saves the card in the slot", "[host][memcard]") {
    TempDir dir;
    VC_Console_t* console = runningConsole(false);
    std::ostringstream log;
    MemcardSlot slot(console, log);
    const std::string path = dir.file("card.n32m");

    REQUIRE(slot.open(path, false, 16));
    const std::vector<uint8_t> original = readFile(path);
    runFrames(console, slot, 2);
    fs::remove(path);
    slot.quit();
    REQUIRE((readFile(path) == original));
    vc_destroy(console);
}

TEST_CASE("MemcardSlot: a FLUSH in the frame where the card is first seen is saved", "[host][memcard]") {
    TempDir dir;
    VC_Console_t* console = runningConsole(true, false);
    std::ostringstream log;
    MemcardSlot slot(console, log);
    const std::string path = dir.file("card.n32m");

    // as vchost boots: the card is queued, then the reset puts it in the slot
    REQUIRE(slot.open(path, false, 16));
    const std::vector<uint8_t> original = readFile(path);
    vc_reset(console);
    vc_resume(console);
    fs::remove(path);

    // frame 1: the ROM sees the card and sends FLUSH; the slot learns its file in the same afterFrame
    runFrames(console, slot, 1);
    REQUIRE(vc_getState(console) != VC_STATE_ERROR);
    REQUIRE((readFile(path) == original));
    vc_destroy(console);
}
