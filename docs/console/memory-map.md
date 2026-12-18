# Memory map

This page lists every zone of the address space of the console, with its address, its size and who may read or write it.

## Overview

The console has 64 MiB of RAM (`0x0000_0000` to `0x03FF_FFFF`), and an I/O region at `0x0800_0000`.
Only the zones below are mapped; the rest of the 4 GiB is unmapped.
Every fetch, load and store from the CPU is checked against the rights of its zone, see [Access rights](#access-rights).
An address outside every zone raises an access fault.
All the values are little-endian.
The addresses and sizes of this page are constants in `sdk/n32hw.json`, see [n32hwgen](../tools/n32hwgen.md).

```
0x0000_0000  +--------------------------+
             | ROM / boot loader   2 MiB|
0x0020_0000  +--------------------------+
             | ROM RAM           128 KiB|  M only: kernel stacks
0x0022_0000  +--------------------------+
             | Cartridge header   64 KiB|  CH, read-only
0x0023_0000  +--------------------------+
             | Cartridge window  256 KiB|  CW, read-only
0x0027_0000  +--------------------------+
             | Card RAM          192 KiB|  M only
0x002A_0000  +--------------------------+
             | (unmapped)        384 KiB|  reserved
0x0030_0000  +--------------------------+
             | Audio RAM           1 MiB|  tracks, instruments, samples, echo
0x0040_0000  +--------------------------+
             | Video RAM           4 MiB|  framebuffers, GP, tiles, OAM...
0x0080_0000  +--------------------------+
             | Heap                8 MiB|
0x0100_0000  +--------------------------+
             | .bss                2 MiB|
0x0120_0000  +--------------------------+
             | .rodata             2 MiB|
0x0140_0000  +--------------------------+
             | .data               6 MiB|
0x01A0_0000  +--------------------------+
             | .text (code)        6 MiB|
0x0200_0000  +--------------------------+
             | Stacks 8 x (guard + 64 KiB) 1 MiB|
0x0210_0000  +--------------------------+
             | (unmapped)         31 MiB|  reserved
0x0400_0000  +--------------------------+  end of RAM (64 MiB)
             :         (unmapped)       :
0x0800_0000  +--------------------------+
             | I/O region        128 KiB|  device registers, no memory
0x0802_0000  +--------------------------+
```

## Zones

| Zone | Start | End | Size | Access rules |
|------|-------|-----|------|--------------|
| ROM / boot loader | `0x0000_0000` | `0x001F_FFFF` | 2 MiB | M: load and fetch. A store faults. See [ROM](#rom). |
| ROM RAM | `0x0020_0000` | `0x0021_FFFF` | 128 KiB | M only, never executable. Kernel stacks at its start, see [Traps](cpu/traps.md#kernel-stacks). Layout in [Boot ROM: ROM RAM](../rom/README.md#rom-ram). |
| Cartridge Header (CH) | `0x0022_0000` | `0x0022_FFFF` | 64 KiB | Read-only, not executable. See [Cartridge zones](#cartridge-zones). |
| Cartridge Window (CW) | `0x0023_0000` | `0x0026_FFFF` | 256 KiB | Read-only, not executable. See [Cartridge zones](#cartridge-zones). |
| Card RAM | `0x0027_0000` | `0x0029_FFFF` | 192 KiB | M only, never executable. Work memory of the boot ROM for the memory card (caches of the card, open files); M may use it as a DMA source and destination. See [Memory card device](memory-card/device.md) and [Memory card syscalls](memory-card/syscalls.md). |
| Audio RAM | `0x0030_0000` | `0x003F_FFFF` | 1 MiB | Data of the audio chip: tracks, instruments, samples, the echo buffer. Plain memory, never executable. See [Audio](audio.md#audio-ram). |
| Video RAM | `0x0040_0000` | `0x007F_FFFF` | 4 MiB | Plain memory, read by the video chip at vblank. See [Video RAM](#video-ram). |
| Heap | `0x0080_0000` | `0x00FF_FFFF` | 8 MiB | Plain memory. |
| `.bss` | `0x0100_0000` | `0x011F_FFFF` | 2 MiB | Plain memory. |
| `.rodata` | `0x0120_0000` | `0x013F_FFFF` | 2 MiB | Read-only by convention. See [.rodata](#rodata). |
| `.data` | `0x0140_0000` | `0x019F_FFFF` | 6 MiB | Plain memory. |
| `.text` | `0x01A0_0000` | `0x01FF_FFFF` | 6 MiB | Plain memory. Code runs from here. |
| Stacks | `0x0200_0000` | `0x020F_FFFF` | 1 MiB | 8 slots of 128 KiB: a 64 KiB unmapped guard, then the 64 KiB stack of the thread. See [Stacks](cpu/threads.md#stacks). |
| I/O region | `0x0800_0000` | `0x0801_FFFF` | 128 KiB | Device registers, not memory. See [I/O region](#io-region). |

The rights of each zone are in [Access rights](#access-rights).

## Access rights

Each thread runs in M (the boot ROM) or U (the game), see [Privilege modes](cpu/traps.md#privilege-modes).
A refused access raises an instruction (1), load (5) or store (7) access fault, and has no effect.

| Zone | U | M |
|------|---|---|
| ROM | none | load, fetch |
| ROM RAM, Card RAM | none | load, store |
| CH, CW | load | load |
| I/O region | load, store (`lw` / `sw`, per device) | load, store (`lw` / `sw`, per device) |
| Audio RAM, Video RAM | load, store | load, store |
| Stacks | load, store, own stack only | load, store, fetch |
| Stack guards | none | none |
| Heap, `.bss`, `.data` | load, store | load, store, fetch |
| `.rodata` | load | load, store, fetch |
| `.text` | load, fetch | load, store, fetch |
| Anything else | none | none |

- A load or a store in M with MPRV = 1 uses the rights of the mode in MPP (the ROM uses it to touch a game buffer with the game's rights).
- In U, the stack of thread `n` is open only to thread `n`, so a U stack overflow faults at its first access outside its own stack.
- The guard below each stack is unmapped in both modes.
- U never writes what it can run, and never runs what it can write.

The [DMA](dma.md) uses the same rights, with the mode that started the copy, and adds one rule: it only reads and writes RAM zones.

| Zone | DMA source | DMA destination |
|------|------------|-----------------|
| ROM | M | never |
| ROM RAM, Card RAM | M | M |
| CH, CW, I/O region, stack guards, anything else | never | never |
| Audio RAM, Video RAM, heap, `.bss`, `.data` | U and M | U and M |
| Stacks | U (own stack only) and M | U (own stack only) and M |
| `.rodata`, `.text` | U and M | M |

The reset clears all the memory except the ROM.

## ROM

The ROM is 2 MiB, loaded by the host with [`vc_loadRomFile` or `vc_loadRomData`](libvc-api.md#rom-and-cartridge-loading).
A ROM larger than 2 MiB is refused.
The ROM survives `vc_reset`.

A store to the ROM from the CPU raises a store access fault (7), in M and in U.
Writes from the host that go through the memory (`vc_memWrite*`) are still ignored as a whole when they touch the ROM.

On reset, thread 0 starts at `0x0000_0100`, the entry point of the ROM.

### ROM header

The first 256 bytes of the ROM (`0x0000_0000` to `0x0000_00FF`) are the ROM header.
The code starts at `0x0000_0100`.
The boot ROM writes this header in [`rom/boot.s`](../../rom/boot.s).
The console does not read or check it.

| Offset | Type | Field |
|--------|------|-------|
| `+0x00` | u32 | Magic `N32R` (`0x5232334E`) |
| `+0x04` | u16 | Version major (1) |
| `+0x06` | u16 | Version minor (0) |
| `+0x08` | u32 | Entry point (`0x0000_0100`) |
| `+0x0C` | u32 | Address of the trap handler |
| `+0x10` | u32 | Address of the syscall table |
| `+0x14` | u32 | Address of the logo |
| `+0x18` | u32 | Address of the font |
| `+0x1C` | u32 | Address of the jingle (`N32T` track) |
| `+0x20` | 32 bytes | Casual name, ASCII, padded with zeros |
| `+0x40` | | Reserved, zero up to `+0xFF` |

See [Boot ROM: ROM header](../rom/README.md#rom-header).

## CSRs and thread state

The CSRs and the state of the threads (registers, program counter, state, trap CSRs) are inside the CPU.
They have no address in the memory map: a load or a store cannot read or write them.
The host reads them through the [libvc C API](libvc-api.md#memory-cpu-and-thread-inspection).

## Cartridge zones

Two zones show the inserted cartridge to the program.
Both are read-only for programs, in M and in U. The device answers each load from the file: nothing is in memory.

| Zone | Content |
|------|---------|
| Cartridge Header, CH (`0x0022_0000`) | The cartridge header, the IHDR and the INDX. |
| Cartridge Window, CW (`0x0023_0000`) | 256 KiB inside the asset selected by the running thread. |

A store to these zones raises a store access fault.
An instruction fetch from them raises an instruction access fault.

The zones and the registers are described in [Cartridge: console view](cartridge/console-view.md).

## I/O region

The I/O region holds the registers of the devices. It is not memory: each access goes to the device.

- 16 slots of 8 KiB from `0x0800_0000`. Slot `s` is at `0x0800_0000 + s × 0x2000`.
- Each slot has page 0 (U and M) at `+0x0000` and page 1 (M only) at `+0x1000`, 4 KiB each.
- Registers are 32-bit words, read and written with `lw` and `sw` only. Any other size, an offset with no register, an empty page or a free slot raises an access fault.
- The region is never executable.
- Register 0 of page 0 is the device ID: device code in bits 31-16, version in bits 15-0.

| Slot | Device | Page 0 |
|------|--------|--------|
| 0 | Video | `0x0800_0000`, see [Video chip: registers](video.md#registers) |
| 1 | DMA | `0x0800_2000`, see [DMA: registers](dma.md#registers) |
| 2 | Audio | `0x0800_4000`, see [Audio: registers](audio.md#registers) |
| 3 | MPU | `0x0800_6000`, see [MPU: registers](mpu/cpu-interface.md#registers) |
| 4 | Memory card | `0x0800_8000` (`MC_ID` only); the other registers in page 1, `0x0800_9000`, M only. See [Memory card device: registers](memory-card/device.md#registers) |
| 5 | Cartridge | `0x0800_A000`, see [Registers](cartridge/console-view.md#registers) |
| 6 | Inputs | `0x0800_C000`, see [Inputs: registers](inputs.md#registers) |
| Others | Not built | Every access faults |

## Video RAM

Video RAM is plain memory for the CPU. The video chip reads it at vblank, and writes only the framebuffer it composes.
The zones and their formats are in [Video chip: Video RAM](video.md#video-ram).

| Zone | Address | Size |
|------|---------|------|
| Framebuffer A | `0x0040_0000` | 768 KiB |
| Framebuffer B | `0x004C_0000` | 768 KiB |
| GP buffer | `0x0058_0000` | 768 KiB |
| Sprite array | `0x0064_0000` | 512 KiB |
| BG tiles | `0x006C_0000` | 512 KiB |
| Fonts | `0x0074_0000` | 256 KiB |
| BG maps | `0x0078_0000` | 128 KiB |
| Palettes (sprite, BG, font) | `0x007A_0000` | 32.5 KiB |
| OAM | `0x007A_9000` | 16 KiB |
| Text layer | `0x007A_D000` | 12 KiB |
| Matrices | `0x007B_0000` | 1 KiB |
| Raster table | `0x007B_1000` | 32 KiB |

### Framebuffer A

After a reset, the chip shows Framebuffer A in mode 0, 640 x 384, and composes nothing until a layer is turned on.
A program can then draw the picture itself (the boot ROM does).

| Property | Value |
|----------|-------|
| Address | `0x0040_0000` |
| Size in pixels | 640 x 384 in mode 0 (see [Modes](video.md#modes)) |
| Pixel format | RGB565, 16 bits, little-endian |
| Row size | 1280 bytes (640 x 2) in mode 0 |

The pixel `(x, y)` is at `0x0040_0000 + y * 1280 + x * 2` in mode 0.
A pixel has red in bits 15 to 11, green in bits 10 to 5, and blue in bits 4 to 0.
A host reads the shown frame with [`vc_getFramebuffer`](libvc-api.md#framebuffer).

## .rodata

`.rodata` is read-only in U: a store from the game raises a store access fault.
M (the boot ROM loader) can write it.

## See also

- [n32hwgen](../tools/n32hwgen.md): every value of this page as a constant, for C++ and n32asm
- [Video chip](video.md)
- [Console](README.md)
- [libvc C API](libvc-api.md)
- [Threads](cpu/threads.md)
- [Traps](cpu/traps.md)
- [Cartridge: console view](cartridge/console-view.md)
- [Memory card device](memory-card/device.md)
- [Boot ROM](../rom/README.md)
- [Architecture](../overview/architecture.md)
