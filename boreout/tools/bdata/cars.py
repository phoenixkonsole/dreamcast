"""Cars of the player's disc: memory images of RenderWare objects, each for an address of its own.

Words 0-20 point to texture dictionary, body, wheels and so on; the first one gives the address away.
"""
import struct
from dataclasses import dataclass, field

import numpy as np

from . import gx


FIRST = 0xB0            # where the texture dictionary lies in every one of these files


@dataclass
class Batch:
    material: int
    color: tuple
    texture: int            # offset of the texture, 0: none
    tris: np.ndarray        # t x 3 indices into the arrays of the mesh
    gloss: float = 0        # how much of what is around it mirrors
    kind: int = 0           # 1 paint, 2 trim, 3 what never shines, 4 panes, from 10 on lamps


@dataclass
class Mesh:
    at: int
    pos: np.ndarray
    nrm: np.ndarray
    uv: np.ndarray
    matrix: np.ndarray      # 3 x 3 and place, as rows
    batches: list = field(default_factory=list)


class Image:
    def __init__(self, data):
        self.b = data
        self.base = struct.unpack_from(">I", data)[0] - FIRST

    def u(self, o):
        return struct.unpack_from(">I", self.b, o)[0]

    def p(self, o):
        """the pointer at o as offset, or None"""
        v = self.u(o) - self.base
        return v if 0 < v < len(self.b) else None

    def array(self, start, end, width, kind=">i2"):
        n = (end - start) // (width * 2)
        return np.frombuffer(self.b, kind, n * width, start).reshape(n, width).astype(np.float32)

    def geometry(self, g, matrix):
        """g: offset of a geometry. Its draw data hangs at +0x68"""
        mats, nmat = self.p(g + 0x20), self.u(g + 0x24)
        head, res = self.p(g + 0x60), self.p(g + 0x64)
        if mats is None or head is None or res is None or not 0 < nmat < 256:
            return None
        nvert = self.u(g + 0x14)
        nmesh, = struct.unpack_from(">H", self.b, head + 4)
        apos, anrm, auv = (self.p(res + o) for o in (0x30, 0x34, 0x3C))
        if None in (apos, anrm, auv):
            return None
        rows = lambda o, n, w, d: np.frombuffer(self.b, ">i2", n * w, o).reshape(n, w).astype(np.float32) / d
        m = Mesh(g, rows(apos, nvert, 3, 4096), rows(anrm, nvert, 3, 16384), rows(auv, nvert, 2, 1024), matrix)
        order = [self.p(mats + 4 * i) for i in range(nmat)]
        wide = 1 if self.b[res + 0x1B] == 2 else 2          # bytes of an index: 2 stands for 8 bits, 3 for 16
        for i in range(nmesh):
            size, at, mat = self.u(res + 0x5C + 8 * i), self.p(res + 0x60 + 8 * i), self.p(head + 0x18 + 12 * i)
            if at is None or mat is None:
                continue
            tris = [gx.triangles(k, x)[:, :, 0] for k, x in gx.draws(self.b[at:at + size], (wide,) * 3)]
            m.batches.append(Batch(order.index(mat), tuple(self.b[mat + 4:mat + 8]), self.p(mat) or 0,
                                   np.concatenate(tris) if tris else np.zeros((0, 3), int), struct.unpack_from(">f", self.b, mat + 16)[0], self.u(mat + 28)))
        m.matrix = matrix.copy()                            # x the other way round, as in tracks.py
        for a in (m.pos, m.nrm, m.matrix):
            a[:, 0] *= -1
        m.matrix[0] *= -1
        for b in m.batches:
            b.tris = b.tris[:, ::-1]
        return m

    def atomic(self, a):
        frame, geo = self.p(a + 4), self.p(a + 0x18)
        if frame is None or geo is None:
            return None
        f = struct.unpack_from(">16f", self.b, frame + 0x50)        # the one that counts for the world
        return self.geometry(geo, np.array([f[0:3], f[4:7], f[8:11], f[12:15]], np.float32))

    def texture(self, t):
        """offset of a texture -> (name, picture)"""
        r = self.p(t)
        name = self.b[t + 16:t + 48].split(b"\0")[0].decode("latin-1")
        px = gx.raster(self.b, r, lambda a: a - self.base if 0 < a - self.base < len(self.b) else None)
        return name, gx.GREY if px is None else px


WHEELS = (3, 4, 5, 6, 7)


def load(data):
    """-> image, dictionary slot -> mesh"""
    im = Image(data)
    out = {}
    for slot in (3, 4, 5, 6, 7, 14):
        a = im.p(slot * 4)
        m = a is not None and im.atomic(a)
        if m:
            out[slot] = m
    return im, out


def lamps(im):
    """front and rear lamp: slot 19 has records of place, kind (1 front, 2 rear), colour, size. None: not there"""
    o, found = im.p(19 * 4), {}
    for i in range(40 if o is not None and o + 40 * 32 <= len(im.b) else 0):
        x, y, z = struct.unpack_from(">3f", im.b, o + 32 * i)
        kind = im.u(o + 32 * i + 12)
        if kind in (1, 2) and all(abs(v) < 9 for v in (x, y, z)):
            found.setdefault(kind, (abs(x), y, z))
    return (found[1], found[2]) if len(found) == 2 else None
