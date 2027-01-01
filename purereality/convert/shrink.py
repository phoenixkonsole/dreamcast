"""Makes models simpler: edges disappear in the order in which it is noticed least. Points stay where they are, only some of them go,
so that texture places, directions and bones need no new values. (c) 2026 Pascal Papara. GPL v3."""

from __future__ import annotations

import heapq
from math import sqrt
from operator import add, mul

import numpy as np


def _cross(o, p, q):
    ax, ay, az, bx, by, bz = p[0] - o[0], p[1] - o[1], p[2] - o[2], q[0] - o[0], q[1] - o[1], q[2] - o[2]
    return ay * bz - az * by, az * bx - ax * bz, ax * by - ay * bx


def coarser(points, tris, goal: int):
    """For models with very many triangles, before the careful way: neighbours in the same small box become one point. Points on
    seams stay, and only points of the same piece of the texture meet, so that nothing tears. Returns the same as simpler."""
    p = np.asarray(points, np.float64)
    size = max(float(np.ptp(p, axis=0).max()), 1e-6)
    _, spot, often = np.unique(np.round(p / size * 1e5).astype(np.int64), axis=0, return_inverse=True, return_counts=True)
    fixed = often[spot.ravel()] > 1
    piece = np.arange(len(p))                   # all points joined by triangles get the smallest number among them
    for _ in range(200):
        low = piece[tris].min(1)
        new = piece.copy()
        for c in range(3):
            np.minimum.at(new, tris[:, c], low)
        new = new[new]
        if (new == piece).all():
            break
        piece = new
    n = np.zeros_like(p)
    side = np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]])
    for c in range(3):
        np.add.at(n, tris[:, c], side)
    faces = np.abs(n).argmax(1)                 # what looks another way, such as the back of something thin, stays apart
    faces = faces * 2 + (n[np.arange(len(n)), faces] < 0)
    best, low, high = (np.arange(len(tris)), tris), size / 2000, size / 8
    for _ in range(7):
        cell = sqrt(low * high)
        key = np.c_[np.floor(p / cell).astype(np.int64), piece, faces]
        key[fixed] = np.c_[np.nonzero(fixed)[0], np.full((int(fixed.sum()), 4), -1)]
        _, box = np.unique(key, axis=0, return_inverse=True)
        box = box.ravel()
        mid = np.stack([np.bincount(box, p[:, c]) for c in range(3)], 1) / np.bincount(box)[:, None]
        far = ((p - mid[box]) ** 2).sum(1)
        order = np.lexsort((far, box))
        first = np.r_[True, box[order][1:] != box[order][:-1]]
        t = order[first][box][tris]
        keep = np.nonzero((t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2]))[0]
        if len(keep) >= goal:
            best, low = (keep, t[keep]), cell
        else:
            high = cell
    return best


