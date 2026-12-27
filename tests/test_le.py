"""Synthetic LE fixtures: no third-party executable or asset is required."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from inspect_le import inspect
from inspect_fixups import fixup_pages
from load_le import load


def fixture():
    """Two 16-byte pages, second page short; object has zero-filled tail."""
    h = 64
    b = bytearray(512)
    b[:2] = b'MZ'
    struct.pack_into('<I', b, 60, h)
    b[h:h+2] = b'LE'
    fields = {0x14: 2, 0x18: 1, 0x20: 1, 0x24: 40,
              0x28: 16, 0x2c: 4, 0x30: 20,
              0x40: 176, 0x44: 1, 0x48: 200,
              0x68: 208, 0x6c: 220, 0x80: 480}
    for pos, value in fields.items():
        struct.pack_into('<I', b, h+pos, value)
    struct.pack_into('<6I', b, h+176, 40, 0x10000, 3, 1, 2, 0)
    b[h+200:h+208] = bytes.fromhex('0000010000000200')
    struct.pack_into('<3I', b, h+208, 0, 3, 8)
    b[480:500] = bytes(range(20))
    return b


class LETests(unittest.TestCase):
    def test_header(self):
        info = inspect(fixture())
        self.assertEqual(info['pages'], 2)
        self.assertEqual(info['objects'][0]['size'], 40)

    def test_loader_zero_fill(self):
        _, image = load(fixture())[0]
        self.assertEqual(image, bytes(range(20)) + bytes(20))

    def test_fixup_boundaries(self):
        pages = fixup_pages(fixture())
        self.assertEqual([p['size'] for p in pages], [3, 5])
        self.assertEqual(pages[1]['offset'], pages[0]['offset'] + 3)

    def test_bad_header(self):
        with self.assertRaises(ValueError):
            inspect(b'LE')

    def test_nonmonotonic(self):
        b = fixture()
        struct.pack_into('<3I', b, 64+208, 0, 7, 5)
        with self.assertRaises(ValueError):
            fixup_pages(b)

    def test_section_overrun(self):
        b = fixture()
        struct.pack_into('<I', b, 64+208+8, 9)
        with self.assertRaises(ValueError):
            fixup_pages(b)

    def test_overlap(self):
        b = fixture()
        struct.pack_into('<I', b, 64+0x6c, 219)
        with self.assertRaises(ValueError):
            fixup_pages(b)

    def test_unsupported_page(self):
        b = fixture()
        b[64+203] = 1
        with self.assertRaises(ValueError):
            load(b)


if __name__ == '__main__':
    unittest.main()
