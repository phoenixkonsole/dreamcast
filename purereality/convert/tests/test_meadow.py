import struct
import sys
from pathlib import Path
from types import SimpleNamespace

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from colours import cut  # noqa: E402
from meadow import CELL, meadow, places, portrait  # noqa: E402


def stands(n):
    r = np.random.default_rng(1)
    m = np.tile(np.eye(4), (n, 1, 1))
    m[:, :3, 3] = r.uniform((-3000, -2000, 0), (3000, 2000, 300), (n, 3))
    m[:, :3, :3] *= r.uniform(1, 3, n)[:, None, None]
    return m


def test_every_place_is_found_again():
    m = stands(5000)
    n, low, top, cells, spots = places(m)
    assert len(cells) == 20 * n and len(spots) == 8 * len(m)
    s, back = np.frombuffer(spots, np.uint8).reshape(-1, 8), []
    for i in range(n):
        x, y, z, high, first, many = struct.unpack_from("<hhffII", cells, 20 * i)
        q = s[first:first + many]
        up = q[:, 2:4].copy().view("<u2")[:, 0] / 65535 * high + z
        back.append(np.stack([low[0] + x * CELL + (q[:, 0] + .5) * CELL / 256, low[1] + y * CELL + (q[:, 1] + .5) * CELL / 256, up], 1))
    back = np.concatenate(back)
    assert len(back) == len(m)
    for p in m[::97, :3, 3]:
        assert np.abs(back - p).max(1).min() < 2.5


def test_the_first_ones_of_a_square_are_spread():
    _, _, _, cells, spots = places(stands(4000))
    first, many = struct.unpack_from("<II", cells, 12)
    q = np.frombuffer(spots, np.uint8).reshape(-1, 8)[first:first + many // 2, :2].astype(float)
    assert q.shape[0] > 10 and np.all(np.ptp(q, 0) > 60)


def test_head():
    data = meadow(3, 10.0, 20.0, -1.0, stands(100))
    material, n, tufts = struct.unpack_from("<III", data)
    assert material == 3 and tufts == 100 and len(data) == 44 + 20 * n + 800


def test_portrait_of_a_blade():
    m = SimpleNamespace(points=np.array([[-5, 0, 0], [5, 0, 0], [0, 0, 20]], np.float32), uv=np.zeros((3, 2), np.float32), normals=np.tile([0, -1, 0], (3, 1)).astype(np.float32),
                        parts=[(0, np.array([[0, 1, 2]]))])
    px, half, tall, sink = portrait(m, lambda i: (np.array([[[0, 1, 0]]], np.float32), np.ones((1, 1, 1), np.float32)), 32)
    assert (half, tall, sink) == (5, 20, 0)
    wide = (px[..., 3] > .5).sum(1)
    assert wide[-2] > 28 and wide[1] < 5            # broad below, a tip above
    assert px[20, 16, 1] > px[20, 16, 0]


def test_cut_out_of_white():
    px = np.ones((32, 32, 4))
    px[8:24, 12:20, :3] = (.1, .4, .1)
    a = cut(px)
    assert a[16, 16] == 1 and a[2, 2] == 0
    assert cut(np.full((32, 32, 4), .5)) is None and cut(np.ones((32, 32, 4))) is None
