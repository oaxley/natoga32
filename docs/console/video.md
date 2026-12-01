# Video chip

This page describes the video chip: its registers, the frame sequence, the layers it draws and the formats of the video memory it reads.

## Overview

The video chip composes a picture once per frame, at vblank, from the video RAM and its registers.
It writes only the target framebuffer, and only at vblank.
It never changes OAM, maps, tiles, palettes, matrices, the GP buffer, the text cells, the raster table, or any register a program writes.

| Feature | Summary |
|---------|---------|
| Modes | 4 screen sizes: 640 x 384, 320 x 192, 480 x 288, 800 x 480, RGB565 |
| Framebuffers | A and B, shown one at a time, with optional double buffering |
| GP buffer | A full-screen picture with a key colour, placed between the backgrounds |
| Backgrounds | 4 layers (BG0-BG3) of 16 x 16 tiles, 4bpp, plain scroll or affine matrix |
| Sprites | Up to 2,048 in 4 priority groups (SP0-SP3), plain or affine, within a pixel budget |
| Text layer | A grid of character cells drawn with one of 4 fonts |
| Blending | 5 modes per BG and per sprite |
| Viewport | One clip window for the whole picture |
| Raster table | Register, matrix and palette changes line by line |

The composition costs no CPU cycle: every frame keeps its 300,000 cycles.
With every layer off, the chip writes nothing: the program draws the framebuffer itself (pure framebuffer mode, used by the boot ROM).

The constants of this page (register offsets, bits, formats) are in `sdk/n32hw.json`, see [n32hwgen](../tools/n32hwgen.md).

## Frame sequence

At the end of the 300,000th cycle of a frame, in a running console:

1. The chip latches `VIDEO_MODE`: the display mode gives the width W and height H of the picture.
2. It chooses the target buffer. With `DB` = 0 it is the buffer of `FB_SEL`. With `DB` = 1 it is the buffer that is not shown (`FRONT`).
3. If any layer is on (`SP_EN`, `GP_EN`, a `BGn_CTRL` enable or the `TEXT_CTRL` enable), it composes the target buffer. Otherwise it writes nothing.
4. `FRONT` becomes the target buffer. With `DB` = 1 this is the swap.
5. `SPRITE_STATUS` gets the result of this composition (0 if sprites were off or nothing was composed), and the frame counter goes up by 1.
6. The vblank event `HW_VBLANK` wakes the threads that wait for it. They see the new `FRONT`.

A paused, stopped or failed console has no vblank.
Every input is read when the composition starts, so a write made before the end of the frame shows in that frame's picture, and a write made after `HW_VBLANK` shows in the next one.

### Modes

| `VIDEO_MODE` | Width x height | Framebuffer bytes |
|--------------|----------------|-------------------|
| 0 | 640 x 384 | 491,520 |
| 1 | 320 x 192 | 122,880 |
| 2 | 480 x 288 | 276,480 |
| 3 | 800 x 480 | 768,000 |

A picture is W x H pixels packed at the start of its buffer, `W x 2` bytes per row.
The pixel `(x, y)` is at `buffer + (y x W + x) x 2`.
Every layer works in every mode, with the W and H of the mode.

## Layers and passes

Back to front, with GP at the place set by `GP_POS`:

| `GP_POS` | Order |
|----------|-------|
| 0 | GP, BG3, BG2, BG1, BG0, SP3, SP2, SP1, SP0 |
| 1 | BG3, GP, BG2, BG1, BG0, SP3 ... SP0 |
| 2 | BG3, BG2, GP, BG1, BG0, SP3 ... SP0 |
| 3 | BG3, BG2, BG1, GP, BG0, SP3 ... SP0 |
| 4 | BG3, BG2, BG1, BG0, GP, SP3 ... SP0 |

A map entry has a priority (0-3). Tiles of priority 0 are drawn with the BGs, the others between the sprite groups:

| Pass | Drawn |
|------|-------|
| 1 | Backdrop colour (`VIDEO_BACKDROP`) |
| 2 | BG3 to BG0, tiles of priority 0, with GP at its `GP_POS`; then the text layer if its place is 0 |
| 3 | SP3 |
| 4 | BG3 to BG0, tiles of priority 1 |
| 5 | SP2 |
| 6 | BG3 to BG0, tiles of priority 2 |
| 7 | SP1 |
| 8 | BG3 to BG0, tiles of priority 3 |
| 9 | SP0; then the text layer if its place is 1 |

