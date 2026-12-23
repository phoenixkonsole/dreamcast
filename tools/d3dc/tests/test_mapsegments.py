import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from d3dc import mapsegments


class SegmentDirectoryTests(unittest.TestCase):
    def test_hash_ignores_case(self):
        self.assertEqual(mapsegments.name_hash(b""), 0x811C9DC5)
        self.assertEqual(mapsegments.name_hash(b"a"), 0xE40C292C)     # published FNV-1a value
        self.assertEqual(mapsegments.name_hash(b"Door_1"), mapsegments.name_hash(b"door_1"))

    def test_layout(self):
        segs = [SimpleNamespace(areas=[0, 2]), SimpleNamespace(areas=[1])]
        d = mapsegments.directory(5, segs, 1, (-1, -2, -3, 4, 5, 6), [b"b", b"A", b"a"],
                                  [[b"a"], [b"B", b"A"]], [(b"B", 1)])
        self.assertEqual(struct.unpack_from("<4s4i", d), (b"DCS3", 5, 2, 1, 2))
        self.assertEqual(struct.unpack_from("<6f", d, 20), (-1, -2, -3, 4, 5, 6))
        self.assertEqual(struct.unpack_from("<5H", d, 44), (0, 1, 0, 0xFFFF, 0xFFFF))
        names = struct.unpack_from("<2I", d, 56)                      # after padding to 4 bytes
        self.assertEqual(names, tuple(sorted(map(mapsegments.name_hash, (b"a", b"b")))))
        # one bit per name and segment
        bits = [1 << names.index(mapsegments.name_hash(b"a")), 3]
        self.assertEqual(list(d[64:66]), bits)
        self.assertEqual(struct.unpack_from("<iHH", d, 66), (1, names.index(mapsegments.name_hash(b"b")), 1))

    def test_actors_go_with_the_camera(self):
        kv = [{b"name": b"relay", b"target": b"cam", b"target1": b"actor", b"target2": b"door"},
              {b"name": b"cam", b"cinematic": b"1"}, {b"name": b"actor", b"cinematic": b"1"}, {b"name": b"door"}]
        names = {d[b"name"]: i for i, d in enumerate(kv)}
        self.assertEqual(mapsegments.cast(kv, names, {1}), {1: {2}})

    def test_what_rules_the_whole_map(self):
        for name in (b"atdm:location_settings", b"info_location", b"info_locationSeparator",
                     b"atdm:target_addobjectives", b"atdm:target_setobjective_state"):
            self.assertTrue(mapsegments.EVERYWHERE.match(name), name)
        for name in (b"atdm:target_set_frobable", b"info_player_start", b"atdm:ai_guard"):
            self.assertFalse(mapsegments.EVERYWHERE.match(name), name)

    def test_near(self):
        b = np.array([[0, 0, 0, 1, 1, 1], [60, 0, 0, 61, 1, 1], [np.nan] * 6], np.float32)
        door = np.array([10, 0, 0, 12, 1, 1], np.float32)
        self.assertEqual(list(mapsegments._near(b, [door], 48)), [True, True, False])
        self.assertEqual(list(mapsegments._near(b, [door], 9)), [True, False, False])


if __name__ == "__main__":
    unittest.main()
