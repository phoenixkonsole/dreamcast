"""The importer with files made here, in the formats of the game; and with a real demo, when NFSU_DEMO names its folder or archive."""
import io
import os
import struct
import sys
import zipfile

import numpy as np
import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "..", "tools"), os.path.join(HERE, "..", "..", "redline", "tools")]
from sdata import bundle, cars, city, make, own, pack, pictures, sound  # noqa: E402
from sdata.source import Source  # noqa: E402


def chunk(number, body):
    return struct.pack("<II", number, len(body)) + body


def packed(b):
    """JDLZ with nothing but plain bytes"""
    out = b"\0\0" + b[:8] + b"".join(b"\0" + b[i:i + 8] for i in range(8, len(b), 8))
    return b"JDLZ\x02\x10\0\0" + struct.pack("<II", len(b), len(out) + 16) + out


def shape(name, pics, v, tris):
    """a solid with corners of 36 bytes"""
    v = np.asarray(v, "<f4")
    head = bytearray(148) + name.encode() + b"\0" * (4 - len(name) % 4)
    struct.pack_into("<I", head, 16, bundle.key_of(name))
    struct.pack_into("<3f", head, 32, *v.min(0))
    struct.pack_into("<3f", head, 48, *v.max(0))
    corners = b"".join(struct.pack("<6f4B2f", *p, 0, 0, 1, 10, 20, 30, 255, p[0] / 8, p[1] / 8) for p in v)
    group = np.zeros(1, bundle.GROUP)
    group["n"] = 3 * len(tris)
    mesh = bytearray(64)
    struct.pack_into("<I", mesh, 52, len(v))
    parts = chunk(0x134900, bytes(mesh)) + chunk(0x134B01, b"\x11" * 8 + corners) + chunk(0x134B02, group.tobytes()) + chunk(0x134B03, np.array(tris, "<u2").tobytes())
    return chunk(bundle.SOLID, chunk(bundle.HEAD, bytes(head)) + chunk(bundle.NAMES, b"".join(struct.pack("<II", p, 0) for p in pics)) + chunk(bundle.MESH, parts))


def picture(key, w, h, kind, data, palette=b"", use=0, mix=0):
    info = bytearray(124)
    info[12:16] = b"TEST"
    struct.pack_into("<9I", info, 36, key, 0, 0, 0, len(data), len(data), len(palette), 0, w | h << 16)
    info[85], info[86] = use, mix
    kinds = bytearray(32)
    kinds[20:24] = kind
    return chunk(bundle.PICTURES, chunk(0xB3310000, chunk(0x33310004, bytes(info)) + chunk(0x33310005, bytes(kinds))) + chunk(0xB3320000, chunk(0x33320002, data + palette)))


def section(number, kinds, places):
    k = b"".join(struct.pack("<18I", *keys, *[0] * (18 - len(keys))) for keys in kinds)
    p = np.zeros(len(places), city.PLACE)
    for e, (kind, x, y, z) in zip(p, places):
        e["kind"], e["at"], e["turn"] = kind, (x, y, z), np.eye(3).reshape(-1) * 8192
    return chunk(bundle.SECTION, chunk(bundle.SECTION_HEAD, bytes(12) + struct.pack("<I", number)) + chunk(bundle.SECTION_KINDS, k) + chunk(bundle.SECTION_PLACES, p.tobytes()))


def test_unpack():
    b = bytes(range(256)) * 5
    assert bundle.unpack(packed(b)) == b and bundle.unpack(b"plain") == b"plain"
    # "a", then nine from one back
    one = b"JDLZ\x02\x10\0\0" + struct.pack("<II", 10, 0) + bytes((0b10, 0b1)) + b"a" + bytes((0x00, 6))
    assert bundle.unpack(one) == b"a" * 10
    with pytest.raises(bundle.FormatError):
        bundle.unpack(packed(b)[:-400])
    with pytest.raises(bundle.FormatError):                 # from before the start
        bundle.unpack(b"JDLZ\x02\x10\0\0" + struct.pack("<II", 10, 0) + bytes((0b1, 0b1, 5, 5)))


