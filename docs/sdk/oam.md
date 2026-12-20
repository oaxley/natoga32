# SDK `oam.s` — sprite table

This page describes `sdk/lib/oam.s` (prefix `oam_`, spec 16 3.9).

## Overview

The video chip reads the OAM (the sprite table in VRAM) only at vblank.
`oam.s` keeps a copy of it in RAM, `oam_shadow`, and copies it to the OAM in one block with DMA channel 3.

- The game changes sprites in `oam_shadow` with `oam_set`, `oam_move`, `oam_hide` and `oam_show`, at any time.
- Once a frame, it calls `oam_flush` to copy the shadow to the OAM.
- `oam_shadow` is in `.bss`: it starts at 0, and an entry of 0 is a disabled sprite.

Every routine changes only `a0`-`a7`, `t0`-`t6` and `ra`, and uses no stack.
Every routine runs to its end without giving the CPU away, except `oam_flush` and `oam_flush_wait`.
`oam.s` includes `debug.s` itself.

## Routines

| Routine | Result | Changes | Gives the CPU away |
|---------|--------|---------|--------------------|
| `oam_clear()` | — | `t0`, `t1` | no |
| `oam_set(index, x, y, lo, hi)` | — | `a0`-`a3`, `t0`, `t1` | no |
| `oam_move(index, x, y)` | — | `a0`-`a2`, `t0`-`t2` | no |
| `oam_hide(index)` | — | `a0`, `t0`-`t2` | no |
| `oam_show(index)` | — | `a0`, `t0`-`t2` | no |
| `oam_flush()` | — | `t0`-`t2` | **yes** |
| `oam_flush_wait()` | — | `t0`-`t2` | **yes** |

Arguments are in `a0`-`a4`, in the order shown.
On a bad index, a routine also changes `a0` and `ra` (it calls `dbg_fail`, which does not return).

## `oam_shadow`

2,048 entries of 8 bytes (16 KiB), 8-aligned, in the layout of the OAM: entry `n` is at `oam_shadow + n × 8`, low word first, then high word.
The game may also read and write it directly.

## Building an entry

An entry is 64 bits, see [Sprites](../console/video.md#sprites).
`oam_set` places X (bits 0-10) and Y (bits 11-20).
The game builds the other fields with the `OAM_*` constants of `n32hw.inc`: each field has a `_SHIFT` (its bit in the 64-bit entry) and a `_MASK` (its width).
`OAM_ENABLE` is bit 21 of the low word. The SDK has no helper for a whole entry.

- A field with a shift of 32 or more goes into the high word, shifted by `SHIFT - 32`.
- The palette (`OAM_PAL`, bits 30-34) crosses the two words: its 2 low bits go to bits 30-31 of the low word, the 3 others to bits 0-2 of the high word.

Example: an 8 × 8 sprite (shape 0, size 0), sprite palette 5, priority group 2, first block 10 of the sprite array (sprites are 8bpp: one 8 × 8 sprite is one block), at (40, −4) in entry 0:

```asm
.equ PAL, 5
    li a0, 0                                    ; entry
    li a1, 40                                   ; x
    li a2, -4                                   ; y
    li a3, OAM_ENABLE | (2 << OAM_PRIO_SHIFT) | ((PAL & 3) << OAM_PAL_SHIFT)
    li a4, (PAL >> 2) | (10 << (OAM_INDEX_SHIFT - 32))
    call oam_set
```

## Index

The index must be 0-2,047.
Outside it, the routines call `dbg_fail("oam: bad index")`.
With `SDK_NDEBUG` this check is gone and they use `index mod 2048`: 2,051 writes entry 3, −1 writes entry 2,047. They never write outside `oam_shadow`.

### `oam_clear`

Sets every entry to 0: every sprite is disabled.

### `oam_set`

Writes entry `index`: low word = `lo` with bits 0-20 replaced by `x` (11 bits) and `y` (10 bits), high word = `hi`.
`x` and `y` are signed: only their low 11 and 10 bits are kept, so −1 is stored as `0x7FF` and `0x3FF`.
Bits 0-20 of `lo` are ignored.

### `oam_move`

Rewrites bits 0-20 (X and Y) of entry `index`, as `oam_set` does. Every other bit, and the high word, are kept.
It is the most common change.

### `oam_hide` / `oam_show`

Clear / set `OAM_ENABLE` (bit 21) of entry `index`. Every other bit is kept, so `oam_show` brings the sprite back as it was.

### `oam_flush`

Copies `oam_shadow` to the OAM (`VRAM_OAM`, 16 KiB) with DMA channel 3. See [DMA](../console/dma.md).

- Channel 3 is shared with `mem_dma_copy`, other threads and the ROM. While it is busy, `oam_flush` sleeps on `HW_DMA3`.
- Then it starts the copy and returns at once, without waiting for its end.
- The DMA reads its source when it starts, so the game may change `oam_shadow` as soon as `oam_flush` returns: the change goes to the next flush.
- The OAM is written in one go at the end of the copy: the chip never sees a table half old, half new.
- The copy takes about 4,100 cycles (16 KiB at 4 bytes per cycle). A flush started less than about 4,100 cycles before the end of the frame shows one frame later.
- When the DMA refuses the start, it calls `dbg_fail("oam_flush: refused")` and does not return. This check stays with `SDK_NDEBUG`.

A usual frame: change the shadow, `oam_flush`, then `thr_wait_frame`.
Call `oam_flush` early in the frame's work, before the long jobs: a flush started too late, after most of the frame, shows the change one frame later.

### `oam_flush_wait`

Sleeps on `HW_DMA3` until channel 3 is idle: the copy of the last `oam_flush` has ended.
It also waits for a copy another thread started on channel 3.

## See also

- [SDK](README.md)
- [mem](mem.md) (`mem_dma_copy`, also on channel 3)
- [debug](debug.md)
- [threads](threads.md)
- [Video: sprites](../console/video.md#sprites)
- [DMA](../console/dma.md)
