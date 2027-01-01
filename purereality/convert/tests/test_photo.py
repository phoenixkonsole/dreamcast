"""Rebuilding out of pictures, and flat ground with only the points it needs"""
import os
import sys

import numpy as np

sys.path[:0] = [os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")]
import photo as P
from assets import Mesh
from flat import flattened


def grid(n, hole=None, size=1000.0):
    """A flat square of n x n small ones, two triangles each"""
    x, y = np.meshgrid(np.arange(n + 1), np.arange(n + 1))
    p = np.stack([x.ravel() * size / n, y.ravel() * size / n, np.zeros((n + 1) ** 2)], 1)
    t = []
    for j in range(n):
        for i in range(n):
            if hole and hole[0] <= i < hole[1] and hole[0] <= j < hole[1]:
                continue
            a = j * (n + 1) + i
            t += [(a, a + 1, a + n + 2), (a, a + n + 2, a + n + 1)]
    return Mesh("g", p.astype(np.float32), np.tile(np.float32([0, 0, 1]), (len(p), 1)), (p[:, :2] / 250).astype(np.float32), [(0, np.array(t))], [None])


def area(m):
    return sum(float(np.linalg.norm(np.cross(m.points[t[:, 1]] - m.points[t[:, 0]], m.points[t[:, 2]] - m.points[t[:, 0]]), axis=1).sum()) / 2 for _, t in m.parts)


def test_flat_ground_keeps_its_outline():
    m = flattened(grid(10))
    assert len(m.parts[0][1]) == 2 and abs(area(m) - 1e6) < 1
    m = flattened(grid(10, (4, 6)))             # with a hole in it
    assert 6 <= len(m.parts[0][1]) <= 10 and abs(area(m) - 1e6 * .96) < 1
    assert np.allclose(m.uv, m.points[:, :2] / 250, atol=1e-4)


def test_bumpy_ground_stays():
    m = grid(6)
    m.points[:, 2] = np.sin(m.points[:, 0] / 90) * 30
    assert len(flattened(m).parts[0][1]) == 72


def box(lo, hi):
    lo, hi = np.array(lo, float), np.array(hi, float)
    p, n, t = [], [], []
    for axis in range(3):
        for s in (0, 1):
            a, b = (axis + 1) % 3, (axis + 2) % 3
            q = np.zeros((4, 3))
            q[:, axis] = (lo, hi)[s][axis]
            q[:, a] = np.array([lo[a], hi[a], hi[a], lo[a]])
            q[:, b] = np.array([lo[b], lo[b], hi[b], hi[b]])
            k = len(p) * 4
            p.append(q)
            d = np.zeros(3)
            d[axis] = 2 * s - 1
            n += [d] * 4
            t += [(k, k + 1, k + 2), (k, k + 2, k + 3)]
    return Mesh("b", np.concatenate(p).astype(np.float32), np.array(n, np.float32), np.zeros((len(n), 2), np.float32), [(0, np.array(t))], [None])


def white(_):
    return np.full((1, 1, 3), .8, np.float32), np.ones((1, 1, 1), np.float32)


def test_a_view_shows_what_is_in_front():
    m = box((0, 0, 0), (1000, 500, 600))
    v = P.view(lambda e, side, veil: P.scatter(m, np.eye(4), e, white, side), (1, 0, 0), (-500, -600, 0), (0, 0, 1000), 20.0)
    assert v.deep.shape == (60, 50) and (v.deep < 1).all() and np.allclose(v.look, (-1, 0, 0), atol=1e-3)
    pts, uv, tris = P.relief(v, 50, 4)
    assert len(tris) == 2 and np.allclose(np.ptp(pts, 0), (0, 500, 600)) and uv.min() >= 0 and uv.max() <= 1


def test_steps_of_a_house_get_walls():
    a, b = box((0, 0, 0), (1000, 600, 600)), box((-100, 0, 0), (0, 300, 600))
    both = lambda e, side, veil: (x for m in (a, b) for x in P.scatter(m, np.eye(4), e, white, side))      # noqa: E731
    v = P.view(both, (1, 0, 0), (-600, -600, -100), (0, 0, 1000), 20.0)
    pts, uv, tris = P.relief(v, 50, 4)
    assert len(tris) == 6 and np.allclose(np.unique(np.round(pts[:, 0])), (-100, 0), atol=1)


def test_shadow_falls_where_the_sun_does_not_get():
    s = P.Shade((1, 0, -1), np.array((-500, -500, 0)), np.array((1000, 500, 300)), 10)
    for p, _, _ in P.scatter(box((0, -100, 0), (20, 100, 200)), np.eye(4), 8, white):
        s.add(p)
    lit = s.light(np.array([(-200, 0, 0), (100, 0, 0), (400, 0, 0), (100, 300, 0)], float))
    assert lit[0] > .95 and lit[1] < .05 and lit[2] > .95 and lit[3] > .95


def test_the_sun_goes_from_one_side_to_the_other():
    noon = np.array((0, .6, -.8))
    at = [P.sun_at(noon, h) for h in P.HOURS]
    assert np.allclose(P.sun_at(noon, 12), noon) and all(v[2] < 0 for v in at) and at[0][0] * at[-1][0] < 0
    assert min(v[2] for v in at) < at[0][2] and min(v[2] for v in at) < at[-1][2]


def scene_of(things, open_=None):
    from types import SimpleNamespace as N
    r = object.__new__(P.Rebuilt)
    r.scene = N(heard=None, note=lambda *_: None, near={}, open={}, placed=[], meshes={})
    r.things, r.radius, r.centre = things, 1000.0, np.zeros(3)
    return r


def test_only_what_is_in_front_is_seen_also_near_the_feet():
    r = scene_of([])
    p = lambda x, z: np.stack(np.broadcast_arrays(x, np.linspace(-200, 200, 200), z), 1)      # noqa: E731
    at = np.concatenate([p(300.0, 170.0), p(900.0, 170.0), p(200.0, 0.0)]).astype(np.float32)
    near, hits = r.watched(at, np.repeat([0, 1, 2], 200), 3, [(0, 0, 170)])
    assert hits[0] > 100 and hits[1] == 0 and hits[2] > 100 and 299 < near[0] < 320


def test_light_on_points_by_the_hour():
    from assets import Mesh as M
    r = scene_of([])
    low, high = np.array((-500, -500, 0)), np.array((500, 500, 400))
    wall = np.concatenate([q for q, _, _ in P.scatter(box((-10, -300, 0), (10, 300, 300)), np.eye(4), 6, white)])
    r.hours = [P.Shade(P.sun_at((0, .6, -.8), h), low, high, 9.0) for h in P.HOURS]
    r.dome = [(np.float32((0, 0, 1)), P.Shade((0, 0, -1), low, high, 22.0, 256))]
    for s in r.hours + [x for _, x in r.dome]:
        s.add(wall)
    m = M("m", np.float32([(-150, 0, 1), (150, 0, 1)]), np.float32([(0, 0, 1)] * 2), np.zeros((2, 2), np.float32), [], [])
    r.scene.meshes["x"] = (0, b"", [], m)
    r.scene.placed.append((0, 0, 0, 1, 1, np.eye(4), [], [], []))
    r.dark = []
    r.light_of(0)
    r.enlighten()
    sky, bits = r.scene.open[0][0]
    assert sky.max() == 7 and bits[0] != bits[1] and (bits[0] >> 4 & 1) and (bits[1] >> 4 & 1)      # one side has the morning, one the evening, both have noon
    assert (bits[0] & 1) != (bits[1] & 1) and (bits[0] >> 8 & 1) != (bits[1] >> 8 & 1)