Each opaque pixel covers the one below. Where every layer is transparent, the backdrop shows.

## Registers

The registers are in page 0 of I/O slot 0, at `0x0800_0000`. U and M may use them; page 1 is empty.
Access rules:

- 32-bit words only, with `lw` and `sw`. Any other size faults.
- A store to a read-only register (`VIDEO_ID`, `VIDEO_STATUS`, `SPRITE_STATUS`) raises a store access fault (cause 7).
- An offset with no register raises a load (5) or store (7) access fault.
- Reserved bits are written 0 and read 0.
- A reserved value in a field (`GP_POS` 5-7, glyph size 3, layout 6-7) is stored as written and drawn as 0.

| Offset | Register | Access | Reset | Content |
|--------|----------|--------|-------|---------|
| `0x000` | `VIDEO_ID` | load | `0x0001_0100` | Device code 1, version `0x0100` |
| `0x004` | `VIDEO_CTRL` | load / store | 0 | See below |
| `0x008` | `VIDEO_MODE` | load / store | 0 | Bits 0-1: mode 0-3, taken at the next vblank |
| `0x00C` | `VIDEO_STATUS` | load | 0 | Bit 0 `FRONT`: buffer shown now (0 = A, 1 = B) |
| `0x010` | `VIDEO_BACKDROP` | load / store | `0x0000` | Bits 0-15: RGB565 colour |
| `0x014` | `GP_KEY` | load / store | `0xF81F` | Bits 0-15: the GP colour drawn as transparent |
| `0x018` | `VIEW_POS` | load / store | 0 | X in bits 31-16, Y in bits 15-0, signed |
| `0x01C` | `VIEW_SIZE` | load / store | 0 | Width in bits 31-16, height in bits 15-0, unsigned |
| `0x020` | `TEXT_CTRL` | load / store | 0 | See [Text layer](#text-layer) |
| `0x024` | `TEXT_FIRST_ROW` | load / store | 0 | Buffer row shown at the top, taken modulo the row count |
| `0x028` | `RASTER_CTRL` | load / store | 0 | Bit 0: raster table on |
| `0x02C` | `AFFINE_CTRL` | load / store | 0 | Bit 0: BG matrices in 4.12; bit 1: sprite matrices in 4.12 (0 = 8.8) |
| `0x030` | `SPRITE_STATUS` | load | 0 | `DRAWN` bits 0-11, `OVER` bit 15, `USED` bits 16-31 |
| `0x034`-`0x03C` | reserved | | | Access fault |
| `0x040`-`0x0BF` | BG0-BG3 | | | 4 groups of 8 words, see below |

`VIDEO_CTRL`:

| Bits | Name | Meaning |
|------|------|---------|
| 0 | `SP_EN` | Sprites on |
| 1 | `GP_EN` | GP buffer on |
| 2-4 | `GP_POS` | Place of GP, 0-4 (see [Layers and passes](#layers-and-passes)) |
| 5 | `DB` | Double buffering |
| 6 | `FB_SEL` | Buffer shown with `DB` = 0: 0 = A, 1 = B |
| 7 | `VIEW_EN` | Viewport on |

### BG groups

BGn (n = 0-3) is a group of 8 words at `0x040 + n x 0x20`:

| Offset | Register | Reset | Content |
|--------|----------|-------|---------|
| `+0x00` | `BGn_CTRL` | 0 | See below |
| `+0x04` | `BGn_DX` | 0 | Signed 16.16 |
| `+0x08` | `BGn_DY` | 0 | Signed 16.16 |
| `+0x0C` | `BGn_TILEMAP` | 0 | Bits 0-3: first map of the pool (0-15) |
| `+0x10` | `BGn_AFFINE` | 0 | Bits 0-5: BG matrix (0-63) |
| `+0x14` | `BGn_CENTER` | 0 | X in bits 31-16, Y in bits 15-0, signed |
| `+0x18`, `+0x1C` | reserved | | Access fault |

`BGn_CTRL`:

| Bits | Meaning |
|------|---------|
| 0 | Enable |
| 1 | Affine matrix on |
| 2 | Outside the map with affine on: 0 = wrap, 1 = clip (transparent) |
| 3-5 | Layout: 0 = 1 x 1 maps, 1 = 2 x 1, 2 = 1 x 2, 3 = 2 x 2, 4 = 4 x 1, 5 = 1 x 4 |
| 6-7 | Rotation centre: 0 top-left (0, 0), 1 top-middle (W/2, 0), 2 left-middle (0, H/2), 3 `BGn_CENTER` |
| 8 | Blending on |
| 9-11 | Blending mode, see [Blending](#blending) |

## Video RAM

The video RAM is plain memory: the CPU and the DMA read and write it like the rest of the RAM. The chip reads it at vblank.

| Zone | Address | Size | Content |
|------|---------|------|---------|
| Framebuffer A | `0x0040_0000` | 768 KiB | Picture, RGB565 |
| Framebuffer B | `0x004C_0000` | 768 KiB | Picture, RGB565 |
| GP buffer | `0x0058_0000` | 768 KiB | Picture with a key colour, W x H, `W x 2` bytes per row |
| Sprite array | `0x0064_0000` | 512 KiB | 8,192 blocks of 8 x 8 pixels, 8bpp |
| BG tiles | `0x006C_0000` | 512 KiB | 4,096 tiles of 16 x 16 pixels, 4bpp, 16 sheets of 256 |
| Fonts | `0x0074_0000` | 256 KiB | 4 fonts of 64 KiB |
| BG maps | `0x0078_0000` | 128 KiB | Pool of 16 maps of 64 x 32 entries |
| Sprite palettes | `0x007A_0000` | 16 KiB | 32 palettes of 256 colours |
| BG palettes | `0x007A_4000` | 8 KiB | 256 palettes of 16 colours |
| Font palettes | `0x007A_6000` | 8.5 KiB | 16 palettes of 16 colours, then 16 palettes of 256 colours |
| OAM | `0x007A_9000` | 16 KiB | 2,048 sprite entries of 8 bytes |
| Text layer | `0x007A_D000` | 12 KiB | Text cells, 2 bytes each |
| Matrices | `0x007B_0000` | 1 KiB | 64 BG matrices, then 64 sprite matrices |
| Raster table | `0x007B_1000` | 32 KiB | 4,096 entries of 8 bytes |

A colour is RGB565: red in bits 15-11 (0-31), green in bits 10-5 (0-63), blue in bits 4-0 (0-31).
In every palette, value 0 of a pixel is transparent: its colour entry is never used.

## GP buffer

GP is a W x H picture drawn as it is, without palette. A pixel equal to `GP_KEY` is transparent.
GP does not blend.

## Backgrounds

### Tiles and maps

- A tile is 16 x 16 pixels at 4bpp: 128 bytes, 16 rows of 8 bytes. In each byte the left pixel is the low nibble.
- A map is 64 x 32 entries of 4 bytes (8 KiB): 1,024 x 512 pixels. Entry `(tx, ty)` is at `map + (ty x 64 + tx) x 4`.
- A BG uses the maps of its layout, from `BGn_TILEMAP` on, row by row: a 2 x 2 layout from map n uses n, n+1 (top) and n+2, n+3 (bottom). Map numbers wrap modulo 16, and several BGs may use the same maps.

Map entry:

| Bits | Field |
|------|-------|
| 0-7 | Tile in the sheet |
| 8-11 | Sheet (0-15): the tile is `sheet x 256 + tile` |
| 12-13 | Flip: bit 12 horizontal, bit 13 vertical |
| 16-23 | BG palette (0-255) |
| 24-25 | Priority (0-3) |

Global tile 0 (tile 0 of sheet 0) is the empty tile: it is transparent and never read. Tile 0 of the other sheets is a normal tile.
A pixel of value 0 is transparent; value v has the colour v of the entry's palette.

### Scroll

With the affine bit off, screen pixel `(x, y)` shows the map pixel `(x + (BGn_DX >> 16), y + (BGn_DY >> 16))`, wrapped to the layout size (arithmetic shift: the fraction is dropped toward minus infinity).

### Affine BGs

With the affine bit on, the chip reads matrix `BGn_AFFINE` and the centre `(cx, cy)` of the selector, then for each screen pixel computes in 16.16 fixed point:

```
X = (pa x (x - cx) + pb x (y - cy)) x 2^(16 - f) + BGn_DX
Y = (pc x (x - cx) + pd x (y - cy)) x 2^(16 - f) + BGn_DY
```

The map pixel is `(X >> 16, Y >> 16)`. Outside the layout it wraps, or is transparent with the clip bit.
`f` is 8 or 12, from `AFFINE_CTRL` bit 0. See [Matrices](#matrices).

## Sprites

### OAM entry

An entry is 64 bits, at `0x007A_9000 + n x 8`:

| Bits | Field |
|------|-------|
| 0-10 | X, signed (-1,024 to 1,023): left of the box |
| 11-20 | Y, signed (-512 to 511): top of the box |
| 21 | Enable |
| 22-23 | Flip: bit 22 horizontal, bit 23 vertical |
| 24-25 | Priority group, SP0-SP3 |
| 26-27 | Size |
| 28-29 | Shape |
| 30-34 | Sprite palette (0-31) |
| 35 | Blending on |
| 36-38 | Blending mode |
| 39 | Affine on |
| 40-45 | Sprite matrix (0-63) |
| 46 | Double size (affine only) |
| 47-59 | Index: first block in the sprite array |
| 60-61 | Centre: 0 top-left, 1 top-middle, 2 left-middle, 3 middle |

| Shape \ size | 0 | 1 | 2 | 3 |
|--------------|---|---|---|---|
| 0 square | 8 x 8 | 16 x 16 | 32 x 32 | 64 x 64 |
| 1 wide | 16 x 8 | 32 x 8 | 32 x 16 | 64 x 32 |
| 2 tall | 8 x 16 | 8 x 32 | 16 x 32 | 32 x 64 |

Shape 3 is reserved: the entry is treated as disabled.

### Pixels

The sprite array uses a 1D layout. A W x H sprite uses `(W / 8) x (H / 8)` consecutive blocks, left to right then top to bottom.
Sprite pixel `(sx, sy)` is in block `index + (sy / 8) x (W / 8) + sx / 8` (modulo 8,192), at byte `(sy mod 8) x 8 + sx mod 8` of the block.
Value 0 is transparent; value v has the colour v of the entry's palette.

A plain sprite draws pixel `(x - X, y - Y)` at `(x, y)`, after flip.

An affine sprite has a box of W x H, or 2W x 2H with double size, at (X, Y).
The centre on the screen is `(cx, cy) = (X, Y) + (0 or BW / 2, 0 or BH / 2)`, and the centre in the sprite is `(ox, oy) = (0 or W / 2, 0 or H / 2)`, both chosen by the centre field. For each pixel of the box:

```
sx = (pa x (x - cx) + pb x (y - cy) + (ox << f)) >> f
sy = (pc x (x - cx) + pd x (y - cy) + (oy << f)) >> f
```

Outside `[0, W) x [0, H)` the pixel is transparent. Flip is then applied to `(sx, sy)`. `f` comes from `AFFINE_CTRL` bit 1.

Inside a group, the higher OAM number is drawn first, so the lower number ends on top.

### Budget

The chip draws at most 1,920,000 sprite pixels per frame (`SPRITE_BUDGET`), in every mode.

1. Before drawing, it walks the enabled entries front to back: SP0, SP1, SP2, then SP3, lower OAM number first in each group.
2. The cost of an entry is the area of its box (with double size, 2W x 2H) clipped to the screen, and to the viewport when `VIEW_EN` = 1. An affine sprite costs twice that. A sprite off screen costs 0.
3. An entry is selected if its cost is not more than what remains. The first entry that does not fit stops the walk: it and every entry behind it are not drawn.

The walk uses the registers the CPU wrote, never the raster table changes.

`SPRITE_STATUS` gives the result of the last composition:

| Bits | Field | Meaning |
|------|-------|---------|
| 0-11 | `DRAWN` | Selected entries, cost-0 entries included |
| 15 | `OVER` | 1 if the walk stopped before the end |
| 16-31 | `USED` | Budget spent, divided by 32 |

## Matrices

The chip uses inverse mapping: a matrix goes from the screen to the texture.
To zoom x 2 on screen, store 0.5. To rotate by θ clockwise (Y axis down), store pa = cos θ, pb = sin θ, pc = -sin θ, pd = cos θ.

Matrix n of a table is at `table + n x 8`: pa, pb, pc, pd, signed 16 bits each. The BG table is at `0x007B_0000`, the sprite table at `0x007B_0200`.

| Format | Fraction bits `f` | Range | 1.0 |
|--------|-------------------|-------|-----|
| 8.8 | 8 | -128.0 to +127.996 | `0x0100` |
| 4.12 | 12 | -8.0 to +7.9998 | `0x1000` |

## Blending

A BG or a sprite with blending on mixes its colour Cs with the colour Cd already in the line, channel by channel (Cmax = 31 for red and blue, 63 for green):

| Value | Mode | Result |
|-------|------|--------|
| 0 | Normal | Cs |
| 1 | Alpha 25 | (Cs + 3 Cd) >> 2 |
| 2 | Alpha 50 | (Cs + Cd) >> 1 |
| 3 | Alpha 75 | (3 Cs + Cd) >> 2 |
| 4 | Additive | min(Cd + Cs, Cmax) |
| 5 | Subtractive | max(Cd - Cs, 0) |
| 6, 7 | Reserved | Normal |

Transparent pixels are never blended. GP and the text layer do not blend.

## Text layer

`TEXT_CTRL`:

| Bits | Meaning |
|------|---------|
| 0 | Enable |
| 1-2 | Font, 0-3 |
| 3-4 | Glyph size g: 0 = 8 x 8, 1 = 16 x 16, 2 = 32 x 32 |
| 5 | Depth: 0 = 4bpp, 1 = 8bpp |
| 6 | Place: 0 = at the end of pass 2 (above BG0 and GP), 1 = above everything |

The screen is a grid of `W / g` columns by `H / g` rows.
Screen row r shows buffer row `(r + TEXT_FIRST_ROW) mod rows`. Cell `(c, row)` of the buffer is at `0x007A_D000 + (row x columns + c) x 2`.

| Cell bits | Field |
|-----------|-------|
| 0-7 | Character code: glyph n of the font |
| 8-11 | Font palette (0-15) of the current depth |
| 12 | Blink |
| 13 | Inverse |

- Glyph n of a font is at `font + n x glyph size`. A 4bpp glyph is row by row, `g / 2` bytes per row, left pixel in the low nibble. An 8bpp glyph is 8 x 8 blocks of 64 bytes, left to right then top to bottom.
- Value 0 is transparent. Inverse draws `15 - v` (4bpp) or `255 - v` (8bpp).
- A blinking cell is hidden when `(frame counter / 32) mod 2` is 1: shown for 32 frames, hidden for 32, starting shown at reset.

## Viewport

With `VIEW_EN` = 1, the chip composes the layers only inside the window `VIEW_POS`, `VIEW_SIZE`, clipped to the screen; outside it, every pixel is the backdrop colour.
A width or height of 0 shows only the backdrop. The viewport never moves or scales the picture.

## Raster table

With `RASTER_CTRL` bit 0 set, the chip applies the raster table during the composition.
An entry is 8 bytes: word 0 holds the line (bits 15-0) and the target (bits 31-16), word 1 holds the value.
Before drawing line y, the chip applies every entry with line y, in table order.

The table ends at the first entry with line `0xFFFF`, with a line at or past H, or with a line lower than the one before.

| Target bits 15-14 | Space | Bits 13-0 |
|-------------------|-------|-----------|
| 0 | Video register | Word index in the register page (offset / 4) |
| 1 | Matrices | Word 0-127: BG table; 128-255: sprite table |
| 2 | Palettes | Word 0-8,319 of the palettes, in zone order: sprite, BG, font |
| 3 | Reserved | Entry skipped |

These entries are skipped: the registers `VIDEO_ID`, `VIDEO_MODE`, `VIDEO_STATUS`, `RASTER_CTRL`, `SPRITE_STATUS` and reserved offsets, and an index past its table.
A `VIDEO_CTRL` entry changes only `SP_EN`, `GP_EN`, `GP_POS` and `VIEW_EN`; `DB` and `FB_SEL` keep their value.

The changes apply to a copy of the registers, matrices and palettes that is thrown away at the end of the composition.
The CPU still reads the values it wrote, and the next frame starts from them.

## See also

- [Memory map](memory-map.md)
- [libvc C API](libvc-api.md#framebuffer)
- [vchost](../host/vchost.md)
- [Instructions: events](cpu/instructions.md)
- [n32hwgen](../tools/n32hwgen.md)
- [Documentation index](../README.md)
