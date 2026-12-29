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
from .fewer import fewer

PROFILE = 9
CELL = 4                                # nodes that share one list
BUDGET = 6200                           # triangles in one direction
HALF = 3000                             # for two players: each has half a picture, where all is smaller, and half the time
_scene = None


class Town:
    """nodes: pos, right, left_w, right_w, height; things: chosen Things; cells: for each some (thing, which shape), the best first;
    small: the same for two players"""


LOOSE = re.compile(r"X[OW]_.*(SIGN|SPEED|AHEAD|ROADBARRIER|P[YI]L[AO]?ON|PYLON|PILON|BANNER|GARBAGE|HYD|GARDENLIGHT|NOSTOP|CONSTRUC(?!WALL)|CART|CONE|NEWS|MAILBOX|BENCH|TRASH|BOX)")
MOSTLOOSE = 1000


def _together(v, tris):
    """which things that do not touch lie in one shape: lists of triangles. What nearly touches belongs together"""
    _, k = np.unique(np.round(v, 2), axis=0, return_inverse=True)
    k = k.reshape(-1)[tris]
    parent = list(range(int(k.max()) + 1))

    def root(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    for a, b, c in k.tolist():
        a = root(a)
        parent[root(b)] = a
        parent[root(c)] = a
    of = np.array([root(a) for a in k[:, 0].tolist()])
    parts = [np.flatnonzero(of == a) for a in np.unique(of)]
    if len(parts) > 400:
        return parts
    low = np.array([v[tris[p]].reshape(-1, 3).min(0) for p in parts]) - .06
    high = np.array([v[tris[p]].reshape(-1, 3).max(0) for p in parts]) + .06
    parent[:] = range(len(parts))
    for i in range(len(parts)):
        for j in np.flatnonzero((low[i] < high).all(1) & (high[i] > low).all(1)):
            parent[root(int(j))] = root(i)
    out = {}
    for i, p in enumerate(parts):
        out.setdefault(root(i), []).append(p)
    return [np.concatenate(p) for p in out.values()]


def loosen(t, r):
    """a thing with signs, barriers or bins that stand where one drives: each of them for itself, and what is left. A car can knock them over"""
    s, out = t.shapes[0], []
    if s is None or not 0 < len(s.tris) < 3000 or not LOOSE.match(t.name):
        return [t]
    v = placed(t, s)[0]
    if np.hypot(*(r.pos[:, None, [0, 2]] - v[None, ::7, [0, 2]]).transpose(2, 0, 1)).min() > 25:
        return [t]
    rest = []
    for part in _together(v, s.tris):
        w = v[s.tris[part]].reshape(-1, 3)
        low, high = w.min(0), w.max(0)
        mid = (low + high) / 2
        k = int(np.hypot(r.pos[:, 0] - mid[0], r.pos[:, 2] - mid[2]).argmin())
        lat = float((mid - r.pos[k])[[0, 2]] @ r.right[k][[0, 2]])
        size = high - low
        if -r.left_w[k] - 1.2 < lat < r.right_w[k] + 1.2 and -1 < low[1] - r.pos[k, 1] < 1 and .3 < size[1] < 4.5 and max(size[0], size[2]) < 3.6 and len(part) <= 150:
            u = Thing()
            u.section, u.flags, u.name, u.at, u.turn = t.section, t.flags | 1 << 20, t.name, t.at, t.turn
            u.shapes = [Piece(s, part), None, None]
            out.append(u)
        else:
            rest.append(part)
    if not out:
        return [t]
    if rest:
        u = Thing()
        u.section, u.flags, u.name, u.at, u.turn = t.section, t.flags, t.name, t.at, t.turn
        u.shapes = [Piece(s, np.concatenate(rest)), None, None]
        out.append(u)
    return out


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


def kerb(r, things, tris, of, road, most=1.4):
    """how much further out one can drive: onto the pavement as far as nothing stands there and there is ground"""
    n, fixed = len(r.pos), np.array([not (t.flags >> 20 & 1 or t.name.startswith("TRS")) for t in things])
    w = tris[fixed[of]]
    mid = w.mean(1)
    k = np.concatenate([np.hypot(r.pos[None, :, 0] - m[:, None, 0], r.pos[None, :, 2] - m[:, None, 2]).argmin(1) for m in np.array_split(mid, len(mid) // 4000 + 1)])
    along = np.stack((-r.right[:, 2], 0 * r.right[:, 0], r.right[:, 0]), 1)
    out = []
    for side, width in ((-1, r.left_w), (1, r.right_w)):
        free = np.full(n, most)
        for d in (-1, 0, 1):                    # what is long reaches past its own place
            j = np.clip(k + d, 0, n - 1)
            v = w - r.pos[j][:, None]
            lat = (v * r.right[j][:, None]).sum(2) * side - width[j][:, None]
            s, y = (v * along[j][:, None]).sum(2), v[..., 1]
            hit = (y.max(1) > .35) & (y.min(1) < 1.7) & (lat.max(1) > -.3) & (lat.min(1) < most + .4) & (s.max(1) > -4.5) & (s.min(1) < 4.5)
            np.minimum.at(free, j[hit], np.maximum(lat.min(1)[hit] - .3, 0))
        for d in (.5, 1.0, most):               # ground must go on without a step
            h, known = ground(r.pos, r.right, r.left_w + (d if side < 0 else 0), r.right_w + (d if side > 0 else 0), road)
            e, i = (0, 1) if side < 0 else (-1, -2)
            bad = ~known[:, e] | (np.abs(h[:, e] - h[:, i]) > .45)
            free[bad] = np.minimum(free[bad], max(d - .5, 0) if d > .5 else 0)
        pad = np.pad(free, 2, "wrap" if r.city_closed else "edge")
        free = np.min([pad[a:a + n] for a in range(5)], 0)
        out.append(width + free)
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


def _simple(s):
    n = len(s.tris)
    return fewer(s, (n * .4, n * .16))


OWN = (160, 20)                          # so large in the small picture may be what we made simpler


def simple(things, size, solid):
    """many things have only the shape for the eye right before them: we make two more for far away. Not of the road, on which one
    drives, nor of leaves, which are single pictures. How large each shape may get in the small picture"""
    rare, most_ = {}, np.full((len(things), 3), 1e9)
    for t, n, whole in zip(things, size, solid):
        s = t.shapes[0]
        if n >= 1 and whole and not t.name.startswith("TRS") and len(s.tris) > 40 and not all(x is not None and len(x.tris) for x in t.shapes[1:]):
            rare.setdefault(id(s), (s, []))[1].append(t)
    number = {id(t): i for i, t in enumerate(things)}
    for (s, many), new in zip(rare.values(), spread(_simple, [s for s, _ in rare.values()], _nothing, None)):
        for t in many:
            own, most = [s], len(s.tris)
            for m, (old, x) in enumerate(zip(t.shapes[1:], new)):
                if old is not None and len(old.tris):
                    x = old
                else:
                    most_[number[id(t)], m + 1] = OWN[m]
                x = x if x is not None and len(x.tris) < most else None
                most = len(x.tris) if x is not None else most
                own.append(x)
            t.shapes = own
    return most_


def _nothing(_):
    pass


NEAR = 40                               # so large in the small picture, a thing shows its best shape if there is room


def choose(seen, count, far, ground_, closed, large=None, budget=BUDGET):
    """seen: (places, 4 directions, things). For each place the things to draw and with which shape, the best first. What is about to be
    seen is there before, so that nothing jumps into the picture"""
    n, all_, cells, sums = len(seen), np.arange(len(count)), [], []
    price = np.where(count > 0, count, 1 << 20)
    price[:, 0] = count[:, 0]
    fixed = price
    for c in range(n):
        px = seen[c].copy()
        for d in (-2, -1, 1, 2):
            if closed or 0 <= c + d < n:
                px = np.maximum(px, seen[(c + d) % n] * (.5 if abs(d) == 1 else .25))
        worth = seen[c] + .15 * px              # what is seen now goes before what is about to be
        most, here = px.max(0), np.where(ground_, seen[c] > 0, px >= 1.5)
        price = fixed if large is None else np.where(most[:, None] <= large, fixed, 1 << 20)
        lod = np.zeros(len(all_), int)
        for m in (1, 2):
            now = price[all_, lod]
            lod[(price[:, m] < now) & (((most < NEAR) & (most < 1.6 * now)) | (far[c] > 45 * m))] = m
        while True:                     # too much in some direction: simpler shapes, first where that saves most and is seen least
            cost = price[all_, lod]
            over = (here * cost).sum(1) - budget
            q = int(over.argmax())
            if over[q] <= 0:
                break
            to = np.where(price[all_, np.minimum(lod + 1, 2)] < cost, np.minimum(lod + 1, 2), np.where(price[:, 2] < cost, 2, lod))
            save = cost - price[all_, to]
            k = np.flatnonzero(here[q] & (save > 0))
            if len(k):
                k = k[np.argsort(worth[q][k] / save[k], kind="stable")]
                k = k[:int(np.searchsorted(np.cumsum(save[k]), over[q])) + 1]
                lod[k] = to[k]
                continue
            k = np.flatnonzero(here[q] & ~ground_)                  # nothing simpler is left: without the smallest
            if not len(k):
                break
            k = k[np.argsort(worth[q][k] / (cost[k] + 4.0), kind="stable")]
            here[q, k[:int(np.searchsorted(np.cumsum(cost[k]), over[q])) + 1]] = False
        sums += [int((here[q] * cost).sum()) for q in (0, 2)]
        k = np.flatnonzero(here.any(0))
        k = k[np.argsort(-(worth[:, k].max(0) / (cost[k] + 4.0) ** .5 + ground_[k] * 1e4), kind="stable")]      # when there is no time for all, small ones at the end go
        cells.append([(int(i), int(lod[i])) for i in k])
    return cells, sums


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
    for t in [u for t in things for u in (loosen(t, r) if _keep(t, race) else [])]:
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
    r.city_closed = city.closed
    wide = r.left_w + r.right_w
    r.left_w, r.right_w = kerb(r, chosen, np.concatenate(tris), np.concatenate(of), np.concatenate(road))
    say(f"  the kerb gives {(r.left_w + r.right_w - wide).mean():.2f} m more")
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
    seen = np.array(seen)
    seen[:, :, [t.flags >> 20 & 1 == 1 for t in chosen]] *= 4     # a sign one can hit should be there
    far = [np.linalg.norm(scene.centre - eyes[1], axis=1) - scene.radius for eyes, _, _ in jobs]
    whole = np.bincount(scene.of, scene.solid, scene.count) > .8 * np.bincount(scene.of, minlength=scene.count)
    large = simple(chosen, seen.max((0, 1)), whole)
    count = np.array([[len(s.tris) if s is not None and len(s.tris) else 0 for s in t.shapes] for t in chosen])
    road = np.array([t.name.startswith("TRS") for t in chosen])
    r.cells, sums = choose(seen, count, far, road, city.closed, large)
    r.small, _ = choose(seen * .38, count, far, road, city.closed, large, HALF)
    used = sorted({i for c in r.cells + r.small for i, _ in c})
    new = {i: k for k, i in enumerate(used)}
    r.cells, r.small = ([[(new[i], m) for i, m in c] for c in cells] for cells in (r.cells, r.small))
    r.things = [chosen[i] for i in used]
    r.centre, r.radius = scene.centre[used], scene.radius[used]
    r.closed, r.city, r.race = city.closed, city, race
    r.loose = [i for i, t in enumerate(r.things) if t.flags >> 20 & 1][:MOSTLOOSE]
    trees = np.array([c for c, t in zip(r.centre, r.things) if re.match("XT_|XO_(TREE|PALM)", t.name)]).reshape(-1, 3)
    r.leaves = [min(int((np.hypot(trees[:, 0] - p[0], trees[:, 2] - p[2]) < 30).sum()), 255) for p in r.pos]
    say(f"  {len(r.loose)} of them can be knocked over")
    say(f"  {len(used)} things seen, {np.mean([len(c) for c in r.cells]):.0f} from one place, triangles ahead: median {int(np.median(sums))}, most {max(sums)}")
    return r
