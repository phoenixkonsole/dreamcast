"""The scenery of a level: what stands where, the colours of its land, its mission. (c) 2026 Pascal Papara. GPL v3.

terrain/heightmap.dat after the heights (see cry.py): a tree of boxes that holds everything the editor calls static.
  node: u32 2, 6 f32 box, u32 size, u8 which of the 8 children follow; then size bytes of things, each
  u32 kind, 6 f32 box, 15 bytes, then for
    1  132 bytes  a model: 3 f32 place, 16 bytes, 3x4 f32 matrix, u32 material, u32, u32 which model
    2   62 bytes  a plant: 3 f32 place, f32 size, u8 which plant, u8, u8
    13  67 + 12 n a road: u32 n, 20 bytes, n * 3 f32
    9, 12, 14     decals, volumes of water, clouds
terrain/cover.ctc: 42 bytes, u16 for each node of a tree of four, then pictures of 256 by 256, DXT5, two for each node (colour, then something
for the light). The colour is one of linear light, the alpha how much of the sky is seen. x and y are swapped.
"""
from __future__ import annotations

import io
import struct
import xml.etree.ElementTree as ET
from dataclasses import dataclass, field

import numpy as np
from PIL import Image

from . import cry
from .cgf import FormatError

SIZES = {1: 132, 2: 62, 9: 115, 14: 71}


@dataclass
class Thing:
    model: str
    m: np.ndarray                                  # 3x4, columns are axes, metres, their z is up
    material: str = ""
    group: int = -1                                # a plant: which kind


@dataclass
class Level:
    land: np.ndarray
    unit: float
    sea: float
    things: list = field(default_factory=list)
    plants: list = field(default_factory=list)     # (kind, x, y, z, size)
    kinds: list = field(default_factory=list)      # names of the models of the plants
    roads: list = field(default_factory=list)
    soil: np.ndarray = None                        # as the land: number of the kind of surface, 255: none


def read(b: bytes) -> Level:
    try:
        return _read(b)
    except (struct.error, IndexError):
        raise FormatError("the scenery is cut off") from None


def _read(b):
    kinds = np.full((struct.unpack_from("<6i", b)[2] + 1,) * 2, 255, "u1")
    land, unit, sea, at = cry._read(b, kinds)
    tables, q = [], cry.HEAD.size
    for each in (332, 260, 260):
        n, = struct.unpack_from("<I", b, q)
        tables.append([b[q + 4 + each * i + 4:][:250].split(b"\0")[0].decode("latin1").replace("\\", "/").lower() for i in range(n)])
        q += 4 + each * n
    out = Level(land, float(unit), sea, kinds=tables[0], soil=kinds)

    def node(p, deep):
        v, *_, size, mask = struct.unpack_from("<I6fiB", b, p)
        if v != 2 or size < 0 or deep > 24:
            raise FormatError("the tree of the scenery is of an unknown kind")
        q = p + 33
        p = q + size
        while q < p:
            kind, = struct.unpack_from("<I", b, q)
            if kind == 1:
                x = struct.unpack_from("<12f", b, q + 71)
                mat, _, which = struct.unpack_from("<iIi", b, q + 119)
                if 0 <= which < len(tables[1]):
                    out.things.append(Thing(tables[1][which], np.array(x).reshape(3, 4), tables[2][mat] if 0 <= mat < len(tables[2]) else ""))
            elif kind == 2:
                x, y, z, s, which = struct.unpack_from("<4fB", b, q + 43)
                if which < len(tables[0]):
                    out.plants.append((which, x, y, z, s))
            elif kind == 13:
                n, = struct.unpack_from("<I", b, q + 43)
                out.roads.append(np.frombuffer(b, "<f4", 3 * n, q + 67).reshape(-1, 3))
                q += 12 * n + 67
                continue
            if kind not in SIZES:
                break                              # of no use here, and always the last in its node
            q += SIZES[kind]
        for i in range(8):
            if mask >> i & 1:
                p = node(p, deep + 1)
        return p
    if at < len(b):
        node(at, 0)
    return out


