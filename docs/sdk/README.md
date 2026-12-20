# SDK

This page describes the NATOGA32 SDK: what it is, how to build a game with it, its files, its rules and its debug switch.

## Overview

The SDK is an assembly library for NATOGA32 games, assembled with [n32asm](../tools/n32asm/README.md).
It lives in `sdk/` and is used from the repository: there is no install step and no prebuilt library.
A game includes the SDK source files it needs, and only those are assembled into the game.

| Directory | Content |
|-----------|---------|
| `sdk/include/` | `n32hw.inc`, `n32sys.inc`, `n32sdk.inc`: constants, error codes and macros, no code |
| `sdk/lib/` | The routines, one `.s` file per area |
| `sdk/assets/` | Optional assets: the 8 x 8 text font and its palette |
| `sdk/tools/` | `make_font.py`, which builds the font assets; `make_sin.py`, which writes the sine table `sdk/lib/fx_sin.inc` |

## Building with the SDK

1. Include `n32sdk.inc` at the top of the game's main file. A macro must be defined before its first use; an `.equ` may be used earlier.
2. Put any switch, such as `.define SDK_NDEBUG`, before that include.
3. Include the `sdk/lib/*.s` files the game needs at the end, after the game's own code.

```asm
.include "n32sdk.inc"

.text
main:
    ; game code
    ...

.include "text.s"
.include "mem.s"
```

Build with both include directories:

```sh
n32asm game.s -I sdk/include -I sdk/lib -o game.rscv
```

Every SDK file has an include guard and includes the files it needs itself (`text.s` includes `fmt.s`, `mem.s` and `thread.s` include `debug.s`).
So a game can include any file, in any order, any number of times.

## Files

| File | Prefixes | Content | Page |
|------|----------|---------|------|
| `include/n32hw.inc` | hardware names | Hardware constants, generated from `sdk/n32hw.json` (do not edit) | [n32hwgen](../tools/n32hwgen.md) |
| `include/n32sys.inc` | `SYS_`, `LD_ERR_`, `MC_ERR_`, `MC_INFO_`, `MC_ENTRY_`, `MC_FLAG_` | Syscall numbers and their error codes | [Boot ROM syscalls](../rom/syscalls.md) |
| `include/n32sdk.inc` | `SDK_`, `ASSET_`, `TIME_`, `dbg_assert`, `fx_`, `time_read`, `thr_` | SDK error codes, asset type words, time constant, `dbg_assert*`, `fx_*`, `time_read` and `thr_*` macros | This page, [debug](debug.md), [fixed](fixed.md), [threads](threads.md) |
| `lib/debug.s` | `dbg_`, `DBG_` | `dbg_fail` | [debug](debug.md) |
| `lib/mem.s` | `mem_`, `str_` | Memory copy, move, fill, compare, DMA copy; strings | [mem](mem.md) |
| `lib/fmt.s` | `fmt_` | Numbers as decimal or hex text | [fmt](fmt.md) |
| `lib/text.s` | `txt_`, `TXT_` | Text terminal on the text layer | [text](text.md) |
| `lib/heap.s`, `arena.s`, `pool.s` | `heap_`, `arena_`, `pool_`, `HEAP_`, `ARENA_`, `POOL_` | Memory allocators | coming |
| `lib/asset.s` | `asset_` | Cartridge asset loads | [asset](asset.md) |
| `lib/oam.s` | `oam_` | Sprite table | [oam](oam.md) |
| `lib/input.s` | `in_`, `IN_` | Buttons and keys with edges | [input](input.md) |
| `lib/time.s`, `thread.s` | `time_`, `thr_` | Time and threads, mutex | [threads](threads.md) |
| `lib/fixed.s`, `fx_sin.inc` | `fx_` | Fixed-point maths; the sine table (generated) | [fixed](fixed.md) |
| `lib/rand.s` | `rand_` | Random numbers | [rand](rand.md) |

`n32sdk.inc` also reserves the macro names `sys_`, `mc_` and `heap_init_default` for the files marked "coming".

