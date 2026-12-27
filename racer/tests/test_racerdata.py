"""(c) 2026 Pascal Papara. MIT licence, see ../LICENSE."""
import os
import struct
import sys

import numpy as np
import pytest

sys.path[:0] = [os.path.join(os.path.dirname(__file__), "../tools"), os.path.dirname(__file__)]
import sample  # noqa: E402
from racerdata import archive, convert, disc, dof, ini, line, mesh, shader, texture  # noqa: E402


@pytest.fixture(scope="module")
def made(tmp_path_factory):
    base = tmp_path_factory.mktemp("racer")
    names = disc.build(disc.find(sample.write(str(base / "in" / "racer0.5.0")).rsplit(os.sep, 1)[0]), str(base / "out"), lambda s: None)
    return str(base / "out"), names


def parts(path):
    d = open(path, "rb").read()
    magic, size, n, tex = struct.unpack_from("<4I", d)
    assert magic == 0x31435052 and size == len(d) and tex == os.path.getsize(path[:-3] + "TEX")
    out = {}
    for i in range(n):
        tag, at, length, count = struct.unpack_from("<4s3I", d, 16 + 16 * i)
        assert not at % 32 and at + length <= size
        out[tag.decode()] = (d[at:at + length], count)
    return out


def test_ini():
    t = ini.parse(b"a\n{\n x=1.5 ; note\n b\n {\n  y=2 3\n }\n}\nc~a\n{\n x=7\n}\n")
    assert t.num("a.x") == 1.5 and t.nums("a.b.y", 3) == [2, 3, 0]
    assert t.num("c.x") == 7 and t.num("c.b.y") == 2 and t.num("a.x") == 1.5
    assert t.text("a.none", "?") == "?"


def test_ini_of_later_versions():
    car = ini.parse(b"susp_rear\n{\n\t y=.5\n}\nsusp2~susp_rear\nshifting ; note\n{\n\tup=6000 ; rpm\n up=1\n}\nlinearity=.25\n{\n x=1\n}\n")
    assert car.num("susp2.y") == .5 and car.num("shifting.up") == 6000 and car.num("linearity") == .25
    plain = ini.write(car)
    assert "\t" not in plain and ";" not in plain and "~" not in plain and ini.parse(plain.encode()) == car


def test_settings_that_stop_the_engine():
    base = ini.parse(b"engine\n{\n braking_coeff=10\n start_rpm=990\n starter_torque=90\n}\n")
    car = ini.parse(b"engine\n{\n inertia\n {\n  engine=0\n }\n}\naccelerate_out\n{\n smp0\n {\n  sample=wind.wav\n  natural=50\n  max=9000\n }\n"
                    b" smp1\n {\n  sample=hi.wav\n  natural=8000\n  min=1000\n  max=9000\n }\n}\n")
    out = ini.parse(disc.settings(ini.write(car).encode(), base, lambda name: name.endswith(".wav") and name != "engine.wav"))
    assert out.num("engine.inertia.engine") > 0 and out.num("engine.starter_torque") > 165
    assert out.text("engine.sample") == "hi.wav" and out.num("engine.sample_rpm") == 8000


def test_shader():
    s = shader.read(b"shader_Tree~base\n{\n cull=none\n layer0\n {\n  map=pics\\tree.tga\n  alphafunc=greater 128\n }\n}\n"
                    b"shader_paint\n{\n layer0\n {\n  map=$trackenvmap\n }\n layer1\n {\n  map=body.tga\n  blendfunc=one src_alpha\n }\n}\n")
    assert s["tree"].picture.endswith("tree.tga") and s["tree"].look == texture.HOLES and s["tree"].twosided
    assert s["paint"].picture == "body.tga" and s["paint"].shiny and s["paint"].look == texture.SOLID


def test_pictures_fit(tmp_path):
    for i in range(6):
        sample._picture(str(tmp_path / f"p{i}.bmp"), (256, 256), (9 * i, 0, 0))
    tex = convert.Textures(convert.Folder(str(tmp_path)), room=60000)
    assert [tex.add(f"p{i}.bmp") for i in range(6)] == list(range(6)) and tex.add("P0.BMP") == 0
    tex.finish()
    assert len(tex.info) == 6 and len(tex.data) <= 60000


