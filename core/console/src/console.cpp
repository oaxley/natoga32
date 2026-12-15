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
 * @brief	Virtual Console - Console Implementation
 */

// standard library headers
#include <fstream>
#include <vector>
#include <cstring>
#include <exception>
#include <utility>

// program-specific headers
#include "core/memory/memory.h"
#include "core/cpu/cpu.h"
#include "core/constants.h"
#include "console.h"
#include "vc/events.h"


namespace vc
{

//----- Constructor / Destructor

Console::Console() :
    cartridge_change_pending_(false),
    state_(ConsoleState::Uninitialized),
    is_initialized_(false)
{
}

Console::~Console()
{
    shutdown();
}


//----- Lifecycle methods

bool Console::initialize()
{
    if (is_initialized_) {
        return true;
    }

    try {
        // Create memory subsystem
        memory_ = std::make_unique<Memory>(MMAP_RAM_SIZE);

        // Create CPU subsystem
        cpu_ = std::make_unique<CPU>(*memory_);
        cpu_->setCartridge(&cartridge_);
        cpu_->setVideo(&video_);
        cpu_->setDma(&dma_);
        cpu_->setInput(&input_);
        cpu_->setMpu(&mpu_);
        cpu_->setAudio(&audio_);
        cpu_->setMemcard(&memcard_);
        scheduler_.setDma(&dma_);
        scheduler_.setAudio(&audio_);
        scheduler_.setMemcard(&memcard_);
        cpu_->setScheduler(&scheduler_);
        dma_.setMpu(&mpu_);
        dma_.setMemcard(&memcard_);

        // Set state to ready
        state_ = ConsoleState::Ready;
        is_initialized_ = true;

        return true;

    } catch (const std::exception& e) {
        setError(std::string("Initialization failed: ") + e.what());
        return false;
    }
}

void Console::reset()
{
    if (!is_initialized_) {
        return;
    }

    // Reset memory
    memory_->reset();

    // Insert or eject the cartridge requested since the last reset, then let the device check it
    if (cartridge_change_pending_) {
        if (pending_cartridge_.empty()) {
            cartridge_.eject();
        } else {
            cartridge_.insert(std::move(pending_cartridge_));
        }
        cartridge_change_pending_ = false;
        pending_cartridge_.clear();
    }
    cartridge_.check();

    // Reset CPU, video chip, DMA (a transfer in progress is dropped, 08 3.9) and the input
    // registers (the devices plugged in show again at the first latch, 12 3.7), and the MPU
    // (stopped, registers and memories cleared, 11 3.11)
    cpu_->reset();
    video_.reset();
    dma_.reset();
    input_.reset();
    mpu_.reset();
    audio_.reset();
    memcard_.reset();                       // a queued change is applied, a running command dropped (13 3.8)

    // Clear error state
    clearError();

    // Set state to ready
    state_ = ConsoleState::Ready;
}

void Console::shutdown()
{
    if (!is_initialized_) {
        return;
    }

    // Release CPU
    cpu_.reset();

    // Release Memory
    memory_.reset();

    // Drop the cartridge, inserted or pending
    cartridge_.eject();
    cartridge_change_pending_ = false;
    pending_cartridge_.clear();

    // Update state
    state_ = ConsoleState::Uninitialized;
    is_initialized_ = false;
}


//----- ROM/Cartridge loading

bool Console::loadROM(const std::string& path)
{
    if (!is_initialized_) {
        setError("Console not initialized");
        return false;
    }

    std::vector<u8> buffer;
    if (!readFile(path, "ROM", buffer)) {
        return false;
    }

    return loadROM(buffer.data(), buffer.size());
}

bool Console::loadROM(const u8* data, size_t size)
{
    if (!is_initialized_) {
        setError("Console not initialized");
        return false;
    }

    if (!validateROM(data, size)) {
        return false;
    }

    return loadData(data, size, MMAP_ROM_BOOT_LOADER, MMAP_ROM_SIZE);
}

bool Console::loadCartridge(const std::string& path)
{
    if (!is_initialized_) {
        setError("Console not initialized");
        return false;
    }

    std::vector<u8> buffer;
    if (!readFile(path, "cartridge", buffer)) {
        return false;
    }

    // readFile refuses empty files, so the buffer is a valid pending cartridge (empty = eject)
    pending_cartridge_ = std::move(buffer);
    cartridge_change_pending_ = true;
    return true;
}

bool Console::loadCartridge(const u8* data, size_t size)
{
    if (!is_initialized_) {
        setError("Console not initialized");
        return false;
    }

    if (!validateCartridge(data, size)) {
        return false;
    }

    // The file is only checked by the device on reset, so it is kept aside until then
    pending_cartridge_.assign(data, data + size);
    cartridge_change_pending_ = true;
    return true;
}

void Console::ejectCartridge()
{
    if (!is_initialized_) {
        return;
    }

    pending_cartridge_.clear();
    cartridge_change_pending_ = true;
}

u8 Console::readCartridge(u32 offset) const
{
    return cartridge_.read8(offset);
}

size_t Console::getCartridgeSize() const
{
    return cartridge_.size();
}

u32 Console::getCartridgeStatus() const
{
    return cartridge_.status();
}

u32 Console::getCartridgeAssetCount() const
{
    return cartridge_.assetCount();
}


//----- Execution control

void Console::tick()
{
    if (!is_initialized_) {
        return;
    }

    // Only tick if running
    if (state_ != ConsoleState::Running) {
        return;
    }

    // Execute one CPU cycle
    cpu_->tick();

    // Check if CPU encountered an error
    if (cpu_->getState() == CPUState::Halted) {
        setError("CPU halted due to exception");
        state_ = ConsoleState::Error;
    }
}

void Console::run(u32 cycles)
{
    if (!is_initialized_) {
        return;
    }

    // Only run if in running state
    if (state_ != ConsoleState::Running) {
        return;
    }

    // Execute N cycles, idle stretches are skipped in a single jump
    for (u32 i = 0; i < cycles; ++i) {
        u64 skipped = cpu_->skipIdle(cycles - i);
        if (skipped > 0) {
            i += static_cast<u32>(skipped) - 1;
            continue;
        }

        tick();

        // Stop if we hit an error or paused
        if (state_ != ConsoleState::Running) {
            break;
        }
    }
}

void Console::runFrame()
{
    if (!is_initialized_) {
        return;
    }

    // a paused, stopped or failed console has no vblank (09 4 step 3)
    if (state_ != ConsoleState::Running) {
        return;
    }

    // a frame is CYCLES_PER_FRAME cycles of the 18 MHz clock, then the composition
    // (no CPU cycle, 09 decision 56), the input latch (12 3.1), the memory card change queued by the
    // host (13 3.7), then the vblank event: a thread woken by HW_VBLANK sees the new picture, the new
    // inputs and the new card
    run(CYCLES_PER_FRAME);
    if (state_ != ConsoleState::Running) {
        return;
    }
    video_.vblank(*memory_);
    input_.latch(video_.width(), video_.height());
    memcard_.frameBoundary();
    triggerEvent(HW_VBLANK);
}

void Console::pause()
{
    if (state_ == ConsoleState::Running) {
        state_ = ConsoleState::Paused;
    }
}

void Console::resume()
{
    if (state_ == ConsoleState::Paused || state_ == ConsoleState::Ready) {
        state_ = ConsoleState::Running;
    }
}


//----- State management

u64 Console::getTotalCycles() const
{
    if (!is_initialized_) {
        return 0;
    }

    // the console sees the CPU global counter (every tick, idle and trapped ones included)
    return cpu_->getTotalCycles();
}


//----- Subsystem access

CPU& Console::getCPU()
{
    return *cpu_;
}

const CPU& Console::getCPU() const
{
    return *cpu_;
}

Memory& Console::getMemory()
{
    return *memory_;
}

const Memory& Console::getMemory() const
{
    return *memory_;
}


//----- Event system

void Console::triggerEvent(u32 event)
{
    if (!is_initialized_) {
        return;
    }

    // Wake any threads waiting for this event
    cpu_->wakeThreadOnEvent(event);
}


//----- Video

const u16* Console::getFramebuffer() const
{
    if (!is_initialized_) {
        return nullptr;
    }

    // the memory view API is non-const, the pixels are only exposed read-only
    auto view = const_cast<Memory&>(*memory_).memview<u16>(video_.frontBuffer(), video_.width() * video_.height());
    return view.data();
}


//----- Error handling

void Console::clearError()
{
    last_error_.clear();

    if (state_ == ConsoleState::Error) {
        state_ = ConsoleState::Ready;
    }
}


//----- Private methods

void Console::setError(const std::string& error)
{
    last_error_ = error;
    state_ = ConsoleState::Error;
}

bool Console::validateROM(const u8* data, size_t size)
{
    if (data == nullptr) {
        setError("ROM data is null");
        return false;
    }

    if (size == 0) {
        setError("ROM size is zero");
        return false;
    }

    if (size > MMAP_ROM_SIZE) {
        setError("ROM size exceeds maximum allowed size");
        return false;
    }

    // Future: Add more validation (magic numbers, checksums, etc.)

    return true;
}

bool Console::readFile(const std::string& path, const std::string& kind, std::vector<u8>& buffer)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        setError("Failed to open " + kind + " file: " + path);
        return false;
    }

    // tellg() is -1 when the size can't be known (e.g. a directory on some platforms)
    const std::streamsize size = file.tellg();
    if (size < 0) {
        setError("Failed to read " + kind + " file: " + path);
        return false;
    }
    if (size == 0) {
        setError("Empty " + kind + " file: " + path);
        return false;
    }

    // a huge file must not throw through the C API
    try {
        buffer.resize(static_cast<size_t>(size));
    } catch (const std::exception&) {
        setError("Not enough memory to read " + kind + " file: " + path);
        return false;
    }

    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char*>(buffer.data()), size)) {
        setError("Failed to read " + kind + " file: " + path);
        return false;
    }

    return true;
}

bool Console::validateCartridge(const u8* data, size_t size)
{
    if (data == nullptr) {
        setError("Cartridge data is null");
        return false;
    }

    if (size == 0) {
        setError("Cartridge size is zero");
        return false;
    }

    return true;
}

bool Console::loadData(const u8* data, size_t size, u32 base_addr, size_t max_size)
{
    if (size > max_size) {
        setError("Data size exceeds allowed region size");
        return false;
    }

    // Copy data into memory byte by byte
    auto ram = memory_->memview<u8>(base_addr, max_size);
    for (size_t i = 0; i < size; ++i) {
        ram[i] = data[i];
    }

    return true;
}


} // namespace vc
