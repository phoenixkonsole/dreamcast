import math
import struct
import sys
from pathlib import Path
from types import SimpleNamespace

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from d3dc import collision, engine_maps, simplify, statics
from d3dc.materials import Material
from d3dc.proc import Model, ProcFile, Surface


def arch(rows=24, cols=8, radius=64.0):
    verts = [(radius * math.cos(math.pi * i / rows), 16.0 * j, radius * math.sin(math.pi * i / rows))
             for i in range(rows + 1) for j in range(cols + 1)]
    quads = [(i * (cols + 1) + j, i * (cols + 1) + j + 1, (i + 1) * (cols + 1) + j + 1, (i + 1) * (cols + 1) + j)
             for i in range(rows) for j in range(cols)]
    return verts, quads


def model(verts, rings, material=b"stone"):
    m = collision.Model(b"m", vertices=list(verts), edges=[(0, 0, 0, 0)], nodes=[(-1, 0.0)])
    edge = {}
    for r in rings:
        edges = []
        for a, b in zip(r, r[1:] + r[:1]):
            if (b, a) in edge:
                edges.append(-edge[b, a])
            else:
                edge[a, b] = len(m.edges)
                edges.append(len(m.edges))
                m.edges.append((a, b, 0, 1))
        n = simplify.ring_normal(verts, list(r))
        p = np.array([verts[v] for v in r])
        m.polygons.append(collision.Polygon(edges, (*n, float(np.dot(n, p[0]))), (*p.min(0), *p.max(0)), material))
    m.polygon_memory = collision.polygon_memory(m)
    return m


def check(m):
    """every polygon closed, wound as its plane says, inside its bounds"""
    for p in m.polygons:
        ends = [m.edges[abs(e)][:2] if e > 0 else m.edges[abs(e)][1::-1] for e in p.edges]
        assert all(a[1] == b[0] for a, b in zip(ends, ends[1:] + ends[:1]))
        ring = [m.vertices[a] for a, _ in ends]
        n = simplify.ring_normal(ring, list(range(len(ring))))
        assert np.dot(n, p.plane[:3]) > 0.999
        assert all(abs(np.dot(n, v) - p.plane[3]) < 0.1 for v in ring)
        assert np.allclose(np.array(ring).min(0), p.bounds[:3]) and np.allclose(np.array(ring).max(0), p.bounds[3:])
    assert m.polygon_memory == sum(60 + 4 * (len(p.edges) - 1) for p in m.polygons)


def test_an_arch_keeps_its_shape_with_fewer_polygons():
    verts, quads = arch()
    m = model(verts, [list(q) for q in quads])
    out = collision.flatten_curves(m)
    check(out)
    assert len(out.polygons) < len(m.polygons) / 4
    assert max(v[2] for v in out.vertices) > 60 and min(v[0] for v in out.vertices) < -63
    assert all(abs(math.hypot(v[0], v[2]) - 64) < 0.01 for v in out.vertices)
    assert out.polygons[0].material == b"stone"


def test_a_flat_grid_becomes_one_polygon():
    verts = [(8.0 * i, 8.0 * j, 0.0) for i in range(9) for j in range(9)]
    tris = [t for i in range(8) for j in range(8) for a in [i * 9 + j] for t in ((a, a + 9, a + 10), (a, a + 10, a + 1))]
    left = simplify.collapse(verts, tris, 1.0)
    rings = simplify.polygons(verts, left)
    assert len(rings) == 1 and sorted(verts[v][:2] for v in rings[0]) == [(0, 0), (0, 64), (64, 0), (64, 64)]


def test_sacks_become_boxes_and_arches_stay():
    ball, rings = [], []
    for i in range(9):
        for j in range(16):
            a, b = math.pi * i / 8, 2 * math.pi * j / 16
            ball.append((100 + 20 * math.sin(a) * math.cos(b), 20 * math.sin(a) * math.sin(b), 20 * math.cos(a)))
    for i in range(1, 7):
        for j in range(16):
            rings.append([i * 16 + j, (i + 1) * 16 + j, (i + 1) * 16 + (j + 1) % 16, i * 16 + (j + 1) % 16])
    for s in (1, -1):       # the caps
        ring = [(16 if s == 1 else 7 * 16) + j for j in range(16)][::s]
        rings.append(ring)
    verts, quads = arch(radius=36.0, cols=4)
    n = len(ball)
    m = model(ball + verts, rings + [[v + n for v in q] for q in quads])
    out = collision.coarsen(m)
    check(out)
    assert len(out.polygons) == 6 + len(quads)


