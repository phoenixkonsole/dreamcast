"""Makes the files of the console out of a folder of Racer 0.5. The layout is in ../../src/data.h.

(c) 2026 Pascal Papara. MIT licence, see ../../LICENSE.
"""
from __future__ import annotations

import fnmatch
import io
import os
import struct
import wave

import numpy as np
from PIL import Image

from . import archive, dof, ini, line, mesh, shader, texture

ID = 0x31435052
SKY, COLLIDE, SURFACE, RELATIVE, HIDDEN, NO_CULLING, NO_Z, DECAL = (1 << k for k in range(8))
B_SKY, B_FOLLOW, B_TWOSIDED, B_DECAL, B_SHINY = (1 << k for k in range(5))
KINDS = {"road": 0, "grass": 1, "gravel": 2, "stone": 3, "water": 4, "kerb": 5, "ice": 6, "snow": 7, "mud": 8, "sand": 9}
CHUNK = 90.0                                            # metres
TRACK_ROOM, CAR_ROOM = 2200 << 10, 420 << 10            # bytes for pictures
MEMORY = 6500 << 10                                    # of a track, of the 16 MB of the console
MOST = 4500                                             # triangles of the body of a car


class Folder:
    """files by name, whatever their letters; what is in data.ar counts as well"""

    def __init__(self, path):
        self.path = path
        self.names = {n.lower(): n for n in os.listdir(path)} if os.path.isdir(path) else {}
        self.below = {}                                 # later tracks have folders like textures
        for name in list(self.names.values()):
            if os.path.isdir(os.path.join(path, name)):
                del self.names[name.lower()]
                for n in os.listdir(os.path.join(path, name)):
                    if os.path.isfile(os.path.join(path, name, n)):
                        self.below.setdefault(n.lower(), os.path.join(name, n))
        self.packed = {}
        for name in sorted(self.names):                 # data.ar, track.ar ...
            if name.endswith(".ar"):
                self.packed.update(archive.read(self._disk(name)))

    def _disk(self, name):
        with open(os.path.join(self.path, self.names[name]), "rb") as f:
            return f.read()

    def read(self, name) -> bytes | None:
        name = os.path.basename(name.replace("\\", "/")).lower()
        if name in self.names:
            return self._disk(name)
        if name in self.packed:
            return self.packed[name]
        if name in self.below:
            with open(os.path.join(self.path, self.below[name]), "rb") as f:
                return f.read()
        return None

    def ini(self, name) -> ini.Ini:
        return ini.parse(self.read(name) or b"")


def _text(s, size):
    return s.encode("latin-1", "replace")[:size - 1].ljust(size, b"\0")


