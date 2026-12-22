import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import portals
from d3dc.visibility import visibility_masks


class LightingTests(unittest.TestCase):
    def test_baked_layout(self):
        lights = [(320, 0, 80, 1.35, 24000)]
        with tempfile.TemporaryDirectory() as tmp:
            raw, baked = Path(tmp)/"raw", Path(tmp)/"baked"
            source = portals.fork(True)
            portals.export_graph(source, raw, strips=True)
            portals.export_graph(source, baked, strips=True, lights=lights, pvs=True)
            for path in raw.glob("r*.bin"):
                old = path.read_bytes()
                new = (baked/path.name).read_bytes()
                tag, faces, count, *base = struct.unpack_from("<4sII3i", new)
                self.assertEqual(tag, b"DCA3")
                pos = 24 + count*6
                self.assertEqual(new[4:pos] + new[pos+count*2:], old[4:])
                for i in range(count):
                    delta = struct.unpack_from("<3H", new, 24+i*6)
                    x, y, z = ((a+b)/16 for a, b in zip(base, delta))
                    expected = .46 + 1.35/(1+((x-320)**2+y*y+(z-80)**2)/24000)
                    sample, = struct.unpack_from("<H", new, pos+i*2)
                    self.assertLessEqual(abs(sample/32768-expected), .5/32768)
            graph = (baked/"portals.bin").read_bytes()
            self.assertEqual(graph[4:-32], (raw/"portals.bin").read_bytes()[4:])
            self.assertEqual(graph[:4], b"DCP3")

    def test_custom_lights(self):
        light = (1, 0, 0, .5, 1)
        self.assertEqual(portals.bake_light((16, 0, 0), [light]*2), round(1.46*32768))
        self.assertEqual(portals.bake_light((16, 0, 0), [light]*4), 65535)

    def test_corridor(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/"rooms"
            portals.export(portals.corridor(), path, pvs=True, closed=[0])
            data = (path/"portals.bin").read_bytes()
            tag, count, a, b = struct.unpack_from("<4s3I", data)
            self.assertEqual((tag, a, b), (b"DCP3", 0, 1))
            self.assertEqual(len(data), 8+32*count+32)
            self.assertTrue(struct.unpack_from("<H", data, -32)[0] & 2)

    def test_detour_and_rejoining_paths(self):
        links = [(0, 1, 50, 0, 8, 0, 8, 0), (1, 2, 100, 40, 48, 0, 8, 0),
                 (2, 3, 150, 0, 8, 0, 8, 0)]
        masks = visibility_masks(links)
        self.assertFalse(masks[0] & 8 or masks[3] & 1)
        links.append((1, 2, 100, 0, 8, 0, 8, 1))
        masks = visibility_masks(links)
        self.assertTrue(masks[0] & 8 and masks[3] & 1)
