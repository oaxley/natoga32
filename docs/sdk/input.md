# SDK `input.s` — buttons and keys with edges

This page describes `sdk/lib/input.s` (prefixes `in_`, `IN_`, spec 16 3.11).

## Overview

The console latches the held state of every input device at each frame end (see [Inputs](../console/inputs.md)).
`in_update` compares two latches and keeps, for each device, the held bits, the previous held bits, the bits pressed and the bits released.

- Call `in_update` **once per frame, after the frame end**: for example right after `thr_wait_frame`.
- Then read the state with `in_held`, `in_pressed`, `in_released` (devices) and `in_key_held`, `in_key_pressed`, `in_key_released` (keyboard), or straight from `in_state` with `lw`.

`input.s` includes `n32sdk.inc`.
Every routine follows the SDK calling convention, uses no stack and does not give the CPU away.
A zero `in_state` (as in `.bss` at the start) is a valid state: nothing held, no latch seen.
So the first `in_update` reports as pressed every button already held, for example Start held through boot.
If that matters, call `in_update` once at start-up, before the main loop.

```asm
game_loop:
    call thr_wait_frame
    call in_update
    li a0, IN_DEV_PAD0
    call in_pressed
    andi t0, a0, PAD_A
    bnez t0, jump
    ...
```

## Devices

| Index | Name | Word |
|-------|------|------|
| 0–3 | `IN_DEV_PAD0` … `IN_DEV_PAD3` | `PAD_BUTTONS` of the controller (`PAD_*` bits) |
| 4 | `IN_DEV_MOUSE` | `MOUSE_BUTTONS` bits 0–4 (`MOUSE_BTN_*`), without the wheel |
| 5–6 | `IN_DEV_GUN0`, `IN_DEV_GUN1` | `GUN_BUTTONS` bits 0–2 (`GUN_TRIGGER`, `GUN_A`, `GUN_B`), without `GUN_OFFSCREEN` |
| keys | — | `KEY_HELD0`–`KEY_HELD3`: 128 bits, key position k (USB HID usage id 0–127) is bit k mod 32 of word k / 32 |

A device that is not connected reads 0.

## The `in_state` struct

`in_state` is 180 bytes in `.bss`, 8-aligned.
It holds `IN_FRAME`, then 4 blocks of 11 words.
In a block, device `d` (0–6) is at byte `4 × d`, and the 4 keyboard words are at `IN_KEYS` (28) to 40.

| Offset | Name | Content |
|--------|------|---------|
| 0 | `IN_FRAME` | `INPUT_FRAME` of the last new latch |
| 4 | `IN_HELD` | Held block |
| 48 | `IN_PREV` | Previous held block |
| 92 | `IN_PRESSED` | Pressed block: held & ~previous |
| 136 | `IN_RELEASED` | Released block: previous & ~held |
| 180 | `IN_SIZE` | Size of the struct |

For example, the bits pressed on pad 1 are at `IN_PRESSED + 4 × IN_DEV_PAD1`, and key word 2 of the held block at `IN_HELD + IN_KEYS + 8`.
Treat `in_state` as read only: only `in_update` writes it.

## Routines

| Routine | Arguments | Result | Changes |
|---------|-----------|--------|---------|
| `in_update()` | none | none | `t0`–`t6`, `a0`–`a2` |
| `in_held(dev)` | `a0` = device 0–6 | `a0` = held bits | `t0`, `a0` |
| `in_pressed(dev)` | `a0` = device 0–6 | `a0` = pressed bits | `t0`, `a0` |
| `in_released(dev)` | `a0` = device 0–6 | `a0` = released bits | `t0`, `a0` |
| `in_key_held(k)` | `a0` = key position 0–127 | `a0` = 0 or 1 | `t0`, `t1`, `a0` |
| `in_key_pressed(k)` | `a0` = key position 0–127 | `a0` = 0 or 1 | `t0`, `t1`, `a0` |
| `in_key_released(k)` | `a0` = key position 0–127 | `a0` = 0 or 1 | `t0`, `t1`, `a0` |

### `in_update`

Reads `INPUT_FRAME`.

- **Same frame as the last update** (no new latch): the pressed and released blocks become 0; nothing else changes.
  So calling `in_update` twice in a frame never counts an edge twice.
- **New latch:** reads the 11 device words into a temporary, then reads `INPUT_FRAME` again.
  If it moved (a latch fell in the middle of the reads), it reads them all again, so the state never mixes two frames.
  Then: previous = held, held = the new words, pressed = held & ~previous, released = previous & ~held, `IN_FRAME` = the frame.

### `in_held`, `in_pressed`, `in_released`

Return the word of device `dev` from the held, pressed or released block.
A device of 7 or more (unsigned, so a negative value too) returns 0 and reads nothing outside `in_state`.

### `in_key_held`, `in_key_pressed`, `in_key_released`

Return 1 when key position `k` is held, was pressed or was released at the last new latch, else 0.
Key 127 is bit 31 of `KEY_HELD3`.
A position of 128 or more (unsigned) returns 0.

## Short presses

The console reads a button pressed and released between two latches as held at the next latch.
So a short press gives one update with the button held and pressed, then one update with it released.

It is never lost when `in_update` runs once per latch (a frame-locked loop with `thr_wait_frame`).
If the game skips frames (`INPUT_FRAME` moved by more than 1 since the last update), the short presses of the skipped latches are lost.

## What `input.s` does not read

There is no edge to compute for these, so the game reads the registers directly (see [Inputs](../console/inputs.md)):

- controller sticks (`PAD_STICK_L`, `PAD_STICK_R`) and triggers (`PAD_TRIGGERS`);
- mouse position, movement and wheel (`MOUSE_POS`, `MOUSE_DELTA`, `MOUSE_BUTTONS` bits 16–31);
- gun position (`GUN_POS`) and `GUN_OFFSCREEN`;
- typed text (`KEY_CHAR`; reading it removes the entry) and modifiers (`KEY_MODS`).

## See also

- [SDK](README.md)
- [threads](threads.md)
- [Inputs](../console/inputs.md)
