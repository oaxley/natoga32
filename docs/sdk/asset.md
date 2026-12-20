# SDK `asset.s` — cartridge assets

This page describes `sdk/lib/asset.s` (prefix `asset_`, spec 16 3.8) and the `ASSET_TYPE_*` constants of `n32sdk.inc`.

## Overview

A cartridge holds the game program and its assets as chunks, listed in an index, see [Cartridge](../console/cartridge/README.md).
`asset.s` reads that index and copies assets to RAM or VRAM with DMA channel 0.

- Asset ids come from the `assets.inc` file that `n32pack -inc` writes (`ASSET_<name>`), see [n32pack manifest](../tools/n32pack/manifest.md).
- `asset_start`, `asset_wait` and `asset_load` copy any part of a chunk: offset and length count in the chunk data, as DMA channel 0 does.
- The helpers copy the payload of an asset: its data after the 8-byte asset header, which is never copied (see [Chunks](../console/cartridge/chunks.md)).

Every routine changes only `a0`-`a7`, `t0`-`t6` and `ra`, and uses no stack.
`asset_count`, `asset_type` and `asset_size` run to their end without giving the CPU away.
Every other routine sleeps on `HW_DMA0` while channel 0 is busy: it gives the CPU away.
`asset.s` includes `n32sdk.inc` itself.

## Routines

| Routine | Result | Changes | Gives the CPU away |
|---------|--------|---------|--------------------|
| `asset_count()` | number of assets | `a0`, `t0` | no |
| `asset_type(id)` | chunk type, or `SDK_ERR_ASSET` | `a0`, `t0`, `t1` | no |
| `asset_size(id)` | chunk data length, or `SDK_ERR_ASSET` | `a0`, `t0`, `t1` | no |
| `asset_start(id, offset, length, dst)` | 0 or a DMA error | `a0`, `t0`-`t2` | **yes** |
| `asset_wait()` | — | `t0`-`t2` | **yes** |
| `asset_load(id, offset, length, dst)` | 0 or a DMA error | `a0`, `t0`-`t3` | **yes** |
| `asset_load_payload(id, dst)` | 0 or an error | `a0`-`a3`, `t0`-`t3`, `t5` | **yes** |
| `asset_load_tiles(id, sheet, tile)` | 0 or an error | `a0`-`a3`, `t0`-`t3`, `t5` | **yes** |
| `asset_load_sprites(id, block)` | 0 or an error | `a0`-`a3`, `t0`-`t3`, `t5` | **yes** |
| `asset_load_font(id, font)` | 0 or an error | `a0`-`a3`, `t0`-`t3`, `t5` | **yes** |

Arguments are in `a0`-`a3`, in the order shown.
`asset_load_mpuc` (spec 3.8) is not here yet: it calls the boot ROM with `sys_load_mpuc`, and comes in SDK branch 3 with the syscall macros.

## Errors

| Value | Name | Meaning |
|-------|------|---------|
| −17 | `ASSET_ERR_DMA_BASE − DMA_ERR_BUSY` | Channel busy (not seen: the start waits first) |
| −18 | `ASSET_ERR_DMA_BASE − DMA_ERR_ZERO_LEN` | `length` is 0 |
| −19 | `ASSET_ERR_DMA_BASE − DMA_ERR_SRC` | Source range refused |
| −20 | `ASSET_ERR_DMA_BASE − DMA_ERR_DST` | `dst` is not memory the thread may write |
| −21 | `ASSET_ERR_DMA_BASE − DMA_ERR_ASSET` | No valid cartridge, or `id` is not in the index |
| −22 | `ASSET_ERR_DMA_BASE − DMA_ERR_ASSET_END` | `offset + length` is past the end of the asset |
| −23 … −26 | `ASSET_ERR_DMA_BASE − 7` … `− 10` | Other DMA codes, see [DMA](../console/dma.md) |
| −32 | `SDK_ERR_ARG` | A helper: index out of range, or the payload passes the end of its VRAM zone |
| −33 | `SDK_ERR_ASSET` | No valid cartridge, `id` ≥ `asset_count()`, not an asset (`RSCV`, `dSYM`, `MCRD`), or shorter than its 8-byte header |

