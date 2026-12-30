"""Where one can stand and what stops: collisions/*.cl, high end first. (c) 2026 Pascal Papara, GPL v3.

u32 bytes, u32 places of the squares, triangles and corners, 3 f32 middle, f32 width, u16 depth, u16 triangles, corners, squares.
triangle: 3 u16 corners, 3 u16 neighbours, 3 f32 normal, u32 what it is, u32 more. corner: 3 f32."""
import struct

import numpy as np

TRIANGLE = np.dtype([("c", ">u2", 3), ("beside", ">u2", 3), ("n", ">f4", 3), ("kind", ">u4"), ("more", ">u4")])


def read(data):
    """corners, triangles, normals, kinds"""
    size, _, tris, corners = struct.unpack_from(">4I", data)
    _, nt, nv, _ = struct.unpack_from(">4H", data, 32)
    if size > len(data) or tris + 32 * nt > size or corners + 12 * nv > size:
        raise ValueError("the collision is cut off")
    t = np.frombuffer(data, TRIANGLE, nt, tris)
    p = np.frombuffer(data, ">f4", 3 * nv, corners).reshape(-1, 3).astype("<f4")
    if nt and t["c"].max() >= nv:
        raise ValueError("the collision points to corners it does not have")
    return p, t["c"].astype(int), t["n"].astype("<f4"), t["kind"].astype("<u4")
