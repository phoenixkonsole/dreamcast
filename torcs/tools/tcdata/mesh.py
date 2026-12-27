"""Triangles as rows with few corners, and simpler models for the distance. (c) 2026 Pascal Papara, GPL v3"""
from __future__ import annotations

import heapq

import numpy as np

END = 0x8000


def weld(rec):
    """records of corners (t, 3): the different ones and the triangles"""
    v, index = np.unique(rec.reshape(-1), return_inverse=True)
    t = index.reshape(-1, 3)
    return v, t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]


def strips(tris) -> np.ndarray:
    """each triangle shares two corners with the one before; the last corner of a row has END.
    The first triangle of a row goes round like the original, the second the other way, and so on"""
    tris = [tuple(t) for t in np.asarray(tris).tolist()]
    edges, free = {}, [True] * len(tris)
    for i, (a, b, c) in enumerate(tris):
        for e in ((a, b), (b, c), (c, a)):
            edges.setdefault(e, []).append(i)

    def follow(i, row):
        used = {i}
        while len(row) < 250:
            a, b = row[-2], row[-1]
            for j in edges.get((b, a) if len(row) & 1 else (a, b), ()):
                if free[j] and j not in used:
                    used.add(j)
                    t = tris[j]
                    row.append(t[0] if t[0] != a and t[0] != b else t[1] if t[1] != a and t[1] != b else t[2])
                    break
            else:
                break
        return row, used

    def neighbours(i):
        a, b, c = tris[i]
        return sum(free[j] for e in ((a, b), (b, c), (c, a)) for j in edges.get(e[::-1], ()))
    out = []
    for i in sorted(range(len(tris)), key=neighbours):
        if free[i]:
            a, b, c = tris[i]
            row, used = max((follow(i, r) for r in ([a, b, c], [b, c, a], [c, a, b])), key=lambda x: len(x[0]))
            for j in used:
                free[j] = False
            out += row
            out[-1] |= END
    return np.array(out, np.uint16)


def simpler(pos, uv, group, target: int, flat=0.0):
    """pos (t, 3, 3), uv (t, 3, 2), group (t,): which corners may be joined. Edges fold onto one of their ends until
    about target triangles are left (quadric error, Garland). Returns which old corner each new one is: (n, 3) into the t * 3"""
    t = len(pos)
    if t <= target:
        return np.arange(t * 3).reshape(-1, 3)
    p = pos.reshape(-1, 3).astype(float)
    _, place = np.unique(np.rint(p * 2000).astype(np.int64), axis=0, return_inverse=True)
    place = place.reshape(-1)
    n = place.max() + 1
    where = np.zeros((n, 3))
    where[place] = p
    tri = place.reshape(-1, 3)
    corner = np.arange(t * 3).reshape(-1, 3)
    cross = np.cross(where[tri[:, 1]] - where[tri[:, 0]], where[tri[:, 2]] - where[tri[:, 0]])
    area = np.linalg.norm(cross, axis=1)
    normal = cross / np.maximum(area, 1e-12)[:, None]
    plane = np.concatenate((normal, -(normal * where[tri[:, 0]]).sum(1, keepdims=True)), 1)
    quad = np.zeros((n, 4, 4))
    k = plane[:, :, None] * plane[:, None, :] * area[:, None, None]
    for c in range(3):
        np.add.at(quad, tri[:, c], k)
    faces = {i: list(map(int, f)) for i, f in enumerate(tri) if len(set(f)) == 3}
    corners = {i: list(map(int, corner[i])) for i in faces}
    around = [set() for _ in range(n)]
    count = {}
    for i, f in faces.items():
        for c in range(3):
            around[f[c]].add(i)
            e = (min(f[c], f[c - 1]), max(f[c], f[c - 1]))
            count[e] = count.get(e, 0) + 1
    for i, f in faces.items():                              # the outline stays
        for c in range(3):
            a, b = f[c - 1], f[c]
            if count[min(a, b), max(a, b)] == 1:
                m = np.cross(where[b] - where[a], normal[i])
                length = np.linalg.norm(m)
                if length > 1e-9:
                    m = m / length
                    q = np.append(m, -m @ where[a])
                    q = q[:, None] * q[None] * length * length * 2
                    quad[a] += q
                    quad[b] += q
    pts = uv.reshape(-1, 2)
    stamp, heap = [0] * n, []
    spot = [tuple(w) for w in np.concatenate((where, np.ones((n, 1))), 1)]

    def push(a, b):
        v = np.array(spot[b])
        cost = float(v @ (quad[a] + quad[b]) @ v)
        # where the picture has a seam at a but not towards b, it would smear
        ends = {(round(pts[corners[i][faces[i].index(a)]][0] * 256), round(pts[corners[i][faces[i].index(a)]][1] * 256)) for i in around[a]}
        with_b = {(round(pts[corners[i][faces[i].index(a)]][0] * 256), round(pts[corners[i][faces[i].index(a)]][1] * 256)) for i in around[a] if b in faces[i]}
        if ends - with_b:
            cost += 0.02 * float(((where[a] - where[b]) ** 2).sum())
        heapq.heappush(heap, (cost, a, b, stamp[a], stamp[b]))
    for a, b in count:
        push(a, b)
        push(b, a)
    while heap and len(faces) > target:
        _, a, b, sa, sb = heapq.heappop(heap)
        if stamp[a] != sa or stamp[b] != sb:
            continue
        bad = False
        for i in around[a]:
            f = faces[i]
            if b in f:
                continue
            g = [where[b if v == a else v] for v in f]
            m = np.cross(g[1] - g[0], g[2] - g[0])
            length = np.linalg.norm(m)
            if length < 1e-9 or m @ normal[i] < 0.2 * length:
                bad = True
                break
        if bad:
            continue
        into = {}                                           # a corner of a becomes the one of b in the same piece of the picture
        for i in around[a]:
            f = faces[i]
            if b in f:
                into[tuple(np.rint(pts[corners[i][f.index(a)]] * 256))] = corners[i][f.index(b)]
        some = next(iter(into.values()), None)
        if some is None:
            continue
        for i in list(around[a]):
            f = faces[i]
            if b in f:
                for v in f:
                    around[v].discard(i)
                del faces[i], corners[i]
            else:
                c = f.index(a)
                u = pts[corners[i][c]]
                new = into.get(tuple(np.rint(u * 256)))
                if new is None:
                    new = min(into.values(), key=lambda x: float(((pts[x] - u) ** 2).sum()))
                f[c], corners[i][c] = b, new
                around[b].add(i)
        around[a] = set()
        quad[b] += quad[a]
        stamp[a] = -1
        stamp[b] += 1
        for v in {v for i in around[b] for v in faces[i]} - {b}:
            push(b, v)
            push(v, b)
    return np.array(list(corners.values()), int).reshape(-1, 3)