`ASSET_ERR_DMA_BASE` is −16: a refused start returns −16 minus the DMA error code.

## Asset types

`asset_type` returns the 4 bytes of the chunk type as a little-endian word.
`n32sdk.inc` has one constant per type: `ASSET_TYPE_TILS`, `TMAP`, `TPAL`, `TMAT`, `SPRS`, `SOAM`, `SPAL`, `SMAT`, `FNTS`, `FPAL`, `ATRK`, `AIFM`, `APCM`, `MPUC`, `CODE`, `RSCV`, `DSYM` (for `dSYM`) and `MCRD`.

```asm
    li a0, ASSET_LEVEL1_TILES
    call asset_type
    li t0, ASSET_TYPE_TILS
    bne a0, t0, not_tiles
```

## Index

### `asset_count`

The number of entries of the index (`CART_INDX_COUNT`). 0 with no valid cartridge.

### `asset_type` / `asset_size`

The chunk type, or the length of the chunk data, of asset `id`.
`id` is unsigned: `id` ≥ `asset_count()` (−1 too) gives `SDK_ERR_ASSET`, so does any id with no valid cartridge.

## Copies

### `asset_start`

Starts a copy of `length` bytes, from `offset` in the chunk data of asset `id`, to `dst`, with DMA channel 0, and returns without waiting for the end.

- While channel 0 is busy (another thread's copy, or an earlier `asset_start`), it sleeps on `HW_DMA0`, then checks again.
- It writes the channel registers, starts the copy, and reads the error code right after the start.
- It makes no check of its own: the DMA does (bad id −21, past the end −22, length 0 −18).
- The destination keeps its old content until the end of the copy: use it only after `asset_wait`.
- Cost: 4 + `length` / 4 cycles (rounded up) of DMA time.

### `asset_wait`

Sleeps on `HW_DMA0` until channel 0 is idle.
It may also wait for a later copy of another thread: longer, never wrong.

### `asset_load`

`asset_start`, then `asset_wait` when the start succeeded. 0 or the error of the start.

## Helpers

Each helper checks the asset, copies its payload (offset 8, length `asset_size − 8`) and waits for the end.

- Bad `id`, `RSCV`, `dSYM` or `MCRD` chunk (no asset header), or data shorter than 8 bytes: `SDK_ERR_ASSET`.
- Data of exactly 8 bytes: 0, nothing is copied.

### `asset_load_payload`

Copies the payload to `dst`: maps, palettes, audio, any payload.

### `asset_load_tiles`

Copies the payload into the BG tile array, from tile `sheet × 256 + tile` (128 bytes per tile, at `VRAM_BG_TILES + index × 128`).

### `asset_load_sprites`

Copies the payload into the sprite array, from block `block` (64 bytes per block, at `VRAM_SPRITES + block × 64`).

### `asset_load_font`

Copies the payload into font `font` of the fonts array (64 KiB per font, at `VRAM_FONTS + font × 65,536`).

### Zone checks

The VRAM zones touch each other, and the DMA only checks that VRAM is writable.
So the tile, sprite and font helpers return `SDK_ERR_ARG`, and write nothing, when:

- the tile index is ≥ 4,096, `block` ≥ 8,192, or `font` ≥ 4 (all unsigned);
- the payload would pass the end of `VRAM_BG_TILES`, `VRAM_SPRITES` or `VRAM_FONTS`.

For example, a 256-byte payload fits from tile 4,094, not from tile 4,095.

## See also

- [SDK](README.md)
- [text](text.md) (loading the SDK font)
- [Cartridge](../console/cartridge/README.md)
- [DMA](../console/dma.md)
- [Video](../console/video.md)
