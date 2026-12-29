"""Levels of Wolfenstein: Enemy Territory as the Dreamcast needs them.

A level of the PC takes about 15 MB and as much again for what the engine
makes of it; the console has 16 MB for everything. So all of it is prepared
here: every part is a file with the bytes the engine keeps in memory.

  * Surfaces with the same shader close to each other become one mesh of at
    most 255 vertices. Curved surfaces become triangles.
  * A vertex takes 12 bytes instead of 44, an index one instead of four.
  * The six axial sides of a brush are its box, the others have their plane
    with them, and a table of 180000 planes is not needed any more.
  * Curved surfaces collide as thin brushes.

(c) 2026 Pascal Papara. GPL-3.0-or-later. Needs numpy.
"""
import binascii
import re
import struct

import numpy as np

from .simpler import in_strips

IDENT = 0x36544544          # "DET6"
ENTS, SHADERS, PLANES, NODES, LEAFS, LEAFSURFS, LEAFBRUSHES, MODELS, BRUSHES, SIDES, VERTS, INDEXES, FOGS, SURFS, LMAPS, GRID, VIS \
    = range(17)
PLANAR, PATCH, SOUP, FLARE, FOLIAGE = 1, 2, 3, 4, 5
SURF_NODRAW, SURF_SKY = 0x80, 0x4
PARTS = 24, 64, 160        # meshes with parts up to these radii are apart: small ones are not drawn far away
CELL = 640                  # meshes are not larger than this, unless one surface is
MOST = 255                  # vertices of a mesh
TOLERANCE = 5.0             # of curves, in units
HAS_LIGHT, HAS_COLOR, HAS_PLANE, WIDE = 1, 2, 4, 8


