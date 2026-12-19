# SDK `fmt.s` — number formatting

This page describes `sdk/lib/fmt.s` (prefix `fmt_`, spec 16 3.13).

## Overview

Each routine writes a number as text ending in a 0, and returns its length without that 0.
None of them gives the CPU away. They change only `a0`-`a7`, `t0`-`t6` and `ra`, and use at most 32 bytes of stack.

| Routine | Result | `buf` size | Changes |
|---------|--------|------------|---------|
| `fmt_udec(v, buf)` | `v` as unsigned decimal, 1-10 digits | 12 bytes | `t0`-`t2`, `a1` |
| `fmt_dec(v, buf)` | `v` as signed decimal; a negative `v` gives `-` then `0 - v` as unsigned, so `INT_MIN` gives `-2147483648` | 12 bytes | `t0`-`t2`, `a1`, `ra` |
| `fmt_hex(v, buf, digits)` | `v` as upper-case hex, no `0x` | 9 bytes | `t0`-`t3`, `a1`, `a2` |

Arguments are in `a0`, `a1`, `a2`, in the order shown. The result is the length in `a0`.
`fmt_udec` writes at most 11 bytes; spec 3.13 asks for a 12-byte `buf` for both decimal routines, so one size fits both.

## `fmt_hex` widths

- `digits` = 0: as many digits as needed, at least 1 (`0` → `"0"`).
- `digits` 1-8: exactly that many digits, padded with leading `0`s.
- `digits` above 8: treated as 8.
- **When `v` has more digits than `digits`, only the low digits are written.** This works like `%0*X` on `v` masked to `digits` nibbles: `fmt_hex(0x1A2B, buf, 2)` gives `"2B"`. Spec 3.13 only says "1-8 upper-case hex digits"; keeping the low digits was decided in the SDK plan.

## See also

- [SDK](README.md)
- [text](text.md): `txt_print_dec`, `txt_print_udec`, `txt_print_hex`
