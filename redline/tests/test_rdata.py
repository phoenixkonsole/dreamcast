"""The converter with files written here in the formats of the games: no data of others needed.

    python -m pytest redline/tests
"""
import math
import os
import struct
import sys

import numpy as np
import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))

from rdata import archive, cars, make, own, pack, tracks  # noqa: E402

N, PER, RAD = 6, 8, 120.0               # blocks, nodes of each, a circle of this radius
STEPS = N * PER


def ring(i, across, up=0.0):
    a = 2 * math.pi * i / STEPS         # clockwise from above, x right and z ahead
    return RAD * math.sin(a) + across * math.sin(a), 5 + up, RAD * math.cos(a) + across * math.cos(a)


def ring_node(i):
    a = 2 * math.pi * i / STEPS
    return ring(i, 0), (math.cos(a), 0, -math.sin(a)), (-math.sin(a), 0, -math.cos(a))    # place, ahead, right


def fsh(names=("0000", "0001"), side=16):
    """16-bit pictures: the top half red, the lower half blue; the second one is green"""
    head, body = b"", b""
    start = 16 + 8 * len(names)
    for k, n in enumerate(names):
        px = np.full((side, side), 0x801F if k == 0 else 0x83E0, "<u2")
        if k == 0:
            px[:side // 2] = 0xFC00
        head += n.encode() + struct.pack("<i", start + len(body))
        body += bytes([0x7E, 0, 0, 0]) + struct.pack("<hh", side, side) + bytes(8) + px.tobytes()
    return b"SHPI" + struct.pack("<ii", start + len(body), len(names)) + b"GIMX" + head + body


def refpack(data):
    """only plain pieces and one repeat, which is allowed"""
    out = bytes([0x10, 0xFB]) + len(data).to_bytes(3, "big")
    at = 0
    while len(data) - at >= 4:
        n = min((len(data) - at) // 4 * 4, 112)
        out += bytes([0xE0 + n // 4 - 1]) + data[at:at + n]
        at += n
    return out + bytes([0xFC + len(data) - at]) + data[at:]


def viv(files):
    head, at = b"", 16 + sum(9 + len(n) for n in files)
    for n, d in files.items():
        head += struct.pack(">II", at, len(d)) + n.encode() + b"\0"
        at += len(d)
    return b"BIGF" + struct.pack(">III", at, len(files), 0) + head + b"".join(files.values())


# ---------------------------------------------------------------- tracks
def grid(b):
    """vertices of a block, 5 across, and its quads"""
    v = [ring(b * PER + i, x) for i in range(PER + 1) for x in (-10, -5, 0, 5, 10)]
    q = [(i * 5 + k, i * 5 + k + 1, i * 5 + k + 6, i * 5 + k + 5) for i in range(PER) for k in range(4)]
    return np.array(v, "<f4"), q


def frd3():
    out = bytes(28) + struct.pack("<I", N - 1)
    for b in range(N):
        v, _ = grid(b)
        out += struct.pack("<3f", *v.mean(0)).ljust(60, b"\0") + struct.pack("<I", len(v)) + bytes(20) + v.tobytes() + np.full(len(v), 0xFF806040, "<u4").tobytes()
        out += bytes(4 * 0x12C) + struct.pack("<8I", b * PER, PER, 0, 0, 0, 0, 0, 0) + bytes(PER * 8)
    for b in range(N):
        _, q = grid(b)
        polys = np.zeros(len(q), tracks.POLY3)
        polys["v"] = q
        for k in range(7):
            out += struct.pack("<II", len(q), len(q)) + polys.tobytes() if k in (0, 4) else struct.pack("<I", 0)
        out += bytes(16)
    out += bytes(4 * (4 * N + 1))
    tex = np.zeros(1, tracks.TEX3)
    tex["uv"] = tracks.CORNERS
    return out + struct.pack("<I", 1) + tex.tobytes()


def col(kinds):
    """{kind: (number, data)}"""
    table, body, at = b"", b"", 4 * len(kinds)
    for k, (n, d) in kinds.items():
        table += struct.pack("<I", at + len(body))
        body += struct.pack("<IHH", 8 + len(d), k, n) + d
    return b"COLL" + struct.pack("<3I", 11, 16 + len(table) + len(body), len(kinds)) + table + body


def col3():
    road = np.zeros(STEPS, tracks.VROAD3)
    for i in range(STEPS):
        p, _, r = ring_node(i)
        road[i]["at"], road[i]["lw"], road[i]["rw"] = np.array(p) * 65536, 9 * 65536, 9 * 65536
        road[i]["right"][:3] = [int(-x * 127) for x in r]
    return col({15: (STEPS, road.tobytes())})


def frd4():
    road = np.zeros(STEPS, tracks.VROAD4)
    for i in range(STEPS):
        p, _, r = ring_node(i)
        road[i]["at"], road[i]["right"], road[i]["lw"], road[i]["rw"] = p, [-x for x in r], 9, 9
    heads, bodies = np.zeros(N, tracks.HEAD4), b""
    for b in range(N):
        v, q = grid(b)
        polys = np.zeros(len(q), tracks.POLY4)
        polys["v"] = q
        heads[b]["sz"][[0, 4]], heads[b]["nv"], heads[b]["npoly"], heads[b]["centre"] = len(q), len(v), 1, v.mean(0)
        bodies += v.tobytes() + np.full(len(v), 0xFF806040, "<u4").tobytes() + bytes(24) + polys.tobytes() * 2
    thing = np.zeros(1, tracks.XHEAD4)
    corner = np.array(((0, 0, 0), (0, 3, 0), (3, 3, 0), (3, 0, 0)), "<f4")
    thing["type"], thing["at"], thing["nv"], thing["npoly"] = 2, ring(4, 14), 4, 1
    poly = np.zeros(1, tracks.POLY4)
    poly["v"] = (0, 1, 2, 3)
    objects = struct.pack("<I", 1) + thing.tobytes() + corner.tobytes() + bytes(16) + poly.tobytes() + struct.pack("<I", 0)
    return bytes(28) + struct.pack("<II", N - 1, STEPS) + road.tobytes() + heads.tobytes() + bodies + objects


def trk2():
    refs = np.array([np.rint(np.array(ring(b * PER, 0)) * 65536) for b in range(N)], "<i4")
    out, supers = b"", []
    base = 32 + 4 + 12 * N
    blocks = []
    for b in range(N):
        row = lambda i, to: [np.rint((np.array(ring(i, x)) - refs[to] / 65536) * 256) for x in (-10, -5, 0, 5, 10)]
        stick = np.array(row(b * PER + PER, (b + 1) % N), "<i2")                          # the common edge hangs on the next one
        mine = np.array([p for i in range(PER) for p in row(b * PER + i, b)], "<i2")
        at = lambda i, k: k if i == PER else 5 + i * 5 + k
        polys = np.zeros(PER * 4, tracks.POLY2)
        polys["v"] = [(at(i, k), at(i, k + 1), at(i + 1, k + 1), at(i + 1, k)) for i in range(PER) for k in range(4)]
        body = struct.pack("<I10H", 0, 5, 0, 0, len(mine), len(polys), 0, 0, 0, len(polys), 0) + stick.tobytes() + mine.tobytes() + polys.tobytes() * 2
        head = bytearray(64)
        struct.pack_into("<H", head, 8, 0)
        struct.pack_into("<I", head, 12, b)
        blocks.append(bytes(head) + body)
    offs, at = [], 12 + 4 * N
    for x in blocks:
        offs.append(at)
        at += len(x)
    out = struct.pack("<3I", at, N, 0) + struct.pack(f"<{N}I", *offs) + b"".join(blocks)
    supers.append(base)
    return b"TRAC" + bytes(20) + struct.pack("<II", 1, N) + struct.pack("<I", base) + refs.tobytes() + out


def col2():
    road = np.zeros(STEPS, tracks.VROAD2)
    for i in range(STEPS):
        p, _, r = ring_node(i)
        road[i]["at"], road[i]["lw"], road[i]["rw"], road[i]["block"] = np.array(p) * 65536, 9 * 256, 9 * 256, i // PER
        road[i]["right"] = [int(-x * 127) for x in r]
    return col({2: (1, np.zeros(1, tracks.TEX2).tobytes()), 15: (STEPS, road.tobytes())})


def write(folder, kind):
    os.makedirs(folder)
    files = {2: {"loop.trk": trk2(), "loop.col": col2(), "loop0.qfs": refpack(fsh())},
             3: {"tr09.frd": frd3(), "Tr09.COL": col3(), "TR090.QFS": refpack(fsh())},
             4: {"tr.frd": frd4(), "tr0.qfs": refpack(fsh())}}[kind]
    if kind == 3:                       # the reader wants the beginning of the name as it is
        files["tr09.col"] = files.pop("Tr09.COL")
    for n, d in files.items():
        with open(os.path.join(folder, n), "wb") as f:
            f.write(d)


@pytest.mark.parametrize("kind", [2, 3, 4])
def test_track(tmp_path, kind):
    write(tmp_path / "ring", kind)
    (name, path), = make.find_tracks(str(tmp_path))
    assert tracks.generation(path) == kind
    t = tracks.load(path, name)
    assert (len(t.blocks), len(t.pos), t.origin) == (N, STEPS, f"FORMAT {kind}")
    for b, block in enumerate(t.blocks):
        v, q = grid(b)
        assert len(block.high.v) in (32, 33) and len(block.low.v) in (32, 33)
        got = block.verts[block.high.v[:32]]
        assert np.abs(np.sort(got.mean(1), 0) - np.sort(v[np.array(q)].mean(1), 0)).max() < .02
    assert np.allclose(np.linalg.norm(np.asarray(t.pos)[:, [0, 2]], axis=1), RAD, atol=.01)
    assert np.allclose(t.left_w, 9, atol=.1) and np.allclose(t.right_w, 9, atol=.1)
    if kind == 4:
        assert sum(len(b.high.v) for b in t.blocks) == N * 32 + 1
    data = pack.pack_track(t)
    size, blocks, nodes, ntex = struct.unpack_from("<4I", data, 4)
    assert (size, blocks, nodes, ntex) == (len(data), N, STEPS, 1)
    at = struct.unpack_from("<7I", data, 32)[1]
    h = np.array([struct.unpack_from("<9h", data, at + 56 * i + 32) for i in range(STEPS)])
    assert np.abs(h).max() <= 2, "the road is flat"


def test_a_corner_without_a_place_costs_only_its_quads(monkeypatch):
    whole = grid

    def broken(b):
        v, q = whole(b)
        if b == 2:
            v[0] = -3e38
        return v, q
    monkeypatch.setattr(sys.modules[__name__], "grid", broken)
    t = tracks.load3(frd3(), col3(), fsh(), "X")
    assert [len(b.high.v) for b in t.blocks] == [32, 32, 31, 32, 32, 32]
    assert np.ptp(t.blocks[2].verts, axis=0).max() < 200


@pytest.mark.parametrize("kind", [2, 3, 4])
def test_damaged_tracks_are_left_out(tmp_path, kind):
    """cut or changed files give a report, never another error"""
    write(tmp_path / "ring", kind)
    (_, path), = make.find_tracks(str(tmp_path))
    with open(path, "rb") as f:
        whole = f.read()
    dice = np.random.default_rng(5)
    for k in range(40):
        bad = bytearray(whole)
        if k % 2:
            bad = bad[:40 + int(dice.integers(len(bad) - 40))]
        else:
            for at in dice.integers(36, len(bad), 6):
                bad[at] = int(dice.integers(256))
        with open(path, "wb") as f:
            f.write(bad)
        try:
            pack.pack_track(tracks.load(path, "X"))
        except ValueError:              # FormatError is one
            pass


# ------------------------------------------------------------------ cars
def box(sx, sy, sz):
    v = np.array([(x, y, z) for x in (-sx, sx) for y in (-sy, sy) for z in (-sz, sz)], "<f4")
    t = [(0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5), (0, 4, 5), (0, 5, 1), (2, 3, 7), (2, 7, 6), (0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3)]
    return v, t


PLACES = ((-.8, .3, 1.3), (.8, .3, 1.3), (-.8, .3, -1.3), (.8, .3, -1.3))


def fce(four):
    names = ((":HB", ":HLFW", ":HRFW", ":HLRW", ":HRRW", ":MB") if four else
             ("HIGH BODY", "HIGH LEFT FRONT WHEEL", "HIGH RIGHT FRONT WHEEL", "HIGH LEFT REAR WHEEL", "HIGH RIGHT REAR WHEEL", "MEDIUM BODY"))
    parts = [(box(.9, .5, 2.1), (0, .7, 0))] + [(box(.1, .3, .3), p) for p in PLACES] + [(box(.9, .5, 2.1), (0, .7, 0))]
    verts, tris, table = b"", b"", np.zeros((4, 64), "<u4")
    centre, nv, nt = np.zeros((64, 3), "<f4"), 0, 0
    for i, ((v, t), c) in enumerate(parts):
        table[:, i], centre[i] = (nv, len(v), nt, len(t)), c
        verts += v.tobytes()
        rec = np.zeros(len(t), cars.TRI)
        rec["v"], rec["uv"] = t, ((0, 1, 1), (0, 0, 1))
        tris += rec.tobytes()
        nv, nt = nv + len(v), nt + len(t)
    label = b"".join(n.encode().ljust(64, b"\0") for n in names).ljust(4096, b"\0")
    offs = struct.pack("<3I", 0, len(verts), 2 * len(verts))
    if four:
        head = (struct.pack("<I", 0x00101014) + bytes(16) + offs).ljust(76, b"\0")
        paint = struct.pack("<I", 2) + (bytes((0, 255, 255, 0)) + bytes((85, 255, 255, 0))).ljust(256, b"\0") + bytes(260)
    else:
        head = (bytes(16) + offs).ljust(40, b"\0")
        paint = struct.pack("<I", 2) + struct.pack("<8I", 0, 255, 255, 0, 85, 255, 255, 0).ljust(256, b"\0") + bytes(260)
    head += bytes(16 + 192) + struct.pack("<I", len(parts)) + centre.tobytes() + table.tobytes() + paint + bytes(1024) + label
    return head.ljust(0x2038 if four else 0x1F04, b"\0") + verts * 2 + tris


def tga(alpha):
    px = np.full((64, 64, 4), 200, np.uint8)
    px[:, :, 3] = alpha
    return bytes((0, 0, 2)) + bytes(9) + struct.pack("<HH", 64, 64) + bytes((32, 8)) + px.tobytes()


def check_car(c):
    assert len(c.wheels) == 4 and len(c.body.tris) == 12
    for (at, m), want in zip(c.wheels, PLACES):
        assert np.allclose(at, want, atol=.02), (at, want)
        assert len(m.tris) == 12
    assert abs(min(at[1] + m.verts[:, 1].min() for at, m in c.wheels)) < .01, "on the ground"
    data = pack.pack_car(c)
    assert data[:4] == b"RLC1" and all(struct.unpack_from("<H", data, 124 + 8 * k)[0] for k in (0, 2, 3, 4, 5))


@pytest.mark.parametrize("four", [False, True])
def test_fce_car(tmp_path, four):
    carp = "mass(2)\n1337.0\ntop speed(14)\n81.5\n".replace("(", " (")
    (tmp_path / "coup").mkdir()
    (tmp_path / "coup" / "Car.viv").write_bytes(viv({"car.fce": fce(four), "car00.tga": tga(224 if four else 128), "carp.txt": carp.encode()}))
    (name, load), = cars.find(str(tmp_path))
    c = load()
    assert (name, c.name, c.origin, c.mass, c.top) == ("coup", "COUP", f"FORMAT {4 if four else 3}", 1337, 81.5)
    check_car(c)
    red, green = (s[5, 5, :3].astype(int) for s in c.skins)
    assert red[0] > 150 > red[1] and green[1] > 150 > green[0]


def geo():
    out = bytes(140)
    order = (1, 0, 3, 2)                # right before left
    for part in range(20):
        if part == 0:
            (v, _), at = box(.9, .5, 2.1), (0, .7, 0)
        elif part in (12, 14, 16, 18):
            (v, _), at = box(.1, .3, .3), PLACES[order[(part - 12) // 2]]
        else:
            v, at = np.zeros((0, 3)), (0, 0, 0)
        sides = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)] if len(v) else []
        out += struct.pack("<II3iQ3Q", len(v), len(sides), *(int(x * 65536) for x in at), 0, 0, 1, 1)
        out += np.rint(v * 256).astype("<i2").tobytes()
        for q in sides:
            out += struct.pack("<I4B4s", 0, *q, b"0000")
    return out


def test_geo_car(tmp_path):
    (tmp_path / "car1.geo").write_bytes(geo())
    (tmp_path / "CAR1.QFS").write_bytes(refpack(fsh()))
    (name, load), = cars.find(str(tmp_path))
    check_car(load())


# ----------------------------------------------------------- containers
def test_refpack_repeats():
    # 4 plain letters, then 12 again from 4 back, then the end with 1
    data = bytes([0x10, 0xFB, 0, 0, 17, 0xE0]) + b"abcd" + bytes([0x80 | 8, 0, 3]) + bytes([0xFD]) + b"!"
    assert archive.unpack_qfs(data) == b"abcd" * 4 + b"!"
    with pytest.raises(archive.FormatError):
        archive.unpack_qfs(data[:-3])


def test_viv_and_fsh():
    assert archive.read_viv(viv({"A.txt": b"1", "b": b"22"})) == {"a.txt": b"1", "b": b"22"}
    a, b = archive.read_fsh(fsh())
    assert a.rgba[0, 0, 0] == 255 and a.rgba[-1, 0, 2] == 255 and b.rgba[3, 3, 1] == 255


def test_own_content_and_the_rest_together(tmp_path):
    for kind in (2, 3, 4):
        write(tmp_path / "in" / str(kind), kind)
    (tmp_path / "in" / "junk.trk").write_bytes(b"TRAC" + bytes(60))
    said = []
    names = make.build(str(tmp_path / "out"), [str(tmp_path / "in")], said.append)
    n = len(own.THEMES) + 3
    assert f"TRACK{n - 1:02d}.BIN" in names and f"TRACK{n:02d}.BIN" not in names and any("left out" in s for s in said)
    cat = (tmp_path / "out" / "CATALOG.BIN").read_bytes()
    assert struct.unpack_from("<II", cat, 4) == (n, len(own.CARS)) and len(cat) == 32 + 196 * n + 80 * len(own.CARS)
