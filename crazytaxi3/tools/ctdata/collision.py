"""collision/col_*.bin: what cars can touch. (c) 2026 Pascal Papara, GPL v3.

u32 place of the grid, u32 401, u32 304, padding to 32; then records of 76 bytes: normal, distance, radius, four corners, u32 surface,
u32 corners: 4, or 3; those of a triangle are the last three, and the first is the middle of the ball around it."""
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


def convex(normal, corner, surface, corners):
    """the same with the corners of a triangle first (the last one twice)"""
    whole = corner.copy()
    three = corners == 3
    whole[three] = corner[three][:, [1, 2, 3, 3]]
    return normal, whole, surface, corners


def limits(data):
    """collision/ikenai_sp_*.bin: where cars cannot go, seen from above. After 32 bytes as above, records of 8 f32: normal x z, one end x z,
    distance, top, bottom, length; or 0 0, middle x z, radius, top, bottom, 0: a post. Gives walls (n, 7: normal, end, length, top, bottom)
    and posts (n, 5: middle, radius, top, bottom)."""
    if len(data) < 64 or struct.unpack_from("<II", data, 4) != (401, 304):
        raise ValueError("not a file of limits")
    r = np.frombuffer(data, "<f4", (min(struct.unpack_from("<I", data)[0], len(data)) - 32) // 32 * 8, 32).reshape(-1, 8)
    with np.errstate(all="ignore"):
        size = np.hypot(r[:, 0].astype(float), r[:, 1])
        wall = np.abs(size - 1) < .01
        none = (r[:, :2] == 0).all(1)                       # a post, or with a length below 0 the end of a row of walls
        post = none & (r[:, 7] == 0) & (r[:, 4] >= 0) & (r[:, 5] > r[:, 6])
        good = (wall | none) & np.isfinite(r).all(1) & (np.abs(r) < 4e4).all(1)
    n = len(good) if good.all() else int(np.argmin(good))       # lists for the grid follow
    if not n:
        raise ValueError("no walls in the file of limits")
    r, wall, post = r[:n], wall[:n], post[:n]
    return r[wall][:, [0, 1, 2, 3, 7, 5, 6]], r[post][:, 2:7]
