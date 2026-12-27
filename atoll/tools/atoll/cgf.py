"""Models: reads .cgf and .cga (CryTek chunk files, version 0x744) and makes them small enough for the console.

(c) 2026 Pascal Papara. GPL v3.

Without a skeleton only: characters (.chr) keep their shape in other chunks.
A file: "CryTek", u32 type, version, place of the table; the table: u32 n, n * (type, version, place, id); every chunk repeats these 16 bytes.
  mesh 0x..00     flags, flags, corners, indices, subsets, id of the subsets, id, 16 ids of streams, 4 ids, box
  node 0x..0b     char name[64], object, parent, children, material, 2 bytes, 2 of nothing, 16 f32: matrix in centimetres
  stream 0x..16   flags, kind, n, size, 2 * 0, data; kind 0: places, 1: normals, 2: pictures, 5: indices
  subsets 0x..17  flags, n, 2 * 0, n * (index, indices, corner, corners, material, radius, middle)
  material 0x..14 flags, flags, char name[128]
"""
from __future__ import annotations

import io
import struct
import xml.etree.ElementTree as ET
from dataclasses import dataclass, field

import numpy as np
from PIL import Image

MESH, NODE, MATERIAL, STREAM, SUBSETS = 0xCCCC0000, 0xCCCC000B, 0xCCCC0014, 0xCCCC0016, 0xCCCC0017
GRID = 32                                          # pictures are made this small, so that a triangle gets the mean of its surroundings
MODEL = struct.Struct("<24s2H2f")                  # name, corners, triangles, scale, radius on the ground


class FormatError(Exception):
    pass


@dataclass
class Model:
    p: np.ndarray                                  # places in metres, y up, z to the south
    n: np.ndarray                                  # normals
    tri: np.ndarray                                # corners of triangles
    mat: np.ndarray                                # which material, one for each triangle
    material: str = ""
    colours: np.ndarray = field(default=None)      # one for each triangle, 0 .. 1
    uv: np.ndarray = field(default=None)           # where its middle lies on the picture, one for each triangle
    tex: np.ndarray = field(default=None)          # the same, one for each corner


def read(b: bytes) -> Model:
    try:
        return _read(b)
    except (struct.error, IndexError, ValueError):
        raise FormatError("damaged") from None


def _read(b):
    magic, _, version, table = struct.unpack_from("<8s3I", b)
    if magic[:6] != b"CryTek" or version != 0x744:
        raise FormatError("not a model of this engine" if magic[:6] != b"CryTek" else f"version {version:#x} is unknown")
    n, = struct.unpack_from("<I", b, table)
    if n > 65536:
        raise FormatError("damaged")
    chunks = {}
    for i in range(n):
        kind, v, at, key = struct.unpack_from("<4I", b, table + 4 + 16 * i)
        chunks[key] = kind, v, at
    material = next((_name(b, at + 24, 128) for kind, _, at in chunks.values() if kind == MATERIAL), "")

    def stream(key, size, dtype, width):
        kind, v, at = chunks.get(key, (0, 0, 0))
        if kind != STREAM or v != 0x800:
            return None
        count, each = struct.unpack_from("<2I", b, at + 24)
        if each != size or at + 40 + count * each > len(b):
            raise FormatError("a stream of an unknown kind")
        a = np.frombuffer(b, dtype, count * width, at + 40)
        return a.reshape(count, width) if width > 1 else a
    nodes = {key: at for key, (kind, v, at) in chunks.items() if kind == NODE and v == 0x823}
    out, corners = [], 0
    whole = any(_name(b, at + 16, 64).lower().startswith("main") for at in nodes.values())
    for key, at in nodes.items():
        name = _name(b, at + 16, 64).lower()
        if whole and name.startswith(("piece", "remain")):
            continue                               # what is left of it once it is broken
        obj, = struct.unpack_from("<i", b, at + 80)
        kind, v, mesh = chunks.get(obj, (0, 0, 0))
        if kind != MESH or v != 0x800 or name.startswith("$") or "_proxy" in name or "physic" in name or name[:4] == "phys" or name.startswith("roof_part"):
            continue                               # coarser copies and shapes for the physics only
        ids = struct.unpack_from("<7i16i", b, mesh + 16)
        p, normal, index = stream(ids[7], 12, "<f4", 3), stream(ids[8], 12, "<f4", 3), stream(ids[12], 2, "<u2", 1)
        if p is None or index is None or not len(index):
            continue                               # nothing to see in it
        index = index[:len(index) // 3 * 3]
        if index.max() >= len(p) or not np.isfinite(p).all():
            raise FormatError("indices beyond the corners")
        turn, up, seen = np.eye(4, dtype=np.float32), key, 0
        while up in nodes and seen < 32:
            turn = turn @ np.frombuffer(b, "<f4", 16, nodes[up] + 100).reshape(4, 4)
            up, seen = struct.unpack_from("<i", b, nodes[up] + 84)[0], seen + 1
        # rows are axes, the last one the place; only that one is in centimetres
        q = p @ turn[:3, :3] + turn[3, :3] / 100
        m = (normal if normal is not None and len(normal) == len(p) else np.zeros_like(p) + (0, 0, 1)) @ turn[:3, :3]
        tex = stream(ids[9], 8, "<f4", 2)
        tex = np.where(np.abs(tex) < 1e4, tex, 0) if tex is not None and len(tex) == len(p) else np.zeros((len(p), 2)) + .5
        uv = tex[index].reshape(-1, 3, 2).mean(1)
        mat = np.zeros(len(index) // 3, int)
        kind, v, at = chunks.get(ids[5], (0, 0, 0))
        if kind == SUBSETS and v == 0x800:
            for i in range(struct.unpack_from("<I", b, at + 20)[0]):
                first, many, _, _, which = struct.unpack_from("<5i", b, at + 32 + 36 * i)
                mat[max(first, 0) // 3:(first + many) // 3] = which
        out.append((q, m, index.reshape(-1, 3).astype(int) + corners, mat, uv, tex))
        corners += len(p)
    if not out:
        raise FormatError("no shape in it")
    p, normal, tri, mat, uv, tex = (np.concatenate(a) for a in zip(*out))
    if not (np.abs(p) < 1e5).all() or not (np.abs(normal) < 1e5).all():
        raise FormatError("damaged")
    normal = normal / np.maximum(np.linalg.norm(normal, axis=1), 1e-6)[:, None]
    swap = np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]], np.float32)          # their z is up, y north
    return Model(p @ swap, normal @ swap, tri, mat, material, uv=uv, tex=tex)


