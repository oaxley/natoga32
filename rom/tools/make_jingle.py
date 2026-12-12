#!/usr/bin/env python3
"""Build the placeholder boot jingle: an N32T FM track (10 3.9).

Usage: make_jingle.py <output>
Writes a track the audio chip's player 0 plays during the splash (14 3.2):
pitch mode 0, one FM channel, no sample channel, speed 6, 125 BPM, one order,
one pattern of 16 rows (C-4, E-4, G-4, C-5 every 4 rows, key off at row 15)
and one FM instrument (a simple 4-operator N32F patch, 10 3.7: operator 2
modulates operator 1, operators 3 and 4 are silent). There is no
position jump: the track ends by itself after about 1.9 s.

The output is committed as rom/assets/jingle.n32t; the user may replace it
with any N32T FM track of at most 64 KiB.
"""
import struct
import sys

TRACK_HEADER_SIZE = 0x20
CELL_SIZE = 5
CELL_KEY_OFF = 97
CELL_VOLUME_NONE = 255

SPEED = 6
BPM = 125
ROWS = 16
PAN_CENTRE = 128

# cell notes: 1-96 = C-0 to B-7, so C-4 = 49
C4, E4, G4, C5 = 49, 53, 56, 61
MELODY = {0: C4, 4: E4, 8: G4, 12: C5, 15: CELL_KEY_OFF}


def align4(data):
    return data + bytes(-len(data) % 4)


def fm_patch():
    """N32F, algorithm 0 (4->3->2->1->out): operator 2 modulates the carrier
    operator 1; operators 3 and 4 are silent (TL 127)."""
    def op(mul, tl, ar, d1r, d2r, d1l, rr):
        # waveform, MUL, DT, TL, AR, D1R, D2R, D1L, RR, KS, AM, reserved
        return bytes((0, mul, 0, tl, ar, d1r, d2r, d1l, rr, 0, 0, 0))

    header = b"N32F" + bytes((1, 0, 0, 0, 0, 0, 0, 0))   # version, algo 0, no feedback, LFO, macros
    ops = (op(1, 0, 31, 6, 2, 3, 7)                     # operator 1: carrier
           + op(2, 36, 31, 10, 4, 6, 7)                 # operator 2: modulator, a soft bell
           + op(1, 127, 31, 0, 0, 0, 15)                # operator 3: silent
           + op(1, 127, 31, 0, 0, 0, 15))               # operator 4: silent
    return header + ops


def jingle():
    pans = align4(bytes((PAN_CENTRE,)))
    orders = align4(bytes((0,)))
    order_offset = TRACK_HEADER_SIZE + len(pans)
    pattern_offset = order_offset + len(orders)
    instrument_offset = pattern_offset + 8
    pattern_data_offset = instrument_offset + 4

    cells = bytearray()
    for row in range(ROWS):
        note = MELODY.get(row, 0)
        instrument = 1 if 0 < note < CELL_KEY_OFF else 0
        cells += bytes((note, instrument, CELL_VOLUME_NONE, 0, 0))
    cells = align4(bytes(cells))
    patch_offset = pattern_data_offset + len(cells)
    patch = fm_patch()
    length = patch_offset + len(patch)

    header = b"N32T" + struct.pack(
        "<BBBBBBHHHIIII",
        1,              # version
        0,              # pitch mode: semitones
        1,              # FM channels
        0,              # sample channels
        SPEED,
        BPM,
        1,              # orders
        1,              # patterns
        1,              # instruments
        order_offset,
        pattern_offset,
        instrument_offset,
        length,
    )
    pattern_table = struct.pack("<IHH", pattern_data_offset, ROWS, 0)
    instrument_table = struct.pack("<I", patch_offset)
    data = header + pans + orders + pattern_table + instrument_table + cells + patch
    assert len(data) == length
    return data


def main(argv):
    if len(argv) != 2:
        sys.stderr.write("usage: make_jingle.py <output>\n")
        return 2
    with open(argv[1], "wb") as f:
        f.write(jingle())
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
