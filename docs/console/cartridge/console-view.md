# Cartridge: console view

This page describes what a program sees of the cartridge: the Cartridge Header zone (CH), the registers, the status and error codes, the Cartridge Window zone (CW) and the faults.

The file itself is described in [File format](file-format.md).
The address of each zone is in the [memory map](../memory-map.md).
Nothing of the cartridge is copied into console memory: the device answers every access to CH, CW and its registers from the file.

## Cartridge Header zone (CH)

CH is `0x0022_0000` to `0x0022_FFFF` (64 KiB).

| Offset | Address | Size | Content |
|--------|---------|------|---------|
| `0x0000` | `0x0022_0000` | 16 | The file header |
| `0x0010` | `0x0022_0010` | 64 | The `IHDR` data |
| `0x0050` | `0x0022_0050` | 16 × count | The `INDX` data. The entry of asset `id` is at `0x0022_0050 + id × 16` |
| after `INDX` | | rest | Reads 0 |

- So the fields are at fixed addresses. For example, the RISC-V entry point is the `IHDR` field `+0x0C`, at `0x0022_001C`.
- The number of entries is in `CART_INDX_COUNT`. A game usually knows its assets from the `assets.inc` file of `n32pack`.
- With no cartridge, or an invalid one, CH reads 0.
- Loads of 1, 2 or 4 bytes, in M and in U. A store raises a store access fault (7), a fetch an instruction access fault (1).

## Registers

The registers are page 0 of the cartridge slot (5) of the I/O region, at `0x0800_A000`.
They are 32-bit words: use `lw` and `sw` only. Any other size, an offset that holds no register, and page 1 (`0x0800_B000`) raise an access fault (5 for a load, 7 for a store). They are the same in M and in U.

| Address | Name | Access | Per thread | Content |
|---------|------|--------|------------|---------|
| `0x0800_A000` | `CART_ID` | load | no | `0x0006_0100`: device code 6, version 1.0 |
| `0x0800_A004` | `CART_STATUS` | load | no | Bit 0 = present, bit 1 = valid, bits 8-15 = error code |
| `0x0800_A008` | `CART_ASSET` | load, store | yes | Bit 31 = an asset is selected, bits 0-11 = asset id, other bits 0 |
| `0x0800_A00C` | `CART_WINDOW_POS` | load, store | yes | Position of the window in the asset, in 4 KiB steps, bits 0-15 |
| `0x0800_A010` | `CART_INDX_COUNT` | load | no | Number of `INDX` entries, 0 with no valid cartridge |

A store to `CART_ID`, `CART_STATUS` or `CART_INDX_COUNT` raises a store access fault (7).

`CART_STATUS`, by case:

| Case | Value | Other registers |
|------|-------|-----------------|
| No cartridge | `0x0000_0000` | `CART_INDX_COUNT` = 0, CH reads 0 |
| Present, valid | `0x0000_0003` | `CART_INDX_COUNT` and CH are filled |
| Present, invalid | `0x0000_0001 \| (error << 8)` | `CART_INDX_COUNT` = 0, CH reads 0 |

### Asset selection

`CART_ASSET` and `CART_WINDOW_POS` belong to the running thread: each thread has its own, and a thread switch changes which values the registers show. Reset and `new.t` clear them (nothing selected, position 0).

A store to `CART_ASSET`:

| Value written | Result |
|---------------|--------|
| 0 | Nothing selected. Always accepted |
| bit 31 = 1, id < `CART_INDX_COUNT`, cartridge valid | The asset is selected and `CART_WINDOW_POS` becomes 0 |
| bit 31 = 1, no cartridge or an invalid one | Store access fault (7), nothing changes |
| bit 31 = 1, id ≥ `CART_INDX_COUNT` | Store access fault (7), nothing changes |
| bits 12-30 not 0, or bit 31 = 0 with an id | Store access fault (7), nothing changes |

A store to `CART_WINDOW_POS` with bits 16-31 not 0 raises a store access fault (7).
Any position is accepted, even past the end of the asset: the window loads then fault.

### Error codes

The error code is in bits 8-15 of `CART_STATUS`.
For example, a bad header CRC gives `0x0000_0301`.
The errors 1, 2, 3, 13 and 4 are checked in this order. Then the chunks are checked one by one, and the first bad chunk gives the code.

