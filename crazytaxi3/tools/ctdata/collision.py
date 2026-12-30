"""collision/col_*.bin: what cars can touch. (c) 2026 Pascal Papara, GPL v3.

u32 place of the grid, u32 401, u32 304, padding to 32; then records of 76 bytes: normal, distance, radius, four corners, u32 surface,
u32 4: a plain quad, 3: one with a dent, to be cut in two along the diagonal that lies inside."""
import struct

import numpy as np


def read(data):
    """normals, corners (n, 4, 3), surface, kind"""
    if len(data) < 108 or struct.unpack_from("<II", data, 4) != (401, 304):
        raise ValueError("not a collision file")
    end = min(struct.unpack_from("<I", data)[0], len(data))
    f = np.frombuffer(data, "<f4", (end - 32) // 76 * 19, 32).reshape(-1, 19)
    w = f.view("<u4")
    good = (w[:, 18] == 3) | (w[:, 18] == 4)
    with np.errstate(all="ignore"):
        good &= np.abs((f[:, :3].astype(np.float64) ** 2).sum(1) - 1) < .01
    n = len(good) if good.all() else int(np.argmin(good))       # lists for the grid follow
    if not n:
        raise ValueError("no surfaces in the collision file")
    return f[:n, :3], f[:n, 5:17].reshape(-1, 4, 3), w[:n, 17], w[:n, 18]


def convex(normal, corner, surface, kind):
    """the same with every dented quad as two triangles (their last corner twice): normals, corners, surface, corners used"""
    dent = kind == 3
    p, n = corner[dent].astype(np.float64), normal[dent].astype(np.float64)

    def side(a, b, c):
        return np.einsum("ij,ij->i", np.cross(p[:, b] - p[:, a], p[:, c] - p[:, a]), n)
    other = side(0, 1, 2) * side(0, 2, 3) < 0           # then 1-3 is the diagonal inside
    order = np.where(other[:, None, None], [[0, 1, 3, 3], [1, 2, 3, 3]], [[0, 1, 2, 2], [0, 2, 3, 3]])
    first, second = (np.take_along_axis(corner[dent], order[:, k, :, None], 1) for k in (0, 1))
    whole = corner.copy()
    whole[dent] = first
    return np.concatenate((normal, normal[dent])), np.concatenate((whole, second)), np.concatenate((surface, surface[dent])), np.concatenate((kind, kind[dent]))
