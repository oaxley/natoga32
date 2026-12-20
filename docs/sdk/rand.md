# SDK `rand.s` — random numbers

This page describes `sdk/lib/rand.s` (prefix `rand_`, spec 16 3.17).

## Overview

`rand.s` draws pseudo-random numbers with the generator **xoshiro128\*\*** by Blackman and Vigna: 4 words of state, 32-bit results, good quality for its cost.
A seed fills the state with **splitmix32**.

- A state is 16 bytes, 4-aligned: the words `s0`, `s1`, `s2`, `s3`.
- `rand_seed`, `rand_next` and `rand_range` use the default state `rand__state` (in `.bss`).
- `rand_seed_s`, `rand_next_s` and `rand_range_s` take a state, for a game that wants several streams (for example one for the level layout and one for the enemies).
- A state that is all zeros (zero `.bss`, never seeded) is seeded with 1 by the first `rand_next*` or `rand_range*`.
  So a game that never calls `rand_seed` gets the same numbers as with `rand_seed(1)`.

Every routine changes only `a0`-`a7`, `t0`-`t6` and `ra`, uses no stack, and runs to its end without giving the CPU away.
`rand.s` includes `n32sdk.inc` itself.

### Replays

The console is deterministic, and the time is derived from the cycle counter.
So the same seed gives the same numbers, even a seed taken from the time: a replay of the same inputs draws the same numbers.

## Routines

| Routine | Arguments | Result | Changes |
|---------|-----------|--------|---------|
| `rand_seed(seed)` | `a0` = seed | none | `t0`-`t5`, `a0`, `a1` |
| `rand_next()` | none | `a0` = 32 random bits | `t0`-`t6`, `a0`, `a1` |
| `rand_range(n)` | `a0` = n, unsigned | `a0` in `[0, n)` | `t0`-`t6`, `a0`, `a1`, `a3`-`a5`, `ra` |
| `rand_seed_s(state, seed)` | `a0` = state, `a1` = seed | none | `t0`-`t5`, `a1` |
| `rand_next_s(state)` | `a0` = state | `a0` = 32 random bits | `t0`-`t6`, `a0`, `a1` |
| `rand_range_s(state, n)` | `a0` = state, `a1` = n, unsigned | `a0` in `[0, n)` | `t0`-`t6`, `a0`, `a1`, `a3`-`a5`, `ra` |

None gives the CPU away.

### `rand_seed` and `rand_seed_s`

Fill the state with splitmix32: `z` = seed; 4 times: `z += 0x9E3779B9`; `w = (z ^ (z >> 16)) x 0x85EBCA6B`; `w = (w ^ (w >> 13)) x 0xC2B2AE35`; `w ^= w >> 16`; the next state word is `w`.
If the 4 words are all 0, `s0` is set to 1: a seeded state is never all zeros.
Every 32-bit seed is valid, 0 included.

### `rand_next` and `rand_next_s`

Return the next 32 bits and move the state one step (Blackman and Vigna's public-domain C code):
`result = rotl(s1 x 5, 7) x 9`; `t = s1 << 9`; `s2 ^= s0`; `s3 ^= s1`; `s1 ^= s2`; `s0 ^= s3`; `s2 ^= t`; `s3 = rotl(s3, 11)`.

With seed 1, the first outputs are `0x9190299E`, `0xC1017B27`, `0xE3AF522F`, `0x7D71FB05`.

### `rand_range` and `rand_range_s`

Return a number in `[0, n)`, every value equally likely, `n` unsigned.

- `n` = 0 gives 0 and does not move the state.
- `n` = 1 gives 0 and moves the state one step.

The routine uses Lemire's method: it multiplies a 32-bit draw by `n` on 64 bits and keeps the high word.
To remove the bias, it rejects a draw whose low word is below `2^32 mod n` and draws again.
So a call usually takes one step, and sometimes more (at most about one draw in two, when `n` is just above `2^31`).

## See also

- [SDK](README.md)
- [fixed](fixed.md)
