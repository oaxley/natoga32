#!/usr/bin/env python3
"""Build the optional SDK font: the boot ROM 8x8 font as a 4 bpp text font.

Usage: make_font.py <outdir>
       make_font.py --check
Writes <outdir>/font8x8.bin (256 glyphs indexed by Latin-1 code, 8 rows of
4 bytes each, 32 bytes per glyph, left pixel of each pair in the low nibble,
set pixel = index 1, clear pixel = index 0) and <outdir>/font.pal (16 RGB565
little-endian entries: 0 = transparent, 1 = white 0xFFFF, the rest 0).
The glyphs come from rom/tools/make_assets.py (no copy). --check rebuilds
both files and compares them with the committed sdk/assets/ files: exit 1
on a difference.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
ASSETS = os.path.join(ROOT, "sdk", "assets")
sys.path.insert(0, os.path.join(ROOT, "rom", "tools"))

from make_assets import font_bytes  # noqa: E402

FONT_NAME = "font8x8.bin"
PAL_NAME = "font.pal"


def font4bpp():
    out = bytearray()
    for row in font_bytes():
        for x in range(0, 8, 2):
            lo = (row >> x) & 1
            hi = (row >> (x + 1)) & 1
            out.append(lo | (hi << 4))
    return bytes(out)


def palette():
    entries = [0, 0xFFFF] + [0] * 14
    return b"".join(e.to_bytes(2, "little") for e in entries)


def outputs():
    return {FONT_NAME: font4bpp(), PAL_NAME: palette()}


def check():
    ok = True
    for name, data in outputs().items():
        path = os.path.join(ASSETS, name)
        try:
            with open(path, "rb") as f:
                same = f.read() == data
        except OSError:
            same = False
        if not same:
            sys.stderr.write("make_font.py: %s is out of date\n" % path)
            ok = False
    return 0 if ok else 1


def main(argv):
    if len(argv) != 2:
        sys.stderr.write("usage: make_font.py <outdir> | --check\n")
        return 2
    if argv[1] == "--check":
        return check()
    outdir = argv[1]
    os.makedirs(outdir, exist_ok=True)
    for name, data in outputs().items():
        with open(os.path.join(outdir, name), "wb") as f:
            f.write(data)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
