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
 * @brief	Virtual Console - Main Console class
 */
#pragma once

// standard library headers
#include <string>
#include <memory>
#include <functional>
#include <vector>

// program-specific headers
#include "vc/types.h"
#include "core/cartridge/cartridge.h"
#include "core/video/video.h"
#include "core/dma/dma.h"
#include "core/input/input.h"
#include "core/mpu/mpu.h"
#include "core/audio/audio.h"
#include "core/memcard/memcard.h"
#include "core/scheduler.h"

namespace vc
{
// forward declarations
class Memory;
class CPU;


//----- enums
enum class ConsoleState
{
    Uninitialized,      // Console created but not initialized
    Ready,              // Console initialized and ready
    Running,            // Console is actively running
    Paused,             // Console paused by user
    Error               // Console in error state
};


//----- Console class
class Console
{
public:
    Console();
    ~Console();

    // prevent copy/move
    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;
    Console(Console&&) = delete;
    Console& operator=(Console&&) = delete;

    //----- Lifecycle methods

    // Initialize the console (allocate memory, create CPU, etc.)
    bool initialize();

    // Reset the console to initial state
    void reset();

    // Shutdown the console and free resources
    void shutdown();

    //----- ROM/Cartridge loading

    // Load ROM data from file
    bool loadROM(const std::string& path);

    // Load ROM data from memory buffer
    bool loadROM(const u8* data, size_t size);

    // Load cartridge from file; like inserting it, the device only sees it at the next reset()
    bool loadCartridge(const std::string& path);

    // Load cartridge from memory buffer; an invalid file is accepted, its error shows in the
    // cartridge status register after the next reset()
    bool loadCartridge(const u8* data, size_t size);

    // Remove the cartridge; the device only notices it at the next reset()
    void ejectCartridge();

    // Byte of the inserted cartridge file (host/debugger view): 0 beyond the end or when none.
    // A pending load or eject is not seen until reset(), like the console itself
    u8 readCartridge(u32 offset) const;

    // Size in bytes of the inserted cartridge file, 0 when none (same view as readCartridge)
    size_t getCartridgeSize() const;

    // Value of the CART_STATUS register (07 3.4), as checked at the last reset()
    u32 getCartridgeStatus() const;

    // Value of the CART_INDX_COUNT register: number of INDX entries, 0 with no valid cartridge
    u32 getCartridgeAssetCount() const;

    //----- Execution control

    // Execute one CPU cycle
    void tick();

    // Execute N CPU cycles
    void run(u32 cycles);

    // Run one frame (CYCLES_PER_FRAME cycles), then the video vblank, the input latch and the vblank event (09 3.5, 12 3.1)
    void runFrame();

    // Pause execution
    void pause();

    // Resume execution
    void resume();

    //----- State management

    // Get current console state
    ConsoleState getState() const { return state_; }

    // Check if console is running
    bool isRunning() const { return state_ == ConsoleState::Running; }

    // Check if console is paused
    bool isPaused() const { return state_ == ConsoleState::Paused; }

    // Get total cycles executed: the CPU global counter (cycle CSR), idle cycles included
    u64 getTotalCycles() const;

    //----- Subsystem access (for host/debugger)

    // Get CPU instance
    CPU& getCPU();
    const CPU& getCPU() const;

    // Get Memory instance
    Memory& getMemory();
    const Memory& getMemory() const;

    //----- Event system (for future hardware events)

    // Trigger a hardware event (keyboard, gamepad, etc.)
    void triggerEvent(u32 event);

    //----- Video

    // Get the shown framebuffer (FRONT): getVideoWidth() x getVideoHeight() pixels, RGB565
    // little-endian, row-major; nullptr if the console is not initialized
    const u16* getFramebuffer() const;

    // Size of the display mode latched at the last vblank (09 3.5)
    u32 getVideoWidth() const { return video_.width(); }
    u32 getVideoHeight() const { return video_.height(); }

    // Video chip (host/debugger and tests)
    Video& getVideo() { return video_; }
    const Video& getVideo() const { return video_; }

    // DMA (08)
    Dma& getDma() { return dma_; }
    const Dma& getDma() const { return dma_; }

    // MPU, the maths coprocessor (11)
    Mpu& getMpu() { return mpu_; }
    const Mpu& getMpu() const { return mpu_; }

    // audio chip (10)
    Audio& getAudio() { return audio_; }
    const Audio& getAudio() const { return audio_; }

    // input device (12)
    Input& getInput() { return input_; }
    const Input& getInput() const { return input_; }

    // memory card slot (13)
    Memcard& getMemcard() { return memcard_; }
    const Memcard& getMemcard() const { return memcard_; }

    //----- Error handling

    // Get last error message
    const std::string& getLastError() const { return last_error_; }

    // Clear error state
    void clearError();

private:
    //----- Private members

    std::unique_ptr<Memory> memory_;
    Cartridge cartridge_;                   // outlives cpu_, which reads its window
    Video video_;                           // outlives cpu_, which reaches its registers
    Dma dma_;                               // outlives cpu_, which reaches its registers and applies its ends
    Input input_;                           // outlives cpu_, which reaches its registers
    Audio audio_;                           // outlives cpu_, which reaches its registers and makes its samples
    Mpu mpu_;                               // outlives cpu_, which reaches its registers and steps it; dma_ writes
                                            // it (DMA channel 2), never in its destructor
    Memcard memcard_;                       // outlives cpu_, which reaches its registers; the scheduler applies its ends
    Scheduler scheduler_;                   // outlives cpu_, which runs its start-of-cycle steps
    std::unique_ptr<CPU> cpu_;

    // insertion or removal requested since the last reset(), applied to cartridge_ by reset()
    bool cartridge_change_pending_;
    std::vector<u8> pending_cartridge_;     // empty = eject

    ConsoleState state_;
    std::string last_error_;

    bool is_initialized_;

    //----- Private methods

    // Set error state with message
    void setError(const std::string& error);

    // Read a whole file into buffer; kind ("ROM", "cartridge") names it in the error messages
    bool readFile(const std::string& path, const std::string& kind, std::vector<u8>& buffer);

    // Validate ROM data
    bool validateROM(const u8* data, size_t size);

    // Validate cartridge data
    bool validateCartridge(const u8* data, size_t size);

    // Load data into memory region
    bool loadData(const u8* data, size_t size, u32 base_addr, size_t max_size);
};


} // namespace vc
