import numpy as np

from d3dc import pieces, skinlod, world


def grid(n, at=(0.0, 0.0, 0.0), step=8.0):
    pos = [(at[0] + x * step, at[1] + y * step, at[2]) for y in range(n + 1) for x in range(n + 1)]
    tris = []
    for y in range(n):
        for x in range(n):
            a = y * (n + 1) + x
            tris += [(a, a + 1, a + n + 1), (a + 1, a + n + 2, a + n + 1)]
    return np.array(pos), np.array(tris)


def test_every_triangle_once_and_few_shared_vertices():
    pos, tris = grid(30)
    found = list(pieces.pieces(pos, tris, 120))
    assert sorted(map(tuple, np.concatenate([t for _, t in found]).tolist())) == sorted(map(tuple, tris.tolist()))
    for used, t in found:
        assert len(used) <= 120 and set(used) == set(t.reshape(-1))
    assert sum(len(u) for u, _ in found) < 0.75 * len(tris)


def test_distant_parts_stay_apart():
    (a, t), (b, s) = grid(3), grid(3, (2000.0, 0.0, 0.0))
    found = list(pieces.pieces(np.concatenate([a, b]), np.concatenate([t, s + len(a)]), 120))
    assert len(found) == 2


def test_weld_needs_the_same_light():
    pos, tris = grid(1)
    v = np.zeros((6, 8), np.float32)
    v[:, :3] = pos[tris.reshape(-1)]
    alone = np.arange(6).reshape(2, 3)
    light = np.full((6, 3), 0.5)
    assert len(np.unique(world.weld(v, alone, light))) == 4
    light[3:] = 0.1
    assert len(np.unique(world.weld(v, alone, light))) == 6


def bar(length, thick):
    """a closed box of many segments"""
    pos, tris = [], []
    for i in range(11):
        pos += [(i * length / 10, y, z) for y, z in ((0, 0), (thick, 0), (thick, thick), (0, thick))]
    for i in range(10):
        for k in range(4):
            a, b = i * 4 + k, i * 4 + (k + 1) % 4
            tris += [(a, b, a + 4), (b, b + 4, a + 4)]
    return np.array(pos, dtype=float), np.array(tris)


def test_thin_bars_do_not_vanish():
    pos, tris = bar(100.0, 1.0)
    left = skinlod.collapse_parts(pos, tris, 2.0)
    assert skinlod._area(pos, left) >= skinlod.AREA * skinlod._area(pos, tris)


def test_coarse_version_uses_the_first_vertices():
    pos, tris = bar(100.0, 12.0)
    v = np.zeros((len(pos), 8), np.float32)
    v[:, :3] = pos
    data, st = world.blob([(1, v, tris, np.full((len(v), 3), 0.5))], coarse=True)
    assert 0 < st["coarse_tris"] < st["tris"]
    coarse, offset = data[32 + 21], int.from_bytes(data[32 + 24:32 + 28], "little")
    size, before = np.frombuffer(data, "<u2", 2, offset - 4)
    strip, corners = data[offset - before:offset - before + size], 0
    while strip:
        n = strip[0]
        assert n >= 3 and max(strip[1:n + 1]) < coarse
        corners += n - 2
        strip = strip[n + 1:]
    assert corners == st["coarse_tris"]


def test_texture_far_from_zero_is_kept():
    """two triangles of one material, thousands of repeats apart"""
    pos, tris = grid(1)
    v = np.zeros((6, 8), np.float32)
    v[:, :3] = pos[tris.reshape(-1)]
    v[:3, 3:5] = np.array([[0, 0], [1, 0], [0, 1]]) + 3000
    v[3:, 3:5] = np.array([[1, 0], [1, 1], [0, 1]]) - 500
    data, st = world.blob([(1, v, np.arange(6).reshape(2, 3), np.full((6, 3), 0.5))])
    offset, num = int.from_bytes(data[32 + 24:32 + 28], "little"), data[32 + 20]
    uv = np.frombuffer(data, "<i2", num * 8, offset).reshape(-1, 8)[:, 4:6]
    assert num == 4 and uv.max() - uv.min() == 1024
