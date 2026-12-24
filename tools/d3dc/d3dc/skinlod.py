"""A second, coarser version of characters and other animated models.

It is drawn from far away, where a triangle of the original covers less than
a few dozen pixels. As in simplify.py edges collapse onto one of their ends, so
every vertex that is left keeps its joints and weights. A vertex on a seam of
the texture exists once per side; it only moves along the seam, both sides
together.
"""
from __future__ import annotations

import heapq

import numpy as np

from .simplify import _dot, _error, _plane, normal

FEWEST = 300            # triangles of a model that is worth it
DEVIATIONS = 0.006, 0.009, 0.0135       # of the radius of the model
ENOUGH = 0.5            # no coarser than it takes to leave this part of the triangles
WORTH = 0.7             # at most this part is left


def collapse(pos, tris, limit: float) -> list[tuple[int, int, int]]:
    """pos: per vertex, equal ones are sides of a seam; returns what is left"""
    verts: list = []
    index: dict = {}
    side = []
    for p in pos:
        key = tuple(round(float(x), 4) for x in p)
        if key not in index:
            index[key] = len(verts)
            verts.append(tuple(float(x) for x in p))
        side.append(index[key])
    faces: list = [list(map(int, t)) for t in tris if len({side[int(v)] for v in t}) == 3]
    quad = [[0.0] * 11 for _ in verts]
    around: list[set] = [set() for _ in verts]
    edges: dict[tuple, int] = {}
    for i, f in enumerate(faces):
        t = [side[v] for v in f]
        n, _ = normal(*(verts[v] for v in t))
        for k in range(3):
            around[t[k]].add(i)
            e = (min(t[k], t[k - 1]), max(t[k], t[k - 1]))
            edges[e] = edges.get(e, 0) + 1
            if n:
                quad[t[k]] = [x + y for x, y in zip(quad[t[k]], _plane(n, -_dot(n, verts[t[k]])))]
    for f in faces:                                 # the outline, see simplify.py
        t = [side[v] for v in f]
        n, _ = normal(*(verts[v] for v in t))
        for k in range(3) if n else ():
            a, b = t[k - 1], t[k]
            if edges[min(a, b), max(a, b)] == 1:
                m, _ = normal(verts[a], verts[b], tuple(x + y for x, y in zip(verts[a], n)))
                if m:
                    p = _plane(m, -_dot(m, verts[a]))
                    for v in (a, b):
                        quad[v] = [x + y for x, y in zip(quad[v], p)]
    stamp = [0] * len(verts)
    heap: list = []

    def push(a, b):
        if quad[a][10] and quad[b][10]:
            cost = _error([x + y for x, y in zip(quad[a], quad[b])], verts[b])
            if cost <= limit * limit:
                heapq.heappush(heap, (cost, a, b, stamp[a], stamp[b]))

    def partner(a, b):
        """what the sides of a become, None if one of them has none at b"""
        to: dict[int, int] = {}
        stay = []
        for i in around[a]:
            f = faces[i]
            t = [side[v] for v in f]
            va = f[t.index(a)]
            if b in t:
                vb = f[t.index(b)]
                if to.setdefault(va, vb) != vb:
                    return None
            else:
                stay.append((i, va, t))
        if any(va not in to for _, va, _ in stay):
            return None
        for _, _, t in stay:
            old, _ = normal(*(verts[v] for v in t))
            new, _ = normal(*(verts[b if v == a else v] for v in t))
            if new is None or old and _dot(old, new) < 0.2:
                return None
        return to

    for a, b in edges:
        push(a, b)
        push(b, a)
    while heap:
        _, a, b, sa, sb = heapq.heappop(heap)
        if stamp[a] != sa or stamp[b] != sb:
            continue
        to = partner(a, b)
        if to is None:
            continue
        for i in around[a]:
            f = faces[i]
            t = [side[v] for v in f]
            if b in t:
                for v in t:
                    if v != a:
                        around[v].discard(i)
                faces[i] = None
            else:
                k = t.index(a)
                f[k] = to[f[k]]
                around[b].add(i)
        around[a] = set()
        quad[b] = [x + y for x, y in zip(quad[a], quad[b])]
        stamp[a] = -1
        stamp[b] += 1
        for v in sorted({side[v] for i in around[b] for v in faces[i]} - {b}):
            push(b, v)
            push(v, b)
    return [tuple(f) for f in faces if f]


def coarser(meshes: list) -> tuple[float, list | None]:
    """meshes: (pos, tris); the deviation in radii and the triangles of the
    coarse version, 0 and None if it is not worth it"""
    total = sum(len(t) for _, t in meshes)
    if total < FEWEST:
        return 0.0, None
    every = np.concatenate([p for p, _ in meshes])
    radius = float(np.linalg.norm(every.max(0) - every.min(0))) / 2
    for deviation in DEVIATIONS:
        out = [collapse(p, t, radius * deviation) for p, t in meshes]
        left = sum(map(len, out))
        if left <= total * ENOUGH:
            break
    return (deviation, out) if left <= total * WORTH else (0.0, None)
