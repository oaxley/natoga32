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
 * @brief	Virtual Console - C API Implementation
 */

// C API header
#include "vc/vc.h"

// C++ headers
#include "core/cpu/cpu.h"
#include "core/cpu/cpu_thread.h"
#include "core/memory/memory.h"
#include "core/memcard/format.h"
#include "console.h"

// C++ to C bridge structure
struct VC_Console_t {
    vc::Console* ptr;
};


//----- Console lifecycle functions

VC_Console_t* vc_create(void)
{
    try {
        VC_Console_t* wrapper = new VC_Console_t;
        wrapper->ptr = new vc::Console();
        return wrapper;
    } catch (...) {
        return nullptr;
    }
}

void vc_destroy(VC_Console_t* console)
{
    if (console) {
        delete console->ptr;
        delete console;
    }
}

bool vc_initialize(VC_Console_t* console)
{
    if (!console || !console->ptr) {
        return false;
    }
    return console->ptr->initialize();
}

void vc_reset(VC_Console_t* console)
{
    if (console && console->ptr) {
        console->ptr->reset();
    }
}

void vc_shutdown(VC_Console_t* console)
{
    if (console && console->ptr) {
        console->ptr->shutdown();
    }
}


//----- ROM loading functions

bool vc_loadRomFile(VC_Console_t* console, const char* path)
{
    if (!console || !console->ptr || !path) {
        return false;
    }
    return console->ptr->loadROM(std::string(path));
}

bool vc_loadRomData(VC_Console_t* console, const uint8_t* data, size_t size)
{
    if (!console || !console->ptr || !data) {
        return false;
    }
    return console->ptr->loadROM(data, size);
}


//----- Cartridge functions

bool vc_loadCartridgeFile(VC_Console_t* console, const char* path)
{
    if (!console || !console->ptr || !path) {
        return false;
    }
    return console->ptr->loadCartridge(std::string(path));
}

bool vc_loadCartridgeData(VC_Console_t* console, const uint8_t* data, size_t size)
{
    if (!console || !console->ptr || !data) {
        return false;
    }
    return console->ptr->loadCartridge(data, size);
}

void vc_ejectCartridge(VC_Console_t* console)
{
    if (console && console->ptr) {
        console->ptr->ejectCartridge();
    }
}

uint8_t vc_cartridgeRead8(VC_Console_t* console, uint32_t offset)
{
    if (!console || !console->ptr) {
        return 0;
    }
    return console->ptr->readCartridge(offset);
}

size_t vc_getCartridgeSize(VC_Console_t* console)
{
    if (!console || !console->ptr) {
        return 0;
    }
    return console->ptr->getCartridgeSize();
}

uint32_t vc_getCartridgeStatus(VC_Console_t* console)
{
    if (!console || !console->ptr) {
        return 0;
    }
    return console->ptr->getCartridgeStatus();
}

uint32_t vc_getCartridgeAssetCount(VC_Console_t* console)
{
    if (!console || !console->ptr) {
        return 0;
    }
    return console->ptr->getCartridgeAssetCount();
}


//----- Memory card functions

namespace
{

// the memory card device of an initialized console, or nullptr
vc::Memcard* memcardOf(VC_Console_t* console)
{
    if (!console || !console->ptr || console->ptr->getState() == vc::ConsoleState::Uninitialized) {
        return nullptr;
    }
    return &console->ptr->getMemcard();
}

// stores `bytes` in `size` when not null; returns `data`
const uint8_t* withSize(const uint8_t* data, size_t bytes, size_t* size)
{
    if (size) {
        *size = data ? bytes : 0;
    }
    return data;
}

} // namespace

bool vc_insertMemcard(VC_Console_t* console, const uint8_t* data, size_t size, bool read_only)
{
    vc::Memcard* card = memcardOf(console);
    if (!card || !data) {
        return false;
    }
    return card->queueInsert(data, size, read_only);
}

void vc_removeMemcard(VC_Console_t* console)
{
    if (vc::Memcard* card = memcardOf(console)) {
        card->queueRemove();
    }
}

