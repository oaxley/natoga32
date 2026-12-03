# Cartridge

This page says what a NATOGA32 cartridge is, which rules its file follows, and how a game reads it while it runs.

## What a cartridge is

A cartridge is one `.n32` file.
It holds the RISC-V code of a game, plus asset chunks and optional debug symbols.

- `n32asm` assembles the code into an `RSCV` chunk (and a `dSYM` chunk for the symbols).
- `n32pack` puts these chunks and the asset files together into the `.n32` file.
- The host only inserts the file with [`vc_loadCartridgeFile`](../libvc-api.md#rom-and-cartridge-loading). It never parses it.
- The console checks the file at reset and shows it to the program. See [Insertion](insertion.md).

The format is made of chunks, like PNG.
A reader that finds an unknown optional chunk can skip it.

## General rules

| Rule | Value |
|------|-------|
| Byte order | Little-endian for every multi-byte value |
| CRC-32 | The PNG / zlib CRC-32: polynomial `0xEDB88320` (reflected), initial value `0xFFFF_FFFF`, final XOR `0xFFFF_FFFF`. `crc32("123456789")` is `0xCBF4_3926` |
| File layout | File header, then `IHDR`, `INDX`, other chunks, `IEND` |
| Alignment | Every chunk starts at a file offset that is a multiple of 4 |
| Maximum size | 256 MiB |

`IHDR` is always the first chunk, `INDX` the second and `IEND` the last.
The chunks between `INDX` and `IEND` can come in any order.

## How a game reads its cartridge

The game reads the cartridge through two read-only zones and a register page.
Nothing is copied into console memory: the device answers each load from the file.

1. It reads `CART_STATUS` (`0x0800_A004`) to know that a valid cartridge is present.
2. If needed, it finds an asset in the Cartridge Header zone (CH): the `INDX` entry of asset `id` is at `0x0022_0050 + id * 16`. The ids come from the `assets.inc` file that `n32pack` writes.
3. It selects the asset: it writes `0x8000_0000 | id` to `CART_ASSET` (`0x0800_A008`). The selection is private to each thread.
4. It reads the asset in the 256 KiB Cartridge Window zone (CW) at `0x0023_0000` and copies it where it is needed. `CART_WINDOW_POS` moves the window in the asset in 4 KiB steps.

A load past the end of the asset, or with no asset selected, raises a load access fault.
The step-by-step example is in [Console view](console-view.md#example-reading-an-asset).

The host does not use the window.
They read the file by absolute offset with [`vc_cartridgeRead8`](../libvc-api.md#rom-and-cartridge-loading).

## Not built

The boot ROM does not read the cartridge yet. A program copies an asset into memory with [DMA](../dma.md) channel 0.
Today a program reads the cartridge itself with the CPU.

## Pages

| Page | Content |
|------|---------|
| [File format](file-format.md) | File header, chunk layout, chunk names, `IHDR`, `INDX`, `IEND` |
| [Chunks](chunks.md) | `RSCV` sections, the asset chunk header, `dSYM` |
| [Console view](console-view.md) | CH, registers, status and error codes, CW, asset selection, example |
| [Insertion](insertion.md) | Insert and eject, what the device checks at reset |

## See also

- [Console](../README.md)
- [Memory map](../memory-map.md)
- [CSR registers](../cpu/csr.md)
- [libvc C API](../libvc-api.md)
- [n32pack](../../tools/n32pack/README.md)
- [n32asm output formats](../../tools/n32asm/output-formats.md)
