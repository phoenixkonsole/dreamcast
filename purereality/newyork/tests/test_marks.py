"""Bridges, the statue and the sea"""
import io
import json
import os
import struct
import sys

import pytest

np, shapely = pytest.importorskip("numpy"), pytest.importorskip("shapely")
for name in ("PIL", "scipy", "mapbox_earcut"):
    pytest.importorskip(name)
sys.path[:0] = [os.path.join(os.path.dirname(os.path.abspath(__file__)), p) for p in ("..", "../../convert")]
import looks  # noqa: E402
import marks  # noqa: E402
import town  # noqa: E402
from PIL import Image  # noqa: E402
from sources import flat  # noqa: E402


def test_towers_stand_on_their_bridge():
    name, (lat, lon), along, span, side, top, half, *_ = marks.BRIDGES[0]
    at = flat(np.array([lon]), np.array([lat]))[0]
    u = np.array(along) / np.hypot(*along)
    s = np.linspace(-800, 800, 80)
    roads = [(np.c_[at + (6 + o) * np.array((-u[1], u[0])) + s[:, None] * u, 40 - np.abs(s) / 40], 0, 0, 0, 0, 0, 0, True) for o in (-5, 5)]
    made = marks.bridges(roads)
    assert len(made) == 1 and len(made[0]) == 68
    v = np.array(struct.unpack_from("<15f", made[0])) / 100
    assert abs(np.hypot(v[2] - v[0], v[3] - v[1]) - span) < .1 and v[7] == pytest.approx(top, abs=.01)
    mid = (v[:2] + v[2:4]) / 2
    assert abs((mid - at) @ (-u[1], u[0]) - 6) < .5 and 30 < v[4] < v[6] < 41 and v[13] == v[14] == 0


def glb(path, p, t):
    """A figure as a scan comes"""
    pic = io.BytesIO()
    Image.new("RGB", (8, 8), (90, 90, 90)).save(pic, "PNG")
    data = [p.astype("<f4").tobytes(), np.zeros((len(p), 2), "<f4").tobytes(), t.astype("<u4").tobytes(), pic.getvalue()]
    views, at = [], 0
    for d in data:
        views.append({"buffer": 0, "byteOffset": at, "byteLength": len(d)})
        at += len(d) + -len(d) % 4
    j = {"scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}], "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "TEXCOORD_0": 1}, "indices": 2, "material": 0}]}],
         "accessors": [{"bufferView": 0, "componentType": 5126, "count": len(p), "type": "VEC3"}, {"bufferView": 1, "componentType": 5126, "count": len(p), "type": "VEC2"}, {"bufferView": 2, "componentType": 5125, "count": t.size, "type": "SCALAR"}],
         "bufferViews": views, "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}], "textures": [{"source": 0}], "images": [{"bufferView": 3}]}
    text = json.dumps(j).encode()
    text += b" " * (-len(text) % 4)
    body = b"".join(d + b"\0" * (-len(d) % 4) for d in data)
    path.write_bytes(struct.pack("<4sII", b"glTF", 2, 28 + len(text) + len(body)) + struct.pack("<I4s", len(text), b"JSON") + text + struct.pack("<I4s", len(body), b"BIN\0") + body)


def test_statue_is_as_tall_as_the_real_one(tmp_path):
    a, h = np.meshgrid(np.arange(40) * np.pi / 20, np.linspace(0, 12, 60))
    r = 2 - h / 12 + .1 * np.sin(5 * a)
    p = np.c_[(r * np.cos(a)).ravel() + 3, h.ravel(), (r * np.sin(a)).ravel()]
    i = np.arange(59 * 40).reshape(59, 40)
    n = np.roll(i, -1, 1)
    t = np.concatenate([np.stack([i, i + 40, n], -1).reshape(-1, 3), np.stack([n, i + 40, n + 40], -1).reshape(-1, 3)])
    glb(tmp_path / "s.glb", p, t)
    made = marks.statue(str(tmp_path / "s.glb"), -.6, (2000, 500, 120))
    last = 1e9
    for v, normal, colour, band in made:
        assert abs(np.ptp(v[:, 2]) - (marks.TORCH - marks.PEDESTAL)) < 1.5 and np.abs(v[:, :2]).max() < 10
        tris = (band != 0xffff).sum() - 2 * (band == 0xffff).sum()
        assert tris < last and band[band != 0xffff].max() < len(v) and (normal[:, :2] * v[:, :2]).sum() > 0 and colour.max() <= 255
        last = tris
    assert marks.slices(np.array([marks.LIBERTY, marks.LIBERTY, (0, 0)]), np.array((60.0, 20.0, 60.0))).tolist() == [True, False, False]


def test_water_fits_its_other_side():
    deep, mirror = looks.sea(Image.new("RGB", (1024, 256), (120, 160, 210)), np.random.default_rng(1))
    for im in (deep, mirror):
        a = np.asarray(im, float).mean(2)
        assert np.abs(a[:, 0] - a[:, -1]).mean() < 2 * np.abs(np.diff(a, axis=1)).mean() + 1 and a.std() > 1


def test_rivers_are_as_high_as_the_sea():
    at = lambda x, y, u, v: shapely.box(*(np.array((x, y)) * town.CELL + town.LOW), *(np.array((u, v)) * town.CELL + town.LOW))        # noqa: E731
    high, sea = town.level(np.full((60, 60), 4.0), np.array([at(-.5, -.5, 20.5, 20.5), at(20.5, 4.5, 40.5, 6.5), at(44.5, 44.5, 46.5, 46.5)]))
    assert high[10, 10] == high[5, 30] == town.SEA and high[45, 45] == high[30, 30] == 4 and len(sea) == 2
    far = town.coarse(high)
    assert far[2, 2] == far[1, 1] == town.SEA and far[10, 10] == 4
