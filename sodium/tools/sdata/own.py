"""Our own night city, cars, traffic and rims, all computed: the game runs without the files of anybody.
Made in the coordinates of the console (x right, y up, z ahead); solids are kept as the readers of files give them (x, y, up).

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

from . import cars, pack, pictures, sound, town
from .bundle import Solid
from .city import SWAP, Thing

HALF = 8.4                                      # of the road
WALK = 4.4
RNG = np.random.default_rng


class Picture:
    """a picture of our own with what the packers ask"""

    def __init__(self, name, rgba, use=0, mix=0):
        self.name, self.a, self.use, self.mix = name, np.asarray(rgba, np.uint8), use, mix
        self.key = cars.key_of("OWN_" + name)

    def rgba(self):
        return self.a


def solid(name, v, uv, col, tris, tex, pics) -> Solid:
    s = Solid()
    s.name, s.key, s.pics = name, cars.key_of("OWN_" + name), np.array(pics, "<u4")
    s.v = np.asarray(v, np.float32)[:, SWAP]
    s.n, s.uv, s.col = None, np.asarray(uv, np.float32), np.clip(np.asarray(col, float), 0, 255).astype(np.uint8)
    s.tris, s.tex = np.asarray(tris, int), np.asarray(tex, int)
    s.how = np.zeros(len(s.tris), int)
    s.low, s.high = s.v.min(0), s.v.max(0)
    return s


class Maker:
    """collects faces of one solid"""

    def __init__(self):
        self.v, self.uv, self.c, self.t, self.x, self.pics = [], [], [], [], [], []

    def face(self, p, uv, pic, col=(128, 128, 128)):
        """p: corners in a row round the face"""
        if pic.key not in self.pics:
            self.pics.append(pic.key)
        n, k = len(self.v), self.pics.index(pic.key)
        col = np.broadcast_to(np.asarray(col, float), (len(p), 3))
        self.v += [tuple(q) for q in p]
        self.uv += [tuple(q) for q in uv]
        self.c += [(*q, 255) for q in col]
        for i in range(1, len(p) - 1):
            self.t.append((n, n + i, n + i + 1))
            self.x.append(k)

    def solid(self, name):
        return solid(name, self.v, self.uv, self.c, self.t, self.x, self.pics)


# ------------------------------------------------------------- pictures
def _noise(rng, n, cells, m=None):
    a = rng.random((cells, cells if m is None else max(1, cells * m // n)))
    a = np.concatenate((a, a[:, :2]), 1)
    a = np.concatenate((a, a[:2]), 0)
    im = Image.fromarray((a * 255).astype(np.uint8)).resize(((m or n) * a.shape[1] // (a.shape[1] - 2), n * a.shape[0] // cells), Image.BICUBIC)
    return np.asarray(im)[:n, :m or n].astype(float) / 255


def _rgba(rgb, a=255):
    rgb = np.clip(rgb, 0, 255)
    return np.dstack((rgb, np.broadcast_to(np.asarray(a, float), rgb.shape[:2]))).astype(np.uint8)


def _asphalt(rng, lines=True):
    n = 256
    g = 46 + 20 * _noise(rng, n, 8) + 14 * _noise(rng, n, 32) + rng.normal(0, 5, (n, n))
    x = np.linspace(-1, 1, n)
    for c in (-.74, -.52, -.24, .24, .52, .74):  # where the wheels run it is darker
        g -= 9 * np.exp(-((x - c) / .05) ** 2)
    rgb = np.dstack((g, g, g * 1.06))
    wet = 90 + 120 * _noise(rng, n, 6) ** 2
    if lines:
        y = np.arange(n)[:, None] / n
        for c, w, dash, col in ((-.965, .012, 0, (190, 190, 190)), (.965, .012, 0, (190, 190, 190)), (-.02, .010, 0, (215, 160, 40)), (.02, .010, 0, (215, 160, 40)), (-.49, .010, 1, (190, 190, 190)), (.49, .010, 1, (190, 190, 190))):
            on = (np.abs(x - c) < w)[None] & ((y < .45) if dash else (y >= 0))
            rgb[on] = rgb[on] * .25 + np.array(col) * .75
    return Picture("ASPHALT" if lines else "PLAZA", _rgba(rgb, wet), use=2)


def _paving(rng):
    n = 128
    g = 84 + 22 * _noise(rng, n, 16) + rng.normal(0, 5, (n, n))
    g[::16] *= .6
    g[:, ::16] *= .6
    return Picture("PAVING", _rgba(np.dstack((g, g * .98, g * .94)), 60), use=2)


def _facade(rng, name, wall, glass, lit, share, wide, tall, pane):
    """wide x tall windows"""
    n = 128
    a = np.ones((n, n, 3)) * wall * (.72 + .4 * _noise(rng, n, 16)[:, :, None]) * (.94 + .1 * rng.random((n, 1, 1)))
    w, h = n // wide, n // tall
    for j in range(tall):
        a[j * h:j * h + 2] *= .7
        warm = rng.random() < .5
        for i in range(wide):
            x0, x1 = int(i * w + w * (1 - pane[0]) / 2), int(i * w + w * (1 + pane[0]) / 2)
            y0, y1 = int(j * h + h * .22), int(j * h + h * (.22 + pane[1]))
            on = rng.random() < share
            c = np.array(lit if warm else (190, 215, 235)) * rng.uniform(.55, 1.05) if on else np.array(glass) * rng.uniform(.6, 1.2)
            f = np.linspace(1, .72 if on else 1.7, max(1, y1 - y0))[:, None, None]
            a[y0:y1, x0:x1] = c * f
            if on and rng.random() < .5:        # a blind half down
                a[y0:y0 + (y1 - y0) // 2, x0:x1] *= .55
            a[y0:y1, (x0 + x1) // 2] *= .5
    return Picture(name, _rgba(a))


def _shop(rng, name, hue):
    n = 128
    a = np.zeros((n, n, 3)) + (26, 26, 32)
    for k in range(2):
        x0, x1 = k * 64 + 5, k * 64 + 59
        g = np.linspace(1.15, .75, 72)[:, None, None]
        a[40:112, x0:x1] = np.array(hue) * g * (.75 + .4 * rng.random((1, x1 - x0, 1)))
        for _ in range(9):                      # what stands in the window
            x, w, h = rng.integers(x0 + 2, x1 - 9), rng.integers(4, 9), rng.integers(12, 44)
            a[112 - h:112, x:x + w] = np.array(hue) * rng.uniform(.1, .5) * rng.uniform(.5, 1.3, 3)
        a[40:112, x0 + 26:x0 + 28] = (30, 30, 34)
    a[14:36] = np.array(rng.permutation([190, 60, 40]), float) * .8
    a[14:16] = a[34:36] = (220, 210, 190)
    return Picture(name, _rgba(a))


def _sign(name, words, col, box=False):
    """tubes of light, drawn by hand of the machine"""
    font = ImageFont.truetype(sound.own.FONT, 44)
    w = max(int(font.getlength(words)) + 28, 64)
    im = Image.new("L", (w, 64), 0)
    d = ImageDraw.Draw(im)
    if box:
        d.rounded_rectangle((4, 4, w - 5, 59), 12, outline=255, width=3)
    d.text((14, 5), words, font=font, fill=0, stroke_width=2, stroke_fill=255)
    side = (128, 32)
    core = np.asarray(im.resize(side, Image.LANCZOS)).astype(float) / 255
    glow = np.asarray(im.filter(ImageFilter.GaussianBlur(6)).resize(side, Image.BOX)).astype(float) / 255
    a = np.clip(core[:, :, None] * (np.array(col) * .6 + 110) + glow[:, :, None] * np.array(col) * 1.1, 0, 255)
    return Picture("SIGN_" + name, _rgba(a), use=2, mix=2)


def _poster(rng, name, head, foot, a, b):
    n = 128
    y, x = np.mgrid[:n, :n] / n
    c = np.array(a) * (1 - y)[:, :, None] + np.array(b) * y[:, :, None]
    for _ in range(7):
        q, w = rng.random(), rng.uniform(.01, .05)
        c[np.abs(y - .35 * x - q + .2) < w] *= rng.uniform(.6, 1.5)
    im = Image.fromarray(np.clip(c, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(im)
    for t, yy, s in ((head, 26, 30), (foot, 82, 15)):
        while (f := ImageFont.truetype(sound.own.FONT, s)).getlength(t) > 118:
            s -= 1
        d.text((64 - f.getlength(t) / 2, yy), t, font=f, fill=(255, 250, 235), stroke_width=2, stroke_fill=(10, 10, 20))
    return Picture("POSTER_" + name, _rgba(np.asarray(im).astype(float)))


def _tree(rng, name, palm=False):
    n = 128
    im = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if palm:
        d.line([(66, 127), (62, 80), (64, 34)], fill=(92, 78, 60, 255), width=5)
        for k in range(15):
            t = k / 14 * 2 * np.pi
            q = [(64 + np.cos(t) * r * 58, 34 + np.sin(t) * r * 22 + 34 * r * r) for r in np.linspace(0, 1, 7)]
            d.line(q, fill=(int(38 + 30 * rng.random()), int(74 + 40 * rng.random()), 44, 255), width=5)
    else:
        d.line([(64, 127), (63, 60)], fill=(74, 62, 50, 255), width=6)
        for t in (-.9, -.4, .3, .8):
            d.line([(63, 84), (64 + 40 * np.sin(t), 84 - 44 * np.cos(t))], fill=(70, 58, 48, 255), width=3)
        for _ in range(430):
            r, t = 50 * rng.random() ** .5, rng.random() * 2 * np.pi
            x, y, s = 64 + r * np.cos(t), 46 + .82 * r * np.sin(t), rng.uniform(1.5, 4.5)
            k = rng.uniform(.5, 1.2)
            d.ellipse((x - s, y - s, x + s, y + s), fill=(int(52 * k), int(78 * k), int(40 * k), 255))
    return Picture(name, np.asarray(im), use=1)


def _stripes(name):
    y, x = np.mgrid[:32, :32]
    a = np.where(((x + y) // 8 % 2)[..., None] == 0, (235, 232, 224), (220, 78, 20)).astype(float)
    return Picture(name, _rgba(a))


def _flat(name, c, use=0, mix=0):
    return Picture(name, _rgba(np.zeros((8, 8, 3)) + c), use, mix)


def _sky(rng, glow):
    h, w = 128, 512
    y = np.linspace(0, 1, h)[:, None]           # 0: up, 1: at the horizon
    a = np.array((8, 10, 24.0)) * (1 - y)[..., None] + np.array(glow) * (y ** 2.6)[..., None]
    a = np.broadcast_to(a, (h, w, 3)).copy()
    c = _noise(rng, h, 4, w) * .55 + _noise(rng, h, 8, w) * .3 + _noise(rng, h, 16, w) * .15
    c = np.clip((c - .46) * 3.4, 0, 1)[:, :, None]
    a = a * (1 - .5 * c) + c * (np.array((26, 26, 40)) + np.array(glow) * .5 * y[..., None])
    s = rng.random((h, w)) > .9975
    a[s] += rng.uniform(60, 150, (int(s.sum()), 1)) * (1 - c[s])
    yy, xx = np.mgrid[:h, :w]
    m = np.hypot(xx - 390, (yy - 34))
    a += (np.clip(9 - m, 0, 1) * 170 + 40 * np.exp(-m / 12))[:, :, None] * (.95, .97, 1)
    top = np.zeros((64, 64, 3)) + a[:3].mean((0, 1))
    return Picture("SKY", _rgba(a)), Picture("SKYTOP", _rgba(top))


# ----------------------------------------------------------------- city
WORDS = (("NOODLES", (255, 60, 60), 1), ("HOTEL", (255, 70, 160), 0), ("24 H", (80, 255, 120), 1), ("ARCADE", (90, 140, 255), 0), ("BAR", (255, 170, 40), 1), ("KINO", (255, 230, 90), 0), ("TYRES", (60, 230, 255), 1), ("DANCE", (210, 80, 255), 0), ("SUSHI", (255, 90, 90), 0), ("GARAGE", (70, 255, 220), 1))


class City:
    """the same to ask as city.City"""

    def __init__(self, seed, corners, closed, theme):
        self.rng, self.closed, self.theme, self.race = RNG(seed), closed, theme, 1
        self.things, self.flares, self.pictures, self.solids, self.sight, self.grid = [], [], {}, {}, {}, np.zeros((0, 3))
        self._path(np.array(corners, float))
        self._pictures()
        self._road()
        self._lights()
        self._houses()
        self._over()
        self._far()
        self._dome()
        self._loose()

    def zone_at(self, x, y):
        return None

    def lap(self, step=7.0):
        n = len(self.pos)
        return self.pos.copy(), self.right.copy(), np.full(n, HALF - .1), np.full(n, HALF - .1)

    # ---
    def _path(self, c):
        """corners (x, z, height, radius) joined by lines and arcs"""
        pts, m = [], len(c)
        for i in range(m):
            p = c[i]
            if not self.closed and i in (0, m - 1):
                pts.append(p[:3])
                continue
            a, b = c[i - 1] - p, c[(i + 1) % m] - p
            u, w = a[:2] / np.linalg.norm(a[:2]), b[:2] / np.linalg.norm(b[:2])
            half = np.arccos(np.clip(u @ w, -1, 1)) / 2
            cut = min(p[3] / np.tan(half), .48 * np.linalg.norm(a[:2]), .48 * np.linalg.norm(b[:2]))
            s, e = p[:2] + u * cut, p[:2] + w * cut
            for t in np.linspace(0, 1, 14):     # near enough to an arc
                q = (1 - t) ** 2 * s + 2 * t * (1 - t) * p[:2] + t * t * e
                pts.append((q[0], q[1], p[2]))
        q = np.array(pts)
        if self.closed:
            q = np.concatenate((q, q[:1]))
        s = np.concatenate(([0], np.cumsum(np.hypot(*np.diff(q[:, :2], axis=0).T))))
        n = int(round(s[-1] / 7))
        at = np.linspace(0, s[-1], n, endpoint=not self.closed)
        p = np.stack([np.interp(at, s, q[:, k]) for k in (0, 2, 1)], 1)
        for _ in range(60):                     # hills are long
            r = np.convolve(np.concatenate((p[-1:, 1], p[:, 1], p[:1, 1])) if self.closed else np.pad(p[:, 1], 1, "edge"), (.25, .5, .25), "valid")
            p[:, 1] = r
        self.pos, self.long = p, s[-1]
        d = np.roll(p, -1, 0) - np.roll(p, 1, 0) if self.closed else np.gradient(p, axis=0)
        r = np.stack((d[:, 2], 0 * d[:, 0], -d[:, 0]), 1)
        self.right = r / np.linalg.norm(r, axis=1, keepdims=True)
        self.n = n

    def _pictures(self):
        r = self.rng
        some = [_asphalt(r), _asphalt(r, False), _paving(r), _flat("KERB", (120, 118, 112)), _flat("DARK", (24, 24, 30)), _flat("STEEL", (92, 96, 104)), _flat("BULB", (255, 226, 170), 0, 2), _stripes("STRIPES"),
                _facade(r, "BRICK", (92, 58, 48), (16, 20, 30), (255, 206, 130), .34, 6, 5, (.46, .52)), _facade(r, "OFFICE", (58, 62, 72), (18, 26, 40), (255, 226, 170), .42, 8, 8, (.84, .56)),
                _facade(r, "TOWER", (36, 42, 54), (14, 24, 40), (235, 240, 220), .30, 8, 10, (.94, .70)), _facade(r, "STONE", (104, 98, 88), (18, 20, 28), (255, 196, 110), .30, 5, 5, (.40, .60)), _facade(r, "STORE", (70, 66, 62), (20, 18, 20), (255, 180, 90), .12, 4, 3, (.60, .40)),
                _shop(r, "SHOP_A", (250, 220, 170)), _shop(r, "SHOP_B", (180, 230, 250)), _shop(r, "SHOP_C", (250, 180, 220)), _tree(r, "TREE"), _tree(r, "PALM", True),
                _poster(r, "SODIUM", "SODIUM", "N I G H T S", (200, 90, 10), (30, 10, 40)), _poster(r, "REDLINE", "REDLINE", "drive the atlas", (150, 20, 30), (20, 20, 40)), _poster(r, "COLA", "ZAP!", "tastes like voltage", (20, 90, 170), (10, 160, 130)), _poster(r, "RADIO", "RADIO 0", "all night long", (90, 20, 130), (220, 60, 90))]
        some += [_sign(w.replace(" ", ""), w, c, b) for w, c, b in WORDS]
        self.p = {q.name: q for q in some}
        for q in some:
            self.pictures[q.key] = q

    def light_at(self, p):
        """what the lamps give a corner"""
        p = np.atleast_2d(p)
        c = np.zeros((len(p), 3)) + (34, 36, 52)
        d2 = ((p[:, None] - self.bulbs[None]) ** 2 * (1, .35, 1)).sum(2)
        return np.minimum(c + (170 * np.exp(-d2 / 190)).sum(1)[:, None] * (1, .74, .44), 190)

    def add(self, s, at=(0, 0, 0), yaw=0.0):
        t = Thing()
        c, n = np.cos(yaw), np.sin(yaw)
        t.section, t.flags, t.name, t.shapes = 0, 0, s.name, [s, None, None]
        t.at, t.turn = np.array(at, float)[SWAP], np.array(((c, -n, 0), (n, c, 0), (0, 0, 1)), float)
        self.things.append(t)

    def place(self, i, lat, y=0.0):
        """beside node i (may be between two)"""
        k = int(np.floor(i))
        f = i - k
        a, b = k % self.n if self.closed else min(k, self.n - 1), (k + 1) % self.n if self.closed else min(k + 1, self.n - 1)
        p, r = self.pos[a] * (1 - f) + self.pos[b] * f, self.right[a] * (1 - f) + self.right[b] * f
        return p + r * lat + (0, y, 0)

    def clear(self, x, z, far):
        return np.hypot(self.pos[:, 0] - x, self.pos[:, 2] - z).min() > far

    def _road(self):
        self.lamps = [(i, side) for k, i in enumerate(np.arange(1, self.n - 1, 4.5)) for side in ((-1, 1)[k % 2],)]
        self.bulbs = np.array([self.place(i, s * (HALF - 1.6), 7.6) for i, s in self.lamps])
        lat = [-HALF - 26, -HALF - WALK, -HALF - .3, -HALF, -HALF * .5, 0, HALF * .5, HALF, HALF + .3, HALF + WALK, HALF + 26]
        up = [.13, .15, .15, 0, .05, .08, .05, 0, .15, .15, .13]
        names = ["PLAZA", "PAVING", "KERB", "ASPHALT", "ASPHALT", "ASPHALT", "ASPHALT", "KERB", "PAVING", "PLAZA"]
        last = self.n if self.closed else self.n - 1
        for i in range(0, last, 2):
            m = Maker()
            for k in range(i, min(i + 2, last)):
                p = [np.array([self.place(k + e, x, y) for x, y in zip(lat, up)]) for e in (0, 1)]
                c = [self.light_at(q) for q in p]
                for j, name in enumerate(names):
                    if name == "ASPHALT":
                        u = [(x / HALF + 1) / 2 for x in lat[j:j + 2]]
                        v = (k % 2 / 2, k % 2 / 2 + .5)
                    else:
                        u = [x / 4 for x in lat[j:j + 2]]
                        v = (0, 7 / 4) if name != "PLAZA" else (0, .6)
                        u = [x / 4 for x in u] if name == "PLAZA" else u
                    m.face([p[0][j], p[1][j], p[1][j + 1], p[0][j + 1]], [(u[0], v[0]), (u[0], v[1]), (u[1], v[1]), (u[1], v[0])], self.p[name], [c[0][j], c[1][j], c[1][j + 1], c[0][j + 1]])
            self.add(m.solid(f"TRS_{i:04d}"))

    def _lights(self):
        m, st, bulb = Maker(), self.p["STEEL"], self.p["BULB"]

        def bar(a, b, w, pic, col=(120, 110, 100)):
            a, b = np.array(a, float), np.array(b, float)
            for x, z in ((w, 0), (0, w)):
                m.face([a - (x, 0, z), b - (x, 0, z), b + (x, 0, z), a + (x, 0, z)] if abs(b[1] - a[1]) > .5 else [a - (0, w, 0), b - (0, w, 0), b + (0, w, 0), a + (0, w, 0)], [(0, 0), (0, 1), (1, 1), (1, 0)], pic, col)
        bar((0, 0, 0), (0, 7.4, 0), .09, st)
        bar((0, 7.4, 0), (-3.1, 7.8, 0), .07, st)
        m.face([(-3.4, 7.70, -.22), (-3.4, 7.70, .22), (-2.5, 7.62, .22), (-2.5, 7.62, -.22)], [(0, 0), (0, 1), (1, 1), (1, 0)], bulb, (255, 255, 255))
        s = m.solid("XO_STREETLAMP")
        trees = []
        for name, w, h in (("TREE", 3.0, 6.4), ("PALM", 3.4, 8.2)):
            t = Maker()
            for x, z in ((w, 0), (0, w)):
                t.face([(-x, 0, -z), (-x, h, -z), (x, h, z), (x, 0, z)], [(0, 1), (0, 0), (1, 0), (1, 1)], self.p[name], (105, 98, 84))
            trees.append(t.solid("XO_" + name))
        for (i, side), b in zip(self.lamps, self.bulbs):
            r = self.right[int(i) % self.n] * side
            self.add(s, self.place(i, side * (HALF + 1.0), .15), np.arctan2(-r[2], r[0]))
            self.flares.append((*b, "lamp"))
            if self.rng.random() < self.theme["green"]:
                j = i + self.rng.uniform(1.4, 3)
                if j < self.n - 1:
                    self.add(trees[self.theme["palms"] and self.rng.random() < .8], self.place(j, side * (HALF + 2.4), .15), self.rng.uniform(0, 3))

    def _box(self, m, w, d, y0, y1, pic, each, col, top=True):
        """walls; each: metres a picture is high and wide. The front is at z = 0 and looks to -z"""
        c = [(-w / 2, 0), (w / 2, 0), (w / 2, d), (-w / 2, d)]
        for k in range(4):
            (x0, z0), (x1, z1) = c[k], c[(k + 1) % 4]
            u = max(1, round(np.hypot(x1 - x0, z1 - z0) / each * 2)) / 2
            v = max(1, round((y1 - y0) / each * 2)) / 2
            g = (1, .72, .62, .72)[k]
            lo, hi = np.array(col) * g, np.array(col) * g * .62
            m.face([(x0, y0, z0), (x0, y1, z0), (x1, y1, z1), (x1, y0, z1)], [(0, v), (0, 0), (u, 0), (u, v)], pic, [lo, hi, hi, lo])
        if top:
            m.face([(x, y1, z) for x, z in c], [(0, 0), (1, 0), (1, 1), (0, 1)], self.p["DARK"], (60, 60, 70))

    def _houses(self):
        r, no, signs = self.rng, 0, [q for n, q in self.p.items() if n.startswith("SIGN_")]
        posters = [q for n, q in self.p.items() if n.startswith("POSTER_")]
        for side in (-1, 1):
            i = 1.0
            while i < self.n - 2:
                w = r.uniform(13, 27)
                d, mid = r.uniform(12, 20), i + w / 14
                back = r.choice((0, 0, 0, 2.5))
                p = self.place(mid, side * (HALF + WALK + .1 + back))
                out = self.right[int(mid) % self.n] * side
                i = mid + w / 14 + (r.choice((.15, .15, .4, 1.6)))
                q = p + out * d
                if not self.clear(q[0], q[2], HALF + WALK + d * .82) or r.random() < self.theme["gaps"]:
                    continue
                kind = r.choice(self.theme["walls"])
                tall = {"TOWER": r.uniform(38, 95), "OFFICE": r.uniform(18, 52), "BRICK": r.uniform(9, 22), "STONE": r.uniform(12, 34), "STORE": r.uniform(6, 11)}[kind]
                m, no = Maker(), no + 1
                lit = self.light_at(p + (0, 3, 0))[0] * .8 + 36
                self._box(m, w, d, 4.4, 4.4 + tall, self.p[kind], 14 if kind != "TOWER" else 18, lit * .9)
                n = max(1, round(w / 9))
                for k in range(n):
                    x0, x1 = -w / 2 + w * k / n, -w / 2 + w * (k + 1) / n
                    m.face([(x0, -.4, -.07), (x0, 4.4, -.07), (x1, 4.4, -.07), (x1, -.4, -.07)], [(0, .95), (0, .05), (1, .05), (1, .95)], self.p["SHOP_" + "ABC"[r.integers(3)]] if kind != "STORE" else self.p["STORE"], (190, 190, 190) if kind != "STORE" else lit)
                self._box(m, w, d - .02, -.4, 4.4, self.p["DARK"], 20, lit * .8, False)
                if tall > 12 and r.random() < .5:       # a part of it goes on higher
                    self._shift(m, w * .55, d * .6, 4.4 + tall, 4.4 + tall + r.uniform(5, 16), self.p[kind], lit * .7, d * .2)
                yaw = np.arctan2(out[0], out[2])
                self.add(m.solid(f"XB_HOUSE_{no}"), p, yaw)
                for _ in range(r.integers(0, 3) if kind != "TOWER" else r.integers(0, 2)):
                    g, q = Maker(), signs[r.integers(len(signs))]
                    if r.random() < .4:         # it stands out from the wall
                        y, x = r.uniform(5, 9), r.uniform(-w / 2 + 1, w / 2 - 1)
                        g.face([(x, y, -.2), (x, y + 1.3, -.2), (x, y + 1.3, -4.4), (x, y, -4.4)], [(0, 1), (0, 0), (1, 0), (1, 1)], q, (255, 255, 255))
                    else:
                        a, y = min(w * .36, r.uniform(2.4, 5)), r.uniform(4.6, min(9, 4 + tall * .6))
                        x = r.uniform(-w / 2 + a, w / 2 - a)
                        g.face([(x - a, y, -.18), (x - a, y + a * .5, -.18), (x + a, y + a * .5, -.18), (x + a, y, -.18)], [(0, 1), (0, 0), (1, 0), (1, 1)], q, (255, 255, 255))
                    self.add(g.solid(f"XB_SIGN_{no}_{_}"), p, yaw)
                if 6 < tall < 24 and r.random() < .3:
                    g, q, y = Maker(), posters[r.integers(len(posters))], 4.6 + tall
                    g.face([(-5, y, 1), (-5, y + 7, 1), (5, y + 7, 1), (5, y, 1)], [(0, 1), (0, 0), (1, 0), (1, 1)], q, (225, 225, 225))
                    for x in (-4, 4):
                        g.face([(x - .2, y - .5, 1.3), (x - .2, y + 6.5, 1.3), (x + .2, y + 6.5, 1.3), (x + .2, y - .5, 1.3)], [(0, 0), (0, 1), (1, 1), (1, 0)], self.p["STEEL"], (60, 60, 60))
                    self.add(g.solid(f"XB_BOARD_{no}"), p, yaw + r.uniform(-.5, .5))

    def _shift(self, m, w, d, y0, y1, pic, col, z):
        k = len(m.v)
        self._box(m, w, d, y0, y1, pic, 14, col)
        m.v[k:] = [(x, y, q + z) for x, y, q in m.v[k:]]

    def _over(self):
        """bridges across the road"""
        for f in self.theme["bridges"]:
            i = int(f * self.n)
            p, r = self.pos[i], self.right[i]
            m, w, y = Maker(), 46.0, 7.2
            for z0, z1 in ((-5, 5),):
                for a, b, pic, c in (((-w, y, z0), (w, y, z1), "DARK", 90), ((-w, y + 1.6, z0), (w, y + 1.6, z1), "PAVING", 60)):
                    m.face([a, (a[0], a[1], z1), b, (b[0], b[1], z0)], [(0, 0), (0, 2), (18, 2), (18, 0)], self.p[pic], (c, c, c))
                for z in (z0, z1):
                    m.face([(-w, y, z), (-w, y + 2.6, z), (w, y + 2.6, z), (w, y, z)], [(0, 1), (0, 0), (12, 0), (12, 1)], self.p["PAVING"], (120, 108, 92))
            for x in (-HALF - 3.4, HALF + 3.4):
                for z in (-3.5, 3.5):
                    for a, b in (((-.6, -.6), (.6, -.6)), ((.6, -.6), (.6, .6)), ((.6, .6), (-.6, .6)), ((-.6, .6), (-.6, -.6))):
                        m.face([(x + a[0], -1, z + a[1]), (x + a[0], y, z + a[1]), (x + b[0], y, z + b[1]), (x + b[0], -1, z + b[1])], [(0, 2), (0, 0), (.4, 0), (.4, 2)], self.p["PAVING"], (120, 104, 84))
            m.face([(-4, y - .05, -4), (-4, y - .05, 4), (4, y - .05, 4), (4, y - .05, -4)], [(0, 0), (0, 1), (1, 1), (1, 0)], self.p["BULB"], (90, 90, 90))
            self.add(m.solid(f"XB_BRIDGE_{i}"), p, np.arctan2(-r[2], r[0]))
            self.flares.append((*(p + (0, y - .3, 0)), "bridge"))

    def _far(self):
        """towers that are only seen from afar"""
        r, c, no = self.rng, self.pos[:, [0, 2]], 0
        lo, hi = c.min(0) - 260, c.max(0) + 260
        for _ in range(900):
            x, z = r.uniform(lo[0], hi[0]), r.uniform(lo[1], hi[1])
            far = np.hypot(c[:, 0] - x, c[:, 1] - z).min()
            if not 58 < far < 250 or no > self.theme["towers"]:
                continue
            m, no = Maker(), no + 1
            w, tall = r.uniform(18, 34), r.uniform(26, 70) + far * .25
            y = self.pos[np.hypot(c[:, 0] - x, c[:, 1] - z).argmin(), 1] - 2
            self._box(m, w, w * r.uniform(.7, 1.2), 0, tall, self.p[("TOWER", "OFFICE", "TOWER", "STONE")[r.integers(4)]], 20, (96, 96, 110))
            if tall > 70:
                m.face([(-.4, tall, w / 2), (-.4, tall + 14, w / 2), (.4, tall + 14, w / 2), (.4, tall, w / 2)], [(0, 0), (0, 1), (1, 1), (1, 0)], self.p["STEEL"], (90, 90, 90))
            self.add(m.solid(f"XB_TOWER_{no}"), (x, y, z), r.uniform(0, np.pi))

    def _loose(self):
        """cones and barriers beside the road that a car can knock over"""
        r = self.rng
        for no, i in enumerate(range(14, self.n - 6, 11)):
            side = 1 if no % 2 else -1
            for k in range(3 if no % 3 else 1):
                p, m = self.place(i + k * .45, side * (HALF - .7)), Maker()
                yaw = np.arctan2(-self.right[i % self.n][2], self.right[i % self.n][0])
                if no % 3:                      # cones
                    for a in range(4):
                        x, y = ((-1, -1), (1, -1), (1, 1), (-1, 1))[a], ((1, -1), (1, 1), (-1, 1), (-1, -1))[a]
                        m.face([(x[0] * .2, 0, x[1] * .2), (x[0] * .04, .72, x[1] * .04), (y[0] * .04, .72, y[1] * .04), (y[0] * .2, 0, y[1] * .2)], [(0, 0), (0, 1), (.4, 1), (.4, 0)], self.p["STRIPES"], (150, 140, 130))
                else:
                    for z, turn in ((-.06, 1), (.06, -1)):
                        m.face([(-1 * turn, .55, z), (-1 * turn, .95, z), (1 * turn, .95, z), (1 * turn, .55, z)], [(0, 1), (0, 0), (4, 0), (4, 1)], self.p["STRIPES"], (150, 140, 130))
                    for x in (-.8, .8):
                        for t in (1, -1):
                            m.face([(x - .05 * t, 0, 0), (x - .05 * t, .97, 0), (x + .05 * t, .97, 0), (x + .05 * t, 0, 0)], [(0, 0), (0, 1), (1, 1), (1, 0)], self.p["STEEL"], (120, 120, 120))
                self.add(m.solid(f"XO_CONE_{no}_{k}"), p, yaw + r.uniform(-.2, .2))

    def _dome(self):
        a, b = _sky(self.rng, self.theme["glow"])
        self.pictures[a.key], self.pictures[b.key] = a, b
        m, R, hs = Maker(), 6000.0, (-3400, 0, 1300, 2900, 4500)
        vs = (1, .97, .62, .25, 0)
        for k in range(16):
            t0, t1 = k * np.pi / 8, (k + 1) * np.pi / 8
            for h0, h1, v0, v1 in zip(hs, hs[1:], vs, vs[1:]):
                q = [(np.sin(t) * np.sqrt(max(R * R - h * h, 0)), h, np.cos(t) * np.sqrt(max(R * R - h * h, 0))) for t, h in ((t0, h0), (t0, h1), (t1, h1), (t1, h0))]
                m.face(q, [(k / 8, v0), (k / 8, v1), ((k + 1) / 8, v1), ((k + 1) / 8, v0)], a)
            r = np.sqrt(R * R - 4500 ** 2)
            m.face([(np.sin(t0) * r, 4500, np.cos(t0) * r), (0, 5200, 0), (np.sin(t1) * r, 4500, np.cos(t1) * r)], [(0, 0), (.5, .5), (1, 0)], b)
        self.sky = m.solid("SKYDOME")


LOOP = dict(green=.55, palms=False, gaps=.10, walls=("BRICK", "OFFICE", "TOWER", "STONE", "OFFICE"), bridges=(.22, .61), towers=70, glow=(70, 48, 40))
PIER = dict(green=.7, palms=True, gaps=.22, walls=("STORE", "BRICK", "STONE", "TOWER"), bridges=(.45,), towers=40, glow=(40, 52, 78))
CITIES = (("Canal Loop", 11, [(0, 0, 0, 40), (0, 420, 4, 60), (-190, 560, 9, 60), (-190, 820, 7, 45), (160, 860, 2, 60), (330, 660, 0, 50), (330, 330, 3, 60), (210, 190, 5, 45), (230, -120, 0, 60)], True, LOOP),
          ("Pier Mile", 12, [(0, 0, 0, 0), (0, 700, 5, 400), (60, 1500, 0, 0)], False, PIER))


# ----------------------------------------------------------------- cars
def _curve(z, pts):
    """smooth through a few points"""
    p = np.array(pts, float)
    x, y = p[:, 0], p[:, 1]
    d = np.diff(y) / np.diff(x)
    m = np.concatenate((d[:1], np.where(d[:-1] * d[1:] > 0, 2 * d[:-1] * d[1:] / (d[:-1] + d[1:] + 1e-9), 0), d[-1:]))
    k = np.clip(np.searchsorted(x, z) - 1, 0, len(x) - 2)
    h = x[k + 1] - x[k]
    t = np.clip((z - x[k]) / h, 0, 1)
    return (2 * t ** 3 - 3 * t ** 2 + 1) * y[k] + (t ** 3 - 2 * t ** 2 + t) * h * m[k] + (3 * t ** 2 - 2 * t ** 3) * y[k + 1] + (t ** 3 - t ** 2) * h * m[k + 1]


CARS = (
    dict(name="Kestrel GT", long=4.45, wide=1.80, wheel=.325, base=2.62, front=.95, belt=[(-2.2, .72), (-1.9, .86), (-1, .90), (.4, .86), (1.5, .74), (2.2, .52)], roof=[(-1.95, .84), (-1.35, 1.02), (-.75, 1.22), (-.1, 1.28), (.35, 1.20), (.95, .88)], cabin=(-1.75, .95), slim=.60,
         num=dict(mass=1.42, final=3.7, rear=1, gears=(3.6, 2.2, 1.55, 1.18, .92, .76), idle=900, red=7000, most=7600, torque=(.20, .27, .31, .345, .36, .355, .34, .315, .27))),
    dict(name="Vesper RS", long=4.12, wide=1.74, wheel=.310, base=2.56, front=.86, belt=[(-2.05, .84), (-1.8, .94), (-.8, .93), (.5, .90), (1.4, .80), (2.05, .56)], roof=[(-2.0, .98), (-1.75, 1.24), (-1.1, 1.40), (-.2, 1.42), (.4, 1.32), (1.1, .92)], cabin=(-1.95, 1.08), slim=.62,
         num=dict(mass=1.21, final=4.3, rear=0, gears=(3.2, 2.05, 1.45, 1.1, .88), idle=900, red=7600, most=8300, torque=(.15, .19, .22, .24, .25, .255, .25, .24, .21))),
    dict(name="Orca V8", long=4.78, wide=1.88, wheel=.335, base=2.80, front=.98, belt=[(-2.4, .80), (-2.1, .93), (-1.1, .95), (.3, .93), (1.6, .86), (2.35, .66)], roof=[(-1.7, .94), (-1.25, 1.14), (-.7, 1.30), (-.05, 1.34), (.4, 1.25), (.9, .95)], cabin=(-1.55, .92), slim=.60,
         num=dict(mass=1.68, final=3.2, rear=1, gears=(3.1, 1.95, 1.35, 1.0, .72), idle=700, red=6000, most=6600, torque=(.36, .43, .47, .49, .49, .475, .45, .40, .33))),
)
CIVIL = (
    dict(name="Cab", long=4.7, wide=1.80, wheel=.32, base=2.8, front=.9, belt=[(-2.35, .88), (-1.9, .97), (0, .97), (1.5, .90), (2.3, .72)], roof=[(-1.7, .97), (-1.2, 1.36), (-.5, 1.46), (.2, 1.44), (.6, 1.30), (1.0, .95)], cabin=(-1.6, .98), slim=.66, paints=((226, 170, 30), (226, 170, 30), (230, 230, 226), (40, 90, 60)), taxi=1),
    dict(name="Saloon", long=4.55, wide=1.76, wheel=.31, base=2.7, front=.9, belt=[(-2.25, .84), (-1.9, .93), (0, .93), (1.4, .86), (2.2, .66)], roof=[(-1.65, .93), (-1.1, 1.30), (-.4, 1.41), (.2, 1.39), (.6, 1.26), (1.0, .91)], cabin=(-1.55, .98), slim=.64, paints=((60, 64, 74), (120, 30, 34), (170, 172, 176), (36, 54, 96))),
    dict(name="Van", long=5.0, wide=1.94, wheel=.34, base=3.1, front=.85, belt=[(-2.5, 1.12), (0, 1.12), (1.5, 1.10), (2.1, .98), (2.45, .66)], roof=[(-2.5, 2.05), (-2.2, 2.14), (0, 2.16), (1.0, 2.10), (1.45, 1.86), (2.05, 1.05)], cabin=(-2.49, 2.05), slim=.80, paints=((214, 214, 210), (40, 70, 110), (150, 120, 70), (90, 30, 30)), blind=.6),
)
GLASS, DARK, HEAD_, TAIL_, SIDE_, SKINP, PLATE, RIM_, TYRE_ = (cars.key_of("OWN_" + n) for n in ("GLASS", "BLACK", "HEAD", "TAILS", "SIDE", "SKIN", "PLATE", "RIMS", "TYRE"))


def _car_pictures() -> dict:
    n, out = 64, {}
    y, x = np.mgrid[:n, :n] / (n - 1)

    def add(key, rgb, use=0, a=255):
        p = Picture("X", _rgba(rgb, a), use)
        p.key = key
        out[key] = p
    add(GLASS, np.dstack((22 + 40 * (1 - y), 28 + 48 * (1 - y), 38 + 60 * (1 - y))) * (1 + .5 * (np.abs(x - y * .5 - .3) < .07))[..., None])
    add(DARK, np.zeros((8, 8, 3)) + (20, 20, 22))
    r = np.minimum(np.hypot(x - .32, y - .5), np.hypot(x - .72, y - .5)) * 4.2
    add(HEAD_, np.clip(np.dstack([np.where(r < 1, 150 + 105 * np.cos(np.minimum(r, 1) * 1.6), 70 + 30 * y)] * 3) * (1, 1, 1.05), 0, 255))
    q = np.minimum(np.hypot(x - .3, y - .5), np.hypot(x - .72, y - .5)) * 4.4
    add(TAIL_, np.dstack((np.where(q < 1, 235 - 60 * q, 110), np.where(q < .35, 120, 14 + 0 * q), np.where(q < .35, 90, 16 + 0 * q))))
    im = Image.new("RGB", (64, 32), (225, 225, 215))
    f = ImageFont.truetype(sound.own.FONT, 19)
    ImageDraw.Draw(im).text((5, 4), "SN 26", font=f, fill=(30, 40, 90))
    add(PLATE, np.asarray(im).astype(float))
    t = np.zeros((n, n, 3)) + 26
    t[:, ::8] = 12
    t[::16] = 14
    add(TYRE_, t)
    return out


def _line_picture():
    """gaps of doors and lids: what stays free of paint. Upper half: the side, lower half: from above"""
    im = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
    d, k = ImageDraw.Draw(im), (14, 14, 16, 210)
    d.line([(100, 20), (96, 96), (104, 112), (158, 112), (166, 90), (166, 20)], fill=k, width=1)
    d.line([(20, 86), (236, 84)], fill=(20, 20, 22, 90), width=1)
    d.rectangle((108, 74, 117, 77), fill=(20, 20, 22, 230))
    d.line([(176, 150), (240, 156), (240, 228), (176, 234), (176, 150)], fill=k, width=1)
    d.line([(14, 156), (52, 150), (52, 234), (14, 228)], fill=k, width=1)
    return np.asarray(im)


def _vinyls():
    """drawings of our own, white on nothing; both halves of the skin"""
    out = []

    def new():
        im = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
        return im, ImageDraw.Draw(im)
    w, r = (255, 255, 255, 255), RNG(3)
    im, d = new()                               # two stripes over everything
    for y in (352, 398):
        d.rectangle((0, y, 512, y + 26), fill=w)
    out.append(im)
    im, d = new()                               # a wave along the side
    d.polygon([(0, 150)] + [(x, 150 - 60 * np.sin(x / 512 * np.pi) - 10 * np.sin(x / 40)) for x in range(0, 513, 8)] + [(512, 176), (0, 190)], fill=w)
    d.polygon([(330, 256)] + [(x, 320 + 40 * np.sin(x / 60)) for x in range(330, 513, 6)] + [(512, 256)], fill=w)
    d.polygon([(330, 512)] + [(x, 448 - 40 * np.sin(x / 60)) for x in range(330, 513, 6)] + [(512, 512)], fill=w)
    out.append(im)
    im, d = new()                               # flames
    for y0, y1, n in ((60, 200, 7), (280, 490, 9)):
        for k in range(n):
            y, h, long_ = y0 + (y1 - y0) * k / n, (y1 - y0) / n, r.uniform(120, 330)
            d.polygon([(512, y), (512 - long_ * .5, y + h * .1), (512 - long_, y + h * .55), (512 - long_ * .55, y + h * .6), (512, y + h * .98)], fill=w)
    out.append(im)
    im, d = new()                               # chequers that dissolve
    for i in range(32):
        for j in range(32):
            if (i + j) % 2 and r.random() < 1.15 - i / 26:
                d.rectangle((i * 16, j * 16, i * 16 + 15, j * 16 + 15), fill=w)
    out.append(im)
    im, d = new()                               # slashes
    for k in range(11):
        x = 40 + k * 44
        d.polygon([(x, 0), (x + 24 - k * 2, 0), (x - 60 - k * 2, 256), (x - 84, 256)], fill=w)
        d.polygon([(x, 256), (x + 24 - k * 2, 256), (x - 20, 384), (x + 24 - k * 2, 512), (x, 512), (x - 44, 384)], fill=w)
    out.append(im)
    im, d = new()                               # a circuit board
    for _ in range(46):
        x, y = r.integers(0, 32) * 16, r.integers(2, 32) * 16
        p = [(x, y)]
        for _ in range(5):
            dx, dy = ((1, 0), (1, 1), (1, -1), (0, 1))[r.integers(4)]
            n = r.integers(1, 4) * 16
            p.append((p[-1][0] + dx * n, p[-1][1] + dy * n))
        d.line(p, fill=w, width=5)
        d.ellipse((p[-1][0] - 8, p[-1][1] - 8, p[-1][0] + 8, p[-1][1] + 8), fill=w)
    out.append(im)
    return [np.asarray(i) for i in out]


class _Mesh:
    """corners for a car: place, normal, shade, uv. Written like cars._mesh"""

    def __init__(self):
        self.faces = {}

    def face(self, p, n, uv, pic, shade=200):
        self.faces.setdefault(pic, []).append((np.asarray(p, float), np.asarray(n, float), np.asarray(uv, float), shade))

    def flat(self, p, uv, pic, out, shade=200):
        p = np.asarray(p, float)
        n = np.cross(p[1] - p[0], p[2] - p[0])
        n = n if n @ np.asarray(out, float) > 0 else -n
        self.face(p, [n] * len(p), uv, pic, shade)

    def pack(self, name_of):
        rec, rows, base = [], [], 0
        for pic, faces in self.faces.items():
            r, tris = [], []
            for p, n, uv, shade in faces:
                k = len(r)
                n = n / (np.linalg.norm(n, axis=1, keepdims=True) + 1e-9)
                for a, b, c in zip(p, n, uv):
                    r.append((tuple(np.rint(a * 4096).clip(-32767, 32767)), tuple(np.rint(b * 127)), shade, tuple(np.rint(c * 2048).clip(-32767, 32767))))
                tris += [(k, k + i, k + i + 1) for i in range(1, len(p) - 1)]
            r, back = np.unique(np.array(r, cars.VERT), return_inverse=True)
            rows.append((name_of(pic), np.array(cars.strips(back.reshape(-1)[np.array(tris)] + base), "<u2")))
            rec.append(r)
            base += len(r)
        return b"".join(r.tobytes() for r in rec), base, rows


def _shell(c, step):
    """the body: a net of places along and round it. Returns (z, [rows of (x, y)]) for the right half"""
    L, W, wr, floor = c["long"] / 2, c["wide"] / 2, c["wheel"], .17
    arch = [np.array((-1, -.92, -.72, -.4, 0, .4, .72, .92, 1)) * (wr + .055) + q for q in c["axles"]] if step > 14 else []
    z = np.unique(np.round(np.concatenate([np.linspace(-L, L, step)] + arch), 3))
    wide = W * (1 - .16 * np.clip((np.abs(z) - L + .75) / .75, 0, 1) ** 2.2)
    belt, roof = _curve(z, c["belt"]), np.maximum(_curve(z, c["roof"]), _curve(z, c["belt"]) + .012)
    inside = (z > c["cabin"][0]) & (z < c["cabin"][1])
    roof = np.where(inside, roof, belt + .035 * np.cos(z / L * 1.4))
    low = np.full(len(z), floor) + .10 * np.clip((np.abs(z) - L + .35) / .35, 0, 1)
    for q in c["axles"]:                        # the arches
        low = np.maximum(low, np.where(np.abs(z - q) <= wr + .056, wr + np.sqrt(np.maximum((wr + .055) ** 2 - (z - q) ** 2, 0)), 0))
    slim = np.where(inside, W * (1 - (1 - c["slim"]) * np.clip((roof - belt) / .34, 0, 1)), wide * .74)
    mid = np.maximum(low + .02, .30 + .22 * belt)
    rows = np.array([[(wide[i] * .965, low[i]), (wide[i], mid[i]), (wide[i] * .985, max(belt[i] - .07, mid[i] + .01)), (wide[i] * .90, belt[i]), (slim[i], max(roof[i] - .035, belt[i] + .006)), (slim[i] * .55, roof[i]), (0, roof[i] + .008)] for i in range(len(z))])
    return z, rows, belt, roof, inside


def _body(c, step) -> _Mesh:
    m = _Mesh()
    z, r, belt, roof, inside = _shell(c, step)
    n, k = r.shape[:2]
    P = np.dstack((r[:, :, 0], r[:, :, 1], np.repeat(z[:, None], k, 1)))
    dz, dk = np.gradient(P, axis=0), np.gradient(P, axis=1)
    N = np.cross(dk, dz)
    N[(N * (P - (0, .5, 0))).sum(2) < 0] *= -1
    L = c["long"] / 2
    tall = roof - belt
    for i in range(n - 1):
        for j in range(k - 1):
            glass = j == 3 and inside[i] and inside[i + 1] and min(tall[i], tall[i + 1]) > .16 and z[i] > c.get("blind", -9)
            glass |= j > 3 and (inside[i] or inside[i + 1]) and abs(roof[i + 1] - roof[i]) > .24 * (z[i + 1] - z[i]) and z[i] > c.get("blind", -9)
            q = [(i, j), (i, j + 1), (i + 1, j + 1), (i + 1, j)]
            p, nn = np.array([P[a] for a in q]), np.array([N[a] for a in q])
            top = j >= 3
            uv = np.stack((.5 + p[:, 2] / L * .48, .75 + p[:, 0] / c["wide"] * .46 if top else .5 - (p[:, 1] - .1) * .42), 1)
            for s in (1, -1):
                g = p * (s, 1, 1)
                u = uv if not (top and s < 0) else np.stack((uv[:, 0], 1.5 - uv[:, 1]), 1)
                m.face(g, nn * (s, 1, 1), u if not glass else np.stack((g[:, 2] * .5, 1.35 - g[:, 1]), 1), GLASS if glass else SKINP)
    for i, s in ((0, -1), (n - 1, 1)):          # both ends
        half = P[i]
        for j in range(k - 1):
            a, b = half[j], half[j + 1]
            q = [a, b, b * (-1, 1, 1), a * (-1, 1, 1)]
            m.flat(q, [(.5 + s * .47, .5 - (v[1] - .1) * .42) for v in q], SKINP, (0, 0, s))
    for q in c["axles"]:                        # dark behind the wheels
        for s in (1, -1):
            x, w = c["wide"] / 2 * .62 * s, c["wheel"] + .06
            m.flat([(x, .1, q - w), (x, c["wheel"] * 2 + .1, q - w), (x, c["wheel"] * 2 + .1, q + w), (x, .1, q + w)], [(0, 0)] * 4, DARK, (s, 0, 0), 60)
            for d in (-1, 1):
                m.flat([(x, .1, q + w * d), (x, .62, q + w * d), (c["wide"] / 2 * .95 * s, .62, q + w * d), (c["wide"] / 2 * .95 * s, .1, q + w * d)], [(0, 0)] * 4, DARK, (0, 0, -d), 60)
    w = c["wide"] / 2 * .88
    m.flat([(-w, .24, -L + .4), (-w, .24, L - .4), (w, .24, L - .4), (w, .24, -L + .4)], [(0, 0)] * 4, DARK, (0, -1, 0), 90)
    return m


def _at_end(c, f, y, s):
    """the place on the front (s 1) or rear (-1), f: how far out, y: how high"""
    z, r, *_ = _shell(c, 12)
    row = r[-1 if s > 0 else 0]
    x = np.interp(y, row[:4, 1], row[:4, 0]) * f
    return np.array((x, y, s * (c["long"] / 2 + .012)))


def _plates(c, lod):
    """(front, rear, head, tail) that lie on the ends of the body"""
    out, L = [_Mesh() for _ in range(4)], c["long"] / 2
    zf, zr = c["belt"][-1][1], c["belt"][0][1]
    E = lambda f, y, s: _at_end(c, f, y, s)
    a, b = zf - .16, zf - .03
    for s in (1, -1):
        out[2].flat([E(.50 * s, a, 1), E(.50 * s, b, 1), E(.97 * s, b - .02, 1), E(.97 * s, a + .02, 1)], [(1, 1), (1, 0), (0, 0), (0, 1)], HEAD_, (0, 0, 1), 255)
        out[3].flat([E(.48 * s, zr - .20, -1), E(.48 * s, zr - .06, -1), E(.98 * s, zr - .07, -1), E(.98 * s, zr - .19, -1)], [(1, 1), (1, 0), (0, 0), (0, 1)], TAIL_, (0, 0, -1), 255)
    out[0].flat([E(-.62, .24, 1), E(-.55, .38, 1), E(.55, .38, 1), E(.62, .24, 1)], [(0, 0)] * 4, DARK, (0, 0, 1), 130)
    out[1].flat([(-.27, .46, -L - .02), (-.27, .59, -L - .02), (.27, .59, -L - .02), (.27, .46, -L - .02)], [(0, 1), (0, 0), (1, 0), (1, 1)], PLATE, (0, 0, -1), 255)
    out[1].flat([E(-.6, .28, -1), E(-.55, .36, -1), E(.55, .36, -1), E(.6, .28, -1)], [(0, 0)] * 4, DARK, (0, 0, -1), 130)
    return out


def _block(m, lo, hi, pic=SKINP, shade=225):
    """a box from lo to hi"""
    (x0, y0, z0), (x1, y1, z1) = lo, hi
    for q, n in ((((x0, y1, z0), (x0, y1, z1), (x1, y1, z1), (x1, y1, z0)), (0, 1, 0)), (((x0, y0, z0), (x0, y0, z1), (x1, y0, z1), (x1, y0, z0)), (0, -1, 0)), (((x0, y0, z1), (x0, y1, z1), (x1, y1, z1), (x1, y0, z1)), (0, 0, 1)),
                 (((x0, y0, z0), (x0, y1, z0), (x1, y1, z0), (x1, y0, z0)), (0, 0, -1)), (((x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)), (1, 0, 0)), (((x0, y0, z0), (x0, y1, z0), (x0, y1, z1), (x0, y0, z1)), (-1, 0, 0))):
        m.flat(q, [(.5 + p[2] * .2, .95 + p[0] * .02) for p in q], pic, n, shade)


def _extras(c):
    """(part, kit, mesh) of what can be bolted on"""
    out, L, W = [], c["long"] / 2, c["wide"] / 2
    zr = c["belt"][0][1]
    for kit, (reach, high) in enumerate(((.05, .20), (.09, .25), (.13, .22)), 1):
        f, r, s = _Mesh(), _Mesh(), _Mesh()
        _block(f, (-W * .84, .09, L - .16), (W * .84, .09 + high * .45, L + reach))
        _block(f, (-W * .52, .20, L - .02), (W * .52, .20 + high * .8, L + reach * .5), DARK, 120)
        _block(r, (-W * .84, .13, -L - reach * .7), (W * .84, .13 + high * .7, -L + .16))
        for x in ((-.5, .5) if kit != 2 else (.5,)):
            _block(r, (x * W - .07, .17, -L - reach - .05), (x * W + .07, .27, -L), DARK, 255)
        z0, z1 = c["axles"][0] + c["wheel"] + .08, c["axles"][1] - c["wheel"] - .08
        for d in (1, -1):
            x = sorted((d * (W - .06), d * (W + .02 + reach * .4)))
            _block(s, (x[0], .10, z0), (x[1], .10 + high * .7, z1))
        out += [(cars.FRONT, kit, f), (cars.REAR, kit, r), (cars.SKIRT, kit, s)]
    for kit, (y, deep, wide, legs) in enumerate(((.10, .14, .80, 1), (.26, .20, .92, 1), (.36, .30, 1.0, 1)), 1):
        m = _Mesh()
        z = -L + .10
        _block(m, (-W * wide, zr + y, z), (W * wide, zr + y + .03, z + deep))
        for x in (-W * .6, W * .6):
            _block(m, (x - .02, zr - .04, z + .02), (x + .02, zr + y, z + deep - .02), DARK)
        if kit > 1:
            for x in (-W * wide, W * wide):
                _block(m, (x - .015, zr + y - .06, z - .02), (x + .015, zr + y + .10, z + deep + .02))
        out.append((cars.SPOILER, kit, m))
    z0 = c["axles"][1]
    h = float(_curve(np.array([z0]), c["belt"])[0]) + .035
    for kit in (1, 2):
        m = _Mesh()
        if kit == 1:
            _block(m, (-.26, h - .03, z0 - .35), (.26, h + .075, z0 + .05))
            m.flat([(-.22, h, z0 + .055), (-.22, h + .06, z0 + .055), (.22, h + .06, z0 + .055), (.22, h, z0 + .055)], [(0, 0)] * 4, DARK, (0, 0, 1))
        else:
            for x in (-.38, .38):
                _block(m, (x - .12, h - .03, z0 - .30), (x + .12, h + .028, z0 + .12), DARK, 200)
        out.append((cars.HOOD, kit, m))
    return out


def _wheel(r, w, spokes, twist, lod, deep=.35):
    """outside at x 0, inside at -w"""
    m, n = _Mesh(), (20, 14, 9)[lod]
    a = np.linspace(0, 2 * np.pi, n + 1)
    ring = lambda q, x: np.stack((np.full(n + 1, x), np.cos(a) * q, np.sin(a) * q), 1)
    o, i, e, rim = ring(r, -.015), ring(r, -w + .015), ring(r * .985, 0), ring(r * .74, -.004)
    for k in range(n):
        up = [(0, np.cos(t), np.sin(t)) for t in (a[k], a[k + 1])]
        m.face([o[k], i[k], i[k + 1], o[k + 1]], [up[0], up[0], up[1], up[1]], [(0, k * .6), (1, k * .6), (1, k * .6 + .6), (0, k * .6 + .6)], TYRE_, 200)
        m.face([e[k], o[k], o[k + 1], e[k + 1]], [(1, 0, 0)] * 4, [(0, 0)] * 4, DARK, 200)
        m.face([e[k], rim[k], rim[k + 1], e[k + 1]], [(1, 0, 0)] * 4, [(0, 0)] * 4, DARK, 235)
        q = ring(r * .74, -w * deep)
        if lod < 2:
            m.face([rim[k], q[k], q[k + 1], rim[k + 1]], [-np.array(up[0]) + (.4, 0, 0)] * 2 + [-np.array(up[1]) + (.4, 0, 0)] * 2, [(.2, .2)] * 4, RIM_, 210)
        m.face([q[k], (-w * deep, 0, 0), q[k + 1]], [(1, 0, 0)] * 3, [(0, 0)] * 3, DARK, 70)
    for k in range(spokes):
        t, u = 2 * np.pi * k / spokes, 2 * np.pi * k / spokes + twist
        d, s = np.array((0, np.cos(u), np.sin(u))), np.array((0, -np.sin(t), np.cos(t)))
        b = .30 * r / max(spokes / 5, 1) ** .8
        p = [np.array((-.035, 0, 0)) - s * b * .5, np.array((-.012, 0, 0)) + d * r * .75 - s * b * .32, np.array((-.012, 0, 0)) + d * r * .75 + s * b * .32, np.array((-.035, 0, 0)) + s * b * .5]
        m.face(p, [(1, 0, 0) - s * .5, (1, 0, 0) - s * .5, (1, 0, 0) + s * .5, (1, 0, 0) + s * .5], [(.1, .2), (.1, .9), (.9, .9), (.9, .2)], RIM_, 255)
    return m


RIMS = ((5, 0, (205, 208, 214)), (10, 0, (180, 184, 192)), (6, .25, (212, 176, 90)), (7, 0, (62, 64, 70)), (3, .2, (220, 222, 228)), (12, .18, (230, 230, 234)), (5, -.5, (170, 60, 50)), (8, 0, (120, 170, 200)))


def _rim_picture(c):
    y, x = np.mgrid[:32, :32] / 31
    p = Picture("RIM", _rgba(np.array(c) * (.62 + .5 * np.abs(np.sin(x * np.pi)) * (.6 + .4 * y))[..., None]))
    p.key = RIM_
    return p


def rims():
    import struct
    files = []
    for spokes, twist, c in RIMS:
        known = {**_car_pictures(), RIM_: _rim_picture(c)}
        pool = cars.Pool(known)
        meshes = [(cars.WHEEL, 0, lod, *_wheel(.315, .19, spokes, twist, lod).pack(pool.number)) for lod in range(3)]
        files.append(cars._write(b"SNC1", f"rim {len(files)}", b"\0" * 32, meshes, pool, 0, 0))
    head, at = b"SNW1" + struct.pack("<I", len(files)), 2048
    for f in files:
        head += struct.pack("<2I", at, len(f))
        at += len(f) + -len(f) % 2048
    return head.ljust(2048, b"\0") + b"".join(f + bytes(-len(f) % 2048) for f in files), len(files)


class Numbers(cars.Numbers):
    def __init__(self, c, mass=1.5, final=3.6, rear=1, gears=(3.4, 2.0, 1.4, 1.05, .82), idle=800, red=6200, most=6800, torque=(.16, .2, .22, .24, .24, .235, .22, .2, .17)):
        self.mass, self.length, self.width, self.high = mass, c["long"], c["wide"], max(y for _, y in c["roof"])
        x = c["wide"] / 2 - .125
        self.wheels = [(s * x, c["wheel"], z, c["wheel"], .22) for z in reversed(c["axles"]) for s in (-1, 1)]
        self.final, self.rear, self.reverse, self.gears = final, rear, 3.2, list(gears)
        self.idle, self.red, self.most, self.torque = idle, red, most, list(torque)
        self.more = [[t * f for t in torque] for f in (.09, .19, .31)]


def _lights(c):
    a, b = _at_end(c, .74, c["belt"][-1][1] - .09, 1), _at_end(c, .74, c["belt"][0][1] - .13, -1)
    return np.array((a, b), "<f4").tobytes()


def _axles(c):
    L = c["long"] / 2
    f = L - c["front"] + .06
    return (f - c["base"], f)


def car(c) -> bytes:
    c = {**c, "axles": _axles(c)}
    pool = cars.Pool(_car_pictures())
    name = lambda k: cars.SKIN if k == SKINP else pool.number(k)
    meshes = [(cars.BODY, 0, lod, *_body(c, step).pack(name)) for lod, step in enumerate((30, 20, 13, 9))]
    for lod in range(3):
        for part, m in zip((cars.FRONT, cars.REAR, cars.HEAD, cars.TAIL), _plates(c, lod)):
            meshes.append((part, 0, lod, *m.pack(name)))
    base = {p: m for p, m in zip((cars.FRONT, cars.REAR), _plates(c, 0))}
    for part, kit, m in _extras(c):
        if part in base:
            for k, f in base[part].faces.items():
                m.faces.setdefault(k, []).extend(f)
        d = m.pack(name)
        meshes += [(part, kit, lod, *d) for lod in range(3)]
    meshes.sort(key=lambda m: m[:3])
    line = _line_picture()
    first = pool.add(2, cars.paint_picture(line), pictures.PLAIN, 256)
    for v in _vinyls():
        pool.add(2, cars.paint_picture(line, v), pictures.PLAIN, 256)
    return cars._write(b"SNC1", c["name"], Numbers(c, **c["num"]).pack(), meshes, pool, first, len(pool.jobs) - first, _lights(c))


def civil(c) -> bytes:
    c = {**c, "axles": _axles(c)}
    pool = cars.Pool({**_car_pictures(), RIM_: _rim_picture((120, 122, 126))})
    name = lambda k: cars.SKIN if k == SKINP else pool.number(k)
    meshes = []
    for lod, step in enumerate((20, 13, 9)):
        m = _body(c, step)
        for q in _plates(c, lod):
            for k, f in q.faces.items():
                m.faces.setdefault(k, []).extend(f)
        if c.get("taxi"):
            _block(m, (-.22, 1.44, -.35), (.22, 1.58, -.15), PLATE, 255)
        meshes += [(cars.BODY, 0, lod, *m.pack(name)), (cars.WHEEL, 0, lod, *_wheel(c["wheel"], .19, 7, 0, max(lod, 1)).pack(name))]
    line = _line_picture().astype(float)
    first = None
    for p in c["paints"]:
        a = line[:, :, 3:] / 255
        k = pool.add(2, _rgba(np.array(p, float) * (1 - a) + 18 * a), pictures.PLAIN, 64)
        first = k if first is None else first
    return cars._write(b"SNC1", c["name"], Numbers(c, mass=2.1 if c["name"] == "Van" else 1.5).pack(), meshes, pool, first, len(c["paints"]), _lights(c))


def _one(job):
    kind, i = job
    return car(CARS[i]) if kind == "car" else civil(CIVIL[i]) if kind == "civil" else rims()


def take(say=print, step=lambda part: None) -> dict:
    from . import make
    out = {"towns": [], "cars": [], "civil": [], "files": {}, "songs": [], "rims": 0}
    jobs = [("car", i) for i in range(len(CARS))] + [("civil", i) for i in range(len(CIVIL))] + [("rims", 0)]
    for (kind, i), b in zip(jobs, town.spread(_one, jobs, sound._nothing, None)):
        if kind == "rims":
            out["files"]["WHEELS.BIN"], out["rims"] = b
            continue
        many = out["cars" if kind == "car" else "civil"]
        file = f"{'CAR' if kind == 'car' else 'CIV'}{i:02d}.BIN"
        out["files"][file] = b
        many.append(make.car_entry((CARS if kind == "car" else CIVIL)[i]["name"], file, b))
    for i, (name, seed, corners, closed, theme) in enumerate(CITIES):
        say(f"city: {name}")
        step(.4 + .3 * i)
        c = City(seed, corners, closed, theme)
        t = town.lap_of(c, 1, say=say)
        b = pack.pack_town(t, name, make.lamps(c, t), c.sky)
        out["files"][f"TRACK{i:02d}.BIN"] = b
        out["towns"].append(make.town_entry(name, f"TRACK{i:02d}.BIN", b))
    return out
