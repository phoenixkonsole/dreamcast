import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import area


class AreaTests(unittest.TestCase):
    def test_hall_layout(self):
        blob = area.encode(area.test_hall())
        tag, count = struct.unpack_from("<4sI", blob)
        self.assertEqual((tag, count), (b"DCA1", 624))
        self.assertEqual(len(blob), 8 + count * 40)

    def test_camera_offset(self):
        blob = area.encode(area.test_hall(), origin=(2, 1, 10))
        self.assertEqual(struct.unpack_from("<3f", blob, 8), (-130, -193, -75))
        self.assertEqual(struct.unpack_from("<I", blob, 44)[0], 0xff101a24)

    def test_missing_area(self):
        with self.assertRaises(ValueError):
            area.encode(area.test_hall(), number=99)

    def test_invalid_index(self):
        for index in (b"-1", b"4"):
            with self.assertRaises(ValueError):
                area.encode(area.test_hall().replace(b"0 1 2 0 2 3", b"0 1 2 0 2 " + index))

    def test_bad_origin(self):
        for x in (float("nan"), 1e8):
            with self.assertRaises(ValueError):
                area.encode(area.test_hall(), origin=(x, 0, 0))