const uint8_t* vc_getMemcardImage(VC_Console_t* console, size_t* size)
{
    vc::Memcard* card = memcardOf(console);
    size_t bytes = 0;
    const uint8_t* data = card ? card->image(bytes) : nullptr;
    return withSize(data, bytes, size);
}

bool vc_takeMemcardFlush(VC_Console_t* console)
{
    vc::Memcard* card = memcardOf(console);
    return card && card->takeFlush();
}

const uint8_t* vc_takeRemovedMemcard(VC_Console_t* console, size_t* size)
{
    vc::Memcard* card = memcardOf(console);
    const std::vector<vc::u8>* removed = card ? card->takeRemoved() : nullptr;
    return withSize(removed ? removed->data() : nullptr, removed ? removed->size() : 0, size);
}

bool vc_formatMemcardImage(uint8_t* buffer, size_t size, uint32_t serial, const char* label)
{
    if (!buffer) {
        return false;
    }
    return vc::formatMemcardImage(std::span<vc::u8>(buffer, size), serial,
                                  label ? std::string_view(label) : std::string_view(), 0);
}


//----- Execution control functions

void vc_tick(VC_Console_t* console)
{
    if (console && console->ptr) {
        console->ptr->tick();
    }
}

void vc_run(VC_Console_t* console, uint32_t cycles)
{
    if (console && console->ptr) {
        console->ptr->run(cycles);
    }
}

void vc_runFrame(VC_Console_t* console)
{
    if (console && console->ptr) {
        console->ptr->runFrame();
    }
}

void vc_pause(VC_Console_t* console)
{
    if (console && console->ptr) {
        console->ptr->pause();
    }
}

void vc_resume(VC_Console_t* console)
{
    if (console && console->ptr) {
        console->ptr->resume();
    }
}


//----- State query functions

VC_ConsoleState_t vc_getState(VC_Console_t* console)
{
    if (!console || !console->ptr) {
        return VC_STATE_UNINITIALIZED;
    }

    auto state = console->ptr->getState();
    switch (state) {
        case vc::ConsoleState::Uninitialized:
            return VC_STATE_UNINITIALIZED;
        case vc::ConsoleState::Ready:
            return VC_STATE_READY;
        case vc::ConsoleState::Running:
            return VC_STATE_RUNNING;
        case vc::ConsoleState::Paused:
            return VC_STATE_PAUSED;
        case vc::ConsoleState::Error:
            return VC_STATE_ERROR;
        default:
            return VC_STATE_UNINITIALIZED;
    }
}

bool vc_isRunning(VC_Console_t* console)
{
    if (!console || !console->ptr) {
        return false;
    }
    return console->ptr->isRunning();
}

bool vc_isPaused(VC_Console_t* console)
{
    if (!console || !console->ptr) {
        return false;
    }
    return console->ptr->isPaused();
}

uint64_t vc_getTotalCycles(VC_Console_t* console)
{
    if (!console || !console->ptr) {
        return 0;
    }
    return console->ptr->getTotalCycles();
}

VC_CPUState_t vc_getCpuState(VC_Console_t* console)
{
    if (!console || !console->ptr) {
        return VC_CPU_HALTED;
    }

    auto state = console->ptr->getCPU().getState();
    switch (state) {
        case vc::CPUState::Running:
            return VC_CPU_RUNNING;
        case vc::CPUState::Idle:
            return VC_CPU_IDLE;
        case vc::CPUState::Halted:
            return VC_CPU_HALTED;
        default:
            return VC_CPU_HALTED;
    }
}

int vc_getCurrentThreadId(VC_Console_t* console)
{
    if (!console || !console->ptr) {
        return -1;
    }
    return console->ptr->getCPU().getCurrentThreadID();
}


//----- Event system

void vc_triggerEvent(VC_Console_t* console, uint32_t event)
{
    if (console && console->ptr) {
        console->ptr->triggerEvent(event);
    }
}


//----- Error handling

const char* vc_getLastError(VC_Console_t* console)
{
    if (!console || !console->ptr) {
        return "Invalid console instance";
    }
    return console->ptr->getLastError().c_str();
}

void vc_clearError(VC_Console_t* console)
{
    if (console && console->ptr) {
        console->ptr->clearError();
    }
}


//----- Video functions

