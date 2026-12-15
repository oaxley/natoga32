/* -*- coding: utf-8 -*-
 * vim: filetype=c
 *
 * This source file is subject to the MIT License
 * that is bundled with this package in the file LICENSE.txt.
 * It is also available through the Internet at this address:
 * https://opensource.org/license/mit
 *
 * @author	Sebastien LEGRAND
 * @license	MIT License
 *
 * @brief	Virtual Console - C API Header
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

//----- Opaque handle for console instance
typedef struct VC_Console_t VC_Console_t;

//----- Video
#define VC_VIDEO_WIDTH  640
#define VC_VIDEO_HEIGHT 384

//----- Console states
typedef enum {
    VC_STATE_UNINITIALIZED = 0,
    VC_STATE_READY = 1,
    VC_STATE_RUNNING = 2,
    VC_STATE_PAUSED = 3,
    VC_STATE_ERROR = 4
} VC_ConsoleState_t;

//----- CPU states
typedef enum {
    VC_CPU_RUNNING = 0,
    VC_CPU_IDLE = 1,
    VC_CPU_HALTED = 2
} VC_CPUState_t;

//----- Thread states
typedef enum {
    VC_THREAD_FREE = 0,
    VC_THREAD_READY = 1,
    VC_THREAD_RUNNING = 2,
    VC_THREAD_SLEEPING = 4,
    VC_THREAD_DEAD = 8
} VC_ThreadState_t;


//----- Console lifecycle functions

/**
 * Create a new console instance
 * @return Pointer to console instance, or NULL on failure
 */
VC_Console_t* vc_create(void);

/**
 * Destroy a console instance and free all resources
 * @param console Console instance to destroy
 */
void vc_destroy(VC_Console_t* console);

/**
 * Initialize the console (allocate memory, create CPU)
 * @param console Console instance
 * @return true on success, false on failure
 */
bool vc_initialize(VC_Console_t* console);

/**
 * Reset the console to initial state
 * @param console Console instance
 */
void vc_reset(VC_Console_t* console);

/**
 * Shutdown the console and free resources
 * @param console Console instance
 */
void vc_shutdown(VC_Console_t* console);


//----- ROM loading functions

/**
 * Load ROM from file
 * @param console Console instance
 * @param path Path to ROM file
 * @return true on success, false on failure
 */
bool vc_loadRomFile(VC_Console_t* console, const char* path);

/**
 * Load ROM from memory buffer
 * @param console Console instance
 * @param data Pointer to ROM data
 * @param size Size of ROM data in bytes
 * @return true on success, false on failure
 */
bool vc_loadRomData(VC_Console_t* console, const uint8_t* data, size_t size);


//----- Cartridge functions

/**
 * Load cartridge from file. The cartridge device only checks it at the next vc_reset();
 * an invalid file is accepted and reported by the cartridge status register.
 * @param console Console instance
 * @param path Path to cartridge file
 * @return true on success, false if the file cannot be read
 */
bool vc_loadCartridgeFile(VC_Console_t* console, const char* path);

/**
 * Load cartridge from memory buffer (copied). Takes effect at the next vc_reset().
 * @param console Console instance
 * @param data Pointer to cartridge data
 * @param size Size of cartridge data in bytes
 * @return true on success, false on failure
 */
bool vc_loadCartridgeData(VC_Console_t* console, const uint8_t* data, size_t size);

/**
 * Eject the cartridge. Takes effect at the next vc_reset().
 * @param console Console instance
 */
void vc_ejectCartridge(VC_Console_t* console);

/**
 * Read a byte of the inserted cartridge file (a pending load or eject is not seen until vc_reset())
 * @param console Console instance
 * @param offset Offset in the cartridge file
 * @return 8-bit value, 0 beyond the end of the file or when no cartridge is inserted
 */
uint8_t vc_cartridgeRead8(VC_Console_t* console, uint32_t offset);

/**
 * Get the size of the inserted cartridge file
 * @param console Console instance
 * @return Size in bytes, 0 when no cartridge is inserted
 */
size_t vc_getCartridgeSize(VC_Console_t* console);

/**
 * Get the cartridge status, the value of the CART_STATUS register, as checked at the last vc_reset()
 * @param console Console handle
 * @return Bit 0 = present, bit 1 = valid, bits 8-15 = error code; 0 with no cartridge
 */
