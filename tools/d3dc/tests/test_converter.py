"""Converter tests with synthetic data only (no game data is needed or shipped)."""

from __future__ import annotations

import io
import os
import struct
import sys
import tempfile
import unittest
import zipfile

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

from d3dc import images, pipeline, pvr  # noqa: E402
from d3dc.materials import parse_materials  # noqa: E402
from d3dc.vfs import GameVFS  # noqa: E402

MTR = r"""
// synthetic test materials
table testTable { { 0, 1 } }

textures/test/wall
{
    qer_editorimage textures/test/wall_d.tga
    diffusemap  textures/test/wall_d.tga
    bumpmap     addnormals( textures/test/wall_local.tga, heightmap( textures/test/wall_h.tga, 4 ) )
    specularmap textures/test/wall_s
}

material textures/test/grate
{
    twosided
    {
        blend diffusemap
        map textures/test/grate_d
        alphaTest 0.5
    }
    {
        blend gl_one, gl_one
        map textures/test/glow
    }
}
"""


def png_bytes(arr: np.ndarray, fmt="PNG") -> bytes:
    b = io.BytesIO()
    Image.fromarray(arr.astype(np.uint8), "RGBA" if arr.shape[2] == 4 else "RGB").save(b, fmt)
    return b.getvalue()


