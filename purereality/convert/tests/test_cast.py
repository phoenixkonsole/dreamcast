"""Cars seen from far away: a closed body as large as the original"""
import os
import sys
from dataclasses import dataclass
from types import SimpleNamespace

import numpy as np

sys.path[:0] = [os.path.join(os.path.dirname(os.path.abspath(__file__)), p) for p in ("..", "../../scan", "../../vm", "../../demo")]
import cast  # noqa: E402


@dataclass
class Model:
    points: np.ndarray
    normals: np.ndarray
    uv: np.ndarray
    parts: list
    materials: list
    light: object = None
    colours: object = None


def car():
    """A box with a cabin on it, as points all over it"""
    r = np.random.default_rng(1).uniform(-1, 1, (40000, 3))
    k = np.abs(r).argmax(1)
    r[np.arange(len(r)), k] = np.sign(r[np.arange(len(r)), k])
    low, high = r[:25000] * (220, 90, 35) + (0, 0, 60), r[25000:] * (110, 72, 25) + (-10, 0, 120)
    mirrors = np.array([(40, s * 104, z) for s in (-1, 1) for z in range(95, 110)], float)
    return np.concatenate([low, high, mirrors])


def original(way=1):
    p = np.array([(0, 0, 0), (1, 0, 0), (0, 1, 0)], float)
    return SimpleNamespace(m=Model(p, np.tile((0, 0, 1.0), (3, 1)), np.zeros((3, 2)), [(0, np.array([(0, 1, 2)[::way]]))], ["paint"]))


def test_hull_is_as_large_as_the_car():
    for way in (1, -1):
        h = cast.hull(original(way), car(), [np.array((x, y, 33.0)) for x in (-130, 130) for y in (-80, 80)], 33, 0)
        p = h.points
        assert abs(np.ptp(p[:, 0]) - 440) < 8 and abs(p[:, 2].max() - 145) < 6 and abs(np.abs(p[:, 1]).max() - 90) < 3 and p[:, 2].min() > -1
        assert sum(len(t) for _, t in h.parts) < 260 and {k for k, _ in h.parts} == set(range(5))
        for _, t in h.parts:                    # seen from outside, the same way round as the original; twisted faces have slivers that are not
            n = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
            d = way * (n * h.normals[t[:, 0]]).sum(1)
            assert -d[d < 0].sum() < .001 * np.abs(d).sum()


def test_wheel_looks_outwards():
    for side in (1, -1):
        w = cast.disc(original(), 33, side)
        assert np.sign(w.points[:, 1]).min() == np.sign(w.points[:, 1]).max() == side and abs(np.abs(w.points[:, 2]).max() - 33) < 2


def test_filling_stays_inside():
    o = original()
    shell = cast.hull(o, car(), [np.array((x, y, 33.0)) for x in (-130, 130) for y in (-80, 80)], 33, 0)
    f = cast.filled(o.m, shell, 1)
    p = f.points[3:]
    assert len(f.points) == len(f.normals) == len(f.uv) and max(t.max() for _, t in f.parts) < len(f.points)
    assert {k for k, _ in f.parts} == {0}                   # paint only
    used = np.unique(np.concatenate([t.ravel() for _, t in f.parts[1:]])) - 3
    assert np.abs(p[used, 0]).max() < np.abs(shell.points[:, 0]).max() and np.abs(p[used, 1]).max() < 70 and p[used, 2].max() < 95
