"""Models of the Serious Engine (.mdl), made smaller for 16 MB of memory:

* the finest levels of detail go while they have more triangles than wanted,
* vertices no remaining level uses go from all animation frames,
* frames no animation shows go, and of long animations every second frame
  (the engine blends between frames, the duration stays),
* 16-bit coordinates become 8-bit where many frames share them.

Old model versions stay as they are."""
from __future__ import annotations

import struct
from functools import lru_cache

import numpy as np

from .normals import NORMALS

COMPRESSED_16 = 1 << 4
MIPS = 32


class Reader:
    def __init__(self, data: bytes):
        self.d, self.p = data, 0

    def take(self, n: int) -> bytes:
        b = self.d[self.p:self.p + n]
        if len(b) != n:
            raise ValueError("file too short")
        self.p += n
        return b

    def id(self, *wanted: bytes) -> bytes:
        c = self.take(4)
        if wanted and c not in wanted:
            raise ValueError(f"expected {wanted}, found {c!r} at {self.p}")
        return c

    def i(self) -> int:
        return struct.unpack("<i", self.take(4))[0]

    def chunk(self, name: bytes) -> bytes:
        self.id(name)
        return self.take(self.i())

    def string(self) -> bytes:
        n = self.i()
        return struct.pack("<i", n) + self.take(n)

    def peek(self) -> bytes:
        return self.d[self.p:self.p + 4]


def _i(*v: int) -> bytes:
    return struct.pack(f"<{len(v)}i", *v)


def _chunk(name: bytes, data: bytes) -> bytes:
    return name + _i(len(data)) + data


