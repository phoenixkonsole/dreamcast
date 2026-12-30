"""Tracks of the player's disc: segments with visible geometry, collision in world metres, and textures."""
import struct
from dataclasses import dataclass, field

import numpy as np

from . import gx
from .blocks import OBJECTS, SEGMENT, TEXTURE, blocks

PLACES = 0x9D4      # in a segment: for each kind of object how many stand there, first and last address of their matrices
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
    things: list = field(default_factory=list)  # what stands there: object, matrix, light
    glow: list = field(default_factory=list)    # where a lamp shines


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
    # the disc counts x to the left of who looks along z, we to the right: everything that is read is turned over, corners too
    mat[:, 0] *= -1
    points[:, 0] *= -1
    faces[:, 1:3] = faces[:, 2:0:-1].copy()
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
            t = np.concatenate(t)[:, ::-1]
            top = np.maximum(top, t.reshape(-1, 3).max(0) + 1) if len(t) else top
            s.parts.append(Part(names.get(tex, ""), t))
    s.rgb = np.frombuffer(b.data, np.uint8, top[1] * 3, argb).reshape(-1, 3)
    s.uv = np.frombuffer(b.data, ">i2", top[2] * 2, auv).reshape(-1, 2).astype(np.float32)
    return s


@dataclass
class Object:
    texture: str
    pos: np.ndarray             # metres
    uv: np.ndarray
    tris: np.ndarray            # t x 3 x (position, uv)
    glow: np.ndarray


def _shines(name, pos):
    """the heads of a street lamp: the ends of its arms, or the top of one without. The long arms are those of traffic lights"""
    r = np.hypot(pos[:, 0], pos[:, 2])
    if "lamp" not in name or r.max() > 8:
        return np.zeros((0, 3), np.float32)
    if r.max() < 1:
        return np.array([[0, pos[:, 1].max() * .88, 0]], np.float32)
    k = 0 if np.ptp(pos[:, 0]) > np.ptp(pos[:, 2]) else 2
    ends = [pos[(r > .8 * r.max()) & (pos[:, k] * s > 0)] for s in (1, -1)]
    return np.array([e.mean(0) - [0, .15, 0] for e in ends if len(e)], np.float32)


def objects(b, names, where):
    """lamps, trees and traffic lights: models of the same build as a segment, 256 units a metre, without colours"""
    out = []
    for o in map(b.off, where):
        n, at, size = b.u(o + 0x44), b.off(b.u(o + 0x68)), b.u(o + 0x64)
        pos = np.frombuffer(b.data, ">i2", n * 3, b.off(b.u(o + 0x50))).reshape(n, 3).astype(np.float32) / 256 * np.array([-1, 1, 1], np.float32)
        uv = np.frombuffer(b.data, ">i2", n * 2, b.off(b.u(o + 0x5C))).reshape(n, 2).astype(np.float32)
        wide = (1, 1) if n < 256 else (2, 2)
        t = np.concatenate([gx.triangles(k, x) for k, x in gx.draws(b.data[at:at + size], wide)])[:, ::-1]
        if t.max() >= n:
            raise ValueError("not an object")
        name = names.get(b.u(o + 0x60), "")
        out.append(Object(name, pos, uv, t, _shines(name, pos)))
    return out


def _stand(b, s, models):
    """the objects of a segment, each in the light that falls on the ground next to it"""
    ground = (s.pos @ s.matrix[:3]) / UNIT + s.matrix[3]
    lit = np.concatenate([p.tris.reshape(-1, 3)[:, :2] for p in s.parts])
    lit = lit[np.unique(lit[:, 0], return_index=True)[1]]
    for i, m in enumerate(models):
        count, a = b.u(PLACES + 12 * i), b.off(b.u(PLACES + 12 * i + 4))
        if not count:
            continue
        if a is None or a + 64 * count > b.size:
            raise ValueError("not a place")
        for k in range(count):
            t = np.frombuffer(b.data, ">f4", 16, a + 64 * k).reshape(4, 4)[:, :3].astype(np.float32)
            t[:, 0] *= -1
            t[0] *= -1
            near = np.argsort(((ground[lit[:, 0]] - t[3] - [0, 2, 0]) ** 2).sum(1))[:8]
            s.things.append((m, t, s.rgb[lit[near, 1]].mean(0)))
            s.glow += (m.glow @ t[:3] + t[3]).tolist()


def load(data):
    """-> segments of one lap, texture name -> picture"""
    pictures, names, laps, things, models = {}, {}, [], None, []
    total, count = struct.unpack_from(">2I", data, 4)
    for b in blocks(data):
        if b.kind == TEXTURE:
            n, px = texture(b)
            pictures[n] = px
            names[b.base + 0x18] = n            # slots are used again: the last one before a segment counts
        elif b.kind == OBJECTS:
            things = b                          # comes before its pictures
        elif b.kind == SEGMENT and len(laps) < total:
            if things and not models:
                models = objects(things, names, struct.unpack_from(f">{count}I", data, 12))
            laps.append(segment(b, names))
            _stand(b, laps[-1], models)
    return laps, pictures
