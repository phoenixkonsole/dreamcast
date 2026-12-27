"""Triangles for the console: corners shared, rows of triangles (strips), and simpler models for cars far away.

(c) 2026 Pascal Papara. MIT licence, see ../../LICENSE.
"""
from __future__ import annotations

import heapq

import numpy as np

END = 0x8000


def weld(corners: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """rows that are the same become one; returns them and three numbers per triangle"""
    keys = np.round(corners, 4)
    _, first, which = np.unique(keys, axis=0, return_index=True, return_inverse=True)
    tri = which.reshape(-1, 3)
    good = (tri[:, 0] != tri[:, 1]) & (tri[:, 1] != tri[:, 2]) & (tri[:, 0] != tri[:, 2])
    tri = tri[good]
    used, tri = np.unique(tri, return_inverse=True)
    return corners[first[used]], tri.reshape(-1, 3)


def strips(tri: np.ndarray) -> list[int]:
    """the corners one after another, the last one of each strip marked"""
    tris = [tuple(int(v) for v in t) for t in tri]
    edge: dict[tuple, list[int]] = {}
    for n, (a, b, c) in enumerate(tris):
        for e in ((a, b), (b, c), (c, a)):
            edge.setdefault(e, []).append(n)
    left = [True] * len(tris)

    def follow(start, turn, mark):
        a, b, c = tris[start][turn:] + tris[start][:turn]
        row, took = [a, b, c], [start]
        mark.add(start)
        while True:
            # the next triangle has the last side the other way round; every second one is turned
            x, y = row[-2], row[-1]
            e = (y, x) if len(row) & 1 else (x, y)
            n = next((n for n in edge.get(e, ()) if left[n] and n not in mark), None)
            if n is None:
                return row, took
            third = next(v for v in tris[n] if v not in e)
            row.append(third)
            took.append(n)
            mark.add(n)

    degree = [sum(len(edge.get((e[1], e[0]), ())) for e in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0]))) for t in tris]
    out: list[int] = []
    for n in sorted(range(len(tris)), key=degree.__getitem__):
        if not left[n]:
            continue
        row, took = max((follow(n, turn, set()) for turn in range(3)), key=lambda r: len(r[1]))
        for t in took:
            left[t] = False
        row[-1] |= END
        out += row
    return out


def simplify(pos: np.ndarray, corners: np.ndarray, goal: int) -> np.ndarray:
    """corners: rows whose first three numbers are the place, three rows per triangle; returns fewer of them.
    Takes away the points that change the shape least (the measure of Garland and Heckbert)."""
    places, which = np.unique(np.round(corners[:, :3], 4), axis=0, return_inverse=True)
    which = which.reshape(-1, 3)
    data = [[corners[i * 3 + k] for k in range(3)] for i in range(len(which))]
    tris = [list(map(int, t)) for t in which]
    alive = [len(set(t)) == 3 for t in tris]
    around: list[set] = [set() for _ in places]
    quad = np.zeros((len(places), 4, 4))
    sides: dict[tuple, int] = {}

    def plane(t):
        a, b, c = (places[v] for v in tris[t])
        n = np.cross(b - a, c - a)
        size = np.linalg.norm(n)
        return (n / size, size / 2) if size > 1e-12 else (np.zeros(3), 0)

    for t, ok in enumerate(alive):
        if not ok:
            continue
        n, area = plane(t)
        p = np.append(n, -n @ places[tris[t][0]])
        for k in range(3):
            around[tris[t][k]].add(t)
            quad[tris[t][k]] += np.outer(p, p) * area
            e = tuple(sorted((tris[t][k], tris[t][k - 1])))
            sides[e] = sides.get(e, 0) + 1
    for (a, b), n in sides.items():                     # open edges stay where they are
        if n == 1:
            d = places[b] - places[a]
            for t in around[a] & around[b]:
                n3 = np.cross(d, plane(t)[0])
                size = np.linalg.norm(n3)
                if size > 1e-9:
                    p = np.append(n3 / size, -(n3 / size) @ places[a])
                    quad[[a, b]] += np.outer(p, p) * (d @ d) * 3
    version = [0] * len(places)
    heap: list = []

    def offer(a, b):
        for u, v in ((a, b), (b, a)):                   # u goes to v
            p = np.append(places[v], 1)
            cost = p @ (quad[u] + quad[v]) @ p + 1e-7 * ((places[u] - places[v]) ** 2).sum()
            heapq.heappush(heap, (float(cost), u, v, version[u], version[v]))

    for a, b in sides:
        offer(a, b)
    count = sum(alive)
    while heap and count > goal:
        _, u, v, x, y = heapq.heappop(heap)
        if version[u] != x or version[v] != y or not around[u]:
            continue
        shared, moved = around[u] & around[v], around[u] - around[v]
        bad = False
        for t in moved:                                 # nothing may flip over
            old, _ = plane(t)
            keep = tris[t]
            tris[t] = [v if w == u else w for w in keep]
            new, area = plane(t)
            tris[t] = keep
            if area < 1e-9 or old @ new < .3:
                bad = True
                break
        if bad or not shared:
            continue
        known = [data[t][tris[t].index(v)] for t in shared]
        for t in moved:
            k = tris[t].index(u)
            old = data[t][k]
            data[t][k] = min(known, key=lambda r: float(((r[3:] - old[3:]) ** 2).sum()))
            tris[t][k] = v
            around[v].add(t)
        for t in shared:
            alive[t] = False
            count -= 1
            for w in tris[t]:
                around[w].discard(t)
        around[u] = set()
        quad[v] += quad[u]
        version[u] += 1
        version[v] += 1
        for w in {w for t in around[v] for w in tris[t]} - {v}:
            offer(v, w)
    return np.array([r for t, ok in enumerate(alive) if ok for r in data[t]], corners.dtype).reshape(-1, corners.shape[1])
