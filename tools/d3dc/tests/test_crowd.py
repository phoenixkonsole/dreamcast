import runpy
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
check = runpy.run_path(str(ROOT/"scripts/check-crowd.py"))["check"]


class CrowdTests(unittest.TestCase):
    def test_scale_disc(self):
        with tempfile.TemporaryDirectory() as tmp:
            basic = Path(tmp)/"basic"
            subprocess.run([sys.executable, str(ROOT/"tools/d3dc/portals.py"),
                            "--test-fork", "--crowd-hall", str(basic)], check=True)
            self.assertEqual((basic/"r00.bin").read_bytes()[:4], b"DCA2")
            out = Path(tmp)/"rooms"
            subprocess.run([sys.executable, str(ROOT/"tools/d3dc/portals.py"),
                            "--test-fork", "--crowd-hall", "--geometry-lod", str(out)],
                           check=True)
            self.assertTrue((out/"scale.flag").exists())
            data = (out/"r00.bin").read_bytes()
            tag, _, count, x = struct.unpack_from("<4sIIi", data)
            self.assertEqual(tag, b"DCA4")
            xs = [x+v[0] for v in struct.iter_unpack("<3H", data[24:24+6*count])]
            self.assertEqual((min(xs), max(xs)), (-176*16, 48*16))

    def test_schedule_and_limits(self):
        lines = []
        for n, peak in ((16, 5), (32, 7), (64, 13)):
            for mode in ("fixed", "adaptive", "staggered"):
                fixed = mode == "fixed"
                lines.append(f"[crowd] mode={mode} actors={n} frames=240 near=360 "
                             f"mid={600 if fixed else 300} far={(n-8)*(120 if fixed else 40)} "
                             f"peak={peak if mode == 'staggered' else n} update_us=300000 "
                             "update_p95_us=2000 update_max_us=3000 triangles=180000 "
                             "scene_peak=2000 total_us=4010000 p95_us=17000 max_us=20000")
        log = "\n".join(lines + ["[crowd] complete"])
        self.assertEqual(len(check(log)), 9)
        for invalid in (log.replace("peak=13 ", "peak=64 "), log.replace("near=360", "near=361"),
                        log.replace("scene_peak=2000", "scene_peak=3600"),
                        log.replace(lines[-1], ""), log.replace(lines[0], lines[1])):
            with self.assertRaises(ValueError):
                check(invalid)
