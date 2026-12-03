# Inputs

This page describes the input device: its registers, the latch at vblank, the text codes and how the host fills it.

## Overview

The input device gives a program the state of **4 controllers, a keyboard, a mouse and 2 light guns**.
The host reads the real devices and hands their state to libvc at any time. The device copies it into its registers **once per frame, at vblank**.

| Feature | Summary |
|---------|---------|
| Slot | I/O slot 6, page 0 at `0x0800_C000`; page 1 is empty |
| Access | 32-bit words, `lw` / `sw`, in U and in M |
| Latch | Once per frame that runs, after the picture is composed and before `HW_VBLANK` |
| Text | A buffer of 64 typed characters, read one at a time |
| Outputs | Rumble of each controller, mouse capture request |

A program sees the same inputs for a whole frame, and the run depends only on what the host gave before each latch: the same inputs at the same frames give the same run.

The constants of this page (register offsets, bits) are in `sdk/n32hw.json`, see [n32hwgen](../tools/n32hwgen.md).

## The latch

The host writes a **pending state**. At the end of each frame that runs, the console:

1. composes the picture (see [Video chip](video.md));
2. latches the inputs: the pending state goes into the registers, `INPUT_FRAME` goes up by 1;
3. triggers `HW_VBLANK`.

So a thread woken by `HW_VBLANK` reads the new picture's inputs.

- A button pressed and released between two latches reads pressed for one frame: short presses are never lost. This holds for controller, mouse and gun buttons and for held keys.
- Mouse movement and wheel steps are summed between two latches, then start again from 0.
- Typed characters are appended to the text buffer in the order they were typed.
- A paused console runs no frame and latches nothing. The pending state keeps collecting until the next frame runs.
- Between two latches the registers do not change, except through the program: reading `KEY_CHAR`, writing `PADn_RUMBLE` or `MOUSE_CTRL`, clearing the overflow.

## Registers

Offsets from the start of page 0 (`0x0800_C000`). Every register not listed, including `0x0C0`–`0x0FF` and `0x180`–`0xFFF`, faults.
Every register is read-only except `PADn_RUMBLE`, `KEY_STATUS` and `MOUSE_CTRL`. A store to any other register faults.

