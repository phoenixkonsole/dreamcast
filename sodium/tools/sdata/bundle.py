"""The files are chunks in chunks: number, length, contents; numbers with the highest bit hold more of them.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import struct

import numpy as np

SOLIDS, SOLID, HEAD, NAMES, MESH = 0x80134000, 0x80134010, 0x134011, 0x134012, 0x80134100
MESH_HEAD, CORNERS, GROUPS, INDEX = 0x134900, 0x134B01, 0x134B02, 0x134B03
PICTURES = 0xB3300000
SECTION, SECTION_HEAD, SECTION_KINDS, SECTION_PLACES = 0x80034100, 0x34101, 0x34102, 0x34103


class FormatError(ValueError):
    pass


def unpack(b: bytes) -> bytes:
    """JDLZ: copies of what was already there, two kinds of them, each chosen by a bit"""
    if b[:4] != b"JDLZ":
        return b
    size, = struct.unpack_from("<I", b, 8)
    if size > 200 << 20:
        raise FormatError("a packed file is too large")
    out, at, f, g, end = bytearray(), 16, 1, 1, len(b)
    try:
        while at < end and len(out) < size:
            if f == 1:
                f = b[at] | 256
                at += 1
            if g == 1:
                g = b[at] | 256
                at += 1
            if f & 1:
                x, y = b[at], b[at + 1]
                at += 2
                if g & 1:
                    n, back = (y | (x & 0xF0) << 4) + 3, (x & 15) + 1
                else:
                    n, back = (x & 31) + 3, (y | (x & 0xE0) << 3) + 17
                g >>= 1
                if back > len(out):
                    raise FormatError("a packed file is damaged")
                s = out[-back:]
                out += (s * (n // back + 1))[:n]
            else:
                out.append(b[at])
                at += 1
            f >>= 1
    except IndexError:
        raise FormatError("a packed file is cut off") from None
    if len(out) < size:
        raise FormatError("a packed file is cut off")
    return bytes(out[:size])


def chunks(b, at=0, end=None):
    """(number, start, length) of what is directly there"""
    end = len(b) if end is None else end
    while at + 8 <= end:
        i, n = struct.unpack_from("<II", b, at)
        if at + 8 + n > end:
            return
        yield i, at + 8, n
        at += 8 + n


def find(b, number, at=0, end=None):
    """all with this number, however deep"""
    for i, p, n in chunks(b, at, end):
        if i == number:
            yield p, n
        elif i & 0x80000000:
            yield from find(b, number, p, p + n)


def body(b, at, n):
    """without the filler in front of what has to lie on whole addresses"""
    while n >= 4 and b[at:at + 4] == b"\x11\x11\x11\x11":
        at, n = at + 4, n - 4
    return at, n


# ------------------------------------------------------------- shapes
GROUP = np.dtype([("low", "<f4", 3), ("n", "<u4"), ("high", "<f4", 3), ("pic", "u1"), ("how", "u1"), ("x", "u1", 2), ("y", "<u4", 5), ("at", "<u4"), ("flags", "<u4")])


def key_of(name):
    h = 0xFFFFFFFF
    for c in name.upper():
        h = (h * 33 + ord(c)) & 0xFFFFFFFF
    return h


class Solid:
    __slots__ = ("name", "key", "pics", "v", "n", "col", "uv", "tris", "tex", "how", "low", "high")


def solid(b, at, n) -> Solid | None:
    s, raw, groups, index, mesh = Solid(), None, None, None, None
    s.pics = np.zeros(0, "<u4")
    for i, p, k in chunks(b, at, at + n):
        if i == HEAD:
            p, k = body(b, p, k)
            s.key, = struct.unpack_from("<I", b, p + 16)
            s.low, s.high = (np.frombuffer(b, "<f4", 3, p + o) for o in (32, 48))
            s.name = b[p + 148:p + k].split(b"\0")[0].decode("latin1")
            if len(s.name) == 27 and key_of(s.name) != s.key:           # no longer names in the file, but the key is that of the whole one
                s.name += next((c for c in "ABCDZ" if key_of(s.name + c) == s.key), "")
        elif i == NAMES:
            s.pics = np.frombuffer(b, "<u4", k // 8 * 2, p)[::2]
        elif i == MESH:
            for j, q, m in chunks(b, p, p + k):
                q, m = body(b, q, m)
                if j == MESH_HEAD:
                    mesh = struct.unpack_from("<16I", b, q)
                elif j == CORNERS:
                    raw = q, m
                elif j == GROUPS:
                    groups = np.frombuffer(b, GROUP, m // 60, q)
                elif j == INDEX:
                    index = np.frombuffer(b, "<u2", m // 2, q)
    if mesh is None or raw is None or groups is None or index is None or not mesh[13]:
        return None
    nv = mesh[13]
    wide = raw[1] // nv
    if wide not in (24, 36, 60):
        return None
    f = np.frombuffer(b, "<f4", nv * wide // 4, raw[0]).reshape(nv, -1)
    c = np.frombuffer(b, "u1", nv * wide, raw[0]).reshape(nv, -1)
    lit = wide >= 36
    s.v, s.n = f[:, :3], f[:, 3:6] if lit else None
    s.col, s.uv = c[:, 24:28][:, [2, 1, 0, 3]] if lit else c[:, 12:16][:, [2, 1, 0, 3]], f[:, 7:9] if lit else f[:, 4:6]
    tris, tex, how = [], [], []
    for g in groups:
        t = index[g["at"]:g["at"] + g["n"] // 3 * 3].reshape(-1, 3)
        tris.append(t)
        tex.append(np.full(len(t), g["pic"]))
        how.append(np.full(len(t), g["how"]))
    s.tris, s.tex, s.how = (np.concatenate(x) if x else np.zeros((0, 3), int) for x in (tris, tex, how))
    ok = (s.tris < nv).all(1) & (s.tex < max(1, len(s.pics)))
    s.tris, s.tex, s.how = s.tris[ok].astype(int), s.tex[ok].astype(int), s.how[ok].astype(int)
    return s if len(s.tris) else None


def solids(b):
    for p, n in find(b, SOLID):
        s = solid(b, p, n)
        if s:
            yield s


# ----------------------------------------------------------- pictures
class Picture:
    """use: 0 its alpha means nothing, 1 holes, 2 more or less; mix: 0 covers, 1 lets through by its alpha, 2 adds light. A road has use 2 and
    mix 0: there the alpha tells how much it shines"""
    __slots__ = ("name", "key", "w", "h", "kind", "data", "palette", "use", "mix", "packed", "where")

    def rgba(self):
        self.open()
        return decode(self)

    def cut(self, b, at):
        data, palette, size, psize = self.where
        self.data = bytes(b[at + data:at + data + size])
        self.palette = bytes(b[at + palette:at + palette + psize]) if psize else None

    def open(self):
        if self.packed:
            b, self.packed = unpack(self.packed), None
            data, palette, size, psize = self.where
            self.where = (0, len(b) - psize if palette > data else 0, size, psize) if palette >= data or not psize else (psize, 0, size, psize)
            self.cut(b, 0)
        return self


def pictures(b, at=0, end=None):
    """all of a file; they are opened only when somebody asks"""
    for p, n in find(b, PICTURES, at, end):
        info = kinds = data = packed = None
        for i, q, k in chunks(b, p, p + n):
            for j, o, m in chunks(b, q, q + k) if i in (0xB3310000, 0xB3320000) else ():
                if j == 0x33310004:
                    info = o, m
                elif j == 0x33310005:
                    kinds = o, m
                elif j == 0x33310003:
                    packed = o, m
                elif j == 0x33320002:
                    data = body(b, o, m)
        alone = {}
        if packed:                              # each picture packed by itself: key, where from the start of the chunk, size
            for o in range(packed[0], packed[0] + packed[1] // 20 * 20, 20):
                key, off, size = struct.unpack_from("<3I", b, o)
                if b[p - 8 + off:p - 4 + off] == b"JDLZ":
                    alone[key] = b[p - 8 + off:p - 8 + off + size]
        for k in range(min(info[1] // 124, kinds[1] // 32) if info and kinds and (data or alone) else 0):
            r = Picture()
            e = info[0] + 124 * k
            r.packed = alone.get(struct.unpack_from("<I", b, e + 36)[0])
            _describe(r, b, e, kinds[0] + 32 * k)
            if r.packed is None:
                r.cut(b, data[0])
            yield r


def _describe(r, b, e, kind):
    r.name = b[e + 12:e + 36].split(b"\0")[0].decode("latin1")
    w = struct.unpack_from("<9I", b, e + 36)
    r.key, r.w, r.h, r.kind = w[0], w[8] & 0xFFFF, w[8] >> 16, b[kind + 20:kind + 24]
    r.use, r.mix = b[e + 85], b[e + 86]
    r.where = w[3:7]


def _565(c):
    c = c.astype(np.int32)
    return np.stack(((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31), -1)


def decode(p: Picture) -> np.ndarray:
    """the largest of its sizes as RGBA"""
    w, h = p.w, p.h
    if not w or not h or w > 2048 or h > 2048:
        raise FormatError("a picture has an odd size")
    if p.kind in (b"DXT1", b"DXT3", b"DXT5"):
        bw, bh, wide = max(1, (w + 3) // 4), max(1, (h + 3) // 4), 8 if p.kind == b"DXT1" else 16
        raw = np.frombuffer(p.data[:bw * bh * wide].ljust(bw * bh * wide, b"\0"), "u1").reshape(-1, wide)
        c = raw[:, wide - 8:]
        a, z = (c[:, k].astype(np.uint16) | c[:, k + 1].astype(np.uint16) << 8 for k in (0, 2))
        A, Z = _565(a), _565(z)
        four = (a > z)[:, None] | (wide == 16)
        table = np.stack((A, Z, np.where(four, (2 * A + Z) // 3, (A + Z) // 2), np.where(four, (A + 2 * Z) // 3, 0)), 1)
        bits = c[:, 4:8, None] >> np.array([0, 2, 4, 6]) & 3                    # block, row, column
        n = np.arange(len(c))[:, None, None]
        out = np.full((len(c), 4, 4, 4), 255, np.uint8)
        out[..., :3] = table[n, bits]
        if wide == 8:
            out[..., 3] = np.where((bits == 3) & ~four[:, :, None], 0, 255)
        elif p.kind == b"DXT3":
            x = raw[:, :8]
            out[..., 3] = np.stack((x & 15, x >> 4), 2).reshape(-1, 4, 4) * 17
        else:
            x, y = raw[:, 0].astype(int), raw[:, 1].astype(int)
            t = np.where((x > y)[:, None], np.stack([x, y] + [((7 - k) * x + k * y) // 7 for k in range(1, 7)], 1),
                         np.stack([x, y] + [((5 - k) * x + k * y) // 5 for k in range(1, 5)] + [x * 0, x * 0 + 255], 1))
            v = np.zeros(len(raw), np.uint64)
            for k in range(6):
                v |= raw[:, 2 + k].astype(np.uint64) << np.uint64(8 * k)
            i = (v[:, None] >> (np.arange(16, dtype=np.uint64) * np.uint64(3)) & np.uint64(7)).astype(int)
            out[..., 3] = t[np.arange(len(raw))[:, None], i].reshape(-1, 4, 4)
        return out.reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)[:h, :w]
    if p.kind == b"\x29\0\0\0" and p.palette:
        t = np.frombuffer(p.palette[:1024].ljust(1024, b"\0"), "u1").reshape(256, 4)[:, [2, 1, 0, 3]]
        return t[np.frombuffer(p.data[:w * h].ljust(w * h, b"\0"), "u1")].reshape(h, w, 4)
    if p.kind == b"\x15\0\0\0":
        return np.frombuffer(p.data[:w * h * 4].ljust(w * h * 4, b"\0"), "u1").reshape(h, w, 4)[..., [2, 1, 0, 3]]
    raise FormatError(f"pictures of kind {p.kind!r} are not known")