| Code | Name | Meaning |
|------|------|---------|
| 0 | None | No error |
| 1 | Bad magic | The file is shorter than 16 bytes, or the magic is wrong |
| 2 | Bad version | The format version is not `0x10` |
| 3 | Header CRC | The CRC of the header does not match |
| 13 | Bad flags | A reserved flag bit is set, or the mode is not valid |
| 4 | Bad size | The size in the header is not the file size, or it is over 256 MiB |
| 5 | Bad `IHDR` | `IHDR` is missing or not first, appears again later, its length is not 64, or a field is not valid |
| 6 | `IHDR` CRC | The CRC of `IHDR` does not match |
| 7 | Bad `INDX` | `INDX` is missing or not second, appears again later, or its length is not a multiple of 16 |
| 8 | `INDX` CRC | The CRC of `INDX` does not match |
| 9 | `INDX` too big | `INDX` has more than 4,091 entries |
| 10 | Bad `IEND` | `IEND` is missing, not last, not empty, or a chunk runs past the end of the file |
| 11 | Bad chunk | A chunk type is not valid, or it is a critical type that is not known |
| 12 | `INDX` mismatch | `INDX` does not match the chunks |

The code 13 is checked before the code 4, so the table is not sorted by code.
The fields of `IHDR` and the rules of the chunk names are in [File format](file-format.md).

## Cartridge Window zone (CW)

CW is `0x0023_0000` to `0x0026_FFFF` (256 KiB).
It shows 256 KiB of the asset selected by the running thread, from its position:

```
asset offset = CART_WINDOW_POS × 4096 + (address - 0x0023_0000)
file offset  = INDX[id].data_offset + asset offset
```

| Access | Result |
|--------|--------|
| Load, every byte inside the asset | The bytes of the asset, little-endian |
| Load with no asset selected | Load access fault (`mcause` 5) |
| Load with a byte at or past the end of the asset | Load access fault (5) |
| Store | Store access fault (7) |
| Instruction fetch | Instruction access fault (1) |

- `mtval` is the address of the access. The alignment is checked first (4 or 6).
- The rules are the same in M and in U.
- The window moves in 4 KiB steps, so a block of up to 252 KiB is visible in one go wherever it starts. 16 bits of position reach 256 MiB, the maximum size of a cartridge.
- A load never returns a byte of another asset.
- Code from the cartridge must be copied to `.text` before it runs.

The access fault table is in [Traps](../cpu/traps.md#access-faults), and the rights of each zone in [Memory map](../memory-map.md#access-rights).

## Example: reading an asset

The sample cartridge has one asset, `LEVEL1_TILES`.
`n32pack -inc assets.inc hello.json` generates the id:

```asm
# assets.inc (generated)
.equ ASSET_LEVEL1_TILES, 1
```

This program checks the status, reads the length of the asset in CH, selects the asset and reads its first words in the window.
It assembles with `n32asm cart_read.s -f rscv -o cart_read.rscv`.

```asm
.include "assets.inc"

.equ CART_STATUS,   0x0800A004
.equ CART_ASSET,    0x0800A008
.equ CART_INDX,     0x00220050
.equ CART_WINDOW,   0x00230000

.text
.global main
main:
    li   t0, CART_STATUS
    lw   t1, 0(t0)                  # CART_STATUS
    andi t1, t1, 2                  # bit 1: the cartridge is valid
    beqz t1, no_cart

    li   t0, CART_INDX
    li   t1, ASSET_LEVEL1_TILES
    slli t2, t1, 4                  # id * 16
    add  t0, t0, t2                 # INDX entry of the asset
    lw   t3, 12(t0)                 # data length

    li   t0, CART_ASSET
    li   t2, 0x80000000
    or   t1, t1, t2                 # bit 31: select
    sw   t1, 0(t0)                  # this thread only, position 0

    li   t2, CART_WINDOW
    lw   a0, 0(t2)                  # asset header: slot (u16) and format (u8)
    lw   a1, 4(t2)                  # asset header: count (u16)
    lw   a2, 8(t2)                  # first 4 bytes of the payload
done:
    j    done
no_cart:
    j    no_cart
```

Run as a test ROM (assembled with `-f rom`, with `.text` replaced by `.rom` and `.org 0x100`) with `hello.n32` inserted, the registers end with:

| Register | Value | Meaning |
|----------|-------|---------|
| `a0` | `0x0004_0000` | Slot 0, format 4, flags 0 |
| `a1` | `0x0000_0001` | Count 1 |
| `a2` | `0x4556_454C` | `"LEVE"`, the start of the asset file |

A copy loop would then read `t3` bytes from `CART_WINDOW`, and add 1 to `CART_WINDOW_POS` for each 4 KiB past the first 256 KiB.

## See also

- [Cartridge](README.md)
- [File format](file-format.md)
- [Insertion](insertion.md)
- [Memory map](../memory-map.md)
- [Traps](../cpu/traps.md)
