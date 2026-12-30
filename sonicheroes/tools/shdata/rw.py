"""RenderWare files: pictures (.txd), pieces of a level (.bsp), models (.dff). (c) 2026 Pascal Papara, GPL v3.

A file is made of chunks: u32 kind, u32 bytes, u32 version; many begin with a chunk STRUCT that holds their numbers."""
import struct

import numpy as np

STRUCT, STRING, TEXTURE, MATERIAL, MATERIALS, ATOMIC_PART, PLANE, WORLD, FRAMES, GEOMETRY, CLUMP, ATOMIC, NATIVE, DICTIONARY, GEOMETRIES = (
    1, 2, 6, 7, 8, 9, 10, 11, 14, 15, 16, 20, 21, 22, 26)


def number(v):
    """0x35000 for 3.5"""
    return ((v >> 14 & 0x3ff00) + 0x30000) | (v >> 16 & 0x3f) if v & 0xffff0000 else v << 8


def chunks(data, at=0, end=None):
    """[(kind, from, to, version)]"""
    end, out = len(data) if end is None else end, []
    while at + 12 <= end:
        kind, size, version = struct.unpack_from("<3I", data, at)
        if not kind and not size:
            break                                       # padding
        if at + 12 + size > end:
            raise ValueError("a RenderWare file is cut off")
        out.append((kind, at + 12, at + 12 + size, number(version)))
        at += 12 + size
    return out


def first(data, kind, at=0, end=None):
    for c in chunks(data, at, end):
        if c[0] == kind:
            return c
    raise ValueError(f"a RenderWare file has no part {kind:#x}")


def _name(data, at, end):
    return data[at:end].split(b"\0", 1)[0].decode("ascii", "replace").lower()


class Picture:
    def __init__(self, name, pixels, wrap, alpha):
        self.name, self.pixels, self.wrap, self.alpha = name, pixels, wrap, alpha     # rows of red, green, blue, alpha


