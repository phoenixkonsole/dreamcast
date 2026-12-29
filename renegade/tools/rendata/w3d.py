"""Reads models of Renegade (.w3d) into plain arrays.

The structures are those of ww3d2/w3d_file.h in the published source.
"""
import struct
from dataclasses import dataclass, field

import numpy as np

SKIN = 0x00020000
GEOMETRY = 0x00FF0000
HIDDEN = 0x1000
TWO_SIDED = 0x2000
PHYSICAL, PROJECTILE, VEHICLE = 0x10, 0x20, 0x100


def chunks(data, start=0, end=None):
    """(id, start, end, has parts) of every chunk"""
    end = len(data) if end is None else end
    while start + 8 <= end:
        kind, size = struct.unpack_from("<II", data, start)
        size, parts = size & 0x7FFFFFFF, size >> 31
        if start + 8 + size > end:
            raise ValueError(f"chunk {kind:x} is longer than the one around it")
        yield kind, start + 8, start + 8 + size, bool(parts)
        start += 8 + size


def text(raw):
    return raw.split(b"\0")[0].decode("latin-1")


@dataclass
class Pass:
    materials: np.ndarray = None    # one or per corner
    shaders: np.ndarray = None      # one or per triangle
    dcg: np.ndarray = None          # colour per corner, RGBA
    dig: np.ndarray = None          # light per corner, RGB
    stages: list = field(default_factory=list)      # (textures, uv, uv indices per triangle)


@dataclass
class Look:
    """the materials of a mesh; a level has several versions of them"""
    shaders: list = field(default_factory=list)
    materials: list = field(default_factory=list)   # (name, attributes, ambient, diffuse, specular, emissive, shine, opacity, translucency, args)
    textures: list = field(default_factory=list)    # (name, attributes, animation, frames, rate)
    passes: list = field(default_factory=list)


@dataclass
class Mesh:
    name: str = ""
    container: str = ""
    flags: int = 0
    sort: int = 0
    vertices: np.ndarray = None
    normals: np.ndarray = None
    bones: np.ndarray = None
    triangles: np.ndarray = None
    surfaces: np.ndarray = None
    look: Look = None               # without prepared light
    prelit: dict = field(default_factory=dict)      # chunk id: Look

    @property
    def full(self):
        return f"{self.container}.{self.name}".lower() if self.container else self.name.lower()

    def best(self):
        """the look with light maps if there is one"""
        for k in (0x26, 0x25, 0x24, 0x23):
            if k in self.prelit:
                return self.prelit[k]
        return self.look


@dataclass
class Tree:
    name: str
    pivots: list                    # (name, parent, translation, quaternion x y z w)


@dataclass
class Model:
    """HLOD: meshes on the bones of a tree"""
    name: str
    tree: str
    lods: list                      # [(largest size, [(bone, name)])]
    aggregates: list
    proxies: list


@dataclass
class Box:
    name: str
    flags: int
    center: np.ndarray
    extent: np.ndarray


@dataclass
class Anim:
    name: str
    tree: str
    frames: int
    rate: float
    channels: dict                  # (pivot, 0..2 translation, 6 quaternion): array of frames
    visible: dict                   # pivot: array of bool


@dataclass
class File:
    meshes: dict = field(default_factory=dict)
    trees: dict = field(default_factory=dict)
    models: dict = field(default_factory=dict)
    boxes: dict = field(default_factory=dict)
    anims: dict = field(default_factory=dict)
    aggregates: dict = field(default_factory=dict)
    collections: dict = field(default_factory=dict)
    nodes: list = field(default_factory=list)       # (name, 3x4 matrix): other files placed in this one
    others: dict = field(default_factory=dict)      # chunk id: count, what is not read


