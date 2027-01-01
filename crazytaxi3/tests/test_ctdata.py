"""python -m pytest crazytaxi3/tests; with CT3_DEMO=folder of the unpacked demo also against the real files"""
import os
import re
import struct
import sys

import numpy as np
import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../tools"))
import convert as _  # noqa: E402,F401  (sets the path)
from ctdata import city, collision, convert, figure, model, motion, program, sound, texture, things  # noqa: E402

DEMO = os.environ.get("CT3_DEMO")


def small():
    corners = struct.pack("<3fI2f", 0, 0, 0, 0, 0, 0) + struct.pack("<3fI2f", 1, 0, 0, 0, 1, 0) + struct.pack("<3fI2f", 0, 1, 0, 0, 0, 1)
    part = struct.pack("<I7f9I", 0xcc000007, *[0] * 7, *[0] * 9) + struct.pack("<4I", 0x80600005, 0x11, 0x40000000, 0x20000002)
    part += struct.pack("<II3H2x", 0x30000000, 3, 0, 1, 2)
    return b"GXMD" + struct.pack("<HH", 1, 1) + struct.pack("<HHBBH", 3, 0xdd00, 6, 0x13, 0) + corners + struct.pack("<IHH7f", 1, 1, 0, *[0] * 7) + part


def test_model():
    b = model.Bank(small())
    p = b.meshes[0].parts[0]
    assert p.textures == [5] and p.tris.tolist() == [[0, 1, 2]]
    assert b.corners(0)[1].tolist() == [[0, 0], [1, 0], [0, 1]]
    with pytest.raises(ValueError):
        model.Bank(small()[:-20])


def test_picture():
    head = b"GXTX" + struct.pack("<HHIHH", 2, 2, 8, 1, 5)
    assert texture.decode(head + struct.pack("<4H", 0xf800, 0x07e0, 0x001f, 0xffff))[..., :3].tolist() == [[[255, 0, 0], [0, 255, 0]], [[0, 0, 255], [255, 255, 255]]]
    head = b"GXTX" + struct.pack("<HHIHH", 2, 2, 8, 1, 4)
    assert texture.decode(head + struct.pack("<4H", 0x00ff, 0xffcb, 0x8000, 0xff52)).tolist() == [[[255, 255, 255, 0], [0xcb, 0xcb, 0xcb, 255]], [[0, 0, 0, 128], [0x52, 0x52, 0x52, 255]]]


def places(data):
    """all triangles of a CTM3 file as places of their corners, read as the header of convert.py says"""
    npic, nmesh, nblock, nbatch, nv, ni, _ = struct.unpack_from("<7I", data, 4)
    at = 32 + 12 * npic + 24 * nmesh
    blocks = [struct.unpack_from("<5f2I2H", data, at + 32 * i) for i in range(nblock)]
    at += 32 * nblock
    batches = [struct.unpack_from("<HHIH", data, at + 16 * i) for i in range(nbatch)]
    at += 16 * nbatch
    v = np.frombuffer(data, "<i2", nv * 8, at).reshape(-1, 8)
    index = np.frombuffer(data, "<u2", ni, at + 16 * nv)
    out = []
    for x, y, z, _, scale, first, batch, _, n in blocks:
        for pic, _, start, count in batches[batch:batch + n]:
            assert pic == 0xffff or pic < npic
            row = []
            for k in index[start:start + count]:
                row.append(first + int(k & 0x7fff))
                if len(row) > 2:
                    out.append(v[row[-3:], :3] * scale + (x, y, z))
                if k & 0x8000:
                    row = []
            assert not row
    return np.array(out)


def test_normals():
    b = model.Bank.__new__(model.Bank)
    b.data = struct.pack("<3fI", 0, 0, 0, 1023) + struct.pack("<3fI", 0, 0, 0, (1025 << 11) | 511 << 22)
    b.buffers = [(0, 2, 4, model.NORMAL)]
    assert b.normals(0).tolist() == [[1, 0, 0], [0, -1, 1]]


def test_convert_small():
    art = struct.pack("<8I", 6, *[32] * 6, 0) + b"GXTX" + struct.pack("<HHIHH", 8, 8, 128, 1, 5) + bytes(128)
    got = places(convert.bank(small(), art, 16)[0])
    assert np.allclose(sorted(got[0].tolist()), [[0, 0, 0], [0, 1, 0], [1, 0, 0]], atol=1e-3)