class Textures:
    """collects the pictures first; finish() makes them as large as the room for them allows"""

    def __init__(self, folder: Folder, limits=None, usual=256, room=1 << 30):
        self.folder, self.limits, self.usual, self.room = folder, limits or {}, usual, room
        self.number, self.look, self.info, self.data, self.names = {}, {}, [], bytearray(), []
        self.raw = {}                                   # what was read, by name
        self.todo = []                                  # pixels, look, largest side, flags

    def add(self, name, data=None, look=None, limit=None, clamp=False) -> int:
        """number of the picture, -1 if there is none"""
        key = os.path.basename(name.replace("\\", "/")).lower()
        if (key, look) in self.number:
            return self.number[key, look]
        self.number[key, look] = -1
        self.look.setdefault(key, texture.SOLID)
        if key not in self.raw:
            self.raw[key] = self._read(key, data)
        if self.raw[key] is None:
            return -1
        px, seen = self.raw[key]
        want = seen if look is None else look
        if want != texture.SOLID and seen == texture.SOLID:
            want = texture.SOLID                        # nothing to see through
        other = next((n for (k, _), n in self.number.items() if k == key and n >= 0 and self.todo[n][1] == want), -1)
        if other < 0:
            other = len(self.todo)
            self.todo.append([px, want, min(limit or self.limits.get(key, self.usual), max(px.shape[:2])), 1 | 2 * clamp])
            self.names.append(_text(key, 24))
        self.number[key, look], self.look[key] = other, want
        return other

    def looks(self, n):
        return self.todo[n][1] if n >= 0 else texture.SOLID

    def _read(self, key, data):
        if data is None:
            stem = os.path.splitext(key)[0]
            data = next((d for d in map(self.folder.read, (key, *(stem + e for e in (".tga", ".bmp", ".jpg", ".dds", ".png")))) if d), None)
        if data is None:
            return None
        try:
            return texture.load(data)
        except (OSError, ValueError, SyntaxError):
            return None

    def finish(self):
        side = lambda n: 1 << max(int(np.ceil(np.log2(max(n, 8)))), 3)
        sizes = [side(t[2]) for t in self.todo]
        while sizes and sum(2048 + n * n // 3 for n in sizes) > self.room and max(sizes) > 32:
            top = max(sizes)                            # the largest ones first
            sizes[max(i for i, n in enumerate(sizes) if n == top)] //= 2
        for (px, look, _, flags), limit in zip(self.todo, sizes):
            coded, n, kind = texture.encode(px, look, limit)
            self.info.append(struct.pack("<2I2H2B2x", len(self.data), len(coded), n, n, kind, flags))
            self.data += coded
        self.todo, self.raw = [], {}


def _pack(parts, tex: Textures) -> bytes:
    tex.finish()
    parts = parts + [("TEXI", b"".join(tex.info), len(tex.info)), ("TNAM", b"".join(tex.names), len(tex.names))]
    at = 16 + 16 * len(parts)
    head, body = b"", b""
    for tag, data, count in parts:
        body += bytes(-(at + len(body)) % 32)
        head += struct.pack("<4s3I", tag.encode(), at + len(body), len(data), count)
        body += data
    body += bytes(-(at + len(body)) % 32)
    return struct.pack("<4I", ID, at + len(body), len(parts), len(tex.data)) + head + body


class Meshes:
    """rows of (x, y, z, ..., u, v and maybe a colour); v grows downwards as on the console"""

    def __init__(self, form):
        self.form, self.batches, self.verts, self.index, self.vcount = form, [], b"", [], 0

    def add(self, corners, tex, look, flags, color=0xFFFFFFFF, emission=0):
        pos, tri = mesh.weld(corners)
        if not len(tri):
            return
        if len(pos) > 4096:                             # room in the renderer
            half = len(corners) // 6 * 3
            for part in (corners[:half], corners[half:]):
                self.add(part, tex, look, flags, color, emission)
            return
        row = mesh.strips(tri)
        low, high = pos[:, :3].min(0), pos[:, :3].max(0)
        mid = (low + high) / 2
        size = float(np.sqrt(((pos[:, :3] - mid) ** 2).sum(1).max()))
        self.batches.append(struct.pack("<4f4IH2B3I", *mid, size, self.vcount, len(pos), len(self.index), len(row),
                                        tex & 0xFFFF, look, flags, color, emission, 0))
        self.verts += self.form(pos)
        self.index += row
        self.vcount += len(pos)

    def parts(self):
        return [("BATC", b"".join(self.batches), len(self.batches)), ("VERT", self.verts, self.vcount),
                ("INDX", np.array(self.index, "<u2").tobytes(), len(self.index))]


# ------------------------------------------------------------------ tracks
def _shade(norm, col, sun):
    """the light of the sun, once and for all"""
    d = np.array([sun[0], 0, sun[2]], float)
    size = np.linalg.norm(d)
    d = np.array([*(d / size * .7), 0])[[0, 3, 2]] if size > 0 else np.zeros(3)
    d[1] = .72
    n = norm / np.maximum(np.linalg.norm(norm, axis=1, keepdims=True), 1e-6)
    light = np.minimum(.52 + .55 * np.maximum(n @ d, 0), 1)[:, None] * col
    c = np.clip(np.round(light * 255), 0, 255).astype(np.uint32)
    c = c // 8 * 8 + 7                                  # a little coarser, so that more corners are the same
    return 0xFF000000 | c[:, 0] << 16 | c[:, 1] << 8 | c[:, 2]


def _track_form(rows):
    out = np.zeros(len(rows), np.dtype([("p", "<f4", 5), ("c", "<u4")]))
    out["p"] = rows[:, :5]
    out["c"] = (rows[:, 5].astype(np.uint32) << 16) + rows[:, 6].astype(np.uint32)
    return out.tobytes()


def _lines(group, names):
    return np.array([[g.vec("from"), g.vec("to")] for g in (group.at(n) for n in names) if isinstance(g, ini.Ini)],
                    "<f4").reshape(-1, 2, 3)


def _surfaces(special):
    group, out = special.at("surfaces"), []
    for name, g in (group.items() if isinstance(group, ini.Ini) else ()):
        if isinstance(g, ini.Ini):
            out.append((g.text("pattern", "*").lower(), KINDS.get(g.text("type", "road").lower(), 0),
                        g.num("grip_factor", 1), g.num("rolling_resistance_factor", 1)))
    return out or [("*", 0, 1, 1)]


def _surface_of(name, surfaces):
    found = 0
    for i, s in enumerate(surfaces):                    # the last one that fits counts
        if fnmatch.fnmatchcase(name.lower(), s[0]):
            found = i
    return found


def _grid(tris, edges, cell=6.0):
    """tris: count x 3 x 3. For each square of the ground what lies over it, the road first"""
    every = []
    for i in range(len(edges) - 1):
        a, b = edges[i], edges[i + 1]
        every += [(line_ref(2 * i), np.array([a[0], a[1], b[0]])), (line_ref(2 * i + 1), np.array([b[1], b[0], a[1]]))]
    every += list(enumerate(tris))
    if not every:
        raise ValueError("this track has no ground")
    points = np.concatenate([t for _, t in every])[:, [0, 2]]
    low = np.floor(points.min(0) / cell) * cell
    while True:
        nx, nz = (np.floor((points.max(0) - low) / cell).astype(int) + 1)
        if nx * nz <= 30000:
            break
        cell *= 1.5
    lists = [[] for _ in range(nx * nz)]
    for ref, t in every:
        p = t[:, [0, 2]].astype(float)
        lo, hi = np.floor((p.min(0) - low) / cell).astype(int), np.floor((p.max(0) - low) / cell).astype(int)
        for z in range(max(lo[1], 0), min(hi[1], nz - 1) + 1):
            for x in range(max(lo[0], 0), min(hi[0], nx - 1) + 1):
                if (hi - lo).max() > 0:
                    mid = low + (np.array([x, z]) + .5) * cell
                    q, apart = p - mid, False
                    for k in range(3):
                        d = q[(k + 1) % 3] - q[k]
                        n = np.array([-d[1], d[0]])
                        s, r = q @ n, np.abs(n).sum() * cell * .501
                        if s.min() > r or s.max() < -r:
                            apart = True
                            break
                    if apart:
                        continue
                lists[z * nx + x].append(ref)
    start = np.concatenate([[0], np.cumsum([len(l) for l in lists])]).astype("<u4")
    flat = np.array([r for l in lists for r in l], "<u4")
    return struct.pack("<3f2i", low[0], low[1], cell, nx, nz) + start.tobytes(), flat


def _near_road(tri, middle, reach):
    """which triangles come closer to one of the points than that"""
    low, high = tri[:, :, [0, 2]].min(1) - reach, tri[:, :, [0, 2]].max(1) + reach
    p, near = middle[:, [0, 2]], np.zeros(len(tri), bool)
    for i in range(0, len(tri), 4096):
        a, b = low[i:i + 4096, None], high[i:i + 4096, None]
        near[i:i + 4096] = ((p[None] >= a) & (p[None] <= b)).all(2).any(1)
    return near


def _sky(special):
    c = special.nums("gfx.sky", 3, .8)                  # later versions have light brighter than 1
    return [max(v, 0) / max(1, *c) for v in c]


def line_ref(n):
    return 0x40000000 | n


def track(path: str) -> tuple[bytes, bytes, dict]:
    f = Folder(path)
    info, special, objects = f.ini("track.ini"), f.ini("special.ini"), f.ini("geometry.ini").at("objects")
    if not isinstance(objects, ini.Ini):
        raise ValueError("this is not a track of Racer 0.5")
    tex, out = Textures(f, {"road.bmp": 512, "road_start.bmp": 512, "sky.tga": 512}, room=TRACK_ROOM), Meshes(_track_form)
    shaders = shader.read(f.read("track.shd"))
    surfaces = _surfaces(special)
    sun = special.nums("gfx.sun", 3)
    hits, kinds, low, high = [], [], [], []
    for name, o in objects.items():
        data = f.read(o.text("file")) if isinstance(o, ini.Ini) else None
        if data is None:
            continue
        flags = o.int("flags", COLLIDE | SURFACE) & 0xFF
        if flags & DECAL and not flags & SKY and o.int("flags") < 0:
            flags = DECAL
        for p in dof.read(data):
            if not len(p.pos):
                continue
            pos = p.pos.reshape(-1, 3, 3)
            n = np.cross(pos[:, 1] - pos[:, 0], pos[:, 2] - pos[:, 0])
            size = np.linalg.norm(n, axis=1)
            what = _surface_of(p.material.name, surfaces)
            use = np.full(len(pos), (1 if flags & SURFACE else 0) | (2 if flags & COLLIDE else 0))
            if not flags & (SKY | DECAL | COLLIDE | SURFACE) and what:
                use[np.abs(n[:, 1]) > .7 * size] = 1    # meadows nobody marked: do not fall through
            use[size < 1e-6] = 0
            hits.append(pos[use > 0])
            kinds.append(np.column_stack([np.full((use > 0).sum(), what), use[use > 0]]))
            if flags & HIDDEN:
                continue
            m = p.material
            s = shaders.get(m.name.lower()) or shader.Surface(m.textures[0] if m.textures else "")
            t = tex.add(s.picture, look=s.look) if s.picture else -1
            look = tex.looks(t)
            if flags & DECAL:
                look = texture.CLEAR
            b = (B_SKY if flags & SKY else 0) | (B_FOLLOW if flags & RELATIVE else 0) | \
                (B_TWOSIDED if flags & (NO_CULLING | SKY) or s.twosided else 0) | (B_DECAL if flags & DECAL else 0)
            col = p.col if t >= 0 else p.col * np.float32(m.diffuse[:3])
            c = np.full(len(p.pos), 0xFFFFFFFF, np.uint32) if flags & SKY else _shade(p.norm, col, sun)
            rows = np.column_stack([p.pos, p.uv[:, 0], 1 - p.uv[:, 1], (c >> 16).astype(float), (c & 0xFFFF).astype(float)])
            tri = rows.reshape(-1, 3, 7)
            if flags & SKY:
                out.add(rows, t, look, b)
                continue
            low.append(p.pos.min(0))
            high.append(p.pos.max(0))
            place = np.floor(tri[:, :, [0, 2]].mean(1) / CHUNK).astype(int)
            for key in np.unique(place, axis=0):
                out.add(tri[(place == key).all(1)].reshape(-1, 7), t, look, b)
    spline = f.ini("spline.ini")
    edges = np.array([[spline.nums(f"line{i}.cp0", 3), spline.nums(f"line{i}.cp1", 3)]
                      for i in range(spline.int("lines.count"))], "<f4").reshape(-1, 2, 3)
    times = _lines(special, [f"timeline.line{i}" for i in range(special.int("timeline.count"))])
    grid = _lines(special, [f"grid.pos{i}" for i in range(special.int("grid.count"))])
    way = line.path(edges) if len(edges) > 8 else np.zeros((0, 8), "<f4")
    ring = len(edges) > 8 and np.linalg.norm((edges[0] - edges[-1]).mean(0)) < 60
    if len(way) and line.turned(way, times):
        edges = edges[::-1, ::-1].copy()
        way = line.path(edges)
    if ring and len(times):
        start = line.crossing(way, times[0])
        if start is not None:
            grid = line.places(edges, start)
    tri = np.concatenate(hits) if hits else np.zeros((0, 3, 3), "<f4")
    kind = np.concatenate(kinds) if kinds else np.zeros((0, 2), int)
    for reach in (0, 200, 120, 70, 40):                 # metres from the road; what is further away is only to be seen
        if reach:
            if not len(edges):
                break
            near = _near_road(tri, edges.mean(1), reach)
            tri, kind = tri[near], kind[near]
        hver, which = np.unique(np.round(tri.reshape(-1, 3), 3), axis=0, return_inverse=True)
        if len(hver) <= 65535 and len(tri) <= 80000:
            break
    if len(hver) > 65535:
        raise ValueError("this track is too large for the console")
    htri = np.zeros(len(tri), np.dtype([("v", "<u2", 3), ("s", "u1", 2)]))
    htri["v"], htri["s"] = which.reshape(-1, 3), kind
    hgri, hlis = _grid(tri, edges)
    cams = b""
    for i in range(special.int("tcam.count")):
        c = special.at(f"tcam.cam{i}")
        if isinstance(c, ini.Ini):
            cams += struct.pack("<13fi", *c.vec("pos"), *c.vec("pos2"), *c.vec("posdolly"), c.num("radius", 80),
                                c.num("zoom_edge", 40), c.num("zoom_close", 50), c.num("zoom_far", 40), c.int("flags"))
    title = info.text("track.name", os.path.basename(path))
    boxes = np.array([np.min(low, 0), np.max(high, 0)], "<f4")
    head = struct.pack("<48s48s10f", _text(title, 48), _text(info.text("track.creator"), 48), *_sky(special),
                       *sun, *special.nums("gfx.fog.color", 3, .5), special.num("gfx.fog.density", .002)) + boxes.tobytes() + \
        struct.pack("<i", int(ring))
    parts = [("INFO", head, 1)] + out.parts() + [
        ("TIME", times.tobytes(), len(times)), ("GRID", grid.tobytes(), len(grid)), ("SPLI", edges.tobytes(), len(edges)),
        ("TCAM", cams, len(cams) // 56), ("SURF", b"".join(struct.pack("<i2f", *s[1:]) for s in surfaces), len(surfaces)),
        ("HVER", hver.astype("<f4").tobytes(), len(hver)), ("HTRI", htri.tobytes(), len(htri)),
        ("HGRI", hgri, 1), ("HLIS", hlis.tobytes(), len(hlis)), ("PATH", way.tobytes(), len(way))]
    pack = _pack(parts, tex)
    if len(pack) > MEMORY:
        raise ValueError("this track is too large for the console")
    return pack, bytes(tex.data), {"name": title, "race": bool(ring and len(times) and len(way))}


# -------------------------------------------------------------------- cars
def _car_form(rows):
    return rows[:, :8].astype("<f4").tobytes()


def _color(c, a=1.0):
    r, g, b = (int(min(max(v, 0), 1) * 255) for v in c[:3])
    return int(min(max(a, 0), 1) * 255) << 24 | r << 16 | g << 8 | b


def _models(car):
    """every model that is named in car.ini"""
    out = []

    def look(g):
        for k, v in g.items():
            if isinstance(v, ini.Ini):
                look(v)
            elif k == "file" and v.lower().endswith(".dof") and v.lower() not in out:
                out.append(v.lower())
    look(car)
    return out


def car(path: str, common: str) -> tuple[bytes, bytes, dict]:
    """common: the folder data/images of Racer"""
    f = Folder(path)
    info = f.ini("car.ini")
    models = [m for m in _models(info) if f.read(m)]
    if not models:
        raise ValueError("this is not a car of Racer 0.5")
    body = info.text("body.model.file").lower()
    out, parts, drawn = Meshes(_car_form), [], {}
    tex = Textures(f, room=CAR_ROOM)
    shaders = shader.read(f.read("car.shd"))
    every = {m: dof.read(f.read(m)) for m in models}
    wheels = {info.text(f"wheel{i}.model.file").lower() for i in range(8)}
    first = {}
    for p in every.get(body, []):                       # the picture that covers most of the body gets the most room
        s = shaders.get(p.material.name.lower())
        pic = s.picture if s else p.material.textures[0] if p.material.textures else ""
        if pic:
            first[pic.lower()] = first.get(pic.lower(), 0) + len(p.pos)
    if first:
        tex.limits[os.path.basename(max(first, key=first.get))] = 512
    for name in models:
        tex.usual = 256 if name == body else 128
        some = [p for p in every[name] if len(p.pos)]
        if not some:
            continue
        total = sum(len(p.pos) // 3 for p in some)
        box = np.array([np.min([p.pos.min(0) for p in some], 0), np.max([p.pos.max(0) for p in some], 0)], "<f4")
        for level, share in enumerate((min(1, MOST / total), 1100 / total, 420 / total) if name == body else (min(1, 500 / total), 90 / total) if name in wheels
                                      else (min(1, 900 / total),)):
            begin = len(out.batches)
            groups = {}
            for p in some:
                m = p.material
                s = shaders.get(m.name.lower())
                pic = s.picture if s else m.textures[0] if m.textures else ""
                t = tex.add(pic, look=s.look if s else None) if pic else -1
                if s:
                    look = tex.looks(t) if t >= 0 else s.look or texture.SOLID
                    look = texture.CLEAR if look == texture.HOLES and s.look == texture.CLEAR else look
                else:
                    look = texture.CLEAR if m.blend and (m.transparency or tex.looks(t)) else texture.SOLID
                bits = (B_SHINY if (s.shiny if s else m.shiny) else 0) | (B_TWOSIDED if s and s.twosided else 0)
                color = 0xFFFFFFFF if t >= 0 else _color(m.diffuse, .45 if look == texture.CLEAR else 1)
                key = (t, look, bits, color, _color(m.emission) & 0xFFFFFF)
                rows = np.column_stack([p.pos, p.norm, p.uv[:, 0], 1 - p.uv[:, 1]])
                groups.setdefault(key, []).append(rows)
            for (t, look, flags, color, glow), rows in groups.items():
                rows = np.concatenate(rows)
                if share < 1:
                    rows = mesh.simplify(rows[:, :3], rows, max(int(len(rows) / 3 * share), 4))
                out.add(rows, t, look, flags, color, glow)
            parts.append(struct.pack("<24s6f2i", _text(name + (f"#{level}" if level else ""), 24), *box.ravel(), begin,
                                     len(out.batches) - begin))
        drawn[name] = True
    # a picture whose alpha is not used must not become see-through: Textures takes the format from the first use
    tex.usual = 256
    shadow = tex.add(info.text("car.shadow.texture") or "shadow.tga", look=texture.CLEAR, limit=128, clamp=True)
    if shadow >= 0 and tex.todo[shadow][0][..., 3].min() > 250:         # without a mask: the darker, the more shadow
        px = tex.todo[shadow][0].copy()
        px[..., 3] = 255 - px[..., :3].mean(2).astype(np.uint8)
        px[..., :3] = 0
        tex.todo[shadow][:2] = px, texture.CLEAR
    images = Folder(common)
    env = tex.add("env0.bmp", images.read("env0.bmp"), texture.SOLID, 128)
    gauges = b""
    views = f.ini("views.ini").at("views") or ini.Ini()
    views = [[e for e in v.values() if isinstance(e, ini.Ini) and e.text("image")] for v in views.values() if isinstance(v, ini.Ini)]
    solid = next((v for v in views if any(e.int("is3d") for e in v)), [])
    for inside, view in enumerate((views[0] if views else [], solid)):
        for e in view:
            if bool(e.int("is3d")) != bool(inside) or e.text("type") not in ("static", "angular"):
                continue
            what = {"rpm": 1, "velocity": 2, "velocity_wc": 2}.get(e.text("var"), -1) if e.text("type") == "angular" else 0
            n = tex.add(e.text("image"), look=texture.CLEAR, limit=64 if inside and what else 128, clamp=True) if what >= 0 else -1
            if n >= 0:
                gauges += struct.pack("<10f3i2f", *(e.num(k) for k in ("x", "y", "width", "height", "pivot_x", "pivot_y", "min_value",
                                                                    "max_value", "min_angle", "max_angle")), what, n, inside,
                                      e.num("z"), np.radians(e.num("xa")))
    name = info.text("car.name", os.path.basename(path))
    head = struct.pack("<48s48s2f2i", _text(name, 48), _text(info.text("car.credits"), 48), info.num("car.shadow.width", 1.7),
                       info.num("car.shadow.length", 3.8), shadow, env)
    parts = [("INFO", head, 1)] + out.parts() + [("PART", b"".join(parts), len(parts)), ("GAUG", gauges, len(gauges) // 60)]
    return _pack(parts, tex), bytes(tex.data), {"name": name}


# ------------------------------------------------------- menu, letters, smoke
def common(data: str, pictures: dict[str, bytes]) -> tuple[bytes, bytes]:
    """data: the folder data of Racer; pictures: more of them, by name"""
    fonts, size = Folder(os.path.join(data, "fonts")), 512
    tex = Textures(Folder(os.path.join(data, "images")))
    for name, look, limit in (("loading.tga", texture.SOLID, 512), ("menu_bgr.tga", texture.SOLID, 512),
                              ("smoke1.tga", texture.CLEAR, 64)):
        tex.add(name, look=look, limit=limit)
    for name, d in pictures.items():
        tex.add(name, d, texture.SOLID, 256)
    info, letters = fonts.ini("euro40b.dtf"), b""
    pic = fonts.read("euro40b.tga")
    if pic:                                            # the letters are in the alpha channel, their colour comes later
        im = Image.open(io.BytesIO(pic)).convert("RGBA")
        size = max(im.size)
        alpha = Image.new("L", (size, size))
        alpha.paste(im.getchannel("A"))
        white = Image.new("RGBA", (size, size), (255, 255, 255, 0))
        white.putalpha(alpha)
        file = io.BytesIO()
        white.save(file, "PNG")
        pic = file.getvalue()
    n = tex.add("font", pic, texture.CLEAR, 512, True)
    if n < 0:
        raise ValueError("data/fonts/euro40b.tga is missing")
    for i in range(32, 127):
        c = info.at(f"chars.char{i}") or ini.Ini()
        x, y, w, h = (c.num(k) for k in ("x", "y", "wid", "hgt"))
        letters += struct.pack("<6f", x / size, y / size, (x + w) / size, (y + h) / size, w, h)
    return _pack([("FONT", letters, 95)], tex), bytes(tex.data)


# ------------------------------------------------------------------ sounds
def sound(data: bytes, rate=22050, most=65000) -> bytes:
    """a .wav with one voice, 16 bits and short enough for the sound chip"""
    with wave.open(io.BytesIO(data)) as w:
        n, wide, channels, now = w.getnframes(), w.getsampwidth(), w.getnchannels(), w.getframerate()
        raw = w.readframes(n)
    a = (np.frombuffer(raw, np.uint8).astype(np.float32) - 128) * 256 if wide == 1 else \
        np.frombuffer(raw, np.uint8)[:len(raw) // wide * wide].reshape(-1, wide)[:, -2:].copy().view("<i2")[:, 0].astype(np.float32)
    a = a[:len(a) // channels * channels].reshape(-1, channels).mean(1)
    rate = min(rate, now)
    if len(a) * rate / now > most:
        rate = int(most * now / len(a))
    if rate != now:
        size = int(len(a) * rate / now)
        if now >= 2 * rate:
            k = now // rate
            a = np.convolve(a, np.ones(k) / k, "same")
        a = np.interp(np.arange(size) * now / rate, np.arange(len(a)), a)
    a = a[:len(a) // 2 * 2]
    out = io.BytesIO()
    with wave.open(out, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(np.clip(a, -32768, 32767).astype("<i2").tobytes())
    return out.getvalue()
