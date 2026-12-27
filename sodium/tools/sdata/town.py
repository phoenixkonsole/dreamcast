"""The part of the city that belongs to one race: what stands there, what is seen from where, and the ground under the wheels.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import os
import re
from concurrent.futures import ProcessPoolExecutor

import numpy as np

from . import pictures, view
from .bundle import FormatError
from .city import SWAP, Thing, placed

PROFILE = 9
CELL = 4                                # nodes that share one list
BUDGET = 6500                           # triangles in one direction
_scene = None


class Town:
    """nodes: pos, right, left_w, right_w, height; things: chosen Things; cells: for each some (thing, which shape), the best first"""


def _keep(t, race):
    m = re.match(r"ZPM_(\d+)", t.name)
    return not (m and int(m[1]) != race)


def _see(job):
    eyes, ahead, allowed = job
    out = None
    for e in eyes:
        k = _scene.look(e, ahead, allowed)
        out = k if out is None else np.maximum(out, k)
    return out


def _start(scene):
    global _scene
    _scene = scene


def spread(work, jobs, start, arg):
    """on all processors; where that is not allowed one after the other"""
    n = min(os.cpu_count() or 1, 8)
    if n > 1:
        try:
            with ProcessPoolExecutor(n, initializer=start, initargs=(arg,)) as pool:
                return list(pool.map(work, jobs, chunksize=max(1, len(jobs) // (4 * n))))
        except (OSError, RuntimeError, ImportError):
            pass
    start(arg)
    return [work(j) for j in jobs]


class Piece:
    """a part of a shape that is too large to be looked at as one"""

    def __init__(self, s, tris):
        self.name, self.key, self.pics, self.n = s.name, None, s.pics, None
        use, at = np.unique(s.tris[tris], return_inverse=True)
        self.v, self.uv, self.col, self.tris, self.tex = s.v[use], s.uv[use], s.col[use], at.reshape(-1, 3), s.tex[tris]
        self.low, self.high = self.v.min(0), self.v.max(0)


def pieces(s, most=70, size=28.0):
    """cuts where the shape is longest until no part has many triangles or reaches far"""
    mid, todo, out = s.v[s.tris].mean(1), [np.arange(len(s.tris))], []
    while todo:
        k = todo.pop()
        span = np.ptp(mid[k], axis=0)
        if len(k) <= 12 or (len(k) <= most and span.max() <= size):
            out.append(Piece(s, k))
            continue
        a = int(span.argmax())
        order = k[np.argsort(mid[k, a], kind="stable")]
        todo += [order[:len(k) // 2], order[len(k) // 2:]]
    return out


def ground(pos, right, left_w, right_w, tris):
    """height of the road nine times across at every node; tris (n, 3, 3)"""
    n = len(pos)
    lat = -left_w[:, None] + (left_w + right_w)[:, None] * np.linspace(0, 1, PROFILE)
    pts = pos[:, None] + right[:, None] * lat[..., None]
    low, high = tris.min(1), tris.max(1)
    height, known = pts[..., 1].copy(), np.zeros((n, PROFILE), bool)
    for i in range(n):
        a, b = pts[i].min(0) - .1, pts[i].max(0) + .1
        k = (low[:, 0] < b[0]) & (high[:, 0] > a[0]) & (low[:, 2] < b[2]) & (high[:, 2] > a[2]) & (low[:, 1] < b[1] + 4) & (high[:, 1] > a[1] - 4)
        t = tris[k].astype(float)
        if not len(t):
            continue
        o, e, f = t[:, 0], t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]
        det = e[:, 0] * f[:, 2] - e[:, 2] * f[:, 0]
        det = np.where(np.abs(det) < 1e-6, np.nan, det)
        d = pts[i][:, None] - o
        with np.errstate(invalid="ignore"):
            u, v = (d[..., 0] * f[:, 2] - d[..., 2] * f[:, 0]) / det, (e[:, 0] * d[..., 2] - e[:, 2] * d[..., 0]) / det
            hit = (u >= -.002) & (v >= -.002) & (u + v <= 1.002)
        y = o[:, 1] + u * e[:, 1] + v * f[:, 1]
        off = np.where(hit, np.abs(y - pos[i, 1]), np.inf)
        best = off.argmin(1)
        ok = off[np.arange(PROFILE), best] < 2.5
        height[i, ok], known[i] = y[np.arange(PROFILE), best][ok], ok
        if ok.any():
            j = np.arange(PROFILE)
            height[i] = np.interp(j, j[ok], height[i][ok])
    return height, known


def lap_of(city, race, step=7.0, say=print) -> Town:
    r = Town()
    r.pos, r.right, r.left_w, r.right_w = city.lap(step)
    n = len(r.pos)
    path = r.pos[:, [0, 2]]
    # --- what is there at all
    cut = {}
    chosen, tris, of, solid, centre, radius = [], [], [], [], [], []
    flat, road = [], []
    things = []
    for t in city.things:                       # large ones in pieces
        s = t.shapes[0]
        if len(s.tris) > 90 and (t.name.startswith("TRS") or (len(s.tris) > 200 and not any(t.shapes[1:]))) and np.linalg.norm(s.high - s.low) > 30:
            mid = ((s.low + s.high) / 2 @ t.turn + t.at)[:2]
            if np.hypot(*(path - mid).T).min() < view.REACH + np.linalg.norm(s.high - s.low) / 2:
                if s.key not in cut:
                    cut[s.key] = pieces(s)
                for p in cut[s.key]:
                    u = Thing()
                    u.section, u.flags, u.name, u.shapes, u.at, u.turn = t.section, t.flags, t.name, [p, None, None], t.at, t.turn
                    things.append(u)
            continue
        things.append(t)
    for t in things:
        s = t.shapes[0]
        if not _keep(t, race) or not len(s.tris):
            continue
        c = np.array([t.at[0], t.at[1]])
        mid = ((s.low + s.high) / 2 @ t.turn + t.at)[SWAP]
        rad = float(np.linalg.norm(s.high - s.low)) / 2
        d = np.hypot(path[:, 0] - mid[0], path[:, 1] - mid[2])
        k = int(d.argmin())
        if d[k] - rad > view.REACH:
            continue
        if ("BARRIER" in t.name or "ARROW" in t.name) and t.name.startswith("XO_TRACK"):        # those of the other races stand in our way
            v, _ = placed(t, s)
            q = v.mean(0)[[0, 2]]
            k = int(np.hypot(path[:, 0] - q[0], path[:, 1] - q[1]).argmin())
            if abs(v[:, 1].mean() - r.pos[k, 1]) < 5:
                lat = (v[:, [0, 2]] - path[k]) @ r.right[k, [0, 2]]
                if lat.max() > -r.left_w[k] + .4 and lat.min() < r.right_w[k] - .4:
                    continue
        v, _ = placed(t, s)
        w = v[s.tris]
        kinds = np.array([pictures.kind_of(city.pictures[p])[0] if p in city.pictures else 0 for p in map(int, s.pics)] or [0])
        tris.append(w)
        of.append(np.full(len(w), len(chosen)))
        solid.append(kinds[np.minimum(s.tex, len(kinds) - 1)] == 0)
        centre.append(mid)
        radius.append(rad)
        chosen.append(t)
        if t.name.startswith("TRS"):
            road.append(w)
    if not chosen or not road:
        raise FormatError("nothing stands along this race")
    r.height, r.known = ground(r.pos, r.right, r.left_w, r.right_w, np.concatenate(road))
    say(f"  {len(chosen)} things near the road, ground known at {r.known.mean():.0%}")
    scene = view.Scene(np.concatenate(tris), np.concatenate(of), np.concatenate(solid), np.array(centre), np.array(radius))
    # --- what is seen
    jobs, sect = [], np.array([t.section for t in chosen])
    for a in range(0, n, CELL):
        ks = [a, min(a + CELL // 2, n - 1), min(a + CELL, n) - 1]
        ahead = r.pos[(a + 3) % n if city.closed else min(a + 3, n - 1)] - r.pos[a if city.closed or a + 3 < n else max(n - 4, 0)]
        ahead = ahead[[0, 2]] / (np.linalg.norm(ahead[[0, 2]]) + 1e-9)
        eyes = [r.pos[k] + r.right[k] * f * (r.right_w[k] if f > 0 else r.left_w[k]) + (0, 2.4, 0) for k, f in zip(ks, (-.5, 0, .5))]
        allowed = set()
        for k in ks:
            z = city.zone_at(r.pos[k, 0], r.pos[k, 2])
            allowed |= city.sight.get(z, set())
        jobs.append((eyes, ahead, np.isin(sect, list(allowed)) if allowed else None))
    seen = spread(_see, jobs, _start, scene)
    # --- the best of it
    count = np.array([[len(s.tris) if s is not None and len(s.tris) else 0 for s in t.shapes] for t in chosen])
    ground_ = np.array([t.name.startswith("TRS") for t in chosen])
    r.cells, sums = [], []
    for (eyes, _, _), px in zip(jobs, seen):
        which = np.full(len(chosen), -1)
        worth = np.zeros(len(chosen))
        d = np.linalg.norm(scene.centre - eyes[1], axis=1) - scene.radius
        lod = np.zeros(len(chosen), int)
        most = px.max(0)
        for k in np.flatnonzero(most >= 2):
            for m in (1, 2):
                if count[k, m] and count[k, m] < count[k, lod[k]] and (most[k] < 1.6 * count[k, lod[k]] or d[k] > 45 * m):
                    lod[k] = m
        cost = count[np.arange(len(chosen)), lod]
        for q in range(4):
            k = np.flatnonzero((px[q] >= 2) | (ground_ & (px[q] > 0)))
            good = px[q][k] / (cost[k] + 4.0) + ground_[k] * 1e3
            k = k[np.argsort(-good)]
            k = k[np.cumsum(cost[k]) <= BUDGET]
            which[k] = lod[k]
            worth[k] = np.maximum(worth[k], np.sort(-good)[:len(k)] * -1)
            if q in (0, 2):
                sums.append(int(cost[k].sum()))
        k = np.flatnonzero(which >= 0)
        k = k[np.argsort(-worth[k])]
        r.cells.append([(int(i), int(which[i])) for i in k])
    used = sorted({i for c in r.cells for i, _ in c})
    new = {i: k for k, i in enumerate(used)}
    r.cells = [[(new[i], m) for i, m in c] for c in r.cells]
    r.things = [chosen[i] for i in used]
    r.centre, r.radius = scene.centre[used], scene.radius[used]
    r.closed, r.city, r.race = city.closed, city, race
    say(f"  {len(used)} things seen, {np.mean([len(c) for c in r.cells]):.0f} from one place, triangles ahead: median {int(np.median(sums))}, most {max(sums)}")
    return r
