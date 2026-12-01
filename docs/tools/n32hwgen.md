# n32hwgen

This page describes `n32hwgen`, the tool that writes the hardware constants of the console from one source file, and the files it writes.

## Overview

Every address, size, I/O slot, device ID, event value, clock value and device register of the console is written once, in `sdk/n32hw.json`.
`n32hwgen` turns this file into the constants used by the emulator, by assembly programs and by the Go tools:

| File | For | Content |
|------|-----|---------|
| `core/console/include/vc/hw.h` | The emulator (C++) | `constexpr` constants in the namespace `vc`. `constants.h`, `events.h` and `cartridge.h` include it |
| `sdk/include/n32hw.inc` | n32asm programs: games, the SDK, the boot ROM | `.equ` lines, inside an include guard |
| `tools/n32asm/internal/assembler/hw_gen.go` | n32asm | The memory map groups: section addresses and sizes |
| `tools/n32pack/internal/packer/hw_gen.go` | n32pack | The same groups, for the section bounds of the `RSCV` check |

The generated files are committed, so building the emulator does not need Go.
Never edit them by hand: change `sdk/n32hw.json`, then run the tool.

## Usage

```bash
cmake --build build --target vc_n32hwgen    # builds build/n32hwgen
build/n32hwgen -root .                      # rewrites the 4 files
build/n32hwgen -root . -check               # writes nothing, fails if a file differs
```

| Option | Default | Meaning |
|--------|---------|---------|
| `-root DIR` | `.` | Root of the repository: the paths above are relative to it |
| `-check` | off | Compare instead of write. Each file that differs is named on the error output, and the exit code is 1 |

The `ctest` case `hw_constants_up_to_date` runs `n32hwgen -check`, so a JSON change that was not regenerated fails the tests.

## The JSON file

```json
{
  "comment": "...",
  "groups": [
    {
      "title": "Memory map: zone addresses",
      "ref": "05 3.1, 3.2",
      "cxx": "u32",
      "go": true,
      "constants": [
        ["MMAP_VIDEO_RAM", "0x0040_0000", "layout in 05 3.4"]
      ]
    }
  ]
}
```

| Field | Meaning |
|-------|---------|
| `title`, `ref` | Written as a comment above the group in every file |
| `cxx` | C++ type of the group: `u32`, `size_t` or `int` |
| `go` | `true` writes the group into the two Go files too |
| `constants` | `[name, value, comment]` triples. The comment may be empty |

Rules, checked by the tool:

- A name is upper case: letters, digits and `_`, starting with a letter. A name is defined once in the whole file.
- A value is a decimal or `0x` hexadecimal number, with optional `_` between digits, and fits in 32 bits (31 bits for `int`). No expressions.
- An unknown field stops the tool.

The `_` separators are kept in Go, become `'` in C++ and are removed in assembly.

## Names

- Zones: `MMAP_<ZONE>` and `MMAP_<ZONE>_SIZE` (see [Memory map](../console/memory-map.md)).
- ROM RAM parts: `ROMRAM_<PART>`, Video RAM zones: `VRAM_<ZONE>`, each with its `_SIZE`.
- I/O: `IO_BASE`, `IO_SLOT_SIZE`, `IO_PAGE_SIZE`, `IO_SLOT_<DEVICE>`; device IDs `<DEVICE>_ID_VALUE`.
- Events: `HW_<EVENT>`.
- Device registers are **offsets in their device page**, not addresses. The address of page 0 of a device is `IO_BASE + IO_SLOT_<DEVICE> * IO_SLOT_SIZE`:

```asm
.include "n32hw.inc"

    li t0, IO_BASE + IO_SLOT_CARTRIDGE * IO_SLOT_SIZE
    lw a0, CART_STATUS(t0)
```

A device writes its registers into the JSON when it is built; a device that does not exist yet has no register names.

The video chip adds its register offsets (`VIDEO_CTRL`, `SPRITE_STATUS`, ...), the BG group layout (`BG_GROUP_BASE`, `BG_GROUP_SIZE` and the offsets `BG_CTRL` ... `BG_CENTER` inside a group), the register bits (`VIDEO_CTRL_*`, `TEXT_CTRL_*`, `BG_CTRL_*`, ...), the mode sizes `VIDEO_MODE<n>_W` / `_H`, `SPRITE_BUDGET`, the blending modes `BLEND_*` and the memory formats `MAP_*`, `OAM_*` and `TEXT_CELL_*` (a `_SHIFT` gives the first bit of a field, a `_MASK` its width). See [Video chip](../console/video.md).

## Include guard

`n32hw.inc` starts with `.ifndef N32HW_INC` / `.define N32HW_INC` and ends with `.endif`.
A program may include it more than once (for example directly and through an SDK file): the second include defines nothing.
The `ctest` case `hw_include_twice` assembles a file that includes it twice.

## See also

- [Memory map](../console/memory-map.md)
- [n32asm preprocessor](n32asm/preprocessor.md)
- [Building](../overview/building.md)
