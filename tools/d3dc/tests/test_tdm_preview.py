import io
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from zipfile import ZipFile, ZIP_DEFLATED

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import area
import tdm_preview as preview


class PreviewTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.out = Path(tmp.name) / "disc"
        self.package = ZipFile(io.BytesIO(), "w", ZIP_DEFLATED)
        self.addCleanup(self.package.close)
        proc = area.test_hall() + b" " + area.test_hall(True).split(b" ", 1)[1]
        self.package.writestr("Maps/Training/Hall.PROC", proc.replace(b"_area0", b"_area1", 1))
        self.package.writestr("../ignored.proc", b"")
        self.entries = preview.maps(self.package)
        self.world = preview.read_world(self.package, self.entries, "training/HALL")

    def test_two_rooms(self):
        self.assertEqual(list(self.entries), ["training/hall"])
        preview.export(self.world, [(1, 2, 1, 10), (0, 0, 0, 0)], self.out)
        first = (self.out / "area.bin").read_bytes()
        self.assertEqual(struct.unpack_from("<4sI3f", first), (b"DCA1", 624, -130, -193, -75))
        self.assertEqual((self.out / "area2.bin").read_bytes(), area.encode(area.test_hall(True)))

    def test_no_partial_output(self):
        for choices in ([], [(1, 0, 0, 0)] * 3, [(1, 0, 0, 0), (3, 0, 0, 0)]):
            with self.assertRaises(ValueError):
                preview.export(self.world, choices, self.out)
            self.assertFalse(self.out.exists())

    def test_preserve_existing_directory(self):
        self.out.mkdir()
        with self.assertRaises(FileExistsError):
            preview.export(self.world, [(1, 0, 0, 0)], self.out)

    def test_ambiguous_names(self):
        self.package.writestr("maps/training/hall.proc", b"")
        with self.assertRaises(ValueError):
            preview.maps(self.package)
