"""Pictures for the PowerVR2 and rows of triangles: the code of Redline Atlas. (c) 2026 Pascal Papara, GPL v3."""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../redline/tools"))
from rdata import menus  # noqa: E402, F401
from rdata.pack import END, _morton, _words, encode, pack_sound  # noqa: E402, F401
from rdata.sound import FONT, adpcm  # noqa: E402, F401


def strips(tris) -> list[int]:
    """rows of triangles in which each shares two corners with the one before; the last corner of a row has END. A row grows at both ends, and may
    turn by saying a corner twice, which costs one corner where a new row costs two. Which way round a triangle is does not matter"""
    tris = [tuple(map(int, t)) for t in tris if len(set(map(int, t))) == 3]
    edges, free, out = {}, [True] * len(tris), []
    pairs = ((0, 1), (1, 2), (2, 0))
    for i, t in enumerate(tris):
        for a, b in pairs:
            edges.setdefault(frozenset((t[a], t[b])), []).append(i)

    def over(a, b, used):
        return next((j for j in edges.get(frozenset((a, b)), ()) if free[j] and j not in used), None)

    def grow(row, used):
        while True:
            j = over(row[-2], row[-1], used)
            if j is None and len(set(row[-3:])) == 3 and (j := over(row[-3], row[-1], used)) is not None:
                row.insert(len(row) - 1, row[-3])
            if j is None:
                return
            used.add(j)
            row.append(next(v for v in tris[j] if v not in row[-2:]))

    def follow(i, order):
        row, used = [tris[i][k] for k in order], {i}
        grow(row, used)
        row.reverse()
        grow(row, used)
        return row, used

    def alone(i):
        return sum(free[j] for a, b in pairs for j in edges[frozenset((tris[i][a], tris[i][b]))])
    for i in sorted(range(len(tris)), key=alone):           # those with few neighbours first, or they stay alone
        if free[i]:
            row, used = max((follow(i, o) for o in ((0, 1, 2), (1, 2, 0), (2, 0, 1))), key=lambda x: len(x[1]) * 3 - len(x[0]))
            for j in used:
                free[j] = False
            out += row[:-1] + [row[-1] | END]
    return out


def mesh_bytes(verts, norms, uv, step=6):
    """n, 3 corners each: number of corners, number in rows, bytes. Corners with the same place, normal and picture are one"""
    rec = np.zeros(verts.shape[:2], [("p", "<i2", 3), ("n", "i1", 3), ("z", "i1"), ("uv", "<i2", 2)])
    rec["p"] = np.rint(verts * 4096).clip(-32767, 32767)
    n = norms / np.maximum(np.linalg.norm(norms, axis=-1, keepdims=True), 1e-6)
    rec["n"] = np.rint(n * 126 / step) * step
    rec["uv"] = np.rint(uv * 4096).clip(-32767, 32767)
    v, index = np.unique(rec.reshape(-1), return_inverse=True)
    if len(v) > 8000:
        raise ValueError("this car has too many corners")
    t = np.array(strips(index.reshape(-1, 3)), "<u2").tobytes()
    return len(v), len(t) // 2, v.tobytes() + bytes(-len(v) * 14 % 4) + t + bytes(-len(t) % 4)
