"""The cars: every part that can be bolted on, pictures, rims, and the numbers they drive by.

In the files x is ahead, y left, z up; the console wants x right, y up, z ahead. (c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import re
import struct

import numpy as np
from PIL import Image

from . import pictures
from .bundle import key_of, FormatError, find, pictures as pictures_of, solids
from .pack import strips

BODY, BASE, FRONT, REAR, SKIRT, HOOD, SPOILER, ROOF, TRUNK, HEAD, TAIL, WHEEL = range(12)
PART = {"BODY": BODY, "BASE": BASE, "FRONT_BUMPER": FRONT, "REAR_BUMPER": REAR, "SKIRT": SKIRT, "HOOD": HOOD, "SPOILER": SPOILER,
        "ROOF": ROOF, "TRUNK": TRUNK, "HEADLIGHT": HEAD, "BRAKELIGHT": TAIL, "WHEEL": WHEEL, "TIRE_FRONT": WHEEL}
WIDE = 16                               # kits from here on are bodies that bring their own bumpers
VINYLS = ("TRIBAL12", "FLAME11", "STRIPES212", "TRIBAL235", "STREAK8", "WILD316", "TEAR205", "STRIPES245", "MODERN231", "LIGHTNING313", "SPLASH307", "STREAK5", "HOOD5", "TRIBAL5")
NVINYL = 10
VERT = np.dtype([("p", "<i2", 3), ("n", "i1", 3), ("shade", "u1"), ("uv", "<i2", 2)])
SKIN = 0xFFFF                           # instead of the number of a picture: the paint of the car


class Numbers:
    """what the game says of a car: torque in 1000 Nm, sizes in metres, mass in tonnes"""

    def __init__(self, f):
        self.mass, self.length, self.width, self.high = f[136:140]
        order = (84, 72, 96, 108)               # front right and left, rear right and left: z of the file is up
        self.wheels = [(-f[k + 1], f[k + 2], f[k], f[k + 4], f[k + 5]) for k in order]
        self.wheels = sorted(self.wheels, key=lambda w: (-w[2], w[0]))
        self.final, self.rear = f[178], f[180]
        self.reverse, self.gears = -f[184], [g for g in f[186:192] if g > 0]
        self.idle, self.red, self.most = f[192:195]
        self.torque = list(f[196:205])
        self.more = [[b for b in f[k:k + 9]] for k in (304, 320, 336)]
        self.brakes = f[225:228]

    def pack(self):
        g = (self.gears + [0] * 6)[:6]
        return struct.pack("<4f", self.mass, self.length, self.width, self.high) + b"".join(struct.pack("<5f", *w) for w in self.wheels) \
            + struct.pack("<7f", self.final, self.rear, self.reverse, self.idle, self.red, self.most, float(len(self.gears))) + struct.pack("<6f", *g) \
            + struct.pack("<9f", *self.torque) + b"".join(struct.pack("<9f", *m) for m in self.more)


def numbers(globalb) -> dict:
    out = {}
    for p, n in find(globalb, 0x34600):
        for o in range(p + 8, p + n - 3215, 3216):
            name = globalb[o:o + 16].split(b"\0")[0].decode("latin1")
            f = struct.unpack_from("<804f", globalb, o)
            if name and .5 < f[136] < 40 and all(np.isfinite(f[72:205])):
                out[name] = Numbers(f)
    if not out:
        raise FormatError("no numbers for the cars")
    return out


def _mesh(s, name_of, turn=True):
    """(corners, batches [(name of the picture, rows)]) of a solid"""
    order = [1, 2, 0]
    v, n = s.v[:, order] * (-1, 1, 1), (s.n if s.n is not None else np.zeros_like(s.v))[:, order] * (-1, 1, 1)
    rec, rows, base = [], [], 0
    for t in np.unique(s.tex):
        name = name_of(int(s.pics[min(t, len(s.pics) - 1)]))
        if name is None:
            continue
        k = s.tris[s.tex == t]
        use, at = np.unique(k, return_inverse=True)
        uv = s.uv[use].astype(float)
        uv = uv - np.floor(np.median(uv, 0)) if name != SKIN else uv
        r = np.zeros(len(use), VERT)
        r["p"], r["uv"] = np.rint(v[use] * 4096).clip(-32767, 32767), np.rint(uv * 2048).clip(-32767, 32767)
        length = np.linalg.norm(n[use], axis=1, keepdims=True)
        r["n"] = np.rint(n[use] / np.where(length > 1e-6, length, 1) * 127)
        r["shade"] = np.rint((s.col[use, :3].mean(1) / 255) ** .55 * 255)
        r, back = np.unique(r, return_inverse=True)
        rows.append((name, np.array(strips(back.reshape(-1)[at.reshape(-1, 3)] + base), "<u2")))
        rec.append(r)
        base += len(r)
    return (np.concatenate(rec).tobytes() if rec else b""), base, rows


def paint_picture(line, vinyl=None, side=256):
    """red: how much of it is paint, green: how much is the colour of the vinyl, blue: what is neither"""
    a = line.astype(float) / 255
    d, grey = a[:, :, 3], a[:, :, :3].max(2)
    h, w = d.shape
    if vinyl is not None:
        x = np.asarray(Image.fromarray(vinyl).resize((w, h), Image.BOX)).astype(float) / 255
        v = x[:, :, 3] * np.maximum(.35, x[:, :, :3].max(2))
    else:
        v = np.zeros_like(d)
    out = np.stack(((1 - d) * (1 - v), (1 - d) * v, d * grey, np.ones_like(d)), 2)
    return np.asarray(Image.fromarray((out * 255).astype(np.uint8)).resize((side, side), Image.BOX))


class Pool:
    """the pictures of a file: each once, with its key"""

    def __init__(self, known):
        self.known, self.names, self.jobs, self.keys = known, {}, [], []

    def number(self, key, most=128):
        if key not in self.names:
            p = self.known.get(key)
            if p is None:
                return None
            rgba = p.rgba()
            kind, _ = pictures.kind_of(p)
            if kind == pictures.THROUGH:
                kind = pictures.HOLES if (rgba[:, :, 3] < 40).mean() > .02 else pictures.PLAIN
                if kind == pictures.PLAIN:
                    rgba = rgba.copy()
                    rgba[:, :, 3] = 255
            self.names[key] = len(self.jobs)
            self.jobs.append((rgba, kind, pictures.side_of(rgba.shape, most)))
            self.keys.append(key)
        return self.names[key]

    def add(self, key, rgba, kind, side):
        self.jobs.append((rgba, kind, side))
        self.keys.append(key)
        return len(self.jobs) - 1

    def pack(self):
        table, body = b"", b""
        for (rgba, kind, side), key in zip(self.jobs, self.keys):
            d = pictures.encode(rgba, kind, side)
            table += struct.pack("<IIHBB", key, len(body), side, kind, 0)
            body += d + bytes(-len(d) % 32)
        return table, body


def _write(magic, name, numbers_, meshes, pool, first_skin, nskin, extra=b""):
    """meshes: [(part, kit, lod, data, corners, rows)]"""
    mesh, batch, index, verts, nb, ni, nv = b"", b"", b"", b"", 0, 0, 0
    for part, kit, lod, data, n, rows in meshes:
        mesh += struct.pack("<BBBBHHII", part, kit, lod, 0, n, len(rows), nv, nb)
        for k, x in rows:
            batch += struct.pack("<HHI", k, len(x), ni)
            index += x.tobytes()
            ni += len(x)
        nb += len(rows)
        verts += data
        nv += n
    table, body = pool.pack()
    parts = [numbers_, extra, mesh, batch, index, verts, table, body]
    at, off = 96, []
    for k, p in enumerate(parts):
        parts[k] = p + bytes(-len(p) % 32)
        off.append(at)
        at += len(parts[k])
    head = magic + struct.pack("<7I", at, len(meshes), nb, ni, len(pool.jobs), first_skin, nskin) + struct.pack("<8I", *off)
    return (head + name.encode("ascii", "replace")[:31].ljust(32, b"\0")).ljust(96, b"\0") + b"".join(parts)


def _middle(s):
    v = s.v[:, [1, 2, 0]] * (-1, 1, 1)
    r = v[v[:, 0] > 0] if (v[:, 0] > 0).any() else v
    return r.mean(0)


def pack_car(name, title, geometry, textures, vinyls, common, num) -> bytes:
    """a car to drive. SNC1"""
    known = dict(common)
    for p in pictures_of(textures):
        known[p.key] = p
    pool, skin, left_out = Pool(known), key_of(name + "_SKIN1"), set()
    own = {}
    for a in ["KIT00"] + ["STYLE%02d" % k for k in range(1, 8)]:
        for side in ("LEFT", "RIGHT"):
            own[key_of(f"{name}_{a}_HEADLIGHT_{side}")] = key_of(f"{name}_{a}_HEADLIGHT_ON"), key_of(f"{name}_{a}_HEADLIGHT_OFF")
            own[key_of(f"{name}_{a}_BRAKELIGHT_{side}")] = key_of(f"{name}_{a}_BRAKELIGHT_OFF"), key_of(f"{name}_{a}_BRAKELIGHT_ON")
            for b in ("HEADLIGHT", "BRAKELIGHT"):
                left_out.add(key_of(f"{name}_{a}_{b}_GLASS_{side}"))
    for w in ("WINDOW_LEFT_FRONT", "WINDOW_RIGHT_FRONT", "WINDOW_LEFT_REAR", "WINDOW_RIGHT_REAR", "WINDOW_FRONT", "WINDOW_REAR"):
        own[key_of(w)] = (key_of("WINDOW"),)
    left_out.add(key_of("DRIVER"))
    grey = None

    def name_of(k):
        nonlocal grey
        if k == skin:
            return SKIN
        if k in left_out:
            return None
        for c in own.get(k, (k,)):
            n = pool.number(c)
            if n is not None:
                return n
        if grey is None:
            grey = pool.add(1, np.full((8, 8, 4), (40, 40, 44, 255), np.uint8), pictures.PLAIN, 8)
        return grey

    meshes, front, tail = [], None, None
    for s in solids(geometry):
        m = re.match(re.escape(name) + r"_(?:(KIT|STYLE|KITW)(\d\d)_)?([A-Z_]+)_([ABCD])$", s.name)
        if not m or m[3] not in PART or not len(s.tris):
            continue
        part, kit, lod = PART[m[3]], int(m[2] or 0), "ABCD".index(m[4])
        if m[1] == "KITW":
            kit += WIDE - 1
        if m[1] == "STYLE" and part in (HEAD, TAIL):        # one pair of lamps is enough
            continue
        if part == HEAD and lod == 0:
            front = _middle(s)
        if part == TAIL and lod == 0:
            tail = _middle(s)
        data, n, rows = _mesh(s, name_of)
        if rows:
            meshes.append((part, kit, lod, data, n, rows))
    if not any(m[0] == BODY for m in meshes):
        raise FormatError(f"{name} has no body")
    meshes.sort(key=lambda m: m[:3])
    line = known.get(key_of(name + "_DOORLINE"))
    line = line.rgba() if line else np.zeros((256, 256, 4), np.uint8)
    drawn = {p.name[len(name) + 1:]: p for p in pictures_of(vinyls) if p.name.startswith(name + "_") and not p.name.endswith(("_MASK", "_MA", "_MAS", "_M", "_"))}
    chosen = [v for v in VINYLS if v in drawn] + [v for v in sorted(drawn) if re.fullmatch(r"\d+", v)]
    first = pool.add(2, paint_picture(line), pictures.PLAIN, 256)
    for v in chosen[:NVINYL]:
        pool.add(2, paint_picture(line, drawn[v].rgba()), pictures.PLAIN, 256)
    lights = np.array([front if front is not None else (.6, .6, 2), tail if tail is not None else (.6, .7, -2)], "<f4").tobytes()
    return _write(b"SNC1", title, num.pack(), meshes, pool, first, len(pool.jobs) - first, lights)


def pack_traffic(name, geometry, common, num) -> bytes:
    """a car that is only in the way"""
    pool, skin = Pool(common), {key_of(name + "_SKIN%d" % k) for k in range(1, 9)}
    window = {key_of("WINDOW_TRAFFIC")}

    def name_of(k):
        if k in skin:
            return SKIN
        n = pool.number(k, 64)
        return n
    meshes = []
    for s in solids(geometry):
        m = re.match(re.escape(name) + r"_(BODY|TIRE_FRONT)_([ABCD])$", s.name)
        if m and len(s.tris):
            data, n, rows = _mesh(s, name_of)
            if rows:
                meshes.append((PART[m[1]], 0, "ABCD".index(m[2]), data, n, rows))
    skins = [common[k] for k in (key_of(name + "_SKIN%d" % k) for k in range(1, 9)) if k in common][:4]
    if not skins or not any(m[0] == BODY for m in meshes):
        raise FormatError(f"{name} is not complete")
    first = len(pool.jobs)
    for p in skins:
        rgba = p.rgba().copy()
        rgba[:, :, 3] = 255
        pool.add(p.key, rgba, pictures.PLAIN, 128)
    return _write(b"SNC1", name, num.pack(), sorted(meshes, key=lambda m: m[:3]), pool, first, len(skins),
                  np.array([(.65, .65, num.length / 2), (.65, .75, -num.length / 2)], "<f4").tobytes())


def pack_wheels(geometry, textures, most=16):
    """rims: each its own small file in one, SNW1: number, then place and size of each"""
    known = {p.key: p for p in pictures_of(textures)}
    some = {}
    for s in solids(geometry):
        m = re.match(r"([A-Z]+_STYLE\d\d)_18_25_([ABC])$", s.name)
        if m and len(s.tris):
            some.setdefault(m[1], {})["ABC".index(m[2])] = s
    names = [n for n in sorted(some) if 0 in some[n]]
    makers = {}
    for n in names:                             # one of each maker, then a second one
        makers.setdefault(n.split("_")[0], []).append(n)
    names = [r[k] for k in range(8) for r in makers.values() if len(r) > k][:most]
    files = []
    for n in names:
        pool = Pool(known)
        meshes = []
        for lod, s in sorted(some[n].items()):
            data, c, rows = _mesh(s, lambda k: pool.number(k))
            if rows:
                meshes.append((WHEEL, 0, lod, data, c, rows))
        if meshes:
            files.append(_write(b"SNC1", n.replace("_STYLE", " "), b"\0" * 32, meshes, pool, 0, 0))
    head, at = b"SNW1" + struct.pack("<I", len(files)), 2048
    for f in files:
        head += struct.pack("<2I", at, len(f))
        at += len(f) + -len(f) % 2048
    return head.ljust(2048, b"\0") + b"".join(f + bytes(-len(f) % 2048) for f in files), len(files)
