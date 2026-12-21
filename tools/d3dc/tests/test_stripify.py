import struct
import sys
import tempfile
import unittest
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import portals
from d3dc.stripify import order_faces, cache_order


def groups(blob):
    tag, count, size, *base = struct.unpack_from("<4sII3i", blob)
    assert tag == b"DCA2" and len(blob) == 24 + 6*size + 10*count
    end = 24 + 6*size
    vertices = [tuple(a+b for a, b in zip(base, v))
                for v in struct.iter_unpack("<3H", blob[24:end])]
    canonical = []
    for a, b, c, color in struct.iter_unpack("<3HI", blob[end:]):
        p = vertices[a], vertices[b], vertices[c]
        # A cyclic rotation is allowed, reversed winding is not.
        canonical.append((min(p, p[1:]+p[:1], p[2:]+p[:2]), color))
    return [Counter(canonical[i:i+8]) for i in range(0, count, 8)]


class StripTests(unittest.TestCase):
    def test_graph_and_chain_preserve_groups(self):
        with tempfile.TemporaryDirectory() as tmp:
            for writer, source in ((portals.export_graph, portals.fork(True)),
                                   (portals.export, portals.corridor())):
                raw = Path(tmp) / (writer.__name__ + "-raw")
                packed = Path(tmp) / writer.__name__
                writer(source, raw, indexed=True)
                writer(source, packed, strips=True)
                self.assertEqual((raw / "portals.bin").read_bytes(),
                                 (packed / "portals.bin").read_bytes())
                for path in raw.glob("r*.bin"):
                    data = (packed / path.name).read_bytes()
                    self.assertEqual(len(data), path.stat().st_size)
                    self.assertEqual(groups(data), groups(path.read_bytes()))

    def test_eight_faces_in_one_strip(self):
        p = [(i//2, i%2, 0) for i in range(10)]
        faces = [([p[i+(i%2)], p[i+1-(i%2)], p[i+2]], 0x887766) for i in range(8)]
        shuffled = faces[::2]+faces[1::2]
        result = list(order_faces(shuffled))
        self.assertEqual(result, list(order_faces(shuffled)))
        self.assertEqual(result[:2], [([p[2], p[0], p[1]], 0x887766), faces[1]])
        self.assertEqual(result[2:], faces[2:])

    def test_cache_conflicts(self):
        points = [(i, 0, 0) for i in range(66)]
        stream = points + [points[0], points[64], points[0]]
        faces = [(stream[i:i+3], 0) for i in range(0, len(stream), 3)]
        order = cache_order(faces)
        self.assertEqual(order, cache_order(faces))
        self.assertCountEqual(order, points)
        self.assertNotEqual(order.index(points[0]) % 64, order.index(points[64]) % 64)

    def test_seams_and_duplicates(self):
        a,b,c,d,e = (0,0,0),(1,0,0),(0,1,0),(1,1,0),(0,0,2)
        first = ([a,b,c], 0x112233)
        for other in (([c,b,d], 0x112234), ([c,b,e], 0x112233),
                      ([b,c,d], 0x112233), first):
            self.assertEqual(list(order_faces([first, other])), [first, other])
