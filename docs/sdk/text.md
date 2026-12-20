# SDK `text.s` — text terminal

This page describes `sdk/lib/text.s` (prefixes `txt_` and `TXT_`, spec 16 3.10) and the optional SDK font.

## Overview

`text.s` writes text on the [text layer](../console/video.md#text-layer) of the video chip, like a terminal: a cursor, an attribute, line feeds and scrolling.

- The grid is `COLS` x `ROWS` cells, with `COLS = W / g` and `ROWS = H / g` (screen size of the video mode, glyph size `g`).
- Each cell is 16 bits: the character code in bits 0-7, the attribute in bits 8-13.
- A scroll is one write to `TEXT_FIRST_ROW` and one cleared row: the text already on screen is not copied.

The game sets the font, the glyph size and the enable bit of `TEXT_CTRL` itself, then calls `txt_init`.
`text.s` never touches the font, the font palettes or `TEXT_CTRL`.

Every routine changes only `a0`-`a7`, `t0`-`t6` and `ra`, uses at most 64 bytes of stack, and runs to its end without giving the CPU away.
Until `txt_init` has run (or when the glyph size is the reserved value), `COLS` is 0 and every routine returns at once and writes nothing.
`text.s` includes `fmt.s` itself.

## Routines

| Routine | Arguments | Changes |
|---------|-----------|---------|
| `txt_init()` | none | `t0`-`t3`, `a0` |
| `txt_clear()` | none | `t0`-`t2` |
| `txt_goto(col, row)` | `a0` = column, `a1` = screen row, both signed | `t0`, `t1`, `a0`, `a1` |
| `txt_attr(attr)` | `a0` = attribute | `t0`, `t1`, `a0` |
| `txt_putc(c)` | `a0` = character code | `t0`-`t3`, `a0` |
| `txt_puts(s)` | `a0` = zero-terminated Latin-1 string | `t0`-`t3`, `a0`, `ra` |
| `txt_log(s)` | `a0` = zero-terminated Latin-1 string | `t0`-`t3`, `a0`, `ra` |
| `txt_print_dec(v)` | `a0` = value | `t0`-`t4`, `a0`-`a2`, `ra` |
| `txt_print_udec(v)` | `a0` = value | `t0`-`t4`, `a0`-`a2`, `ra` |
| `txt_print_hex(v, digits)` | `a0` = value, `a1` = digits | `t0`-`t4`, `a0`-`a2`, `ra` |

No routine returns a result. None gives the CPU away.

### `txt_init`

Reads `VIDEO_MODE` and the glyph size of `TEXT_CTRL`, and sets `COLS = W / g`, `ROWS = H / g`.
Then it does what `txt_clear` does. The attribute is kept.
With the reserved glyph size, `COLS` = `ROWS` = 0: the terminal is off and nothing else is written.
Call it again after a change of video mode or glyph size.

### `txt_clear`

Clears the `COLS` x `ROWS` cells, puts the cursor at (0, 0), and sets the first row and `TEXT_FIRST_ROW` to 0.

### `txt_goto`

Moves the cursor to column `col` of screen row `row`.
Both values are signed and clamped to the grid:

- a negative value becomes 0;
- a value past the grid becomes the last column or the last row.

So `txt_goto(col - 1, row)` at column 0 stays at column 0.

### `txt_attr`

Sets the attribute of the next cells: `attr & 0x3F00`, that is cell bits 8-13.
Build it from `TEXT_CELL_PAL_SHIFT` (font palette 0-15), `TEXT_CELL_BLINK` and `TEXT_CELL_INVERSE`.

### `txt_putc`

| Code | Action |
|------|--------|
| 32-126, 160-255 | Writes the cell at the cursor (`c` \| attribute), then moves the cursor one column right |
| 10 (`\n`) | Column 0 of the next row |
| 13 (`\r`) | Column 0 of the same row |
| 9 (`\t`) | Next column that is a multiple of 8; a new row when there is none before `COLS` |
| 8 (backspace) | One column left, stops at column 0, erases nothing |
| Any other code, and any value above 255 | Ignored |

Wrap and scroll:

- **Writing the last column (`COLS - 1`) moves the cursor straight to column 0 of the next row.** The cursor never waits at the end of a line.
  So a line of exactly `COLS` characters followed by `\n` leaves a blank row.
- A tab that would reach column `COLS` starts a new row, like the wrap.
- Moving past the last row scrolls: the top row leaves the screen, the new bottom row is cleared, and the cursor stays on the last row.
  **Filling the bottom-right cell scrolls at once**, even if nothing else is written.

### `txt_puts` and `txt_log`

`txt_puts(s)` calls `txt_putc` for each byte of `s`. `txt_log(s)` does the same, then starts a new line: it is the debug log.

### `txt_print_dec`, `txt_print_udec`, `txt_print_hex`

They write `v` at the cursor, formatted by [`fmt_dec`, `fmt_udec` and `fmt_hex`](fmt.md).
`txt_print_hex(v, digits)` follows the `fmt_hex` widths: `digits` = 0 writes as many digits as needed, and fewer digits than `v` needs keep the low digits (`0x1A2B`, 2 → `2B`).

## Optional font

The SDK has a ready-made 8 x 8 font for the text layer, the boot ROM font converted to 4bpp:

| File | Content |
|------|---------|
| `sdk/assets/font8x8.bin` | 256 glyphs indexed by Latin-1 code, 8 x 8, 4bpp, 32 bytes each (8 KiB). A set pixel is index 1, a clear pixel index 0 |
| `sdk/assets/font.pal` | One 16-colour palette, RGB565: index 0 transparent, index 1 white, the rest 0 (32 bytes) |

`sdk/tools/make_font.py` builds both files from the boot ROM font (`make_font.py --check` compares them with the committed files).

To use it:

1. Put both files in the cartridge manifest as assets of type `FNTS` and `FPAL`, see [n32pack manifest](../tools/n32pack/manifest.md#assets):

   ```json
   "assets": [
       { "name": "FONT",     "type": "FNTS", "file": "sdk/assets/font8x8.bin" },
       { "name": "FONT_PAL", "type": "FPAL", "file": "sdk/assets/font.pal" }
   ]
   ```

2. At start-up, copy the font to one of the 4 fonts of `VRAM_FONTS` with `asset_load_font`, and the palette to `VRAM_FONT_PAL` + 0 (4bpp font palette 0) with `asset_load_payload`, see [asset](asset.md):

   ```asm
       li a0, ASSET_FONT
       li a1, 0                        ; font 0
       call asset_load_font
       li a0, ASSET_FONT_PAL
       li a1, VRAM_FONT_PAL
       call asset_load_payload
   ```

3. Set `TEXT_CTRL` to that font, glyph size 8 x 8 (`TEXT_CTRL_SIZE_8`), 4bpp, and the enable bit, then call `txt_init`.

With attribute 0 (palette 0), text is white on a transparent background.
The [text demo](../../demos/README.md) does this.

## See also

- [SDK](README.md)
- [fmt](fmt.md)
- [asset](asset.md)
- [Video chip: text layer](../console/video.md#text-layer)
