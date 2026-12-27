"""thinning a figure must not take parts of it away"""
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).parents[1] / "tools"))
from atoll import bodies, small


def tube(a, b, r, sides=12, rings=14):
    a, b = np.array(a, float), np.array(b, float)
    d = (b - a) / np.linalg.norm(b - a)
    x = np.cross(d, (.3, .5, .81))
    x /= np.linalg.norm(x)
    y = np.cross(d, x)
    t, h = np.meshgrid(np.arange(sides + 1) / sides, np.arange(rings + 1) / rings)
    n = np.cos(t * 2 * np.pi)[..., None] * x + np.sin(t * 2 * np.pi)[..., None] * y
    p = a + (b - a) * h[..., None] + n * r
    i = np.arange(rings)[:, None] * (sides + 1) + np.arange(sides)
    tri = np.stack([np.stack([i, i + 1, i + sides + 1], -1), np.stack([i + 1, i + sides + 2, i + sides + 1], -1)]).reshape(-1, 3)
    return p.reshape(-1, 3), n.reshape(-1, 3), np.stack([t, h], -1).reshape(-1, 2), tri


def man():
    at = {n: i for i, n in enumerate(bodies.KEEP)}
    parts = [((0, .9, 0), (0, 1.5, 0), .2, "Bip01 Spine1"), ((0, 1.55, 0), (0, 1.85, 0), .1, "Bip01 Head")]
    for s, x in (("L", -1), ("R", 1)):
        parts += [((x * .12, .9, 0), (x * .15, .1, 0), .08, f"Bip01 {s} Thigh"), ((x * .15, .1, .05), (x * .15, .05, -.2), .05, f"Bip01 {s} Foot"),
                  ((x * .25, 1.4, 0), (x * .7, 1.1, 0), .05, f"Bip01 {s} UpperArm"), ((x * .7, 1.1, 0), (x * .8, 1.0, 0), .03, f"Bip01 {s} Hand")]
    p, n, uv, w, tri, mat, k = [], [], [], [], [], [], 0
    for a, b, r, bone in parts:
        q, m, u, t = tube(a, b, r)
        weight = np.zeros((len(q), len(at)))
        weight[:, at[bone]] = 1
        p.append(q), n.append(m), uv.append(u), w.append(weight), tri.append(t + k), mat.append(np.zeros(len(t), int))
        k += len(q)
    return (*(np.concatenate(x) for x in (p, n, uv, w, tri, mat)), [(0, 0, 0xffffff)], (1200, 580, 330)), len(parts)


def test_nothing_is_missing_far_away():
    job, parts = man()
    was = job[0][job[4]].reshape(-1, 3)
    for (tri, mat, old, new), most in zip(bodies.thin(job), job[-1]):
        assert 0 < len(tri) <= most + 6 * parts and len(tri) == len(mat) and len(old) == len(new)
        p = np.concatenate([job[0], job[0][old]])
        now = bodies._points(p, np.zeros((len(p), 2)), tri, 4000, np.random.default_rng(0))[:, :3]
        gap = np.sqrt(((was[::7, None] - now[None]) ** 2).sum(-1).min(1))
        assert gap.max() < .09                               # every place of him still has something near it


def test_hidden_triangles():
    a, b = tube((0, 0, 0), (0, 1, 0), .3), tube((0, .3, 0), (0, .7, 0), .05)
    lid = np.array([[-1, 1.01, -1], [1, 1.01, -1], [0, 1.01, 1], [-1, -.01, -1], [1, -.01, -1], [0, -.01, 1]], float)
    k = len(a[0]), len(a[0]) + len(b[0])
    good = small.shown(np.concatenate([a[0], b[0], lid]), np.concatenate([a[3], b[3] + k[0], np.array([[0, 1, 2], [3, 4, 5]]) + k[1]]))
    assert good[:len(a[3])].mean() > .9 and not good[len(a[3]):-2].any() and good[-2:].all()
