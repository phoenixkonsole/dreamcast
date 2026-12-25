"""Cuts geometry into the pieces the renderer transforms at once.

Every vertex that belongs to two pieces is transformed twice, so a piece grows
along its edges, close to where it started. Splitting at the median instead
gave a chandelier 85 vertices for 41 triangles.
"""
from __future__ import annotations

import heapq

import numpy as np

APART = 48.0            # units to the next part that still joins a piece
SCRAP = 16              # vertices: drawing a piece costs as much as about these
SCRAP_APART = 256.0


def pieces(pos, tris, most: int, extent: float = 1e9, apart: float = APART):
    """pos: (n, 3); yields (vertices, triangles) with up to this many vertices"""
    found = []
    for used, t in _grow(pos, tris, most, extent, apart):
        p = np.asarray(pos, dtype=np.float64)[used, :3]
        found.append([set(used.tolist()), t, p.min(0), p.max(0)])
    # scraps join a neighbour, but only one that does not become much larger:
    # what is beside the picture is left out piece by piece
    todo = sorted(range(len(found)), key=lambda i: len(found[i][0]))
    for i in todo:
        a = found[i]
        best = None
        for k, b in enumerate(found):
            if k == i or b is None or len(a[0]) + len(b[0]) > most * 1.5 or len(a[0] | b[0]) > most:
                continue
            size = (np.maximum(a[3], b[3]) - np.minimum(a[2], b[2]))
            if size.max() >= extent:
                continue
            grows = float((size - np.maximum(a[3] - a[2], b[3] - b[2])).max())
            if grows <= (max(apart, SCRAP_APART) if len(a[0]) <= SCRAP else apart) and (best is None or grows < best[0]):
                best = grows, k
        if best:
            b = found[best[1]]
            found[best[1]] = [a[0] | b[0], np.concatenate([b[1], a[1]]), np.minimum(a[2], b[2]), np.maximum(a[3], b[3])]
            found[i] = None
    for f in found:
        if f:
            yield np.array(sorted(f[0])), f[1]


def _grow(pos, tris, most, extent, apart):
    tris = np.asarray(tris, dtype=np.int64).reshape(-1, 3)
    if not len(tris):
        return
    pos = np.asarray(pos, dtype=np.float64)[:, :3]
    centers = pos[tris].mean(1)
    lo, hi = pos[tris].min(1), pos[tris].max(1)
    faces = [tuple(map(int, t)) for t in tris]
    at: dict[int, list[int]] = {}
    for i, t in enumerate(faces):
        for v in t:
            at.setdefault(v, []).append(i)
    free = np.ones(len(faces), dtype=bool)
    left = len(faces)
    # from one end to the other, so that no scraps stay behind
    axis = int(np.argmax(centers.max(0) - centers.min(0)))
    order = np.argsort(centers[:, axis], kind="stable")
    todo = 0
    while left:
        while not free[order[todo]]:
            todo += 1
        i = int(order[todo])
        start = centers[i]
        away = np.linalg.norm(centers - start, axis=1)
        low, high = lo[i].copy(), hi[i].copy()
        used: set[int] = set()
        piece: list[int] = []
        heap = [(sum(v not in used for v in faces[i]), 0.0, i)]
        while left:
            while heap and not free[heap[0][2]]:
                heapq.heappop(heap)
            if heap:
                new, _, i = heapq.heappop(heap)
                now = sum(v not in used for v in faces[i])
                if now < new:
                    heapq.heappush(heap, (now, float(away[i]), i))
                    continue
            else:                                   # the next part, if it is near
                far = np.where(free, away, np.inf)
                i = int(far.argmin())
                if far[i] > apart:
                    break
                now = sum(v not in used for v in faces[i])
            if len(used) + now > most:
                break
            low, high = np.minimum(low, lo[i]), np.maximum(high, hi[i])
            if piece and (high - low).max() >= extent:
                break
            free[i] = False
            left -= 1
            piece.append(i)
            for v in faces[i]:
                if v not in used:
                    used.add(v)
                    for k in at[v]:
                        if free[k]:
                            heapq.heappush(heap, (sum(w not in used for w in faces[k]), float(away[k]), k))
        yield np.array(sorted(used)), tris[piece]
