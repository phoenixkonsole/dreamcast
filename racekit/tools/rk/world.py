"""What cars can touch, for rk_world.c: heights, triangles in a grid, posts.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import struct

import numpy as np

TERRAIN, ROAD, PIPE, WALL, OBJECT, POST = 0x00, 0x20, 0x40, 0x60, 0x80, 0xA0


def _pad(b):
    return b + bytes(-len(b) % 32)


def heights(z, cell, x, y, surf, lift=0.0) -> bytes:
    """z[row of y, x]"""
    n, low, high = len(z), float(z.min()), float(z.max())
    scale = max((high - low) / 65000, .001)
    q = np.rint((z - low) / scale - 32500).astype("<i2")
    return _pad(struct.pack("<I6fI", n, cell, x, y, low + 32500 * scale, scale, lift, 0) + q.tobytes() + surf.astype(np.uint8).tobytes())


def _grid(lo, hi, x, y, cell, nx, ny):
    """for each square of the grid what lies in it: start of each list, the lists"""
    a = np.clip(((lo - (x, y)) / cell).astype(int), 0, (nx - 1, ny - 1))
    b = np.clip(((hi - (x, y)) / cell).astype(int), 0, (nx - 1, ny - 1))
    size = (b - a + 1).prod(1)
    who = np.repeat(np.arange(len(lo)), size)
    k = np.arange(size.sum()) - np.repeat(np.cumsum(size) - size, size)
    w = (b - a + 1)[who, 0]
    where = (a[who, 1] + k // w) * nx + a[who, 0] + k % w
    order = np.argsort(where, kind="stable")
    return np.concatenate(([0], np.cumsum(np.bincount(where, minlength=nx * ny)))).astype("<u4"), who[order].astype("<u2")


def solids(tris, surf, posts, bounds, cell=8.0) -> tuple[bytes, bytes]:
    """tris[n, 3, 3], surf[n]; posts[n, 5]: x, y, z, radius, height"""
    tris, posts = np.asarray(tris, np.float32).reshape(-1, 3, 3), np.asarray(posts, np.float32).reshape(-1, 5)
    surf = np.asarray(surf, np.uint8).reshape(-1)
    if len(tris):
        ok = np.linalg.norm(np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]), axis=1) > 1e-4
        tris, surf = tris[ok], surf[ok]
    x, y, x1, y1 = bounds
    nx, ny = max(1, int(np.ceil((x1 - x) / cell))), max(1, int(np.ceil((y1 - y) / cell)))
    v, inv = np.unique(np.rint(tris.reshape(-1, 3) * 1000).astype(np.int64), axis=0, return_inverse=True) if len(tris) else (np.zeros((0, 3)), np.zeros(0, int))
    if len(v) > 65535 or len(tris) > 65535 or len(posts) > 65535:
        raise ValueError(f"too much to touch: {len(tris)} triangles, {len(v)} corners")
    start, many = _grid(tris[:, :, :2].min(1), tris[:, :, :2].max(1), x, y, cell, nx, ny)
    a = struct.pack("<4I3fI", len(v), len(tris), nx, ny, x, y, cell, len(many)) + (v / 1000).astype("<f4").tobytes() + start.tobytes() \
        + inv.reshape(-1).astype("<u2").tobytes() + many.tobytes() + surf.tobytes()
    start, many = _grid(posts[:, :2] - posts[:, 3:4], posts[:, :2] + posts[:, 3:4], x, y, cell, nx, ny)
    b = struct.pack("<4I", len(posts), len(many), 0, 0) + posts.astype("<f4").tobytes() + start.tobytes() + many.tobytes()
    return _pad(a), _pad(b)