def _name(b, at, most):
    return b[at:at + most].split(b"\0")[0].decode("latin1")


def paint(model: Model, path: str, files) -> None:
    """a colour for every triangle: that of the material times that of its place on the picture"""
    folder = path.rsplit("/", 1)[0] + "/" if "/" in path else ""
    name = model.material.replace("\\", "/").lower()
    root = None
    for n in (name, folder + name.rsplit("/", 1)[-1], path.rsplit(".", 1)[0]):
        raw = files.read(n + ("" if n.endswith(".mtl") else ".mtl")) if n else None
        if raw:
            try:
                root = ET.fromstring(raw)
                break
            except ET.ParseError:
                pass
    colours = {}
    if root is not None:
        subs = root.find("SubMaterials")
        for i, m in enumerate([root] if subs is None else list(subs)):
            c = _floats(m.get("Diffuse"), (.7, .7, .7))
            hidden = m.get("Shader", "").lower() == "nodraw"
            picture = 1
            for t in m.iter("Texture"):
                if t.get("Map") == "Diffuse":
                    small = _picture(files, t.get("File", ""))
                    if small is not None:
                        x, y = ((model.uv % 1) * GRID).astype(int).clip(0, GRID - 1).T
                        picture = small[y, x]
            # the engine multiplies in linear light and brightens the whole picture; the console does neither
            colours[i] = None if hidden else np.clip(np.clip(c, 0, 1) ** (1 / 2.2) * picture * 1.4, 0, 1) * np.ones((len(model.tri), 1))
    keep = np.array([colours.get(m, 0) is not None for m in model.mat], bool)
    if keep.any():
        model.tri, model.mat, model.uv = model.tri[keep], model.mat[keep], model.uv[keep]
        colours = {k: c if c is None else c[keep] for k, c in colours.items()}
    grey = np.array([.55, .55, .52])
    model.colours = np.array([colours[m][i] if colours.get(m) is not None else grey for i, m in enumerate(model.mat)]).reshape(-1, 3)


def _floats(s, other):
    try:
        v = np.array([float(x) for x in s.split(",")][:3])
        return v if len(v) == 3 and np.isfinite(v).all() else np.array(other)
    except (AttributeError, ValueError):
        return np.array(other)


