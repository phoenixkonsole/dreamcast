"""Coarser versions of characters and other animated models.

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
AREA = 0.85             # of the area that is left at least, decoration
AREA_BODY = 0.5         # characters: folds and fingers, but nothing may vanish
FAR = 1.0               # units the second one is off, seen from about 300 units
FAR_MOST = 0.03         # of the radius: a head still needs its shape
FAR_RADIUS = 200.0      # ships are too large for it
INSIDE = "teeth", "tongue"      # materials nobody sees from there


def weld(pos, st, joints, tris) -> np.ndarray:
    """One vertex where several share a place, the texture coordinates and the
    joints (any hashable per vertex). Some models have every triangle on its
    own: more to transform, and nothing that could collapse."""
    kinds: dict = {}
    kind = np.array([kinds.setdefault(j, len(kinds)) for j in joints], dtype=np.float64).reshape(-1, 1)
    _, first, same = np.unique(np.concatenate([np.round(pos, 3), np.round(st, 4), kind], axis=1), axis=0,
                               return_index=True, return_inverse=True)
    out = first[same.reshape(-1)][tris]
    return out[(out[:, 0] != out[:, 1]) & (out[:, 1] != out[:, 2]) & (out[:, 2] != out[:, 0])]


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


def _area(pos, tris) -> float:
    t = np.array(tris, dtype=np.int64)
    return float(np.linalg.norm(np.cross(pos[t[:, 1]] - pos[t[:, 0]], pos[t[:, 2]] - pos[t[:, 0]]), axis=1).sum())


def parts(pos, tris) -> list[list]:
    """the triangles of each part that hangs together, over seams as well"""
    _, same = np.unique(np.round(pos, 3), axis=0, return_inverse=True)
    root = list(range(int(same.max()) + 1))

    def find(a):
        while root[a] != a:
            root[a] = root[root[a]]
            a = root[a]
        return a
    corners = same.reshape(-1)[np.asarray(tris, dtype=np.int64)]
    for a, b, c in corners.tolist():
        root[find(b)] = root[find(c)] = find(a)
    out: dict[int, list] = {}
    for t, (a, _, _) in zip(tris, corners.tolist()):
        out.setdefault(find(a), []).append(t)
    return list(out.values())


def collapse_parts(pos, tris, limit: float, area: float = AREA) -> list:
    """collapse() per part. A thin one, the bar of a window, would fall flat
    and be gone: if it loses area it stays as it is."""
    if not len(tris):
        return []
    out: list = []
    for part in parts(pos, tris):
        for off in (limit, limit / 3):
            left = collapse(pos, part, off) if len(part) > 2 else []
            if left and _area(pos, left) >= _area(pos, part) * area:
                part = left
                break
        out += part
    return out


def coarser(meshes: list) -> list[tuple[float, list]]:
    """meshes: (pos, tris, inside); per coarse version the deviation in radii and
    the triangles: none if it is not worth it, else one or two versions."""
    total = sum(len(t) for _, t, _ in meshes)
    if total < FEWEST:
        return []
    every = np.concatenate([p for p, _, _ in meshes])
    radius = float(np.linalg.norm(every.max(0) - every.min(0))) / 2

    def version(deviation, reduce=collapse, *more):
        out = [[] if inside else reduce(p, t, radius * deviation, *more) for p, t, inside in meshes]
        return out, sum(map(len, out))

    for deviation in DEVIATIONS:
        out, left = version(deviation)
        if left <= total * ENOUGH:
            break
    if left > total * WORTH:
        return []
    found = [(deviation, out)]
    far = min(FAR / radius, FAR_MOST)
    if radius < FAR_RADIUS and far > deviation * 1.5:
        out, less = version(far, collapse_parts, AREA_BODY)
        if less <= left * WORTH:
            found.append((FAR / radius, out))       # so a head has to be as far away as the rest
    return found
