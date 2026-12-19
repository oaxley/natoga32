# SDK `debug.s` — asserts and `dbg_fail`

This page describes `sdk/lib/debug.s` (prefix `dbg_`, spec 16 3.15) and the `dbg_assert*` macros of `sdk/include/n32sdk.inc`.

## Overview

A programming error in a game or in the SDK stops at `dbg_fail`, with a message for the debugger.
The `dbg_assert*` macros check a condition and call `dbg_fail` when it is false.
A game that uses the macros, or `mem.s`, must include `debug.s` (`mem.s` includes it itself).

## `dbg_fail`

| Routine | Arguments | Result | Changes | Gives the CPU away |
|---------|-----------|--------|---------|--------------------|
| `dbg_fail(msg)` | `a0` = address of a zero-terminated message | Never returns | nothing | no |

- `dbg_fail` is a single `ebreak`, for the debugger to show the message at `a0`.
- `ra` stays the caller's, as `call` set it, so the debugger shows where the failure came from.
- If a debugger resumes, it breaks again.

## Assert macros

| Macro | Fails when |
|-------|------------|
| `dbg_assert reg, msg` | `reg` = 0 |
| `dbg_assert_eq a, b, msg` | `a` ≠ `b` |
| `dbg_assert_ne a, b, msg` | `a` = `b` |
| `dbg_assert_ltu a, b, msg` | not `a` < `b` (unsigned) |

- `reg`, `a` and `b` are registers. `msg` is the label of a zero-terminated message.
- When the condition holds, the macro changes nothing.
- On failure, it sets `a0` = `msg` and calls `dbg_fail` (`ra` changes). It does not return.

```asm
.rodata
msg_null: .string "draw: null sprite"

.text
draw:
    dbg_assert a0, msg_null
    ...
```

## `SDK_NDEBUG`

With `.define SDK_NDEBUG` before the include of `n32sdk.inc`, the macros produce no code.

The switch is for the whole file: n32asm expands macros after it has seen every `.define` of the file, so a `.define SDK_NDEBUG` placed later in the file also removes the checks used before it.
It cannot switch checks off for only part of a file.

`SDK_NDEBUG` does not remove `dbg_fail` calls made by SDK routines, such as the refused-copy check of [`mem_dma_copy`](mem.md#mem_dma_copy).

## See also

- [SDK](README.md)