class Mip:
    def __init__(self, r: Reader, colors: bool):
        r.id(b"IPOL"), r.i()
        self.polygons = []
        for _ in range(r.i()):
            kind = r.id(b"MDPL", b"MDP2")
            if kind == b"MDPL":
                r.id(b"IMPV"), r.i()
            n = r.i()
            v = np.frombuffer(r.take(8 * n), "<i4").reshape(n, 2).copy()
            tail = r.take(12)
            if kind == b"MDPL":
                r.take(8)
            self.polygons.append((v, tail))
        n = r.i()
        kind = r.id(b"TXV2", b"TXVT")
        r.i()
        size = 52 if kind == b"TXV2" else 28
        self.texture = np.zeros((n, 13), "<i4")
        self.texture[:, :size // 4] = np.frombuffer(r.take(n * size), "<i4").reshape(n, size // 4)
        self.surfaces = []
        for _ in range(r.i()):
            head = r.string() + r.take(28) + r.take(12)
            polygons = r.take(4 * r.i())
            vertices = r.take(4 * r.i())
            tail = r.take(4) + (r.take(24) if colors else b"")
            self.surfaces.append((head, polygons, vertices, tail))
        self.colors = colors
        self.flags = r.take(4)
        self.patches = []
        for _ in range(r.i()):
            n = r.i()
            self.patches.append(r.chunk(b"OCPL") if n else b"")

    @property
    def triangles(self) -> int:
        return sum(len(v) - 2 for v, _ in self.polygons)

    def used(self) -> np.ndarray:
        return np.unique(np.concatenate([v[:, 0] for v, _ in self.polygons] + [self.texture[:, 6]]))

    def write(self, renumber: np.ndarray) -> bytes:
        out = [b"IPOL", _i(4, len(self.polygons))]
        for v, tail in self.polygons:
            v = v.copy()
            v[:, 0] = renumber[v[:, 0]]
            out += [b"MDP2", _i(len(v)), v.astype("<i4").tobytes(), tail]
        t = self.texture.copy()
        t[:, 6] = renumber[t[:, 6]]
        out += [_i(len(t)), b"TXV2", _i(len(t) * 52), t.tobytes(), _i(len(self.surfaces))]
        for head, polygons, vertices, tail in self.surfaces:
            out += [head, _i(len(polygons) // 4), polygons, _i(len(vertices) // 4), vertices, tail]
        out += [self.flags, _i(len(self.patches))]
        for p in self.patches:
            out.append(_i(len(p) // 4) + (_chunk(b"OCPL", p) if p else b""))
        return b"".join(out)


def convert(data: bytes, triangles: int = 400, step: int = 2, fine: bool = False) -> bytes:
    """fine: keeps 16-bit coordinates and all frames (weapons in the hand)."""
    r = Reader(data)
    r.id(b"MDAT")
    version = r.id()
    if version not in (b"V008", b"V009", b"V010"):
        return data
    colors = version == b"V010"
    flags = struct.unpack("<I", r.take(4))[0]
    ctv = struct.unpack("<i", r.chunk(b"IVTX"))[0]
    ctf = struct.unpack("<i", r.chunk(b"IFRM"))[0]
    wide = bool(flags & COMPRESSED_16)
    if wide:
        if r.peek() != b"AV17":
            return data
        frames = np.frombuffer(r.chunk(b"AV17"), "<u2").reshape(ctf, ctv, 4)
    else:
        frames = np.frombuffer(r.chunk(b"AFVX"), "u1").reshape(ctf, ctv, 4)
    boxes = np.frombuffer(r.chunk(b"AFIN"), "<f4").reshape(ctf, 6)
    main = np.frombuffer(r.chunk(b"AMMV"), "<f4").reshape(ctv, 3)
    mask = np.frombuffer(r.chunk(b"AVMK"), "<u4").copy()
    ctm = struct.unpack("<i", r.chunk(b"IMIP"))[0]
    factors = np.frombuffer(r.chunk(b"FMIP"), "<f4").copy()
    mips = [Mip(r, colors) for _ in range(ctm)]

    start = r.p
    if r.id(b"PTC2", b"STMK") == b"STMK":
        return data
    for _ in range(32):
        r.string()
        if r.peek() == b"DFNM":
            r.take(4)
        r.string()
        r.take(12)
    patches = data[start:r.p]
    size = r.take(24)                       # STXW, STXH
    quality = r.take(4)
    stretch = np.frombuffer(r.take(12), "<f4").copy()
    center = r.take(12)
    start = r.p
    for _ in range(r.i()):                  # collision boxes
        r.take(24)
        r.string()
    if r.peek() == b"COLI":
        r.take(8)
    collision = data[start:r.p]
    attached = [(np.frombuffer(r.take(12), "<i4").copy(), r.take(24)) for _ in range(r.i())]
    start = r.p
    r.id(b"ICLN"), r.i()
    for _ in range(r.i()):
        r.i()
        r.string()
    names = data[start:r.p]
    r.id(b"ADAT")
    animations = []
    for _ in range(r.i()):
        name = r.take(32)
        seconds, n = struct.unpack("<fi", r.take(8))
        animations.append((name, seconds, np.frombuffer(r.take(4 * n), "<i4")))
    rest = data[r.p:]

    # levels of detail
    drop = 0
    while drop < ctm - 1 and mips[drop].triangles > triangles and mips[drop + 1].triangles >= min(60, triangles // 4):
        drop += 1
    mips = mips[drop:]
    factors[:32 - drop] = factors[drop:].copy()
    mask >>= drop
    # vertices: those of the attached models stay as well
    keep = np.unique(np.concatenate([m.used() for m in mips] + [np.clip(a, 0, ctv - 1) for a, _ in attached] or [[0]])).astype(int)
    renumber = np.zeros(ctv, "<i4")
    renumber[keep] = np.arange(len(keep))

    # frames
    if step > 1 and not fine:
        shorter = []
        for name, seconds, f in animations:
            if len(f) >= 8:
                g = f[::step]
                seconds, f = seconds * len(f) / len(g), g
            shorter.append((name, seconds, f))
        animations = shorter
    shown = np.unique(np.concatenate([np.clip(f, 0, ctf - 1) for _, _, f in animations] or [np.arange(ctf)])).astype(int)
    if not len(shown):
        shown = np.arange(ctf)
    new = np.zeros(ctf, "<i4")
    new[shown] = np.arange(len(shown))
    f = frames[shown][:, keep]
    if wide and not fine and len(shown) > 12:
        p = f[:, :, :3].astype("<i2") >> 8
        n = _table()[f[:, :, 3] & 0xFF, f[:, :, 3] >> 8]
        f = np.zeros(f.shape, "u1")
        f[:, :, :3] = p.astype("i1").view("u1")
        f[:, :, 3] = n
        stretch *= 256
        flags &= ~COMPRESSED_16
        wide = False

    out = [b"MDAT", version, struct.pack("<I", flags), _chunk(b"IVTX", _i(len(keep))), _chunk(b"IFRM", _i(len(shown))),
           _chunk(b"AV17" if wide else b"AFVX", f.tobytes()), _chunk(b"AFIN", boxes[shown].tobytes()),
           _chunk(b"AMMV", main[keep].tobytes()), _chunk(b"AVMK", mask[keep].tobytes()), _chunk(b"IMIP", _i(len(mips))),
           _chunk(b"FMIP", factors.tobytes())]
    out += [m.write(renumber) for m in mips]
    out += [patches, size, quality, stretch.tobytes(), center, collision, _i(len(attached))]
    for a, place in attached:
        out += [renumber[np.clip(a, 0, ctv - 1)].tobytes(), place]
    out += [names, b"ADAT", _i(len(animations))]
    for name, seconds, i in animations:
        out += [name, struct.pack("<fi", seconds, len(i)), new[np.clip(i, 0, ctf - 1)].tobytes()]
    out.append(rest)
    return b"".join(out)


@lru_cache(1)
def _table() -> np.ndarray:
    """nearest of the 256 directions for a compressed heading and pitch"""
    h, p = np.meshgrid(np.arange(256) / 255 * 360 - 180, np.arange(256) / 255 * 180 - 90, indexing="ij")
    h, p = np.radians(h), np.radians(p)
    v = np.stack([-np.sin(h) * np.cos(p), np.sin(p), -np.cos(h) * np.cos(p)], -1)
    return (v.reshape(-1, 3) @ np.array(NORMALS, np.float32).T).argmax(1).astype("u1").reshape(256, 256)
