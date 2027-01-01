"""Reads textures, models, skeletons, movements, sounds and levels from the packages of a game with the Unreal Engine 4.

Written from what the files themselves show and checked against them: numbers of points, triangles, bones and bytes have to
agree in several places, otherwise the thing is refused with a reason. Tested with 4.12 and single files of later versions. (c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import os
import re
import struct
import sys
from dataclasses import dataclass, field

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "..", "scan"), os.path.join(HERE, "..", "vm")]
from blueprint import Class, Loader  # noqa: E402,F401
from pak import PakError, Reader  # noqa: E402
from values import Obj, Struct  # noqa: E402

TEXTURES = ("Texture2D", "LightMapTexture2D", "ShadowMapTexture2D")


class Asset:
    """One object of a package: its values, and a reader at what follows them."""

    def __init__(self, loader: Loader, path: str, name: str | None = None, kind=None):
        self.loader, self.path = loader, path
        self.loaded = loader.load(path)
        p = self.loaded.package
        found = [i for i, e in enumerate(p.exports, 1) if (name is None or e.name == name) and (kind is None or self.loaded.kind(i) in kind)]
        if not found:
            raise PakError(f"{path}: has no {name or kind}")
        self.index, self.name = found[0], p.exports[found[0] - 1].name
        self.kind = self.loaded.kind(self.index)
        self.body = self.loaded.body(self.index)
        self.values = self.loaded.tagged(self.body)
        if self.loaded.end is None:
            raise PakError(f"{path}: values in the short form without names, not supported")
        self.r = Reader(self.body, self.loaded.end)
        if self.r.get("i"):                     # an id of its own
            self.r.take(16)

    def path_of(self, index: int) -> str | None:
        """The package of an object that is referred to."""
        p = self.loaded.package
        if index > 0:
            return self.path
        while index < 0:
            imp = p.imports[-index - 1]
            if not imp.outer:
                return self.loader.find(imp.name)
            index = imp.outer
        return None

    def bulk(self, want=True) -> bytes:
        """Large data: here, at the end of the file or in a file beside it. want: whether it is needed when it is not here"""
        r = self.r
        flags, count, size, offset = r.get("Iiiq")
        if flags & 0x1000000 or count < 0 or size < 0:
            raise PakError(f"{self.path}: large data in an unknown form")
        if flags & 0x20:                        # not there
            return b""
        if flags & 0x40 or not flags & 0xD01:
            data = r.take(size)
        elif not want:
            return b""
        else:
            stem = self.path.rsplit(".", 1)[0]
            other = stem + (".uptnl" if flags & 0x800 else ".ubulk" if flags & 0x100 else ".uexp")      # the largest pictures can lie in a file that may be missing
            source = self.loader.source
            if flags & 0x800 and other not in source.entries:
                return b""
            where = other if flags & 0x100 or other in source.entries else self.path
            start = offset if flags & 0x10000 else offset + self.loaded.package.bulk
            if hasattr(source, "part"):         # some of these files have gigabytes
                data = source.part(where, start, size) if start >= 0 else b""
            else:
                data = source.read(where)[max(start, 0):max(start, 0) + size]
            if start < 0 or len(data) != size:
                raise PakError(f"{self.path}: large data lies outside the file")
        if flags & 0x02:
            import zlib
            data = _chunks(data, zlib.decompress)
        if len(data) != count and not flags & 0x02:
            raise PakError(f"{self.path}: large data has {len(data)} bytes, not {count}")
        return data


def _chunks(data: bytes, unpack) -> bytes:
    r = Reader(data)
    magic, whole_packed, block, whole = r.get("QQQQ")[0], *(0, 0, 0)
    r.at = 8
    block, whole_packed, whole = r.get("QQQ")
    if magic != 0x9E2A83C1:
        raise PakError("compressed data in an unknown form")
    sizes = [r.get("QQ") for _ in range((whole + block - 1) // block)]
    out = b"".join(unpack(r.take(packed)) for packed, _ in sizes)
    if len(out) != whole:
        raise PakError("compressed data has the wrong size")
    return out


# ------------------------------------------------------------- textures
def _colours(c0, c1, three):
    def wide(c):
        r, g, b = c >> 11, c >> 5 & 63, c & 31
        return np.stack([r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2, np.full_like(r, 255)], -1).astype(np.int32)
    a, b = wide(c0), wide(c1)
    p = np.stack([a, b, (2 * a + b) // 3, (a + 2 * b) // 3], 1)
    if three is not None:
        p[three, 2] = (a[three] + b[three]) // 2
        p[three, 3] = 0
    return p


def _colour_blocks(b, one_bit):
    c = b[:, :4].copy().view("<u2").astype(np.int32)
    bits = b[:, 4:8].copy().view("<u4")[:, 0]
    pal = _colours(c[:, 0], c[:, 1], c[:, 0] <= c[:, 1] if one_bit else None)
    pick = bits[:, None] >> np.arange(0, 32, 2, dtype=np.uint32) & 3
    return pal[np.arange(len(b))[:, None], pick]


def _ramp(b):
    """Eight bytes: two ends and three bits for each of 16 points."""
    a0, a1 = b[:, 0].astype(np.int32), b[:, 1].astype(np.int32)
    bits = np.zeros(len(b), np.uint64)
    for i in range(6):
        bits |= b[:, 2 + i].astype(np.uint64) << np.uint64(8 * i)
    pal = np.zeros((len(b), 8), np.int32)
    pal[:, 0], pal[:, 1] = a0, a1
    long = a0 > a1
    for i in range(1, 7):
        pal[:, i + 1] = np.where(long, ((7 - i) * a0 + i * a1) // 7, ((5 - i) * a0 + i * a1) // 5 if i < 5 else (0 if i == 5 else 255))
    pick = (bits[:, None] >> np.arange(0, 48, 3, dtype=np.uint64) & np.uint64(7)).astype(np.intp)
    return pal[np.arange(len(b))[:, None], pick]


def pixels(form: str, data: bytes, w: int, h: int) -> np.ndarray:
    """h x w x 4 bytes, red green blue alpha"""
    b = np.frombuffer(data, np.uint8)
    sizes = {"PF_DXT1": 8, "PF_DXT3": 16, "PF_DXT5": 16, "PF_BC4": 8, "PF_BC5": 16}
    if form in sizes:
        s, bw, bh = sizes[form], (w + 3) // 4, (h + 3) // 4
        if len(b) != bw * bh * s:
            raise PakError(f"{form} {w} x {h} should have {bw * bh * s} bytes, has {len(b)}")
        b = b.reshape(-1, s)
        if form == "PF_DXT1":
            out = _colour_blocks(b, True)
        elif form in ("PF_DXT3", "PF_DXT5"):
            out = _colour_blocks(b[:, 8:], False)
            out[..., 3] = _ramp(b) if form == "PF_DXT5" else np.stack([b[:, i // 2] >> 4 * (i % 2) & 15 for i in range(16)], 1).astype(np.int32) * 17
        else:
            out = np.full((len(b), 16, 4), 255, np.int32)
            out[..., 0] = _ramp(b)
            out[..., 1] = _ramp(b[:, 8:]) if form == "PF_BC5" else out[..., 0]
            out[..., 2] = out[..., 0] if form == "PF_BC4" else np.sqrt(np.clip(1 - (out[..., 0] / 127.5 - 1) ** 2 - (out[..., 1] / 127.5 - 1) ** 2, 0, 1)) * 127.5 + 127.5
        return out.reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)[:h, :w].astype(np.uint8)
    each = {"PF_B8G8R8A8": 4, "PF_R8G8B8A8": 4, "PF_G8": 1, "PF_A8": 1, "PF_FloatRGBA": 8}.get(form)
    if not each:
        raise PakError(f"pixel format {form} is not supported")
    if len(b) != w * h * each:
        raise PakError(f"{form} {w} x {h} should have {w * h * each} bytes, has {len(b)}")
    b = b.reshape(h, w, each)
    if form == "PF_B8G8R8A8":
        return b[..., [2, 1, 0, 3]].copy()
    if form == "PF_FloatRGBA":                  # brighter than white is possible: cut off
        f = np.nan_to_num(b.reshape(-1).copy().view("<f2").astype(np.float32), posinf=1, neginf=0).reshape(h, w, 4).clip(0, 1)
        return (np.concatenate([f[..., :3] ** (1 / 2.2), f[..., 3:]], -1) * 255 + .5).astype(np.uint8)
    if form == "PF_G8":
        return np.concatenate([b, b, b, np.full_like(b, 255)], -1)
    if form == "PF_A8":
        return np.concatenate([np.full_like(b, 255)] * 3 + [b], -1)
    return b.copy()


@dataclass
class Texture:
    name: str
    form: str
    width: int
    height: int
    mips: list                                  # (width, height, bytes), largest first
    srgb: bool = True

    def image(self, most: int = 4096) -> np.ndarray:
        """The largest version up to this size."""
        there = [m for m in self.mips if m[2]] or [(0, 0, b"")]
        w, h, data = next((m for m in there if max(m[:2]) <= most), there[-1])
        if not data:
            raise PakError(f"{self.name}: no picture in the file")
        return pixels(self.form, data, w, h)


def texture(loader, path, name=None, most=16384) -> Texture:
    """most: larger versions are not needed"""
    a = Asset(loader, path, name, TEXTURES)
    r = a.r
    r.take(4)                                   # what was left out, for both classes
    if r.get("i") != 1:
        raise PakError(f"{path}: not a texture as games ship them")
    p, best = a.loaded.package, None
    while (form := p._name(r)) != "None":
        at = r.at
        last = None
        for skip in (4, 8):                     # where the next one begins: longer since 4.20
            r.at = at + skip
            try:
                w, h, slices = r.get("iii")
                text = r.string()
                if text == form and 0 < w <= 16384 and 0 < h <= 16384:
                    last = skip
                    break
            except PakError:
                pass
        if not last:
            raise PakError(f"{path}: texture in an unknown form")
        first, n = r.get("ii")
        if not 0 < n <= 15:
            raise PakError(f"{path}: {n} sizes")
        mips = []
        for i in range(n):
            if r.get("i") not in (0, 1):
                raise PakError(f"{path}: sizes not readable")
            data = a.bulk(max(w, h) >> i <= most)
            mw, mh = r.get("ii")
            if last == 8:
                r.take(4)
            if not any((mw, mh) == (max(least, w >> k), max(least, h >> k)) for k in (i, i + first) for least in (1, 4)):    # blocks are never smaller than 4
                raise PakError(f"{path}: size {i} is {mw} x {mh}")
            mips.append((mw, mh, data))
        at = r.at                               # since 4.23 a switch before the next format
        try:
            ok = (name := p._name(r)) == "None" or name.startswith("PF_")
        except PakError:
            ok = False
        r.at = at
        if not ok and r.get("i") != 0:
            raise PakError(f"{path}: texture made of tiles, not supported")
        best = best or Texture(a.name, form, w, h, mips, a.values.get("SRGB", True))
    if not best:
        raise PakError(f"{path}: no picture in the file")
    return best


# --------------------------------------------------------------- models
@dataclass
class Mesh:
    name: str
    points: np.ndarray                          # n x 3, x forward, y right, z up
    normals: np.ndarray
    uv: np.ndarray
    parts: list                                 # (material number, triangles n x 3)
    materials: list                             # (package, name) or None
    bones: np.ndarray | None = None             # n x 4 numbers and weights, for figures
    weights: np.ndarray | None = None
    colours: np.ndarray | None = None
    light: np.ndarray | None = None             # n x 2, places on a light map


def _normals(b):
    """Counted from 0 in older versions and from the middle since about 4.19: the way that gives lengths of one is the right one."""
    old, new = b[:, :3].astype(np.float32) / 127.5 - 1, b[:, :3].astype(np.int8).astype(np.float32) / 127
    off = [np.abs(np.linalg.norm(v, axis=1) - 1).mean() if len(v) else 0 for v in (old, new)]
    if min(off) > .1:
        raise PakError("directions of the points do not make sense")
    v = old if off[0] <= off[1] else new
    return v / np.maximum(np.linalg.norm(v, axis=1, keepdims=True), 1e-6)


def _reference(a: Asset, i: int):
    return (a.path_of(i), a.loaded.package.name_of(i)) if i else None


def _last_materials(a: Asset) -> list:
    """The list at the end of a model: material and name of its place, since 4.15 also how dense its texture is"""
    if getattr(a, "loaded", None) is None:
        return []
    p, b = a.loaded.package, a.body
    for each in (36, 12):
        for n in range(1, min(65, (len(b) - 4) // each + 1)):
            at = len(b) - n * each
            if struct.unpack_from("<i", b, at - 4)[0] != n:
                continue
            row = [struct.unpack_from("<iii", b, at + k * each) for k in range(n)]
            if all(-len(p.imports) <= i <= len(p.exports) and 0 <= name < len(p.names) for i, name, _ in row) and any(i for i, *_ in row) and all(
                    not i or "Material" in (p.imports[-i - 1].kind if i < 0 else a.loaded.kind(i)) for i, *_ in row):
                return [_reference(a, i) for i, *_ in row]
    return []


def static_mesh(loader, path, name=None) -> list[Mesh]:
    """All levels of detail, finest first."""
    a = Asset(loader, path, name, ("StaticMesh",))
    b, out, at = a.body, [], a.r.at
    materials = [_ref_of(a, o) for o in a.values.get("Materials", [])]
    if not materials:                           # since 4.14
        materials = [_ref_of(a, s.f.get("MaterialInterface")) for s in a.values.get("StaticMaterials", []) if isinstance(s, Struct)]
    if not any(materials):                      # in most versions they are the last thing in the file
        materials = _last_materials(a) or materials
    while True:
        found = None                            # the points: 12 bytes each, said twice
        while (at := b.find(b"\x0c\0\0\0", at)) >= 0:
            if at + 16 <= len(b):
                _, n, each, again = struct.unpack_from("<iiii", b, at)
                if each == 12 and n == again and 0 < n and at + 16 + 12 * n <= len(b):
                    found = n
                    break
            at += 1
        if not found:
            break
        out.append(_static_level(a, at, found, materials))
        at = out[-1][1]
    if not out:
        raise PakError(f"{path}: no points found")
    return [m for m, _ in out]


def extent(loader, path, name=None):
    """The lowest and the highest corner of a model without reading its points, or None if it does not say"""
    v = Asset(loader, path, name, ("StaticMesh",)).values.get("ExtendedBounds")
    try:
        o, e = v.f["Origin"].f, v.f["BoxExtent"].f
        return np.array([o[k] - e[k] for k in "XYZ"]), np.array([o[k] + e[k] for k in "XYZ"])
    except (AttributeError, KeyError, TypeError):
        return None


def _ref_of(a, o):
    """Where an object from the values comes from."""
    if o is None:
        return None
    p, same = a.loaded.package, []
    for i, imp in enumerate(p.imports, 1):
        if imp.name == o.name and imp.outer:
            same.append(i)
    if same:                                    # a model and its material often have the same name
        above = lambda i: p.imports[-p.imports[i - 1].outer - 1].name if p.imports[i - 1].outer < 0 else ""
        return a.path_of(-next((i for i in same if above(i) == getattr(o, "outer", None)), same[0])), o.name
    return a.path, o.name


def _static_level(a, at, n, materials):
    b, name = a.body, a.name
    points = np.frombuffer(b, "<f4", 3 * n, at + 16).reshape(-1, 3)
    if not np.isfinite(points).all():
        raise PakError(f"{a.path}: points are not numbers")
    r = Reader(b, at + 16 + 12 * n + 2)
    sets = r.get("i")
    if not 1 <= sets <= 8:
        raise PakError(f"{a.path}: {sets} sets of texture places")
    start = r.at
    try:                                        # up to 4.18: all in one
        stride, count, full, fine, each, again = r.get("iiiiii")
        if fine == stride and each == n:        # before 4.12 nothing says how fine the directions are
            again, each, fine = each, fine, 0
            r.at -= 4
        ok = count == n and again == n and each == stride == (16 if fine else 8) + sets * (8 if full else 4) and full in (0, 1) and fine in (0, 1)
    except PakError:
        ok = False
    if ok:
        v = np.frombuffer(r.take(n * stride), np.uint8).reshape(n, stride)
        base = 16 if fine else 8
        normals = _wide_normals(v[:, 8:16]) if fine else _normals(v[:, 4:8])
        uvs = v[:, base:].copy().view("<f4" if full else "<f2").reshape(n, sets, 2).astype(np.float32)
    else:                                       # since 4.19: directions and texture places apart
        r.at = start
        normals, uvs = _apart(r, n, sets, a.path)
    lit = a.values.get("LightMapCoordinateIndex", 0)
    r.take(2)
    stride, count = r.get("ii")
    colours = None
    if count:
        each, again = r.get("ii")
        if (stride, count, each, again) != (4, n, 4, n):
            raise PakError(f"{a.path}: colours do not fit")
        colours = np.frombuffer(r.take(4 * n), np.uint8).reshape(-1, 4)[:, [2, 1, 0, 3]]
    wide, each, size = r.get("iii")
    if wide not in (0, 1) or each != 1 or size % (12 if wide else 6):
        raise PakError(f"{a.path}: triangles not found")
    index = np.frombuffer(r.take(size), "<u4" if wide else "<u2").astype(np.int64)
    if len(index) and index.max() >= n:
        raise PakError(f"{a.path}: triangles with points that do not exist")
    # the parts stand before the points: material, first, triangles, lowest and highest point, two switches; then one number
    for k, gap, wide in ((k, gap, wide) for k in range(1, 65) for gap in (4, 12, 14) for wide in (7, 8, 9)):    # later versions say more between, and one or two switches more since 4.25
        s = at - gap - 4 * wide * k
        if s < 4 or struct.unpack_from("<i", b, s - 4)[0] != k:
            continue
        rows = np.frombuffer(b, "<i4", wide * k, s).reshape(k, wide)
        if rows[:, 2].sum() * 3 == len(index) and (rows[:, 1] == np.cumsum([0, *rows[:-1, 2] * 3])).all() and (rows[:, 5:] >> 1 == 0).all():
            break
    else:
        raise PakError(f"{a.path}: parts of the model not found")
    parts = []
    for m, first, count, low, high, *_ in rows:
        t = index[first:first + 3 * count]
        if len(t) and (t.min() < low or t.max() > high):
            raise PakError(f"{a.path}: parts of the model do not fit")
        parts.append((int(m), t.reshape(-1, 3)))
    return Mesh(name, points, normals, uvs[:, 0], parts, materials, colours=colours, light=uvs[:, lit] if isinstance(lit, int) and 0 <= lit < sets else None), r.at


def _apart(r, n, sets, path):
    """Directions and texture places one after the other, as models and figures have them since 4.19."""
    again, full, fine, each, count = r.get("iiiii")
    if again != n or count != n or full not in (0, 1) or fine not in (0, 1) or each != (16 if fine else 8):
        raise PakError(f"{path}: points in an unknown form")
    v = np.frombuffer(r.take(n * each), np.uint8).reshape(n, each)
    normals = _wide_normals(v[:, 8:16]) if fine else _normals(v[:, 4:8])
    each, count = r.get("ii")
    if each != (8 if full else 4) or count != n * sets:
        raise PakError(f"{path}: texture places in an unknown form")
    return normals, np.frombuffer(r.take(each * count), "<f4" if full else "<f2").reshape(n, sets, 2).astype(np.float32)


def _wide_normals(v):
    n = v.copy().view("<u2")[:, :3]
    old, new = n.astype(np.float32) / 32767.5 - 1, n.astype(np.int16).astype(np.float32) / 32767
    n = min((old, new), key=lambda x: np.abs(np.linalg.norm(x, axis=1) - 1).mean() if len(x) else 0)
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-6)


# -------------------------------------------------------------- figures
@dataclass
class Skeleton:
    names: list
    parents: np.ndarray
    turn: np.ndarray                            # n x 4, x y z w, against the parent
    move: np.ndarray
    size: np.ndarray


def _bones(a: Asset) -> Skeleton:
    r, p = a.r, a.loaded.package
    n = r.count(12)
    names, parents = [], []
    for i in range(n):
        names.append(p._name(r))
        parents.append(r.get("i"))
        if not -1 <= parents[-1] < max(i, 1) or (parents[-1] < 0) != (i == 0):
            raise PakError(f"{a.path}: bones in the wrong order")
    if r.get("i") != n:
        raise PakError(f"{a.path}: {n} bones without as many places")
    m = np.frombuffer(r.take(40 * n), "<f4").reshape(n, 10)
    if n and not np.allclose(np.linalg.norm(m[:, :4], axis=1), 1, atol=1e-3):
        raise PakError(f"{a.path}: turns of the bones are not turns")
    if r.get("i") != n:
        raise PakError(f"{a.path}: list of the bones is damaged")
    r.take(12 * n)
    return Skeleton(names, np.array(parents), m[:, :4], m[:, 4:7], m[:, 7:])


def _all(b, what, at):
    while (at := b.find(what, at)) >= 0:
        yield at
        at += 1


def _weights(r, n, path):
    """For every point: the numbers of its bones, and how much each of them pulls"""
    at = r.at
    any_, k, all_, count, long, one, size = r.get("iiiiiii")
    if any_ == 0 and 1 <= k <= 12 and all_ == k * n and count == n and long in (0, 1) and one == 1 and size == n * k * (2 + long):      # since 4.25
        raw = np.frombuffer(r.take(size), np.uint8).reshape(n, -1)
        return raw[:, :2 * k].copy().view("<u2") if long else raw[:, :k], raw[:, -k:]
    r.at = at
    many, count = r.get("ii")
    if count in (8, 16) and count != n:     # since 4.24 the size is said twice
        count = r.get("i")
    each, again = r.get("ii")
    if many not in (0, 1) or count != n or again != n or each != (16 if many else 8):
        raise PakError(f"{path}: weights in an unknown form")
    d = np.frombuffer(r.take(each * n), np.uint8).reshape(n, each)
    return d[:, :each // 2], d[:, each // 2:]


def skeletal_mesh(loader, path, name=None) -> tuple[Mesh, Skeleton]:
    """The finest level of detail."""
    a = Asset(loader, path, name, ("SkeletalMesh",))
    r = a.r
    r.take(2 + 28)
    start, skeleton = r.at, None
    for each in (12, 8, 16, 20, 24, 28, 32, 36, 40, 44):   # how long a material is depends on the version
        r.at = start
        try:
            refs = []
            for _ in range(r.count(each)):
                refs.append(r.get("i"))
                r.take(each - 4)
            skeleton = _bones(a)
            if len(skeleton.names):
                break
            skeleton = None
        except (PakError, struct.error):
            pass
    if not skeleton:
        raise PakError(f"{path}: skeleton not found")
    materials = [_reference(a, i) for i in refs]
    if r.get("i") < 1:
        raise PakError(f"{path}: figure without a model")
    b, begin = a.body, r.at
    # the triangles: size of a number as a byte, then as four, then how many. The points: how large, how many; as many as the triangles use
    marks = sorted(i for size in (2, 4) for i in _all(b, bytes((size, size, 0, 0, 0)), begin))
    for at in marks:
        s = b[at]
        many = struct.unpack_from("<i", b, at + 5)[0] if at + 9 <= len(b) else 0
        if many <= 0 or many % 3 or at + 9 + many * s > len(b):
            continue
        index = np.frombuffer(b, "<u2" if s == 2 else "<u4", many, at + 9).astype(np.int64)
        end, count = at + 9 + many * s, int(index.max()) + 1
        v = next((i - 4 for i in _all(b, struct.pack("<i", count), end + 4)
                  if (24 <= (stride := struct.unpack_from("<i", b, i - 4)[0]) <= 80 and stride % 4 == 0 and i + 4 + stride * count <= len(b))
                  or b[i - 4:i + 8] == struct.pack("<iii", 12, count, 12) and i + 12 + 12 * count <= len(b)), None)
        if v is not None:
            break
    else:
        raise PakError(f"{path}: triangles and points not found")
    stride, n = struct.unpack_from("<ii", b, v)
    if stride == 12:                            # since 4.19 all things apart, as in models
        r.at = v + 16
        points = np.frombuffer(r.take(12 * n), "<f4").reshape(n, 3)
        r.take(2)
        sets = r.get("i")
        if not 1 <= sets <= 8:
            raise PakError(f"{path}: points in an unknown form")
        normals, uv = _apart(r, n, sets, path)
        uv = uv[:, 0]
        r.take(2)
        carried = _weights(r, n, path)
    else:
        d, after = np.frombuffer(b, np.uint8, stride * n, v + 8).reshape(n, stride), v + 8 + stride * n
        sets, full, many = struct.unpack_from("<iii", b, v - 36)
        if 1 <= sets <= 4 and full in (0, 1) and many in (0, 1) and stride == 20 + (16 if many else 8) + sets * (8 if full else 4):
            inside, carried = 16 if many else 8, d[:, 8:]
        else:                                       # since about 4.15 bones and weights stand on their own
            sets, full = struct.unpack_from("<ii", b, v - 32)
            many, count, each, again = struct.unpack_from("<iiii", b, after + 2) if after + 18 <= len(b) else (0,) * 4
            if not 1 <= sets <= 4 or stride != 20 + sets * (8 if full else 4) or count != n or again != n or each != (16 if many else 8) or after + 18 + each * n > len(b):
                raise PakError(f"{path}: points in an unknown form")
            inside, carried = 0, np.frombuffer(b, np.uint8, each * n, after + 18).reshape(n, each)
        points = d[:, 8 + inside:20 + inside].copy().view("<f4")
        uv = d[:, 20 + inside:20 + inside + (8 if full else 4)].copy().view("<f4" if full else "<f2").astype(np.float32)
        normals = _normals(d[:, 4:8])
        k = 8 if many else 4
        carried = carried[:, :k], carried[:, k:2 * k]
    local, weights = (x.astype(np.int64) for x in carried)
    if (np.abs(weights.sum(1) - 255) > 3).any():
        raise PakError(f"{path}: weights do not add up")
    if not np.isfinite(points).all():
        raise PakError(f"{path}: points are not numbers")
    bones, q, base = np.full_like(local, -1), begin, 0

    def group():                                # which bones the numbers mean; since about 4.19 a count of cloth points stands between, here 0
        for at in _all(b, struct.pack("<i", base), q):
            if at >= v:
                break
            cloth = struct.unpack_from("<i", b, at + 4)[0]          # points of cloth stand there themselves, 64 bytes each
            for gap in (4, 8) if not cloth else (4, 8 + 64 * cloth) if 0 < cloth and at + 12 + 64 * cloth < v else (4,):
                m = struct.unpack_from("<i", b, at + gap)[0]
                end = at + gap + 4 + 2 * m
                if not 0 < m <= len(skeleton.names) or end + 12 > v:
                    continue
                table = np.frombuffer(b, "<u2", m, at + gap + 4).astype(np.int64)
                hard, soft, most = struct.unpack_from("<iii", b, end)
                if not (1 <= most <= 12 and hard + soft <= n - base):    # since 4.13 one number less
                    soft, most = 0, soft
                if table.max() < len(skeleton.names) and len(set(table.tolist())) == m and hard >= 0 and soft >= 0 and 0 < hard + soft <= n - base and 1 <= most <= 12:
                    part, on = local[base:base + hard + soft], weights[base:base + hard + soft] > 0
                    if part[on].max() < m:
                        return table[np.minimum(part, m - 1)], hard + soft, end
        raise PakError(f"{path}: bones of the points not found")

    while base < n:
        table, many, q = group()
        bones[base:base + many] = table
        base += many
    # parts: material, first, triangles, before 4.13 a group between; just before the triangles of all. The form that covers all is right
    for form, long in (("<Hii", 10), ("<HHii", 12)):
        parts, first = [], 0
        for where in _all(b[:at], b"\1\0", begin):       # what was left out: the editor's part
            if where + 2 + long > at:
                break
            m, *group, start, count = struct.unpack_from(form, b, where + 2)
            if start == first and 0 < count <= (len(index) - first) // 3 and m < max(len(refs), 1) and not (group and group[0] >= 64):
                parts.append((m, index[first:first + 3 * count].reshape(-1, 3)))
                first += 3 * count
        if first == len(index):
            break
    else:
        raise PakError(f"{path}: parts of the figure not found")
    order = np.argsort(-weights, axis=1)[:, :4]
    take = np.take_along_axis
    w = take(weights, order, 1).astype(np.float32)
    return Mesh(a.name, points, normals, uv, parts, materials, take(bones, order, 1), w / w.sum(1, keepdims=True)), skeleton


# ------------------------------------------------------------ movements
@dataclass
class Movement:
    name: str
    frames: int
    seconds: float
    bones: np.ndarray                           # number in the skeleton for each track
    tracks: list = field(default_factory=list)  # (times, places n x 3), (times, turns n x 4)


def _turns(form, r, n, path):
    """Three numbers each; the fourth follows, as the four have length one."""
    if form in (0, 1):
        step = 16 if form == 0 else 12
        v = np.frombuffer(r.take(step * n), "<f4").reshape(n, -1)
        if form == 0:
            return v
    elif form == 2:
        v = (np.frombuffer(r.take(6 * n), "<u2").reshape(n, 3).astype(np.float32) - 32767) / 32767
    elif form in (3, 4):
        if form == 3:
            low, wide = np.frombuffer(r.take(24), "<f4").reshape(2, 3)
        raw = np.frombuffer(r.take(4 * n), "<u4")
        v = np.stack([(raw >> 21).astype(np.float32) / 1023 - 1, (raw >> 10 & 2047).astype(np.float32) / 1023 - 1, (raw & 1023).astype(np.float32) / 511 - 1], 1)
        if form == 3:
            v = v * wide + low
    elif form == 6:
        return np.tile(np.array([[0, 0, 0, 1]], np.float32), (n, 1))
    else:
        raise PakError(f"{path}: turns packed in form {form}, not supported")
    return np.concatenate([v, np.sqrt(np.clip(1 - (v ** 2).sum(1, keepdims=True), 0, 1))], 1)


def movement(loader, path, name=None) -> Movement:
    a = Asset(loader, path, name, ("AnimSequence",))
    r = a.r
    frames, seconds = a.values.get("NumFrames", 0), a.values.get("SequenceLength", 0.0)
    r.take(16 + 2)                              # id of the skeleton
    listed = [t.f.get("BoneTreeIndex", 0) for t in a.values.get("TrackToSkeletonMapTable", []) if isinstance(t, Struct)]
    if "CompressedTrackOffsets" in a.values:    # before 4.12 only the packed data is not among the values
        def form(what, known, usual):
            name = a.values.get(what, known[usual])
            if name not in known:
                raise PakError(f"{path}: movement packed in form {name}, not supported")
            return known.index(name)
        kinds = ["ACF_None", "ACF_Float96NoW", "ACF_Fixed48NoW", "ACF_IntervalFixed32NoW", "ACF_Fixed32NoW", "ACF_Float32NoW", "ACF_Identity"]
        if form("TranslationCompressionFormat", kinds, 0) > 1:
            raise PakError(f"{path}: places packed, not supported")
        offsets = np.array(a.values["CompressedTrackOffsets"], dtype=np.int64)
        if len(offsets) != 4 * len(listed) or not frames:
            raise PakError(f"{path}: {len(offsets)} places for {len(listed)} tracks")
        return _tracks(Movement(a.name, frames, seconds, np.array(listed)), r.take(r.count(1)), offsets.reshape(-1, 4), form("KeyEncodingFormat", ["AKF_ConstantKeyLerp", "AKF_VariableKeyLerp"], 0),
                       form("RotationCompressionFormat", kinds, 1), path)
    if r.get("i") != 1:
        raise PakError(f"{path}: movement without packed data")
    if later := _newest_movement(a, r, seconds) or _later_movement(a, r, frames, seconds):
        return later
    keys, places, turns, sizes = r.get("BBBB")
    if keys not in (0, 1):
        raise PakError(f"{path}: keys of a movement in form {keys}, not supported")
    if places not in (0, 1):
        raise PakError(f"{path}: places packed in form {places}, not supported")
    offsets = np.array(r.get("i" * r.count(4)), dtype=np.int64).reshape(-1, 4)
    r.take(4 * r.count(4))                      # changes of size are not used
    r.take(4)
    at = r.at
    try:
        bones = np.array(r.get("i" * r.count(4))) if len(offsets) > 1 else np.array([r.get("ii")[1]])
    except PakError:
        bones = []
    if len(bones) != len(offsets) and len(listed) == len(offsets):          # since about 4.20 only among the values
        r.at, bones = at, np.array(listed)
    if len(bones) != len(offsets) or not frames:
        raise PakError(f"{path}: {len(offsets)} tracks for {len(bones)} bones")
    begin, last, error = r.at, int(offsets[:, [0, 2]].max(initial=0)), PakError(f"{path}: data of the movement not found")
    for at in range(begin, min(len(a.body) - 4, begin + 65536)):    # other things may stand before it: its size has to fit
        size = struct.unpack_from("<i", a.body, at)[0]
        if last < size <= len(a.body) - at - 4 and size - last < 65536 * 16:
            try:
                return _tracks(Movement(a.name, frames, seconds, bones), a.body[at + 4:at + 4 + size], offsets, keys, turns, path)
            except PakError as e:
                error = e
    raise error


def _newest_movement(a, r, seconds):
    """Since 4.25: the packed data in one piece, the names of what packed it, and only then how. None: another form."""
    start = r.at
    try:
        r.take(4)
        bones = np.array(r.get("i" * r.count(4)), dtype=np.int64).reshape(-1)
        for _ in range(r.count(8)):             # names of curves
            a.loaded.package._name(r)
        size, away = r.get("ii")
        if away or size < 0:
            raise PakError("elsewhere")
        data, codec = r.take(size), r.string()
        r.string()
        r.take(r.count(1))
        frames = r.get("i")
        keys, places, turns, _ = r.get("BBBB")
        stream, both, sizes, _ = r.get("iiii")
        if not 0 < frames <= 65535 or 4 * both + 4 * sizes + stream != size or len(bones) == 0 or both not in (2 * len(bones), 4 * len(bones)):
            raise PakError("another form")
    except (PakError, struct.error):
        r.at = start
        return None
    offsets = np.frombuffer(data, "<i4", both).reshape(len(bones), -1).astype(np.int64)
    out, rest = Movement(a.name, frames, seconds, bones), data[4 * (both + sizes):]
    if keys == 2 and offsets.shape[1] == 2:
        return _own_tracks(out, rest, offsets, a.path)
    if keys > 1 or places > 1 or offsets.shape[1] != 4:
        raise PakError(f"{a.path}: movement packed by {codec} in the forms {keys} {places} {turns}, not supported")
    return _tracks(out, rest, offsets, keys, turns, a.path)


def _own_tracks(out, data, offsets, path):
    """Every track says itself how it is packed: how many keys, which of the three numbers are there, whether it has times."""
    def track(at, turn):
        if at < 0:
            return np.zeros(1), np.array([[0, 0, 0, 1.]] if turn else [[0, 0, 0.]], np.float32)
        q = Reader(data, int(at))
        head = q.get("I")
        n, there, timed, form = head & 0xFFFFFF, [k for k in range(3) if head >> 24 + k & 1], head >> 27 & 1, head >> 28
        if not 0 < n <= out.frames:
            raise PakError(f"{path}: track of a movement in an unknown form")
        v = np.zeros((n, 3), np.float32)
        if form == 6:
            pass
        elif form == 0 and turn:
            v = np.frombuffer(q.take(16 * n), "<f4").reshape(n, 4)
        elif form in (0, 1):
            use = there if there and not turn else [0, 1, 2]
            v[:, use] = np.frombuffer(q.take(4 * n * len(use)), "<f4").reshape(n, -1)
        elif form == 2:
            v[:, there] = np.frombuffer(q.take(2 * n * len(there)), "<u2").reshape(n, -1).astype(np.float32) - (32767 if turn else 255)
            v /= 32767 if turn else 1
        elif form in (3, 4):
            low, wide = np.zeros(3, np.float32), np.zeros(3, np.float32)
            for k in there if form == 3 else ():
                low[k], wide[k] = q.get("ff")
            raw = np.frombuffer(q.take(4 * n), "<u4")
            v = np.stack([(raw >> 21).astype(np.float32) / 1023 - 1, (raw >> 10 & 2047).astype(np.float32) / 1023 - 1, (raw & 1023).astype(np.float32) / 511 - 1], 1)
            v = v * wide + low if form == 3 else v
        else:
            raise PakError(f"{path}: track packed in form {form}, not supported")
        if turn and v.shape[1] == 3:
            v = np.concatenate([v, np.sqrt(np.clip(1 - (v ** 2).sum(1, keepdims=True), 0, 1))], 1)
        if not np.isfinite(v).all() or turn and not np.allclose(np.linalg.norm(v, axis=1), 1, atol=.03):
            raise PakError(f"{path}: movement does not make sense")
        t = np.linspace(0, out.frames - 1, n) if n > 1 else np.zeros(1)
        if timed and n > 1:
            q.at = q.at + 3 & ~3
            t = np.frombuffer(q.take(n * (1 if out.frames < 256 else 2)), "<u1" if out.frames < 256 else "<u2").astype(np.float64)
            if (np.diff(t) <= 0).any() or t[-1] >= out.frames:
                raise PakError(f"{path}: times of a movement are not in order")
        return t, v
    out.tracks = [(track(p, False), track(t, True)) for p, t in offsets]
    return out


def _later_movement(a, r, frames, seconds):
    """Since 4.23: size of the raw data, the bones, how things are packed, and at the end places and data in one piece."""
    start = r.at
    try:
        r.take(4)
        bones = np.array(r.get("i" * r.count(4)), dtype=np.int64)
        n = len(bones)
        for at in range(r.at, min(r.at + 4096, len(a.body) - 32)):
            frames2, count, sizes, _, stream, both, away = struct.unpack_from("<7i", a.body, at)
            if n and (count, sizes, away) == (4 * n, 0, 0) and both == stream + 16 * n and 0 < frames2 <= 65535 and at + 28 + both <= len(a.body):
                keys, places, turns, _ = a.body[at - 4:at]
                if keys > 1 or places > 1:
                    raise PakError(f"{a.path}: movement packed in the forms {keys} {places} {turns}, not supported")
                data = a.body[at + 28:at + 28 + both]
                offsets = np.frombuffer(data, "<i4", 4 * n).reshape(-1, 4).astype(np.int64)
                return _tracks(Movement(a.name, frames2, seconds, bones), data[16 * n:], offsets, keys, turns, a.path)
    except PakError as e:
        if "movement" in str(e) or "turns" in str(e):
            raise
    r.at = start
    return None


@np.errstate(all="ignore")                   # also tried at places where no movement is
def _tracks(out, data, offsets, keys, turns, path):
    frames, used = out.frames, 0

    def times(q, n):
        nonlocal used
        used = max(used, q.at)
        if n == 1 or keys == 0:
            return np.linspace(0, frames - 1, n) if n > 1 else np.zeros(1)
        q.at = q.at + 3 & ~3
        t = np.frombuffer(q.take(n * (1 if frames <= 255 else 2)), "<u1" if frames <= 255 else "<u2").astype(np.float64)
        used = max(used, q.at)
        if (np.diff(t) <= 0).any() or t[-1] >= frames:
            raise PakError(f"{path}: times of a movement are not in order")
        return t
    for place_at, place_n, turn_at, turn_n in offsets:
        if place_n < 1 or turn_n < 1:
            raise PakError(f"{path}: empty track")
        q = Reader(data, int(place_at))
        v = np.frombuffer(q.take(12 * int(place_n)), "<f4").reshape(-1, 3)
        first = times(q, int(place_n)), v
        q.at = int(turn_at)
        t = _turns(turns if turn_n > 1 else 1, q, int(turn_n), path)      # a single one is never packed tighter
        second = times(q, int(turn_n)), t
        if not np.isfinite(v).all() or not np.allclose(np.linalg.norm(t, axis=1), 1, atol=.02):
            raise PakError(f"{path}: movement does not make sense")
        out.tracks.append((first, second))
    if not len(data) - 16 < used <= len(data):        # the last ones can be empty
        raise PakError(f"{path}: {used} of {len(data)} bytes of the movement used")
    return out


def _between(times, values, at):
    i = np.clip(np.searchsorted(times, at, "right") - 1, 0, len(times) - 1)
    j = np.minimum(i + 1, len(times) - 1)
    gap = times[j] - times[i]
    k = np.where(gap > 0, (at - times[i]) / np.where(gap > 0, gap, 1), 0)[:, None]
    a, b = values[i], values[j]
    if values.shape[1] == 4:
        b = np.where((a * b).sum(1, keepdims=True) < 0, -b, b)
    v = a + (b - a) * k
    return v / np.linalg.norm(v, axis=1, keepdims=True) if values.shape[1] == 4 else v


def poses(m: Movement, s: Skeleton, names: list, fps: float = 15.0):
    """Turns and places against the parent for all bones of s, at even times. names: the bones the tracks count by."""
    n = max(1, round(m.seconds * fps)) if m.seconds > 0 else 1
    at = np.arange(n) * (m.frames - 1) / n
    turn, move = np.repeat(s.turn[None], n, 0).copy(), np.repeat(s.move[None], n, 0).copy()
    where = {b.lower(): i for i, b in enumerate(s.names)}
    for bone, ((t1, v1), (t2, v2)) in zip(m.bones, m.tracks):
        i = where.get(names[bone].lower())
        if i is not None:
            move[:, i], turn[:, i] = _between(t1, v1, at), _between(t2, v2, at)
    return turn, move


def matrices(turn, move, size=None):
    x, y, z, w = np.moveaxis(turn, -1, 0)
    m = np.zeros((*turn.shape[:-1], 4, 4))
    m[..., 0, :3] = np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], -1)
    m[..., 1, :3] = np.stack([2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], -1)
    m[..., 2, :3] = np.stack([2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)], -1)
    if size is not None:
        m[..., :3, :3] *= size[..., None, :]
    m[..., :3, 3], m[..., 3, 3] = move, 1
    return m


def whole(local, parents):
    """From against the parent to against the figure."""
    out = local.copy()
    for i, p in enumerate(parents):
        if p >= 0:
            out[..., i, :, :] = out[..., p, :, :] @ local[..., i, :, :]
    return out


def skeleton(loader, path, name=None) -> Skeleton:
    return _bones(Asset(loader, path, name, ("Skeleton",)))


# --------------------------------------------------------------- sounds
def sound(loader, path, name=None) -> tuple[str, bytes, dict]:
    """Format, file and values. OGG on the PC."""
    a = Asset(loader, path, name, ("SoundWave",))
    r = a.r
    if r.get("i") != 1:
        raise PakError(f"{path}: not a sound as games ship them")
    n, best = r.get("i"), None
    if not 0 < n < 8:                           # one more name in front in some versions
        r.at -= 4
        a.loaded.package._name(r)
        n = r.get("i")
    if not 0 < n < 8:
        raise PakError(f"{path}: sound in an unknown form")
    for _ in range(n):
        form = a.loaded.package._name(r)
        data = a.bulk()
        if data[:4] == b"OggS":
            best = "OGG", data, a.values
    if not best:
        raise PakError(f"{path}: sound in form {form}, only OGG is supported")
    return best


# ------------------------------------------------------------ materials
@dataclass
class Material:
    name: str
    texture: tuple | None = None
    colour: tuple | None = None                 # red green blue, 0 to 1, not yet for the screen
    blend: str = "opaque"
    unlit: bool = False
    both: bool = False                          # can also be seen from behind
    bumps: tuple | None = None                  # textures that say how the surface lies
    dark: tuple | None = None                   # and where light does not get, in red
    known: bool = True                          # False: colour or texture were calculated and are not in the data
    gloss: bool = False                         # paint with a clear coat, as on cars
    white: tuple | None = None                  # an eye made of two textures: the ball
    iris: tuple | None = None                   # and the coloured ring that lies in its middle
    rate: int = -5                              # how sure it is that the texture is the one with the colours


def material(loader, path, name, deep=0) -> Material:
    """What a material says about itself. The calculation itself is compiled for a PC's graphics card and cannot be used."""
    out = Material(name)
    if not path or deep > 8:
        out.known = False
        return out
    a = Asset(loader, path, name)
    v, p = a.values, a.loaded.package
    if "MaterialInstance" in a.kind:
        up = _ref_of(a, v.get("Parent"))
        if up:
            out = material(loader, *up, deep + 1)
            out.name = name
        ground = [(a.path_of(-i), imp.name) for i, imp in enumerate(p.imports, 1) if imp.kind == "Texture2D"] if a.kind.startswith("Landscape") else []
        ground = [t for t in ground if t[0] and _earth(t[1]) and _rate(t[1]) > 0 and _shows_colours(loader, t)]
        if ground and not (out.texture and _earth(out.texture[1])):     # several layers: one that looks like ground stands for all
            out.texture, out.known = max(ground, key=lambda t: _earth(t[1])), True
        for s in v.get("TextureParameterValues", []):
            if _parameter(s).lower().startswith(("weightmap", "heightmap")):
                continue
            label, t = _parameter(s), _ref_of(a, s.f.get("ParameterValue"))
            if t and _shows_colours(loader, t) and (rate := _rate(label + " " + t[1])) >= (max(out.rate, _rate(out.texture[1])) if out.texture else -5):
                out.texture, out.known, out.rate = t, True, rate
            if t and (k := _side(label, t[1])):
                setattr(out, k, t)
        named = [_parameter(s).lower().replace(" ", "") for s in v.get("VectorParameterValues", [])]
        for s in v.get("VectorParameterValues", []):
            c, label = s.f.get("ParameterValue"), _parameter(s).lower().replace(" ", "")
            if any(w in label for w in ("dust", "flake", "dirt", "rim", "emissive", "light", "beam", "blinker", "fog", "position", "reverse", "brake")) and len(named) > 1 or label not in ("basecolor", "basecolour") and {"basecolor", "basecolour"} & set(named):
                continue                        # only a part of it, on top of the colour itself
            if isinstance(c, Struct) and any(w in _parameter(s).lower() for w in ("color", "colour", "tint", "diffuse", "albedo")) and not _shines(loader, v, _parameter(s), out.texture):
                out.colour, out.known = tuple(c.f[k] for k in "RGB"), True
                if any(w in _parameter(s).lower() for w in ("lane", "marking", "paint")):          # covers what is below it
                    out.texture = out.bumps = out.dark = None
        if "interior" in name.lower() and (not out.texture or _rate(out.texture[1]) < 0):           # a room that is not there: by day a dark window
            out.texture, out.colour, out.known = None, (.035, .045, .06), True
    else:
        found = [(a.path_of(-i), imp.name) for i, imp in enumerate(p.imports, 1) if imp.kind == "Texture2D"]
        for k in ("bumps", "dark"):
            fit = [t for t in found if t[0] and _side("", t[1]) == k]
            setattr(out, k, max(fit, key=lambda t: _alike(name, t[1]), default=None))
        found = [t for t in found if _shows_colours(loader, t)]
        if found:
            best = max(found, key=lambda t: (_rate(t[1]), "/plugins/" not in (t[0] or "").lower(), _alike(name, t[1])))
            out.texture = best if _rate(best[1]) >= 0 else None
        for i, e in enumerate(p.exports, 1):    # colours that can be changed are still there, with what they are at first
            if not out.texture and a.loaded.kind(i) == "MaterialExpressionVectorParameter":
                w = a.loaded.tagged(a.loaded.body(i))
                c = w.get("DefaultValue")
                if isinstance(c, Struct) and any(x in str(w.get("ParameterName", "")).lower() for x in ("color", "colour", "tint", "diffuse", "albedo")):
                    out.colour = tuple(c.f[k] for k in "RGB")
        out.known = out.texture is not None or out.colour is not None
    if "eye" in name.lower():
        for i, imp in enumerate(p.imports, 1):
            if imp.kind == "Texture2D" and (k := "white" if "sclera" in imp.name.lower() else "iris" if "iris" in imp.name.lower() else "") and not _side("", imp.name) and not imp.name.lower().endswith(("_h", "_m", "_mask", "_height")):
                if _shows_colours(loader, t := (a.path_of(-i), imp.name)):
                    setattr(out, k, t)
    own = v.get("BasePropertyOverrides")
    own = {k: x for k, x in own.f.items() if own.f.get("bOverride_" + k)} if isinstance(own, Struct) else {}
    mode = str(own.get("BlendMode", v.get("BlendMode", "")))
    out.both = bool(own.get("TwoSided", v.get("TwoSided", out.both)))
    out.blend = {"BLEND_Masked": "masked", "BLEND_Translucent": "alpha", "BLEND_Additive": "add"}.get(mode.split("::")[-1], out.blend)
    if "Unlit" in str(v.get("ShadingModel", "")):
        out.unlit = True
    if "ClearCoat" in str(v.get("ShadingModel", "")):
        out.gloss = True
    if out.gloss and out.colour and out.texture and "body" not in out.texture[1].lower():      # dust or the glitter in the paint
        out.texture = None
    return out


