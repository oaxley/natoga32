# libvc C API

This page lists the functions of `libvc` that a host program calls, grouped by use, with a minimal host example.

The whole API is in one header, [`core/console/include/vc/vc.h`](../../core/console/include/vc/vc.h).
It is plain C and works from C++ too.
Every function takes the console handle (`VC_Console_t*`) as its first argument.
A `NULL` handle never crashes: the function does nothing and returns `false`, 0, `NULL` or an "empty" value.
The exceptions: `vc_getCpuState` returns `VC_CPU_HALTED`, `vc_getState` returns `VC_STATE_UNINITIALIZED`, `vc_getCurrentThreadId` returns -1, and `vc_getLastError` returns `"Invalid console instance"`.

The host `vchost` uses only this API. See [vchost](../host/vchost.md).

## Lifecycle

A console goes through these calls: create, initialize, load the ROM, reset, run, destroy.

| Function | What it does |
|----------|--------------|
| `VC_Console_t* vc_create(void)` | Allocates a console. Returns `NULL` on failure. The console is not usable yet. |
| `bool vc_initialize(console)` | Allocates the 64 MiB of memory and creates the CPU. Returns `true` at once if already initialized. |
| `void vc_reset(console)` | Clears the memory except the ROM, applies the pending cartridge change, resets the 8 threads (thread 0 at `0x0000_0100`), clears the error and sets the state to Ready. Does nothing before `vc_initialize`. |
| `void vc_shutdown(console)` | Frees the memory and the CPU and drops the cartridge. The state is Uninitialized again. |
| `void vc_destroy(console)` | Shuts the console down and frees the handle. |

The ROM, the cartridge and the framebuffer need an initialized console.
Do not call the memory and thread inspection functions, `vc_getCpuState` and `vc_getCurrentThreadId` on a console that is not initialized, or after `vc_shutdown`: they have no check.
After `vc_reset` the console is Ready, not Running: call `vc_resume` to start it.

## ROM and cartridge loading

