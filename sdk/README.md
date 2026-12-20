# NATOGA32 SDK

Assembly library for NATOGA32 games, assembled with `n32asm`. There is no install step: the SDK is used from the repository.

## Use

- Include `n32sdk.inc` at the top of the game's main file: a macro must be defined before its first use (an `.equ` may be used earlier).
- Include the `sdk/lib/*.s` files the game needs at the end, after its own code.
- A switch such as `.define SDK_NDEBUG` goes before the include of `n32sdk.inc`. (The `dbg_assert*` macros check `SDK_NDEBUG` in their body, but n32asm expands macros after it has seen every `.define` of the file, so a switch cannot be turned on for only part of a file.)
- Every SDK file has an include guard and includes what it needs itself: include any file, in any order, any number of times.

```asm
.include "n32sdk.inc"

.text
main:
    ; game code
    ...

.include "heap.s"
```

Build with both include directories:

```sh
n32asm game.s -I sdk/include -I sdk/lib -o game.rscv
```

## Files and reserved prefixes

| File | Prefixes |
| --- | --- |
| `include/n32hw.inc` | hardware names (generated, do not edit) |
| `include/n32sys.inc` | `SYS_`, `LD_ERR_`, `MC_ERR_`, `MC_INFO_`, `MC_ENTRY_`, `MC_FLAG_` |
| `include/n32sdk.inc` | `SDK_`, `ASSET_`, `TIME_`, macros `sys_`, `mc_`, `time_read`, `thr_`, `dbg_assert`, `heap_init_default`, `fx_` |
| `lib/debug.s` | `dbg_`, `DBG_` |
| `lib/mem.s` | `mem_`, `str_` |
| `lib/fmt.s` | `fmt_` |
| `lib/heap.s`, `arena.s`, `pool.s` | `heap_`, `arena_`, `pool_`, `HEAP_`, `ARENA_`, `POOL_` |
| `lib/asset.s` | `asset_` |
| `lib/oam.s` | `oam_` |
| `lib/text.s` | `txt_`, `TXT_` |
| `lib/input.s` | `in_`, `IN_` |
| `lib/time.s`, `thread.s` | `time_`, `thr_` |
| `lib/fixed.s` | `fx_` |
| `lib/rand.s` | `rand_` |

Every prefix, lower and upper case, is reserved: a game must not define names that start with one.

## Name rules

- Public routines and data: `<prefix><name>` (`heap_malloc`).
- Internal labels: `<prefix>_<name>`, with a double underscore (`heap__split`).
- Labels inside a macro use `\@`, a number unique to each expansion (`dbg__ok\@`).
- Constants are upper case.

## Calling convention

Standard RISC-V ILP32; see the header comment of `include/n32sdk.inc`.

## Examples

The cartridges in [`demos/`](../demos/README.md) are built on the SDK: `text` uses the text terminal and loads its font as cartridge assets, `pad` moves a sprite with pad 0 (`input.s`, `oam.s`, `fixed.s`, `rand.s`, `thread.s`, `asset.s`).

## Documentation

See [`docs/sdk/`](../docs/sdk/README.md): one page per library file, the calling convention, the errors and `SDK_NDEBUG`.