def cover(b: bytes, side: float, x0: float, y0: float, metres: int, per: int = 1):
    """the colours of a square of the land, 0 .. 1, [y, x] with y to the north, per pixels for a metre; side: that of the whole land"""
    picture = 131072
    n = max((len(b) - 42) // picture, 0)
    tiles, size = {}, metres * per
    out = np.zeros((size, size, 3), np.float32)
    first = len(b) - n * picture
    index = np.frombuffer(b, "<u2", (first - 42) // 2, first - (first - 42) // 2 * 2)
    # the table is as long as a full tree with n pictures says; what lies before it is a head of unknown length
    start = next((i for i in range(len(index)) if _whole(index[i:], n)), None)
    if start is None:
        raise FormatError("the colours of the land are of an unknown kind")
    index, p = index[start:], 0

    def tile(i):
        d = b[first + i * picture:][:65536]
        h = b"DDS " + struct.pack("<7I44x", 124, 0x1007, 256, 256, 65536, 0, 1) + struct.pack("<2I4s5I", 32, 4, b"DXT5", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x1000, 0, 0, 0, 0)
        a = np.asarray(Image.open(io.BytesIO(h + d)).convert("RGBA")).astype(np.float32) / 255
        c = np.clip(a[..., :3] / .68, 0, 1) ** (1 / 2.2) * (.52 + .48 * a[..., 3:] ** .7)
        return (c * .8 + c.mean(-1, keepdims=True) * .2).transpose(1, 0, 2)          # the details on top are greyer

    def walk(x, y, s):
        nonlocal p
        i = int(index[p])
        p += 1
        if i == 65535:
            return
        if x < x0 + metres and x + s > x0 and y < y0 + metres and y + s > y0:
            z = int(round(s * per))
            a = tile(i)
            a = np.repeat(np.repeat(a, z // 256, 0), z // 256, 1) if z >= 256 else a.reshape(z, 256 // z, z, 256 // z, 3).mean((1, 3))
            ax, ay = int(round((x - x0) * per)), int(round((y - y0) * per))
            u0, v0 = max(ax, 0), max(ay, 0)
            u1, v1 = min(ax + z, size), min(ay + z, size)
            out[v0:v1, u0:u1] = a[v0 - ay:v1 - ay, u0 - ax:u1 - ax]
        for k in range(4):
            walk(x + (k & 1) * s / 2, y + (k >> 1) * s / 2, s / 2)
    # the first way of the tree is what becomes y after the swap
    walk(0., 0., side)
    return out


def _whole(index, n):
    """does a tree begin here that uses every number once and ends where the table does"""
    if len(index) == 0 or index[0] == 65535:
        return False
    open_, used = 1, 0
    for i, v in enumerate(index):
        open_ += -1 if v == 65535 else 3
        used += v != 65535
        if v != 65535 and v >= n:
            return False
        if open_ == 0:
            return i == len(index) - 1 and used == n
    return False


def archetypes(files):
    out = {}
    for n in files.names(".xml", "entityarchetypes/"):
        try:
            root = ET.fromstring(files.read(n))
        except (ET.ParseError, TypeError):
            continue
        for p in root.iter("EntityPrototype"):
            out[((p.get("Library") or n.rsplit("/", 1)[1][:-4]) + "." + p.get("Name", "")).lower()] = p
    return out


def properties(e, kinds):
    """what is said about an entity and about its kind, names in lower case"""
    out = {}
    a = kinds.get((e.get("Archetype") or "").lower())
    for part in ([a] if a is not None else []) + [e]:
        for name in ("Properties", "Properties2"):
            for p in part.findall(name):
                for q in p.iter():
                    out.update((k.lower(), v) for k, v in q.attrib.items())
    return out


def matrix(e):
    """place, turn and size of an entity as 3x4"""
    def nums(key, other):
        try:
            v = [float(x) for x in e.get(key, other).split(",")]
            return v if len(v) == len(other.split(",")) else [float(x) for x in other.split(",")]
        except ValueError:
            return [float(x) for x in other.split(",")]
    w, x, y, z = nums("Rotate", "1,0,0,0")
    n = (w * w + x * x + y * y + z * z) ** .5 or 1
    w, x, y, z = w / n, x / n, y / n, z / n
    r = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                  [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                  [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]) * nums("Scale", "1,1,1")
    return np.column_stack([r, nums("Pos", "0,0,0")])


def placed(root):
    """{id: (entity, matrix in the world)}: some hang on another"""
    e = {x.get("EntityId"): x for x in root.iter("Entity") if x.get("EntityId")}
    done = {}

    def of(k, deep=0):
        if k not in done:
            m, up = matrix(e[k]), e[k].get("ParentId")
            if up in e and deep < 16:
                q = of(up, deep + 1)
                m = np.column_stack([q[:, :3] @ m[:, :3], q[:, :3] @ m[:, 3] + q[:, 3]])
            done[k] = m
        return done[k]
    return {k: (x, of(k)) for k, x in e.items()}
