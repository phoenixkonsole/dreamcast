"""Reads Ogre .mesh files (MeshSerializer 1.8 to 1.100).

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import struct
from dataclasses import dataclass

import numpy as np


@dataclass
class Part:
    material: str
    pos: np.ndarray
    normal: np.ndarray
    uv: np.ndarray
    tris: np.ndarray


def read(data: bytes) -> list[Part]:
    if data[:2] != b"\0\x10":
        raise ValueError("no Ogre mesh")
    at, parts, shared = data.index(b"\n") + 1, [], None

    def chunk(p):
        i, size = struct.unpack_from("<HI", data, p) if p + 6 <= len(data) else (0, 6)
        return i, max(size, 6)                          # a broken file must not hold us for ever

    def geometry(p, end):
        n = struct.unpack_from("<I", data, p)[0]
        p, elements, buffers = p + 4, [], {}
        while p + 6 <= end:
            i, size = chunk(p)
            if i == 0x5100:
                q = p + 6
                while q < p + size:
                    elements.append(struct.unpack_from("<5H", data, q + 6))
                    q += chunk(q)[1]
            elif i == 0x5200:
                bind, stride = struct.unpack_from("<2H", data, p + 6)
                buffers[bind] = np.frombuffer(data, np.uint8, n * stride, p + 10 + 6).reshape(n, stride)
            else:
                break
            p += size
        got = {}
        for src, kind, use, off, index in elements:
            if kind <= 3 and use in (1, 4, 7) and index == 0:
                got[use] = buffers[src][:, off:off + 4 * (kind + 1)].copy().view("<f4").astype(np.float32)
        zero = np.zeros((n, 3), np.float32)
        return (got.get(1, zero)[:, :3], got.get(4, zero), got.get(7, zero)[:, :2]), p
    i, size = chunk(at)
    if i != 0x3000:
        raise ValueError("no mesh inside")
    p, end = at + 7, at + size
    while p + 6 <= end:
        i, size = chunk(p)
        if i == 0x5000:
            shared, _ = geometry(p + 6, p + size)
        elif i == 0x4000:
            e = data.index(b"\n", p + 6)
            name, q = data[p + 6:e].decode("latin-1").strip(), e + 1
            common, n, wide = struct.unpack_from("<BIB", data, q)
            q += 6
            index = np.frombuffer(data, "<u4" if wide else "<u2", n, q).astype(int)
            q += n * (4 if wide else 2)
            geo = None
            if not common and chunk(q)[0] == 0x5000:
                geo, q = geometry(q + 6, min(end, q + chunk(q)[1]))
            while 0x4010 <= chunk(q)[0] < 0x5000:       # the sizes of the parts are not always right, so on from here
                q += chunk(q)[1]
            if n >= 3 and n % 3 == 0:
                parts.append((name, geo, index.reshape(-1, 3)))
            p = q
            continue
        elif i < 0x4000 or i > 0xF000:
            break
        p += size
    return [Part(name, *(geo or shared), tris) for name, geo, tris in parts if geo or shared]
