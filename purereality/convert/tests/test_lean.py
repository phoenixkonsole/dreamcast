"""Simpler versions of the original models"""
import os
import sys

import numpy as np

sys.path[:0] = [os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")]
import lean
from assets import Mesh


def sheet(n, at=(0, 0, 0), size=400.0, bump=0.0):
    x, y = (v.ravel() for v in np.meshgrid(np.linspace(0, 1, n + 1), np.linspace(0, 1, n + 1)))
    p = np.stack([x * size, y * size, bump * np.sin(x * 9) * np.sin(y * 7)], 1) + at
    a = (np.arange(n)[:, None] * (n + 1) + np.arange(n)).ravel()
    t = np.concatenate([np.stack([a, a + 1, a + n + 2], 1), np.stack([a, a + n + 2, a + n + 1], 1)])
    return p.astype(np.float32), np.stack([x, y], 1).astype(np.float32), t


def mesh(*sheets):
    p, uv, t, n = [], [], [], 0
    for a, b, c in sheets:
        p.append(a), uv.append(b), t.append(c + n)
        n += len(a)
    p = np.concatenate(p)
    return Mesh("m", p, np.tile(np.float32((0, 0, 1)), (len(p), 1)), np.concatenate(uv), [(0, np.concatenate(t))], [None])


def area(p, t):
    return np.linalg.norm(np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]), axis=1).sum() / 2


def test_flat_pieces_keep_their_edge_and_their_texture():
    p, uv, t = sheet(8)
    last, off = [x for x in lean.steps(p, uv, t, np.tile((0, 0, 1.0), (len(p), 1))) if x[1] < .5][-1]
    assert len(last) == 2 and abs(area(p, last) - 160000) < 1 and off < .5


def test_what_is_lost_is_measured():
    p, uv, t = sheet(12, bump=30)
    all_ = lean.steps(p, uv, t, np.tile((0, 0, 1.0), (len(p), 1)))
    offs = [e for _, e in all_]
    assert offs == sorted(offs) and len(all_) > 5
    few = [x for x in all_ if x[1] <= 5][-1][0]
    assert 2 < len(few) < len(t) * .8 and offs[-1] > 8


def test_the_nearest_triangle_is_found_among_many():
    p, uv, t = sheet(20, bump=20)
    a, b, c = (p[t[:, k]].astype(float) for k in range(3))
    at = np.random.default_rng(1).uniform((0, 0, 30), (400, 400, 60), (50, 3))
    got = lean.nearest(at, np.zeros((50, 2)), 0, a, b, c, uv[t])
    w = np.random.default_rng(2).dirichlet((1, 1, 1), 400)
    dense = np.einsum("ij,tjk->tik", w, np.stack([a, b, c], 1)).reshape(-1, 3)
    true = np.sqrt(((at[:, None] - dense) ** 2).sum(2).min(1))
    assert (got <= true + 1e-6).all() and (true - got).max() < 1


def test_equal_pieces_are_only_worked_out_once():
    l = lean.Lean(mesh(sheet(4), sheet(4, (900, 0, 0)), sheet(4, (0, 900, 0), bump=40)))
    assert len(l.pieces) == 3 and sorted(np.bincount(l.kinds)) == [1, 2] and len(l.shapes.what) == 2
    parts = l.within(range(3), 1.0)
    assert 4 < sum(len(x) for _, x in parts) < 96 and parts[0][1].max() < len(l.m.points)


def test_far_things_get_fewer_triangles_and_small_ones_go():
    l = lean.Lean(mesh(sheet(8, bump=25), sheet(1, (900, 0, 0), size=3.0)))
    n = [l.shapes.count(l.kinds, lean.far(np.full(2, d)), 30) for d in (300, 1500, 6000)]
    assert n[0] > n[1] >= n[2] and n[0] <= 130
    assert sum(len(x) for _, x in l.chosen([1], lean.far(np.array([2000.0])), 30)) == 0


def test_paint_keeps_its_curve():
    """A flat sheet whose directions are bent, as on a car: what it mirrors would jump"""
    m = mesh(sheet(8))
    m.normals[:, 0] = np.sin(m.points[:, 0] / 130)
    plain, paint = lean.Lean(m), lean.Lean(m, smooth={0})
    n = [sum(len(x) for _, x in l.within([0], .8)) for l in (plain, paint)]
    assert n[0] == 2 and 6 <= n[1] < 100