def make_dxt1(w: int, h: int, c0: int, c1: int, bits: int) -> bytes:
    hdr = bytearray(128)
    hdr[:4] = b"DDS "
    struct.pack_into("<IIII", hdr, 4, 124, 0x1007, h, w)
    struct.pack_into("<II4s", hdr, 76, 32, 0x4, b"DXT1")
    blk = struct.pack("<HHI", c0, c1, bits)
    return bytes(hdr) + blk * ((w // 4) * (h // 4))


def build_fake_game(root: str, demo: bool = False) -> str:
    gd = os.path.join(root, "demo" if demo else "base")
    os.makedirs(gd)
    rng = np.random.default_rng(1)
    tex = {
        "textures/test/wall_d.tga": rng.integers(0, 255, (64, 128, 3)),
        "textures/test/wall_h.tga": np.repeat(np.linspace(0, 255, 64)[None, :, None], 64, 0).repeat(3, 2),
        "textures/test/wall_local.tga": np.full((64, 64, 3), [128, 128, 255]),
        "textures/test/grate_d.tga": np.dstack([rng.integers(0, 255, (32, 32, 3)),
                                                (rng.random((32, 32)) > .5) * 255]),
    }
    name = "demo00.pk4" if demo else "pak000.pk4"
    with zipfile.ZipFile(os.path.join(gd, name), "w") as z:
        z.writestr("materials/test.mtr", MTR)
        for n, a in tex.items():
            z.writestr(n, png_bytes(a.astype(np.uint8), "TGA"))
        # specular only as precompressed DDS, like many retail textures
        z.writestr("dds/textures/test/wall_s.dds", make_dxt1(16, 16, 0xFFFF, 0x0000, 0))
        z.writestr("maps/game/testmap.map", "Version 2\n")
    # later pak overrides earlier one
    with zipfile.ZipFile(os.path.join(gd, "pak001.pk4" if not demo else "demo01.pk4"), "w") as z:
        z.writestr("textures/test/glow.tga", png_bytes(np.full((16, 16, 3), 200), "TGA"))
    return gd


class MaterialTests(unittest.TestCase):
    def test_parse(self):
        mats = {m.name: m for m in parse_materials(MTR)}
        self.assertEqual(set(mats), {"textures/test/wall", "textures/test/grate"})
        wall = mats["textures/test/wall"]
        self.assertEqual(str(wall.map_of("diffusemap")), "textures/test/wall_d")
        bump = wall.map_of("bumpmap")
        self.assertEqual(bump.func, "addnormals")
        self.assertEqual(bump.leaf_images(), ["textures/test/wall_local", "textures/test/wall_h"])
        self.assertEqual(bump.args[1].args[1], 4.0)
        grate = mats["textures/test/grate"]
        self.assertIn("twosided", grate.flags)
        self.assertTrue(grate.stages[0].alpha_test)
        self.assertEqual(grate.stages[1].blend, "gl_one,gl_one")


class ImageTests(unittest.TestCase):
    def test_dxt1_decode(self):
        img = images.decode_dds(make_dxt1(8, 8, 0xF800, 0x001F, 0x55555555))  # all idx 1 -> blue
        self.assertEqual(img.shape, (8, 8, 4))
        self.assertTrue(np.allclose(img[0, 0], [0, 0, 255, 255]))

    def test_flat_heightmap_gives_up_normal(self):
        flat = np.full((16, 16, 4), 100, np.float32)
        n = images.heightmap_to_normal(flat, 4)
        self.assertTrue(np.all(n[:, :, 2] == 255))
        self.assertTrue(np.all(n[:, :, 0] == 128))

    def test_compressed_name(self):
        self.assertEqual(images.compressed_name("textures/a/b"), "dds/textures/a/b.dds")
        self.assertEqual(
            images.compressed_name("addnormals(textures/a/b_local, heightmap(textures/a/b_h, 4))"),
            "dds/addnormals/textures/a/b_local heightmap/textures a b_h 4.dds")


class PipelineTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()

    def tearDown(self):
        self.tmp.cleanup()

    def test_scan_and_flavour(self):
        gd = build_fake_game(self.tmp.name, demo=True)
        r = pipeline.scan(GameVFS(gd))
        self.assertEqual(r["flavour"], "demo")
        self.assertEqual(r["maps"], ["maps/game/testmap.map"])

    @unittest.skipUnless(os.environ.get("KOS_BASE") or os.environ.get("PVRTEX"), "pvrtex not available")
    def test_texture_conversion(self):
        gd = build_fake_game(self.tmp.name)
        out = os.path.join(self.tmp.name, "out")
        man = pipeline.convert_textures(GameVFS(gd), out, pvr.TexturePolicy(), log=lambda *_: None)
        self.assertEqual(man["missing"], [])
        self.assertEqual(man["failed"], {})
        t = man["textures"]
        self.assertEqual(t["textures/test/wall_d.dt"]["format"], "RGB565")
        self.assertEqual(t["textures/test/grate_d.dt"]["format"], "ARGB1555")
        bump = [v for v in t.values() if v["kind"] == "bump"]
        self.assertEqual(len(bump), 1)
        self.assertEqual(bump[0]["format"], "NORMAL")
        self.assertIn("textures/test/wall_s.dt", t)   # came from the DDS fallback
        self.assertIn("textures/test/glow.dt", t)     # from the second pak
        for name in t:
            self.assertTrue(os.path.getsize(os.path.join(out, "textures", name)) > 0)



PROC = b"""mapProcFile003
// synthetic test map
model { /* name = */ "_area0" /* numSurfaces = */ 1
/* surface 0 */ { "textures/test/wall" /* numVerts = */ 3 /* numIndexes = */ 3
( 0 0 0 0 0 0 0 1 ) ( 64 0 0 1 0 0 0 1 ) ( 0 64 0 0 1 0 0 1 )
0 1 2
}
}
model { "_area1" 0 }
interAreaPortals { /* numAreas = */ 2 /* numIAP = */ 1
/* iap 0 */ 4 0 1 ( 32 0 0 ) ( 32 64 0 ) ( 32 64 64 ) ( 32 0 64 )
}
nodes { 1
/* node 0 */ ( 1 0 0 -32 ) -1 -2
}
"""


class ProcTests(unittest.TestCase):
    def test_parse_proc(self):
        from d3dc import proc
        p = proc.parse_proc(PROC)
        self.assertEqual([m.name for m in p.areas()], ["_area0", "_area1"])
        a0 = p.areas()[0]
        self.assertEqual((a0.num_verts, a0.num_tris), (3, 1))
        self.assertEqual(a0.surfaces[0].verts[1, 0], 64.0)
        self.assertEqual(p.portals[0].areas, (0, 1))
        self.assertEqual(p.portals[0].points.shape, (4, 3))
        self.assertEqual((p.num_areas, p.num_nodes), (2, 1))
        st = proc.area_stats(p)
        self.assertEqual(st[0]["portals"], 1)



class SegmentTests(unittest.TestCase):
    def test_chain_is_split_at_portals(self):
        from d3dc import proc, segment
        # 6 areas in a chain 0-1-2-3-4-5 plus an isolated area 6
        portals = [proc.Portal((i, i + 1), np.zeros((4, 3), np.float32)) for i in range(5)]
        p = proc.ProcFile(models=[], portals=portals, num_areas=7, num_nodes=0, shadow_tris=0)
        cost = {i: 100 for i in range(6)}
        segs = segment.plan(p, cost, budget=300)
        self.assertEqual(len(segs), 2)
        self.assertTrue(all(sg.cost <= 300 for sg in segs))
        self.assertEqual(sorted(a for sg in segs for a in sg.areas), list(range(7)))
        for sg in segs:          # every segment is a contiguous run of the chain
            core = [a for a in sg.areas if a != 6]
            self.assertEqual(core, list(range(core[0], core[-1] + 1)))
        self.assertEqual(sum(sg.cut_portals for sg in segs), 2)  # one portal, seen from both sides

    def test_point_in_area(self):
        from d3dc import proc
        p = proc.parse_proc(PROC)
        self.assertEqual(list(p.point_in_area([[10, 0, 0], [50, 0, 0]])), [1, 0])


if __name__ == "__main__":
    unittest.main()


def test_stage_conditions():
    from d3dc.materials import parse_materials
    text = """x { diffusemap a
      { if ( parm11 > 0 ) blend add map a }
      { if ( global5 == 1 ) blend add map a }
      { if parm7 blend add map burn }
      { if ( parm7 == 0 && parm3 >= 1.0 ) blend add map lamp }
      { if ( time * 2 < 1.0 ) blend add map blink } }"""
    assert [str(s.image) for s in parse_materials(text)[0].stages] == ["a", "lamp", "blink"]