def test_find_takes_only_what_never_changes():
    ents = [{"classname": "worldspawn"},
            {"classname": "func_static", "name": "a", "model": "models/x.lwo", "origin": "10 0 0", "skin": "red"},
            {"classname": "func_static", "name": "b", "model": "models/x.lwo", "origin": "0 0 0", "gui": "guis/x.gui"},
            {"classname": "func_static", "name": "c", "model": "c", "origin": "0 0 0"},
            {"classname": "func_static", "name": "d", "model": "d", "origin": "0 0 0"},
            {"classname": "func_static", "name": "e", "model": "e", "origin": "0 0 0", "solid": "0"},
            {"classname": "trigger", "name": "t", "target": "c"}]
    raw = b"Version 2\n" + b"".join(
        b"// entity\n{\n" + b"".join(b'"%s" "%s"\n' % (k.encode(), v.encode()) for k, v in e.items()) + b"}\n" for e in ents)
    tri = np.array([[0, 0, 0, 0, 0, 0, 0, 1], [8, 0, 0, 1, 0, 0, 0, 1], [0, 8, 0, 0, 1, 0, 0, 1]], np.float32)
    idx = np.array([0, 1, 2], np.int32)
    proc = ProcFile([Model(n, [Surface("wood", tri, idx)]) for n in ("c", "d", "e")], [], 2, 1, 0,
                    np.array([[1, 0, 0, -5]], np.float32), np.array([[-1, -2]], np.int32))
    files = {"maps/m.script": b"void main() { $d.hide(); }", "skins/s.skin": b'skin red { "wood" "painted" }'}
    vfs = SimpleNamespace(read=files.__getitem__, exists=files.__contains__,
                          files=lambda p, e: [SimpleNamespace(name=n) for n in files if n.startswith(p) and n.endswith(e)])
    dsm = b"DSM1" + bytes(24) + struct.pack("<3i", 1, 0, 4) + b"wood" + bytes(24) + struct.pack("<2i", 3, 3)
    dsm += b"".join(v.tobytes() + b"\xff" * 4 for v in tri) + struct.pack("<3H", 0, 1, 2)
    import tempfile
    with tempfile.TemporaryDirectory() as d:
        Path(d, "models").mkdir()
        Path(d, "models/x.lwo.dsm").write_bytes(dsm)
        found = statics.find(vfs, "maps/m", raw, proc, d, {"wood": Material("wood", ""), "painted": Material("painted", "")})
        assert statics.find(vfs, "maps/m", raw, proc, d, {"wood": Material("wood", "", gui="entity")}) != found
    assert [s.name for s in found] == ["a", "e"]
    a, e = found
    assert a.solid and not e.solid and e.inline and not a.inline
    assert a.surfaces[0].material == "painted" and a.bounds.tolist() == [10, 0, 0, 18, 8, 0]
    assert a.areas == {0} and e.areas == {1}      # by the middle of the triangle
    assert list(a.split(proc)) == [0]
    data = statics.write_dcl([a])
    assert data[:4] == b"DCL1" and struct.unpack_from("<3i", data, 4) == (1, 1, 12)
    assert struct.unpack_from("<i12f", data, 28) == (0, 10, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1)


def test_merged_models_leave_the_proc_file():
    raw = (b'mapProcFile003\nmodel { "door" 0 }\nmodel { "beam" 0 }\n'
           b"interAreaPortals { 1 0 }\nnodes { 0 }\n")
    out, st = engine_maps.strip_proc(raw, set(), {b"beam"})
    assert b"door" in out and b"beam" not in out and st["models"] == 2
