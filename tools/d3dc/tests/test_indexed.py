import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import portals


class IndexedTests(unittest.TestCase):
    def test_round_trip(self):
        with tempfile.TemporaryDirectory() as tmp:
            for writer, source in ((portals.export_graph, portals.fork(True)),
                                   (portals.export, portals.corridor())):
                raw = Path(tmp) / (writer.__name__ + "-raw")
                packed = Path(tmp) / writer.__name__
                writer(source, raw)
                writer(source, packed, indexed=True)
                self.assertEqual((raw / "portals.bin").read_bytes(),
                                 (packed / "portals.bin").read_bytes())
                for path in raw.glob("r*.bin"):
                    data = (packed / path.name).read_bytes()
                    tag, faces, count, *base = struct.unpack_from("<4sII3i", data)
                    self.assertEqual(tag, b"DCA2")
                    self.assertLess(count, faces * 3)
                    self.assertEqual(len(data), 24 + count * 6 + faces * 10)
                    end = 24 + count * 6
                    points = [tuple((a + b) / 16 for a, b in zip(base, v))
                              for v in struct.iter_unpack("<3H", data[24:end])]
                    decoded = bytearray(struct.pack("<4sI", b"DCA1", faces))
                    for a, b, c, color in struct.iter_unpack("<3HI", data[end:]):
                        decoded.extend(struct.pack("<9fI", *points[a], *points[b], *points[c], color))
                    self.assertEqual(decoded, path.read_bytes())

    def test_grid_limits(self):
        def encode(width):
            raw = struct.pack("<4sI9fI", b"DCA1", 1, 0, 0, 0, width, 0, 0, 0, 1, 0, 0)
            return portals.pack_indexed(raw)
        self.assertEqual(struct.unpack_from("<H", encode(4095.9375), 30)[0], 65535)
        self.assertEqual(struct.unpack_from("<H", encode(0.04), 30)[0], 1)
        for width in (4096, 0.02):
            with self.assertRaises(ValueError):
                encode(width)