def sticker(loader, path, name, deep=0) -> dict:
    """What is stuck onto the ground or a wall: its picture, the picture of what is covered, and its colour. {} if it has none"""
    if not path or deep > 8:
        return {}
    a = Asset(loader, path, name)
    up = _ref_of(a, a.values.get("Parent"))
    out = sticker(loader, *up, deep + 1) if up else {}
    for s in a.values.get("TextureParameterValues", []):
        label, t = _parameter(s).lower(), _ref_of(a, s.f.get("ParameterValue"))
        if not t or not t[0]:
            continue
        if any(w in label for w in ("alpha", "opacity", "mask")):
            out["cover"] = t
        elif not any(w in label for w in ("normal", "orm", "rough", "ao", "height")) and _rate(t[1]) >= 0:
            out["texture"] = t
    for s in a.values.get("VectorParameterValues", []):
        c = s.f.get("ParameterValue")
        if isinstance(c, Struct) and any(w in _parameter(s).lower() for w in ("color", "colour", "tint", "dif", "albedo")):
            out["colour"] = tuple(c.f[k] for k in "RGB")
    if "texture" not in out:
        m = material(loader, path, name)
        if m.texture:
            out["texture"] = m.texture
    return out


def stickers(loader, levels, near) -> list[tuple]:
    """(where it is, as a matrix whose sides are half the size; what it is, as for sticker). levels as level() gives them"""
    out = []
    for path, at, _ in levels:
        l, t = loader.load(path), Things(loader)
        for i in range(1, len(l.package.exports) + 1):
            if l.kind(i) != "DecalComponent":
                continue
            try:
                m, v = at @ t.matrix(path, i), t.values(path, i)
                ref = t.ref(v.get("DecalMaterial"))
            except PakError:
                continue
            if ref and ref[0] and near(m):
                d = (v.get("DecalSize") or (None,))[0]
                m = m.copy()
                m[:3, :3] *= [d.f[k] for k in "XYZ"] if isinstance(d, Struct) else (128, 256, 256)
                out.append((m, ref))
    return out


