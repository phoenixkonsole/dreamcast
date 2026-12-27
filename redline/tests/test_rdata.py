"""The converter with files written here in the formats of the games: no data of others needed.

    python -m pytest redline/tests
"""
import math
import os
import struct
import subprocess
import sys

import numpy as np
import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))

from rdata import archive, audio, cars, drive, film, fx, make, menus, own, pack, sky, sound, speech, tracks, voices  # noqa: E402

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


def turning(kind, keys=8, wait=16):
    """a sign that turns once around, 30 m up; as an object of the third game (3) or the fourth (4)"""
    k = np.zeros(keys, tracks.MOVE)
    a = np.arange(keys) * math.pi / keys
    k["at"] = np.rint(np.array(ring(0, 0, 30)) * 65536)
    k["q"] = np.rint(np.stack((a * 0, np.sin(a), a * 0, np.cos(a)), 1) * 16384)
    v = np.array([(-2, 0, 0), (-2, 3, 0), (2, 3, 0), (2, 0, 0)], "<f4")
    light, body = np.full(4, 0xFF806040, "<u4").tobytes(), struct.pack("<HH", keys, wait) + k.tobytes()
    polys = np.zeros(1, tracks.POLY3 if kind == 3 else tracks.POLY4)
    polys["v"] = (0, 1, 2, 3)
    if kind == 3:
        return struct.pack("<I", 3) + bytes(28) + body + struct.pack("<I", 4) + v.tobytes() + light + struct.pack("<I", 1) + polys.tobytes()
    head = np.zeros(1, tracks.XHEAD4)
    head["type"], head["nv"], head["npoly"] = 3, 4, 1
    return head, bytes(4) + body + v.tobytes() + light + polys.tobytes()


def frd3(moving=False):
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
    out += struct.pack("<I", 1) + turning(3) + bytes(4 * 4 * N) if moving else bytes(4 * (4 * N + 1))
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


def movers_of(data):
    n, at = struct.unpack_from("<2I", data, 120)
    return [struct.unpack_from("<IfII", data, at + 16 * i) for i in range(n)], at


def test_a_moving_object():
    t = tracks.load3(frd3(True), col3(), fsh(), "X")
    m, = t.movers
    assert m.step == .25 and np.allclose(m.keys[:, :3], ring(0, 0, 30), atol=.01) and np.allclose(m.keys[4, 3:], (0, math.sin(math.pi / 2), 0, 0), atol=1e-3)
    assert len(m.block.high.v) == 1 and np.allclose(np.ptp(m.block.verts, axis=0), (4, 3, 0), atol=.01), "around its own middle"
    assert sum(len(b.high.v) for b in t.blocks) == N * 32, "not a second time in the landscape"
    data = pack.pack_track(t)
    (one,), at = movers_of(data)
    assert one[:3] == (8, .25, 16) and np.allclose(struct.unpack_from("<7f", data, at + 16), m.keys[0])
    assert np.allclose(tracks._keys(tracks.Reader(bytes(40)), 1, 0)[0], (0, 0, 0, 0, 0, 0, 1)), "no direction at all"


def test_a_moving_object_of_the_fourth_game():
    head, body = turning(4)
    r = tracks.Reader(head.tobytes() + body)
    o, = tracks._objects4(r, 1)
    assert o[4][1] == .25 and len(o[4][0]) == 8 and np.allclose(o[3], ring(0, 0, 30), atol=.01)


def test_our_tracks_move():
    for th in own.THEMES:
        data = pack.pack_track(own.track(th))
        some, _ = movers_of(data)
        assert some and all(n and step > 0 for n, step, _, _ in some)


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
    assert data[:4] == b"RLC3" and all(struct.unpack_from("<H", data, 124 + 8 * k)[0] for k in (0, 2, 3, 4, 5))


@pytest.mark.parametrize("four", [False, True])
def test_fce_car(tmp_path, four):
    carp = "mass(2)\n1337.0\ntop speed(14)\n81.5\n".replace("(", " (")
    (tmp_path / "coup").mkdir()
    (tmp_path / "coup" / "Car.viv").write_bytes(viv({"car.fce": fce(four), "car00.tga": tga(224 if four else 128), "carp.txt": carp.encode()}))
    (name, load, role), = cars.find(str(tmp_path))
    assert role == "c"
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
    (name, load, role), = cars.find(str(tmp_path))
    assert role == "c"
    check_car(load())


def carp(**change):
    """the description of a car; numbers of our own"""
    c = {2: [1500], 4: [8], 7: [-200, 0, 240, 150, 100, 75], 8: [2.7, 0, 2.6, 1.7, 1.2, .9], 9: [.8, 0, .9, .9, .9, .9], 10: [200 + 200 * math.sin(i / 30 * math.pi) for i in range(31)],
         11: [3.5], 12: [800], 13: [6000], 14: [70], 16: [.25], 17: [0], 18: [9.5], 19: [.55], 20: [16] * 8, 22: [64, 32, 16, 8, 4, 2, 1, 1], 25: [.52], 28: [16], 30: [3.1], 33: [.4], 34: [6], 36: [225, 50, 16]}
    return c | {int(k[1:]): v for k, v in change.items()}


