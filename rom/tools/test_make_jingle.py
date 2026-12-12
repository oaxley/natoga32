import os
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import make_jingle  # noqa: E402

JINGLE = os.path.join(HERE, "..", "assets", "jingle.n32t")


class CommittedJingleTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(JINGLE, "rb") as f:
            cls.data = f.read()

    def test_header(self):
        self.assertEqual(self.data[0:4], b"N32T")
        self.assertEqual(self.data[4], 1)           # version
        self.assertEqual(self.data[6], 1)           # F: one FM channel
        self.assertEqual(self.data[7], 0)           # S: no sample channel

    def test_length_field_is_the_file_size(self):
        (length,) = struct.unpack_from("<I", self.data, 0x1C)
        self.assertEqual(length, len(self.data))

    def test_at_most_1_kib(self):
        self.assertLessEqual(len(self.data), 1024)
        self.assertEqual(len(self.data) % 4, 0)

    def test_instrument_is_an_fm_patch(self):
        (table,) = struct.unpack_from("<I", self.data, 0x18)
        (patch,) = struct.unpack_from("<I", self.data, table)
        self.assertEqual(self.data[patch:patch + 4], b"N32F")
        self.assertLessEqual(patch + 0x3C, len(self.data))

    def test_equals_the_script_output(self):
        self.assertEqual(self.data, make_jingle.jingle())


class CliTest(unittest.TestCase):
    def test_cli_writes_the_track(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = os.path.join(tmp, "jingle.n32t")
            result = subprocess.run(
                [sys.executable, os.path.join(HERE, "make_jingle.py"), out],
                check=True, capture_output=True,
            )
            self.assertEqual(result.stdout, b"")
            with open(out, "rb") as f:
                self.assertEqual(f.read(), make_jingle.jingle())


if __name__ == "__main__":
    unittest.main()
