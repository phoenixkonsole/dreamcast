"""Makes the models of a game simple enough for the console without making new ones. A house is put together from thousands of pieces, but only from about a
hundred different ones: each of them is simplified once, with great care, and then stands wherever the original has it. Points keep their places, their directions
and their spot on the texture, so the original texture still fits. (c) 2026 Pascal Papara, GPL v3"""
from __future__ import annotations

from dataclasses import replace
from hashlib import md5
import heapq
from operator import add

import numpy as np

def joined(points, tris):
    """For each triangle the number of the piece it belongs to. points: any numbers that are the same where triangles hang together"""
    _, spot = np.unique(points, axis=0, return_inverse=True)
    s = spot.ravel()[tris]
    low = np.arange(int(s.max()) + 1)
    while True:                                 # the smallest number goes round until nothing changes
        least = low[s].min(1)
        new = low.copy()
        for k in range(3):
            np.minimum.at(new, s[:, k], least)
        new = new[new]
        if (new == low).all():
            break
        low = new
    return np.unique(low[s[:, 0]], return_inverse=True)[1].ravel()


def nearest(p, at, rate, a, b, c, uv):
    """For each place of the original how far it is to a simpler version: to where it is now, and to where its spot of the texture went"""
    k = np.broadcast_to(np.arange(len(a)), (len(p), len(a)))
    if len(a) > 32:                             # only those that are close enough to matter
        mid = (a + b + c) / 3
        wide = np.sqrt(np.maximum(np.maximum(((a - mid) ** 2).sum(1), ((b - mid) ** 2).sum(1)), ((c - mid) ** 2).sum(1)))
        far_ = np.sqrt(np.maximum((p * p).sum(1)[:, None] + (mid * mid).sum(1) - 2 * p @ mid.T, 0)) - wide
        k = np.argpartition(far_, 24, axis=1)[:, :24]
    u, v, d = b - a, c - a, c - b
    uu, uv_, vv, dd = (u * u).sum(1), (u * v).sum(1), (v * v).sum(1), (d * d).sum(1)
    det = np.maximum(uu * vv - uv_ * uv_, 1e-12)
    w = p[:, None] - a[k]
    u, v, uu, uv_, vv, dd, det, at_ = u[k], v[k], uu[k], uv_[k], vv[k], dd[k], det[k], uv[k]
    dot = lambda x, y: np.einsum("ijk,ijk->ij", x, y)            # noqa: E731
    wu, wv = dot(w, u), dot(w, v)
    x, y = (vv * wu - uv_ * wv) / det, (uu * wv - uv_ * wu) / det
    in_ = (x >= 0) & (y >= 0) & (x + y <= 1)
    e, f, g = np.clip(wu / np.maximum(uu, 1e-12), 0, 1), np.clip(wv / np.maximum(vv, 1e-12), 0, 1), np.clip((wv - wu - uv_ + uu) / np.maximum(dd, 1e-12), 0, 1)
    best = np.full(len(p), 1e30)
    for x, y, ok in ((x, y, in_), (e, 0 * e, True), (0 * f, f, True), (1 - g, g, True)):
        r = w - x[..., None] * u - y[..., None] * v
        t = (1 - x - y)[..., None] * at_[:, :, 0] + x[..., None] * at_[:, :, 1] + y[..., None] * at_[:, :, 2] - at[:, None]
        best = np.minimum(best, np.where(ok, dot(r, r) + .15 * rate * rate * dot(t, t), 1e30).min(1))
    return np.sqrt(best)


PAIRS = [(i, j) for i in range(5) for j in range(i, 5)]


