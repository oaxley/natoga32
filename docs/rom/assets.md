# ROM assets

This page describes the three binary assets of the boot ROM: the logo and the font, converted by `make_assets.py`, and the jingle, an `N32T` track made by `make_jingle.py`.
It also says how to replace the jingle and how to test the scripts.

## Overview

The boot ROM includes three binary files with `.incbin`:

| File | Size | Content | Used as |
|------|------|---------|---------|
| `logo.raw` | 57,400 bytes | The logo, 560 x 205 pixels, 4 bits per pixel | `logo` in [`rom/boot.s`](../../rom/boot.s) |
| `font.raw` | 2,048 bytes | 256 glyphs of 8 x 8 pixels, one per Latin-1 code | `font` in `rom/boot.s` |
| `jingle.n32t` | 192 bytes (the placeholder) | An `N32T` FM track, played during the splash | `jingle` in `rom/boot.s` |

`logo.raw` and `font.raw` are build products.
They are not committed: CMake creates them in `<build>/rom` from the committed picture `rom/assets/playerone.png`.

`jingle.n32t` is committed in `rom/assets/`. It is not made at build time.

Each file starts on a 16-byte boundary in the ROM.
The addresses of `logo`, `font` and `jingle` are written in the [ROM header](README.md#rom-header) at `+0x14`, `+0x18` and `+0x1C`.

## Usage

`make_assets.py` needs Python 3 and Pillow.

```bash
python3 rom/tools/make_assets.py rom/assets/playerone.png <outdir>
```

It creates `<outdir>` (and the parents) if needed and writes `logo.raw` and `font.raw` in it.
It exits with 2 and prints a usage line if the number of arguments is not 2.
It fails if the picture has no pixel darker than the crop threshold.

## Logo

The script converts the picture in these steps:

1. It opens the picture and converts it to 256 grey levels.
   The alpha channel is ignored.
2. It looks for the content: the pixels with a grey level below 215.
   The smallest box around them is the crop box.
3. It crops the picture to this box.
4. It resizes the result to 560 x 205 pixels with the Lanczos filter.
   The ratio is not preserved by the code, so the box must already have the ratio of the target.
5. It inverts each pixel and keeps 4 bits: `level = (255 - grey) >> 4`, from 0 to 15.
   White (the paper) is level 0 and black (the ink) is level 15.
6. It packs two pixels per byte.

### 4 bpp layout

| Property | Value |
|----------|-------|
| Pixels | 560 x 205 |
| Bits per pixel | 4, a level from 0 (background) to 15 (solid ink) |
| Bytes per row | 280 |
| Order | Row by row, the top row first, no padding between rows |
| Left pixel | High nibble (bits 7 to 4) |
| Right pixel | Low nibble (bits 3 to 0) |

The pixel `(x, y)` is in the byte `y * 280 + x / 2`.
It is in the high nibble if `x` is even, and in the low nibble if `x` is odd.

The ROM does not use the levels as grey values.
It maps each level to a colour that goes from the background to white, see [Logo fade-in](README.md#logo-fade-in).

## Font

The font has one glyph for each of the 256 codes of Latin-1 (ISO 8859-1).
The glyphs come from two public domain fonts by Daniel Hepper, based on the IBM VGA fonts:

| Codes | Glyphs |
|-------|--------|
| 0 to 31 | Blank |
| 32 to 126 | `font8x8_basic`: space, digits, letters in both cases, punctuation |
| 127 to 159 | Blank |
| 160 to 255 | `font8x8_ext_latin`: accented letters and Latin-1 signs |
| 164 | The euro sign `€`, drawn for this ROM, in place of the currency sign `¤` |

The glyphs are written in the script itself, so the script does not read any font file.

| Property | Value |
|----------|-------|
| Glyphs | 256, indexed by the Latin-1 code |
| Glyph size | 8 bytes, one byte per row, the top row first |
| Bit order | Bit 0 is the leftmost pixel, bit 7 the rightmost |
| Set bit | The pixel is drawn |

The glyph of the code `c` starts at `font + c * 8`.
For example `A` (`0x41`) is `0C 1E 33 33 3F 33 33 00`.

Every code from 0 to 255 has a glyph, so a text routine never reads outside the font.
The ROM texts are Latin-1 strings ending with a 0 byte.

The ROM draws the glyphs at two sizes: 8 x 8 for the version line of the splash, and 16 x 16 (each pixel doubled) for the stop screens and the crash screen.
See [Boot ROM: splash](README.md#splash) and [Boot ROM: stop screens](README.md#stop-screens).

## Jingle

The jingle is an `N32T` FM track. Player 0 of the audio chip plays it during the splash, see [Boot ROM: jingle](README.md#jingle).
The track format is in [Audio: tracks](../console/audio.md#tracks).

### Placeholder

The committed `rom/assets/jingle.n32t` is a placeholder, made by `rom/tools/make_jingle.py`:

| Property | Value |
|----------|-------|
| Size | 192 bytes |
| Version, pitch mode | 1, semitones |
| Channels | 1 FM channel, no sample channel |
| Speed, tempo | 6 ticks per row, 125 BPM |
| Orders, patterns | 1 order, 1 pattern of 16 rows |
| Notes | C-4, E-4, G-4 and C-5 every 4 rows, key off at row 15 |
| Instrument | 1 `N32F` patch, algorithm 0 (4 → 3 → 2 → 1 → out): operator 2 modulates the carrier, operator 1. Operators 3 and 4 are silent (TL 127) |
| Loop | None: no position jump, the track ends by itself |
| Duration | About 1.9 s |

To make it again:

```bash
python3 rom/tools/make_jingle.py rom/assets/jingle.n32t
```

The script exits with 2 and prints a usage line if the number of arguments is not 1.

### Replacing the jingle

To use another sound, replace `rom/assets/jingle.n32t` and build again. The file must be:

- an `N32T` track with FM channels only;
- at most 64 KiB;
- without a loop: no position jump back, so the track ends by itself;
- with a length field at `+0x1C` equal to the file size.

The ROM copies the number of bytes given at `+0x1C` to Audio RAM offset 0, and later clears that many bytes, rounded up to 4 KiB.
A length that is not a multiple of 4 works: DMA channel 3 accepts any length, and the track check of the audio chip has no alignment rule.
The 64 KiB limit comes from the spec: it bounds the time of the clear (16 steps of 4 KiB). The ROM does not enforce it.
The build does not check these rules. A track that breaks them plays wrong, or makes the audio chip refuse it: the splash then has no sound.
The `rom_make_jingle` test checks the placeholder: the committed file must equal the output of `make_jingle.py`, and be at most 1 KiB. After a replacement, update `test_equals_the_script_output` and `test_at_most_1_kib` in `rom/tools/test_make_jingle.py`.

## Tests

The tests are in `rom/tools/test_make_assets.py` and `rom/tools/test_make_jingle.py`.

```bash
python3 -m pytest rom/tools
```

`python3 rom/tools/test_make_assets.py` also works, because the tests use `unittest`.
`ctest` runs the jingle tests as `rom_make_jingle`.

They check that:

- `logo.raw` is 57,400 bytes, its first byte is 0 (background) and at least 5% of the pixels are level 15;
- `font.raw` is 2,048 bytes, codes 0 to 31, 127 to 159 and the space are blank, and the glyphs of `A`, `a`, `é` (233) and `€` (164) are the expected ones;
- the command line creates the missing directories and both files;
- `jingle.n32t` has an `N32T` header with one FM channel and no sample channel, its length field equals the file size, it is at most 1 KiB and a multiple of 4, its instrument is an `N32F` patch, and it equals the script output;
- `make_jingle.py` writes the track.

## See also

- [Boot ROM](README.md)
- [Audio](../console/audio.md)
- [Building](../overview/building.md)
- [Documentation index](../README.md)