@pytest.mark.skipif(not DEMO, reason="needs CT3_DEMO")
@pytest.mark.parametrize("n", ["44", "00", "07"])
def test_convert_demo(n):
    media = os.path.join(DEMO, "media")
    mdl, art = (open(os.path.join(media, f"bank{n}.{e}"), "rb").read() for e in ("mdl", "art"))
    b = model.Bank(mdl)
    want = np.concatenate([b.corners(p.buffer)[0][p.tris] for m in b.meshes for p in m.parts if len(p.tris)])
    got = places(convert.bank(mdl, art, 16)[0])
    assert len(got) == len(want)

    def key(t):
        mid = np.sort(np.rint(t.mean(1) * 10), 0)
        return mid
    assert np.abs(key(got) - key(want)).max() <= 1


def test_triangles_on_the_ground():
    up = np.float32([[0, 1, 0]] * 2)
    p = np.float32([[[1, 0, 1], [3, 0, 0], [0, 0, 0], [0, 0, 3]], [[0, 0, 0], [0, 0, 1], [1, 0, 1], [1, 0, 0]]])
    _, q, s, k = collision.convex(up, p, np.uint32([7, 8]), np.uint32([3, 4]))
    assert q[0].tolist() == [[3, 0, 0], [0, 0, 0], [0, 0, 3], [0, 0, 3]] and (q[1] == p[1]).all() and list(s) == [7, 8] and list(k) == [3, 4]


@pytest.mark.skipif(not DEMO, reason="needs CT3_DEMO")
def test_demo():
    media = os.path.join(DEMO, "media")
    names = [n for n in os.listdir(media) if n.endswith(".mdl")]
    assert names
    for n in names:
        b = model.Bank(open(os.path.join(media, n), "rb").read())
        d = open(os.path.join(media, n[:-3] + "art"), "rb").read()
        pictures = [texture.decode(d, p) for p in texture.places(d)]
        assert all(t < len(pictures) for m in b.meshes for p in m.parts for t in p.textures), n
        for i in range(len(b.buffers)):
            assert np.isfinite(b.corners(i)[0]).all(), (n, i)
    normals, corners, _, used = collision.read(open(os.path.join(media, "collision/col_lv.bin"), "rb").read())
    assert len(normals) > 25000 and np.isfinite(corners[:, :3]).all()
    three = corners[used == 3].astype(float)
    far = np.linalg.norm(three[:, 1:] - three[:, :1], axis=2).max(1)          # the first is the middle of the ball around them, not a corner
    assert (far <= np.linalg.norm(three[:, 1:] - np.roll(three[:, 1:], 1, 1), axis=2).max(1) * .667 + .1).all()


def test_motion():
    curve = struct.pack("<2I", 2, 2) + struct.pack("<3f", 0, 10, 20) + struct.pack("<8f", 0, 0, 1, 5, 0, 0, 0, 15)
    m, = motion.read(struct.pack("<3If", 20, 1, 21, 60) + curve)
    assert [m.sample(t)[0] for t in (0, 5, 10, 30)] == [5, 10, 15, 15]


def test_limb():
    a, b = np.float64([0, 10, 0]), np.float64([0, 2, 1])
    (thigh, start), (shin, knee) = figure.limb(a, np.float64([0, 6, -5]), b, 5, 5, 1)[0]
    assert np.allclose(start, a) and np.allclose(knee, a + thigh[:, 0] * 5) and np.allclose(knee + shin[:, 0] * 5, b) and knee[2] < 0
    for m in (thigh, shin):
        assert np.allclose(m @ m.T, np.eye(3)) and np.isclose(np.linalg.det(m), 1)
    assert sorted(figure.PARTS) == [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 14, 15, 16, 20]


