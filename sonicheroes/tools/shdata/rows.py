"""Triangles as long rows for the chip: each corner more is a triangle more.

(c) 2026 Pascal Papara. GPL v3.

A row may bend: a corner that comes twice costs one corner and shows nothing, where a new row would cost two. Each row begins where
the fewest neighbours are left and grows at both ends; of several beginnings the one with the fewest corners for a triangle is taken.
"""
from __future__ import annotations

import heapq

END = 0x8000


def rows(tris) -> list[int]:
    """the corners of all rows, the last one of each with END. Which way round does not matter: the chip shows both sides"""
    tris = [tuple(map(int, t)) for t in tris if len({*map(int, t)}) == 3]
    edges, free = {}, [True] * len(tris)
    for i, (a, b, c) in enumerate(tris):
        for e in ((a, b), (b, c), (c, a)):
            edges.setdefault(e if e[0] < e[1] else e[::-1], []).append(i)
    at = [[edges[(a, b) if a < b else (b, a)] for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0]))] for t in tris]

    def left(i, used=()):
        return sum(1 for e in at[i] for j in e if j != i and free[j] and j not in used)

    def over(a, b, used):
        """the free triangle at an edge that has the fewest ways on, and its third corner"""
        best = None
        for j in edges.get((a, b) if a < b else (b, a), ()):
            if free[j] and j not in used:
                n = left(j, used)
                if best is None or n < best[0]:
                    best = n, j
        if best is None:
            return None
        j = best[1]
        return best[0], j, next(v for v in tris[j] if v != a and v != b)

    def grow(row, used):
        """at its end, as far as it goes"""
        while True:
            a, b = row[-2:]
            go = over(a, b, used)
            if go is None:                              # bend: the corner before the last but one again, before the last
                x = row[-3]
                if x == a or x == b:
                    return row, used
                go = over(x, b, used)
                if go is None:
                    return row, used
                row[-1:] = [x, b]
            row.append(go[2])
            used[go[1]] = 1

    heap, out = [(left(i), i) for i in range(len(tris))], []
    heapq.heapify(heap)
    while heap:
        n, i = heapq.heappop(heap)
        if not free[i]:
            continue
        now = left(i)
        if now != n:
            heapq.heappush(heap, (now, i))
            continue
        a, b, c = tris[i]
        best = None
        for first in ((a, b, c), (b, c, a), (c, a, b)) if n else ((a, b, c),):
            row, used = grow(list(first), {i: 1})
            row, used = grow(row[::-1], used)
            worth = (len(row) + 2) / len(used)          # a short row leaves others that are short too
            if best is None or worth < best[0]:
                best = worth, row, used
        for j in best[2]:
            free[j] = False
        for j in best[2]:                               # who lost a neighbour
            for e in at[j]:
                for k in e:
                    if free[k]:
                        heapq.heappush(heap, (left(k), k))
        out += best[1][:-1] + [best[1][-1] | END]
    return out
