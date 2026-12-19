# NATOGA32 documentation

This is the entry point of the NATOGA32 documentation: it says what the project is, what works today, and links to every page.

## What is NATOGA32?

NATOGA32 is a portmanteau built from the sentence "Not an Atari nor an Amiga, but a bit of both".
It is a fantasy console emulator, inspired by the hardware of the 1990s and the early 2000s, with a couple of twists.
The console is designed to be fun to program, yet challenging.

The project has four parts:

- `libvc`: the emulated console, a C++20 library with a C API (`core/console`).
- `vchost`: an SDL3 program that runs the console in a window (`core/host`).
- a boot ROM, written in assembly (`rom/`).
- four Go tools, `n32asm` (assembler), `n32mpu` (MPU assembler), `n32pack` (cartridge packer) and `n32card` (memory card tool), with the shared front end `n32asmlib` of the assemblers (`tools/`).

## What works today

- A 32-bit RISC-V CPU (RV32I and M, Zba, Zbb, Zbs, Zicond and part of Zbkb) with 8 cooperative threads, CSR registers and traps.
- A 64 MiB memory map with per-zone access rights, and an I/O region for the device registers.
- A cartridge device: the console checks a `.n32` file at reset, reads its chunk index and exposes it through a header zone, registers and a window inside one asset per thread.
- A video chip: 4 screen modes, framebuffers A and B with double buffering, 4 tile backgrounds (plain or affine), 2,048 sprites with a pixel budget, a GP buffer, a text layer, blending, a viewport and a raster table.
- A DMA: 4 channels running alongside the CPU, cartridge assets, memory card, MPU memory and memory to memory, with the rights of the starting mode and an end event per channel.
- A memory card device: 4 KiB block READ, WRITE and FLUSH commands with a CRC unit, card changes at a frame boundary, `HW_MEMCARD`.
- An MPU: a maths coprocessor with 32-bit floats, its own program and X / Y memories, running alongside the CPU and called through a mailbox.
- An audio chip: 8 FM voices and 16 sample voices, 4 players for MOD, FM and mixed tracks with macros, an echo, stereo 48 kHz output through SDL3.
- A boot ROM: a splash with a logo fade-in and a jingle, cartridge checks and stop screens, the load of the game program and of the boot MPU programs, the start of the game in U mode, two syscalls (`sys_info`, `load_mpuc`) and a crash screen.
- `vchost`: window or headless run at 18 MHz and 60 fps, with the boot ROM, a cartridge and a memory card file given on the command line, F12 host keys, card eject and drag and drop.
- `n32asm`: assembler and disassembler with a preprocessor, and the `rscv` and `rom` outputs.
- `n32mpu`: assembler of the MPU, with an include file of its labels for the RISC-V code and a listing.
- `n32pack`: builds a `.n32` cartridge from a JSON manifest, the chunks of `n32asm`, the MPU programs of `n32mpu` and asset files, and converts `.mod` and `.wav` files for the audio chip.
- `n32card`: formats, lists, checks and repairs memory card images, and imports, exports and removes their files.

- A memory card filesystem in the boot ROM: mount and check of the card, whole-file calls (`mc_info`, `mc_save`, `mc_load`, `mc_delete`, `mc_list`) and streaming calls with 4 handles (`mc_create`, `mc_write`, `mc_open`, `mc_read`, `mc_close`), crash-safe. See [Memory card syscalls](console/memory-card/syscalls.md).

Everything else (code modules) is not built and is not documented here.

## Pages

### Overview

| Page | Content |
|------|---------|
| [Design principles](overview/principles.md) | The rules the code applies: host and console, clock, cycles, determinism |
| [Architecture](overview/architecture.md) | The parts of the project, one frame, the cartridge pipeline |
| [Building](overview/building.md) | Requirements, CMake options, build outputs, tests |

### Console (`libvc`)

| Page | Content |
|------|---------|
| [Console](console/README.md) | What the emulated console contains |
| [Memory map](console/memory-map.md) | Zones, addresses and sizes of the address space |
| [libvc C API](console/libvc-api.md) | The functions a host calls |
| [Video chip](console/video.md) | Registers, frame sequence, layers, sprites, text, raster table and the video RAM formats |
| [DMA](console/dma.md) | Channels, registers, checks and error codes, timing, end event, waiting for a copy |
| [Inputs](console/inputs.md) | Controllers, keyboard and text codes, mouse, light guns, the latch at vblank |
| [Audio](console/audio.md) | Audio RAM, voices, players, track, FM patch and sample formats, macros, echo, mixing, errors, `HW_AUDIOn` |

### Memory card