def test_shapes_and_pictures():
    red, blue = 0xF800, 0x001F
    dxt = struct.pack("<HHI", red, blue, 0b0100) * 4
    b = shape("XB_THING", [7, 8], [(0, 0, 0), (4, 0, 0), (0, 4, 2)], [(0, 1, 2)]) + picture(7, 8, 8, b"DXT1", dxt, use=1) + \
        picture(8, 4, 2, b"\x29\0\0\0", bytes((0, 1, 2, 3, 0, 0, 0, 0)), bytes((1, 2, 3, 255)) + bytes(1020), mix=2)
    s, = bundle.solids(b)
    assert (s.name, list(s.pics), s.tris.tolist()) == ("XB_THING", [7, 8], [[0, 1, 2]]) and s.high.tolist() == [4, 4, 2]
    assert s.col[0].tolist() == [30, 20, 10, 255]
    p, q = bundle.pictures(b)
    a = p.rgba()
    assert a.shape == (8, 8, 4) and a[0, 0].tolist() == [255, 0, 0, 255] and a[0, 1].tolist() == [0, 0, 255, 255]
    assert q.rgba()[0, 0].tolist() == [3, 2, 1, 255] and pictures.kind_of(q)[0] == pictures.LIGHT and pictures.kind_of(p)[0] == pictures.HOLES
    for cut in range(0, len(b), 37):                        # cut off anywhere: less comes out, nothing breaks
        list(bundle.solids(b[:cut])), list(bundle.pictures(b[:cut]))


def road(points):
    """what a trackb file holds: a road and the line of a race from here to there"""
    n = len(points)
    r = np.zeros((n, 34), "<f4")
    r[:, :3], r[:, 4], r[:, 9], r[:, 10], r[:, 14] = points, 1, 6, 7, np.arange(n) * 10
    head = b"\x0b\0\0\0" * 2 + struct.pack("<5H", 1, 1, 0, 0, n) + bytes(2)
    line = np.zeros((n, 5), "<f4")
    line[:, :2], line[:, 4] = np.array(points)[:, :2], np.arange(n) * 10
    info = bytearray(32)
    info[1] = 0
    struct.pack_into("<f", info, 12, 10 * (n - 1))
    return chunk(0x34121, head + r.tobytes()) + chunk(0x34149, line.tobytes()) + chunk(0x34148, bytes(info))


def test_city():
    k = bundle.key_of("XB_THING")
    stream = shape("XB_THING", [7], [(0, 0, 0), (4, 0, 0), (0, 4, 2)], [(0, 1, 2)]) + section(4, [(k, 0, 0)], [(0, 20, 50, 1), (9, 0, 0, 0)])
    c = city.City(stream, packed(road([(0, 10 * i, .1 * i) for i in range(40)])))
    t, = c.things
    assert (t.name, t.section, t.at.tolist()) == ("XB_THING", 4, [20, 50, 1]) and np.allclose(t.turn, np.eye(3)) and not c.closed
    pos, right, left_w, right_w = c.lap()
    assert abs(pos[-1, 2] - 390) < 1 and np.allclose(right, (1, 0, 0), atol=.01) and np.allclose((left_w, right_w), 7, atol=1.01)
    with pytest.raises(bundle.FormatError):
        city.City(stream, packed(chunk(1, b"abcd")))


def test_rate_of_a_stream():
    """music that does not say its rate has 22050 samples a second, not 44100: at twice the speed it sounds like a cartoon"""
    def stream(codes):
        head = b"PT\0\0" + b"".join(bytes([c, len(v)]) + v for c, v in codes) + b"\xff"
        head += bytes(-len(head) % 4)
        return b"SCHl" + struct.pack("<I", 8 + len(head)) + head + b"SCDl" + struct.pack("<3I", 16, 28, 0)
    assert [s[:2] for s in sound.streams(stream([(0x82, b"\2")]) + stream([(0x84, b"\x5d\xc0")]))] == [(22050, 2), (24000, 1)]