uint32_t vc_getCartridgeStatus(VC_Console_t* console);

/**
 * Get the number of INDX entries, the value of the CART_INDX_COUNT register
 * @param console Console handle
 * @return Number of entries, 0 with no valid cartridge
 */
uint32_t vc_getCartridgeAssetCount(VC_Console_t* console);


//----- Memory card (13 3.10)

/**
 * Insert a memory card (the image is copied). The change is applied at the next frame boundary
 * of vc_runFrame() or at vc_reset(); a card already in the slot is removed first
 * @param console Console handle
 * @param data Card image
 * @param size Size of the image: 16, 32, 64 or 128 MiB
 * @param read_only true = write-protected card
 * @return true if queued, false on a bad size or an uninitialized console (nothing queued)
 */
bool vc_insertMemcard(VC_Console_t* console, const uint8_t* data, size_t size, bool read_only);

/**
 * Remove the memory card. Applied at the next frame boundary or vc_reset(); the image is then
 * given back by vc_takeRemovedMemcard()
 * @param console Console handle
 */
void vc_removeMemcard(VC_Console_t* console);

/**
 * Get the image of the card in the slot, as written by the program so far
 * @param console Console handle
 * @param size Receives the size in bytes, 0 with no card (may be null)
 * @return Pointer to the image, valid until the card leaves the slot; null with no card
 */
const uint8_t* vc_getMemcardImage(VC_Console_t* console, size_t* size);

/**
 * Tell whether a FLUSH command ended on a writable card since the last call: the host should
 * save the image now
 * @param console Console handle
 * @return true once per FLUSH
 */
bool vc_takeMemcardFlush(VC_Console_t* console);

/**
 * Take the image of the card removed at the last applied removal
 * @param console Console handle
 * @param size Receives the size in bytes, 0 when null is returned (may be null)
 * @return Pointer to the image, valid until the next call; null when no card was removed
 */
const uint8_t* vc_takeRemovedMemcard(VC_Console_t* console, size_t* size);

/**
 * Format a blank memory card image (date 0); needs no console
 * @param buffer Image to format
 * @param size Size of the image: 16, 32, 64 or 128 MiB
 * @param serial Serial number, bits 31-30 must be 0
 * @param label Card label, at most 32 bytes; null = empty
 * @return false on a bad size, serial or label (buffer untouched)
 */
bool vc_formatMemcardImage(uint8_t* buffer, size_t size, uint32_t serial, const char* label);


//----- Execution control functions

/**
 * Execute one CPU cycle
 * @param console Console instance
 */
void vc_tick(VC_Console_t* console);

/**
 * Execute N CPU cycles
 * @param console Console instance
 * @param cycles Number of cycles to execute
 */
void vc_run(VC_Console_t* console, uint32_t cycles);

/**
 * Execute one frame worth of cycles
 * @param console Console instance
 */
void vc_runFrame(VC_Console_t* console);

/**
 * Pause console execution
 * @param console Console instance
 */
void vc_pause(VC_Console_t* console);

/**
 * Resume console execution
 * @param console Console instance
 */
void vc_resume(VC_Console_t* console);


//----- State query functions

/**
 * Get current console state
 * @param console Console instance
 * @return Current console state
 */
VC_ConsoleState_t vc_getState(VC_Console_t* console);

/**
 * Check if console is running
 * @param console Console instance
 * @return true if running, false otherwise
 */
bool vc_isRunning(VC_Console_t* console);

/**
 * Check if console is paused
 * @param console Console instance
 * @return true if paused, false otherwise
 */
bool vc_isPaused(VC_Console_t* console);

/**
 * Get total cycles executed (CPU global counter, idle cycles included)
 * @param console Console instance
 * @return Total cycles executed
 */
uint64_t vc_getTotalCycles(VC_Console_t* console);

/**
 * Get CPU state
 * @param console Console instance
 * @return Current CPU state
 */
VC_CPUState_t vc_getCpuState(VC_Console_t* console);

/**
 * Get current thread ID
 * @param console Console instance
 * @return Current thread ID (0-7)
 */
int vc_getCurrentThreadId(VC_Console_t* console);


//----- Event system

