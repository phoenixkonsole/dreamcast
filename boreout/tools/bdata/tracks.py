"""Tracks of the player's disc: segments with visible geometry, collision in world metres, and textures."""
import struct
from dataclasses import dataclass, field

import numpy as np

from . import gx
from .blocks import SEGMENT, TEXTURE, blocks

UNIT = 64           # of the visible points in a metre; the collision is in metres and shares its corners with them


@dataclass
class Part:
    texture: str
    tris: np.ndarray            # t x 3 x (position, colour, uv)


@dataclass
class Segment:
    pos: np.ndarray             # raw, 16 bit
    rgb: np.ndarray
    uv: np.ndarray
    matrix: np.ndarray          # 3 x 3 and place, as columns of the file's 3 x 4
    parts: list = field(default_factory=list)
    points: np.ndarray = None   # collision, metres
    faces: np.ndarray = None    # three points and the surface


def texture(block):
    d = block.data
    name = d[0x28:0x48].split(b"\0")[0].decode("latin-1")
    r = block.off(block.u(0x18))
    px = gx.raster(d, r, block.off)
    return name, gx.GREY if px is None else px


def segment(b, names):
    n, at = b.u(0), b.off(b.u(4))
    m, fat = b.u(0x10), b.off(b.u(0x14))
    points = np.frombuffer(b.data, ">f4", n * 4, at).reshape(n, 4)[:, :3].astype(np.float32)
    faces = np.frombuffer(b.data, ">u4", m * 4, fat).reshape(m, 4).astype(np.int64)
    o = b.off(b.u(0x38))
    mat = np.frombuffer(b.data, ">f4", 12, o).reshape(3, 4)
    mat = np.concatenate([mat[:, :3].T, [mat[:, 3]]]).astype(np.float32)
    # the low halves of the zeroes are not zero in every file: tidy what is no number of a matrix
    mat[np.abs(mat) < 1e-6] = 0
    mat[3] = np.frombuffer(b.data, ">f4", 3, o + 0x30)
    count, nvert = b.u(o + 0x40), b.u(o + 0x44)
    apos, argb, auv = (b.off(b.u(o + k)) for k in (0x50, 0x58, 0x5C))
    pos = np.frombuffer(b.data, ">i2", nvert * 3, apos).reshape(nvert, 3).astype(np.float32)
    s = Segment(pos, None, None, mat, [], points, faces)
    top = np.zeros(3, int)
    for i in range(count):
        e = o + 0x60 + 0x50 * i
        tex, size, at = b.u(e), b.u(e + 4), b.off(b.u(e + 8))
        if at is None or at + size > b.size:
            break
        t = [gx.triangles(k, x) for k, x in gx.draws(b.data[at:at + size], (2, 2, 2))]
        if t:
            t = np.concatenate(t)
            top = np.maximum(top, t.reshape(-1, 3).max(0) + 1) if len(t) else top
            s.parts.append(Part(names.get(tex, ""), t))
    s.rgb = np.frombuffer(b.data, np.uint8, top[1] * 3, argb).reshape(-1, 3)
    s.uv = np.frombuffer(b.data, ">i2", top[2] * 2, auv).reshape(-1, 2).astype(np.float32)
    return s


def load(data):
    """-> segments of one lap, texture name -> picture"""
    pictures, names, laps, first = {}, {}, [], None
    total, = struct.unpack_from(">I", data, 4)
    for b in blocks(data):
        if b.kind == TEXTURE:
            n, px = texture(b)
            pictures[n] = px
            names[b.base + 0x18] = n            # slots are used again: the last one before a segment counts
        elif b.kind == SEGMENT and len(laps) < total:
            laps.append(segment(b, names))
    return laps, pictures