def _array(data, a, b, kind, width=0):
    x = np.frombuffer(data, kind, (b - a) // np.dtype(kind).itemsize, a)
    return x.reshape(-1, width) if width else x


def _look(data, a, b, look):
    for kind, s, e, _ in chunks(data, a, b):
        if kind == 0x29:
            look.shaders = [bytes(data[i:i + 16]) for i in range(s, e, 16)]
        elif kind == 0x2A:
            for _, s2, e2, _ in chunks(data, s, e):
                name, info, args = "", None, ["", ""]
                for k, s3, e3, _ in chunks(data, s2, e2):
                    if k == 0x2C:
                        name = text(data[s3:e3])
                    elif k == 0x2D:
                        attributes, *c = struct.unpack_from("<I16B3f", data, s3)
                        info = (attributes, c[0:3], c[4:7], c[8:11], c[12:15], c[16], c[17], c[18])
                    elif k in (0x2E, 0x2F):
                        args[k - 0x2E] = text(data[s3:e3])
                look.materials.append((name, *info, args))
        elif kind == 0x30:
            for _, s2, e2, _ in chunks(data, s, e):
                name, info = "", (0, 0, 1, 0.0)
                for k, s3, e3, _ in chunks(data, s2, e2):
                    if k == 0x32:
                        name = text(data[s3:e3]).lower()
                    elif k == 0x33:
                        info = struct.unpack_from("<HHIf", data, s3)
                look.textures.append((name, *info))
        elif kind == 0x38:
            p = Pass()
            for k, s2, e2, _ in chunks(data, s, e):
                if k == 0x39:
                    p.materials = _array(data, s2, e2, "<u4")
                elif k == 0x3A:
                    p.shaders = _array(data, s2, e2, "<u4")
                elif k == 0x3B:
                    p.dcg = _array(data, s2, e2, "u1", 4)
                elif k == 0x3C:
                    p.dig = _array(data, s2, e2, "u1", 4)
                elif k == 0x48:
                    ids = uv = faces = None
                    for k3, s3, e3, _ in chunks(data, s2, e2):
                        if k3 == 0x49:
                            ids = _array(data, s3, e3, "<u4")
                        elif k3 == 0x4A:
                            uv = _array(data, s3, e3, "<f4", 2)
                        elif k3 == 0x4B:
                            faces = _array(data, s3, e3, "<u4", 3)
                    p.stages.append((ids, uv, faces))
            look.passes.append(p)


def _mesh(data, a, b):
    m, look = Mesh(), Look()
    for kind, s, e, _ in chunks(data, a, b):
        if kind == 0x1F:
            _, m.flags = struct.unpack_from("<II", data, s)
            m.name, m.container = text(data[s + 8:s + 24]), text(data[s + 24:s + 40])
            m.sort, = struct.unpack_from("<i", data, s + 56)
        elif kind == 0x02:
            m.vertices = _array(data, s, e, "<f4", 3)
        elif kind == 0x03:
            m.normals = _array(data, s, e, "<f4", 3)
        elif kind == 0x0E:
            m.bones = _array(data, s, e, "<u2", 4)[:, 0]
        elif kind == 0x20:
            t = _array(data, s, e, "<u4", 8)
            m.triangles, m.surfaces = t[:, :3], t[:, 3]
        elif 0x23 <= kind <= 0x26:
            m.prelit[kind] = Look()
            _look(data, s, e, m.prelit[kind])
    _look(data, a, b, look)
    m.look = look if look.passes else None
    return m


def _anim(data, a, b):
    anim = None
    for kind, s, e, _ in chunks(data, a, b):
        if kind == 0x201:
            _, name, tree, frames, rate = struct.unpack_from("<I16s16sII", data, s)
            anim = Anim(text(name), text(tree), frames, rate, {}, {})
        elif kind == 0x202:
            first, last, width, flags, pivot, _ = struct.unpack_from("<6H", data, s)
            v = np.frombuffer(data, "<f4", (last - first + 1) * width, s + 12).reshape(-1, width)
            full = np.concatenate([np.repeat(v[:1], first, 0), v, np.repeat(v[-1:], max(anim.frames - 1 - last, 0), 0)])
            anim.channels[pivot, flags] = full[:anim.frames]
        elif kind == 0x203:
            first, last, flags, pivot, default = struct.unpack_from("<4HB", data, s)
            bits = np.unpackbits(np.frombuffer(data, "u1", (last - first + 8) // 8, s + 9), bitorder="little")
            full = np.full(anim.frames, bool(default))
            full[first:last + 1] = bits[:last - first + 1][:anim.frames - first]
            anim.visible[pivot] = full
    return anim


def _coded(data, a, b):
    """compressed animation: only the kind with time codes, the other one is reported by its absence"""
    anim, flavour = None, 0
    for kind, s, e, _ in chunks(data, a, b):
        if kind == 0x281:
            _, name, tree, frames, rate, flavour = struct.unpack_from("<I16s16sIHH", data, s)
            anim = Anim(text(name), text(tree), frames, rate, {}, {})
        elif kind == 0x282 and flavour == 0:
            count, pivot, width, flags = struct.unpack_from("<IHBB", data, s)
            raw = np.frombuffer(data, "<u4", count * (width + 1), s + 8).reshape(count, width + 1)
            t = (raw[:, 0] & 0x7FFFFFFF).astype(int)
            step = raw[:, 0] >> 31
            v = raw[:, 1:].copy().view("<f4")
            out = np.zeros((anim.frames, width), "f4")
            for f in range(anim.frames):
                i = max(int(np.searchsorted(t, f, "right")) - 1, 0)
                if i + 1 >= count or step[i + 1]:
                    out[f] = v[i]
                else:
                    x, y, u = v[i], v[i + 1], (f - t[i]) / (t[i + 1] - t[i])
                    if width == 4 and np.dot(x, y) < 0:
                        y = -y
                    out[f] = x + (y - x) * max(u, 0)
            if width == 4:
                out /= np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9)
            anim.channels[pivot, flags] = out
        elif kind == 0x283:
            count, pivot, flags, default = struct.unpack_from("<IHBB", data, s)
            raw = np.frombuffer(data, "<u4", count, s + 8)
            t, on = (raw & 0x7FFFFFFF).astype(int), raw >> 31
            i = np.searchsorted(t, np.arange(anim.frames), "right") - 1
            anim.visible[pivot] = np.where(i < 0, bool(default), on[np.maximum(i, 0)] != 0)
    return anim, flavour


def _parts(data, a, b):
    size, found = 0.0, []
    for kind, s, e, _ in chunks(data, a, b):
        if kind == 0x703:
            _, size = struct.unpack_from("<If", data, s)
        elif kind == 0x704:
            bone, name = struct.unpack_from("<I32s", data, s)
            found.append((bone, text(name).lower()))
    return size, found


def read(data):
    out = File()
    for kind, a, b, _ in chunks(data):
        if kind == 0x00:
            m = _mesh(data, a, b)
            out.meshes[m.full] = m
        elif kind == 0x100:
            name, pivots = "", []
            for k, s, e, _ in chunks(data, a, b):
                if k == 0x101:
                    name = text(data[s + 4:s + 20])
                elif k == 0x102:
                    for i in range(s, e, 60):
                        n, parent, *v = struct.unpack_from("<16sI10f", data, i)
                        pivots.append((text(n), parent if parent != 0xFFFFFFFF else -1, np.array(v[:3]), np.array(v[6:])))
            out.trees[name.lower()] = Tree(name, pivots)
        elif kind == 0x200:
            anim = _anim(data, a, b)
            out.anims[f"{anim.tree}.{anim.name}".lower()] = anim
        elif kind == 0x280:
            anim, flavour = _coded(data, a, b)
            if flavour:
                out.others[0x280] = out.others.get(0x280, 0) + 1
            else:
                out.anims[f"{anim.tree}.{anim.name}".lower()] = anim
        elif kind == 0x700:
            m = None
            for k, s, e, _ in chunks(data, a, b):
                if k == 0x701:
                    m = Model(text(data[s + 8:s + 24]), text(data[s + 24:s + 40]).lower(), [], [], [])
                elif k == 0x702:
                    m.lods.append(_parts(data, s, e))
                elif k == 0x705:
                    m.aggregates = _parts(data, s, e)[1]
                elif k == 0x706:
                    m.proxies = _parts(data, s, e)[1]
            m.lods.reverse()        # the file begins with the simplest one
            out.models[m.name.lower()] = m
        elif kind == 0x740:
            _, flags, name = struct.unpack_from("<II32s", data, a)
            v = struct.unpack_from("<6f", data, a + 44)
            out.boxes[text(name).lower()] = Box(text(name), flags, np.array(v[:3]), np.array(v[3:]))
        elif kind == 0x600:
            name, base, subs = "", "", []
            for k, s, e, _ in chunks(data, a, b):
                if k == 0x601:
                    name = text(data[s + 4:s + 20])
                elif k == 0x602:
                    base, count = text(data[s:s + 32]), struct.unpack_from("<I", data, s + 32)[0]
                    subs = [(text(data[i:i + 32]).lower(), text(data[i + 32:i + 64])) for i in range(s + 36, s + 36 + 64 * count, 64)]
            out.aggregates[name.lower()] = (base.lower(), subs)
        elif kind == 0x420:
            name, objects = "", []
            for k, s, e, _ in chunks(data, a, b):
                if k == 0x421:
                    name = text(data[s + 4:s + 20])
                elif k == 0x422:
                    objects.append(text(data[s:e]).lower())
                elif k == 0x424:
                    v = struct.unpack_from("<I12fI", data, s)
                    out.nodes.append((text(data[s + 56:e]).lower(), np.array(v[1:13]).reshape(4, 3).T))
            out.collections[name.lower()] = objects
        else:
            out.others[kind] = out.others.get(kind, 0) + 1
    return out
