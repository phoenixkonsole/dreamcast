"""Data of Boreout DC: python -m pytest boreout/tests. With BOREOUT_IMAGE=the player's image its tracks are checked too."""
import os
import sys

import numpy as np
import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "../tools"), os.path.join(HERE, "../../sodium/tools"), os.path.join(HERE, "../../redline/tools")]
from bdata import backdrop, course, front, ground, make, own, pack, pictures, tracks, traffic  # noqa: E402

IMAGE = os.environ.get("BOREOUT_IMAGE")


def road_missing(segments, pos):
    """share of the points of the driving line with no visible surface within 2 m above or below"""
    seg, _ = course.segments_under(pos, segments)
    world = {}

    def tris(i):
        if i not in world:
            s = segments[i]
            v = (s.pos / tracks.UNIT) @ s.matrix[:3] + s.matrix[3]
            world[i] = v[np.concatenate([p.tris[:, :, 0] for p in s.parts])] if s.parts else np.zeros((0, 3, 3))
        return world[i]
    miss, some = 0, range(0, len(pos), 5)
    for i in some:
        t = np.concatenate([tris((seg[i] + j) % len(segments)) for j in (-1, 0, 1)])
        a, b, c = t[:, 0], t[:, 1], t[:, 2]
        d = (b[:, 2] - c[:, 2]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 2] - c[:, 2])
        ok = np.abs(d) > 1e-5
        d = np.where(ok, d, 1)
        x, z = pos[i][0] - c[:, 0], pos[i][2] - c[:, 2]
        u = ((b[:, 2] - c[:, 2]) * x + (c[:, 0] - b[:, 0]) * z) / d
        w = ((c[:, 2] - a[:, 2]) * x + (a[:, 0] - c[:, 0]) * z) / d
        in_ = ok & (u >= -1e-3) & (w >= -1e-3) & (u + w <= 1.001)
        y = u * a[:, 1] + w * b[:, 1] + (1 - u - w) * c[:, 1]
        miss += not (in_ & (np.abs(y - pos[i][1]) < 2)).any()
    return miss / len(some)


def test_own_road_is_visible():
    segments, _, line = own.track()
    assert road_missing(segments, line[0]) == 0


def test_files_without_an_image():
    out = make.make()
    assert set(out) == {"T00.BIN", "C00.BIN", "E00.BIN", "M00.BIN", "M01.BIN", "SOUNDS.BIN", "FRONT.BIN", "CATALOG.BIN"} and out["CATALOG.BIN"][:4] == b"BDK2"


def test_missing_ground_is_filled():
    segments, pics, line = own.track()
    under = course.segments_under(line[0], segments)[0]
    whole = set(pics)
    assert ground.fill(segments, line, under, whole) == 0           # nothing is missing on our own road
    s = segments[under[40]]
    before, s.faces = len(s.faces), s.faces[:0]
    assert before and ground.fill(segments, line, under, whole) > 0 and len(s.faces)
    h = ground._under(s.points[s.faces[:, :3]], line[0][40][None, [0, 2]])
    assert np.nanmin(np.abs(h - line[0][40][1])) < .5


def test_sky_and_backdrop_become_chunks():
    segments, pics, line = own.track()
    tri = np.array([[[0, 0, 0], [30, 0, 0], [0, 30, 0]]], np.float32)
    piece = lambda sky, at: backdrop.Piece(sky, "~x", tri + np.float32(at), np.zeros((1, 3, 2), np.float32), np.full((1, 3, 3), 128, np.uint8))
    on_road = piece(False, (0, 0, 0))
    on_road.pos = (np.array([[[0, 0, 0], [4, 0, 0], [0, 0, 4]]]) + line[0][10]).astype(np.float32)
    b = pack.track(segments, pics, line, haze=(1, 2, 3), around=[piece(True, (0, 0, 0)), piece(False, (900, 50, 900)), on_road], more={"~x": np.full((8, 8, 4), 255, np.uint8)})
    head = np.frombuffer(b, "<u4", 21)
    assert b[:4] == b"BDT3" and head[8] == 0x010203
    far = [b[head[11] + 44 * i + 42] for i in range(head[4])]
    assert [far.count(k) for k in (1, 2, 3)] == [1, 1, 1]


@pytest.mark.skipif(not IMAGE, reason="BOREOUT_IMAGE is not set")
def test_all_of_the_disc_is_understood():
    d = make.Disc(IMAGE)
    low = {k.lower(): k for k in d.files}
    assert len(traffic.load(d.read(low["trafcars/trafficgcn.tra"]))[1]) == 15
    lines = []
    assert front.front(lambda k: d.read(low[k]) if k in low else None, lines.append)[:4] == b"BDP1" and not lines
    for k in low:
        if k.endswith(".pss"):
            haze, pieces, pics = backdrop.load(d.read(low[k]))
            assert any(p.sky for p in pieces) and any(not p.sky for p in pieces) and all(p.texture in pics for p in pieces), k
            assert not [n for n, px in pics.items() if px.shape == (8, 8, 4)], k            # every picture could be read


@pytest.mark.skipif(not IMAGE, reason="BOREOUT_IMAGE is not set")
@pytest.mark.parametrize("name", [r + t for t in make.COURSES for r in ("", "rev/")])
def test_road_of_the_disc_is_visible(name):
    d = make.Disc(IMAGE)
    low, t = {k.lower(): k for k in d.files}, name.split("/")[-1]
    base = f"tracks/{name}/{t}"
    if base + ".psw" not in low:
        pytest.skip("not on this disc")
    segments, _ = tracks.load(d.read(low[base + ".psw"]))
    assert road_missing(segments, course.nodes(d.read(low[base + "1gcn.sgd"]))[0]) < .05
