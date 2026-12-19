import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import make_font  # noqa: E402

GLYPH_BYTES = 32


class FontTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.font = make_font.font4bpp()

    def glyph(self, code):
        return self.font[code * GLYPH_BYTES:(code + 1) * GLYPH_BYTES]

    def test_size(self):
        self.assertEqual(len(self.font), 256 * 32)

    def test_space_is_blank(self):
        self.assertEqual(self.glyph(32), bytes(GLYPH_BYTES))

    def test_glyph_a_rows(self):
        # ROM 'A' row 1 = 0x1E: pixels x = 1..4 set (bit 0 = leftmost).
        # Pairs (x0,x1) (x2,x3) (x4,x5) (x6,x7), even x in the low nibble:
        # 0x10, 0x11, 0x01, 0x00.
        a = self.glyph(ord("A"))
        self.assertEqual(a[4:8], bytes([0x10, 0x11, 0x01, 0x00]))
        # row 2 = 0x33: pixels 0, 1, 4, 5 -> 0x11, 0x00, 0x11, 0x00
        self.assertEqual(a[8:12], bytes([0x11, 0x00, 0x11, 0x00]))
        # row 7 = 0x00
        self.assertEqual(a[28:32], bytes(4))

    def test_control_codes_blank(self):
        for code in list(range(0, 32)) + list(range(127, 160)):
            self.assertEqual(self.glyph(code), bytes(GLYPH_BYTES), code)

    def test_euro_not_empty(self):
        self.assertNotEqual(self.glyph(164), bytes(GLYPH_BYTES))

    def test_only_index_0_and_1(self):
        for b in self.font:
            self.assertIn(b & 0x0F, (0, 1))
            self.assertIn(b >> 4, (0, 1))

    def test_palette(self):
        self.assertEqual(make_font.palette(),
                         bytes([0x00, 0x00, 0xFF, 0xFF]) + bytes(28))


if __name__ == "__main__":
    unittest.main()
