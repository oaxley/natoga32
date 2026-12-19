# SDK `fmt.s` — number formatting

`sdk/lib/fmt.s` (prefix `fmt_`, spec 16 3.13). Each routine writes text ending in a 0 and returns its length,
without that 0. None of them gives the CPU away. They change only a0–a7, t0–t6 and ra, and use at most
32 bytes of stack.

| Routine | Result | `buf` size |
|---|---|---|
| `fmt_udec(v, buf)` | `v` as unsigned decimal, 1–10 digits | 11 bytes |
| `fmt_dec(v, buf)` | `v` as signed decimal; a negative `v` gives `-` then `0 − v` as unsigned, so `INT_MIN` gives `-2147483648` | 12 bytes |
| `fmt_hex(v, buf, digits)` | `v` as upper-case hex, no `0x` | 9 bytes |

`fmt_hex` widths:

- `digits` = 0: as many digits as needed, at least 1 (`0` → `"0"`).
- `digits` 1–8: exactly that many digits, padded with leading `0`s.
- `digits` above 8: treated as 8.
- **When `v` has more digits than `digits`, only the low digits are written.** This works like `%0*X` on
  `v` masked to `digits` nibbles: `fmt_hex(0x1A2B, buf, 2)` gives `"2B"`. Spec 3.13 only says "1–8 upper-case
  hex digits"; keeping the low digits was decided in the SDK plan.