def _picture(files, name):
    base = name.rsplit(".", 1)[0]
    for end in (".dds", ".tif", ".jpg", ".tga"):
        raw = files.read(base + end)
        if raw:
            try:
                im = Image.open(io.BytesIO(raw))
                if im.width * im.height > 1 << 24:
                    return None
                return np.asarray(im.convert("RGB").resize((GRID, GRID), Image.BOX)) / 255
            except (OSError, ValueError, NotImplementedError, struct.error):
                return None
    return None


def simpler(m: Model, most: int) -> Model:
    """corners that lie close together become one, in larger and larger squares, until few enough triangles are left"""
    size = max(float(np.ptp(m.p, axis=0).max()), 1e-3)
    if len(m.tri) <= most and len(m.p) < 65535:
        return m
    for cells in (96, 72, 54, 40, 30, 23, 17, 13, 10, 8, 6, 4, 3, 2):
        key = np.floor((m.p - m.p.min(0)) / size * cells * .9999).astype(int)
        key = key @ (1, 1 << 10, 1 << 20)
        _, to = np.unique(key, return_inverse=True)
        n = to.max() + 1
        tri = to[m.tri]
        a, b, c = tri.T
        good = (a != b) & (b != c) & (a != c)
        _, first = np.unique(np.sort(tri[good], 1), axis=0, return_index=True)
        if len(first) <= most:
            break
    pick = np.flatnonzero(good)[np.sort(first)]
    count = np.bincount(to, minlength=n)[:, None]
    p = np.stack([np.bincount(to, m.p[:, k], n) for k in range(3)], 1) / count
    normal = np.stack([np.bincount(to, m.n[:, k], n) for k in range(3)], 1)
    normal /= np.maximum(np.linalg.norm(normal, axis=1), 1e-6)[:, None]
    return Model(p, normal, tri[pick], m.mat[pick], m.material, m.colours[pick])


def pack(name: str, m: Model, ground=True) -> bytes:
    """MODEL, corners * (3 s16, 2 of nothing, 3 s8 normal, 1 of nothing), triangles * (3 u16, u16 colour 565)"""
    used, tri = np.unique(m.tri, return_inverse=True)
    if not len(used) or len(used) > 4096:
        raise FormatError("nothing left of it" if not len(used) else "too many corners")
    p, normal, tri = m.p[used].astype(float), m.n[used], tri.reshape(-1, 3)
    lo, hi = p.min(0), p.max(0)
    p -= [(lo[0] + hi[0]) / 2, lo[1] if ground else (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2]
    scale = max(abs(p).max(), 1e-3) / 32000
    v = np.zeros(len(p), [("p", "<i2", 3), ("x", "<i2"), ("n", "i1", 3), ("y", "i1")])
    v["p"], v["n"] = np.rint(p / scale), np.rint(normal * 127)
    c = np.rint(np.clip(m.colours, 0, 1) * (31, 63, 31)).astype(int)
    t = np.zeros(len(tri), [("i", "<u2", 3), ("c", "<u2")])
    t["i"], t["c"] = tri, c[:, 0] << 11 | c[:, 1] << 5 | c[:, 2]
    b = MODEL.pack(name.encode("ascii", "replace")[:23], len(p), len(t), scale, float(np.hypot(p[:, 0], p[:, 2]).max())) + v.tobytes() + t.tobytes()
    return b + bytes(-len(b) % 4)


def solid(parts) -> Model:
    """our own things: boxes (middle, half the size, how narrow at the top, colour)"""
    p, normal, tri, col = [], [], [], []
    for mid, half, narrow, colour in parts:
        c = np.array([[x * (narrow if y > 0 else 1), y, z * (narrow if y > 0 else 1)] for y in (-1, 1) for x, z in ((-1, -1), (1, -1), (1, 1), (-1, 1))], float) * half + mid
        for f in ((0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7), (4, 5, 6, 7), (3, 2, 1, 0)):
            q = c[list(f)]
            n = np.cross(q[1] - q[0], q[3] - q[0])
            n = n / max(np.linalg.norm(n), 1e-9)
            n = n if n @ (q.mean(0) - mid) > 0 else -n
            k = len(p) * 4
            p.append(q)
            normal.append(np.tile(n, (4, 1)))
            tri += [(k, k + 1, k + 2), (k, k + 2, k + 3)]
            col += [colour, colour]
    return Model(np.concatenate(p), np.concatenate(normal), np.array(tri), np.zeros(len(tri), int), "", np.array(col, float))