def test_physics_of_a_game():
    d = drive.from_carp(carp())
    assert np.allclose(d.revs, [200 / 6000, .04, .025, 100 / 6000, .0125]) and (d.top, d.front_drive, d.abs, d.brake, d.shift) == (70, .25, False, 9.5, .25)
    radius = 16 * .0127 + 225 * 50 / 1e5
    assert np.isclose(d.pull[1], 400 * 2.6 * 3.5 * .9 / radius / 1500), "torque, gears, tyre and mass"
    assert np.isclose(d.drag * 70 ** 2, d.force(4, 70)), "the air ends it at the top speed"
    assert all(a < b for a, b in zip(d.up, d.up[1:])) and all(u * r <= 1 for u, r in zip(d.up[1:-1], d.revs[1:]))
    assert d.pedals[0] == 4 and d.pedals[2] == 16 and len(d.pack()) == drive.SIZE == 308
    assert np.isclose(drive.from_carp(carp(_7=[])).revs[1], 2.6 * 3.5 / radius * 30 / math.pi / 6000), "without the table it is calculated"


@pytest.mark.parametrize("change", [dict(_2=[0]), dict(_10=[1, 2]), dict(_10=[float("nan")] * 30), dict(_13=[]), dict(_8=[2.7, 0]), dict(_7=[1, 0, 50, 80, 90, 100]), dict(_14=[float("inf")]), dict(_36=[0, 0, 0])])
def test_physics_that_cannot_be(change):
    assert drive.from_carp(carp(**change)) is None


def test_our_physics():
    for c in own.CARS + own.TRAFFIC + own.POLICE:
        d = drive.made(c["top"], c["accel"], c["grip"], **c.get("how", {}))
        assert np.isclose(d.accel, c["accel"], rtol=.03) and d.top == c["top"] and .97 < d.torque.max() <= 1


def test_a_car_brings_its_physics(tmp_path):
    text = "".join(f"something({k})\n{','.join(map(str, v))}\n" for k, v in carp().items())
    c = cars.from_viv(viv({"car.fce": fce(False), "car00.tga": tga(128), "carp.txt": text.encode()}), "X")
    assert (c.mass, c.top, c.drive.front_drive) == (1500, 70, .25) and c.accel == c.drive.accel
    assert struct.unpack_from("<f", pack.pack_car(c), 172 + 4)[0] > 10, "first gear to more than 10 m/s"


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


# ---------------------------------------------------------------- sound
def pt(**kv):
    """a header: rate, channels, codec, bits, frames, first and last of the loop, place"""
    codes = dict(rate=0x84, channels=0x82, codec=0x83, bits=0x81, frames=0x85, first=0x86, last=0x87, at=0x88)
    return b"PT\0\0\x04\x01\0\xfd" + b"".join(bytes([codes[k], 4]) + struct.pack(">I", v) for k, v in kv.items()) + b"\xff"


def bnk(sounds, version=4):
    """sounds: [(header without the place, data)] or None for an empty place"""
    base = (12 if version == 2 else 20) + 4 * len(sounds)
    size = 80                           # of each header
    table, heads, body, start = b"", b"", b"", base + size * len(sounds)
    for i, s in enumerate(sounds):
        if s is None:
            table, heads = table + bytes(4), heads + bytes(size)
            continue
        table += struct.pack("<I", base + size * i - (base - 4 * len(sounds) + 4 * i))
        heads += pt(at=start + len(body), **s[0]).ljust(size, b"\0")
        body += s[1]
    return (b"BNKl" + bytes([version, 0]) + struct.pack("<H", len(sounds)) + struct.pack("<I", base)).ljust(base - 4 * len(sounds), b"\0") + table + heads + body