def simpler(points, tris, part, most: int, carried=None, look=None):
    """tris: n x 3, part: the material of each. Returns the numbers of the triangles that stay and the triangles.
    carried: numbers per point that should not change much, such as the weights of the bones as (bones, weights).
    look: numbers per point (place on the texture, direction). With them seams may close where nothing else helps."""
    tris, part = np.asarray(tris, np.int64).copy(), np.asarray(part)
    if len(tris) <= most:
        return np.arange(len(tris)), tris
    if len(tris) > max(5 * most, 9000):
        first, less = coarser(points, tris, max(int(2.5 * most), 5000))
        if len(less) < len(tris) * .8:
            keep, t = simpler(points, less, part[first], most, carried, look)
            return first[keep], t
    size = max(float(np.ptp(points, axis=0).max()), 1e-6)
    p = np.asarray(points, np.float64) / size
    # points at the same place belong together, though texture or direction may differ there
    _, spot = np.unique(np.round(p * 1e5).astype(np.int64), axis=0, return_inverse=True)
    spot = spot.ravel()
    where = np.zeros((spot.max() + 1, 3))
    where[spot] = p
    s = spot[tris]
    good = (s[:, 0] != s[:, 1]) & (s[:, 1] != s[:, 2]) & (s[:, 0] != s[:, 2])
    n = np.cross(where[s[:, 1]] - where[s[:, 0]], where[s[:, 2]] - where[s[:, 0]])
    area = np.linalg.norm(n, axis=1)
    good &= area > 1e-14
    n = n / np.maximum(area, 1e-20)[:, None]
    plane = np.c_[n, -(n * where[s[:, 0]]).sum(1)]
    q = np.zeros((len(where), 4, 4))
    k = plane[:, :, None] * plane[:, None] * area[:, None, None]
    for c in range(3):
        np.add.at(q, s[good, c], k[good])
    # borders and edges between materials hold on to their line
    edges: dict = {}
    for t in np.nonzero(good)[0]:
        a, b, c = s[t].tolist()
        for u, v in ((a, b), (b, c), (c, a)):
            edges.setdefault((min(u, v), max(u, v)), []).append(int(t))
    for (u, v), ts in edges.items():
        if len(ts) != 2 or part[ts[0]] != part[ts[1]]:
            d = where[v] - where[u]
            m = np.cross(d, n[ts[0]])
            m /= np.linalg.norm(m) + 1e-20
            l = np.append(m, -(m @ where[u]))
            w = np.outer(l, l) * (d @ d) * 4
            q[u] += w
            q[v] += w
    around = [set() for _ in where]
    for t in np.nonzero(good)[0]:
        for c in s[t].tolist():
            around[c].add(int(t))
    # loose hair costs nothing to remove, one piece at a time: every material keeps a share by its surface
    share = np.bincount(part, area, part.max() + 1)
    left, least = np.bincount(part[good], minlength=len(share)), most * .6 * share / share.sum()
    alive, count, stamp = good.copy(), int(good.sum()), [0] * len(where)
    T, S = tris.tolist(), s.tolist()
    heavy = None
    if carried is not None:
        first = np.zeros(len(where), np.int64)
        first[spot] = np.arange(len(spot))
        heavy = carried[0][first], carried[1][first]      # one of the points at the same place

    # plain numbers from here on: far quicker for single points
    main = heavy[0][:, 0].tolist() if heavy is not None else None
    Q = q[:, [0, 0, 0, 0, 1, 1, 1, 2, 2, 3], [0, 1, 2, 3, 1, 2, 3, 2, 3, 3]].tolist()
    W = where.tolist()

    def cost(u, v):
        x, y, z = W[v]
        a, b, c, d, e, f, g, h, i, j = map(add, Q[u], Q[v])
        dx, dy, dz = W[u][0] - x, W[u][1] - y, W[u][2] - z
        e = x * (a * x + 2 * (b * y + c * z + d)) + y * (e * y + 2 * (f * z + g)) + z * (h * z + 2 * i) + j + 1e-9 * (dx * dx + dy * dy + dz * dz)
        if main is not None and main[u] != main[v]:
            e = e * 1.5 + 1e-8
        return e
    heap, building = [], True

    def push(u, v):
        for a, b in ((u, v), (v, u)):
            one = cost(a, b), a, b, stamp[a], stamp[b], False
            heap.append(one) if building else heapq.heappush(heap, one)
    looks = None if look is None else np.asarray(look, np.float64).tolist()
    for u, v in edges:
        push(u, v)
    heapq.heapify(heap)
    building = False
    while count > most and heap:
        price, u, v, su, sv, paid = heapq.heappop(heap)
        if stamp[u] != su or stamp[v] != sv or su < 0 or sv < 0:
            continue
        gone = [t for t in around[u] if v in S[t]]
        if not gone or len(gone) > 2 or any(left[part[t]] <= least[part[t]] for t in gone):
            continue
        # every kind of point at u needs its partner at v: a triangle that dies shows which one
        partner, ok = {}, True
        for t in gone:
            a, b = T[t][S[t].index(u)], T[t][S[t].index(v)]
            ok &= partner.setdefault(a, b) == b
        stay = [t for t in around[u] if t not in gone]
        ok = ok and all(T[t][S[t].index(u)] in partner for t in stay)
        if looks and not paid:                  # what a border gives away is a hole, if it is large
            lost = [0.0, 0.0, 0.0]
            for t in around[u]:
                i = S[t].index(u)
                p, q = W[S[t][i - 2]], W[S[t][i - 1]]
                old, new = _cross(W[u], p, q), _cross(W[v], p, q)
                for k in range(3):
                    lost[k] += old[k] - new[k]
            lost = sum(map(mul, lost, lost))
            if lost > 1e-12:
                heapq.heappush(heap, (price + 4 * lost + (0 if ok else price * 2), u, v, su, sv, True))
                continue
        if not ok and looks:                    # closing a seam costs extra
            if not paid:
                far = sum((x - y) ** 2 for x, y in zip(W[u], W[v]))
                heapq.heappush(heap, (price * 3 + .02 * far * far, u, v, su, sv, True))
                continue
            there = {T[t][S[t].index(v)] for t in around[v]}
            for t in stay:
                a = T[t][S[t].index(u)]
                if a not in partner:
                    partner[a] = min(there, key=lambda b: sum((x - y) ** 2 for x, y in zip(looks[a], looks[b])))
            ok = True
        if not ok:
            continue
        # no hole closes, no triangle turns over
        ring = {x for t in around[u] for x in S[t]} & {x for t in around[v] for x in S[t]} - {u, v}
        if len(ring) > len(gone):
            continue
        for t in stay:
            i = S[t].index(u)
            old, new = _cross(W[u], W[S[t][i - 2]], W[S[t][i - 1]]), _cross(W[v], W[S[t][i - 2]], W[S[t][i - 1]])
            lo, ln = sqrt(sum(map(mul, old, old))), sqrt(sum(map(mul, new, new)))
            if ln < 1e-14 or sum(map(mul, old, new)) < .3 * lo * ln:
                ok = False
                break
        if not ok:
            continue
        for t in gone:
            alive[t] = False
            left[part[t]] -= 1
            for x in S[t]:
                around[x].discard(t)
        count -= len(gone)
        for t in stay:
            i = S[t].index(u)
            T[t][i], S[t][i] = partner[T[t][i]], v
            around[v].add(t)
        Q[v] = list(map(add, Q[u], Q[v]))
        stamp[u], around[u] = -1, set()
        stamp[v] += 1
        for x in {x for t in around[v] for x in S[t]} - {v}:
            push(v, x)
    keep = np.nonzero(alive)[0]
    return keep, np.array(T, np.int64).reshape(-1, 3)[keep]