def _shines(loader, v, label: str, t) -> bool:
    """Whether a colour is that of a light in the surface: it says so, or the surface has a light and a picture that is coloured already"""
    if any(w in label.lower() for w in ("emissi", "sway", "wind", "microtint", "sscolor", "subsurface")):        # or it is no colour of the surface at all
        return True
    if not t or label.lower() not in ("color", "colour") or not any("emissi" in _parameter(s).lower() for k in ("TextureParameterValues", "ScalarParameterValues") for s in v.get(k, [])):
        return False
    if any("emissi" in _parameter(s).lower() for s in v.get("TextureParameterValues", [])) and any("emissi" in _parameter(s).lower() for s in v.get("ScalarParameterValues", [])):
        return True
    try:
        return float(np.ptp(texture(loader, *t).image(64)[..., :3].reshape(-1, 3).mean(0))) > 8
    except PakError:
        return False


def _shows_colours(loader, t) -> bool:
    """The texture says itself what it is for: bumps and masks are packed in another way than colours."""
    known = loader.__dict__.setdefault("colours", {})
    if t not in known:
        try:
            v = Asset(loader, *t).values if t[0] else {}
            for_ = str(v.get("CompressionSettings", ""))        # a clear name counts more than being packed like a mask
            known[t] = not for_.endswith(("TC_Normalmap", "TC_DistanceFieldFont") if _rate(t[1]) == 2 else ("TC_Normalmap", "TC_Masks", "TC_Displacementmap", "TC_VectorDisplacementmap", "TC_DistanceFieldFont"))
        except PakError:
            known[t] = True
    return known[t]