const uint16_t* vc_getFramebuffer(VC_Console_t* console)
{
    if (!console || !console->ptr) {
        return nullptr;
    }
    return console->ptr->getFramebuffer();
}

void vc_getVideoSize(VC_Console_t* console, uint32_t* width, uint32_t* height)
{
    uint32_t w = 0, h = 0;
    if (console && console->ptr && console->ptr->getState() != vc::ConsoleState::Uninitialized) {
        w = console->ptr->getVideoWidth();
        h = console->ptr->getVideoHeight();
    }
    if (width) {
        *width = w;
    }
    if (height) {
        *height = h;
    }
}


//----- Input functions

namespace
{

// the input device of an initialized console, or nullptr
vc::Input* inputOf(VC_Console_t* console)
{
    if (!console || !console->ptr || console->ptr->getState() == vc::ConsoleState::Uninitialized) {
        return nullptr;
    }
    return &console->ptr->getInput();
}

} // namespace

size_t vc_getAudioSamples(VC_Console_t* console, int16_t* out, size_t max_frames)
{
    if (!console || !console->ptr || console->ptr->getState() == vc::ConsoleState::Uninitialized
        || out == nullptr || max_frames == 0) {
        return 0;
    }
    return console->ptr->getAudio().takeSamples(out, max_frames);
}

void vc_setPadConnected(VC_Console_t* console, uint32_t n, bool connected, bool can_rumble)
{
    if (auto* in = inputOf(console)) {
        in->setPadConnected(n, connected, can_rumble);
    }
}

void vc_setPadState(VC_Console_t* console, uint32_t n, uint32_t buttons, uint32_t stick_l, uint32_t stick_r, uint32_t triggers)
{
    if (auto* in = inputOf(console)) {
        in->setPadState(n, buttons, stick_l, stick_r, triggers);
    }
}

uint32_t vc_getPadRumble(VC_Console_t* console, uint32_t n)
{
    auto* in = inputOf(console);
    return (in && n < vc::INPUT_PADS) ? in->padRumble(n) : 0;
}

void vc_setKeyboardConnected(VC_Console_t* console, bool connected)
{
    if (auto* in = inputOf(console)) {
        in->setKeyboardConnected(connected);
    }
}

void vc_setKeyHeld(VC_Console_t* console, uint32_t usage_id, bool held)
{
    if (auto* in = inputOf(console)) {
        in->setKeyHeld(usage_id, held);
    }
}

void vc_setKeyMods(VC_Console_t* console, uint32_t mods)
{
    if (auto* in = inputOf(console)) {
        in->setKeyMods(mods);
    }
}

void vc_queueKeyChar(VC_Console_t* console, uint32_t entry)
{
    if (auto* in = inputOf(console)) {
        in->queueKeyChar(entry);
    }
}

void vc_setMouseConnected(VC_Console_t* console, bool connected)
{
    if (auto* in = inputOf(console)) {
        in->setMouseConnected(connected);
    }
}

void vc_setMouse(VC_Console_t* console, int32_t x, int32_t y, bool inside, bool captured, uint32_t buttons)
{
    if (auto* in = inputOf(console)) {
        in->setMouse(x, y, inside, captured, buttons);
    }
}

void vc_addMouseMotion(VC_Console_t* console, int32_t dx, int32_t dy, int32_t wheel)
{
    if (auto* in = inputOf(console)) {
        in->addMouseMotion(dx, dy, wheel);
    }
}

bool vc_getMouseCapture(VC_Console_t* console)
{
    auto* in = inputOf(console);
    return in && in->mouseCaptureRequested();
}

void vc_setGunConnected(VC_Console_t* console, uint32_t g, bool connected)
{
    if (auto* in = inputOf(console)) {
        in->setGunConnected(g, connected);
    }
}

void vc_setGun(VC_Console_t* console, uint32_t g, int32_t x, int32_t y, uint32_t buttons)
{
    if (auto* in = inputOf(console)) {
        in->setGun(g, x, y, buttons);
    }
}


//----- Memory access functions

uint8_t vc_memRead8(VC_Console_t* console, uint32_t addr)
{
    if (!console || !console->ptr) {
        return 0;
    }
    return console->ptr->getMemory().read8(addr);
}