def beside_edges(points, tris, at, wide=3.0):
    """Which places lie where a cloth ends. Made simpler, it ends earlier there: what is below must go on"""
    _, spot = np.unique(np.round(points, 1), axis=0, return_inverse=True)
    e = np.sort(spot.ravel()[tris][:, [0, 1, 1, 2, 2, 0]].reshape(-1, 2), axis=1)
    line, first, n = np.unique(e, axis=0, return_index=True, return_counts=True)
    ends = tris[:, [0, 1, 1, 2, 2, 0]].reshape(-1, 2)[first[n == 1]]
    if not len(ends):
        return np.zeros(len(at), bool)
    a, b = points[ends[:, 0]], points[ends[:, 1]]
    steps = np.linspace(0, 1, 5)[:, None, None]
    low = at.min(0) - 2 * wide
    cell = lambda p: np.floor((p - low) / wide).astype(np.int64) @ np.array((1, 1 << 20, 1 << 40))      # noqa: E731
    around = np.stack(np.meshgrid(*[(-wide / 2, wide / 2)] * 3), -1).reshape(-1, 1, 3)
    return np.isin(cell(at), np.unique(cell(((a + (b - a) * steps).reshape(1, -1, 3) + around).reshape(-1, 3))))


def visible(m, covers, deep=9.0, beside=2.5, stays=()):
    """Without what lies below clothes. A coarse body would look through coarse clothes. covers: parts one cannot look through.
    stays: numbers of materials that are never below anything and hide nothing, such as eyes."""
    from dataclasses import replace
    normal = m.normals / np.maximum(np.linalg.norm(m.normals, axis=1), 1e-6)[:, None]

    def named(k):                               # skin does not hide skin
        x = m.materials[k] if k < len(m.materials) and m.materials[k] else k
        return "skin" if x is not k and "skin" in x[1].lower() else x
    new = []
    for i, (number, tris) in enumerate(m.parts):
        over = [t for j, (_, t) in enumerate(m.parts) if j != i and j in covers and len(t) and m.parts[j][0] not in stays and named(m.parts[j][0]) != named(number)]
        if not over or not len(tris) or number in stays:
            new.append((number, tris))
            continue
        over = np.concatenate(over)
        a, b, c = (m.points[over[:, k]] for k in range(3))
        cloth, wide = [m.points[np.unique(over)]], np.maximum(np.maximum(np.linalg.norm(b - a, axis=1), np.linalg.norm(c - b, axis=1)), np.linalg.norm(a - c, axis=1))
        many = np.clip(np.ceil(wide / beside), 2, 16).astype(int)
        for n in np.unique(many):               # close enough together that nothing slips through
            t = many == n
            cloth += [(a[t] * (i + 1 / 3) + b[t] * (j + 1 / 3) + c[t] * (n - i - j - 2 / 3)) / n for i in range(n) for j in range(n - i)]
        cloth = np.concatenate(cloth).astype(np.float32)
        cloth = cloth[np.unique(np.floor(cloth / (beside * .4)), axis=0, return_index=True)[1]]        # one for each centimetre is enough
        cloth = cloth[~beside_edges(m.points, over, cloth)]
        cloth = cloth[np.argsort(cloth[:, 2], kind="stable")]
        used = np.unique(tris)
        hidden = np.zeros(len(m.points), bool)
        _, box = np.unique(np.floor(m.points[used] / 8), axis=0, return_inverse=True)
        order = np.argsort(box.ravel(), kind="stable")
        for v in np.split(used[order], np.nonzero(np.diff(box.ravel()[order]))[0] + 1):      # a small region at a time
            low, high = m.points[v].min(0) - deep - beside, m.points[v].max(0) + deep + beside
            near = cloth[np.searchsorted(cloth[:, 2], low[2]):np.searchsorted(cloth[:, 2], high[2])]
            near = near[((near > low) & (near < high)).all(1)]
            if not len(near):
                continue
            for v in np.array_split(v, len(v) * len(near) // 2_000_000 + 1):        # dense hair would fill gigabytes at once
                d = near[None] - m.points[v, None].astype(np.float32)
                up = (d * normal[v, None].astype(np.float32)).sum(2)
                hidden[v] = ((up > .02) & (up < deep) & ((d * d).sum(2) - up * up < beside * beside)).any(1)
        new.append((number, tris[~hidden[tris].all(1)]))
    return replace(m, parts=[x for x in new if len(x[1])])


def islands(points, tris):
    """For each triangle the number of the piece it belongs to. Pieces do not touch each other."""
    _, spot = np.unique(np.round(points, 1), axis=0, return_inverse=True)
    s = spot.ravel()[tris]
    up = list(range(int(s.max()) + 1))

    def top(x):
        while up[x] != x:
            up[x] = up[up[x]]
            x = up[x]
        return x
    for a, b, c in s.tolist():
        a = top(a)
        up[top(b)] = a
        up[top(c)] = a
    return np.unique([top(x) for x in s[:, 0].tolist()], return_inverse=True)[1].ravel()


def _fewer(points, tris, most, grows):
    """Leaves out the smallest pieces, and lets the others grow as far as leaves do so without looking strange."""
    piece = islands(points, tris)
    area = np.linalg.norm(np.cross(points[tris[:, 1]] - points[tris[:, 0]], points[tris[:, 2]] - points[tris[:, 0]]), axis=1)
    size, count = np.bincount(piece, area), np.bincount(piece)
    order = np.argsort(-size / np.sqrt(count), kind="stable")      # much surface for few triangles first
    stays = np.zeros(len(size), bool)
    total = 0
    for i in order.tolist():
        if not total or total + count[i] <= most:
            stays[i] = True
            total += count[i]
    keep = stays[piece]
    grow = min(1.8, sqrt(area.sum() / max(area[keep].sum(), 1e-9))) if grows else 1
    points = points.copy()
    if grow > 1.02:
        for i in np.nonzero(stays)[0]:
            v = np.unique(tris[piece == i])
            points[v] = points[v].mean(0) + (points[v] - points[v].mean(0)) * grow
    return keep, points


def shrunk(m, most: int, loose=False, leaves=(), shape=None):
    """The same for a Mesh of assets.py, without the points that are no longer used. loose: for models far away, where
    seams and small pieces may go. leaves: parts made of many cards, such as leaves and hair, become fewer and larger instead.
    shape: other places for the points while choosing. What is larger there keeps more triangles, such as faces."""
    from dataclasses import replace
    all_ = [t for _, t in m.parts if len(t)]
    whole = sum(map(len, all_))
    if whole <= most:
        return m
    if loose and leaves:
        size = [np.linalg.norm(np.cross(m.points[t[:, 1]] - m.points[t[:, 0]], m.points[t[:, 2]] - m.points[t[:, 0]]), axis=1).sum() if len(t) else 0 for _, t in m.parts]
        points, new, changed = m.points, [], False
        for i, ((number, t), a) in enumerate(zip(m.parts, size)):
            n = np.bincount(islands(m.points, t)) if len(t) else [0]
            few = max(4, int(most * min(.8 if len(all_) > 1 else 1, 1.4 * a / max(sum(size), 1e-9))))
            if i in leaves and len(n) > 20 and np.median(n) <= 40 and len(t) > few:
                keep, points = _fewer(points, t, few, True)
                t, changed = t[keep], True
            new.append((number, t))
        if changed:
            m = replace(m, points=points, parts=new)
            all_ = [t for _, t in m.parts if len(t)]
    number = np.concatenate([np.full(len(t), i) for i, (_, t) in enumerate(m.parts)])
    if loose and m.bones is None and whole > 4 * most and sum(map(len, all_)) > most:
        t = np.concatenate(all_)                # ornaments go first, then walls and windows stay whole
        piece = islands(m.points, t)
        area = np.bincount(piece, np.linalg.norm(np.cross(m.points[t[:, 1]] - m.points[t[:, 0]], m.points[t[:, 2]] - m.points[t[:, 0]]), axis=1))
        low, high = np.full((len(area), 3), np.inf), np.full((len(area), 3), -np.inf)
        for k in range(3):
            np.minimum.at(low, piece, m.points[t[:, k]])
            np.maximum.at(high, piece, m.points[t[:, k]])
        size = np.linalg.norm(high - low, axis=1)
        count = np.bincount(piece)
        order = np.argsort(area / count)
        gone = order[(np.cumsum(area[order]) < .12 * area.sum()) & (size[order] < .25 * np.linalg.norm(np.ptp(m.points, axis=0))) & (count[order] > 2)]
        stays = ~np.isin(piece, gone)
        m = replace(m, parts=[(p, x[stays[number == i]]) for i, (p, x) in enumerate(m.parts)])
        all_ = [t for _, t in m.parts if len(t)]
        number = number[stays]
    keep, tris = simpler(m.points if shape is None else shape, np.concatenate(all_), number, most, None if m.bones is None else (m.bones, m.weights), np.c_[m.uv, m.normals * .5] if loose else None)
    points = m.points
    if loose and len(tris) > most * 1.15:
        some, points = _fewer(points, tris, most, False)
        keep, tris = keep[some], tris[some]
    used, new = np.unique(tris, return_inverse=True)
    new = new.reshape(-1, 3)
    parts = [(p, new[number[keep] == i]) for i, (p, _) in enumerate(m.parts)]
    pick = {k: getattr(m, k)[used] for k in ("normals", "uv", "bones", "weights", "colours") if getattr(m, k) is not None}
    return replace(m, points=points[used], parts=[x for x in parts if len(x[1])], **pick)