def _side(label: str, name: str) -> str:
    """bumps, dark or nothing: what else a texture says about a surface. Not what is repeated finer or wider than its colours"""
    a, n = label.lower(), name.lower()
    if any(w in a + " " + n for w in ("detail", "macro", "noise", "_det", "water", "wave", "blend", "default", "flat", "weightmap", "heightmap", "tile", "micro", "ripple", "puddle", "rain", "snow")):
        return ""
    if n.endswith(("_n", "_nrm", "_norm", "_normal", "_nm", "_normals")) or "normal" in n or a in ("normal", "normalmap", "normal map"):
        return "bumps"
    if n.endswith(("_ao", "_orm", "_arm", "_occlusion", "_occlusionroughnessmetallic")) or "ambientocclusion" in n or "ambient_occlusion" in n:
        return "dark"
    return ""


def _parameter(s):
    n = s.f.get("ParameterName") or (s.f["ParameterInfo"].f.get("Name") if isinstance(s.f.get("ParameterInfo"), Struct) else "")
    return str(n or "")


def _alike(a: str, b: str) -> int:
    """How many letters in a row two names have in common, from four on"""
    a, b = a.lower(), b.lower()
    return next((n for n in range(min(len(a), len(b)), 3, -1) if any(a[i:i + n] in b for i in range(len(a) - n + 1))), 0)