def _dxt(data, w, h, kind):
    bw, bh = max(1, (w + 3) // 4), max(1, (h + 3) // 4)
    size = 8 if kind == 1 else 16
    a = np.frombuffer(data, "u1", bw * bh * size).reshape(-1, size)
    c = a[:, -8:].astype(np.uint32)
    ends = [c[:, k] | c[:, k + 1] << 8 for k in (0, 2)]
    p = np.zeros((len(a), 4, 4), int)
    p[..., 3] = 255
    for k, v in enumerate(ends):
        p[:, k, :3] = np.stack(((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31), 1)
    four = ((ends[0] > ends[1]) | (kind != 1))[:, None]
    p[:, 2, :3] = np.where(four, (2 * p[:, 0, :3] + p[:, 1, :3]) // 3, (p[:, 0, :3] + p[:, 1, :3]) // 2)
    p[:, 3, :3] = np.where(four, (p[:, 0, :3] + 2 * p[:, 1, :3]) // 3, 0)
    p[:, 3, 3] = np.where(four[:, 0], 255, 0)
    bits = c[:, 4] | c[:, 5] << 8 | c[:, 6] << 16 | c[:, 7] << 24
    out = p[np.arange(len(a))[:, None], bits[:, None] >> 2 * np.arange(16, dtype=np.uint32) & 3].reshape(bh, bw, 4, 4, 4)
    if kind == 3:
        out[..., 3] = np.stack((a[:, :8] & 15, a[:, :8] >> 4), 2).reshape(bh, bw, 4, 4) * 17
    elif kind == 5:
        raise ValueError("a picture with DXT5")
    return out.transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)[:h, :w].astype("u1")


def _native(data, at, end):
    s = first(data, STRUCT, at, end)
    platform, flags = struct.unpack_from("<2I", data, s[1])
    if platform not in (8, 9):
        raise ValueError("a picture is not for the PC")
    name = _name(data, s[1] + 8, s[1] + 40)
    form, alpha, w, h, depth, _, _, packed = struct.unpack_from("<2I2H4B", data, s[1] + 72)
    at, wrap, colours = s[1] + 88, flags >> 8 & 255, None
    if platform == 9:                                   # here the second word is the format itself
        packed = {b"DXT1": 1, b"DXT3": 3}.get(struct.pack("<I", alpha), 0)
        alpha = alpha == 21 or packed == 3
    if form & 0x6000:
        n = 256 if form & 0x2000 else 32 if depth == 4 else 16
        colours = np.frombuffer(data, "u1", 4 * n, at).reshape(n, 4)
        at += 4 * n
    size, = struct.unpack_from("<I", data, at)
    d = data[at + 4:at + 4 + size]
    if at + 4 + size > s[2] or not w or not h:
        raise ValueError("a picture is cut off")
    if packed:
        p = _dxt(d, w, h, packed)
    elif colours is not None:
        p = colours[np.frombuffer(d, "u1", w * h).reshape(h, w) & (len(colours) - 1)]
    elif depth == 32:
        p = np.frombuffer(d, "u1", 4 * w * h).reshape(h, w, 4)[..., [2, 1, 0, 3]]
    elif depth == 16:
        v, kind = np.frombuffer(d, "<u2", w * h).reshape(h, w).astype(int), form & 0xf00
        if kind == 0x200:
            c = (v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31, v * 0 + 255
        elif kind == 0x300:
            c = (v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17, (v >> 12) * 17
        elif kind in (0x100, 0xa00):
            c = (v >> 10 & 31) * 255 // 31, (v >> 5 & 31) * 255 // 31, (v & 31) * 255 // 31, (v >> 15) * 255 if kind == 0x100 else v * 0 + 255
        else:
            raise ValueError(f"unknown picture format {form:#x}")
        p = np.stack(c, 2).astype("u1")
    else:
        raise ValueError(f"unknown picture format {form:#x}")
    p = p.copy()
    if form & 0xf00 == 0x600 or not alpha:              # no transparency is meant
        p[..., 3] = 255
    return Picture(name, p, wrap, bool(alpha))


def pictures(data):
    """name: Picture"""
    d = first(data, DICTIONARY)
    out = [_native(data, a, b) for k, a, b, _ in chunks(data, d[1], d[2]) if k == NATIVE]
    return {p.name: p for p in out}


class Material:
    def __init__(self, colour, name, wrap):
        self.colour, self.name, self.wrap = colour, name, wrap      # name None: without a picture


def _materials(data, at, end):
    parts = chunks(data, at, end)
    count, = struct.unpack_from("<I", data, parts[0][1])
    same, own, out = struct.unpack_from(f"<{count}i", data, parts[0][1] + 4), [p for p in parts if p[0] == MATERIAL], []
    own = iter(own)
    for s in same:
        if s >= 0:
            out.append(out[s])
            continue
        m = next(own)
        inner = chunks(data, m[1], m[2])
        _, r, g, b, a, _, textured = struct.unpack_from("<I4B2I", data, inner[0][1])
        name, wrap = None, 0x11
        for k, x, y, _ in inner:
            if textured and k == TEXTURE:
                t = chunks(data, x, y)
                wrap = data[t[0][1] + 1]
                name = _name(data, t[1][1], t[1][2]) or None
        out.append(Material((r, g, b, a), name, wrap))
    return out


class Mesh:
    """pos, normal (or None), colour (0 to 255, or None), uv (or None), tris, which (material of each triangle), materials, frame; bones: names of
    which four and how much, or None"""
    def __init__(self, pos, normal, colour, uv, tris, which, materials, frame=0):
        self.pos, self.normal, self.colour, self.uv, self.tris, self.which, self.materials, self.frame = pos, normal, colour, uv, tris, which, materials, frame
        if len(tris) and (tris.max() >= len(pos) or which.max() >= len(materials)):
            raise ValueError("a model points to corners it does not have")


def _sets(form):
    n = form >> 16 & 255
    return n or (2 if form & 0x80 else 1 if form & 4 else 0)


def level(data):
    """the meshes of a .bsp"""
    w = first(data, WORLD)
    parts = chunks(data, w[1], w[2])
    form, = struct.unpack_from("<I", data, parts[0][1] + 36)
    materials, out = _materials(data, *next(p for p in parts if p[0] == MATERIALS)[1:3]), []

    def go(at, end):
        for kind, a, b, _ in chunks(data, at, end):
            if kind == PLANE:
                go(a, b)
            elif kind == ATOMIC_PART:
                s = first(data, STRUCT, a, b)
                base, nt, nv = struct.unpack_from("<3I", data, s[1])
                p = s[1] + 44
                pos = np.frombuffer(data, "<f4", 3 * nv, p).reshape(-1, 3)
                p += 12 * nv
                normal = colour = uv = None
                if form & 0x10:
                    normal = np.frombuffer(data, "i1", 4 * nv, p).reshape(-1, 4)[:, :3] / 127.
                    p += 4 * nv
                if form & 8:
                    colour = np.frombuffer(data, "u1", 4 * nv, p).reshape(-1, 4)
                    p += 4 * nv
                if _sets(form):
                    uv = np.frombuffer(data, "<f4", 2 * nv, p).reshape(-1, 2)
                    p += 8 * nv * _sets(form)
                t = np.frombuffer(data, "<u2", 4 * nt, p).reshape(-1, 4).astype(int)
                if p + 8 * nt > s[2]:
                    raise ValueError("a piece of the level is cut off")
                if nt:
                    out.append(Mesh(pos, normal, colour, uv, t[:, 1:], t[:, 0] + base, materials))      # the material comes first here
    go(parts[0][2], w[2])
    return out


class Model:
    def __init__(self, parents, places, meshes):
        self.parents, self.places, self.meshes = parents, places, meshes        # places: 4 x 4, in the frame above, a row is a direction

    def whole(self):
        """where each frame is in the model"""
        out = []
        for p, m in zip(self.parents, self.places):
            out.append(m @ out[p] if p >= 0 else m)
        return out


def _geometry(data, at, end, version):
    parts = chunks(data, at, end)
    s = parts[0]
    form, nt, nv, nm = struct.unpack_from("<4I", data, s[1])
    p = s[1] + 16 + (12 if version < 0x34000 else 0)
    if form >> 24 & 1:
        raise ValueError("a model for another console")
    colour = uv = normal = None
    if form & 8:
        colour = np.frombuffer(data, "u1", 4 * nv, p).reshape(-1, 4)
        p += 4 * nv
    if _sets(form):
        uv = np.frombuffer(data, "<f4", 2 * nv, p).reshape(-1, 2)
        p += 8 * nv * _sets(form)
    t = np.frombuffer(data, "<u2", 4 * nt, p).reshape(-1, 4).astype(int)       # second, first, material, third
    p += 8 * nt
    if nm != 1:
        raise ValueError("a model that changes its shape")
    has, more = struct.unpack_from("<2I", data, p + 16)
    p += 24
    if not has:
        raise ValueError("a model without corners")
    pos = np.frombuffer(data, "<f4", 3 * nv, p).reshape(-1, 3)
    p += 12 * nv
    if more:
        normal = np.frombuffer(data, "<f4", 3 * nv, p).reshape(-1, 3)
        p += 12 * nv
    if p > s[2]:
        raise ValueError("a model is cut off")
    materials = _materials(data, *next(c for c in parts if c[0] == MATERIALS)[1:3])
    return Mesh(pos, normal, colour, uv, t[:, [1, 0, 3]], t[:, 2], materials)


def model(data):
    c = first(data, CLUMP)
    parts = chunks(data, c[1], c[2])
    f = first(data, FRAMES, c[1], c[2])
    s = first(data, STRUCT, f[1], f[2])
    n, = struct.unpack_from("<I", data, s[1])
    parents, places = [], []
    for i in range(n):
        v = struct.unpack_from("<12f2i", data, s[1] + 4 + 56 * i)
        m = np.eye(4)
        m[:4, :3] = np.array(v[:12]).reshape(4, 3)
        if v[12] >= i:
            raise ValueError("a model is put together wrongly")
        parents.append(v[12])
        places.append(m)
    g = first(data, GEOMETRIES, c[1], c[2])
    shapes, meshes = [_geometry(data, a, b, v) for k, a, b, v in chunks(data, g[1], g[2]) if k == GEOMETRY], []
    for k, a, b, _ in parts:
        if k == ATOMIC:
            s = first(data, STRUCT, a, b)
            frame, shape = struct.unpack_from("<2I", data, s[1])
            m = shapes[shape]
            meshes.append(Mesh(m.pos, m.normal, m.colour, m.uv, m.tris, m.which, m.materials, frame))
    return Model(parents, places, meshes)
