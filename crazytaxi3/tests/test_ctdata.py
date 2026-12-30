"""python -m pytest crazytaxi3/tests; with CT3_DEMO=folder of the unpacked demo also against the real files"""
import os
import struct
import sys

import numpy as np
import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../tools"))
import convert as _  # noqa: E402,F401  (sets the path)
from ctdata import city, collision, convert, figure, model, motion, sound, texture, things  # noqa: E402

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
    """all triangles of a CTM2 file as places of their corners, read as the header of convert.py says"""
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
    out = city.lanes(data)
    assert struct.unpack_from("<2I", out, 4) == (2, 6)
    assert struct.unpack_from("<I3H", out, 12) == (0, 3, 1, 1) and struct.unpack_from("<I2H", out, 28) == (3, 3, 0)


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
    fares = city.fares(read("pasdat/ct2kc2_0.d00"), read("people/ppl_c2.bin"), read("landmark_lv.bin"), read("spline/spl_lv.bin"))
    assert fares[:4] == b"CTF1" and struct.unpack_from("<I", fares, 4)[0] > 100
    s = sound.sounds({n: read(n) for n in {n for n, _ in sound.SOUNDS} | set(sound.ENGINE)})
    assert struct.unpack_from("<I", s, 4)[0] == len(sound.SOUNDS)
    assert sum(fares[16 + 24 * i + 12] > 63 for i in range(struct.unpack_from("<I", fares, 4)[0])) == 0
    groups = city.fares(read("pasdat/ct2kc2_0.d00"), read("people/ppl_c2.bin"), read("landmark_lv.bin"), read("spline/spl_lv.bin"), read("pasdat/ct2kc2_1.d00"))
    found = [groups[16 + 24 * i + 12:40 + 24 * i] for i in range(struct.unpack_from("<I", groups, 4)[0]) if groups[16 + 24 * i + 12] > 63]
    assert len(found) > 100 and all(g[1] < 40 and g[2] < 40 and g[1] != g[2] for g in found)
    rows = things.read(read("setobj/sobj_c2.bin"))
    assert len(rows) > 400
    packed = things.pack(rows, model.Bank(read("bank00.mdl")))
    models, kinds, count = struct.unpack_from("<3I", packed, 4)
    assert count == len(rows) and len(packed) == 16 + 16 * models + 8 * kinds + 16 * count


def test_things():
    """a thing in two groups counts once, one of an unknown kind not at all"""
    data = struct.pack("<3f3I8x", 0, 0, 0, 0, 2, 96) + struct.pack("<3f3I8x", 9, 0, 0, 0, 1, 96) + bytes(32)
    data += struct.pack("<3fI2H12x", 1, 2, 3, 0x4000, 8, 2) + struct.pack("<3fI2H12x", 1, 2, 3, 0, 99, 0)
    assert things.read(data) == [(1, 2, 3, 0x4000, 8, 2)]
    assert things.model_of(8, 2) == 91 and things.models(things.read(data)) == [88, 91] and things.model_of(29, 2) == 40


def test_knees():
    """the thigh ends where the shin begins, whatever the pose"""
    v = np.zeros((17, 3))
    v[11], v[12], v[14], v[15] = (-1, -3, -4), (-1, -8, 0), (1, -3, -4), (1, -7, 1)
    bones = figure.pose(v.reshape(-1))
    for thigh in (1, 4):
        (turn, at), (_, knee) = bones[thigh:thigh + 2]
        assert np.allclose(at + turn @ (figure.THIGH, 0, 0), knee)