def _earth(name: str) -> int:
    n = name.lower()
    return next((k for k, w in ((3, "grass"), (2, "ground"), (2, "dirt"), (2, "soil"), (2, "sand"), (1, "rock"), (1, "snow")) if w in n and "leaves" not in n and "multi" not in n), 0)


def _rate(name: str) -> int:
    """How likely this is the picture of the surface and not its bumps or shine."""
    n = re.sub(r"_v\d+$", "", name.lower().removesuffix("_opt"))
    if n.startswith("default"):                 # of the engine, for what has none
        return 0
    if any(w in n for w in ("emissive", "emission", "cubemap", "cuebemap")):       # what shines at night, or what is mirrored
        return -2
    if any(w in n for w in ("fiber", "fibre", "weave")) or re.search(r"micro(?!ph|wa|sc|so)", n):       # the threads of a cloth or the pores of a skin, seen from a finger's width away
        return -1
    if any(w in n for w in ("basecolor", "base_color", "base color", "diffuse", "albedo")):    # says so itself, whatever the thing is called: Metal_Barrel_BaseColor
        return 2
    if n.endswith(("_n", "_nrm", "_norm", "_mrs", "_orm", "_orc", "_id", "_rma", "_m", "_r", "_ao", "_h", "_s", "_spec", "_spc", "_arm", "_msk", "_disp", "_bump", "metal")) or any(w in n for w in ("normal", "rough", "metallic", "metalness", "mask", "height", "occlusion", "specular", "noise", "cube")):
        return -1
    return 2 if n.endswith(("_d", "_diff", "_bc", "_c", "_albedo", "_a")) or any(w in n for w in ("color", "colour")) else 1