def test_quaternion():
    for v in ((10, 20, 30), (180, 0, 0), (0, 180, 0), (0, 0, 180), (170, -120, 90)):
        m = figure.turn(v)
        x, y, z, w = city.quaternion(m)
        assert np.allclose(m, [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                               [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def test_lanes():
    one, two = np.zeros((9, 3), "<f4"), np.zeros((9, 3), "<f4")
    one[:, 0], two[:, 0] = np.arange(9) * 30, 240 + np.arange(9) * 30
    data = b"".join(p.tobytes() + struct.pack("<2I", len(p), 0xeeeeeeee) for p in (one, two))
    cars = bytearray(50 * 16)                           # one group: its head, then place 48; the other heads are empty
    struct.pack_into("<3f2H", cars, 16, 5, 6, 7, 0x4000, 48)
    struct.pack_into("<3f2H", cars, 48 * 16, 8, 9, 10, 0x8000, 0xffff)
    out = city.lanes(data, bytes(cars))
    assert struct.unpack_from("<3I", out, 4) == (2, 6, 2)
    assert np.allclose(np.frombuffer(out, "<f4", 8, 16), [5, 6, 7, np.pi / 2, 8, 9, 10, np.pi])
    assert struct.unpack_from("<I3H", out, 48) == (0, 3, 1, 1) and struct.unpack_from("<I2H", out, 64) == (3, 3, 0)


def test_adpcm():
    """read back as the sound chip does"""
    want = np.sin(np.arange(4000) * .05) * 12000
    value, step, got = 0, 127, []
    for b in sound.adpcm(want):
        for c in (b & 15, b >> 4):
            change = step * (2 * (c & 7) + 1) >> 3
            value = min(max(value + (-change if c & 8 else change), -32768), 32767)
            step = min(max(step * int(sound.STEPS[c & 7]) >> 8, 127), 24576)
            got.append(value)
    assert np.abs(np.array(got) - want)[200:].max() < 1500


@pytest.mark.skipif(not DEMO, reason="needs CT3_DEMO")
def test_demo_rest():
    def read(n):
        with open(os.path.join(DEMO, "media", n), "rb") as f:
            return f.read()
    assert len(motion.read(read("fcvsel.bin"))) == 21
    for name, n in city.MOVES:
        m = motion.read(read(name))[n]
        for part, _ in figure.pose(m.sample(m.frames / 2)):
            assert np.isclose(np.linalg.det(part), 1)
    exe = read("../ct3demo.exe")
    grounds, (night, lamps), bodies = program.goals(exe), program.lamps(exe), program.bodies(exe)
    assert len(grounds) == 40 and len(lamps) == 16 and len(bodies) == 44 and 0 < night.min() and lamps[:, 4:].max() <= 1 and max(map(len, bodies)) <= 20
    middle = [g.mean(0) for g in grounds]
    fares = city.fares(read("pasdat/ct2kc2_0.d00"), read("people/ppl_c2.bin"), read("landmark_lv.bin"), city.Ways(read("spline/spl_lv.bin")), grounds)
    assert fares[:4] == b"CTF2"
    rides = [struct.unpack_from("<3f3I2B12B", fares, 16 + 40 * i) for i in range(struct.unpack_from("<I", fares, 4)[0])]
    assert len(rides) > 340 and {r[7] for r in rides} == {0, 1}
    for r in rides:
        to = [[k for k in r[8 + 4 * n:12 + 4 * n] if k != 255] for n in range(3)]
        assert all(k < city.GOALS for x in to for k in x) and max(map(len, to)) >= (2 if r[7] else 1) and (r[7] or max(map(len, to)) == 1)
        # the way along the roads is never much shorter than the straight one
        assert all(np.linalg.norm(middle[to[n][0]] - r[:3]) - 1 <= r[3 + n] / 2.5 < 2e5 for n in range(3) if to[n])
    s = sound.sounds({n: read(n) for n in {n for n, _ in sound.SOUNDS} | set(sound.ENGINE)})
    assert struct.unpack_from("<I", s, 4)[0] == len(sound.SOUNDS)
    rows = things.read(read("setobj/sobj_c2.bin"))
    assert len(rows) > 400
    packed = things.pack(rows, model.Bank(read("bank00.mdl")), bodies)
    models, kinds, count = struct.unpack_from("<3I", packed, 4)
    assert count == len(rows) and len(packed) == 16 + 100 * models + 16 * kinds + 16 * count


def test_things():
    """a thing in two groups counts once, one of an unknown kind not at all"""
    data = struct.pack("<3f3I8x", 0, 0, 0, 0, 2, 96) + struct.pack("<3f3I8x", 9, 0, 0, 0, 1, 96) + bytes(32)
    data += struct.pack("<3fI2H12x", 1, 2, 3, 0x4000, 8, 2) + struct.pack("<3fI2H12x", 1, 2, 3, 0, 99, 0)
    assert things.read(data) == [(1, 2, 3, 0x4000, 8, 2)]
    assert things.model_of(8, 2) == 91 and things.models(things.read(data)) == [81, 91] and things.model_of(29, 2) == 40


def test_knees():
    """the thigh ends where the shin begins, whatever the pose"""
    v = np.zeros((17, 3))
    v[11], v[12], v[14], v[15] = (-1, -3, -4), (-1, -8, 0), (1, -3, -4), (1, -7, 1)
    bones = figure.pose(v.reshape(-1))
    for thigh in (1, 4):
        (turn, at), (_, knee) = bones[thigh:thigh + 2]
        assert np.allclose(at + turn @ (figure.THIGH, 0, 0), knee)


def test_light():
    """light where the game starts: from everywhere, from the lamps, its own; painted corners keep their colour for other lights"""
    from ctdata import convert
    one, front, laws = np.ones((1, 3)), np.array([[0.], [1.]]), {}
    light, keeps, which = convert.shine([one * .5, one * .5, one * 0, front, 0, 1, front], np.arange(2), laws)
    assert np.allclose(light, [[.5, .4, .25], [1, .9, .6]]) and keeps.tolist() == [0, 255] and which == 0
    light, keeps, which = convert.shine([one, one * 0, one * 0, front, 1, 2, np.array([[1, 0, 0], [0, 1, .0]])], np.arange(2), laws)
    assert np.allclose(light, [[2, 0, 0], [0, 1.6, 0]]) and keeps.tolist() == [0xf800, 0x7e0] and which == 1 and len(laws) == 2


def test_bodies():
    """what flies off: numbers of the demo, or those of a box around it; signs break into the next number"""
    turns, corners = things.body(86, np.zeros((1, 3)), [np.array([[0, k, 0], [0, -k, 0.]]) for k in range(1, 45)])
    assert abs(turns - 2.5 / 14 ** 2) < 1e-9 and corners.tolist() == [[0, 140, 0], [0, -140, 0]]      # a barrel rolls
    turns, corners = things.body(9999, np.array([[-1, -2, 0], [1, 2, 3.]]), [])
    assert abs(turns - 2.5 / 14) < 1e-6 and corners.min(0).tolist() == [-10, -20, 0] and corners.max(0).tolist() == [10, 20, 30]
    assert things.pieces(6, 1) == (104,) and things.pieces(1, 0) == () and all(len(things.pieces(k, 0)) <= 10 for k in things.KINDS)
    assert {n for q in things.HEARD.values() for n in q} == set(sound.KNOCKS) and set(things.HEARD) == set(things.KINDS)


def test_gain():
    """a picture shown twice as bright everywhere becomes twice as bright, one shown once stays"""
    from ctdata import convert
    dark, area = np.full((8, 8, 4), 60, "u1"), np.ones(5)
    assert convert.best_gain(dark, np.ones(5), area) == 1 and abs(convert.best_gain(dark, np.full(5, 2.), area) - 2) < .11


def test_layers():
    """a picture that covers another becomes a part of its own, by the second place"""
    from ctdata import model
    part = model.Part((0,) * 7, (0x8000001,) + (0,) * 8, [16, 315], 0, np.zeros((1, 3), int), True, [("*", 1), ("over", 1)], [3, 0])
    one, two = model.layers(part)
    assert (one.textures, one.lit, one.second) == ([16], True, False) and (two.textures, two.lit, two.second, two.ways) == ([315], False, True, [0])
    part.how[1] = ("*", 1)
    assert model.layers(part) == [part]


def test_seams():
    """a square that glows gets one seam around it, outward; next to more of the same or where it is dark there is none"""
    from ctdata import halo
    q = np.array([[0, 0, 0], [20, 0, 0], [20, 20, 0], [0, 20, 0.]])
    square = q[[[0, 1, 2], [0, 2, 3]]]
    (places_, ways, light, last, own), = halo.seams(square, np.ones((2, 3, 3)))
    assert len(places_) == 5 and last.tolist() == [False] * 4 + [True] and len(own) == 2
    assert (np.sign(places_ - 10)[:, :2] == np.sign(ways)[:, :2]).all() and not ways[:, 2].any() and set(np.abs(ways[:, :2]).ravel()) == {64}
    assert not list(halo.seams(square, np.full((2, 3, 3), .05)))
    both = np.concatenate((square, square + (20, 0, 0)))
    assert sum(len(p) for p, *_ in halo.seams(both, np.ones((4, 3, 3)))) == 7               # nothing between the two
    box = np.array([[[0, 0, 0], [20, 0, 0], [20, 20, 0]], [[20, 0, 0], [0, 0, 0], [0, 0, 20.]]])
    assert [len(p) for p, *_ in halo.seams(box, np.ones((2, 3, 3)))] == [3, 3] and [len(p) for p, *_ in halo.seams(box[:, ::-1], np.ones((2, 3, 3)))] == [4, 4]    # in a corner none, at one outward two


def test_soft_picture():
    """the light stays the same, its edges become soft in each smaller copy"""
    from ctdata import halo
    p = np.zeros((64, 64, 3))
    p[:, :32] = 200
    assert np.allclose(halo.blur(p, 4).mean(), p.mean()) and 90 < halo.blur(p, 4)[5, 31, 0] < 125 and halo.blur(p, 4)[5, 16, 0] > 195
    data, w, h, flags = halo.encode(p, 64, 1)
    assert (w, h, flags) == (64, 64, 0) and len(data) == 2048 + sum(max(1, (64 >> k) ** 2 // 4) for k in range(7))


def test_loudness():
    """a thing sounds when hit and when it comes down, both are on the disc"""
    for hit, down in things.HEARD.values():
        assert (sound.TAXI, hit) in sound.SOUNDS and (sound.TAXI, down) in sound.SOUNDS
    assert things.HEARD[8] == (28, 25)


def test_unpacks_all():
    """every file the source names is taken out of the installer"""
    folder = os.path.dirname(convert.__file__)
    source = "".join(open(os.path.join(folder, n), encoding="utf-8").read() for n in os.listdir(folder) if n.endswith(".py"))
    names = set(re.findall(r'"((?:aiff|collision|ics|music|pasdat|people|se|setobj|spline|sprites)/[\w/]+\.\w{3})"', source))
    assert "ics/angellow.ics" in names and not [n for n in names if not convert.WANTED.fullmatch("media/" + n)]


def test_ways():
    """along the lines, over the gap between two of them, never less than straight on; the thin lanes do not count"""
    def line(*p):
        return struct.pack(f"<{3 * len(p)}fI", *np.ravel(p), len(p))
    data = line(*((300 * i, 0, 0) for i in range(11))) + line(*((3000, 0, 300 * i) for i in range(1, 11))) + line(*((30 * i, 0, 30 * i) for i in range(101)))
    w = city.Ways(data)
    assert len(w.p) == 21
    to = (3000, 0, 3000)
    assert np.isclose(w.far((0, 0, 0), w.field(to), to), 5700, atol=600) and np.isclose(w.far((3000, 0, 2900), w.field(to), to), 100)


def test_program():
    """tables are taken only from the program of the demo, and by its own places"""
    b = bytearray(program.SIZE)
    b[:2] = b"MZ"
    for i in range(program.COUNT):
        struct.pack_into("<2I", b, program.GOALS + 8 * i, 3, program.BASE + 0x140000 + 36 * i)
        struct.pack_into("<9f", b, 0x140000 + 36 * i, i, 0, 0, i, 0, 3, i + 3, 0, 0)
    struct.pack_into("<27f", b, program.LAMPS, 1, 2, 3, 400, .5, *[7] * 22)
    grounds = program.goals(bytes(b))
    assert len(grounds) == 40 and grounds[5].tolist() == [[5, 0, 0], [5, 0, 3], [8, 0, 0]]
    night, lamps = program.lamps(bytes(b))
    assert lamps[:, :4].tolist() == [[1, 3, 400, .5]] and len(night) == 6
    for bad in (b"MZ", bytes(program.SIZE), bytes(b)):
        with pytest.raises(ValueError):
            program.bodies(bad)


def test_no_tables_of_the_demo():
    """no long rows of places of the city in the sources: they belong to the demo and are read from it"""
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    for folder in ("game", "tools", "tools/ctdata"):
        for name in os.listdir(os.path.join(root, folder)):
            if name.endswith((".py", ".c", ".h")):
                with open(os.path.join(root, folder, name), encoding="utf-8") as f:
                    text = re.sub(r"STEP = np.array\(.*?\]\)", "", f.read(), flags=re.S)       # but the steps of ADPCM, which all share
                for row in re.findall(r"(?:-?\d+(?:\.\d*)?f?[\s,(){}]+){60,}", text):
                    assert len(re.findall(r"\b\d{4,}(?:\.\d*)?f?\b", row)) < 20, name
