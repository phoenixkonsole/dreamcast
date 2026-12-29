"""Simpler versions of a model for the distance: edges are drawn together where it shows least (Garland and
Heckbert's quadrics). The points stay where they are, so every picture of a movement can use them.
GPL-3.0-or-later."""
import heapq
import numpy as np


def simpler(frames, st, tris, targets):
    """frames: [k, n, 3] points of some pictures; st: [n, 2]; tris: [m, 3]. Returns for every target, the number of
    triangles from large to small, the triangles that are left."""
    n = frames.shape[1]
    size = float(np.linalg.norm(frames[0].max(0) - frames[0].min(0))) or 1.0
    # corners at the same place are one point with several texture coordinates
    _, first, place = np.unique(np.rint(frames.transpose(1, 0, 2).reshape(n, -1) * 32), axis=0, return_index=True, return_inverse=True)
    place = place.reshape(-1).tolist()
    where = frames[:, first].astype(np.float64)         # [k, points, 3]
    count = len(first)
    at = [tuple(map(tuple, where[:, i])) for i in range(count)]
    uv = (np.nan_to_num(st.astype(np.float64)) * size * .5).tolist()
    pictures = range(len(frames))
    quadric = np.zeros((count, len(frames), 10))

    def add(points, normal, dist, weight):
        a, b, c = normal
        q = np.array([a * a, a * b, a * c, a * dist, b * b, b * c, b * dist, c * c, c * dist, dist * dist]) * weight
        return q
    tri = [tuple(t) for t in tris.tolist()]
    use = [set() for _ in range(count)]
    edges = {}
    live = set()
    for k, t in enumerate(tri):
        p = [place[c] for c in t]
        if len(set(p)) < 3:
            continue
        live.add(k)
        for i in range(3):
            use[p[i]].add(k)
            edges.setdefault((min(p[i], p[i - 1]), max(p[i], p[i - 1])), []).append(k)
    for f in pictures:
        for k in live:
            p = [place[c] for c in tri[k]]
            a, b, c = (where[f, i] for i in p)
            normal = np.cross(b - a, c - a)
            area = np.linalg.norm(normal)
            if area < 1e-9:
                continue
            normal /= area
            q = add(p, normal, -normal @ a, area)
            for i in p:
                quadric[i, f] += q
            for i in range(3):          # the edge of an open surface has to stay where it is
                e = min(p[i], p[i - 1]), max(p[i], p[i - 1])
                if len(edges[e]) == 1:
                    u, v = where[f, e[0]], where[f, e[1]]
                    side = np.cross(v - u, normal)
                    long = np.linalg.norm(side)
                    if long > 1e-9:
                        side /= long
                        q = add(p, side, -side @ u, long * long * 4)
                        quadric[e[0], f] += q
                        quadric[e[1], f] += q
    quadric = [[q.tolist() for q in quadric[i]] for i in range(count)]

    def error(i, j):
        total = 0.0
        for f in pictures:
            x, y, z = at[j][f]
            q = quadric[i][f]
            total += (q[0] * x + 2 * (q[1] * y + q[2] * z + q[3])) * x + (q[4] * y + 2 * (q[5] * z + q[6])) * y + (q[7] * z + 2 * q[8]) * z + q[9]
        return max(total, 0.0) / len(at[0])

    def corners(i, j):
        """Which texture coordinates of j stand for those of i, and how wrong they are."""
        known, others, mine = {}, set(), {}
        for k in use[i]:
            c = next(c for c in tri[k] if place[c] == i)
            mine[c] = mine.get(c, 0) + 1
            for d in tri[k]:
                if place[d] == j:
                    known[c] = d
                    others.add(d)
        wrong = 0.0
        for c in mine:
            if c not in known:
                u, v = uv[c]
                d = min(others, key=lambda d: (uv[d][0] - u) ** 2 + (uv[d][1] - v) ** 2)
                known[c] = d
                wrong += (uv[d][0] - u) ** 2 + (uv[d][1] - v) ** 2
        return known, wrong

    def cost(i, j):
        known, wrong = corners(i, j)
        a, b = at[i][0], at[j][0]
        long = (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2
        return error(i, j) + wrong * long * .5 + long * long * 1e-4

    def turned(i, j):
        for k in use[i]:
            p = [place[c] for c in tri[k]]
            if j in p:
                continue
            for f in pictures:
                a, b, c = (at[x][f] for x in p)
                n0 = cross(a, b, c)
                a, b, c = (at[j if x == i else x][f] for x in p)
                n1 = cross(a, b, c)
                d = n0[0] * n1[0] + n0[1] * n1[1] + n0[2] * n1[2]
                if d <= .2 * ((n0[0] ** 2 + n0[1] ** 2 + n0[2] ** 2) * (n1[0] ** 2 + n1[1] ** 2 + n1[2] ** 2)) ** .5:
                    return True
        return False

    def cross(a, b, c):
        x, y, z = b[0] - a[0], b[1] - a[1], b[2] - a[2]
        u, v, w = c[0] - a[0], c[1] - a[1], c[2] - a[2]
        return y * w - z * v, z * u - x * w, x * v - y * u
    heap, stamp = [], [0] * count

    def neighbours(i):
        return {place[c] for k in use[i] for c in tri[k]} - {i}

    def offer(i):
        best = min(((cost(i, j), j) for j in neighbours(i)), default=None)
        if best:
            heapq.heappush(heap, (best[0], i, best[1], stamp[i], 0))
    for i in range(count):
        if use[i]:
            offer(i)
    out = []
    for target in targets:
        while len(live) > target and heap:
            _, i, j, was, again = heapq.heappop(heap)
            if was != stamp[i] or not use[i] or not use[j]:
                continue
            if turned(i, j):
                if not again:       # the other neighbours, from the best on
                    for c, x in sorted((cost(i, x), x) for x in neighbours(i) if x != j)[:4]:
                        heapq.heappush(heap, (c, i, x, was, 1))
                continue
            around = neighbours(i)
            known, _ = corners(i, j)
            for k in list(use[i]):
                p = [place[c] for c in tri[k]]
                if j in p:
                    live.discard(k)
                    for x in p:
                        use[x].discard(k)
                else:
                    tri[k] = tuple(known.get(c, c) if place[c] == i else c for c in tri[k])
                    use[j].add(k)
            use[i] = set()
            for f in pictures:
                quadric[j][f] = [a + b for a, b in zip(quadric[j][f], quadric[i][f])]
            for x in around:
                stamp[x] += 1
                if use[x]:
                    offer(x)
        out.append(np.array([tri[k] for k in sorted(live)], np.int64).reshape(-1, 3))
    return out


def in_strips(tris):
    """The same triangles in an order in which each one shares the edge with the next that a strip needs: the
    Dreamcast joins them again (et_pvr.c), one corner a triangle instead of three."""
    tri = [tuple(t) for t in np.asarray(tris).reshape(-1, 3).tolist()]
    edges = {}
    for k, (a, b, c) in enumerate(tri):
        for e in ((a, b), (b, c), (c, a)):
            edges.setdefault(e if e[0] < e[1] else e[::-1], []).append(k)
    free = [True] * len(tri)

    def follow(k, b, c):
        """The triangles after k, whose last corners are b and c."""
        path, seen = [k], {k}
        while True:
            for n in edges.get((b, c) if b < c else (c, b), ()):
                if free[n] and n not in seen:
                    break
            else:
                return path
            seen.add(n)
            path.append(n)
            b, c = c, next((x for x in tri[n] if x != b and x != c), c)
    # from those with few neighbours on: they would be left over
    alone = sorted(range(len(tri)), key=lambda k: sum(len(edges[tuple(sorted(e))]) for e in ((tri[k][0], tri[k][1]), (tri[k][1], tri[k][2]), (tri[k][2], tri[k][0]))))
    out = []
    for k in alone:
        if not free[k]:
            continue
        a, b, c = tri[k]
        best = max((follow(k, *e) for e in ((a, b), (b, a), (b, c), (c, b), (c, a), (a, c))), key=len)
        for n in best:
            free[n] = False
        out += best
    return np.asarray(tris).reshape(-1, 3)[out]


def corners(tris):
    """How many corners et_pvr.c sends for these triangles in this order (its strips())."""
    t = [tuple(x) for x in np.asarray(tris).reshape(-1, 3).tolist()]
    n = k = 0

    def third(x, a, b):
        return next((c for c in x if c != a and c != b), None) if a != b and a in x and b in x else None
    while k < len(t):
        a, b, c = t[k]
        k += 1
        after = None
        if k < len(t):
            for p, q, r in ((a, b, c), (b, a, c), (c, a, b)):
                after = third(t[k], q, r)
                if after is not None:
                    a, b, c = p, q, r
                    break
            if after is not None and k + 1 < len(t) and third(t[k + 1], b, after) is not None and third(t[k + 1], c, after) is None:
                b, c = c, b
        n += 3
        while after is not None:
            b, c = c, after
            n += 1
            k += 1
            after = third(t[k], b, c) if k < len(t) else None
    return n