def brighter(c):
    """R_ColorShiftLightingBytes() for r_mapOverBrightBits 2; c: [..., 3]"""
    c = c.astype(np.int64) << 2
    top = c.max(-1, keepdims=True)
    return np.where(top > 255, c * 255 // np.maximum(top, 1), c).astype("u1")


def shader_entries(text):
    """{name: body} of a shader file, in small letters."""
    text = re.sub(r"//[^\n]*|/\*.*?\*/", "", text.replace("\r", ""), flags=re.S).lower().replace("\\", "/")
    out, depth, name, body = {}, 0, "", []
    for word in re.findall(r"[{}\n]|[^\s{}]+", text):
        if word == "{":
            depth += 1
        elif word == "}":
            depth = max(depth - 1, 0)
            if not depth:
                out.setdefault(name, " ".join(body))
                body = []
        if depth:
            body.append(word)
        elif word not in "{}\n":
            name = word
    return out


# --------------------------------------------------------------------- meshes
def bezier(p, t):
    return p[0] * (1 - t) ** 2 + p[1] * 2 * t * (1 - t) + p[2] * t ** 2


def patch(points, w, h):
    """points: [h * w, n] control points, position first. Returns vertices and triangles."""
    p = points.reshape(h, w, -1)

    def steps(q, spans):            # q: [n, ..., k], how fine every span has to be
        out = []
        for s in range(spans):
            a, b, c = q[2 * s], q[2 * s + 1], q[2 * s + 2]
            bend = np.linalg.norm((a[..., :3] - 2 * b[..., :3] + c[..., :3]), axis=-1).max() / 4
            n = 1
            while bend / (n * n) > TOLERANCE and n < 8:
                n *= 2
            if bend <= .1:
                n = 1
            out += [(s, k / n) for k in range(n)]
        return out + [(spans - 1, 1.0)]
    cols, rows = steps(p.transpose(1, 0, 2), (w - 1) // 2), steps(p, (h - 1) // 2)
    line = np.stack([bezier(p[:, 2 * s:2 * s + 3].transpose(1, 0, 2), t) for s, t in cols], 1)      # [h, cols, k]
    v = np.stack([bezier(line[2 * s:2 * s + 3], t) for s, t in rows])                               # [rows, cols, k]
    nc, nr = len(cols), len(rows)
    a = (np.arange(nr - 1)[:, None] * nc + np.arange(nc - 1)).reshape(-1)
    tris = np.concatenate([np.stack([a, a + nc, a + 1], 1), np.stack([a + 1, a + nc, a + nc + 1], 1)])
    return v.reshape(nr * nc, -1), tris


def positions(p, middle):
    """32 bit for a place: 11, 11 and 10 bit from the middle of the mesh, in steps of 1/8 to 1 unit of the grid of
    the level, so that neighbours meet. Returns them and the logarithm of the step; None if that is not exact enough."""
    for log in range(-3, 1):
        step = 2.0 ** log
        at = np.rint(p / step) - np.floor(middle / step) + (1024, 1024, 512)
        if at.min() >= 0 and (at.max(0) < (2048, 2048, 1024)).all():
            if log > -2 and np.abs(np.rint(p / step) * step - p).max() > .26:
                break
            at = at.astype("<u4")
            return (at[:, :1] | at[:, 1:2] << 11 | at[:, 2:] << 22), log
    return None, 0


def axis_code(n):
    n = n.astype(np.float64)
    n = n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    return np.stack([np.rint(np.arccos(np.clip(n[:, 2], -1, 1)) * 256 / (2 * np.pi)).astype(int) & 255,
                     np.rint(np.arctan2(n[:, 1], n[:, 0]) * 256 / (2 * np.pi)).astype(int) & 255], 1)


class Meshes:
    """Collects the packed meshes of a level."""

    def __init__(self, scale, pictures=()):
        self.pictures = pictures        # of the light
        self.scale, self.verts, self.indexes, self.surfs, self.at, self.first = scale, [], [], [], 0, 0

    def add(self, v, tris, shader, fog, flags, plane, light, largest=510):
        """v: [n, 14] position 3, texture 2, light 2, normal 3, color 4. Returns the numbers of the meshes."""
        done, new = [], []
        for part in self.cut(tris):
            use, index = np.unique(part, return_inverse=True)
            new.append((v[use], index.reshape(-1)))
        for q, index in new:
            n = len(q)
            index = in_strips(index).reshape(-1)
            st = q[:, 3:5].astype(np.float64)
            st = st - np.floor(st.min(0)) if abs(st).max() > 64 else st
            low = st.min(0)
            step = np.maximum((st.max(0) - low) / 65535, 1e-9)
            low3, high3 = q[:, :3].min(0), q[:, :3].max(0)
            middle = ((low3 + high3) / 2).astype("<f4")
            places, grid = positions(q[:, :3].astype(np.float64), middle.astype(np.float64))
            if places is None:
                places = np.concatenate([np.rint(q[:, :3] * self.scale).astype("<i2"), np.zeros((n, 1), "<i2")], 1)
            wide = WIDE if places.shape[1] == 4 else 0
            rows = [np.ascontiguousarray(places).view("u1").reshape(n, -1), np.rint((st - low) / step).astype("<u2").view("u1").reshape(n, 4)]
            if flags & HAS_LIGHT:
                rows.append(np.rint(np.clip(q[:, 5:7], 0, 1) * 65535).astype("<u2").view("u1").reshape(n, 4))
            if flags & HAS_COLOR:
                rows.append(q[:, 10:14].astype("u1"))
            raw = np.concatenate(rows, 1)
            normal, dist = (0, 0, 0), 0.0
            if plane is not None:
                normal, dist = plane, float((q[:, :3] @ plane).min())
            # srfGeneric_t in tr_local.h
            self.surfs.append(struct.pack("<i3fff3hH 2f2f iiBBBb iii", 0, *middle, np.linalg.norm(high3 - middle), dist,
                                          *(int(round(c * 32767)) for c in normal), len(index), *low, *step, self.at, self.first,
                                          n, flags | wide | (HAS_PLANE if plane is not None else 0), fog + 1, grid,
                                          light, shader, 0) + self.mean_light(q, index, light) + bytes([min(int(largest + 1) // 2, 255)]))        # light: number of the light map
            self.verts.append(raw.tobytes())
            self.indexes.append(index.astype("u1").tobytes())
            self.at += raw.size
            self.first += len(index)
            done.append(len(self.surfs) - 1)
        return done

    def mean_light(self, q, index, light):
        """The color of the light on a mesh: from far away it is drawn with this one, and only once."""
        if not 0 <= light < len(self.pictures):
            return b"\xff\xff\xff"
        p = self.pictures[light]
        t = q[index.reshape(-1, 3)]
        area = np.linalg.norm(np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]), axis=1) + 1e-3
        at = np.concatenate([t.mean(1)[:, 5:7]] + [t[:, k, 5:7] * .6 + t.mean(1)[:, 5:7] * .4 for k in range(3)])
        x = np.clip(at[:, 0] * p.shape[1], 0, p.shape[1] - 1).astype(int)
        y = np.clip(at[:, 1] * p.shape[0], 0, p.shape[0] - 1).astype(int)
        c = np.average(p[y, x, :3], axis=0, weights=np.tile(area, 4))
        return bytes(int(v) for v in np.clip(np.rint(c), 0, 255))

    @staticmethod
    def cut(tris):
        """Parts with at most MOST vertices."""
        if len(np.unique(tris)) <= MOST:
            return [tris]
        out, used, start = [], set(), 0
        for k, t in enumerate(tris.tolist()):
            if len(used | set(t)) > MOST:
                out.append(tris[start:k])
                used, start = set(), k
            used.update(t)
        return out + [tris[start:]]


def merge_vertices(v, tris):
    """One of those that are the same."""
    key = np.concatenate([np.rint(v[:, :3] * 8), np.rint(v[:, 3:5] * 512), np.rint(v[:, 5:7] * 8192), np.rint(v[:, 7:10] * 16),
                          np.rint(v[:, 10:] / 4)], 1).astype(np.int64)
    _, first, inverse = np.unique(key, axis=0, return_index=True, return_inverse=True)
    tris = inverse.reshape(-1)[tris]
    good = (tris[:, 0] != tris[:, 1]) & (tris[:, 1] != tris[:, 2]) & (tris[:, 0] != tris[:, 2])
    return v[first], tris[good]


def meshes(surf, vert, index, models, shader_flags, entry, names, pictures):
    """Returns the packed meshes, their numbers for every old surface, and first and number for every model."""
    biggest = max(np.abs(vert["xyz"]).max(), 1)
    scale = 8.0
    while biggest * scale > 32760:
        scale /= 2
    out = Meshes(scale, pictures)
    new = [[] for _ in surf]
    where = []
    for first, count in models:
        begin = len(out.surfs)
        groups, single = {}, []
        for k in range(first, first + count):
            s = surf[k]
            sh, fog, kind, fv, nv, fi, ni = (int(x) for x in s[:7])
            flags = int(shader_flags[sh])
            if flags & SURF_NODRAW or kind not in (PLANAR, PATCH, SOUP) or not nv:
                continue
            body = entry.get(names[sh], "")
            q = vert[fv:fv + nv]
            v = np.concatenate([q["xyz"], q["st"], q["light"], q["normal"], q["color"].astype("<f4")], 1).astype(np.float32)
            if kind == PATCH:
                v, tris = patch(v, int(s[24]), int(s[25]))
                v[:, 10:] = np.clip(v[:, 10:], 0, 255)
            else:
                tris = index[fi:fi + ni].reshape(-1, 3)
            colored = bool(re.search("(rgbgen|alphagen) (exact)?vertex", body)) or not body
            lit = int(s[7]) >= 0
            light = int(s[7]) if lit else -3          # LIGHTMAP_BY_VERTEX
            form = HAS_LIGHT * lit | HAS_COLOR * (colored or not lit)
            if flags & SURF_SKY:
                form = HAS_COLOR
            if "autosprite" in body or "portal" in body or flags & SURF_SKY:
                single.append((k, v, tris, sh, fog, form, light))
                continue
            normal = None
            if kind == PLANAR:
                n = s[20:23].astype("<i4").view("<f4").astype(np.float64)
                normal = tuple(np.round(n, 3) + 0.0)
            c = tuple(((v[:, :3].min(0) + v[:, :3].max(0)) / 2 // CELL).astype(int))
            size = float(np.linalg.norm(v[:, :3].max(0) - v[:, :3].min(0))) / 2
            c += next((i for i, most in enumerate(PARTS) if size <= most), len(PARTS)),
            groups.setdefault((sh, fog, form, light, c), {}).setdefault(normal, []).append((k, v, tris, n if normal else None))
        for k, v, tris, sh, fog, form, light in single:
            new[k] += out.add(v, tris, sh, fog, form, None, light)
        for (sh, fog, form, light, c), by_normal in groups.items():
            rest, jobs = [], []
            for normal, items in by_normal.items():
                if normal is None or sum(len(i[2]) for i in items) < 12:
                    rest += items
                else:
                    jobs.append((items, items[0][3]))
            if rest:
                jobs.append((rest, rest[0][3] if len(rest) == 1 else None))
            for items, plane in jobs:
                base = np.cumsum([0] + [len(i[1]) for i in items])
                v = np.concatenate([i[1] for i in items])
                tris = np.concatenate([i[2] + b for i, b in zip(items, base)])
                v, tris = merge_vertices(v, tris)
                if not len(tris):
                    continue
                numbers = out.add(v, tris, sh, fog, form, plane, light, (PARTS + (510,))[c[3]])
                for i in items:
                    new[i[0]] += numbers
        where.append((begin, len(out.surfs) - begin))
    return out, new, where


# ------------------------------------------------------------------ collisions
def side(normal, dist, middle, kind):
    """cbrushside_t: a plane with twice 13 bit for the normal, exact in the middle of the brush."""
    n = np.asarray(normal, np.float64)
    n = n / np.abs(n).sum()
    x, y = float(n[0]), float(n[1])
    if n[2] < 0:
        x, y = (1 - abs(y)) * (1 if x >= 0 else -1), (1 - abs(x)) * (1 if y >= 0 else -1)
    best = None
    for a in (int(np.floor(x * 4095)), int(np.ceil(x * 4095))):
        for b in (int(np.floor(y * 4095)), int(np.ceil(y * 4095))):
            q = np.array([a / 4095, b / 4095, 1 - abs(a / 4095) - abs(b / 4095)])
            if q[2] < 0:
                q[0], q[1] = (1 - abs(b / 4095)) * (1 if a >= 0 else -1), (1 - abs(a / 4095)) * (1 if b >= 0 else -1)
            q /= np.linalg.norm(q)
            if best is None or q @ normal > best[0]:
                best = q @ normal, a, b, q
    _, a, b, q = best
    return struct.pack("<If", a + 4096 | b + 4096 << 13 | kind << 26, dist + float((q - normal) @ middle))


def patch_brushes(points, w, h):
    """[(low, high, [(normal, dist)])]: every four-sided or three-sided piece of a curve, four units thick."""
    v, tris = patch(points, w, h)
    out = []
    half = len(tris) // 2
    for a, b in zip(tris[:half], tris[half:]):
        quad = v[[a[0], a[1], b[2], a[2]], :3].astype(np.float64)
        flat = None
        for corner in ([quad], [quad[[0, 1, 3]], quad[[3, 1, 2]]]):
            made = []
            for p in corner:
                n = np.cross(p[1] - p[0], p[2] - p[0])
                size = np.linalg.norm(n)
                if size < 1e-3:
                    if len(p) == 4:
                        n = np.cross(p[2] - p[0], p[3] - p[0])
                        size = np.linalg.norm(n)
                    if size < 1e-3:
                        continue
                n = -n / size
                d = p @ n
                if len(p) == 4 and np.ptp(d) > .25:
                    flat = False
                    break
                planes = [(n, d.max()), (-n, 4 - d.min())]
                good = True
                for i in range(len(p)):
                    e = p[(i + 1) % len(p)] - p[i]
                    if np.linalg.norm(e) < .01:
                        continue
                    m = np.cross(n, e)
                    m /= np.linalg.norm(m)
                    if (p @ m).mean() > p[i] @ m:
                        m = -m
                    if (p @ m).max() > p[i] @ m + .25:
                        good = False
                    planes.append((m, p[i] @ m))
                if not good and len(p) == 4:
                    flat = False
                    break
                both = np.concatenate([p, p - 4 * n])
                made.append((both.min(0), both.max(0), planes))
            else:
                out += made
                break
    return out


def collisions(brush, brush_side, plane, surf, vert, models, contents, flags):
    """Returns brushes, sides and for every model the brushes behind its own that were curves: {surface: [brush]}."""
    sides, out, axial, kinds = [], [], {}, {}
    count = 0
    # 16 bit for every edge: quarters of a unit from the middle of the level, or halves in a large one
    ends = [(-plane[brush_side[f + k, 0], 3], plane[brush_side[f + k + 1, 0], 3]) for f, n, _ in brush.tolist() for k in (0, 2, 4)]
    ends = np.asarray(ends, np.float64).reshape(-1, 3, 2)
    least, most = ends[:, :, 0].min(0), ends[:, :, 1].max(0)
    origin = np.rint((least + most) / 2)
    scale = next(k for k in (4, 2, 1, .5) if (most - least).max() / 2 * k < 32700)

    def add(low, high, shader, six, rest):
        nonlocal count
        number = axial.setdefault(six, len(axial))
        # cbrush_t in cm_local.h
        out.append(struct.pack("<6h5H", *(int(x) for x in np.clip(np.floor((low - origin) * scale + .01), -32767, 32767)),
                               *(int(x) for x in np.clip(np.ceil((high - origin) * scale - .01), -32767, 32767)),
                               0, count & 65535, count >> 16 << 8 | len(rest), shader, number))
        middle = (low + high) / 2
        sides.extend(side(n, d, middle, kinds.setdefault(int(flags[s]), len(kinds))) for n, d, s in rest)
        count += len(rest)
    for first, number, shader in brush.tolist():
        s = brush_side[first:first + number]
        p = plane[s[:, 0]]
        low, high = -p[[0, 2, 4], 3].astype(np.float64), p[[1, 3, 5], 3].astype(np.float64)
        add(low, high, shader, tuple(s[:6, 1].tolist()), [(p[i, :3].astype(np.float64), float(p[i, 3]), int(s[i, 1])) for i in range(6, number)])
    curves = {}
    boxes = {}
    for k in range(len(surf)):
        s = surf[k]
        if s[2] != PATCH or not contents[s[0]]:
            continue
        q = vert[s[3]:s[3] + s[4]]["xyz"]
        for low, high, planes in patch_brushes(q, int(s[24]), int(s[25])):
            curves.setdefault(k, []).append(len(out))
            boxes[len(out)] = low, high
            add(low, high, int(s[0]), (int(s[0]),) * 6, [(n, float(d), int(s[0])) for n, d in planes])
    table = b"".join(struct.pack("<6H", *six) for six in axial)
    if len(kinds) > 64:
        raise ValueError("too many kinds of surfaces")
    # in front of the sides: what their six bits mean
    return b"".join(out), struct.pack("<64I", *kinds, *(0,) * (64 - len(kinds))) + b"".join(sides), table, curves, boxes, (*origin, 1 / scale)


# ----------------------------------------------------------------------- level
def light_grid(raw):
    """8 bytes for every place: a table of the different ones and 16 bit for every place."""
    g = np.frombuffer(raw, "u1").reshape(-1, 8).copy()
    g[:, :3], g[:, 3:6] = brighter(g[:, :3]), brighter(g[:, 3:6])
    dark = ~g[:, :3].any(1)
    g[dark] = 0                 # in a wall, not looked at
    for color, way in ((1, 1), (4, 4), (4, 8), (8, 8), (8, 16), (16, 16), (16, 32)):
        q = g.astype(np.int64)
        q[:, :6] = np.minimum(q[:, :6] // color * color + color // 2, 255)
        q[:, 6:] = (q[:, 6:] + way // 2) // way * way & 255
        q[dark] = 0
        table, index = np.unique(q.astype("u1").copy().view("<u8").reshape(-1), return_inverse=True)
        if len(table) <= 8000:
            break
    return struct.pack("<ii", 0x31475254, len(table)) + table.astype("<u8").tobytes() + index.astype("<u2").tobytes()


def visibility(raw):
    """One row of bits for every place. 0 is followed by the number of zero bytes; a table of the rows
    comes first."""
    count, size = struct.unpack_from("<ii", raw)
    table, rows, known = [], bytearray(), {}
    for k in range(count):
        row = raw[8 + k * size:8 + (k + 1) * size]
        if row not in known:
            known[row] = len(rows)
            rows += re.sub(rb"\0{1,255}", lambda m: bytes((0, len(m.group()))), row)
        table.append(known[row])
    return struct.pack(f"<iii{count}i", count, size, 0x31535254, *table) + bytes(rows) + b"\0" * (-len(rows) % 4)


def entities(text):
    """Without what only the compiler of the level needs, and with places to start for eight players instead of 64."""
    found = [dict(re.findall(rb'"([^"]*)"\s+"([^"]*)"', body)) for body in re.findall(rb"\{[^{}]*\}", text)]
    name = lambda words: words.get(b"classname", b"").lower()
    found = [w for w in found if b"targetname" in w or name(w) not in (b"light", b"info_null", b"misc_model", b"func_group", b"_decal")]
    used = {v for w in found if name(w) != b"light" for k, v in w.items() if k != b"targetname"}
    starts, keep = {}, []
    for w in found:
        if name(w) in (b"info_null", b"light") and w[b"targetname"] not in used:
            continue
        if name(w) in (b"team_ctf_redspawn", b"team_ctf_bluespawn"):
            near = starts.setdefault((name(w), w.get(b"targetname"), w.get(b"spawnflags")), [])
            place = np.array(w.get(b"origin", b"0 0 0").split(), np.float64)
            if sum(np.linalg.norm(place - other) < 1024 for other in near) >= 8:
                continue
            near.append(place)
        keep.append(b"{\n" + b"".join(b'"%s" "%s"\n' % (k, v) for k, v in w.items() if not k.startswith(b"_")) + b"}\n")
    return b"".join(keep)


def convert(name, data, entry, pictures=(), report=None):
    """data: a level of the PC; entry: shader_entries() of all shaders; pictures: of the light, [h, w, 3]. Returns the files [(name, bytes)]"""
    if struct.unpack_from("<4si", data) != (b"IBSP", 47):
        raise ValueError("unknown level")
    lump = [data[o:o + n] for o, n in struct.iter_unpack("<ii", data[8:8 + 17 * 8])]
    i4 = lambda n, width: np.frombuffer(lump[n], "<i4").reshape(-1, width)
    surf, node, leaf, model, brush, brush_side = i4(SURFS, 26), i4(NODES, 9), i4(LEAFS, 12), i4(MODELS, 10), i4(BRUSHES, 3), i4(SIDES, 2)
    plane = np.frombuffer(lump[PLANES], "<f4").reshape(-1, 4)
    index = np.frombuffer(lump[INDEXES], "<i4")
    vert = np.frombuffer(lump[VERTS], np.dtype([("xyz", "<f4", 3), ("st", "<f4", 2), ("light", "<f4", 2), ("normal", "<f4", 3),
                                                ("color", "u1", 4)])).copy()
    vert["color"][:, :3] = brighter(vert["color"][:, :3])
    for part in "st", "light", "normal":        # some have no numbers there
        vert[part][~(np.abs(vert[part]) < 1e5)] = 0
    shader = np.frombuffer(lump[SHADERS], np.dtype([("name", "S64"), ("flags", "<u4"), ("contents", "<u4")]))
    names = [n.decode("latin-1").lower() for n in shader["name"]]
    range_of = [(int(m[6]), int(m[7])) for m in model]
    mesh, new, where = meshes(surf, vert, index, range_of, shader["flags"], entry, names, [brighter(p) for p in pictures])
    brushes, sides, axial, curves, boxes, grid = collisions(brush, brush_side, plane, surf, vert, model, shader["contents"], shader["flags"])

    leaf_surf, leaf_brush, leafs, models = [], [], [], []
    old_surf, old_brush = i4(LEAFSURFS, 1).reshape(-1), i4(LEAFBRUSHES, 1).reshape(-1)
    known = {}

    def lists(surfaces, own, low=None, high=None):
        """Where the meshes and brushes of a leaf are: first and number of both."""
        drawn = sorted({m for k in surfaces for m in new[k]})
        for k in surfaces:
            for b in curves.get(k, ()):
                if low is None or ((boxes[b][0] <= high + 1) & (boxes[b][1] >= low - 1)).all():
                    own.append(b)
        out = []
        for kind, (values, to) in enumerate(((drawn, leaf_surf), (own, leaf_brush))):
            at = known.get((kind, tuple(values)))
            if at is None:
                at = known[kind, tuple(values)] = len(to)
                to.extend(values)
            out += [at, len(values)]
        return out
    for l in leaf:
        a, n, c, m = lists(old_surf[l[8]:l[8] + l[9]].tolist(), old_brush[l[10]:l[10] + l[11]].tolist(), l[2:5], l[5:8])
        leafs.append(struct.pack("<hhHHii", l[0], l[1], m, n, c, a))        # cLeaf_t
    for m, (first, count) in zip(model, where):
        own = [] if m is model[0] else range(m[8], m[8] + m[9])
        a = lists(range(m[6], m[6] + m[7]) if len(models) else (), list(own))
        models.append(m[:6].tobytes() + struct.pack("<10i", first, count, m[8], m[9], a[2], a[3], 0, 0, 0, 0))
    if max(len(mesh.surfs), len(brushes) // 22) > 65535:
        raise ValueError("too many meshes or brushes")

    used, node_plane = np.unique(node[:, 0], return_inverse=True)
    planes = []
    for n in used:
        p = plane[n]
        kind = next((k for k in range(3) if p[k] == 1), 3)
        planes.append(struct.pack("<4fBBBB", *p, kind, sum((c < 0) << k for k, c in enumerate(p[:3].tolist())), 0, 0))
    limit = lambda x: np.clip(x, -32767, 32767)
    nodes = np.concatenate([node_plane.reshape(-1, 1), node[:, 1:3], limit(node[:, 3:9])], 1).astype("<i2").tobytes()
    boxes_of_leafs = limit(leaf[:, 2:8]).astype("<i2").tobytes()

    fogs = []
    for f in np.frombuffer(lump[FOGS], np.dtype([("name", "S64"), ("brush", "<i4"), ("side", "<i4")])):
        b = int(f["brush"])
        box, top, own = [-65536.0] * 3 + [65536.0] * 3, [0.0] * 4, 0
        seen = 0
        if b >= 0:
            first = brush[b][0]
            p = plane[brush_side[first:first + brush[b][1], 0]]
            box = [-p[0, 3], -p[2, 3], -p[4, 3], p[1, 3], p[3, 3], p[5, 3]]
            own = next((k for k, m in enumerate(model) if m[8] <= b < m[8] + m[9]), 0)
        if b >= 0 and 0 <= f["side"] < brush[b][1]:
            top, seen = p[f["side"]].tolist(), 1
        fogs.append(struct.pack("<64siii6f4f", f["name"], b, own, seen, *box, *top))

    parts = {ENTS: entities(lump[ENTS]) + b"\0", SHADERS: lump[SHADERS], PLANES: b"".join(planes), NODES: nodes, LEAFS: b"".join(leafs),
             LEAFSURFS: np.asarray(leaf_surf, "<u2").tobytes(), LEAFBRUSHES: np.asarray(leaf_brush, "<u2").tobytes(),
             MODELS: b"".join(models), BRUSHES: brushes, SIDES: sides, VERTS: b"".join(mesh.verts), INDEXES: b"".join(mesh.indexes),
             FOGS: b"".join(fogs), SURFS: b"".join(mesh.surfs), LMAPS: axial, GRID: light_grid(lump[GRID]) if lump[GRID] else b"",
             VIS: visibility(lump[VIS]) if lump[VIS] else b"", 17: boxes_of_leafs}
    if report:
        report(parts, mesh)
    base = name[:-4].lower()
    head = struct.pack("<iIf18i4f", IDENT, binascii.crc32(data), 1 / mesh.scale, *(len(parts[i]) for i in range(18)), *grid)
    return [(base + ".bsp", head)] + [(f"{base}/{i:02}", p + b"\0" * (-len(p) % 4)) for i, p in sorted(parts.items()) if p]