def wave(n, loops=True, rate=16000):
    x = (np.sin(np.arange(n) / 9) * 20000).astype("<i2")
    return dict(rate=rate, frames=n, **(dict(first=n // 4, last=n - 1) if loops else {})), x.tobytes()


@pytest.mark.parametrize("version", [2, 4, 5])
def test_bank(version):
    n = 56
    packed = (bytes([0x00]) + bytes([0x22]) * 14) * 2                       # no predictor, no shift: 2 << 12 each
    stereo = (bytes([0x00, 0x00]) + bytes([0x13]) * 28) * 2
    got = audio.read_bank(bnk([wave(400), None, (dict(rate=22050, codec=7, frames=n), packed), (dict(rate=22050, codec=7, channels=2, frames=n), stereo),
                               (dict(rate=8000, bits=8, frames=4), bytes([64, 192, 0, 127])), (dict(rate=8000, codec=99, frames=4), b"x" * 9)], version))
    assert sorted(got) == [0, 2, 3, 4]
    assert got[0].loop == (100, 400) and got[0].rate == 16000 and np.allclose(got[0].samples, np.sin(np.arange(400) / 9) * 20000 / 32768, atol=1e-4)
    assert len(got[2].samples) == n and np.allclose(got[2].samples, .25) and got[2].loop is None
    assert np.allclose(got[3].samples, (1 + 3) / 2 / 8)
    assert np.allclose(got[4].samples, (.5, -.5, 0, 127 / 128))


def test_the_predictor_looks_back():
    # 240/256 of the last one: falls slowly after a single push
    x = audio.read_bank(bnk([(dict(rate=22050, codec=7, frames=28), bytes([0x10, 0x40]) + bytes(13))]))[0].samples * 32768
    want, v = [], 0
    for i in range(28):
        v = ((4 << 20 if i == 0 else 0) + v * 240 + 128) >> 8
        want.append(v)
    assert np.allclose(x, want)


def piece(n, level, rate=22050):
    """streamed: two channels, LEVEL in both"""
    def chunk(tag, d):
        return tag + struct.pack("<I", 8 + len(d)) + d
    body = b""
    for left in range(0, n, 28):
        body += bytes((0, 0)) + bytes([level * 17]) * min(28, n - left)
    data = struct.pack("<I4h", n, 0, 0, 0, 0) + body
    return chunk(b"SCHl", pt(rate=rate, channels=2, codec=7, frames=2 * n)) + chunk(b"SCCl", struct.pack("<I", 2)) + chunk(b"SCDl", data) * 2 + chunk(b"SCEl", b"")


def pfd(starts, ways, first=0):
    """MAP file: ways: for each piece [(lowest, highest tension, next piece)]"""
    recs = b"".join((bytes([0, len(w), 0, 0]) + b"".join(bytes(x) for x in w)).ljust(28, b"\0") for w in ways)
    return b"PFDx" + bytes([1, first, len(starts), 0, 0, 0, 0, 0]) + recs + struct.pack(f">{len(starts)}I", *starts)


def test_music():
    parts = [piece(100, 1), piece(100, 2), piece(100, 3)]
    at = [0, len(parts[0]), len(parts[0] + parts[1])]
    whole = b"".join(parts)
    order = pfd(at, [[(0, 20, 1), (21, 127, 2)], [], [(0, 127, 0)]])       # at medium tension: 0, 2 and round
    s = audio.read_music(whole, order)
    assert s.rate == 22050 and len(s.samples) == 400
    assert np.allclose(s.samples[::200], (1 / 8, 3 / 8))
    assert np.allclose(audio.read_music(whole).samples[::200], (1 / 8, 2 / 8, 3 / 8)), "without a map one after the other"
    assert len(audio.read_music(piece(22050, 1), seconds=1).samples) == 22050
    with pytest.raises(archive.FormatError):
        audio.read_music(b"nothing", None)


@pytest.mark.parametrize("what", ["bank", "music"])
def test_damaged_sound(what):
    parts = piece(100, 1), piece(60, 2)
    whole = bnk([wave(400), (dict(rate=22050, codec=7, frames=56), bytes(30))]) if what == "bank" else b"".join(parts)
    order = pfd([0, len(parts[0])], [[(0, 127, 1)], []])
    dice = np.random.default_rng(6)
    for k in range(300):
        bad, table = bytearray(whole), bytearray(order)
        if k % 3 == 0:
            bad = bad[:int(dice.integers(len(bad)))]
        for at in dice.integers(0, min(len(bad), 220), 3) if len(bad) else ():
            bad[at] = int(dice.integers(256))
        table[int(dice.integers(len(table)))] = int(dice.integers(256))
        try:
            some = audio.read_bank(bytes(bad)).values() if what == "bank" else [audio.read_music(bytes(bad), bytes(table) if k % 2 else None)]
            for s in some:
                pack.pack_sound(s)
        except archive.FormatError:
            pass


def test_packed_sounds():
    s = audio.Sound(44100, (10, 150010), np.full(200000, .5, np.float32))
    rate, data = pack.pack_sound(s)
    assert rate == 44100 // 4 and len(data) // 2 <= 65000 and abs(len(data) // 2 - 150000 // 4) < 16
    f = pack.pack_sounds({1: s, 8: s})
    assert struct.unpack_from("<4sI", f) == (b"RLS1", 2)
    k, rate, at, n = struct.unpack_from("<4I", f, 24)
    assert (k, at % 4, at + n) == (8, 0, len(f))


def test_ours():
    ui = sound.ui()
    table = np.frombuffer(ui, "<u4", 2 * struct.unpack_from("<I", ui, 4)[0], 8).reshape(-1, 2)
    assert 0 < len(table) <= 15
    room = len(ui) - 128 - 224 - 512 * 512 * 2
    assert (table[:, 1] > 0).all() and (table[:, 0] + table[:, 1] <= room).all() and (table[:, 1] // 2 <= 65000).all()


# ------------------------------------------------------ horizon and lines
HRZ2 = "/* a */ 1 1 2000 45 0 -20 400 50 10 20 30 0 0 0 0"
HRZ3 = """/* r,g,b value at top of Gourad shaded SKY */
10,20,30
/* r,g,b values for base of Gourad shaded SKY */
100,100,100
200,120,140
/* The radius of the horizon */
1000
/* The angle of rotation */
90
/* How high in the air the base of it is */
-50
/* Top of horizon pixmap */
350
/* Bottom of horizon pixmap */
-50
"""
INI4 = """[strip]
hrzfRadius=1000
hrzBottomYOff=0
hrzPmxTop=300
hrzPmxBottom=-100
hrzAngle=0.25
hrzMirror=1
hrzSkyTopColor=[1,2,3]
hrzSunColor=[100,100,100]
hrzOppositeSunColor=[200,200,200]
"""


@pytest.mark.parametrize("kind", [2, 3, 4])
def test_horizon(tmp_path, kind):
    write(tmp_path / "ring", kind)
    eight = [f"{i:04d}" for i in range(9)]
    if kind == 2:
        (tmp_path / "ring" / "loop.hrz").write_text(HRZ2)
        (tmp_path / "ring" / "loop0.qfs").write_bytes(refpack(fsh(eight)))
    elif kind == 3:
        (tmp_path / "ring" / "3TR09.HRZ").write_text(HRZ3)
        (tmp_path / "ring" / "TR090.QFS").write_bytes(refpack(fsh(eight)))
        (tmp_path / "ring" / "SKY.FSH").write_bytes(fsh(("CLDD", "XXXX")))
    else:
        (tmp_path / "ring" / "TR0.INI").write_text(INI4)
        (tmp_path / "ring" / "SKY.QFS").write_bytes(refpack(fsh([f"HDC{i}" for i in range(8)] + ["CLDD"])))
    (name, path), = make.find_tracks(str(tmp_path))
    t = tracks.load(path, name)
    s = t.around
    assert s and len(s.panels) == {2: 16, 3: 8, 4: 16}[kind] and (s.clouds is not None) == (kind > 2)
    assert np.allclose((s.low, s.high, s.angle), {2: (.09, .19, math.pi / 4), 3: (-.1, .3, math.pi / 2), 4: (-.1, .3, math.pi / 2)}[kind])
    assert t.sky == s.colours and s.colours[0] == {2: (10, 20, 30), 3: (10, 20, 30), 4: (1, 2, 3)}[kind]
    data = pack.pack_track(t)
    assert data[:4] == b"RLT3"
    first, n = struct.unpack_from("<2H", data, 100)
    assert n == len(s.panels) and first == 1


def test_a_track_without_its_horizon(tmp_path):
    write(tmp_path / "ring", 3)
    (tmp_path / "ring" / "3tr09.hrz").write_text("/* The radius of the horizon */ nothing")
    (_, path), = make.find_tracks(str(tmp_path))
    assert tracks.load(path, "X").around is None


@pytest.mark.parametrize("kind", [3, 4])
def test_lines_on_the_road(tmp_path, monkeypatch, kind):
    """they lie on the road with the pictures of the game, a little higher"""
    here = sys.modules[__name__]
    if kind == 4:
        whole = frd4()
        at = 36 + STEPS * tracks.VROAD4.itemsize
        heads = np.frombuffer(whole, tracks.HEAD4, N, at).copy()
        out, a = b"", at + heads.nbytes
        for b in range(N):
            v, q = grid(b)
            n = len(v) * 16 + 24 + 2 * len(q) * tracks.POLY4.itemsize
            line = np.zeros(1, tracks.POLY4)
            line["v"], line["tex"] = q[0], 1
            heads[b]["sz"][6] = 1
            out += whole[a:a + n] + line.tobytes()
            a += n
        data = whole[:at] + heads.tobytes() + out + whole[a:]
        monkeypatch.setattr(here, "frd4", lambda: data)
    else:
        whole, polys = frd3(), np.zeros(1, tracks.POLY3)
        tail = 4 + tracks.TEX3.itemsize
        polys["v"], polys["tex"] = grid(0)[1][0], 1
        tex = np.zeros(2, tracks.TEX3)
        tex["uv"], tex["lane"][1], tex["qfs"][1] = tracks.CORNERS, 1, 1
        some, at = b"", len(whole) - tail - 4 * (4 * N + 1)
        size = 5 * 4 + 2 * (8 + 32 * tracks.POLY3.itemsize) + 16
        assert at - N * size > 0
        for b in range(N):
            p = whole[at - (N - b) * size:at - (N - b - 1) * size]
            some += p[:-20] + struct.pack("<II", 1, 1) + polys.tobytes() + p[-16:]           # the last list was empty
        data = whole[:at - N * size] + some + bytes(4 * (4 * N + 1)) + struct.pack("<I", 2) + tex.tobytes()
        monkeypatch.setattr(here, "frd3", lambda: data)
    write(tmp_path / "gamedata" / "tracks" / "ring", kind)
    (tmp_path / "gamedata" / "render" / "pc").mkdir(parents=True)
    (tmp_path / "gamedata" / "render" / "pc" / "SFX.FSH").write_bytes(fsh(("lin0", "lin1")))
    (_, path), = make.find_tracks(str(tmp_path))
    t = tracks.load(path, "X")
    assert len(t.flat) >= 1
    for b in t.blocks:
        on = np.isin(b.high.tex, list(t.flat))
        assert on.sum() == 1 and np.allclose(b.verts[b.high.v[on]][..., 1], 5.04, atol=.005)
        assert t.textures[b.high.tex[on][0]][3, 3, 1] == 255, "the green one, lin1"
    assert struct.unpack_from("<I", pack.pack_track(t), 16)[0] == 2


def test_front_and_back_of_a_sign():
    v = np.array(((0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)), np.float32)
    p = np.zeros(2, tracks.POLY3)
    p["v"] = (0, 1, 2, 3), (1, 0, 3, 2)
    w, light, q = tracks._apart(v, np.zeros((4, 3)), p)
    assert len(w) == len(light) == 12
    a, b = w[q["v"][0]], w[q["v"][1]]
    assert np.allclose(a[:, 2], -a[0, 2]) or np.allclose(a[:, 2], a[0, 2])
    assert np.allclose(np.abs(a[:, 2] - b[:, 2]), .04)
    assert tracks._apart(v, np.zeros((4, 3)), p[:1])[0] is v


# --------------------------------------------------------------- together
def test_kinds_of_cars(tmp_path):
    for way in ("carmodel/fast", "carmodel/traffic/van", "carmodel/pursuit/unit", "carmodel/traffic/cop1"):
        (tmp_path / way).mkdir(parents=True)
        (tmp_path / way / "car.viv").write_bytes(viv({"car.fce": fce(False), "car00.tga": tga(128), "car.bnk": bnk([wave(400), wave(600)])}))
    assert {n: k for n, _, k in cars.find(str(tmp_path))} == {"fast": "c", "van": "v", "unit": "p", "cop1": "p"}
    names = make.build(str(tmp_path / "out"), [str(tmp_path)], lambda s: None)
    c, v, p = len(own.CARS), len(own.TRAFFIC), len(own.POLICE)
    assert {f"CAR{c:02d}.BIN", f"ENG{c:02d}.BIN", f"CIVIL{v:02d}.BIN", f"POLICE{p + 1:02d}.BIN"} <= set(names)
    data = (tmp_path / "out" / f"ENG{c:02d}.BIN").read_bytes()
    assert data[:8] == b"RLS1\x02\0\0\0"


def test_sounds_and_songs_of_a_game(tmp_path):
    sfx = tmp_path / "gamedata" / "audio" / "sfx"
    sfx.mkdir(parents=True)
    write(tmp_path / "gamedata" / "tracks" / "trk009", 3)
    (sfx / "TRAM09.bnk").write_bytes(bnk([wave(100), wave(900), wave(2000, False)]))
    (sfx / "SIREN.BNK").write_bytes(bnk([wave(800)]))
    (sfx / "cnteng.bnk").write_bytes(bnk([wave(300, False)] * 3))         # the last word is missing
    (tmp_path / "gamedata" / "song.mus").write_bytes(piece(100, 1))
    (tmp_path / "gamedata" / "SONG.MAP").write_bytes(pfd([0], [[]]))
    (tmp_path / "gamedata" / "other.asf").write_bytes(piece(100, 1))
    (tmp_path / "gamedata" / "bad.asf").write_bytes(b"SCHl")
    said = []
    names = make.build(str(tmp_path / "out"), [str(tmp_path)], said.append)
    n, m = len(own.THEMES), len(sound.SONGS)
    assert {f"AMB{n:02d}.BIN", "SOUNDS.BIN", f"SONG{m:02d}.BIN", f"SONG{m + 1:02d}.BIN"} <= set(names) and f"SONG{m + 2:02d}.BIN" not in names
    assert any(s.startswith("BAD: left out") for s in said)
    f = (tmp_path / "out" / "SOUNDS.BIN").read_bytes()
    assert struct.unpack_from("<2I", f, 4) == (1, 8), "only the siren"
    f = (tmp_path / "out" / f"AMB{n:02d}.BIN").read_bytes()
    assert struct.unpack_from("<2I", f, 4) == (1, 15) and struct.unpack_from("<I", f, 20)[0] == 2 * (675 // 16 * 16)
    assert (tmp_path / "out" / f"SONG{m:02d}.BIN").read_bytes()[:4] == b"RLM1"


def test_own_content_and_the_rest_together(tmp_path):
    for kind in (2, 3, 4):
        write(tmp_path / "in" / str(kind), kind)
    (tmp_path / "in" / "junk.trk").write_bytes(b"TRAC" + bytes(60))
    said = []
    names = make.build(str(tmp_path / "out"), [str(tmp_path / "in")], said.append)
    n = len(own.THEMES) + 3
    assert f"TRACK{n - 1:02d}.BIN" in names and f"TRACK{n:02d}.BIN" not in names and any("left out" in s for s in said)
    cat = (tmp_path / "out" / "CATALOG.BIN").read_bytes()
    c, v, p, m = len(own.CARS), len(own.TRAFFIC), len(own.POLICE), len(sound.SONGS)
    assert cat[:4] == b"RLK3" and struct.unpack_from("<6I", cat, 4) == (n, c, v, p, m, 0) and len(cat) == 32 + 196 * n + 80 * (c + v + p) + 48 * m


# ------------------------------------------------- speech, menus, films
class Bits:
    def __init__(self):
        self.v, self.n = 0, 0

    def put(self, v, n):
        self.v, self.n = self.v | v << self.n, self.n + n

    def done(self):
        return self.v.to_bytes((self.n + 7) // 8, "little")


def talk(blocks=3):
    """MicroTalk written by hand: all reflections 0 (index 32), one pulse of +2 in each part of 108, no echo"""
    b = Bits()
    for v, n in ((0, 1), (0, 4), (0, 4), (0, 6)):       # full band, limit 32, gain 8, step 1.04
        b.put(v, n)
    for _ in range(blocks):
        for i in range(12):
            b.put(32 if i < 4 else 16, 6 if i < 4 else 5)
        for _ in range(4):
            b.put(0, 8), b.put(0, 4), b.put(0, 6)
            b.put(1, 1), b.put(1, 1)                    # a pulse, upwards
            for _ in range(107):
                b.put(0, 1)
    return b.done()


def test_speech():
    x = speech.decode(talk(), 1296) * 32768
    want = np.zeros(1296)
    want[::108] = 16
    assert np.allclose(x, want, atol=.01)
    got = audio.read_bank(bnk([(dict(rate=16000, codec=9, frames=1296), talk())]))[0]
    assert got.rate == 16000 and np.allclose(got.samples * 32768, want, atol=.01)


def test_damaged_speech():
    dice = np.random.default_rng(1)
    for k in range(60):
        bad = talk()[:int(dice.integers(1, 200))] if k % 3 == 0 else dice.integers(0, 256, 300, np.uint8).tobytes()
        try:
            x = speech.decode(bad, 1296)
            assert np.isfinite(x).all() and np.abs(x).max() <= 1
        except archive.FormatError:
            pass


def spoken(folder, name, rate=16000):
    os.makedirs(folder, exist_ok=True)
    with open(folder / name, "wb") as f:
        f.write(bnk([wave(3000 + 100 * i, False, rate) for i in range(20)]))


def test_who_says_what(tmp_path):
    spoken(tmp_path / "italian", "copspch.bnk")
    spoken(tmp_path / "english", "vocasst.bnk")
    spoken(tmp_path / "english", "copspch.bnk")
    spoken(tmp_path / "english", "off1eng.bnk")
    found = voices.find(str(tmp_path))
    assert set(found) == {"vocasst", "copspch", "off"} and all("english" in p for f in found.values() for p in f)
    d = voices.speech(found)
    assert d[:4] == b"RLV1"
    n = struct.unpack_from("<I", d, 4)[0]
    recs = [struct.unpack_from("<HHII", d, 8 + 12 * i) for i in range(n)]
    names = [x[0] for x in voices.LINES]
    assert {names[r[0]] for r in recs} >= {"PLACE 1", "LEAD", "STOP", "WARNING", "UNIT"} and "LAP 2" not in {names[r[0]] for r in recs}
    assert all(r[1] == 16000 and r[2] % 4 == 0 and r[2] + r[3] <= len(d) and 0 < r[3] <= 32760 for r in recs)
    x, rate = voices._short(np.zeros(100000, np.float32), 16000)
    assert len(x) == 64000 and rate == 10240, "the sound chip takes no more"


def ffn(glyphs):
    """{code: (width, height)}: filled boxes, one beside the other"""
    w, h = 256, 32
    im, x, table = np.zeros((h, w), np.uint8), 0, b""
    for code, (gw, gh, top) in glyphs.items():
        im[:gh, x:x + gw] = 15
        table += struct.pack("<HBBHHBbb", code, gw, gh, x, 0, gw + 1, 0, top)
        x += gw
    at = 32 + len(table)
    flat = im.reshape(-1)
    return b"FNTF" + bytes(6) + struct.pack("<H", len(glyphs)) + bytes(16) + struct.pack("<I", at) + table + bytes(4) + struct.pack("<HH", w, h) + bytes(8) + (flat[::2] << 4 | flat[1::2]).tobytes()


def test_font():
    data = ffn({72: (8, 10, 2), 105: (3, 10, 2), 228: (7, 12, 0), 9999: (4, 4, 0)})
    out = menus.font(data)
    assert out[:4] == b"RLG1" and len(out) == 224 + 512 * 512 * 2
    widths, code = out[4:196], menus.letters()
    assert widths[code.index(72)] > widths[code.index(105)] > 0 and widths[code.index(228)] and not widths[code.index(65)]
    px = np.frombuffer(out, "<u2", 512 * 512, 224).reshape(512, 512)
    i = code.index(72)
    cell = px[i // 16 * 40:i // 16 * 40 + 40, i % 16 * 32:i % 16 * 32 + 32] >> 12
    assert np.ptp(np.flatnonzero(cell.max(1) > 8)) + 1 == 20, "as tall as our own"
    for bad in (data[:60], b"FNTF", data[:-600]):
        with pytest.raises(archive.FormatError):
            menus.font(bad)


def texts(lines):
    at, head, body = 4 * len(lines), b"", b""
    for s in lines:
        head += struct.pack("<I", at + len(body))
        body += s.encode("latin-1") + b"\0"
    return head + body


def test_words():
    d = menus.words(texts(["Options", "Nothing of ours", "WRONG WAY", "Music"]), texts(["Einstellungen", "x", "FALSCHE STRAßE", "%s"]))
    assert d == "OPTIONS\0EINSTELLUNGEN\0WRONG WAY\0FALSCHE STRASSE\0\0".encode()
    with pytest.raises(archive.FormatError):
        menus.words(b"\0" * 20, b"")


def sheet_file(lines):
    at, head, body = 47 + 160, b"", b""
    for s in lines + [""] * (40 - len(lines)):
        head += struct.pack("<I", at + len(body))
        body += s.encode("latin-1") + b"\0"
    return bytes(47) + head + body


def test_what_is_shown_of_a_car():
    lines = [""] * 40
    lines[2], lines[10], lines[5], lines[7] = "Testwagen", "V8 vorne, längs", "1500 kg", "n/a"
    files = {"fedata.ger": sheet_file(lines), "carp.txt": b"redline(13)\r\n7000\r\n"}
    dial = {"700H": np.full((64, 128, 4), 200, np.uint8)}
    d = menus.show(viv(files), refpack(fsh()), dial)
    n, revs, at, size = struct.unpack_from("<4I", d, 4)
    assert d[:4] == b"RLP1" and (n, revs) == (5, 7000) and d[at:at + size].decode().split("\0")[0].split("\n") == ["Testwagen\t", "ENGINE\tV8 vorne, längs", "WEIGHT\t1500 kg"]
    recs = [struct.unpack_from("<IHH", d, 32 + 8 * i) for i in range(5)]
    assert [r[1] for r in recs] == [512, 0, 0, 64, 64] and all(r[0] % 32 == 0 for r in recs)
    assert menus.show(viv({"a": b""}), None, {}) is None


def can(at, q, ticks=6):
    k = np.zeros(len(at), menus.FLIGHT)
    k["at"], k["q"] = np.rint(np.array(at) * 65536), np.rint(np.array(q) * 16384)
    return bytes(4) + struct.pack("<HH", len(at), ticks) + k.tobytes()


def test_flights(tmp_path):
    s = math.sqrt(.5)
    at = [(0, 1, 30 - i) for i in range(24)]
    good = can(at, [(s, 0, 0, s)] * 24)                 # the direction that looks down is turned to the back
    (tmp_path / "tr00a.can").write_bytes(good)
    (tmp_path / "tr00b.can").write_bytes(good[:50])
    (tmp_path / "tr00c.can").write_bytes(can([(0, 0, 0)] * 24, [(0, 0, 0, 1)] * 24))
    (seconds, p), = menus.find_flights(str(tmp_path))
    assert seconds == 24 * 6 / 64 and np.allclose(p[:, 3:], (0, 0, -1), atol=1e-3) and np.allclose(p[:, :3], at)
    d = menus.flights([(seconds, p)])
    assert d[:4] == b"RLK1" and struct.unpack_from("<IIf", d, 4) == (1, 24, seconds) and len(d) == 16 + 24 * 24
    for _, p in menus.own_flights():
        assert p[:, 1].min() > .4 and (np.einsum("ij,ij->i", p[:, 3:], (0, .6, 0) - p[:, :3]) > 0).all(), "they look at the car"


def test_pictures_as_the_chip_reads_them():
    im = np.zeros((64, 64, 4), np.uint8)
    im[:32], im[32:, :32], im[..., 3] = (248, 0, 0, 0), (0, 0, 248, 0), 255
    plain = np.frombuffer(film.picture(im, 64, 2), "<u2")
    assert plain[0] == 0xF800 and plain[1] == 0x001F or plain[64 * 64 // 4] == 0x001F
    d = film.picture(im, 64, 0)
    book, index = np.frombuffer(d, "<u2", 1024).reshape(256, 4), np.frombuffer(d, np.uint8, 1024, 2048)
    assert len(d) == 2048 + 1024 and (book[index[0]] == 0xF800).all() and (book[index[1023]] == 0).all()
    im[:32, :, 3] = 0
    d = film.picture(im, 64, 1)
    book, index = np.frombuffer(d, "<u2", 1024).reshape(256, 4), np.frombuffer(d, np.uint8, 1024, 2048)
    assert not (book[index[0]] & 0x8000).any() and (book[index[1023]] & 0x8000).all()


def test_film_without_the_program():
    pics = [np.full((256, 256, 3), 40 * k, np.uint8) for k in range(4)]
    d = film.frames(iter(pics), np.zeros(9000, np.float32), (640, 400))
    n, fps, rate, size, w, h = struct.unpack_from("<6I", d, 4)
    first = (32 + size + 2047) // 2048 * 2048
    assert (n, fps, w, h) == (4, 15, 640, 400) and len(d) == first + 4 * film.FRAME
    with pytest.raises(ValueError):
        film.frames(iter([]), None, (640, 480))


@pytest.mark.skipif(not film.tool(), reason="FFmpeg is not here")
def test_films(tmp_path):
    """an AVI made here, as nobody has a film of the games to give away"""
    subprocess.run([film.tool(), "-v", "error", "-f", "lavfi", "-i", "color=red:s=160x120:r=15:d=1", "-f", "lavfi", "-i", "sine=d=1", "-c:v", "cinepak", "-c:a", "pcm_s16le",
                    "-f", "avi", str(tmp_path / "intro.tgq")], check=True)
    (tmp_path / "bad.mad").write_bytes(b"MADk" + bytes(500))
    (tmp_path / "list.uv").write_text("ffconcat version 1.0\nfile intro.tgq\n")
    said = []
    names = make.build(str(tmp_path / "out"), [str(tmp_path)], said.append)
    assert "FILM00.BIN" in names and "FILM01.BIN" not in names and sum("left out" in s for s in said) == 2
    d = (tmp_path / "out" / "FILM00.BIN").read_bytes()
    n, _, _, _, w, h = struct.unpack_from("<6I", d, 4)
    assert n in (15, 16) and (w, h) == (640, 480)
    book, k = np.frombuffer(d, "<u2", 1024, len(d) - film.FRAME), d[len(d) - film.FRAME + 2048 + 5000]
    assert (book[4 * k:4 * k + 4] >> 11 > 28).all() and (book[4 * k:4 * k + 4] & 31 < 4).all(), "red"
    cat = (tmp_path / "out" / "CATALOG.BIN").read_bytes()
    assert struct.unpack_from("<I", cat, 24)[0] == 1 and cat[-48:].startswith(b"INTRO\0")


def test_what_the_console_reads_of_ours(tmp_path):
    names = make.build(str(tmp_path), line=lambda s: None)
    assert {f"CAM{i:02d}.BIN" for i in range(len(own.THEMES))} <= set(names) and "SPEECH.BIN" not in names and "FONT.BIN" not in names


# ------------------------------------------------- light, rain, reflections, strips
def rows_of(index):
    row = []
    for i in index:
        row.append(i & 0x7fff)
        if i & pack.END:
            assert len(row) > 2
            yield from (frozenset(row[k:k + 3]) for k in range(len(row) - 2))
            row = []
    assert not row, "the last row has an end"


def test_strips_keep_every_triangle():
    grid = [t for y in range(6) for x in range(6) for a in [y * 7 + x] for t in ((a, a + 1, a + 7), (a + 1, a + 8, a + 7))]
    odd = [(100, 101, 102), (0, 1, 200), (5, 5, 6)]           # alone, at an edge that has two already, and none at all
    index = pack.strips(grid + odd)
    want = sorted(sorted(t) for t in grid + odd[:2])
    assert sorted(sorted(t) for t in rows_of(index)) == want
    assert len(index) < 2 * len(want), "hardly better than one by one"


def test_light_is_black_at_its_edge():
    for game in ({}, {"glw0": np.full((32, 32, 4), 255, np.uint8)}):
        s = fx.sheet(game)[..., :3]
        assert s.shape == (128, 128, 3) and s[32, 32].min() > 150
        assert max(s[0, :64].max(), s[:64, 0].max(), s[63, :64].max(), s[:64, 63].max()) < 12
    m = fx.moon()[..., :3]
    assert m[32, 32].max() > 80 and m[0, 0].max() == 0


def test_strip_has_the_sky_on_top_and_repeats():
    ball = np.zeros((64, 64, 4), np.uint8)
    ball[..., 3], ball[:32, :, 0], ball[32:, :, 2] = 255, 90, 250          # the sky is at the lower rim
    s = fx.strip(ball).astype(int)
    assert s[2, :, 2].min() > 150
    assert np.abs(s[:, 0] - s[:, -1]).max() < 12, "a seam"


def test_rain_only_from_the_bank_for_bad_weather(tmp_path):
    assert fx.rain_of(str(tmp_path)) is None
    (tmp_path / "tram00w.bnk").write_bytes(b"nothing")
    (tmp_path / "tram00.bnk").write_bytes(b"nothing")
    assert fx.rain_of(str(tmp_path)) is None
    r = fx.rain()
    assert r.loop and .05 < np.std(r.samples) < .5


def test_files_of_light_and_rain(tmp_path):
    names = make.build(str(tmp_path), [], lambda s: None)
    assert {"FX.BIN", "RAIN.BIN"} | {f"SKY{k:02d}.BIN" for k in range(len(own.THEMES))} <= set(names)
    f = (tmp_path / "RAIN.BIN").read_bytes()
    assert struct.unpack_from("<I", f, 4)[0] == 4 and [struct.unpack_from("<I", f, 8 + 16 * k)[0] for k in range(4)] == [16, 17, 18, 19]
    f = (tmp_path / "HELI.BIN").read_bytes()
    assert f[:4] == b"RLC3" and all(struct.unpack_from("<H", f, 124 + 8 * k)[0] for k in (0, 2, 3, 4)), "a body, two rotors, a barrel"
    f = (tmp_path / "FX.BIN").read_bytes()
    assert struct.unpack_from("<I", f, 4)[0] == 2 and struct.unpack_from("<2H", f, 32 + 8 + 4) == (32, 1), "spikes with holes"


def test_helicopter():
    h = own.helicopter()
    assert len(h.wheels) == 3 and 7 < np.ptp(h.body.verts[:, 2]) < 11 and len(h.body.tris) < 700
    big, small, drum = (w[1].verts for w in h.wheels)
    assert np.allclose(np.ptp(drum, 0), (1.2, .84, .84), atol=.05)
    assert np.ptp(big[:, 1]) < .5 and np.hypot(big[:, 0], big[:, 2]).max() > 4.5, "the big rotor lies"
    assert np.ptp(small[:, 0]) < .1 and np.hypot(small[:, 1], small[:, 2]).max() < 1, "the small one stands"


def test_spike():
    s = fx.spike()
    assert s.shape == (32, 32, 4) and s[2, 0, 3] == 0 and s[25].min(0)[3] == 255 and set(np.unique(s[..., 3])) == {0, 255}
    given = np.full((16, 16, 4), 200, np.uint8)
    given[:8, :, 3] = 90
    assert fx.spike(given).shape == (32, 32, 4) and set(np.unique(fx.spike(given)[..., 3])) == {0, 255}


def test_rotor_fits_together():
    r = fx.rotor()
    assert r.loop == (0, len(r.samples)) and abs(r.samples[0] - r.samples[-1]) < .3 and np.abs(r.samples).max() <= 1
    for b in (fx.burst(), fx.boom()):
        assert b.loop is None and np.abs(b.samples[-1000:]).mean() < .05 and np.abs(b.samples).max() <= 1
