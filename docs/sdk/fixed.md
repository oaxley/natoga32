# SDK `fixed.s` — fixed-point maths

This page describes `sdk/lib/fixed.s` (prefix `fx_`, spec 16 3.16) and the `fx_` macros of `n32sdk.inc`.

## Overview

A fixed-point number is a signed 32-bit integer (two's complement) with `f` fraction bits: its value is the integer divided by 2^f.
The chips use three formats:

| Format | `f` | 1.0 is | Used for |
|--------|-----|--------|----------|
| 16.16 | 16 | `0x10000` | Positions |
| 8.8 | 8 | `0x100` | Matrices with 8 fraction bits |
| 4.12 | 12 | `0x1000` | Matrices with 12 fraction bits, `fx_sin`, `fx_cos` |

Every routine changes only `a0`-`a7`, `t0`-`t6` and `ra`, uses no stack, and runs to its end without giving the CPU away.
`fixed.s` includes `n32sdk.inc` itself, and its sine table `fx_sin.inc` (2 KiB in `.rodata`).

Results that drop fraction bits are rounded down (floor), as the chips do: -1 x 1 in 16.16 gives -1 (`0xFFFFFFFF`), not 0.
Division rounds toward zero.

## Routines

| Routine | Arguments | Result | Changes |
|---------|-----------|--------|---------|
| `fx_mul(a, b, f)` | `a0` = a, `a1` = b, `a2` = f | `a0` = (a x b) >> f | `t0`, `a0`, `a2` |
| `fx_div(a, b, f)` | `a0` = a, `a1` = b, `a2` = f | `a0` = (a << f) / b | `t0`-`t4`, `a0`-`a2` |
| `fx_sin(angle)` | `a0` = angle | `a0` = sine in 4.12 | `t0`, `a0` |
| `fx_cos(angle)` | `a0` = angle | `a0` = cosine in 4.12 | `t0`, `a0` |
| `fx_isqrt(v)` | `a0` = v, unsigned | `a0` = floor of the square root | `t0`-`t2`, `a0` |

None gives the CPU away.

### `fx_mul`

Multiplies `a` by `b` on 64 bits (`mul` and `mulh`), then shifts the product right by `f`, arithmetically (floor).
The result is the low 32 bits of the shifted product. There is no saturation: a result that does not fit 32 bits wraps.
For example, `0x7FFF0000` x `0x20000` in 16.16 gives `0xFFFE0000`.

`f` is taken mod 32: `f` = 32 is `f` = 0, which gives the low word of the product (an integer multiply).

### `fx_div`

Divides `a << f` by `b` on 64 bits, rounded toward zero: `-7 / 2` gives -3.
RV32M has no 64-bit division, so the routine divides by shift and subtract (32 steps).
`f` is taken mod 32.

It saturates instead of wrapping:

- `b` = 0 gives `0x7FFFFFFF` when `a` >= 0 (so also for `a` = 0), and `0x80000000` when `a` < 0.
- A quotient that does not fit a signed 32-bit number gives `0x7FFFFFFF` when the true result is positive, `0x80000000` when it is negative.
  For example, `0x70000000 / 0x100` in 16.16 gives `0x7FFFFFFF`.
- `0x80000000 / 1` with `f` = 0 fits: it gives `0x80000000`.

### `fx_sin` and `fx_cos`

The angle is in 1/65,536 of a turn: `0x4000` is a quarter turn (90 degrees), `0x8000` a half turn.
Bits 16-31 are ignored, so angles wrap around: `0x14000` is the same as `0x4000`.

The result is in 4.12, from -4,096 (-1.0) to 4,096 (1.0).
`fx_sin` reads entry `(angle >> 6) & 1023` of a table of 1,024 values, without interpolation: the 6 low bits of the angle are not used.
`fx_cos(angle)` is `fx_sin(angle + 0x4000)`.

| Angle | `fx_sin` | `fx_cos` |
|-------|----------|----------|
| 0 | 0 | 4,096 |
| `0x4000` | 4,096 | 0 |
| `0x8000` | 0 | -4,096 |
| `0xC000` | -4,096 | 0 |

### `fx_isqrt`

Returns the largest `r` with `r x r` <= `v`, for an unsigned `v`.
`fx_isqrt(0xFFFFFFFF)` is 65,535; `fx_isqrt(0)` is 0.

## Macros

The macros are in `n32sdk.inc`. Their operands are registers, except the shift counts, which are numbers.

| Macro | Result | Changes |
|-------|--------|---------|
| `fx_mul16 rd, ra, rb` | `rd` = `fx_mul(ra, rb, 16)` | `rd`, `t0` |
| `fx_mul12 rd, ra, rb` | `rd` = `fx_mul(ra, rb, 12)` | `rd`, `t0` |
| `fx_mul8 rd, ra, rb` | `rd` = `fx_mul(ra, rb, 8)` | `rd`, `t0` |
| `fx_from_int rd, rs, f` | `rd` = `rs << f` (`slli`) | `rd` |
| `fx_to_int rd, rs, f` | `rd` = `rs >> f` (`srai`, floor) | `rd` |
| `fx_conv rd, rs, from, to` | `rs` with `from` fraction bits, as `to` fraction bits | `rd` |

- `fx_mul16`, `fx_mul12` and `fx_mul8` give the same result as `fx_mul`, inline (5 instructions).
  `rd`, `ra` and `rb` must not be `t0`: the result is wrong, and the assembler does not check it. `rd` may be `ra` or `rb`.
- `fx_to_int` rounds down: -1.5 in 16.16 (`-0x18000`) gives -2.
- `fx_conv` is a `slli` by `to - from` when `to` > `from`, a `srai` by `from - to` (floor) when `from` > `to`, and a `mv` when they are equal.
  For example, `fx_conv a1, a0, 16, 8` turns 16.16 into 8.8.

## Sine table

The table `fx__sin_table` is in `sdk/lib/fx_sin.inc` (1,024 `.half` values, 2 KiB).
Entry `i` is `floor(sin(2 pi i / 1024) x 4096 + 0.5)`.

The file is written by `sdk/tools/make_sin.py` and committed; do not edit it.
To write it again:

```sh
python3 sdk/tools/make_sin.py
```

`python3 sdk/tools/make_sin.py --check` compares the committed file with the script's output and exits with 1 when they differ.
The ctest entries `sdk_make_sin` (unit tests) and `sdk_make_sin_check` run both.

## See also

- [SDK](README.md)
- [rand](rand.md)