| Function | What it does |
|----------|--------------|
| `bool vc_loadRomFile(console, path)` | Reads a ROM file and copies it at `0x0000_0000`. Fails if the file cannot be read, is empty, or is larger than 2 MiB. |
| `bool vc_loadRomData(console, data, size)` | Same, from a memory buffer. |
| `bool vc_loadCartridgeFile(console, path)` | Reads a cartridge file and keeps it aside. Fails only if the file cannot be read or is empty. |
| `bool vc_loadCartridgeData(console, data, size)` | Same, from a memory buffer (copied). Fails if `data` is `NULL` or `size` is 0. |
| `void vc_ejectCartridge(console)` | Asks to remove the cartridge. |
| `uint8_t vc_cartridgeRead8(console, offset)` | One byte of the inserted cartridge file. 0 beyond the end, or with no cartridge. |
| `size_t vc_getCartridgeSize(console)` | Size of the inserted cartridge file in bytes. 0 with no cartridge. |
| `uint32_t vc_getCartridgeStatus(console)` | Value of `CART_STATUS`, as checked at the last reset. See [Console view](cartridge/console-view.md#registers). |
| `uint32_t vc_getCartridgeAssetCount(console)` | Value of `CART_INDX_COUNT`: number of `INDX` entries, 0 with no valid cartridge. |

The ROM is copied at once and survives `vc_reset`. Load it before the console runs.

Loading or ejecting a cartridge takes effect at the next `vc_reset`.
Until then `vc_cartridgeRead8` and `vc_getCartridgeSize` still show the cartridge that was inserted at the last reset.
The device checks the file at that reset: an invalid file is accepted here and reported by the status register of the device, not by these functions.
See [Cartridge insertion](cartridge/insertion.md).

## Running

| Function | What it does |
|----------|--------------|
| `void vc_tick(console)` | Runs one CPU cycle. |
| `void vc_run(console, cycles)` | Runs `cycles` cycles. A stretch where every thread sleeps is skipped in one jump. Stops early if the state leaves Running. |
| `void vc_runFrame(console)` | Runs one frame, 300,000 cycles (18 MHz / 60), then the video vblank, then triggers the vblank event `0x8000_0001`. |
| `void vc_pause(console)` | Running becomes Paused. Does nothing in another state. |
| `void vc_resume(console)` | Paused or Ready becomes Running. Does nothing in another state. |

`vc_tick`, `vc_run` and `vc_runFrame` execute cycles only in the Running state.
`vc_runFrame` does nothing if the console is not running: no cycle, no vblank, no event.
The video chip composes the picture at vblank without using any cycle, see [Video chip: frame sequence](video.md#frame-sequence).
If the CPU halts on an exception, the state becomes Error and the running calls stop.

## State and errors

| Function | What it does |
|----------|--------------|
| `VC_ConsoleState_t vc_getState(console)` | Console state, see the table below. |
| `bool vc_isRunning(console)` | `true` in the Running state. |
| `bool vc_isPaused(console)` | `true` in the Paused state. |
| `uint64_t vc_getTotalCycles(console)` | Cycles since the last reset, idle cycles included. |
| `VC_CPUState_t vc_getCpuState(console)` | CPU state: `VC_CPU_RUNNING` (0), `VC_CPU_IDLE` (1, every thread sleeps) or `VC_CPU_HALTED` (2). |
| `int vc_getCurrentThreadId(console)` | Thread that runs now (0 to 7), or -1 for a `NULL` handle. |
| `const char* vc_getLastError(console)` | Text of the last error. Valid until the next call on the console. |
| `void vc_clearError(console)` | Clears the text. An Error state goes back to Ready. |

| `VC_ConsoleState_t` | Value | Meaning |
|---------------------|-------|---------|
| `VC_STATE_UNINITIALIZED` | 0 | Created, or shut down. |
| `VC_STATE_READY` | 1 | Initialized or reset, not started. |
| `VC_STATE_RUNNING` | 2 | Executes cycles. |
| `VC_STATE_PAUSED` | 3 | Stopped by `vc_pause`. |
| `VC_STATE_ERROR` | 4 | A call failed, or the CPU halted. |

A failed load (a missing file, a ROM that is too large, no initialization) sets the Error state too.
`vc_reset` and `vc_clearError` bring the console back to Ready.
The text tells what failed, for example `Failed to open ROM file: <path>` or `CPU halted due to exception`.

## Events

| Function | What it does |
|----------|--------------|
| `void vc_triggerEvent(console, event)` | Wakes the threads that sleep on this event code (see `sleep.t` in [Threads](cpu/threads.md)). |

An event code is a 32-bit value.
Codes with bit 31 set are hardware events:

| Code | Name | Use |
|------|------|-----|
| `0x8000_0001` | `HW_VBLANK` | Triggered by `vc_runFrame` at the end of each frame. |

The names are in the C++ header [`events.h`](../../core/console/include/vc/events.h), which a C host cannot include: write the values yourself.

## Framebuffer

| Function | What it does |
|----------|--------------|
| `const uint16_t* vc_getFramebuffer(console)` | Pointer to the first pixel of the framebuffer shown now (A or B), or `NULL` if the console is not initialized. |
| `void vc_getVideoSize(console, &width, &height)` | Size of the shown picture: the mode latched at the last vblank. 640 x 384 after a reset; 0 x 0 if the console is not initialized. Either pointer may be `NULL`. |

The buffer has `width` x `height` pixels, 16 bits each, RGB565, row by row (`width x 2` bytes per row).
It is the live memory of the console, not a copy.
The shown buffer and the size can change at each vblank (double buffering, a mode change): call both functions again after each `vc_runFrame`.
`VC_VIDEO_WIDTH` x `VC_VIDEO_HEIGHT` (640 x 384) is the size after a reset.
See [Video chip](video.md) and [Framebuffer A](memory-map.md#framebuffer-a).

## Inputs

These functions write a **pending state**. The host calls them at any time; the console copies the pending state into its input registers at the end of each frame that runs.
The value formats are those of the registers, see [Inputs](inputs.md). An out-of-range controller or gun index is ignored, and so is a console that is not initialized.

| Function | What it does |
|----------|--------------|
| `void vc_setPadConnected(console, n, connected, can_rumble)` | Controller n (0–3) plugged in or not; `can_rumble` if it has motors. |
| `void vc_setPadState(console, n, buttons, stick_l, stick_r, triggers)` | Whole state of controller n: `PAD_*` bits, sticks (X bits 0–15, Y bits 16–31), triggers (L2 bits 0–7, R2 bits 8–15). The L2 / R2 bits are computed from the triggers. |
| `uint32_t vc_getPadRumble(console, n)` | `PAD_RUMBLE` of controller n, as the program wrote it. Read it after each frame. |
| `void vc_setKeyboardConnected(console, connected)` | Keyboard plugged in or not. |
| `void vc_setKeyHeld(console, usage_id, held)` | Key position 0–127 (USB HID usage id, the SDL scancode) held or released. |
| `void vc_setKeyMods(console, mods)` | Modifiers held: `KEY_MOD_*` bits. |
| `void vc_queueKeyChar(console, entry)` | Appends one text entry. At most 256 wait between two frames; more are dropped and set the overflow. |
| `void vc_setMouseConnected(console, connected)` | Mouse plugged in or not. |
| `void vc_setMouse(console, x, y, inside, captured, buttons)` | Position in pixels of the picture (`vc_getVideoSize`), pointer inside the picture, capture granted, `MOUSE_BTN_*` bits. |
| `void vc_addMouseMotion(console, dx, dy, wheel)` | Movement and wheel steps since the last call, summed until the frame ends. |
| `bool vc_getMouseCapture(console)` | `MOUSE_CTRL` bit 0: the program asks for the mouse capture. |
| `void vc_setGunConnected(console, g, connected)` | Light gun g (0–1) plugged in or not. |
| `void vc_setGun(console, g, x, y, buttons)` | Gun position in picture pixels and `GUN_*` bits. |

A button pressed and released between two frames is seen pressed for one frame.
A host that records these calls per frame and makes them again before the same frames gets the same run.

## Audio

| Function | What it does |
|----------|--------------|
| `size_t vc_getAudioSamples(console, out, max_frames)` | Copies up to `max_frames` stereo frames (signed 16-bit, left then right, 48 kHz) made since the last call, removes them, and returns how many it copied. 0 if the console is not initialized. `out` may be `NULL` when `max_frames` is 0. |

The chip makes 800 frames per `vc_runFrame`. libvc keeps the newest 48,000 frames (1 s): when the host does not read them, the oldest are dropped.
The samples are the same on every run, so a headless host or a test can compare them exactly. See [Audio](audio.md).

## Memory card

The host owns the card files: libvc keeps the image of the card in memory, and tells the host when to save it.
An insert or a remove only **queues** the change. The [memory card device](memory-card/device.md#card-changes) applies it at the end of the next `vc_runFrame` (before `HW_VBLANK`), or at `vc_reset`; a command that runs at that frame end delays the change to a later frame end.

| Function | What it does |
|----------|--------------|
| `bool vc_insertMemcard(console, data, size, read_only)` | Queues the insertion of a card. The image is copied. `read_only` = write-protected card. A card already in the slot is removed first. Returns `false`, nothing queued, if `data` is `NULL`, `size` is not 16, 32, 64 or 128 MiB, or the console is not initialized. The header is not checked. |
| `void vc_removeMemcard(console)` | Queues the removal of the card. The last insert or remove queued before the change is applied wins. |
| `const uint8_t* vc_getMemcardImage(console, size)` | The image of the card in the slot, as the program wrote it so far, and its size in `*size` (`size` may be `NULL`). `NULL` and 0 with no card. Valid until the card leaves the slot. |
| `bool vc_takeMemcardFlush(console)` | `true` once for each FLUSH command that ended on a writable card since the last call: save `vc_getMemcardImage` to the file now. A FLUSH on a write-protected card never sets it. |
| `const uint8_t* vc_takeRemovedMemcard(console, size)` | The image of the card that the last applied change took out of the slot, and its size. `NULL` and 0 when no card left the slot since the last call. The pointer is valid until the next call. A reset does not drop it. |
| `bool vc_formatMemcardImage(buffer, size, serial, label)` | Formats a blank card in `buffer` (16, 32, 64 or 128 MiB), with the date 0. `serial`: bits 31-30 must be 0. `label`: at most 32 bytes, `NULL` = empty. Needs no console. Returns `false` on a bad size, serial or label, and leaves `buffer` untouched. The bytes are the same as `n32card format` with `--date 0`. |

A host calls `vc_takeMemcardFlush` and `vc_takeRemovedMemcard` after each frame, and saves a removed card to the file it came from.
See [vchost: memory card](../host/vchost.md#memory-card) for one way to do it.

## Memory, CPU and thread inspection

These functions are for debugging. They do not run any cycle.

| Function | What it does |
|----------|--------------|
| `uint8_t vc_memRead8(console, addr)` | Reads a byte. |
| `uint16_t vc_memRead16(console, addr)` | Reads a halfword, little-endian. |
| `uint32_t vc_memRead32(console, addr)` | Reads a word, little-endian. |
| `void vc_memWrite8(console, addr, value)` | Writes a byte. |
| `void vc_memWrite16(console, addr, value)` | Writes a halfword. |
| `void vc_memWrite32(console, addr, value)` | Writes a word. |
| `VC_ThreadState_t vc_getThreadState(console, thread_id)` | State of a thread. |
| `uint32_t vc_getThreadPc(console, thread_id)` | Program counter of a thread. |
| `uint32_t vc_getThreadRegister(console, thread_id, reg_num)` | Register `reg_num` (0 to 31) of a thread. |
| `uint32_t vc_getThreadWaitKey(console, thread_id)` | Waitkey of a thread, 0 when none. |
| `uint64_t vc_getThreadSleepUntil(console, thread_id)` | Global cycle at which a thread wakes, 0 when none. |
| `uint64_t vc_getThreadInstret(console, thread_id)` | Instructions completed by a thread. |
| `uint32_t vc_getThreadCsr(console, thread_id, csr)` | Value of a CSR, as the thread would read it. Shared CSRs give the same value for every thread. |
| `void vc_setCsr(console, thread_id, csr, value)` | Sets a CSR for a thread (tests and debugger). |
| `void vc_setThreadPc(console, thread_id, pc)` | Sets the program counter of a thread (tests and debugger). |

The CPU and thread functions never raise a trap. An unknown CSR reads 0 and a write to it is ignored. A `thread_id` outside 0 to 7 returns 0 (the setters do nothing).

A read outside the 64 MiB returns 0, and a write outside is ignored.
A write that touches the ROM is ignored as a whole.
The memory functions reach console memory only: CH, CW and the I/O region are devices, not memory. A read there returns what is in the memory backing store (0), not the cartridge; use the cartridge functions instead.
These functions do not check the M / U access rights of the [memory map](memory-map.md#access-rights): they are for the host and the debugger.
These accesses do not raise faults. The thread state is not in memory: use the functions below to read it.
Writes to the ROM are filtered as the memory does it (see [ROM](memory-map.md#rom)).
A `thread_id` outside 0 to 7, or a `reg_num` outside 0 to 31, returns 0.

| `VC_ThreadState_t` | Value |
|--------------------|-------|
| `VC_THREAD_FREE` | 0 |
| `VC_THREAD_READY` | 1 |
| `VC_THREAD_RUNNING` | 2 |
| `VC_THREAD_SLEEPING` | 4 |
| `VC_THREAD_DEAD` | 8 |

## Minimal host

This program loads a ROM, runs one second (60 frames) and prints the first pixel of Framebuffer A.

```c
#include <stdio.h>
#include "vc/vc.h"

int main(int argc, char** argv)
{
    VC_Console_t* vc = vc_create();
    if (argc < 2 || !vc || !vc_initialize(vc) || !vc_loadRomFile(vc, argv[1])) {
        fprintf(stderr, "error: %s\n", vc ? vc_getLastError(vc) : "no console");
        return 1;
    }
    vc_reset(vc);
    vc_resume(vc);                                 /* Ready -> Running */
    for (int i = 0; i < 60 && vc_getState(vc) == VC_STATE_RUNNING; i++)
        vc_runFrame(vc);                           /* one frame */
    printf("pixel(0,0) = 0x%04x\n", vc_getFramebuffer(vc)[0]);
    vc_destroy(vc);
    return 0;
}
```

To load a cartridge, call `vc_loadCartridgeFile(vc, path)` before `vc_reset`.
Link with `libvc` and the C++ runtime. From the build directory, for a static `libvc`:

```bash
cc -I ../core/console/include vc_example.c core/console/libvc.a -lstdc++ -o vc_example
./vc_example core/host/rombios.sys
```

## See also

- [Console](README.md)
- [Memory map](memory-map.md)
- [Cartridge insertion](cartridge/insertion.md)
- [Inputs](inputs.md)
- [vchost](../host/vchost.md)
- [Architecture](../overview/architecture.md)
- [Building](../overview/building.md)