uint16_t vc_memRead16(VC_Console_t* console, uint32_t addr)
{
    if (!console || !console->ptr) {
        return 0;
    }
    return console->ptr->getMemory().read16(addr);
}

uint32_t vc_memRead32(VC_Console_t* console, uint32_t addr)
{
    if (!console || !console->ptr) {
        return 0;
    }
    return console->ptr->getMemory().read32(addr);
}

void vc_memWrite8(VC_Console_t* console, uint32_t addr, uint8_t value)
{
    if (console && console->ptr) {
        console->ptr->getMemory().write8(addr, value);
    }
}

void vc_memWrite16(VC_Console_t* console, uint32_t addr, uint16_t value)
{
    if (console && console->ptr) {
        console->ptr->getMemory().write16(addr, value);
    }
}

void vc_memWrite32(VC_Console_t* console, uint32_t addr, uint32_t value)
{
    if (console && console->ptr) {
        console->ptr->getMemory().write32(addr, value);
    }
}


//----- CPU/Thread debugging functions

VC_ThreadState_t vc_getThreadState(VC_Console_t* console, int thread_id)
{
    if (!console || !console->ptr || thread_id < 0 || thread_id >= 8) {
        return VC_THREAD_FREE;
    }

    auto& thread = console->ptr->getCPU().getThread(thread_id);
    auto state = thread.getState();

    switch (state) {
        case vc::ThreadState::Free:
            return VC_THREAD_FREE;
        case vc::ThreadState::Ready:
            return VC_THREAD_READY;
        case vc::ThreadState::Running:
            return VC_THREAD_RUNNING;
        case vc::ThreadState::Sleeping:
            return VC_THREAD_SLEEPING;
        case vc::ThreadState::Dead:
            return VC_THREAD_DEAD;
        default:
            return VC_THREAD_FREE;
    }
}

uint32_t vc_getThreadPc(VC_Console_t* console, int thread_id)
{
    if (!console || !console->ptr || thread_id < 0 || thread_id >= 8) {
        return 0;
    }

    auto& thread = console->ptr->getCPU().getThread(thread_id);
    return thread.getPC();
}

uint32_t vc_getThreadRegister(VC_Console_t* console, int thread_id, int reg_num)
{
    if (!console || !console->ptr || thread_id < 0 || thread_id >= 8) {
        return 0;
    }

    if (reg_num < 0 || reg_num >= 32) {
        return 0;
    }

    auto& thread = console->ptr->getCPU().getThread(thread_id);
    return thread.getRegisters()[reg_num];
}

uint32_t vc_getThreadWaitKey(VC_Console_t* console, int thread_id)
{
    if (!console || !console->ptr || thread_id < 0 || thread_id >= 8) {
        return 0;
    }

    return console->ptr->getCPU().getThread(thread_id).getWaitKey();
}

uint64_t vc_getThreadSleepUntil(VC_Console_t* console, int thread_id)
{
    if (!console || !console->ptr || thread_id < 0 || thread_id >= 8) {
        return 0;
    }

    return console->ptr->getCPU().getThread(thread_id).getSleepUntil();
}

uint64_t vc_getThreadInstret(VC_Console_t* console, int thread_id)
{
    if (!console || !console->ptr || thread_id < 0 || thread_id >= 8) {
        return 0;
    }

    return console->ptr->getCPU().getThread(thread_id).getTotalCycles();
}

uint32_t vc_getThreadCsr(VC_Console_t* console, int thread_id, uint16_t csr)
{
    if (!console || !console->ptr || thread_id < 0 || thread_id >= 8) {
        return 0;
    }

    return console->ptr->getCPU().peekCSR(csr, thread_id);
}

void vc_setCsr(VC_Console_t* console, int thread_id, uint16_t csr, uint32_t value)
{
    if (!console || !console->ptr || thread_id < 0 || thread_id >= 8) {
        return;
    }

    console->ptr->getCPU().pokeCSR(csr, value, thread_id);
}

void vc_setThreadPc(VC_Console_t* console, int thread_id, uint32_t pc)
{
    if (!console || !console->ptr || thread_id < 0 || thread_id >= 8) {
        return;
    }

    console->ptr->getCPU().getThread(thread_id).setPC(pc);
}
