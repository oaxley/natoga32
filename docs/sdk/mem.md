# SDK `mem.s` — memory and strings

This page describes `sdk/lib/mem.s` (prefixes `mem_` and `str_`, spec 16 3.12).

## Overview

`mem.s` copies, moves, fills and compares memory, and works on zero-terminated strings.
Every routine changes only `a0`-`a7`, `t0`-`t6` and `ra`, and uses no stack.
Every routine runs to its end without giving the CPU away, except `mem_dma_copy`.
`mem.s` includes `debug.s` itself.

## Memory routines

| Routine | Result | Changes | Gives the CPU away |
|---------|--------|---------|--------------------|
| `mem_copy(dst, src, n)` | `a0` = `dst` | `t0`, `t1`, `a1`, `a2` | no |
| `mem_move(dst, src, n)` | `a0` = `dst` | `t0`, `t1`, `a1`, `a2` | no |
| `mem_set(dst, byte, n)` | `a0` = `dst` | `t0`, `t1`, `a1`, `a2` | no |
| `mem_cmp(a, b, n)` | `a0` = 0 when equal, else `a[i] - b[i]` | `t0`, `t1`, `a1`, `a2` | no |
| `mem_dma_copy(dst, src, n)` | `a0` = `dst` | `t0`-`t2` | **yes** |

Arguments are in `a0`, `a1`, `a2`, in the order shown.

### `mem_copy`

Copies `n` bytes from `src` to `dst`. The ranges must not overlap: use `mem_move` when they may.
It copies words while `dst` and `src` are both 4-aligned and 4 bytes or more are left, then bytes.
When either pointer is misaligned, it copies byte by byte (a misaligned word access faults).

### `mem_move`

Copies `n` bytes from `src` to `dst`. The ranges may overlap.
When `dst` ≤ `src` it copies forward, as `mem_copy`. Otherwise it copies backward from the end: with both pointers 4-aligned, the `n mod 4` last bytes first, then words; else byte by byte.

### `mem_set`

Fills `n` bytes at `dst` with the low byte of `a1`.
It writes words while `dst` is 4-aligned and 4 bytes or more are left, then bytes.

### `mem_cmp`

Compares `n` bytes. Returns 0 when they are equal, else `a[i] - b[i]` at the first difference, as unsigned bytes: the result is < 0 or > 0.

### `mem_dma_copy`

Copies `n` bytes with DMA channel 3 (memory to memory), like `memmove`: the ranges may overlap. See [DMA](../console/dma.md).

- It is the only `mem` routine that gives the CPU away. It sleeps on `HW_DMA3` while the channel is busy (the channel is shared with `oam_flush`, other threads and the ROM), then until its own copy ends.
- `n` = 0 returns at once.
- When the DMA refuses the start, it calls `dbg_fail("mem_dma_copy: refused")` and does not return. This check stays with `SDK_NDEBUG`.

The DMA checks the rights of the mode that starts the copy. A game runs in U mode, where:

- `.text` and `.rodata` are sources only, never a destination;
- the only stack allowed is the stack of the thread that starts the copy;
- the ROM is never a source or a destination;
- the cartridge zones, the I/O region, the stack guards and the unmapped gaps are never allowed.

One refused byte refuses the whole copy.

## String routines

| Routine | Result | Changes | Gives the CPU away |
|---------|--------|---------|--------------------|
| `str_len(s)` | `a0` = number of bytes before the 0 | `t0`, `t1` | no |
| `str_cmp(a, b)` | `a0` = 0 when equal, else `a[i] - b[i]` | `t0`, `t1`, `a1` | no |
| `str_copy(dst, src, max)` | `a0` = length of `src` | `t0`-`t2`, `a2` | no |
| `str_chr(s, c)` | `a0` = address of the first `c` in `s`, or 0 | `t0`, `a1` | no |

- `str_cmp` compares unsigned bytes: the result is < 0 or > 0 at the first difference.
- `str_copy` copies at most `max - 1` bytes and always ends `dst` with a 0. `max` = 0 writes nothing. The result is the full length of `src`, so a result ≥ `max` means the copy was cut.
- `str_chr` uses only the low byte of `a1`. **`str_chr(s, 0)` returns the address of the terminating 0**, as in C.

## See also

- [SDK](README.md)
- [debug](debug.md)
- [DMA](../console/dma.md)