/**
 * Trigger a hardware event
 * @param console Console instance
 * @param event Event code to trigger
 */
void vc_triggerEvent(VC_Console_t* console, uint32_t event);


//----- Error handling

/**
 * Get last error message
 * @param console Console instance
 * @return Error message string (valid until next operation)
 */
const char* vc_getLastError(VC_Console_t* console);

/**
 * Clear error state
 * @param console Console instance
 */
void vc_clearError(VC_Console_t* console);


//----- Video functions

/**
 * Get the framebuffer shown now (RGB565 little-endian, row-major), of the
 * size given by vc_getVideoSize. The pointer can change at each vblank
 * (double buffering): call it again after each vc_runFrame.
 * @param console Console instance
 * @return Pointer to the first pixel, or NULL if not initialized
 */
const uint16_t* vc_getFramebuffer(VC_Console_t* console);

/**
 * Get the size of the shown picture: the screen mode latched at the last
 * vblank (640x384 after a reset). Name proposed by 09; final name in 15.
 * @param console Console instance
 * @param width Receives the width in pixels (may be NULL)
 * @param height Receives the height in pixels (may be NULL)
 */
void vc_getVideoSize(VC_Console_t* console, uint32_t* width, uint32_t* height);


//----- Audio functions (10 3.14; final names in 15)

/**
 * Copy up to max_frames stereo frames (S16, L then R, 48 kHz) made by the
 * audio chip since the last call, and remove them. The chip keeps the newest
 * second of output; older frames are dropped.
 * @param console Console instance
 * @param out Receives 2 x max_frames samples (may be NULL when max_frames is 0)
 * @param max_frames Largest number of frames to copy
 * @return Number of frames copied (0 if not initialized)
 */
size_t vc_getAudioSamples(VC_Console_t* console, int16_t* out, size_t max_frames);


//----- Input functions (12 3.9; final names in 15)
//
// These calls write a pending state, at any time; the console copies it into
// its registers once per frame that runs, at vblank (12 3.1). Register formats:
// docs/console/inputs.md. Out-of-range indexes are ignored.

/** Controller n (0-3) plugged in or not; can_rumble = it has motors */
void vc_setPadConnected(VC_Console_t* console, uint32_t n, bool connected, bool can_rumble);

/**
 * Whole state of controller n: buttons (PAD_* bits; L2 / R2 pressed bits are
 * computed from the triggers), sticks (X bits 0-15, Y bits 16-31, signed,
 * Y positive down), triggers (L2 bits 0-7, R2 bits 8-15)
 */
void vc_setPadState(VC_Console_t* console, uint32_t n, uint32_t buttons,
                    uint32_t stick_l, uint32_t stick_r, uint32_t triggers);

/** PADn_RUMBLE as written by the program: heavy motor bits 0-7, light bits 8-15 */
uint32_t vc_getPadRumble(VC_Console_t* console, uint32_t n);

/** Keyboard plugged in or not */
void vc_setKeyboardConnected(VC_Console_t* console, bool connected);

/** Key position usage_id (USB HID usage id 0-127) held or released */
void vc_setKeyHeld(VC_Console_t* console, uint32_t usage_id, bool held);

/** Modifiers held: KEY_MOD_* bits */
void vc_setKeyMods(VC_Console_t* console, uint32_t mods);

/** Append one text entry (code bits 0-7, modifier bits 8-12, key position bits 16-23) */
void vc_queueKeyChar(VC_Console_t* console, uint32_t entry);

/** Mouse plugged in or not */
void vc_setMouseConnected(VC_Console_t* console, bool connected);

/**
 * Mouse position in pixels of the picture (vc_getVideoSize), pointer inside
 * the picture, capture granted by the host, buttons (MOUSE_BTN_* bits 0-4)
 */
void vc_setMouse(VC_Console_t* console, int32_t x, int32_t y, bool inside, bool captured, uint32_t buttons);

/** Movement and wheel steps since the last call; summed until the latch */
void vc_addMouseMotion(VC_Console_t* console, int32_t dx, int32_t dy, int32_t wheel);

/** MOUSE_CTRL bit 0: the program asks the host to capture the mouse */
bool vc_getMouseCapture(VC_Console_t* console);

/** Light gun g (0-1) plugged in or not */
void vc_setGunConnected(VC_Console_t* console, uint32_t g, bool connected);