def test_archive():
    # "ab", then three letters from two back, then a run of 16 x
    piece = b"\0" + struct.pack(">H", 0b0011 << 12) + b"ab" + bytes([0, 2 << 4]) + bytes([0, 0, 0, ord("x")])
    body = b"AR\0\0D" + struct.pack("<H", len(piece)) + piece + struct.pack("<H", 0)
    data = body + b"One.DOF\0" + struct.pack("<2i", 4, 21) + struct.pack("<i", len(body))
    assert archive.read(data) == {"one.dof": b"ababa" + b"x" * 16}
    with pytest.raises(ValueError):
        archive.read(b"nothing at all")


def test_texture_is_twiddled():
    px = np.zeros((16, 16, 4), np.uint8)
    px[..., 3] = 255
    px[:8, 8:] = 255, 0, 0, 255                         # top right red
    px[8:, :8] = 0, 0, 255, 255                         # bottom left blue
    data, side, kind = texture.encode(px, texture.SOLID, 16)
    assert (side, kind) == (16, texture.F565) and not len(data) % 32
    book = np.frombuffer(data, "<u2", 1024).reshape(256, 4)
    at = 2048 + 1 + 1 + 4 + 16
    def block(x, y):
        n = sum((y >> b & 1) << 2 * b | (x >> b & 1) << 2 * b + 1 for b in range(3))
        return set(book[data[at + n]].tolist())
    assert block(6, 1) == {0xF800} and block(1, 6) == {0x001F} and block(1, 1) == {0} and block(6, 6) == {0}


def test_holes_of_bmp(tmp_path):
    folder = sample.write(str(tmp_path / "r"))
    px, look = texture.load(open(os.path.join(folder, "data/tracks/ring/tree.bmp"), "rb").read())
    assert look == texture.HOLES
    data, _, kind = texture.encode(px, look, 64)
    words = np.frombuffer(data, "<u2", 1024)
    assert kind == texture.F1555 and not any((w & 0x7C1F) == 0x7C1F for w in words)      # no pink edges


def test_strips_keep_triangles():
    rng = np.random.default_rng(3)
    n = 12
    tri = np.array([t for y in range(n) for x in range(n) for a in [y * (n + 1) + x]
                    for t in ((a, a + 1, a + n + 1), (a + 1, a + n + 2, a + n + 1)) if rng.random() < .9])
    turned = lambda t: min(tuple(t[k:] + t[:k]) for k in range(3))
    want = sorted(turned([int(v) for v in t]) for t in tri)
    got, row, flat = [], [], mesh.strips(tri)
    for v in flat:
        row.append(v & 0x7FFF)
        if v & mesh.END:
            got += [turned([row[i + 1], row[i], row[i + 2]] if i & 1 else row[i:i + 3]) for i in range(len(row) - 2)]
            row = []
    assert sorted(got) == want and not row and len(flat) < 2 * len(tri)


def test_simplify():
    a = np.linspace(0, 2 * np.pi, 25)
    ball = lambda i, k: [np.sin(a[k] / 2) * np.cos(a[i]), np.cos(a[k] / 2), np.sin(a[k] / 2) * np.sin(a[i])]
    rows = np.array([ball(*c) for i in range(24) for k in range(24)
                     for c in ((i, k), (i, k + 1), (i + 1, k + 1), (i, k), (i + 1, k + 1), (i + 1, k))])
    less = mesh.simplify(rows, rows, 200)
    size = np.linalg.norm(less, axis=1)
    assert 150 <= len(less) // 3 <= 200 and size.min() > .9 and size.max() < 1.01
    mid = less.reshape(-1, 3, 3).mean(1)
    assert np.linalg.norm(mid, axis=1).min() > .75      # no holes through the middle


