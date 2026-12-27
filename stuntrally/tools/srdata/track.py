"""A track of Stunt Rally 2.7 for the console: ground, road, plants, objects, water and the places to pass.
Rules and numbers are those of the original (GPL v3, CryHam): TerrainBlend, SceneTrees, SceneObjects, Road_*.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import os
import struct
import xml.etree.ElementTree as ET

import numpy as np
from PIL import Image, ImageDraw

from rk import track as out, world

from .files import Data, colour, nums
from .road import SECTION, Road

MEAN = .60                                              # so bright are the pictures of the ground; the colours of the corners give the rest
TREES = 1.5                                             # as many plants as with the settings of the original
FLUIDS = []


def zup(v):
    v = np.asarray(v, np.float32)
    return np.stack((v[..., 0], -v[..., 2], v[..., 1]), -1)


def turn(q):
    w, x, y, z = q
    return np.array(((1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)), (2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)), (2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y))))


def qmul(a, b):
    w, x, y, z = a
    W, X, Y, Z = b
    return np.array((w * W - x * X - y * Y - z * Z, w * X + x * W + y * Z - z * Y, w * Y - x * Z + y * W + z * X, w * Z + x * Y - y * X + z * W))


# ----------------------------------------------------- noise of the original, by Ian McEwan, Ashima Arts (MIT)
def _noise1(x, y):
    C = (.211324865405187, .366025403784439, -.577350269189626, .024390243902439)
    s = (x + y) * C[1]
    i, j = np.floor(x + s), np.floor(y + s)
    t = (i + j) * C[0]
    x0, y0 = x - i + t, y - j + t
    i1 = (x0 > y0).astype(np.float32)
    j1 = 1 - i1
    x1, y1, x2, y2 = x0 + C[0] - i1, y0 + C[0] - j1, x0 + C[2], y0 + C[2]
    i, j = i % 289, j % 289

    def perm(v):
        return ((v * 34 + 1) * v) % 289
    total = 0
    for X, Y, a, b in ((x0, y0, 0, 0), (x1, y1, i1, j1), (x2, y2, 1, 1)):
        p = perm(perm(j + b) + i + a)
        m = np.maximum(.5 - X * X - Y * Y, 0) ** 4
        g = 2 * ((p * C[3]) % 1) - 1
        h = np.abs(g) - .5
        a0 = g - np.floor(g + .5)
        total = total + m * (1.79284291400159 - .85373472095314 * (a0 * a0 + h * h)) * (a0 * X + h * Y)
    return .5 + 65 * total


def _noise(x, y, zoom, octaves, keep):
    return sum(_noise1(x * 2 ** i * zoom, y * 2 ** i * zoom) * keep ** i for i in range(min(5, octaves))) * ((keep - .1) * -.83 + 1)


def _range(x, a, b, s):
    return np.where(x < a, (x - a) / s + 1, (b - x) / s + 1).clip(0, 1)


class Scene:
    def __init__(self, data: Data, name: str):
        self.data, self.name, self.dir = data, name, os.path.join(data.tracks, name)
        self.xml = ET.parse(os.path.join(self.dir, "scene.xml")).getroot()
        self.out = out.Track(name.split("-", 1)[-1])
        self.tris, self.surf, self.posts, self.missing = [], [], [], set()
        self._light()
        self._ground()
        self.road = self._load_road("road.xml")
        self._roads()
        self._plants()
        self._objects()
        self._fluids()
        self._finish()

    def tag(self, name):
        e = self.xml.find(name)
        return e.attrib if e is not None else {}

    # ------------------------------------------------------------- light
    def _light(self):
        l, sky, fog = self.tag("light"), self.tag("sky"), self.tag("fog")
        yaw, pitch = float(l.get("yaw", 0)) - float(sky.get("skyYaw", 0)), np.radians(-float(l.get("pitch", 45)))
        a = np.radians(yaw)
        self.sun = -zup((np.cos(a) * np.cos(pitch), np.sin(pitch), -np.sin(a) * np.cos(pitch)))
        self.amb, self.dif = np.maximum(colour(l.get("ambient", "0 0 .5")), 0), np.maximum(colour(l.get("diffuse", "0 0 .5")), 0)
        self.out.sun, self.out.ambient, self.out.direct = tuple(self.sun), tuple(self.amb), tuple(self.dif)
        a, b = colour(fog.get("color", "0.5 0.3 1")), colour(fog.get("color2", fog.get("color", "0.5 0.3 1")))
        self.out.fog = tuple(((a + b) / 2).clip(0, 1))
        f0, f1 = float(fog.get("linStart", 300)), float(fog.get("linEnd", 1600))
        self.out.fogs = (min(f0, 400), min(f1, 900))
        m = self.data.material(sky.get("material", "sky/day_blue"))
        pic = m.get("texture") or m.get("diffuseMap") or m.get("skyMap") or "sky-clearday.jpg"
        rgba = self.data.image(pic if pic.lower() in self.data.where else "sky-clearday.jpg")
        im = Image.fromarray(rgba[:, :, :3]).resize((1024, 256), Image.LANCZOS)
        self.out.sky, self.out.skyyaw = self.out.picture(np.asarray(im), mip=False), np.radians(float(sky.get("skyYaw", 0)))
        self.skycolours = np.asarray(im)

    def lit(self, normal, amb=1.0, dif=1.0, shade=1.0):
        """colour of corners with these normals, z up"""
        d = (np.asarray(normal) @ self.sun).clip(0, None)[..., None] * (shade[..., None] if np.ndim(shade) else shade)
        return self.amb * amb + self.dif * dif * d

    # ------------------------------------------------------------ ground
    def _ground(self):
        t = self.tag("terrain")
        size, tri = int(t.get("size", 513)), float(t.get("triangle", 2))
        h = np.fromfile(os.path.join(self.dir, "heightmap.f32"), "<f4")
        size = int(round(len(h) ** .5))
        full = h.reshape(size, size)                    # rows go along y of the driving physics
        self.world = tri * (size - 1)
        self.full, self.fcell = full, tri
        k = max(1, (size - 1) // 512)
        self.h, self.cell = full[::k, ::k], tri * k
        self.n = n = len(self.h)
        self.org = -self.world / 2
        gy, gx = np.gradient(self.h, self.cell)
        nrm = np.stack((-gx, -gy, np.ones_like(gx)), -1)
        self.normal = nrm / np.linalg.norm(nrm, axis=-1, keepdims=True)
        angle = np.degrees(np.arccos(self.normal[..., 2].clip(-1, 1)))
        layers = [e.attrib | {"n": e.find("noise").attrib if e.find("noise") is not None else {}} for e in self.xml.find("terrain").findall("texture")]
        self.roadlay = [l for l in layers if "road" in l]
        first = [l for l in layers if "road" not in l]
        for i, l in enumerate(first):
            l["i"] = i
        lay = [l for l in first if int(l.get("on", 1)) and l.get("file")][:4]
        self.lay = lay

        def f(l, key, d):
            return float(l.get(key, d))
        c = np.arange(n) / (n - 1) * self.world / 512
        X, Y = np.meshgrid(c.astype(np.float32), c.astype(np.float32))

        def noise(l, which, add=0.0):
            a = l["n"]
            return np.maximum(_noise(X, Y, float(a.get(f"frq{which}", 25)) + add, int(a.get(f"oct{which}", 3)), float(a.get(f"prs{which}", .3))), 0) ** float(a.get(f"pow{which}", 1.5))
        base = [np.zeros((n, n), np.float32) if int(l.get("nOn", 0)) else _range(angle, f(l, "angMin", 0), f(l, "angMax", 90), f(l, "angSm", 20)) * _range(self.h, f(l, "hMin", -300), f(l, "hMax", 300), f(l, "hSm", 20)) for l in lay]
        w = [b.copy() for b in base]
        for i, l in enumerate(lay):
            if i + 1 < len(lay) and f(l, "noise", 0) > .01:
                q = f(l, "noise", 0) * noise(l, 0)
                w[i + 1] += base[i] * q
                w[i] *= 1 - q
        for i in range(1, len(lay)):
            if f(lay[i], "n_1", 0) > .01:
                q = f(lay[i], "n_1", 0) * noise(lay[i], 0, 3)
                w[i - 1] += base[i] * q
                w[i] *= 1 - q
        for i in range(len(lay) - 2):
            if f(lay[i], "n2", 0) > .01:
                q = f(lay[i], "n2", 0) * noise(lay[i], 1)
                w[i + 2] += base[i] * q
                w[i] *= 1 - q
        w = np.stack(w, -1).clip(0, 1)
        w[..., 0] += w.sum(-1) < .01
        w /= w.sum(-1, keepdims=True)
        mean = []
        for l in lay:
            rgba = self.data.image(l["file"]) if l["file"].lower() in self.data.where else np.full((8, 8, 4), 128, np.uint8)
            m = rgba[..., :3].reshape(-1, 3).mean(0) / 255
            mean.append(m)
            soft = rgba[..., :3] / 255 / np.maximum(m, .02) * MEAN
            pic = np.dstack(((soft.clip(0, 1) * 255).astype(np.uint8), np.full(rgba.shape[:2], 255, np.uint8)))
            self.out.layers.append((self.out.picture(pic, 256), 0, 1 / max(1.0, f(l, "scale", 8))))
        self.mean = mean
        self.shade = self._shadow()
        albedo = w @ np.array(mean)
        self.colour = albedo * self.lit(self.normal, shade=self.shade)
        from rk import tex
        self.out.ground = tex.words(np.rint((self.colour / MEAN).clip(0, 1) * 255), False)
        self.best = w.argmax(-1).astype(np.uint8)

    def _shadow(self):
        """what lies in the shadow of a hill"""
        s, n = np.ones_like(self.h), self.n
        flat = np.hypot(*self.sun[:2])
        if flat < .05 or self.sun[2] < .02:
            return s
        step, rise = self.sun[:2] / flat, self.sun[2] / flat * self.cell
        i, k = np.meshgrid(np.arange(n), np.arange(n))
        for d in list(range(1, 24)) + list(range(24, 90, 3)):
            a, b = np.rint(i + step[0] * d).astype(int), np.rint(k + step[1] * d).astype(int)
            ok = (a >= 0) & (b >= 0) & (a < n) & (b < n)
            over = np.where(ok, self.h[b.clip(0, n - 1), a.clip(0, n - 1)] - self.h - rise * d, -9)
            s = np.minimum(s, 1 - (over / (.5 + .03 * d * self.cell)).clip(0, 1))
        p = np.pad(s, 1, mode="edge")
        return sum(p[a:a + n, b:b + n] for a in range(3) for b in range(3)) / 9

    def height(self, x, z):
        """as the original finds it: its own grid, two triangles a square"""
        u, v = (np.asarray(x) - self.org) / self.cell, (-np.asarray(z) - self.org) / self.cell
        u, v = np.clip(u, 0, self.n - 1.001), np.clip(v, 0, self.n - 1.001)
        i, k = np.floor(u).astype(int), np.floor(v).astype(int)
        u, v = u - i, v - k
        a, b, c, d = self.h[k, i], self.h[k, i + 1], self.h[k + 1, i], self.h[k + 1, i + 1]
        return np.where(u > v, a + (b - a) * u + (d - b) * v, a + (d - c) * u + (c - a) * v)

    def sunny(self, p):
        """shadow of the hills at places, z up"""
        i, k = (((p[..., a] - self.org) / self.cell).astype(int).clip(0, self.n - 1) for a in (0, 1))
        return np.where(p[..., 2] > self.h[k, i] + 6, 1, self.shade[k, i])

    # -------------------------------------------------------------- road
    def _load_road(self, name):
        path = os.path.join(self.dir, name)
        r = Road(open(path, encoding="utf-8", errors="replace").read())
        r.prepare(self.height)
        r.measure()
        return r

    def _pic(self, material, limit=256, fall=(.5, .5, .5)):
        """number of the picture, factors of the material"""
        pic, holes, amb, dif = self.data.look(material)
        if not pic:
            if material:
                self.missing.add(material)
            return self.out.picture(np.full((8, 8, 4), [int(x * 255) for x in fall] + [255], np.uint8), 8, key=("plain", fall)), holes, amb, dif
        return self.out.picture(lambda: self.data.image(pic), limit, holes=holes, key=(pic, limit, holes)), holes, amb, dif

    def _dust(self, layer, mean):
        """colour of what the wheels throw up: that of the ground, a little lighter"""
        c = ((np.ones(3) * mean) ** .8 * self.lit(np.array((0, 0, 1.0)))).clip(0, 1)
        much = max(float(layer.get("dust", 0)), float(layer.get("dustS", 0)) * .6, float(layer.get("mud", 0)) * .4) if layer else .3
        a, (r, g, b) = int(min(.12 + .5 * much, .6) * 255), (int(x * 255) for x in c)
        return a << 24 | r << 16 | g << 8 | b

    def _strip(self, rows, tex, kind, amb, dif, near, far, alpha=255, pick=None, cell=48.0):
        """rows of corners become triangles"""
        idx = pick if pick is not None else np.arange(len(rows[0].pts))
        p = zup(np.array([r.pts[idx] for r in rows]))
        n = zup(np.array([r.nrm[idx] for r in rows]))
        uv = np.array([[(u, r.v) for u in r.u[idx]] for r in rows], np.float32)
        c = self.lit(n, amb, dif, self.sunny(p))
        self._quads(p, uv, c, tex, kind, near, far, alpha, cell)

    def _quads(self, p, uv, c, tex, kind, near, far, alpha=255, cell=48.0):
        def two(a):
            return np.concatenate((np.stack((a[:-1, :-1], a[1:, :-1], a[1:, 1:]), 2), np.stack((a[:-1, :-1], a[1:, 1:], a[:-1, 1:]), 2)), 1).reshape(-1, 3, a.shape[-1])
        self.out.add(tex, two(p), two(uv), two(np.broadcast_to(c, p.shape)), kind, alpha, near, far, cell)
        return two(p)

    def _touch(self, tris, surf):
        self.tris.append(np.asarray(tris, np.float32).reshape(-1, 3, 3))
        self.surf.append(np.full(len(self.tris[-1]), surf, np.uint8))

    def _roads(self):
        r, n = self.road, self.n - 1
        self.cells = np.minimum(self.best, 3).astype(np.uint8)
        layer = self.best.astype(np.uint8)
        for i in range(r.nseg):
            q, q1, q0 = r.p[i], r.p[r.next(i)], r.p[r.prev(i)]
            if q.mtr < 0 or r.kind:
                continue
            rows, flat, pipe = r.rows(i, 2.0, self.height)
            far, _, _ = r.rows(i, 8.0 if not pipe else 6.0, self.height, 8)
            name = r.pipes[q.mtr] if pipe else r.roads[q.mtr]
            if flat and name + "_ter" in self.data.mats:
                name += "_ter"
            tex, _, amb, dif = self._pic(name or "roadJungle")
            glass = pipe and "lass" in name
            if flat:
                self._strip(rows, tex, out.SOLID, amb, dif, 0, 90, pick=np.array((1, 2, 3)))
                self._strip(rows, tex, out.FADE, amb, dif, 0, 90, pick=np.array((0, 1)))
                self._strip(rows, tex, out.FADE, amb, dif, 0, 90, pick=np.array((3, 4)))
                self._strip(far, tex, out.SOLID, amb, dif, 90, out.FAR, pick=np.array((0, 2, 4)))
                self._mark(rows, q.mtr, layer)
                continue
            kind, alpha = (out.GLASS, 110) if glass else (out.SOLID, 255)
            self._strip(rows, tex, kind, amb, dif, 0, 110, alpha)
            self._strip(far, tex, kind, amb, dif, 110, out.FAR, alpha)
            hard = r.rows(i, 3.5, self.height)[0] if pipe else rows      # pipes would be too many triangles to touch
            p = zup(np.array([x.pts for x in hard]))
            t = np.concatenate((np.stack((p[:-1, :-1], p[1:, :-1], p[1:, 1:]), 2), np.stack((p[:-1, :-1], p[1:, 1:], p[:-1, 1:]), 2)), 1).reshape(-1, 3, 3)
            self._touch(t, (world.PIPE if pipe else world.ROAD) | q.mtr)
            if q.wall >= 0 and not pipe:
                self._wall(rows, far, i)
            if q.cols > 0 and not flat:
                self._column(i, rows[len(rows) // 2], q)
        self.cells = np.where(self.cells & world.KIND if hasattr(world, "KIND") else self.cells & 0xE0, self.cells, layer)

    def _mark(self, rows, mtr, layer):
        """the squares of the ground that are road"""
        a, b = np.array([r.pts[0] for r in rows]), np.array([r.pts[-1] for r in rows])
        k = np.linspace(0, 1, 5)[:, None, None]
        a, b = (np.concatenate(v[:-1][None] * (1 - k) + v[1:][None] * k) for v in (a, b))
        s = np.linspace(.03, .97, max(4, int(np.linalg.norm(b - a, axis=1).max() / (self.cell * .4))))[:, None, None]
        p = (a[None] * (1 - s) + b[None] * s).reshape(-1, 3)
        x, y = ((p[:, 0] - self.org) / self.cell).astype(int), ((-p[:, 2] - self.org) / self.cell).astype(int)
        ok = (x >= 0) & (y >= 0) & (x < self.n - 1) & (y < self.n - 1)
        x, y = x[ok], y[ok]
        self.cells[y, x] = world.ROAD | mtr | np.minimum(layer[y, x], 7) << 2

    def _wall(self, rows, far, i):
        r = self.road
        tex, _, amb, dif = self._pic(r.wallmat, 128)
        for some, near, end, pick in ((rows, 0, 70, None), (far, 70, out.FAR, np.array((1, 3, 4, 6)))):
            s = SECTION if pick is None else SECTION[pick]
            p = zup(np.array([r.wall(x, s) for x in some]))
            uv = np.array([[(.25 * u, .25 * x.along * r.tcw) for u in s[:, 2]] for x in some], np.float32)
            # one normal for each side
            for k in range(len(s) - 1):
                e, f = p[:-1, k + 1] - p[:-1, k], p[1:, k] - p[:-1, k]
                n = np.cross(e, f)
                n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-9
                n = np.concatenate((n, n[-1:]))[:, None].repeat(2, 1)
                self._quads(p[:, k:k + 2], uv[:, k:k + 2], self.lit(n, amb, dif), tex, out.SOLID, near, end)
        p = zup(np.array([r.wall(x) for x in rows]))
        for k in (0, 6):
            a = p[:, k:k + 2]
            self._touch(np.concatenate((np.stack((a[:-1, 0], a[1:, 0], a[1:, 1]), 1), np.stack((a[:-1, 0], a[1:, 1], a[:-1, 1]), 1))), world.WALL)
        front = ((2, 1, 0), (3, 2, 0), (5, 4, 7), (6, 5, 7), (7, 3, 0), (4, 3, 7))
        for x, many in ((rows[0], 6), (rows[-1], 6)):
            q = zup(r.wall(x))
            t = np.array([q[list(f)] for f in front[:many]])
            u = np.array([[(SECTION[c, 0] * np.linalg.norm(x.side) * .05, SECTION[c, 1] * .2) for c in f] for f in front[:many]])
            n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
            n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-9
            self.out.add(tex, t, u, self.lit(np.repeat(n[:, None], 3, 1), amb, dif), near=0, far=120)
            if x is rows[0] and not r.p[i].ground and r.p[r.prev(i)].mtr < 0 or x is rows[-1] and r.p[r.next(i)].mtr < 0:
                self._touch(t, world.WALL)

    def _column(self, i, row, q):
        tex, _, amb, dif = self._pic(self.road.colmat, 128)
        d = self.road.at(i, .52) - self.road.at(i, .48)
        d[1] = 0
        d /= np.linalg.norm(d) + 1e-9
        w = row.side / (np.linalg.norm(row.side) + 1e-9)
        top, low, nrm, us = [], [], [], []
        for k in range(5):
            a = k / 4 * 2 * np.pi
            o = (d * np.cos(a) + w * np.sin(a)) * self.road.colr
            if row.up[1] < .8:                          # it would come out of the road of a loop
                return
            p = row.mid + o
            p[1] += row.up[1] * 1.5 if q.onpipe == 2 else -.8 - (row.up[0] * o[0] + row.up[2] * o[2]) / row.up[1]       # the head is as steep as the road
            g = row.mid + o
            g[1] = float(self.height(g[0], g[2])) - .3
            if p[1] < g[1] + .3:
                return
            top.append(p), low.append(g), nrm.append(np.array((o[0], 0, o[2])) / self.road.colr), us.append(k)
        p, n = zup(np.array((top, low))), zup(np.array((nrm, nrm)))
        uv = np.array([[(u, x[1] * self.road.tcc) for u, x in zip(us, line)] for line in (top, low)])
        self._touch(self._quads(p, uv, self.lit(n, amb, dif), tex, out.SOLID, 0, 500), world.OBJECT)

    # ------------------------------------------------------------ plants
    def _plants(self):
        paged = self.xml.find("paged")
        if paged is None:
            return
        many = TREES * float(paged.get("densTrees", 0))
        path = os.path.join(self.dir, "objects/roadDensity.png")
        dist = None
        if os.path.exists(path):
            dist = _far_from(np.asarray(Image.open(path).convert("RGB"))[..., 0] / 255 < .75)
        draw = np.random.RandomState(1213)              # the same numbers as the original, so the same places
        shapes = _shapes(self.data)
        near = int(paged.get("trRdDist", 3))
        fl = [(nums(e.get("pos")), nums(e.get("size", "50 20 50"))) for e in self.xml.findall("fluids/fluid")]
        for e in paged.findall("layer"):
            g = e.attrib.get
            name = g("name", "")
            if not int(g("on", 1)) or name.lower() not in self.data.where:
                if int(g("on", 1)):
                    self.missing.add(name)
                continue
            n = int(many * 6000 * float(g("dens", .1)))
            if n <= 0:
                continue
            r = draw.randint(0, 2 ** 32, (n, 4), np.uint32).astype(np.float64) / 4294967295
            yaw = r[:, 0] * 2 * np.pi
            place = (r[:, 1:3] - .5) * self.world
            lo, hi = float(g("minScale", 1)), float(g("maxScale", 1))
            size = np.minimum(r[:, 3] * (hi - lo) + lo, 4)
            ofs, posts, none = shapes.get(name, ((0, 0, 0), None, False))
            c, s = np.cos(-yaw), np.sin(-yaw)
            pos = place + np.stack((ofs[0] * c - ofs[1] * s, ofs[0] * s + ofs[1] * c), 1) * size[:, None]
            ok = (np.abs(pos) < self.world / 2 - 4).all(1)
            if dist is not None:
                k = len(dist)
                m = ((pos / self.world + .5) * k).astype(int).clip(0, k - 1)
                d, c0, most = dist[m[:, 1], m[:, 0]], near + int(g("addTrRdDist", 0)), int(g("maxRdist", 100))
                ok &= d > c0
                if most < 20:
                    ok &= d <= c0 + most
            y = self.height(pos[:, 0], pos[:, 1])
            q = self.fcell
            dx, dz = self.height(pos[:, 0] + q, pos[:, 1]) - self.height(pos[:, 0] - q, pos[:, 1]), self.height(pos[:, 0], pos[:, 1] + q) - self.height(pos[:, 0], pos[:, 1] - q)
            ok &= np.degrees(np.arctan(np.hypot(dx, dz) / (2 * q))) <= float(g("maxTerAng", 90))
            ok &= (y >= float(g("minTerH", -300))) & (y <= float(g("maxTerH", 300)))
            for p, sz in fl:
                inside = (np.abs(pos[:, 0] - p[0]) < sz[0] / 2) & (np.abs(pos[:, 1] - p[2]) < sz[2] / 2) & (y < p[1]) & (y > p[1] - sz[1])
                ok &= ~(inside & (p[1] - y > float(g("maxDepth", 5))))
            place, yaw, size = place[ok], yaw[ok], size[ok]
            base = self.height(place[:, 0], place[:, 1]) + float(g("ofsY", 0))
            if not len(place):
                continue
            self._plant(name, place, base, yaw, size, none, posts)

    def _plant(self, name, place, base, yaw, size, none, posts):
        parts = self.data.model(name)
        leaves = any(self.data.look(p.material)[1] for p in parts)
        if leaves or "tree" in name.lower():
            rgba, w, low, high = self.data.flat(name)
            mean = float(size.mean()) * (high - low)
            tex = self.out.picture(rgba, 256 if mean > 5 else 128, holes=True, key=("tree", name))
            kind = len(self.out.kinds)
            self.out.kinds.append((tex, w, low, high, 90 + mean * 45))
            for p, y, s in zip(place, base, size):
                self.out.trees.append((float(p[0]), -float(p[1]), float(y), kind, float(s)))
        else:                                           # rocks: with their own triangles
            tall = max(np.ptp(np.concatenate([p.pos for p in parts]), 0)) * float(size.mean())
            want = int(np.clip(9000 / len(place), 20, np.clip(30 + tall * 5, 36, 110)))
            for k, (p, y, a, s) in enumerate(zip(place, base, yaw, size)):
                m = turn((np.cos(a / 2), 0, np.sin(a / 2), 0)) * s
                self._model(name, m, np.array((p[0], y, p[1])), want, None if none or posts else world.OBJECT, 60 + tall * 25, far2=150 + tall * 60)
        if posts and not none:
            for ofs, r, h in posts:
                c, s = np.cos(-yaw), np.sin(-yaw)
                x, z = place[:, 0] + (ofs[0] * c - ofs[1] * s) * size, place[:, 1] + (ofs[0] * s + ofs[1] * c) * size
                g = self.height(x, z)
                self.posts += [(a, -b, y + (ofs[2] - h / 2 - r) * q - .3, max(.12, r * q), (h + 2 * r) * q + .3) for a, b, y, q in zip(x, z, g, size)]

    def _model(self, name, m, at, want, touch, near, far2, few=None, solid=26, loose=None):
        """a model with its own triangles; m: turn and size, y up"""
        for lod, (count, a, b) in enumerate(((want, 0, near), (few or max(12, want // 4), near, far2))):
            low = self.data.low(name, count)
            if not low:
                self.missing.add(name)
                return
            inv = np.linalg.inv(m).T
            for mat, pos, uv, tris, nrm in low:
                tex, holes, amb, dif = self._pic(mat, 128)
                p, n = zup(pos @ m.T + at), nrm @ inv.T
                n = zup(n / (np.linalg.norm(n, axis=1, keepdims=True) + 1e-9))
                self.out.add(tex, p[tris], uv[tris], self.lit(n, amb, dif, self.sunny(p))[tris], out.HOLES if holes else out.SOLID, near=a, far=b, loose=loose)
        if touch is not None:                           # what stops cars is simpler than what is seen
            for _, pos, uv, tris, nrm in self.data.low(name, solid if solid > 26 else max(14, min(solid, want))):
                self._touch(zup(pos @ m.T + at)[tris], touch)

    # ----------------------------------------------------------- objects
    def _detail(self, m, at, parts, tall):
        """how many triangles stop the car: many where the road goes over it or through it"""
        if not hasattr(self, "_middle"):
            r = self.road
            self._middle = np.array([r.at(i, k / n) for i in range(r.nseg) for n in [max(1, int(r.seglen(i) / 5))] for k in range(n)])
        p = np.concatenate([x.pos for x in parts]) @ m.T + at
        lo, hi = p.min(0) - (3, 2, 3), p.max(0) + (3, 3, 3)
        return 700 if ((self._middle > lo) & (self._middle < hi)).all(1).any() else 60 if tall < 12 else 120

    def _objects(self):
        fix = (np.cos(np.pi / 4), 0, np.sin(np.pi / 4), 0)
        every = self.xml.findall("objects/o")
        for e in every:
            name, p, q, sc = e.get("name"), nums(e.get("pos")), nums(e.get("rot"), 4), nums(e.get("sc", "1 1 1"))
            if (name + ".mesh").lower() not in self.data.where:
                self.missing.add(name)
                continue
            m = turn(qmul((q[0], -q[3], q[1], q[2]), fix)) * np.array(sc)
            at = np.array((p[0], p[2], -p[1]))
            parts = self.data.model(name + ".mesh")
            if not parts:
                continue
            box = np.ptp(np.concatenate([x.pos for x in parts]), 0) * np.abs(sc)
            tall = float(np.linalg.norm(box))
            loose = (name + ".bullet").lower() in self.data.where
            want = int(np.clip(40 + tall * 9, 40, 420) * min(1, (60 / len(every)) ** .4))
            self._model(name + ".mesh", m, at, want, None if loose else world.OBJECT, 50 + tall * 3, 200 + tall * 20, solid=self._detail(m, at, parts, tall), loose=len(self.out.loose) if loose else None)
            if loose:
                self.out.loose.append([at[0], -at[2], at[1], float(max(box[0], box[2])) / 2, float(box[1]), 0, 0])

    def _fluids(self):
        kinds = fluid_kinds(self.data)
        for e in self.xml.findall("fluids/fluid"):
            name = e.get("name", "")
            if name not in kinds:
                self.missing.add(name)
                continue
            k, a = kinds[name]
            p, size, rot = nums(e.get("pos")), nums(e.get("size", "50 20 50")), nums(e.get("rot", "0 0 0"))
            c = np.maximum(colour(a["fogHSVA"], True), 0)
            solid = "ava" in name or "mud" in name or "ce" in name.split()
            alpha = 235 if solid else int(np.clip(110 + 45 * float(a["fogHSVA"].split()[3]), 90, 190))
            self.out.fluids.append((p[0], -p[2], p[1], size[0], size[2], size[1], np.radians(rot[0]), k, out.argb(c.clip(0, 1), alpha)))

    # ------------------------------------------------------------- end
    def _finish(self):
        t, r = self.out, self.road
        t.hgt = world.heights(self.h, self.cell, self.org, self.org, self.cells, r.lift)
        half = self.world / 2
        t.solid = world.solids(np.concatenate(self.tris) if self.tris else [], np.concatenate(self.surf) if self.surf else [], self.posts, (-half, -half, half, half))
        s = self.tag("start")
        for key, a, b in (("start", "pos", "rot"), ("start2", "pos2", "rot2")):
            setattr(t, key, (*nums(s.get(a)), 0, *nums(s.get(b, "0 0 0 1"), 4)))
        if not any(t.start2[:3]):                       # no place of its own for the other way round: turned by half
            x, y, z, w = t.start[4:]
            t.start2 = (*t.start[:4], y, -x, w, -z)
        checks, first = [], 0
        for i, q in enumerate(r.p):
            if q.check > 0:
                c, rad = q.pos.copy(), q.check * q.width
                if q.pipe > 0 and q.onpipe == 0:
                    rows, _, _ = r.rows(min(i, r.nseg - 1), 4, self.height)
                    c, rad = c + .5 * q.width * rows[0].up, rad * .5
                if i == r.first:
                    first = len(checks)
                checks.append((c[0], -c[2], c[1], rad))
        surf = [l.get("surf", "Default").encode()[:19].ljust(20, b"\0") for l in (self.roadlay + [{}] * 4)[:4]] + [l.get("surf", "Default").encode()[:19].ljust(20, b"\0") for l in (self.lay + [{}] * 4)[:4]]
        dmg = [float(l.get("dmg", 0)) for l in (self.lay + [{}] * 4)[:4]]
        dust = [self._dust(l, self.out.pics[self._pic(r.roads[k] or "roadJungle")[0]][0][..., :3].reshape(-1, 3).mean(0) / 255 if k < len(r.roads) else .5) for k, l in enumerate((self.roadlay + [{}] * 4)[:4])] \
            + [self._dust(l, self.mean[k] if k < len(self.mean) else .5) for k, l in enumerate((self.lay + [{}] * 4)[:4])]
        line = []                                       # the middle of the road for the map and for who falls off
        for i in range(r.nseg):
            for k in range(max(1, int(r.seglen(i) / 12))):
                line.append(r.at(i, k / max(1, int(r.seglen(i) / 12))))
        line = zup(np.array(line))
        t.game = struct.pack("<4i", len(checks), first, r.dir, int(r.closed)) + struct.pack("<8f", *r.box, r._sum[-1], float(self.tag("sky").get("windAmt", 0)), len(line), float(self.tag("car").get("tires", 0)), 0) + b"".join(surf) + struct.pack("<4f8I4f", *dmg, *dust, float(self.tag("car").get("gravity", 9.81)), float(self.tag("car").get("damage", 1)), float(self.tag("car").get("noWrongChks", 0)), 0) \
            + np.array(checks, "<f4").tobytes() + line.astype("<f4").tobytes()
        self._map(line)

    def _map(self, line):
        lo, hi = line[:, :2].min(0), line[:, :2].max(0)
        size = float((hi - lo).max()) * 1.12
        mid = (lo + hi) / 2
        im = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        p = [((x - mid[0]) / size * 512 + 256, 256 - (y - mid[1]) / size * 512) for x, y, _ in line]
        if self.road.closed:
            p.append(p[0])
        d.line(p, (20, 24, 30, 255), 22, "curve")
        d.line(p, (235, 235, 240, 255), 11, "curve")
        self.out.map = self.out.picture(np.asarray(im.resize((128, 128), Image.BOX)), 128, mip=False, holes=True)
        self.out.mapat = (float(mid[0]), float(mid[1]), size)


def _far_from(mask):
    """steps to the next True, sideways and up or down"""
    d = np.where(mask, 0, 9999).astype(np.int32)
    for k in range(1, len(d)):
        d[k] = np.minimum(d[k], d[k - 1] + 1)
    for k in range(len(d) - 2, -1, -1):
        d[k] = np.minimum(d[k], d[k + 1] + 1)
    for k in range(1, d.shape[1]):
        d[:, k] = np.minimum(d[:, k], d[:, k - 1] + 1)
    for k in range(d.shape[1] - 2, -1, -1):
        d[:, k] = np.minimum(d[:, k], d[:, k + 1] + 1)
    return d


def _shapes(data):
    if not hasattr(data, "_shapes"):
        root, out_ = ET.parse(os.path.join(data.root, "data/trees/collisions.xml")).getroot(), {}
        for o in root.findall("object"):
            s = [(nums(x.get("ofs")), float(x.get("r", 1)), float(x.get("h", 0))) for x in o.findall("shape") if x.get("type") in ("capsZ", "sphere")]
            out_[o.get("mesh")] = (nums(o.get("ofs")), s or None, False)
        for o in root.findall("none/object"):
            out_[o.get("mesh")] = ((0, 0, 0), None, True)
        data._shapes = out_
    return data._shapes


def fluid_kinds(data):
    if not hasattr(data, "_fluids"):
        root = ET.parse(os.path.join(data.root, "data/materials2/fluids.xml")).getroot()
        data._fluids = {e.get("name"): (i, e.attrib) for i, e in enumerate(root.iter("fluid"))}
    return data._fluids


def make(data, name):
    s = Scene(data, name)
    return s, s.out.write()