def test_source(tmp_path):
    inner, outer = io.BytesIO(), io.BytesIO()
    with zipfile.ZipFile(inner, "w") as z:
        z.writestr("Tracks/TRACKB1001.lzc", b"road")
    with zipfile.ZipFile(outer, "w") as z:
        z.writestr("compressed.zip", inner.getvalue())
        z.writestr("Sound/A.abk", b"noise")
    b = b"MZ this would be a program" + outer.getvalue()
    folder = tmp_path / "parts"
    folder.mkdir()
    for i in range(3):
        (folder / f"0000000{i}-Demo.exe.00{i + 1}").write_bytes(b[len(b) * i // 3:len(b) * (i + 1) // 3])
    for place in (folder, folder / "00000000-Demo.exe.001"):
        s = Source([str(place)])
        assert s.one(r"tracks/trackb1001\.lzc") == b"road" and s.one(r"sound/a\.abk") == b"noise" and s.one("nothing") is None
        assert make.has_data(str(place))
    (tmp_path / "Demo.exe").write_bytes(b)
    assert make.has_data(str(tmp_path / "Demo.exe"))
    (tmp_path / "Demo.exe").write_bytes(b[:len(b) // 2])
    assert not make.has_data(str(tmp_path / "Demo.exe"))
    (folder / "00000001-Demo.exe.002").rename(tmp_path / "gone")
    assert not make.has_data(str(folder))                   # a part is missing
    with pytest.raises(bundle.FormatError):
        make.make([str(tmp_path / "empty")], say=lambda s: None)


def strips_of(b, head):
    """every row of a packed car: names only corners and pictures that are there"""
    w = struct.unpack_from("<16I", b, 0)
    size, nmesh, nbatch, nindex, npic = w[1:6]
    meshes, batches, index = w[10], w[11], w[12]
    assert size == len(b) and nmesh and b[:4] == head
    seen = set()
    for i in range(nmesh):
        part, kit, lod, _, nvert, rows, _, first = struct.unpack_from("<BBBBHHII", b, meshes + 16 * i)
        seen.add((part, lod))
        assert first + rows <= nbatch and nvert < 4096
        for k in range(first, first + rows):
            pic, n, at = struct.unpack_from("<HHI", b, batches + 8 * k)
            assert pic == cars.SKIN or pic < npic
            q = np.frombuffer(b, "<u2", n, index + 2 * at)
            assert at + n <= nindex and (q & 0x7FFF).max() < nvert and q[-1] & 0x8000
    return seen


def test_own_cars():
    for c in own.CARS:
        b = own.car(c)
        seen = strips_of(b, b"SNC1")
        assert {(cars.BODY, k) for k in range(4)} <= seen and (cars.SPOILER, 0) in seen
        e = make.car_entry(c["name"], "CAR00.BIN", b)
        assert len(e) == 476
    strips_of(own.civil(own.CIVIL[0]), b"SNC1")
    b, n = own.rims()
    assert n == len(own.RIMS) and b[:4] == b"SNW1"
    at, size = struct.unpack_from("<2I", b, 8)
    assert {(cars.WHEEL, k) for k in range(3)} == strips_of(b[at:at + size], b"SNC1")


@pytest.mark.skipif(not os.environ.get("NFSU_DEMO"), reason="NFSU_DEMO names no demo")
def test_real_demo():
    d = make.make([os.environ["NFSU_DEMO"]], say=lambda s: None)
    assert struct.unpack_from("<5I", d["CATALOG.BIN"], 4)[:2] == (2, 3)
    assert {"TRACK01.BIN", "CAR02.BIN", "CIV00.BIN", "WHEELS.BIN", "SOUNDS.BIN", "SONG01.BIN", "ENG000.BIN"} <= set(d) and pack


def test_fewer():
    """a plate of many squares and a ball: far away with few triangles, and still where they were"""
    from types import SimpleNamespace
    from sdata.fewer import fewer
    n = 12
    x, y = np.meshgrid(np.arange(n + 1.0), np.arange(n + 1.0), indexing="ij")
    k = np.arange((n + 1) ** 2).reshape(n + 1, n + 1)
    tris = np.concatenate([np.stack(t, -1).reshape(-1, 3) for t in ((k[:-1, :-1], k[1:, :-1], k[1:, 1:]), (k[:-1, :-1], k[1:, 1:], k[:-1, 1:]))])
    flat = np.stack((x, y, 0 * x), -1).reshape(-1, 3)
    a, b = x / n * np.pi * 2, y / n * np.pi
    ball = np.stack((np.cos(a) * np.sin(b), np.sin(a) * np.sin(b), np.cos(b)), -1).reshape(-1, 3) * 5
    for v in (flat, ball):
        s = SimpleNamespace(name="x", key=1, pics=[7], n=None, v=v, uv=flat[:, :2] * .02, col=np.full((len(v), 4), 99, "u1"), tris=tris, tex=np.zeros(len(tris), int), low=v.min(0), high=v.max(0))
        some, few = fewer(s, (len(tris) * .4, len(tris) * .16), errors=(.02, .04))
        assert len(few.tris) <= .7 * len(tris) and (some is None or len(few.tris) <= len(some.tris))
        assert np.abs(few.v.min(0) - s.low).max() < .8 and np.abs(few.v.max(0) - s.high).max() < .8
        w = few.v[few.tris]
        area = np.linalg.norm(np.cross(w[:, 1] - w[:, 0], w[:, 2] - w[:, 0]), axis=1).sum() / 2
        assert area == pytest.approx(144 if v is flat else 4 * np.pi * 25, rel=.15)
    s.uv = np.random.default_rng(1).random((len(v), 2)) * 9            # pictures that would slide: rather no simpler shape
    assert fewer(s, (50, 20)) == [None, None]


def test_choose():
    """what comes into sight stands there one place before; what is too much is drawn simpler and not left out"""
    from sdata import town
    seen = np.zeros((6, 4, 3))
    seen[3:, 0, 0], seen[:, 0, 1], seen[:, 0, 2] = 50, 100, 90
    count = np.array([[10, 0, 0], [900, 300, 0], [800, 200, 0]])
    cells, sums = town.choose(seen, count, np.zeros((6, 3)), np.zeros(3, bool), False, budget=1000)
    assert [0 in dict(c) for c in cells] == [False, True, True, True, True, True]
    assert all({1, 2} <= set(dict(c)) for c in cells) and max(sums) <= 1000