def test_way_round():
    a = np.linspace(0, 2 * np.pi, 41)
    edges = np.stack([np.stack([np.cos(a) * r, 0 * a, np.sin(a) * r], 1) for r in (95, 105)], 1)
    way = line.path(edges)
    assert len(way) == 40 and abs(np.abs(way[:, 5]).mean() - 1 / 100) < .002
    assert np.all(way[:, 6] < np.sqrt(line.GRIP * 110)) and way[-1, 7] > 580
    times = np.array([[edges[i, 0], edges[i, 1]] for i in (5, 15, 30)])
    assert not line.turned(way, times) and line.turned(way, times[::-1])
    grid = line.places(edges, 5.0, 4)
    d = np.linalg.norm(grid[:, 0], axis=1)
    assert np.all((d > 96) & (d < 104)) and np.allclose(np.linalg.norm(grid[:, 0] - grid[:, 1], axis=1), 4, atol=.3)


def test_disc(made):
    folder, names = made
    assert open(os.path.join(folder, "INDEX.TXT")).read() == "T00 1 Test Ring\nC00 0 Box\n"
    assert {"data/cars/C00/car.ini", "data/cars/default/car.ini", "racer.ini", "COMMON.PAK", "SHIFT.WAV"} <= set(names)
    t = parts(os.path.join(folder, "T00", "DATA.PAK"))
    assert t["SPLI"][1] == 33 and t["PATH"][1] == 32 and t["TIME"][1] == 3 and t["GRID"][1] == 8 and t["HTRI"][1] == 66
    tri = np.frombuffer(t["HTRI"][0], [("v", "<u2", 3), ("surface", "u1"), ("flags", "u1")])
    assert set(map(tuple, tri[["surface", "flags"]].tolist())) == {(0, 3), (1, 1)}       # the meadow carries, but is no wall
    x, z, cell, nx, nz = struct.unpack_from("<3f2i", t["HGRI"][0])
    start = np.frombuffer(t["HGRI"][0], "<u4", offset=20)
    refs = np.frombuffer(t["HLIS"][0], "<u4")
    here = int((0 - z) // cell) * nx + int((100 - x) // cell)
    found = refs[start[here]:start[here + 1]]
    assert found[0] & 0x40000000 and {64, 65} & set(found.tolist())        # the smooth road comes first
    c = parts(os.path.join(folder, "data/cars/C00/DATA.PAK"))
    files = [c["PART"][0][i * 56:i * 56 + 24].split(b"\0")[0].decode() for i in range(c["PART"][1])]
    assert files[0] == "body.dof" and "wheel.dof" in files
    assert parts(os.path.join(folder, "COMMON.PAK"))["FONT"][1] == 95


def test_index_fits(made):
    t = parts(os.path.join(made[0], "T00", "DATA.PAK"))
    index = np.frombuffer(t["INDX"][0], "<u2")
    for i in range(t["BATC"][1]):
        first, count, at, n = struct.unpack_from("<4I", t["BATC"][0], i * 48 + 16)
        assert (index[at:at + n] & 0x7FFF).max() < count <= 4096 and index[at + n - 1] & 0x8000
        assert first + count <= t["VERT"][1]


def test_dof_of_later_versions():
    data = sample.dof("a", "a.tga", sample.quad((0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)))
    longer = data.replace(b"GEND", b"XTRA" + struct.pack("<i", 3) + b"abcGEND" + bytes(4))
    a, b = dof.read(data), dof.read(longer)
    assert len(a) == len(b) == 1 and np.array_equal(a[0].pos, b[0].pos)


def test_hilltop():
    x = np.arange(0, 400, 10.0)
    hill = lambda h: np.stack([np.column_stack([x, h * np.exp(-((x - 200) / 25) ** 2), np.full(len(x), z)]) for z in (0, 9)], 1)
    assert line.path(hill(6))[:, 6].min() < line.path(hill(0))[:, 6].min() - 10


def test_damaged():
    with pytest.raises(ValueError):
        dof.read(b"DOF1\0\0\0\0MATS")
    with pytest.raises(ValueError):
        dof.read(b"something")
