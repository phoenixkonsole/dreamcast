"""Simpler versions of a mesh for the distance.

(c) 2026 Pascal Papara. Licensed under the GPL v3.
Edges are pulled together where that changes the shape least (quadric error,
Garland and Heckbert 1997). A corner always moves onto another one, so a
simpler version needs no new points: it is a list of the points it keeps and
its triangles. Seams of the texture stay seams.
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


def _plane(n, d, w):
    a, b, c = n
    return [w * a * a, w * a * b, w * a * c, w * a * d, w * b * b, w * b * c, w * b * d, w * c * c, w * c * d, w * d * d]


def _error(q, p):
    x, y, z = p
    return (q[0] * x * x + 2 * q[1] * x * y + 2 * q[2] * x * z + 2 * q[3] * x + q[4] * y * y + 2 * q[5] * y * z + 2 * q[6] * y
            + q[7] * z * z + 2 * q[8] * z + q[9])


def levels(points, uvs, triangles, shares=(0.55, 0.3, 0.16)) -> list[tuple[float, list[int], list[tuple[int, int, int]]]]:
    """points, uvs: lists of tuples; triangles: of three numbers. For each version its error in the units of the
    points, the points it keeps and its triangles, numbered in that list"""
    names, place = {}, []
    for p in points:
        place.append(names.setdefault(tuple(round(v, 3) for v in p), len(names)))
    at = [None] * len(names)
    for i, k in enumerate(place):
        at[k] = points[i]
    faces = [list(t) for t in triangles if len({place[i] for i in t}) == 3]
    alive = [True] * len(faces)
    around = [set() for _ in at]
    for f, t in enumerate(faces):
        for i in t:
            around[place[i]].add(f)
    quadric, weight = [[0.0] * 10 for _ in at], [0.0] * len(at)

    def add(k, q, w):
        quadric[k] = [a + b for a, b in zip(quadric[k], q)]
        weight[k] += w
    sides = {}
    for t in faces:
        k = [place[i] for i in t]
        n = _cross(_sub(at[k[1]], at[k[0]]), _sub(at[k[2]], at[k[0]]))
        size = math.sqrt(_dot(n, n))
        if size < 1e-9:
            continue
        n = tuple(v / size for v in n)
        q = _plane(n, -_dot(n, at[k[0]]), size)
        for v in k:
            add(v, q, size)
        for a, b in ((0, 1), (1, 2), (2, 0)):
            sides.setdefault(frozenset((k[a], k[b])), []).append((n, size))
    for edge, own in sides.items():                         # borders hold their place
        if len(own) == 1:
            a, b = edge
            along = _sub(at[b], at[a])
            n = _cross(along, own[0][0])
            size = math.sqrt(_dot(n, n))
            if size > 1e-9:
                n = tuple(v / size for v in n)
                q = _plane(n, -_dot(n, at[a]), _dot(along, along) * 4)
                add(a, q, 0)
                add(b, q, 0)

    def corners(k):
        out = {}
        for f in around[k]:
            for i in faces[f]:
                if place[i] == k:
                    out.setdefault(i, set()).add(f)
        return out

    def pull(u, v):
        """where the corners of u go if it moves onto v, None if that would tear or fold something"""
        moved, target = {}, corners(v)
        for i, own in corners(u).items():
            near = [j for f in own for j in faces[f] if place[j] == v]
            if near:
                moved[i] = near[0]
                continue
            j = min(target, key=lambda j: abs(uvs[i][0] - uvs[j][0]) + abs(uvs[i][1] - uvs[j][1]), default=None)
            if j is None or abs(uvs[i][0] - uvs[j][0]) + abs(uvs[i][1] - uvs[j][1]) > 0.08:
                return None
            moved[i] = j
        for f in around[u]:
            k = [place[i] for i in faces[f]]
            if v in k:
                continue
            old = [at[x] for x in k]
            new = [at[v] if x == u else at[x] for x in k]
            a = _cross(_sub(old[1], old[0]), _sub(old[2], old[0]))
            b = _cross(_sub(new[1], new[0]), _sub(new[2], new[0]))
            if _dot(a, b) <= 0.25 * math.sqrt(_dot(a, a) * _dot(b, b)):
                return None
        return moved

    heap, stamp = [], [0] * len(at)

    def offer(u, v):
        for a, b in ((u, v), (v, u)):
            e = _error(quadric[a], at[b]) + _error(quadric[b], at[b])
            w = weight[a] + weight[b]
            d = _sub(at[a], at[b])
            heapq.heappush(heap, (max(e, 0) + 1e-6 * w * _dot(d, d), a, b, stamp[a], stamp[b], max(e, 0) / w if w else 0))
    for edge in sides:
        offer(*edge)
    count, worst, out, start = len(faces), 0.0, [], len(triangles)

    def keep():
        numbers, tris = {}, []
        for f, t in enumerate(faces):
            if alive[f]:
                tris.append(tuple(numbers.setdefault(i, len(numbers)) for i in t))
        out.append((math.sqrt(worst), list(numbers), tris))
    goals = [s * start for s in shares]
    while heap and goals:
        _, u, v, su, sv, e = heapq.heappop(heap)
        if stamp[u] != su or stamp[v] != sv or not around[u] or not around[v]:
            continue
        moved = pull(u, v)
        if moved is None:
            continue
        worst = max(worst, e)
        for f in list(around[u]):
            t = faces[f]
            if any(place[i] == v for i in t):
                alive[f] = False
                count -= 1
                for i in t:
                    around[place[i]].discard(f)
            else:
                faces[f] = [moved.get(i, i) for i in t]
                around[v].add(f)
        around[u] = set()
        add(v, quadric[u], weight[u])
        stamp[u] += 1
        stamp[v] += 1
        for k in {place[i] for f in around[v] for i in faces[f]} - {v}:
            offer(v, k)
        if count <= goals[0]:
            keep()
            goals = [g for g in goals if g < count * 0.8]
    if goals and count >= 4 and count < (len(out[-1][2]) if out else start) * 0.8:
        keep()
    return out