| Offset | Name | Access | Content |
|--------|------|--------|---------|
| `0x000` | `INPUT_ID` | load | `0x0007_0100`: device 7, version 1.0 |
| `0x004` | `INPUT_CONNECTED` | load | Bit n controller n (0–3), bit 8 keyboard, bit 9 mouse, bit 12 + g gun g |
| `0x008` | `INPUT_FRAME` | load | Number of latches since the reset |
| `0x040` | Controllers | | 4 groups of `0x20` bytes, see [Controllers](#controllers) |
| `0x100` | Keyboard | | See [Keyboard](#keyboard) |
| `0x140` | Mouse | | See [Mouse](#mouse) |
| `0x160` | Light guns | | 2 groups of `0x10` bytes, see [Light guns](#light-guns) |

### Controllers

Controller n is at `0x040 + n × 0x20`.

| Offset | Name | Access | Content |
|--------|------|--------|---------|
| `+0x00` | `PAD_BUTTONS` | load | Button bits, see below |
| `+0x04` | `PAD_STICK_L` | load | Left stick: X in bits 0–15, Y in bits 16–31, signed 16-bit, Y positive down |
| `+0x08` | `PAD_STICK_R` | load | Right stick, same format |
| `+0x0C` | `PAD_TRIGGERS` | load | L2 in bits 0–7, R2 in bits 8–15, 0–255 |
| `+0x10` | `PAD_STATUS` | load | Bit 0 connected, bit 1 can rumble |
| `+0x14` | `PAD_RUMBLE` | load / store | Heavy motor bits 0–7, light motor bits 8–15; 0 stops them |

| Bit | Name | Bit | Name |
|-----|------|-----|------|
| 0 | `PAD_UP` | 9 | `PAD_R1` |
| 1 | `PAD_DOWN` | 10 | `PAD_L2` (L2 trigger at 128 or more) |
| 2 | `PAD_LEFT` | 11 | `PAD_R2` (R2 trigger at 128 or more) |
| 3 | `PAD_RIGHT` | 12 | `PAD_L3` |
| 4 | `PAD_A` (bottom) | 13 | `PAD_R3` |
| 5 | `PAD_B` (right) | 14 | `PAD_START` |
| 6 | `PAD_X` (left) | 15 | `PAD_SELECT` |
| 7 | `PAD_Y` (top) | 16 | `PAD_HOME` |
| 8 | `PAD_L1` | | |

- Face buttons go by position: on a PlayStation pad, cross is A, circle B, square X, triangle Y.
- Sticks are raw, with no dead zone: the program picks its own.
- A disconnected controller reads 0 everywhere, except `PAD_RUMBLE`, which keeps the value the program wrote.
- Rumble never changes what the console computes. The host reads it after each frame.

### Keyboard

| Offset | Name | Access | Content |
|--------|------|--------|---------|
| `0x100`–`0x10C` | `KEY_HELD0`–`KEY_HELD3` | load | 128 bits: bit k (word k / 32, bit k mod 32) is set while key position k is held |
| `0x110` | `KEY_CHAR` | load | The oldest text entry, removed by the load; 0 when the buffer is empty |
| `0x114` | `KEY_STATUS` | load / store | Bits 0–7 entries waiting, bit 8 overflow, bit 9 connected. A store with bit 8 set clears the overflow; other bits are ignored |
| `0x118` | `KEY_MODS` | load | Bit 0 Shift, 1 Ctrl, 2 Alt, 3 Gui, 4 Caps Lock on, 5 Num Lock on |

A key position is the USB HID usage id of the key (the SDL scancode), 0–127: it names the place of the key, whatever the layout. For example 4 is A on QWERTY (Q on AZERTY), 44 Space, 79–82 the arrows.
The modifier keys are not in the bitmap: read `KEY_MODS`.

#### Text buffer

The buffer holds **64 entries**. An entry is the character typed, after the host applied the user's keyboard layout.

| Bits | Field |
|------|-------|
| 0–7 | Code (table below) |
| 8 | Shift held |
| 9 | Ctrl held |
| 10 | Alt held |
| 11 | Gui held |
| 12 | Repeat: generated by auto-repeat |
| 16–23 | Key position, or 0 when the character has no single key (a composed accent) |

| Code | Meaning |
|------|---------|
| 0 | Never an entry: the buffer is empty |
| 1–26 | Ctrl + A … Ctrl + Z |
| 8 | Backspace |
| 9 | Tab |
| 13 | Enter (both keys) |
| 27 | Escape |
| 28–31 | Up, Down, Left, Right |
| 32–126 | ASCII printable characters |
| 127 | Delete |
| 128–131 | Home, End, Page Up, Page Down |
| 132 | Insert |
| 133–144 | F1–F12 |
| 145–159 | Reserved |
| 160–255 | Latin-1: é, ç, ñ, ü, ß, £, °, … |
| 164 | € (in place of ¤) |

- Codes 8, 9 and 13 come from a key and from Ctrl + H, I, M: the Ctrl bit or the key position tells them apart.
- A key that gives a character gives that character, whatever the modifiers. Ctrl + letter gives 1–26 only when the press gives no character.
- A character typed with AltGr carries neither Ctrl nor Alt, in the entry and in `KEY_MODS`: an editor that tests Ctrl + S never sees it on `€`.
- Characters outside the table (Chinese, emoji, …) are dropped by the host.
- Entries that do not fit in the 64 are dropped and set the overflow bit. A program that reads the buffer at least once a frame never loses any at typing speed.
- Characters typed while no keyboard is connected are dropped.

```asm
    lui   s0, 0x0800C            ; s0 = page 0 of the input slot
read_text:
    lw    t0, KEY_CHAR(s0)       ; oldest entry, or 0
    beq   t0, zero, text_done
    andi  t1, t0, 0xFF           ; code
    ; ... handle the character ...
    j     read_text
text_done:
```

### Mouse

| Offset | Name | Access | Content |
|--------|------|--------|---------|
| `0x140` | `MOUSE_POS` | load | X in bits 0–15, Y in bits 16–31, in pixels of the picture of the current display mode, clamped to it |
| `0x144` | `MOUSE_DELTA` | load | dX in bits 0–15, dY in bits 16–31: signed 16-bit, movement since the previous latch, in host mouse units, saturated at ±32,767 |
| `0x148` | `MOUSE_BUTTONS` | load | Bits 0 left, 1 right, 2 middle, 3 back, 4 forward; bits 16–31 wheel steps since the previous latch, signed, positive away from the user |
| `0x14C` | `MOUSE_STATUS` | load | Bit 0 connected, bit 1 pointer inside the picture, bit 2 captured |
| `0x150` | `MOUSE_CTRL` | load / store | Bit 0 capture request; other bits read 0 |

- When the pointer is outside the picture, or while the mouse is captured, `MOUSE_POS` keeps its last value.
- The host hides its own pointer over the picture: the program draws its own, for example with a sprite.
- A program that steers with the mouse (a 3D game) sets `MOUSE_CTRL` bit 0. The host captures the mouse while its window has the focus, and `MOUSE_STATUS` bit 2 shows it from the next latch. `MOUSE_DELTA` then gives the full movement. Clearing the bit releases the capture.

### Light guns

Gun g is at `0x160 + g × 0x10`.

| Offset | Name | Access | Content |
|--------|------|--------|---------|
| `+0x00` | `GUN_POS` | load | X in bits 0–15, Y in bits 16–31, picture pixels, clamped |
| `+0x04` | `GUN_BUTTONS` | load | Bit 0 trigger, bit 1 A, bit 2 B, bit 8 aimed off screen |
| `+0x08` | `GUN_STATUS` | load | Bit 0 connected |

Aimed off screen, `GUN_POS` keeps its last value. The host connects no gun by default.

## Reset

A reset clears every register: nothing connected, the buffer empty, no overflow, `INPUT_FRAME` 0, rumble 0, no capture request.
The devices stay plugged in on the host side: they show again at the first latch. Characters typed before the reset and not yet latched are dropped.

## The host side

The host passes the state of its devices with the [libvc input functions](libvc-api.md#inputs).
`vchost` uses a default assignment: gamepads take controllers 0–3 in the order they are plugged in, the system keyboard and mouse are the keyboard and the mouse. See [vchost: Inputs](../host/vchost.md#inputs).

## See also

- [Memory map: I/O region](memory-map.md#io-region)
- [libvc C API](libvc-api.md)
- [vchost](../host/vchost.md)
- [Video chip](video.md)
- [Console](README.md)