The [demos](../../demos/README.md) use the SDK: `text` (text terminal, font loaded from the cartridge) and `pad` (input, sprite table, fixed point, random numbers, threads).

## Name rules

- Every prefix of the table, in lower and upper case, is reserved: a game must not define a name that starts with one.
- Public routines and data: `<prefix><name>`, for example `mem_copy`.
- Internal labels: `<prefix>_<name>`, with a double underscore, for example `mem__copy_words`. A game must not use them.
- Labels inside a macro use `\@`, a number unique to each expansion, for example `dbg__ok\@`. See [Unique labels](../tools/n32asm/preprocessor.md#unique-labels-).
- Constants are upper case.

## Calling convention

The SDK uses the standard RISC-V ILP32 convention:

- Arguments in `a0`-`a7`, result in `a0`. A 64-bit result is in `a0` (low) and `a1` (high).
- A routine may change `ra`, `t0`-`t6` and `a0`-`a7`. It keeps `s0`-`s11`, `sp`, `gp` and `tp`.
- `sp` is 16-byte aligned at each call. A routine uses at most 256 bytes of stack (thread stacks are 64 KiB).
- The SDK never uses `gp`. `tp` belongs to the game: the SDK reserves no part of the `tp` block.
- Each routine page says which registers the routine changes. A macro says it in its comment.

### Giving the CPU away

Threads are cooperative: code that does not run `yield.t`, `sleep.t` or `ecall` cannot be interrupted by another thread.
The shared SDK state (text terminal, input and random state, and later heap) needs no lock, because the routines that touch it never give the CPU away.

Only these routines give the CPU away: `mem_dma_copy`, `asset_start`, `asset_wait`, `asset_load*`, `oam_flush`, `oam_flush_wait`, `thr_yield`, `thr_sleep`, `thr_wait`, `thr_wait_frame`, `thr_wait_frames`, `thr_lock`, and, in the files marked "coming", every syscall macro.
Every other SDK routine runs to its end without a thread switch.

## Errors

A routine that can fail returns a negative `a0`, or 0 when it returns a pointer.

| Codes | Meaning |
|-------|---------|
| -1 to -15 | Syscall codes `LD_ERR_*` and `MC_ERR_*`, passed through |
| -17 to -26 | `ASSET_ERR_DMA_BASE` (-16) minus the DMA error code 1-10 of a refused start, see [DMA](../console/dma.md) |
| -32 | `SDK_ERR_ARG`: bad argument |
| -33 | `SDK_ERR_ASSET`: no valid cartridge, id too large, or not an asset |
| below -33 | Later `SDK_ERR_*` codes, growing downward |

A programming error (a broken assert, a refused `mem_dma_copy`) does not return a code: it calls `dbg_fail`, see [debug](debug.md).

## Debug checks: `SDK_NDEBUG`

The `dbg_assert*` macros produce checks that call `dbg_fail`.
To remove them, for example in a release build, define `SDK_NDEBUG` before the include of `n32sdk.inc`:

```asm
.define SDK_NDEBUG
.include "n32sdk.inc"
```

With `SDK_NDEBUG`, the macros produce no code.

The switch is for the whole file. The macros check `SDK_NDEBUG` in their body, and n32asm expands macros after it has seen every `.define` of the file.
So a `.define SDK_NDEBUG` placed later in the file also removes the checks used before it: it cannot switch checks off for only part of a file.

## Pages

| Page | Content |
|------|---------|
| [debug](debug.md) | `dbg_fail` and the `dbg_assert*` macros |
| [mem](mem.md) | `mem_*` and `str_*` |
| [fmt](fmt.md) | `fmt_udec`, `fmt_dec`, `fmt_hex` |
| [text](text.md) | The text terminal `txt_*` and the optional font |
| [fixed](fixed.md) | Fixed-point maths `fx_*` and the sine table |
| [rand](rand.md) | Random numbers `rand_*` |
| [threads](threads.md) | Time `time_*`, threads `thr_*` and the mutex |
| [oam](oam.md) | The shadow sprite table `oam_*` |
| [asset](asset.md) | Cartridge assets `asset_*` and the `ASSET_TYPE_*` words |
