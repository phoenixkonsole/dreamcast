import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import portals


class PortalTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.out = Path(tmp.name) / "disc"
        self.data = portals.corridor()

    def test_shared_coordinates_and_door_flags(self):
        portals.export(self.data, self.out, (5, 6, 7), [0, 2])
        data = (self.out / "portals.bin").read_bytes()
        self.assertEqual(struct.unpack_from("<4sI", data), (b"DCP1", 3))
        self.assertEqual(list(struct.iter_unpack("<5fI", data[8:])), [
            (43, -38, 26, -55, 41, 1),
            (155, -38, 26, -55, 41, 0),
            (267, -38, 26, -55, 41, 1)])
        for i in range(4):
            room = (self.out / f"r{i:02}.bin").read_bytes()
            tag, n, x = struct.unpack_from("<4sIf", room)
            self.assertEqual(tag, b"DCA1")
            self.assertEqual(len(room), 8+40*n)
            self.assertGreater(n, 128)
            self.assertEqual(x, -69+112*i)

    def test_invalid_portals_do_not_create_output(self):
        for data in (self.data.replace(b"4 0 1 (48", b"4 0 2 (48"),
                     self.data.replace(b"4 0 1 (48", b"4 0 1 (49")):
            with self.assertRaises(ValueError):
                portals.export(data, self.out)
            self.assertFalse(self.out.exists())
        with self.assertRaises(ValueError):
            portals.export(self.data, self.out, closed=[3])
        self.assertFalse(self.out.exists())
