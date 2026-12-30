"""python -m pytest crazytaxi3/tests; with CT3_DEMO=folder of the unpacked demo also against the real files"""
import os
import struct
import sys

import numpy as np
import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../tools"))
import convert  # noqa: E402
from ctdata import collision, model, texture  # noqa: E402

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


def places(data):
    """all triangles of a CTM1 file as places of their corners, read as the header of convert.py says"""
    npic, nmesh, nblock, nbatch, nv, ni, _ = struct.unpack_from("<7I", data, 4)
    at = 32 + 12 * npic + 24 * nmesh
    blocks = [struct.unpack_from("<5f2I2H", data, at + 32 * i) for i in range(nblock)]
    at += 32 * nblock
    batches = [struct.unpack_from("<HHIH", data, at + 16 * i) for i in range(nbatch)]
    at += 16 * nbatch
    v = np.frombuffer(data, "<i2", nv * 6, at).reshape(-1, 6)
    index = np.frombuffer(data, "<u2", ni, at + 12 * nv)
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


def test_dented():
    up = np.float32([[0, 1, 0]])
    for turn in range(4):                               # the dent may be at any corner
        p = np.float32([[[1, 0, 1], [4, 0, 0], [0, 0, 0], [0, 0, 4]]])[:, np.roll(range(4), turn)]
        _, q, s, k = collision.convex(up, p, np.uint32([7]), np.uint32([3]))
        area = np.abs(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])[:, 1]) / 2
        assert len(q) == 2 and abs(area.sum() - 4) < 1e-5 and list(s) == [7, 7] and list(k) == [3, 3]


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
    normals, corners, _, _ = collision.read(open(os.path.join(media, "collision/col_lv.bin"), "rb").read())
    assert len(normals) > 25000 and np.isfinite(corners[:, :3]).all()