def fewer(x, tris, border=60.0):
    """Edges disappear in the order in which it is noticed least. x: n x 5, place and place on the texture, both in centimetres. Only whole points go, and the edge
    of the piece stays where it is, as others begin there. Yields simpler and simpler lists of triangles"""
    n = len(x)
    p, q, r = (x[tris[:, k]] for k in range(3))
    e = q - p
    le = np.linalg.norm(e, axis=1)
    e = e / np.maximum(le, 1e-9)[:, None]
    f = r - p
    f = f - (f * e).sum(1)[:, None] * e
    lf = np.linalg.norm(f, axis=1)
    f = f / np.maximum(lf, 1e-9)[:, None]
    area = le * lf / 2
    A = np.eye(5)[None] - e[:, :, None] * e[:, None] - f[:, :, None] * f[:, None]
    b = (p * e).sum(1)[:, None] * e + (p * f).sum(1)[:, None] * f - p
    c = (p * p).sum(1) - (p * e).sum(1) ** 2 - (p * f).sum(1) ** 2
    one = np.c_[np.stack([A[:, i, j] * (1 if i == j else 2) for i, j in PAIRS], 1), 2 * b, c] * area[:, None]
    Q = np.zeros((n, 21))
    for k in range(3):
        np.add.at(Q, tris[:, k], one)
    T = [tuple(t) for t in tris.tolist()]
    around = [set() for _ in range(n)]
    edges: dict = {}
    for i, t in enumerate(T):
        for k in range(3):
            around[t[k]].add(i)
            u, v = t[k], t[(k + 1) % 3]
            edges[min(u, v), max(u, v)] = edges.get((min(u, v), max(u, v)), 0) + 1
    rim = [set() for _ in range(n)]             # neighbours along the edge of the piece
    for (u, v), many in edges.items():
        if many == 1:
            rim[u].add(v)
            rim[v].add(u)
            d = (x[v] - x[u])[:3]
            l = np.linalg.norm(d)
            if l > 1e-6:                        # everything off this line costs a lot
                d = d / l
                A = np.zeros((5, 5))
                A[:3, :3] = np.eye(3) - np.outer(d, d)
                o = np.r_[x[u, :3], 0, 0]
                w = np.r_[[A[i, j] * (1 if i == j else 2) for i, j in PAIRS], -2 * A @ o, o @ A @ o] * l * l * border / 60
                Q[u] += w
                Q[v] += w
    Q, X, P = Q.tolist(), x.tolist(), x[:, :3].tolist()
    gone, stamp, heap = [False] * len(T), [0] * n, []

    def cost(u, v):
        a, b, c, d, e, f, g, h, i, j, k, l, m, o, p, q, r, s, t, w, z = map(add, Q[u], Q[v])
        x, y, k_, s_, t_ = X[v]
        return (x * (a * x + b * y + c * k_ + d * s_ + e * t_ + q) + y * (f * y + g * k_ + h * s_ + i * t_ + r) + k_ * (j * k_ + k * s_ + l * t_ + s)
                + s_ * (m * s_ + o * t_ + t) + t_ * (p * t_ + w) + z)

    def push(u, v):
        for a, b in ((u, v), (v, u)):
            if not rim[a] or b in rim[a]:
                y = (X[a][0] - X[b][0]) ** 2 + (X[a][1] - X[b][1]) ** 2 + (X[a][2] - X[b][2]) ** 2
                heapq.heappush(heap, (max(cost(a, b), 0) + 1e-5 * y, a, b, stamp[a], stamp[b]))

    def side(a, b, c):
        ax, ay, az, bx, by, bz = b[0] - a[0], b[1] - a[1], b[2] - a[2], c[0] - a[0], c[1] - a[1], c[2] - a[2]
        return ay * bz - az * by, az * bx - ax * bz, ax * by - ay * bx
    for u, v in edges:
        push(u, v)
    count = len(T)
    goal = int(count * .7)
    while heap and count > 1:
        _, u, v, su, sv = heapq.heappop(heap)
        if stamp[u] != su or stamp[v] != sv:
            continue
        both = [i for i in around[u] if v in T[i]]
        if not both or len(both) == len(around[u]) and len(around[v]) == len(both) or len(rim[u]) > 2:
            continue
        ring = {k for i in around[u] for k in T[i]} & {k for i in around[v] for k in T[i]}
        if len(ring) - 2 > len(both):
            continue
        new, ok = [], True
        for i in around[u]:
            if i in both:
                continue
            t = T[i]
            w = tuple(v if k == u else k for k in t)
            a, b = side(*(P[k] for k in t)), side(*(P[k] for k in w))
            la, lb = (a[0] ** 2 + a[1] ** 2 + a[2] ** 2) ** .5, (b[0] ** 2 + b[1] ** 2 + b[2] ** 2) ** .5
            if la > 1e-6 and (lb < 1e-6 or a[0] * b[0] + a[1] * b[1] + a[2] * b[2] < .25 * la * lb):
                ok = False
                break
            new.append((i, w))
        if not ok:
            continue
        for i in both:
            gone[i] = True
            for k in T[i]:
                around[k].discard(i)
        for i, w in new:
            T[i] = w
            around[v].add(i)
        for k in rim[u]:
            rim[k].discard(u)
            if k != v:
                rim[k].add(v)
                rim[v].add(k)
        around[u], rim[u] = set(), set()
        Q[v] = list(map(add, Q[u], Q[v]))
        stamp[u] += 1
        stamp[v] += 1
        count -= len(both)
        for k in {k for i in around[v] for k in T[i]} - {v}:
            push(v, k)
        if count <= goal:
            yield np.array([t for t, g in zip(T, gone) if not g])
            goal = min(int(count * .7), count - 1)
    yield np.array([t for t, g in zip(T, gone) if not g])


