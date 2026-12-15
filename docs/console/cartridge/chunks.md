# Cartridge chunks

This page gives the data layout of the chunks that carry the game: `RSCV` (RISC-V code and data), the asset chunks, `MPUC` (MPU programs), `CODE` (code modules), `MCRD` (memory card read list), and `dSYM` (debug symbols).

The file header, the chunk layout, `IHDR`, `INDX` and `IEND` are in [File format](file-format.md).
All values are little-endian.

## Who checks what

The cartridge device checks the chain of chunks, not their content (see [Insertion](insertion.md#what-the-device-checks)).
The content of `RSCV`, `MPUC`, `CODE`, `MCRD` and `dSYM` is checked by `n32pack` when it packs the cartridge.
The device never looks at it, and a bad `RSCV`, `MPUC`, `CODE` or `MCRD` is not an error of the device.

## RSCV

`RSCV` holds the code and the data of the game for the RISC-V CPU.
Its data is a list of **sections**, one after the other.
Each section has a 12-byte header, followed by its bytes.

| Offset | Size | Field |
|--------|------|-------|
| `+0x00` | 1 | Section kind, see below |
| `+0x01` | 1 | Flags (reserved, 0) |
| `+0x02` | 2 | Reserved (0) |
| `+0x04` | 4 | Load address |
| `+0x08` | 4 | Size in bytes |
| `+0x0C` | size | Data, padded with zeros to a multiple of 4. No data for `.bss` |

The section kinds:

| Kind | Section | Load region | Data in the file |
|------|---------|-------------|------------------|
| `0x01` | `.text` | `0x01A0_0000` to `0x01FF_FFFF` | Yes |
| `0x02` | `.data` | `0x0140_0000` to `0x019F_FFFF` | Yes |
| `0x03` | `.rodata` | `0x0120_0000` to `0x013F_FFFF` | Yes |
| `0x04` | `.bss` | `0x0100_0000` to `0x011F_FFFF` | No: only the size, to be zero-filled at load |

The regions are the code and data zones of the [memory map](../memory-map.md).

The rules, checked by `n32pack`:

- Any other kind is refused.
- The flags and the reserved bytes must be 0.
- A section must fit in its region: its load address and its end are inside it.
- Sections must not overlap. A section of size 0 overlaps nothing.
- There must be a `.text` section.
- The sections must fill the chunk exactly.

A kind can appear more than once, for example two `.data` sections at two addresses.
There is no relocation: `n32asm` writes the final addresses.
`n32asm` writes the non-empty sections in this order: `.text`, `.data`, `.rodata`, `.bss`.

The RISC-V entry point is in the [IHDR](file-format.md#ihdr), not in `RSCV`.

Example, the `RSCV` data of the sample cartridge (the sample has 12 bytes of code):

| Section | Header | Data |
|---------|--------|------|
| `.text` | `01 00 0000`, `0x01A0_0000`, `0x0000_000C` | 12 bytes of code |
| `.data` | `02 00 0000`, `0x0140_0000`, `0x0000_0004` | 4 bytes |
| `.rodata` | `03 00 0000`, `0x0120_0000`, `0x0000_0004` | 4 bytes |
| `.bss` | `04 00 0000`, `0x0100_0000`, `0x0000_0010` | none |

The boot ROM checks these sections and copies them at boot, before the game starts. `.bss` is not copied: the reset has already cleared it. See [Boot ROM: game program](../../rom/README.md#game-program).

## Asset chunks

The asset chunks are `TILS`, `TMAP`, `TPAL`, `TMAT`, `SPRS`, `SOAM`, `SPAL`, `SMAT`, `FNTS`, `FPAL`, `ATRK`, `AIFM`, `APCM`, `MPUC` and `CODE`.
`n32pack` accepts these 15 types in a manifest.
Each one starts with the same 8-byte header, followed by the payload:

| Offset | Size | Field |
|--------|------|-------|
| `+0x00` | 2 | Slot, from the manifest |
| `+0x02` | 1 | Format, from the manifest |
| `+0x03` | 1 | Flags (reserved, 0) |
| `+0x04` | 2 | Count, from the manifest |
| `+0x06` | 2 | Reserved (0) |
| `+0x08` | | Payload: the content of the asset file, copied as it is |

The slot, the format and the count are numbers that `n32pack` copies from the manifest.
Their meaning, the payload format and the destination of an asset are reserved: nothing in the console uses them.
The exceptions are `MPUC`, `CODE` and the audio assets: their payloads are defined below.

Example, the asset chunk `TILS` of the sample cartridge: the header is `00 00 04 00 01 00 00 00` (slot 0, format 4, count 1), then the bytes of the asset file.

## MPUC

`MPUC` is an asset chunk that holds an [MPU](../mpu/README.md) program, written by [n32mpu](../../tools/n32mpu/README.md).
A cartridge can hold any number of them, anywhere among the assets. The game tells them apart by their asset id, `ASSET_<NAME>` in `assets.inc`.

- The 8-byte asset header has slot, format, flags and count at 0.
- The payload is a list of sections in the `RSCV` layout above: a 12-byte header, then the data padded to 4 bytes.
- The load address of a section is its DMA channel 2 device offset: copy the section data there with channel 2, memory to MPU.

| Kind | Memory | Load region | Word |
|------|--------|-------------|------|
| `0x01` | P (program) | `0x0_0000` to `0x0_7FFF` | 8 bytes, one instruction |
| `0x02` | X (data) | `0x1_0000` to `0x1_FFFF` | 4 bytes |
| `0x03` | Y (data) | `0x2_0000` to `0x2_FFFF` | 4 bytes |

The rules, checked by `n32pack`:

- Any other kind is refused. There is no `.bss` kind: the game clears what it needs.
- The flags and the reserved bytes must be 0.
- Each section is whole words, and lies inside its memory.
- Two sections of the same memory must not overlap.
- The sections must fill the payload exactly. A payload with no section is allowed.

The boot flag (`"boot": true` in the manifest) marks a program for the boot loader. The boot ROM checks every `MPUC` with the boot flag and copies it to the MPU memories before the game starts, see [Boot ROM: boot MPU programs](../../rom/README.md#boot-mpu-programs).
A game loads any other `MPUC` with the [`load_mpuc`](../../rom/syscalls.md#load_mpuc-0x011) syscall. The boot ROM checks the same rules, with two exceptions, which only `n32pack` checks:

- the overlap rule;
- the whole-words rule: the ROM accepts any section size, copies that many bytes, and skips the padding to the next multiple of 4.
The MPU is never started by a load: the game starts the routine it needs, see [MPU: CPU interface](../mpu/cpu-interface.md).

Example, the payload of `tools/n32mpu/testdata/dot.s`:

| Section | Header | Data |
|---------|--------|------|
| P | `01 00 0000`, `0x0000_0000`, `0x0000_0048` | 9 instructions, 72 bytes |
| X | `02 00 0000`, `0x0001_0040`, `0x0000_0010` | 4 floats, at word 16 |
| Y | `03 00 0000`, `0x0002_0000`, `0x0000_0010` | 4 floats |

## CODE

`CODE` is an asset chunk that holds a code module, written by `n32asm -f rscv --sections`. A game loads it with the [`load_module`](../../rom/syscalls.md#load_module-0x010) syscall, see [Writing a code module](../../rom/modules.md).

- The 8-byte asset header has slot, format, flags and count at 0.
- The payload is a list of sections in the `RSCV` layout above, kinds `0x01` to `0x04`, each inside the window of its kind.
- Unlike `RSCV`, `.text` is not required: a module may hold only data.
- A `.bss` section has no data: `load_module` writes zeros there.

`n32pack` also checks the sections against the manifest `overlay`, see [n32pack manifest: Overlay](../../tools/n32pack/manifest.md#overlay).
The boot ROM checks the windows, the kinds, the flags, the reserved bytes and the size again, and also that a `.bss` start is a multiple of 4. It does not check overlaps.

## Audio assets

The payload of an audio asset is data for the [audio chip](../audio.md), in the format the chip reads.
The game copies it into Audio RAM without the 8-byte asset header: DMA channel 0 with `DMA_SRC_OFFSET` = 8.

| Type | Payload | Made by `n32pack` from |
|------|---------|------------------------|
| `ATRK` | A track, `N32T`: see [Tracks](../audio.md#tracks) | A `.mod` file (converted), or an `N32T` file copied as it is |
| `AIFM` | An FM patch, `N32F`, with its macros: see [FM patches](../audio.md#fm-patches) | An `N32F` file, checked, then copied as it is |
| `APCM` | A sample, `N32S`, with its macros: see [Samples](../audio.md#samples) | A mono 8 or 16-bit `.wav` file (converted), or an `N32S` file copied as it is |

The slot, format and count of the asset header are free for the game. The chip checks the data when a track plays or a note starts, see [Audio: errors](../audio.md#errors).

## MCRD

`MCRD` lists the games whose memory card files this game may read (a sequel reading the saves of the first game, for example).
It is a critical chunk, 0 or 1 per cartridge, listed in `INDX` like any chunk, with flags 0.
It has no asset header: the data starts at offset 0 of the chunk.

| Offset | Size | Field |
|--------|------|-------|
| `+0x00` | 8 × n | n game IDs, 1 to 16, each a little-endian `u64` |

- The game's own ID is in the [IHDR](file-format.md#ihdr) at `+0x38`.
- `n32pack` writes it from the `memcard_read` field of the [manifest](../../tools/n32pack/manifest.md#memory-card-fields), after the assets and before `dSYM`. It refuses an ID of 0, a duplicate, the game's own ID, more than 16 IDs, and a list without a `game_id`. An empty list gives no chunk.
- The cartridge device accepts `MCRD` and does not check its content. The boot ROM reads it before the game starts: a length that is not a multiple of 8, or more than 16 entries, gives an empty list.

See [Memory card](../memory-card/README.md).

## dSYM

`dSYM` holds the labels of the program and their addresses.
It is an ancillary chunk: the console never reads it, and a loader can skip it.
`n32asm --sym FILE` writes it, and `n32pack` takes it from the `dsym` field of the manifest.
`n32pack` uses it to find the entry point when the manifest names a label.

The data is a count followed by the entries:

| Offset | Size | Field |
|--------|------|-------|
| `+0x00` | 4 | Number of entries |
| `+0x04` | | The entries, one after the other |

Each entry:

| Offset | Size | Field |
|--------|------|-------|
| `+0x00` | 4 | Address of the label |
| `+0x04` | 1 | Section kind, 1 to 4, the same values as in `RSCV` |
| `+0x05` | 1 | Flags: bit 0 = global. Other bits are 0 |
| `+0x06` | 2 | Length of the name, 1 to 65535 |
| `+0x08` | n | Name in UTF-8, then zero bytes up to a multiple of 4 |

- `n32asm` sets the global bit only when the `.global` line comes after the label. A `.global` line before the label is lost: the bit stays 0 (an `n32asm` bug).
- `n32asm` writes the labels of `.text`, `.data`, `.rodata` and `.bss`, sorted by address, then by name.
- `n32pack` refuses an empty name, a kind outside 1 to 4, a duplicate name, and extra bytes after the last entry.

Example, the last entry of the sample cartridge: address `0x01A0_0008`, kind 1, flags 0, name length 4, name `loop`.

## See also

- [Cartridge](README.md)
- [File format](file-format.md)
- [Console view](console-view.md)
- [Insertion](insertion.md)
- [n32asm output formats](../../tools/n32asm/output-formats.md)
- [n32pack](../../tools/n32pack/README.md)
- [n32mpu](../../tools/n32mpu/README.md)
- [MPU](../mpu/README.md)
- [Audio](../audio.md)
- [Memory map](../memory-map.md)
