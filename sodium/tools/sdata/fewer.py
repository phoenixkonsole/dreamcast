"""Shapes with fewer triangles, for those that stand far away: many things of a city have only one shape, and that one is made for the
eye right before it. Corners are drawn together where that changes least (after Garland and Heckbert, "Surface simplification using
quadric error metrics", 1997).

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import heapq

import numpy as np


class Fewer:
    """looks like a Solid to all who only draw it"""

    def __init__(self, s, tris, tex, at):
        use, k = np.unique(tris, return_inverse=True)
        self.name, self.key, self.pics, self.n = s.name, None, s.pics, None
        self.v, self.uv, self.col, self.tris, self.tex = at[use].astype(np.float32), s.uv[use], s.col[use], k.reshape(-1, 3), tex
        self.low, self.high = s.low, s.high


def _plane(a, b, c):
    """six numbers of the plane and how large the triangle is"""
    ux, uy, uz, vx, vy, vz = b[0] - a[0], b[1] - a[1], b[2] - a[2], c[0] - a[0], c[1] - a[1], c[2] - a[2]
    x, y, z = uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx
    n = (x * x + y * y + z * z) ** .5
    return (x / n, y / n, z / n, n / 2) if n > 1e-9 else None


def _quadric(x, y, z, d, w):
    return [w * x * x, w * x * y, w * x * z, w * x * d, w * y * y, w * y * z, w * y * d, w * z * z, w * z * d, w * d * d]


def _error(q, p):
    x, y, z = p
    return q[0] * x * x + q[4] * y * y + q[7] * z * z + q[9] + 2 * (q[1] * x * y + q[2] * x * z + q[3] * x + q[5] * y * z + q[6] * y + q[8] * z)


def _slip(p, uv, to, there):
    """how far picture and light slide when the first corner of a triangle goes to another place and takes what is there of it"""
    a, b, c = p
    u, v, w = [b[m] - a[m] for m in range(3)], [c[m] - a[m] for m in range(3)], [to[m] - a[m] for m in range(3)]
    uu, uv_, vv = sum(x * x for x in u), sum(x * y for x, y in zip(u, v)), sum(x * x for x in v)
    det = uu * vv - uv_ * uv_
    if det < 1e-12:
        return 0
    wu, wv = sum(x * y for x, y in zip(w, u)), sum(x * y for x, y in zip(w, v))
    k, m = (vv * wu - uv_ * wv) / det, (uu * wv - uv_ * wu) / det
    return max(abs(uv[0][i] + k * (uv[1][i] - uv[0][i]) + m * (uv[2][i] - uv[0][i]) - there[i]) for i in range(len(there)))


def fewer(s, goals, slips=(.14, .35), errors=(.006, .025)) -> list:
    """s with about as many triangles as each of the goals, which go down; None where hardly any can go. slips: how far pictures may slide,
    errors: how far a corner may leave the surface, as a part of the size of the thing"""
    size = float(np.linalg.norm(s.high - s.low))
    spot, of = np.unique(np.round(np.asarray(s.v, float), 3), axis=0, return_inverse=True)
    of, places = of.reshape(-1), [tuple(p) for p in spot.tolist()]
    faces, tex = [tuple(t) for t in s.tris.tolist()], s.tex.tolist()        # corners; where a corner is, says spot of it
    place = of.tolist()
    alive = [len({place[i] for i in f}) == 3 for f in faces]
    around, quad, mass = [set() for _ in places], [[0.0] * 10 for _ in places], [0.0] * len(places)
    edges, uvs = {}, np.concatenate([np.asarray(s.uv, float)[:, :2], np.asarray(s.col, float)[:, :3] / 800], 1).tolist()      # light counts too
    for k, f in enumerate(faces):
        if not alive[k]:
            continue
        a, b, c = (place[i] for i in f)
        n = _plane(places[a], places[b], places[c])
        for i in (a, b, c):
            around[i].add(k)
        if n:
            q = _quadric(*n[:3], -sum(n[i] * places[a][i] for i in range(3)), n[3])
            for i in (a, b, c):
                quad[i] = [x + y for x, y in zip(quad[i], q)]
                mass[i] += n[3]
        for i, j in ((a, b), (b, c), (c, a)):
            edges.setdefault((min(i, j), max(i, j)), []).append((k, n))
    for (i, j), k in edges.items():                             # a border stays where it is: a plane stands upright on it
        if len(k) == 1 and k[0][1]:
            p, r, n = places[i], places[j], k[0][1]
            e = [r[m] - p[m] for m in range(3)]
            x, y, z = e[1] * n[2] - e[2] * n[1], e[2] * n[0] - e[0] * n[2], e[0] * n[1] - e[1] * n[0]
            m = (x * x + y * y + z * z) ** .5
            if m > 1e-9:
                q = _quadric(x / m, y / m, z / m, -(x * p[0] + y * p[1] + z * p[2]) / m, m * m)
                quad[i], quad[j] = [u + v for u, v in zip(quad[i], q)], [u + v for u, v in zip(quad[j], q)]
    stamp, heap = [0] * len(places), []

    def offer(i, j):
        q = [u + v for u, v in zip(quad[i], quad[j])]
        a, b = _error(q, places[j]), _error(q, places[i])
        if b < a:
            i, j, a = j, i, b
        far = sum((places[i][m] - places[j][m]) ** 2 for m in range(3))
        heapq.heappush(heap, (max(a, 0) + 1e-5 * far, i, j, stamp[i], stamp[j]))

    for i, j in edges:
        offer(i, j)
    left, out = sum(alive), []
    for goal, slip, error in zip(goals, slips, errors):
        waiting = []
        while left > goal and heap:
            e, i, j, a, b = heapq.heappop(heap)                 # i goes to j
            if stamp[i] != a or stamp[j] != b:
                continue
            both, turned = around[i] & around[j], {}
            for k in both:                                      # which corner at i becomes which at j: the one that belongs to the same picture
                f = faces[k]
                turned[next(x for x in f if place[x] == i)] = next(x for x in f if place[x] == j)
            ok = bool(both) and e <= (error * size) ** 2 * (mass[i] + mass[j] + 1e-6)
            ends, goes = {next(x for x in faces[k] if place[x] == j): tex[k] for k in around[j]} if ok else {}, {}
            for k in around[i] - both if ok else ():
                f = faces[k]
                old = _plane(*(places[place[x]] for x in f))
                new = _plane(*(places[j if place[x] == i else place[x]] for x in f))
                if old and (new is None or old[0] * new[0] + old[1] * new[1] + old[2] * new[2] < .2):
                    ok = False
                    break
                m = next(m for m in range(3) if place[f[m]] == i)
                g = f[m:] + f[:m]
                p, w = [places[place[y]] for y in g], [uvs[y] for y in g]
                way = [(_slip(p, w, places[j], uvs[y]), y) for y in ({turned[g[0]]} if g[0] in turned else set()) | {y for y, t in ends.items() if t == tex[k]}]
                if not way or min(way)[0] > slip:               # nothing there fits the picture on this triangle
                    ok = False
                    break
                goes[k] = (min(way)[1],) + g[1:]
            if not ok:
                waiting.append((i, j))
                continue
            for k, f in goes.items():
                faces[k] = f
                around[j].add(k)
            for k in both:
                alive[k] = False
                left -= 1
                for x in {place[y] for y in faces[k]}:
                    around[x].discard(k)
            around[i] = set()
            quad[j] = [u + v for u, v in zip(quad[i], quad[j])]
            mass[j] += mass[i]
            stamp[i] += 1
            stamp[j] += 1
            for x in {place[y] for k in around[j] for y in faces[k]} - {j}:
                offer(j, x)
        for i, j in waiting:                                    # perhaps now
            if around[i] and around[j]:
                offer(i, j)
        k = [n for n, a in enumerate(alive) if a]
        out.append(Fewer(s, np.array([faces[n] for n in k]), s.tex[k], np.asarray(s.v)) if k and left <= .7 * len(faces) else None)
    return out