def steps(points, uv, tris, normals, rate=None):
    """Simpler and simpler versions of one piece: [(triangles, how far it is off in centimetres)], the original first"""
    a, b, c = (points[tris[:, k]].astype(float) for k in range(3))
    way = np.cross(b - a, c - a)
    area = np.linalg.norm(way, axis=1) / 2
    f, g = uv[tris[:, 1]] - uv[tris[:, 0]], uv[tris[:, 2]] - uv[tris[:, 0]]
    on = float(np.abs(f[:, 0] * g[:, 1] - f[:, 1] * g[:, 0]).sum() / 2)
    given = rate is not None
    if not given:
        rate = np.sqrt(area.sum() / on) if on > 1e-9 else 0     # centimetres for one time over the texture
    if given:                                   # directions that are nearly the same at one place are the same, others make an edge
        _, at = np.unique(np.round(points, 1), axis=0, return_inverse=True)
        at = at.ravel()
        many = np.bincount(at)
        mid = np.stack([np.bincount(at, uv[:, k]) / many for k in (0, 1)], 1)
        wide = np.zeros(len(many))
        np.maximum.at(wide, at, np.abs(uv - mid[at]).max(1))
        uv = np.where(wide[at][:, None] < .3, mid[at], np.round(uv * 2) / 2)
    _, first, spot = np.unique(np.c_[np.round(points, 1), np.round(uv, 4)], axis=0, return_index=True, return_inverse=True)
    spot = spot.ravel()
    t = spot[tris]
    good = (t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2]) & (area > 1e-4)
    if not good.any():
        return [(tris[:0], 0.0)]
    rng = np.random.default_rng(1)
    n = min(500, 60 + 4 * len(tris), max(60, 120_000 // len(tris)))
    k = rng.choice(len(tris), n, p=area / area.sum())
    w = rng.dirichlet((.7, .7, .7), n)
    p, at = np.einsum("ij,ijk->ik", w, points[tris[k]]), np.einsum("ij,ijk->ik", w, uv[tris[k]])
    out = [(tris[good], 0.0)]
    mine = [np.nonzero(spot == i)[0] for i in range(len(first))]                      # the points of the original at each place, for different directions
    for now in fewer(np.c_[points[first], uv[first] * rate * .5].astype(float), t[good]):
        if len(now) >= len(out[-1][0]):
            continue
        q = points[first][now].astype(float)
        d = nearest(p, at, rate, *(q[:, k] for k in range(3)), uv[first][now])
        side = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])
        side /= np.maximum(np.linalg.norm(side, axis=1, keepdims=True), 1e-9)
        new = np.array([[mine[i][(normals[mine[i]] @ s).argmax()] for i in t] for t, s in zip(now, side)])
        out.append((new, max(float(np.sort(d)[-max(1, len(d) // 60):].mean()), out[-1][1])))     # the worst places count: a hole is seen
    return out


def bent(normals):
    """Where paint and glass mirror something, it does not matter where the texture is, but which way the surface looks: two numbers for that"""
    off = normals / np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9)
    return np.delete(off, np.abs(off.mean(0)).argmax(), axis=1)


BENT = 16.0                                     # so many centimetres is it off for turning it by one, if texture were as important


class Shapes:
    """All different pieces of a level, each with its simpler versions. They are only worked out for what is seen"""

    def __init__(self):
        self.number, self.what, self.versions, self.area, self.best = {}, [], {}, [], {}

    def of(self, key, points, uv, tris, normals, smooth=False):
        if key not in self.number:
            self.number[key] = len(self.what)
            self.what.append((points, bent(normals) if smooth else uv, tris, normals, BENT if smooth else None))
            a, b, c = (points[tris[:, k]].astype(float) for k in range(3))
            self.area.append(float(np.linalg.norm(np.cross(b - a, c - a), axis=1).sum()) / 2)
        return self.number[key]

    def all(self, kind):
        if kind not in self.versions:
            p, uv, tris, n, rate = self.what[kind]
            self.versions[kind] = [(tris, 0.0)] if len(tris) < 3 else steps(p, uv, tris, n, rate)
        return self.versions[kind]

    def choose(self, kind, step, worth):
        """The version of a piece as it is seen from 2 ** (step / 4) centimetres, None for nothing. worth: how many points of the screen a triangle has to be good for"""
        k = kind, step, worth
        if k not in self.best:
            point = 450 / 2 ** (step / 4)       # of the screen for a centimetre
            covers = self.area[kind] * .5 * point * point
            found, least = None, covers * 1.5   # to leave it out is worse than to show it badly: it may have been in front of nothing
            if covers * .9 > worth:
                for tris, off in self.all(kind):
                    bad = min(4 * off * point * covers ** .5, covers * 1.4) + worth * len(tris)
                    if bad < least and len(tris):
                        found, least = tris, bad
            self.best[k] = found
        return self.best[k]

    def count(self, kinds, steps_, worth):
        k, n = np.unique(np.asarray(kinds, np.int64) * 256 + steps_, return_counts=True)
        return sum(m * len(t) for x, m in zip(k.tolist(), n.tolist()) if (t := self.choose(x // 256, x % 256, worth)) is not None)


def far(d):
    """A distance as a step of Shapes.choose"""
    return np.clip(np.round(4 * np.log2(np.maximum(d, 1))), 0, 255).astype(np.int64)


class Lean:
    """A model in its pieces"""

    def __init__(self, m, shapes=None, smooth=()):
        """smooth: numbers of the materials that mirror. shapes: those of other models too, as houses of one street share many"""
        self.m, self.pieces, self.shapes, self.kinds = m, [], shapes or Shapes(), []        # pieces: (part, its points, its triangles as numbers of those)
        for number, t in m.parts:
            t = np.asarray(t, np.int64).reshape(-1, 3)
            if not len(t):
                continue
            of = joined(np.round(m.points, 1) if number in smooth else np.c_[np.round(m.points, 1), np.round(m.uv, 4)], t)
            order, many = np.argsort(of, kind="stable"), np.bincount(of)
            flat = t[order].ravel()
            _, first, back = np.unique(np.repeat(of[order], 3) * len(m.points) + flat, return_index=True, return_inverse=True)
            come = np.argsort(first)            # the points of each piece one after the other, as they are first needed
            rank = np.empty_like(come)
            rank[come] = np.arange(len(come))
            at, local = flat[first[come]], rank[back.ravel()].reshape(-1, 3)
            ends = np.cumsum(many)
            begins = local[ends - many].min(1)
            uv = np.round(m.uv[at] * 1000).astype(np.int32)
            low, high = np.minimum.reduceat(m.points[at], begins), np.maximum.reduceat(m.points[at], begins)
            for i, j, k, l, wide in zip(ends - many, ends, begins, np.r_[begins[1:], len(at)], high - low):
                mine = (local[i:j] - k).astype(np.int32)
                size = np.round(wide).astype(np.int32)
                key = md5(mine.tobytes() + np.r_[np.sort(size[:2]), size[2]].tobytes() + uv[k:l].tobytes() + bytes([number in smooth])).digest()
                w = at[k:l]
                self.pieces.append((number, w, mine))
                self.kinds.append(self.shapes.of(key, m.points[w], m.uv[w], mine, m.normals[w], number in smooth))
        self.kinds = np.array(self.kinds, np.int64)

    def chosen(self, which, steps_, worth):
        """[(material, triangles)] of some pieces, as they are seen from so far (see far())"""
        parts = {}
        for i, k in zip(which, steps_):
            tris = self.shapes.choose(int(self.kinds[i]), int(k), worth)
            if tris is not None:
                parts.setdefault(self.pieces[i][0], []).append(self.pieces[i][1][tris])
        return [(k, np.concatenate(v)) for k, v in parts.items()]

    def within(self, which, off):
        """The same with everything at most so many centimetres off. In a car that mirrors, the seats may be off more: one looks at them through glass"""
        parts, which = {}, [i for i in which if np.linalg.norm(np.ptp(self.m.points[self.pieces[i][1]], axis=0)) > 3 * off]
        smooth, floor, high = any(x[4] for x in self.shapes.what), self.m.points[:, 2].min(), np.ptp(self.m.points[:, 2])
        for i in which:
            k, w, _ = self.pieces[i]
            may = off * (1 if not smooth else 1.7 if self.shapes.what[self.kinds[i]][4] else 2.5 if self.m.points[w, 2].min() > floor + .15 * high else 1)      # wheels are round
            good = [x for x, e in self.shapes.all(int(self.kinds[i])) if e <= may and len(x)]
            if good:
                parts.setdefault(k, []).append(w[good[-1]])
        return [(k, np.concatenate(v)) for k, v in parts.items()]

    def spots(self, points, step):
        """Places all over it, about so far apart, at least three on each piece, and which piece each is on. points: where its points are now"""
        tris = [w[v] for _, w, v in self.pieces]
        of = np.repeat(np.arange(len(tris)), [len(t) for t in tris])
        tris = np.concatenate(tris)
        a, b, c = (points[tris[:, k]] for k in range(3))
        area = np.linalg.norm(np.cross(b - a, c - a), axis=1) / 2
        rng = np.random.default_rng(3)
        n = np.floor(area / step ** 2 + rng.random(len(area))).astype(int)
        order = np.lexsort((-area, of))
        big = order[np.unique(of[order], return_index=True)[1]]
        few = np.bincount(of, n, len(self.pieces))[of[big]] < 3
        n[big[few]] += 3
        k = np.repeat(np.arange(len(tris)), n)
        w = rng.dirichlet((1, 1, 1), len(k))
        return w[:, :1] * a[k] + w[:, 1:2] * b[k] + w[:, 2:] * c[k], of[k]
