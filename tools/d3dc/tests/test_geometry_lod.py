from collections import Counter
import math
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import portals
from d3dc.geometry_lod import simplify


def tile(x, y, color=1):
    a, b = (x, y, 0), (x+256, y, 0)
    c, d = (x+256, y+256, 0), (x, y+256, 0)
    return [([a, b, c], color), ([a, c, d], color)]


def boundary(points, faces):
    # Split edges into primitive grid segments. Opposite internal edges
    # cancel even when two adjacent surfaces use different tessellations.
    edges = Counter()
    for a, b, c, color in faces:
        tri = [points[i] for i in (a, b, c)]
        axis, = [j for j in range(3) if len({v[j] for v in tri}) == 1]
        for p, q in zip(tri, tri[1:]+tri[:1]):
            delta = [y-x for x, y in zip(p, q)]
            steps = math.gcd(*delta)
            step = [x//steps for x in delta]
            for _ in range(steps):
                end = tuple(x+y for x, y in zip(p, step))
                edges[color, axis, min(p, end), max(p, end)] += 1 if p < end else -1
                p = end
    return {k: v for k, v in edges.items() if v}


class GeometryLodTests(unittest.TestCase):
    def test_runs_and_seams(self):
        for dx, dy in [(256, 0), (0, 256)]:
            run = sum((tile(dx*i, dy*i) for i in range(5)), [])
            self.assertEqual(len(list(simplify(run))), 4)
        for other in (tile(256, 0, 2), tile(512, 0), tile(0, 0)):
            faces = tile(0, 0) + other
            self.assertEqual(list(simplify(faces)), faces)
        faces = tile(0, 0) + tile(256, 0)
        faces[-1][0][-1] = (256, 256, 1)
        self.assertEqual(list(simplify(faces)), faces)

    def test_fork_coverage(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)/"rooms"
            portals.export_graph(portals.fork(True), root, strips=True, lights=[], lod=True)
            for i in range(5):
                data = (root/f"r{i:02d}.bin").read_bytes()
                tag, near, count = struct.unpack_from("<4sII", data)
                self.assertEqual(tag, b"DCA4")
                pos = 24+count*6
                points = [tuple(x//128 for x in p) for p in struct.iter_unpack("<3H", data[24:pos])]
                far, flags = struct.unpack_from("<II", data, pos)
                self.assertEqual(flags, 1)
                self.assertLessEqual(4*far, 3*near)
                faces = list(struct.iter_unpack("<3HI", data[pos+8+2*count:]))
                self.assertEqual(len(faces), near+far)
                self.assertEqual(boundary(points, faces[:near]), boundary(points, faces[near:]))
