import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from d3dc import collision, images, mapsegments, segment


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

        more = mapsegments.directory(5, segs, 1, (-1, -2, -3, 4, 5, 6), [b"b", b"A", b"a"],
                                     [[b"a"], [b"B", b"A"]], [(b"B", 1)], [1, 0, 1])
        self.assertEqual(more, d + struct.pack("<3H", 1, 0, 1))

    def test_start_of_each_difficulty(self):
        ent = b'{\n"classname" "info_player_start"\n%b"origin" "%d 0 0"\n}\n'
        one = ent % (b'"diff_0_nospawn" "1"\n"diff_2_nospawn" "1"\n', 5) + ent % (b'"diff_1_nospawn" "1"\n', 7)
        self.assertEqual(collision.player_starts(one), [(7, 0, 0), (5, 0, 0), (7, 0, 0)])
        self.assertEqual(collision.player_starts(ent % (b"", 3)), [(3, 0, 0)] * 3)

    def test_actors_go_with_the_camera(self):
        kv = [{b"name": b"relay", b"target": b"cam", b"target1": b"actor", b"target2": b"door"},
              {b"name": b"cam", b"cinematic": b"1"}, {b"name": b"actor", b"cinematic": b"1"}, {b"name": b"door"}]
        names = {d[b"name"]: i for i, d in enumerate(kv)}
        self.assertEqual(mapsegments.cast(kv, names, {1}), {1: {2}})

    def test_relays_are_where_they_are_triggered(self):
        kv = [{b"name": b"start", b"target1": b"r1", b"target2": b"far"}, {b"name": b"far", b"target": b"r3"},
              {b"name": b"r1", b"classname": b"trigger_relay", b"target": b"r2", b"target1": b"far"},
              {b"name": b"r2", b"classname": b"trigger_count", b"target": b"r1"},
              {b"name": b"r3", b"classname": b"trigger_relay"}]
        names = {d[b"name"]: i for i, d in enumerate(kv)}
        self.assertEqual(mapsegments.relays(kv, names, {0}), {2, 3})
        self.assertEqual(mapsegments.relays(kv, names, {1}), {4})
        self.assertEqual(mapsegments.relays(kv, names, {2, 3}), set())

    def test_what_rules_the_whole_map(self):
        for name in (b"atdm:location_settings", b"info_location", b"info_locationSeparator",
                     b"atdm:target_addobjectives", b"atdm:target_setobjective_state"):
            self.assertTrue(mapsegments.EVERYWHERE.match(name), name)
        for name in (b"atdm:target_set_frobable", b"info_player_start", b"atdm:ai_guard"):
            self.assertFalse(mapsegments.EVERYWHERE.match(name), name)

    def test_sky_is_everywhere(self):
        kv = [{b"classname": n} for n in (b"worldspawn", b"info_portalsky", b"func_static", b"light", b"func_static")]
        self.assertEqual(mapsegments.sky_things(kv, np.array([-1, 2, 2, 2, 5])), [1, 2])
        self.assertEqual(mapsegments.sky_things(kv[2:], np.array([-1, 2, 5])), [])

    def test_near(self):
        b = np.array([[0, 0, 0, 1, 1, 1], [60, 0, 0, 61, 1, 1], [np.nan] * 6], np.float32)
        door = np.array([10, 0, 0, 12, 1, 1], np.float32)
        self.assertEqual(list(mapsegments._near(b, [door], 48)), [True, True, False])
        self.assertEqual(list(mapsegments._near(b, [door], 9)), [True, False, False])


if __name__ == "__main__":
    unittest.main()


class PlannerTests(unittest.TestCase):
    def test_sealed_rooms_go_to_the_cheapest_part(self):
        # 0-1-2-3 in a row, 4 and 5 without portals
        proc = SimpleNamespace(num_areas=6, portals=[SimpleNamespace(areas=(i, i + 1)) for i in range(3)])
        segs = segment.plan(proc, {0: 90, 1: 10, 2: 40, 3: 10, 4: 45, 5: 5}, 100)
        parts = {tuple(s.areas): s.cost for s in segs}
        self.assertEqual(sum(parts.values()), 200)
        self.assertEqual(max(parts.values()), 105)      # not 90 + 45 + 5
        self.assertEqual(sorted(a for p in parts for a in p), list(range(6)))


class DDSTests(unittest.TestCase):
    def test_normal_map_with_two_channels(self):
        head = bytearray(128)
        head[:4] = b"DDS "
        struct.pack_into("<II", head, 12, 4, 4)
        struct.pack_into("<I4sI", head, 80, 4, b"ATI2", 0)
        flat = bytes([128, 127]) + bytes(6)                             # all the first value
        n = images.decode_dds(bytes(head) + flat * 2)
        self.assertEqual(n.shape, (4, 4, 4))
        self.assertTrue((abs(n[0, 0] - (128, 128, 255, 255)) < 1).all(), n[0, 0])