| Page | Content |
|------|---------|
| [Memory card](console/memory-card/README.md) | What the memory card is and how the parts fit |
| [Format](console/memory-card/format.md) | Block layout, header, serial number, FAT, directory, crash-safe write order, check |
| [Device](console/memory-card/device.md) | Registers, page buffer, commands, errors, CRC unit, card changes, reset, `HW_MEMCARD`, timing |

### MPU

| Page | Content |
|------|---------|
| [MPU](console/mpu/README.md) | The maths coprocessor: memories, registers, timing, number rules, sin and cos |
| [MPU instruction set](console/mpu/isa.md) | Registers, 64-bit encoding, instructions, cycle table, assembly syntax |
| [MPU CPU interface](console/mpu/cpu-interface.md) | Registers seen by the CPU, start, stop, signal, wait, errors, `HW_MPU`, DMA channel 2 |
| [MPU examples](console/mpu/examples.md) | Dot product, 3D point transform, affine matrix, resident routine, and the CPU side |

### CPU

| Page | Content |
|------|---------|
| [CPU](console/cpu/README.md) | The instruction set, the cycle model and the idle state |
| [Threads](console/cpu/threads.md) | The 8 cooperative threads, their states, context and stacks |
| [Instructions](console/cpu/instructions.md) | The six thread instructions and the event codes of `sleep.t` and `wake.t` |
| [CSR registers](console/cpu/csr.md) | The control and status registers |
| [Traps](console/cpu/traps.md) | How a trap is taken, its causes, `ecall` and `mret` |

### Cartridge

| Page | Content |
|------|---------|
| [Cartridge](console/cartridge/README.md) | What a cartridge is and how the parts fit |
| [File format](console/cartridge/file-format.md) | The `.n32` layout: header, index, end marker |
| [Chunks](console/cartridge/chunks.md) | Each chunk type and its fields |
| [Console view](console/cartridge/console-view.md) | The header zone, the registers, the status codes, the 256 KiB window and asset selection |
| [Insertion](console/cartridge/insertion.md) | Load, eject, reset and the status the console reports |

### Boot ROM

| Page | Content |
|------|---------|
| [Boot ROM](rom/README.md) | The boot sequence, the splash, the stop screens, the game load and entry, the crash screen, the ROM header and the ROM RAM |
| [Boot ROM syscalls](rom/syscalls.md) | The syscall convention, the numbers, the errors, `sys_info` and `load_mpuc` |
| [ROM assets](rom/assets.md) | How the logo and the font are converted, and the jingle |

### SDK

| Page | Content |
|------|---------|
| [SDK](sdk/README.md) | The assembly library for games: build, files, name rules, calling convention, errors, `SDK_NDEBUG` |
| [debug](sdk/debug.md) | `dbg_fail` and the `dbg_assert*` macros |
| [mem](sdk/mem.md) | Memory copy, move, fill, compare, DMA copy, and strings |
| [fmt](sdk/fmt.md) | Numbers as decimal or hex text |
| [text](sdk/text.md) | The text terminal and the optional 8 x 8 font |

### Host

| Page | Content |
|------|---------|
| [vchost](host/vchost.md) | The host program: command line, window, F12 keys, memory card files, headless mode, frame pacing, exit codes |

### Tools

| Page | Content |
|------|---------|
| [n32asm](tools/n32asm/README.md) | The assembler: build, command-line options and disassembler |
| [n32asm syntax](tools/n32asm/syntax.md) | Sections, labels, registers, numbers and data directives |
| [n32asm preprocessor](tools/n32asm/preprocessor.md) | Constants, includes, conditions, loops, macros |
| [n32asm instructions](tools/n32asm/instructions.md) | Supported instructions and pseudo-instructions |
| [n32asm output formats](tools/n32asm/output-formats.md) | The `rscv` and `rom` outputs, the symbol file and the optimizer |
| [n32asm quick reference](tools/n32asm/quick-reference.md) | One-screen summary |
| [n32mpu](tools/n32mpu/README.md) | The MPU assembler: options, checks, the `MPUC` payload, the include file, float constants |
| [n32pack](tools/n32pack/README.md) | The cartridge packer: build, options, place in the cartridge build, checks |
| [n32pack manifest](tools/n32pack/manifest.md) | The JSON manifest and the `assets.inc` file |
| [n32card](tools/n32card.md) | The memory card tool: commands, exit codes, examples |
| [n32asmlib](tools/n32asmlib.md) | The assembler front end shared by n32asm and n32mpu |
| [n32hwgen](tools/n32hwgen.md) | The hardware constants: `sdk/n32hw.json` and the files generated from it |

## Conventions

- All values are little-endian.
- Addresses are written `0x0020_6800`.
- Paths are relative to the root of the repository.

## See also

- [Design principles](overview/principles.md)
- [Architecture](overview/architecture.md)
- [Building](overview/building.md)
