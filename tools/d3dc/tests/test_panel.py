import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import panel


class PanelTests(unittest.TestCase):
    def test_table(self):
        data = panel.material_table(5)
        self.assertEqual(data[:4], b"DCM1")
        self.assertEqual(len(data), 36)
        for i, pair in enumerate(struct.iter_unpack("BB", data[4:])):
            self.assertEqual(pair, (i, i+16 if i < 5 else i))
        self.assertEqual(panel.material_table(16)[-2:], bytes([15, 31]))

    @unittest.skipUnless(os.environ.get("KOS_BASE") or os.environ.get("PVRTEX"), "requires pvrtex")
    def test_lod_export(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            subprocess.run([sys.executable, str(ROOT/"panel.py"), str(root/"panel.dt"),
                            "--room-panels", "1", "--size", "256", "--lod-size", "128",
                            "--mipmaps"], check=True, stdout=subprocess.DEVNULL)
            self.assertEqual((root/"mats.bin").read_bytes(), panel.material_table(1))
            for name, size in (("r00.dt", 256), ("r16.dt", 128)):
                data = (root/name).read_bytes()
                self.assertEqual(struct.unpack_from("<HH", data, 12), (size, size))
                self.assertTrue(data[19] & 128)