# --------------------------------------------------------------- levels
@dataclass
class Placed:
    actor: str
    mesh: tuple
    matrix: np.ndarray
    materials: list
    bend: tuple | None = None                   # curve and the axis that follows it
    ground: Mesh | None = None                  # a piece of a landscape, made here
    lit: tuple | None = None                    # light calculated before, for baked.py
    level: int = 0                              # which one of those that are loaded together


def _turn_of(v):
    if not isinstance(v, Struct):
        return np.eye(3)
    p, y, r = (np.radians(v.f.get(k, 0.0)) for k in ("Pitch", "Yaw", "Roll"))
    cp, sp, cy, sy, cr, sr = np.cos(p), np.sin(p), np.cos(y), np.sin(y), np.cos(r), np.sin(r)
    return np.array([[cp * cy, cp * sy, sp], [sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp], [-(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp]]).T


class Things:
    """The objects of a level with what their classes say about them."""

    def __init__(self, loader):
        self.loader, self.known, self.trees = loader, {}, {}

    def values(self, path, i, deep=0) -> dict:
        """name -> (value, package it stands in), own ones before those of the template"""
        if (path, i) not in self.known:
            l = self.loader.load(path)
            e, out = l.package.exports[i - 1], {}
            up = self.above(path, i) if deep < 8 else None
            if up:
                try:
                    out.update(self.values(*up, deep + 1))
                except PakError:
                    pass
            out.update({k: (v, path) for k, v in l.tagged(l.body(i)).items()})
            self.known[path, i] = out
        return self.known[path, i]

    def above(self, path, i):
        """(package, number) of what an object takes its values from. Before version 4.14 the files do not say it: then by the names"""
        l = self.loader.load(path)
        e = l.package.exports[i - 1]
        if e.template:
            return self.template(path, e.template)
        if e.outer <= 0:
            return None
        if not hasattr(l, "told"):
            l.told = any(x.template for x in l.package.exports)
        if l.told:
            return None
        on, name = l.object(e.outer), e.name.removesuffix("_GEN_VARIABLE")
        mine = l.classes.get(on.name)       # a part a class describes: only what the classes above say
        c = mine or (on.cls if isinstance(on.cls, Class) else None)
        if c is None:
            return None
        skip = mine is not None or on.name == f"Default__{c.name}"
        for x in list(c.chain())[skip:]:
            if isinstance(x, Class) and x.package:
                for k, o in enumerate(x.package.package.exports, 1):
                    if o.outer > 0 and o.name in (name, name + "_GEN_VARIABLE") and x.package.package.exports[o.outer - 1].name in (x.name, "Default__" + x.name) and x.package.kind(k) == l.kind(i):
                        return x.package.name, k
        return None

    def template(self, path, i):
        p = self.loader.load(path).package
        if i > 0:
            return path, i
        imp = p.imports[-i - 1]
        above, at = "", imp.outer
        if at < 0:
            above = p.imports[-at - 1].name
        while at < 0 and p.imports[-at - 1].outer:
            at = p.imports[-at - 1].outer
        file = self.loader.find(p.imports[-at - 1].name) if at < 0 else None
        if not file:
            return None
        other = self.loader.load(file).package
        found = [n for n, e in enumerate(other.exports, 1) if e.name == imp.name]
        return (file, next((n for n in found if other.name_of(other.exports[n - 1].outer) == above), found[0])) if found else None

    def ref(self, value):
        """(package, name) of an object among the values"""
        if not value or value[0] is None:
            return None
        o, path = value
        holder = Asset.__new__(Asset)
        holder.loader, holder.path, holder.loaded = self.loader, path, self.loader.load(path)
        return _ref_of(holder, o)

    def index(self, value):
        if not value or value[0] is None:
            return 0
        return next((i for i, x in self.loader.load(value[1]).objects.items() if x is value[0]), 0)

    def matrix(self, path, i, deep=0):
        if (path, i) in self.trees:
            return self.trees[path, i]
        v, m = self.values(path, i), np.eye(4)
        m[:3, :3] = _turn_of(v.get("RelativeRotation", (None,))[0]) * _xyz(v.get("RelativeScale3D"), 1)
        m[:3, 3] = _xyz(v.get("RelativeLocation"), 0)
        up = v.get("AttachParent")
        at = self.index(up)
        if at > 0 and up[1] == path and deep < 32:
            m = self.matrix(path, at, deep + 1) @ m
        self.trees[path, i] = m
        return m


def _xyz(value, other):
    v = value[0] if isinstance(value, tuple) else value
    return np.array([v.f.get(k, other) for k in "XYZ"], float) if isinstance(v, Struct) else np.full(3, float(other))


def _copies(body, at):
    """Places of the copies of one model: size of one, how many, then a matrix each, rows for columns."""
    for at in range(at, min(at + 64, len(body) - 8)):
        each, n = struct.unpack_from("<ii", body, at)
        if each in (64, 80) and 0 < n <= (len(body) - at - 8) // each:
            m = np.frombuffer(body, "<f4", n * each // 4, at + 8).reshape(n, -1)[:, :16].reshape(n, 4, 4).transpose(0, 2, 1).astype(float)
            if np.isfinite(m).all() and np.allclose(m[:, 3], [0, 0, 0, 1], atol=1e-4):
                return m[np.abs(m[:, :3, 3]).max(1) < 2 ** 21]       # some games have lost copies far outside of the world
    return []


def bent(m: Mesh, v: Struct, axis=0) -> Mesh:
    """A model along a curve, as fences and kerbs are made."""
    def get(k, d=0, n="XYZ"):
        x = v.f.get(k)
        return np.array([x.f.get(c, d) for c in n], float) if isinstance(x, Struct) else np.full(len(n), float(d))
    p0, t0, p1, t1 = get("StartPos"), get("StartTangent"), get("EndPos"), get("EndTangent")
    side, high = [(1, 2), (2, 0), (0, 1)][axis]
    low, span = m.points[:, axis].min(), max(np.ptp(m.points[:, axis]), 1e-3)
    k = ((m.points[:, axis] - low) / span)[:, None]
    at = (2 * k ** 3 - 3 * k ** 2 + 1) * p0 + (k ** 3 - 2 * k ** 2 + k) * t0 + (3 * k ** 2 - 2 * k ** 3) * p1 + (k ** 3 - k ** 2) * t1
    way = (6 * k ** 2 - 6 * k) * p0 + (3 * k ** 2 - 4 * k + 1) * t0 + (6 * k - 6 * k ** 2) * p1 + (3 * k ** 2 - 2 * k) * t1
    way /= np.maximum(np.linalg.norm(way, axis=1, keepdims=True), 1e-6)
    up = get("SplineUpDir") if "SplineUpDir" in v.f else np.array([0., 0, 1])
    y = np.cross(up, way)
    y /= np.maximum(np.linalg.norm(y, axis=1, keepdims=True), 1e-6)
    z = np.cross(way, y)
    roll = v.f.get("StartRoll", 0.0) * (1 - k) + v.f.get("EndRoll", 0.0) * k
    y, z = np.cos(roll) * y - np.sin(roll) * z, np.cos(roll) * z + np.sin(roll) * y
    size = get("StartScale", 1, "XY") * (1 - k) + get("EndScale", 1, "XY") * k
    q, n = m.points, m.normals
    points = at + y * (q[:, side] * size[:, 0])[:, None] + z * (q[:, high] * size[:, 1])[:, None]
    normals = way * n[:, [axis]] + y * n[:, [side]] + z * n[:, [high]]
    return Mesh(m.name, points.astype(np.float32), normals.astype(np.float32), m.uv, m.parts, m.materials)


def _ground(things, loader, path, i, pictures):
    """One piece of a landscape as a model. Heights are in the red and green of a texture."""
    v = things.values(path, i)
    quads, inner, n = v["ComponentSizeQuads"][0], v["SubsectionSizeQuads"][0], v.get("NumSubsections", (1,))[0]
    ref = things.ref(v.get("HeightmapTexture"))
    if ref not in pictures:
        pictures[ref] = texture(loader, *ref).image(16384).astype(np.float32)
    px, off = pictures[ref], v.get("HeightmapScaleBias", (Struct("Vector4"),))[0].f
    h, w = px.shape[:2]
    k = np.arange(quads + 1)
    c = np.minimum(k // inner, n - 1)
    texel = c * (inner + 1) + k - c * inner     # the edge of each part is there twice
    x, y = np.round(off.get("Z", 0) * w).astype(int) + texel, np.round(off.get("W", 0) * h).astype(int) + texel
    if x.max() >= w or y.max() >= h:
        raise PakError(f"{path}: height map too small")
    z = (px[y][:, x, 0] * 256 + px[y][:, x, 1] - 32768) / 128
    gy, gx = np.meshgrid(k, k, indexing="ij")
    points = np.stack([gx, gy, z], -1).reshape(-1, 3).astype(np.float32)
    dy, dx = np.gradient(z)
    size = np.linalg.norm(things.matrix(path, i)[:3, :3], axis=0)
    normal = np.stack([-dx * size[2] / size[0], -dy * size[2] / size[1], np.ones_like(z)], -1).reshape(-1, 3)
    normal /= np.linalg.norm(normal, axis=1, keepdims=True)
    a = (gy[:-1, :-1] * (quads + 1) + gx[:-1, :-1]).ravel()
    q = quads + 1
    tris = np.stack([a, a + q, a + 1, a + 1, a + q, a + q + 1], 1).reshape(-1, 3)
    base = np.array([v.get("SectionBaseX", (0,))[0] % 4096, v.get("SectionBaseY", (0,))[0] % 4096])
    return Mesh(f"ground {i}", points, normal.astype(np.float32), (points[:, :2] + base) / 4, [(0, tris)], [], light=points[:, :2] / quads)


def streamed(loader, path):
    """The levels this one loads while it runs: (file or None, name, where it is put, whether it is there from the beginning)"""
    l, out = loader.load(path), []
    for i in range(1, len(l.package.exports) + 1):
        kind = l.kind(i)
        if not kind.startswith("LevelStreaming") or "Volume" in kind:
            continue
        v = l.tagged(l.body(i))
        world, t = v.get("WorldAsset"), v.get("LevelTransform")
        name = world.f["AssetPathName"].rsplit(".", 1)[0] if isinstance(world, Struct) else str(v.get("PackageNameToLoad", v.get("PackageName", l.package.exports[i - 1].name)))
        m = np.eye(4)
        if isinstance(t, Struct):
            r, p = t.f["Rotation"].f, t.f["Translation"].f
            m = matrices(np.array([[r.get(k, float(k == "W")) for k in "XYZW"]]), np.array([[p.get(k, 0.0) for k in "XYZ"]]))[0]
        on = "Always" in kind or bool(v.get("bInitiallyLoaded", v.get("bShouldBeLoaded", False))) and bool(v.get("bInitiallyVisible", v.get("bShouldBeVisible", False)))
        out.append((loader.find(name) if name.startswith("/") else None, name.rsplit("/", 1)[-1], m, on))
    return out


def level(loader, path, near=None) -> tuple[list[Placed], dict]:
    """A level together with those it loads while it runs, wherever they stand."""
    out, extra, todo, seen = [], None, [(path, np.eye(4), True)], set()
    while todo:
        path, at, was = todo.pop(0)
        if path in seen:
            continue
        seen.add(path)
        things, more = _one_level(loader, path, near and (lambda m, at=at: near(at @ m)))
        for x in things:
            x.matrix, x.level = at @ x.matrix, len(extra["levels"]) if extra else 0
        out += things
        more["points"] = [(k, at @ m) for k, m in more["points"]]
        more["lamps"] = [((at @ np.array([*p, 1.0]))[:3], c, r) for p, c, r in more["lamps"]]
        if extra is None:
            extra = more
            extra["levels"], extra["suns"] = [], [more["light"]]
        else:
            extra["suns"].append(more["light"])
            extra["light"], extra["start"] = extra["light"] or more["light"], extra["start"] if extra["start"] is not None or more["start"] is None else at @ more["start"]
            for k in ("points", "left out", "lamps"):
                extra[k] += more[k]
        extra["levels"].append((path, at, was))
        for there, name, m, on in streamed(loader, path):
            if there:
                todo.append((there, at @ m, on))
            else:
                extra["left out"].append(f"{name}: level not in the files")
    return out, extra


def _one_level(loader, path, near=None) -> tuple[list[Placed], dict]:
    """Models with their places, and light, start, points of interest and what was left out. near(matrix): whether a place is wanted."""
    l = loader.load(path)
    p, out, extra = l.package, [], {"light": None, "start": None, "points": [], "left out": [], "lamps": []}
    t, pictures, want = Things(loader), {}, near or (lambda m: True)
    from baked import Baked
    try:
        light = Baked(loader, path)
    except PakError:
        light = None
    def lit(body, end):
        x = light and light.of(l, body, end)
        return x and (light, x)
    for i, e in enumerate(p.exports, 1):
        kind = l.kind(i)
        owner = p.exports[e.outer - 1].name if e.outer > 0 else ""
        try:
            if "StaticMeshComponent" in kind or kind == "SplineMeshComponent":
                v = t.values(path, i)
                mesh = t.ref(v.get("StaticMesh"))
                if not mesh or not mesh[0]:
                    extra["left out"].append(f"{owner}: no model, or not in the files")
                    continue
                if v.get("bVisible", (True,))[0] is False or v.get("bHiddenInGame", (False,))[0] is True or (e.outer > 0 and t.values(path, e.outer).get("bHidden", (False,))[0] is True):
                    continue
                m, use = t.matrix(path, i), [t.ref((o, v["OverrideMaterials"][1])) for o in v.get("OverrideMaterials", ([],))[0]]
                if kind == "SplineMeshComponent":
                    if want(m) and isinstance(v.get("SplineParams", (None,))[0], Struct):
                        out.append(Placed(owner, mesh, m, use, (v["SplineParams"][0], {"X": 0, "Y": 1, "Z": 2}.get(str(v.get("ForwardAxis", ("X",))[0])[-1], 0)), lit=lit(l.body(i), None)))
                    continue
                body = l.body(i)
                l.tagged(body)
                copies = _copies(body, l.end) if "Instanced" in kind and l.end else [np.eye(4)]
                has = lit(body, l.end) if "Instanced" not in kind else None
                out += [Placed(owner, mesh, m @ c, use, lit=has) for c in copies if want(m @ c)]
            elif kind == "LandscapeComponent":
                m = t.matrix(path, i)
                if want(m):
                    v = t.values(path, i)
                    use = v.get("MaterialInstances", ([None],))
                    out.append(Placed(owner or "ground", None, m, [t.ref((use[0][0], use[1]))] if use[0] and use[0][0] else [], ground=_ground(t, loader, path, i, pictures), lit=lit(l.body(i), None)))
            elif kind == "DirectionalLightComponent" and not extra["light"]:
                v = t.values(path, i)
                c, d = v.get("LightColor", (None,))[0], t.matrix(path, i)[:3, 0]
                if light and not light.sun and "Movable" not in str(v.get("Mobility", ("",))[0]) and isinstance(g := v.get("LightGuid", (None,))[0], Struct):
                    light.sun = bytes.fromhex(g.f["Hex"]), d, float(np.clip(v.get("Intensity", (3.14,))[0] / np.pi, .3, 3)), v.get("ShadowMapChannel", (-1,))[0]
                if v.get("Intensity", (3.14,))[0] > 0 and d[2] < 0:     # others are turned by the game while it runs
                    extra["light"] = d, tuple(c.f[k] / 255 for k in "RGB") if isinstance(c, Struct) else (1.0, 1.0, 1.0), v.get("Intensity", (3.14,))[0]
            elif kind == "SkyLightComponent" and light and "Movable" in str(t.values(path, i).get("Mobility", ("",))[0]):
                light.sky = .3                  # is added while the game runs and not in the light map
            elif kind in ("PointLightComponent", "SpotLightComponent"):
                v, m = t.values(path, i), t.matrix(path, i)
                if want(m):
                    c = v.get("LightColor", (None,))[0]
                    extra["lamps"].append((m[:3, 3], tuple(c.f[k] / 255 for k in "RGB") if isinstance(c, Struct) else (1.0, 1.0, 1.0), float(v.get("AttenuationRadius", (1000.0,))[0])))
            elif kind == "PlayerStart" or "Spawn" in kind or "TargetPoint" in kind:
                root = t.index(t.values(path, i).get("RootComponent"))
                if root:
                    extra["points"].append((kind, t.matrix(path, root)))
                    if kind == "PlayerStart":
                        extra["start"] = t.matrix(path, root)
            elif kind == "SkeletalMeshComponent":
                extra["left out"].append(f"{e.name}: figure in the level")
        except (PakError, KeyError) as x:
            extra["left out"].append(f"{owner}.{e.name}: {x}")
    return out, extra


__all__ = ["Loader", "PakError", "Asset", "Obj", "texture", "static_mesh", "skeletal_mesh", "skeleton", "movement", "poses", "matrices", "whole", "sound", "material", "level", "bent", "Things"]