/** Gun g position in picture pixels, buttons (GUN_TRIGGER, GUN_A, GUN_B, GUN_OFFSCREEN) */
void vc_setGun(VC_Console_t* console, uint32_t g, int32_t x, int32_t y, uint32_t buttons);


//----- Memory access functions (for debugging)

/**
 * Read 8-bit value from memory
 * @param console Console instance
 * @param addr Memory address
 * @return 8-bit value
 */
uint8_t vc_memRead8(VC_Console_t* console, uint32_t addr);

/**
 * Read 16-bit value from memory
 * @param console Console instance
 * @param addr Memory address
 * @return 16-bit value
 */
uint16_t vc_memRead16(VC_Console_t* console, uint32_t addr);

/**
 * Read 32-bit value from memory
 * @param console Console instance
 * @param addr Memory address
 * @return 32-bit value
 */
uint32_t vc_memRead32(VC_Console_t* console, uint32_t addr);

/**
 * Write 8-bit value to memory
 * @param console Console instance
 * @param addr Memory address
 * @param value Value to write
 */
void vc_memWrite8(VC_Console_t* console, uint32_t addr, uint8_t value);

/**
 * Write 16-bit value to memory
 * @param console Console instance
 * @param addr Memory address
 * @param value Value to write
 */
void vc_memWrite16(VC_Console_t* console, uint32_t addr, uint16_t value);

/**
 * Write 32-bit value to memory
 * @param console Console instance
 * @param addr Memory address
 * @param value Value to write
 */
void vc_memWrite32(VC_Console_t* console, uint32_t addr, uint32_t value);


//----- CPU/Thread debugging functions

/**
 * Get thread state
 * @param console Console instance
 * @param thread_id Thread ID (0-7)
 * @return Thread state
 */
VC_ThreadState_t vc_getThreadState(VC_Console_t* console, int thread_id);

/**
 * Get thread program counter
 * @param console Console instance
 * @param thread_id Thread ID (0-7)
 * @return Program counter value
 */
uint32_t vc_getThreadPc(VC_Console_t* console, int thread_id);

/**
 * Get thread register value
 * @param console Console instance
 * @param thread_id Thread ID (0-7)
 * @param reg_num Register number (0-31)
 * @return Register value
 */
uint32_t vc_getThreadRegister(VC_Console_t* console, int thread_id, int reg_num);

/**
 * Get the waitkey value of a thread (0 when none)
 * @param console Console instance
 * @param thread_id Thread ID (0-7)
 * @return Waitkey value
 */
uint32_t vc_getThreadWaitKey(VC_Console_t* console, int thread_id);

/**
 * Get the wake-up cycle of a sleeping thread (0 when none)
 * @param console Console instance
 * @param thread_id Thread ID (0-7)
 * @return Cycle at which the thread wakes up
 */
uint64_t vc_getThreadSleepUntil(VC_Console_t* console, int thread_id);

/**
 * Get the number of instructions completed by a thread (the instret counter)
 * @param console Console instance
 * @param thread_id Thread ID (0-7)
 * @return Instruction count
 */
uint64_t vc_getThreadInstret(VC_Console_t* console, int thread_id);

/**
 * Get a CSR of a thread. Shared CSRs give the same value for every thread.
 * Never raises a trap: an unknown CSR number reads 0.
 * @param console Console instance
 * @param thread_id Thread ID (0-7)
 * @param csr CSR number (0-4095)
 * @return CSR value
 */
uint32_t vc_getThreadCsr(VC_Console_t* console, int thread_id, uint16_t csr);

/**
 * Set a CSR of a thread (tests and debugger).
 * Never raises a trap: unknown and read-only CSR numbers are ignored.
 * @param console Console instance
 * @param thread_id Thread ID (0-7)
 * @param csr CSR number (0-4095)
 * @param value New value
 */
void vc_setCsr(VC_Console_t* console, int thread_id, uint16_t csr, uint32_t value);

/**
 * Set the program counter of a thread (tests and debugger)
 * @param console Console instance
 * @param thread_id Thread ID (0-7)
 * @param pc New program counter
 */
void vc_setThreadPc(VC_Console_t* console, int thread_id, uint32_t pc);


#ifdef __cplusplus
}
#endif
