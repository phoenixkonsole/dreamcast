"""Fewer polygons for the collision of curved surfaces.

The map compiler turns a patch into rows of small quads: an arch has 600 of
them. A player's box does not notice a deviation of two units. Edges collapse
onto one of their ends as long as the mean distance to the original planes
stays below the limit (quadric error, Garland); after that triangles in one
plane become convex polygons again.
"""
from __future__ import annotations

import heapq
import math


def _sub(a, b):
    return a[0] - b[0], a[1] - b[1], a[2] - b[2]


def _cross(a, b):
    return a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def normal(a, b, c):
    n = _cross(_sub(b, a), _sub(c, a))
    length = math.sqrt(_dot(n, n))
    return ((n[0] / length, n[1] / length, n[2] / length), length) if length > 1e-9 else (None, 0.0)


def ring_normal(verts, ring):
    x = y = z = 0.0
    for i, j in zip(ring, ring[1:] + ring[:1]):
        n = _cross(_sub(verts[i], verts[ring[0]]), _sub(verts[j], verts[ring[0]]))
        x, y, z = x + n[0], y + n[1], z + n[2]
    length = math.sqrt(x * x + y * y + z * z)
    return (x / length, y / length, z / length) if length > 1e-6 else None


def _plane(n, d):
    a, b, c = n
    return [a * a, a * b, a * c, a * d, b * b, b * c, b * d, c * c, c * d, d * d, 1.0]


def _error(q, p):
    x, y, z = p
    return (q[0] * x * x + 2 * q[1] * x * y + 2 * q[2] * x * z + 2 * q[3] * x + q[4] * y * y + 2 * q[5] * y * z
            + 2 * q[6] * y + q[7] * z * z + 2 * q[8] * z + q[9]) / q[10]


def collapse(verts: list, tris: list, limit: float) -> list:
    """verts: positions, each only once; returns the triangles that are left"""
    tris = [list(t) for t in tris if len(set(t)) == 3]
    quad = [[0.0] * 11 for _ in verts]
    around = [set() for _ in verts]
    edges: dict[tuple, int] = {}
    for i, t in enumerate(tris):
        n, _ = normal(*(verts[v] for v in t))
        for k in range(3):
            around[t[k]].add(i)
            e = (min(t[k], t[k - 1]), max(t[k], t[k - 1]))
            edges[e] = edges.get(e, 0) + 1
            if n:
                quad[t[k]] = [x + y for x, y in zip(quad[t[k]], _plane(n, -_dot(n, verts[t[k]])))]
    # the outline: planes through its edges, upright on the surface
    for t in tris:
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

    for a, b in edges:
        push(a, b)
        push(b, a)
    while heap:
        _, a, b, sa, sb = heapq.heappop(heap)
        if stamp[a] != sa or stamp[b] != sb:
            continue
        for i in around[a]:
            t = tris[i]
            if b in t:
                continue
            old, _ = normal(*(verts[v] for v in t))
            new, _ = normal(*(verts[b if v == a else v] for v in t))
            if new is None or old and _dot(old, new) < 0.2:
                break
        else:
            for i in around[a]:
                t = tris[i]
                if b in t:
                    for v in t:
                        if v != a:
                            around[v].discard(i)
                    tris[i] = None
                else:
                    t[t.index(a)] = b
                    around[b].add(i)
            around[a] = set()
            quad[b] = [x + y for x, y in zip(quad[a], quad[b])]
            stamp[a] = -1
            stamp[b] += 1
            for v in sorted({v for i in around[b] for v in tris[i]} - {b}):
                push(b, v)
                push(v, b)
    return [t for t in tris if t]


def polygons(verts: list, tris: list, flat: float = 0.05, most: int = 12) -> list[list[int]]:
    """Join neighbours in one plane as long as the outline stays convex"""
    rings = {i: list(t) for i, t in enumerate(tris)}
    plane = {i: normal(*(verts[v] for v in t))[0] for i, t in rings.items()}
    owner = {}
    for i, r in rings.items():
        for a, b in zip(r, r[1:] + r[:1]):
            owner[a, b] = i
    todo = sorted(rings)
    while todo:
        i = todo.pop()
        if i not in rings or plane[i] is None:
            continue
        r, n = rings[i], plane[i]
        for k in range(len(r)):
            a, b = r[k], r[(k + 1) % len(r)]
            j = owner.get((b, a))
            if j is None or j == i or j not in rings or plane[j] is None or _dot(n, plane[j]) < 0.9998:
                continue
            o = rings[j]
            if len(r) + len(o) - 2 > most or len(set(r) & set(o)) != 2:
                continue
            base = _dot(n, verts[a])
            if any(abs(_dot(n, verts[v]) - base) > flat for v in o):
                continue
            m = o.index(a)
            new = r[:k + 1] + (o[m + 1:] + o[:m])[:-1] + r[k + 1:]
            if any(_dot(_cross(_sub(verts[new[x - 1]], verts[new[x - 2]]), _sub(verts[new[x]], verts[new[x - 1]])), n)
                   < -1e-3 for x in range(len(new))):
                continue
            rings[i] = new
            del rings[j]
            for x, y in zip(new, new[1:] + new[:1]):
                owner[x, y] = i
            todo.append(i)
            break
    return list(rings.values())
