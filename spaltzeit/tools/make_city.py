#!/usr/bin/env python3
"""Karte und Bauten von Kapitel 4: Camelot.

    python3 tools/make_city.py romdisk

Straßen, Plätze und Orte stehen in src/city.h und werden von dort gelesen. Die
Häuser wachsen entlang der Straßen, danach füllt ein zweiter Lauf die Lücken.
Schreibt city.bin (Gelände), city.dat (Hindernisse, Wegenetz, Fackeln, Netze)
und die Texturen house.tex, rubble.tex, stone4.tex und cobble.tex.

city.dat, alles je 4 Byte, wo nichts anderes steht:
    "SPC1", Kästen, Flächen, Listenlänge, Fackeln, Bauten, Verdecker, Zellen je Seite
    Kästen (x, y, cos, sin, a, b, h, oben), Flächen (x, y, cos, sin, a, b, z0, z1)
    je Kachel Anfang in der Liste (u16), Liste (u16), begehbar (u8), Fackelschein (u8)
    Fackeln (x, y, z, Größe), Bauten (Kasten lo, hi, Ort nah, Ort fern, Verdecker von, Zahl)
    Verdecker (x, y, cos, sin, a, b, z), Netze
Netz: Teile; je Teil Textur, Punkte, Gruppen; Punkte (x, y, z, u, v, Farbe),
Gruppen (Normale, Abstand, Wörter) mit Dreiecksstreifen. Das Alpha der Farbe ist
der Fackelschein an diesem Punkt.
"""
import math
import re
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

import make_assets as A
from make_assets import art, noise, path_distance, smooth

A.PREVIEW = A.OUT.parent / "preview"
A.N, A.CELL = 192, 1.5
N, CELL, SIZE = 192, 1.5, 288.0
rng = np.random.default_rng(1066)
text = (Path(__file__).resolve().parents[1] / "src" / "city.h").read_text()
number = lambda v: float(v.strip().rstrip("f"))


def rows(name):
    body = re.search(rf"\b{name}\[\] = \{{(.*?)\}};", text, re.S)[1]
    return [[number(v) for v in r.split(",") if v.strip()] for r in re.findall(r"\{([^{}]+)\}", body)]


def spot(n):
    return [number(v) for v in re.search(rf"\b{n}\{{([-\d., f]+)\}}", text)[1].split(",")]


def value(n):
    return number(re.search(rf"\b{n} = ([\d.]+f?)", text)[1])


WALL, STAIR, SITES, SQUARES = rows("WALL"), rows("STAIR"), rows("SITES"), rows("SQUARES")
STREETS, line = [], []
for q in rows("STREETS"):
    if q[2] == 0:
        STREETS.append(line)
        line = []
    else:
        line.append(q)
GATE, KEEP_GATE, HALL, HALL_SIZE, CHURCH, CHURCH_SIZE, SMITHY, TOWER, RIFT, TABLE = (spot(n) for n in ("GATE", "KEEP_GATE", "HALL", "HALL_SIZE", "CHURCH", "CHURCH_SIZE", "SMITHY", "TOWER", "RIFT", "TABLE"))
WALK, THICK, DROP = value("WALK"), value("THICK"), value("DROP")
STONE, RUBBLE, HOUSE = 14, 17, 18                            # Nummern in MESH_MAT
MOON = np.array([-.45, -.55, .70])


# ---------------------------------------------------------------- Texturen
#
# house: 1024er Blatt. Waagerechte Bänder laufen in u um, Einzelfelder liegen unten.

BANDS = {"timber": (0, 256), "slate": (256, 448), "snowy": (448, 640), "plank": (640, 768)}
CELLS = {"lit": (0, 768, 128, 256), "dark": (128, 768, 128, 256), "gothic": (256, 768, 128, 256), "door": (384, 768, 192, 256),
         "table": (576, 768, 192, 192), "snow": (576, 960, 64, 64), "beam": (640, 960, 64, 64), "red": (704, 960, 64, 64), "violet": (768, 768, 128, 256), "glass": (896, 768, 128, 256)}


def band(name, u, t):
    a, b = BANDS[name]
    return u, (a + 2 + (b - a - 4) * t) / 1024


def cell(name, u, t):
    x, y, w, h = CELLS[name]
    return (x + 2 + (w - 4) * u) / 1024, (y + 2 + (h - 4) * t) / 1024


def photo(name, gain, tint, soft=1.0):
    a = np.asarray(art(name).convert("RGB")).astype(float) / 255
    k = a.mean(2, keepdims=True)
    a = (a * .55 + k * .45) / a.mean()
    a = 1 + (a - 1) * soft
    return np.clip(a * gain * np.array(tint), 0, 1)


def textures():
    n = 512
    A.texture("stone4", A.rgb(photo("ashlar", .50, (1.0, .98, .97), 1.25)), 0, vq=True)
    A.texture("rubble", A.rgb(photo("rubble", .50, (1.02, .98, .94), 1.05)), 0, vq=True)
    cob = photo("cobble", .46, (1.0, .98, .98), 1.2)
    frost = smooth(.52, .72, noise(n, 6, 611, 5))[..., None] * .45
    A.texture("cobble", A.rgb(cob * (1 - frost) + np.array((.74, .78, .84)) * frost), 0, vq=True)
    S = 1024
    big = np.zeros((S, S, 3))
    tile = lambda a, w, h: np.tile(a, (-(-h // a.shape[0]), -(-w // a.shape[1]), 1))[:h, :w]
    y, x = np.mgrid[0:256, 0:S]
    # Fachwerk: Putz, darauf Balken mit Maserung und Schattenkante
    plaster = tile(photo("plaster", .66, (1.05, .98, .86), .9), S, 256)
    stain = noise(S, 8, 612, 5)[:256] * .5 + noise(S, 32, 613, 3)[:256] * .3
    plaster = plaster * (.72 + .5 * stain)[..., None] * (1 - .22 * smooth(150, 250, y)[..., None])
    wood = np.rot90(photo("planks", .27, (1.12, .92, .74), 1.3))
    beams, edge = Image.new("L", (S, 256)), Image.new("L", (S, 256))
    d, e = ImageDraw.Draw(beams), ImageDraw.Draw(edge)

    def beam(ax, ay, bx, by, w):
        for o in (-S, 0, S):
            e.line([(ax + o + 4, ay + 5), (bx + o + 4, by + 5)], fill=255, width=w + 4)
            d.line([(ax + o, ay), (bx + o, by)], fill=255, width=w)
    beam(0, 10, S, 10, 24)
    beam(0, 246, S, 246, 24)
    beam(0, 150, S, 150, 13)
    posts = [int(k * S / 14 + rng.integers(-7, 7)) for k in range(14)]
    for k, p in enumerate(posts):
        q = posts[(k + 1) % 14] + (S if k == 13 else 0)
        beam(p, 0, p, 256, int(rng.integers(14, 19)))
        form = (k * 5) % 7
        if form in (0, 3):
            beam(p, 246, q, 150, 12)
            beam(p, 150, q, 246, 12)
        elif form == 1:
            beam(p, 246, q, 20, 14)
        elif form == 5:
            beam(p, 20, q, 246, 14)
        elif form == 4:
            beam(p, 150, (p + q) // 2, 246, 11)
            beam(q, 150, (p + q) // 2, 246, 11)
    m = np.asarray(beams.filter(ImageFilter.GaussianBlur(.7))).astype(float)[..., None] / 255
    s = np.asarray(edge.filter(ImageFilter.GaussianBlur(3))).astype(float)[..., None] / 255
    big[0:256] = plaster * (1 - .45 * s) * (1 - m) + tile(wood, S, 256) * (.85 + .5 * noise(S, 64, 614, 2)[:256, :, None]) * m
    # Dach: Schiefer, mit Schnee in den Lagen; das zweite Band liegt fast ganz unter Schnee
    slate = tile(photo("slates", .34, (.95, .98, 1.08), 1.5)[40:], S, 192)
    y, x = np.mgrid[0:192, 0:S]
    white = np.array((.80, .85, .93)) * (.9 + .16 * noise(S, 20, 615, 5)[:192])[..., None]
    n1 = noise(S, 10, 616, 5)[:192]
    for row, lo in ((256, .60), (448, .34)):
        lay = np.maximum(smooth(lo, lo + .10, n1 + .045 * np.sin(y * 2 * math.pi / 19)), smooth(6, 0, y) * .8)
        rim = np.clip(np.roll(lay, 3, 0) - lay, 0, 1)
        big[row:row + 192] = slate * (1 - .5 * rim[..., None]) * (1 - lay[..., None]) + white * lay[..., None]
    big[640:768] = tile(photo("oak", .36, (1.1, .93, .76), 1.2)[:, :, :], S, 256)[64:192]

    def put(name, img):
        x, y, w, h = CELLS[name]
        big[y:y + h, x:x + w] = np.clip(img[:h, :w], 0, 1)

    def frame(w, h, wood_, t):
        yy, xx = np.mgrid[0:h, 0:w]
        return (np.minimum(np.minimum(xx, w - 1 - xx), np.minimum(yy, h - 1 - yy)) < t)[..., None]
    grain = tile(wood, 256, 256)
    y, x = np.mgrid[0:256, 0:128]

    def window(inside, lead, arch):
        lattice = np.maximum(np.abs((x + y * .75) % 26 - 13), np.abs((x - y * .75) % 26 - 13))
        bars = smooth(2.4, .9, 13 - lattice)[..., None]
        a = inside * (1 - .85 * bars)
        if arch:                                           # Spitzbogen mit steinernem Gewände
            r = 118.
            in_ = np.where(y < 104, np.maximum(np.hypot(x - 4, y - 104), np.hypot(x - 123, y - 104)) < r * .92, np.abs(x - 63.5) < 50)
            ring = np.where(y < 104, np.maximum(np.hypot(x - 4, y - 104), np.hypot(x - 123, y - 104)) < r * 1.03, np.abs(x - 63.5) < 61)
            tone = tile(photo("ashlar", .52, (1, .98, .96), 1.1), 128, 256)
            mull = (np.abs(x - 63.5) < 5)[..., None]
            a = np.where(in_[..., None], np.where(mull, tone * .8, a), np.where(ring[..., None], tone * 1.05, tone * .72))
        else:
            a = np.where((np.abs(x - 63.5) < 5)[..., None] | (np.abs(y - 100) < 5)[..., None], grain[:, :128] * .9, a)
            a = np.where(frame(128, 256, None, 11), grain[:, :128] * 1.1, a)
        return a
    warm = np.dstack([np.ones((256, 128)), .70 - .10 * y / 256, .30 - .10 * y / 256]) * (.62 + .5 * noise(256, 4, 617, 3)[:, :128])[..., None] * (1 - .25 * smooth(70, 0, np.abs(x - 40) + 8 * noise(256, 8, 618)[:, :128]))[..., None]
    cold = np.dstack([.10 + 0 * x, .13 + 0 * x, .18 + 0 * x]) * (.7 + .9 * noise(256, 5, 619, 4)[:, :128])[..., None]
    put("lit", window(warm, True, False))
    put("dark", window(cold, True, False))
    put("gothic", window(warm * np.array((1, .95, .9)), True, True))
    tint = np.array([(1, .35, .2), (.3, .5, 1), (1, .8, .3), (.35, .8, .45)])[((x // 24 + y // 30) % 4).astype(int)]
    put("glass", window(np.clip(warm.mean(2, keepdims=True) * 1.5 * tint, 0, 1), True, True))
    put("violet", window(np.dstack([.62 + 0 * x, .30 + 0 * x, 1.0 + 0 * x]) * (.6 + .6 * noise(256, 4, 620, 3)[:, :128])[..., None], True, True))
    y, x = np.mgrid[0:256, 0:192]                          # Tür: Rundbogen aus Stein, Eichenbohlen, Bänder
    oak = tile(photo("oak", .38, (1.15, .9, .68), 1.2), 192, 256)
    inner = np.where(y < 96, np.hypot(x - 95.5, y - 96) < 74, np.abs(x - 95.5) < 74)
    ang = np.where(y < 96, np.arctan2(y - 96, x - 95.5) * 6, y / 24.)
    stone = np.array((.50, .49, .48)) * (.78 + .34 * ((np.floor(ang) * 7919) % 13 / 13))[..., None] * (1 - .5 * smooth(.42, .5, np.abs(ang % 1 - .5)))[..., None] * (.8 + .4 * noise(256, 24, 621, 3)[:, :192])[..., None]
    out = np.where(y < 96, np.hypot(x - 95.5, y - 96) < 95, True)
    iron = (np.abs(y - 90) < 7) | (np.abs(y - 200) < 7) | (np.hypot(x - 140, y - 150) < 8)
    a = np.where(inner[..., None], np.where(iron[..., None], np.array((.10, .10, .11)), oak), stone)
    put("door", np.where(out[..., None], a, stone * .6))
    y, x = np.mgrid[0:192, 0:192]                          # Tafelrunde: Holzring, Felder, goldene Inschrift
    r, w = np.hypot(x - 95.5, y - 95.5) / 95.5, np.arctan2(y - 95.5, x - 95.5) / (2 * math.pi) * 12
    top = tile(photo("planks", .42, (1.2, .86, .60), 1.2), 192, 192)
    wedge = np.where((np.floor(w) % 2 == 0)[..., None], np.array((.42, .46, .38)), np.array((.62, .55, .42)))
    a = np.where(((r > .30) & (r < .74))[..., None], top * .35 + wedge * .55, top)
    a = np.where(((np.abs(r - .30) < .018) | (np.abs(r - .74) < .018) | (np.abs(r - .95) < .02))[..., None], np.array((.66, .50, .20)), a)
    rune = (np.abs(r - .85) < .05) & (np.random.default_rng(5).random((8, 96))[(np.clip((r - .8) * 80, 0, 7)).astype(int), ((w * 8) % 96).astype(int)] > .5)
    put("table", np.where(rune[..., None], np.array((.70, .55, .25)), a))
    put("snow", np.array((.84, .89, .96)) * (.92 + .12 * noise(64, 6, 622, 3))[..., None])
    put("beam", grain[:64, :64] * 1.15)
    put("red", np.array((.46, .07, .06)) * (.7 + .5 * noise(64, 16, 623, 3))[..., None])
    A.texture("house", A.rgb(big), 0, vq=True)


# ------------------------------------------------------------------ Netze

class Build:
    """Sammelt Flächen je Textur; jede kennt ihre Normale, fürs Licht und zum Weglassen."""

    def __init__(self):
        self.part = {}

    def grid(self, tex, o, du, dv, nu, nv, uv, normal=None, shade=None, both=False, glow=None):
        """Fläche ab o, aufgespannt von du und dv, nu x nv Felder. uv(s, t) mit s, t in 0..1."""
        o, du, dv = (np.array(q, float) for q in (o, du, dv))
        n = np.cross(du, dv) if normal is None else np.array(normal, float)
        n = n / (np.linalg.norm(n) + 1e-9)
        v, f = self.part.setdefault(tex, ([], []))
        base = len(v)
        for j in range(nv + 1):
            for i in range(nu + 1):
                s, t = i / nu, j / nv
                p = o + du * s + dv * t
                v.append((p, uv(s, t), n, 1.0 if shade is None else shade(s, t), glow))
        g = []
        for j in range(nv):
            a, b = base + j * (nu + 1), base + (j + 1) * (nu + 1)
            g.append([k for i in range(nu + 1) for k in (b + i, a + i)])
        f.append((np.zeros(3) if both else n, -1.0 if both else float(n @ o), g))

    def quad(self, tex, p, uv, normal=None, shade=1.0, both=False, glow=None):
        p = [np.array(q, float) for q in p]
        n = np.cross(p[1] - p[0], p[3] - p[0]) if normal is None else np.array(normal, float)
        n = n / (np.linalg.norm(n) + 1e-9)
        v, f = self.part.setdefault(tex, ([], []))
        b = len(v)
        k = shade if isinstance(shade, (list, tuple)) else [shade] * len(p)
        v += [(q, t, n, s, glow) for q, t, s in zip(p, uv, k)]
        f.append((np.zeros(3) if both else n, -1.0 if both else float(n @ p[0]) - .02, [[b + 3, b, b + 2, b + 1]] if len(p) == 4 else [[b, b + 1, b + 2]]))

    def box(self, tex, c, ax, ay, az, uv, faces="xXyYZ", shade=1.0):
        """Kasten um c mit halben Achsen; uv(s, t) je Seite. Kleinbuchstabe: Seite nach vorn."""
        c, ax, ay, az = (np.array(q, float) for q in (c, ax, ay, az))
        sq = [uv(0, 1), uv(1, 1), uv(1, 0), uv(0, 0)]
        for f in faces:
            a, b, n = {"x": (ay, az, ax), "X": (-ay, az, -ax), "y": (-ax, az, ay), "Y": (ax, az, -ay), "Z": (ax, ay, az), "z": (-ax, ay, -az)}[f]
            self.quad(tex, [c + n - a - b, c + n + a - b, c + n + a + b, c + n - a + b], sq, n, shade)


class Lot:
    def __init__(self):
        self.near, self.far, self.covers = Build(), Build(), []


LOTS, BLOCKS, DECKS, LAMPS, SHADES = [], [], [], [], []      # SHADES: was Fackellicht aufhält


def block(x, y, yaw, a, b, h=30., top=1e9):
    BLOCKS.append((x, y, math.cos(yaw), math.sin(yaw), a, b, h, top))


def lamp(x, y, z, size=1.0):
    LAMPS.append((x, y, z, size))


# ----------------------------------------------------------------- Gelände

def terrain():
    ax = np.arange(N + 1) * CELL
    X, Y = np.meshgrid(ax, ax)
    f = lambda period, seed, o=4: noise(256, period, seed, o)[:N + 1, :N + 1]
    n1, n2, n3 = f(6, 401), f(16, 402), f(40, 403, 2)
    H = 2 + 9 * np.clip((Y - 112) / (203 - 112), 0, 1)     # die Stadt steigt zur Burg an
    out = np.maximum(np.maximum(72 - X, X - 216), Y - 252)
    H -= smooth(2, 14, out) * smooth(120, 170, Y) * 5      # draußen fällt der Hügel ab
    H += smooth(24, 60, np.maximum(np.maximum(60 - X, X - 228), 0)) * (n1 * 9)
    H += smooth(16, 2, Y) * n1 * 7
    field = smooth(96, 88, Y) * smooth(4, 9, np.abs(X - 144))
    H += field * (n2 - .5) * 1.3
    ditch = smooth(4.5, 1.5, np.abs(Y - 89.5)) * smooth(4.5, 7, np.abs(X - 144)) * smooth(12, 4, np.maximum(80 - X, X - 208))
    H -= ditch * 1.4
    return X, Y, H, n1, n2, n3


def ground_at(x, y):
    fx, fy = np.clip(np.asarray(x) / CELL, 0, N - .001), np.clip(np.asarray(y) / CELL, 0, N - .001)
    i, j = fx.astype(int), fy.astype(int)
    u, v = fx - i, fy - j
    a, b, c, d = Z[j, i], Z[j, i + 1], Z[j + 1, i], Z[j + 1, i + 1]
    return np.where(v > u, a + (c - a) * v + (d - c) * u, a + (b - a) * u + (d - b) * v)


# ------------------------------------------------------------------ Häuser

def corners(r, grow=0.0):
    x, y, yaw, a, b = r[:5]
    c, s = math.cos(yaw), math.sin(yaw)
    return np.array([(x + c * u * (a + grow) - s * v * (b + grow), y + s * u * (a + grow) + c * v * (b + grow)) for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1))])


def overlap(p, q):
    for r in (p, q):
        for k in range(2):
            e = r[k + 1] - r[k]
            n = np.array([-e[1], e[0]]) / math.hypot(*e)
            a, b = p @ n, q @ n
            if a.max() < b.min() or b.max() < a.min():
                return False
    return True


def street_gap(pts):
    """Kleinster Abstand der Punkte zum Rand der Straßen und Plätze."""
    best = 1e9
    for s in STREETS:
        for a, b in zip(s, s[1:]):
            d = np.array(b[:2]) - a[:2]
            t = np.clip(((pts - a[:2]) @ d) / (d @ d), 0, 1)
            q = np.linalg.norm(pts - np.array(a[:2]) - t[:, None] * d, axis=1) - (a[2] + (b[2] - a[2]) * t) / 2
            best = min(best, q.min())
    for x, y, r in SQUARES:
        best = min(best, (np.hypot(pts[:, 0] - x, pts[:, 1] - y) - r).min())
    return best


def inside_wall(pts, margin):
    for (ax, ay), (bx, by) in zip(WALL, WALL[1:] + WALL[:1]):
        l = math.hypot(bx - ax, by - ay)
        if (((bx - ax) * (pts[:, 1] - ay) - (by - ay) * (pts[:, 0] - ax)) / l).min() < margin:
            return False
    return True


HOUSES = []


def fits(r):
    if not inside_wall(corners(r), 2.3):
        return False
    p = corners(r)
    if p[:, 1].max() > DROP - 2.6 or p[:, 1].min() < 109.3:
        return False
    rim = np.concatenate([p + (np.roll(p, -1, 0) - p) * t for t in np.linspace(0, .9, 8)])
    if street_gap(rim) < .12:
        return False
    if any(overlap(p, q) for q in RESERVED):
        return False
    return not any(math.hypot(h[0] - r[0], h[1] - r[1]) < 14 and overlap(p, corners(h, -.02)) for h in HOUSES)


def settle():
    for s in STREETS:
        for a, b in zip(s, s[1:]):
            a, b = np.array(a), np.array(b)
            d = b[:2] - a[:2]
            l = math.hypot(*d)
            d /= l
            for side in (1, -1):
                n = np.array([-d[1], d[0]]) * side
                t = -2.0
                while t < l + 2:
                    done = False
                    for w, deep in ((7.6, 8.2), (6.4, 7.4), (5.4, 6.8), (4.6, 5.6), (3.8, 4.4)):
                        w, deep = w * rng.uniform(.9, 1.1), deep * rng.uniform(.9, 1.1)
                        k = np.clip((t + w / 2) / l, 0, 1)
                        off = (a[2] + (b[2] - a[2]) * k) / 2 + rng.uniform(.18, .5) + deep / 2
                        c = a[:2] + d * (t + w / 2) + n * off
                        r = (c[0], c[1], math.atan2(-n[1], -n[0]) - math.pi / 2, w / 2, deep / 2)      # Achse b zeigt mit -b zur Straße
                        r = (r[0], r[1], math.atan2(n[1], n[0]) - math.pi / 2, r[3], r[4])
                        if fits(r):
                            HOUSES.append(r)
                            t += w + (.02 if rng.random() < .75 else rng.uniform(.8, 1.6))
                            done = True
                            break
                    if not done:
                        t += .9
    for _ in range(5000):                                  # Hinterhäuser in die Lücken
        x, y = rng.uniform(78, 210), rng.uniform(112, 200)
        w, deep = rng.uniform(4, 7.5), rng.uniform(4, 7.5)
        near = min(HOUSES, key=lambda h: math.hypot(h[0] - x, h[1] - y))
        r = (x, y, near[2] + rng.integers(0, 4) * math.pi / 2, w / 2, deep / 2)
        if fits(r):
            HOUSES.append(r)


def facade(b, fine, o, du, z0, z1, out, tex, step=2.1, top=1.0, low=.62, seed=0.):
    """Wand von o über du, von z0 bis z1; Licht: unten und unter dem Überstand dunkler."""
    l = math.hypot(*du)
    nu = max(1, round(l / step)) if fine else 1
    nv = max(1, round((z1 - z0) / (1.5 if fine else 9)))
    if tex == "timber":
        uv = lambda s, t: band("timber", seed + s * l / 11.2, 1 - t)
        t_ = HOUSE
    elif tex == "plank":
        uv = lambda s, t: band("plank", seed + s * l / 5.6, 1 - t)
        t_ = HOUSE
    else:
        size = 4.2 if tex == RUBBLE else 5.0
        uv = lambda s, t: (seed + s * l / size, -(z0 + (z1 - z0) * t) / size)
        t_ = tex
    b.grid(t_, (*o, z0), (*du, 0), (0, 0, z1 - z0), nu, nv, uv, (*out, 0), lambda s, t: low + (top - low) * t)


def house(r):
    x, y, yaw, a, bb = r
    lot = Lot()
    c, s = math.cos(yaw), math.sin(yaw)
    L, F = np.array([c, s]), np.array([s, -c])             # L entlang der Front, F zur Straße
    C = np.array([x, y])
    P = lambda u, v: C + L * u + F * v
    g = ground_at(*corners(r, .3).T)
    foot, floor = float(g.min()) - .5, float(ground_at(*P(0, bb + .3)))
    ceil = max(float(g.max()) + 1.2, floor + 2.75)
    ups = 1 if a * bb < 9 or rng.random() < .30 else 2 if rng.random() < .85 else 3
    jut = [min(.42, .3 * a)] + [.62 if ups > 1 else 0] + [.80]
    gable = a < bb * .98 or rng.random() < .3              # Giebel zur Straße
    seed = rng.random()
    tone = rng.uniform(.80, 1.10)
    plaster = rng.random() < .85                           # sonst Stein bis unter das Dach
    heights = [ceil]
    for k in range(ups):
        heights.append(heights[-1] + (2.55 if k else 2.65))
    eave = heights[-1]
    pitch = rng.uniform(1.05, 1.35)
    lights = rng.random(8) < .55
    front_street = street_gap(np.array([P(0, bb + .6)])) < 1.4
    back_street = street_gap(np.array([P(0, -bb - .6)])) < 1.4
    sides = [street_gap(np.array([P(k * (a + .6), 0)])) < 1.6 for k in (1, -1)]
    window_kinds = lambda k: "lit" if lights[k % 8] else "dark"
    for b, fine in ((lot.near, True), (lot.far, False)):
        # Erdgeschoss aus Bruchstein
        for (p, q, n) in ((P(-a, bb), P(a, bb), F), (P(a, bb), P(a, -bb), L), (P(a, -bb), P(-a, -bb), -F), (P(-a, -bb), P(-a, bb), -L)):
            facade(b, fine, p, q - p, foot, ceil, n, RUBBLE, 2.4, .82 * tone, .50 * tone, seed)
        for k in range(ups):
            j = jut[k] if plaster else 0
            A_, B_ = a, bb + j
            z0, z1 = heights[k], heights[k + 1]
            tex = "timber" if plaster else RUBBLE
            for i, (p, q, n) in enumerate(((P(-A_, B_), P(A_, B_), F), (P(A_, B_), P(A_, -bb), L), (P(A_, -bb), P(-A_, -bb), -F), (P(-A_, -bb), P(-A_, B_), -L))):
                facade(b, fine and (i == 0 or i % 2 and sides[i // 2] or i == 2 and back_street), p, q - p, z0, z1, n, tex, 1.9, tone * (1.0 if k < ups - 1 else .86), tone * .9, seed + k * .37 + i * .21)
            if j and (fine or k == 0):                     # Unterseite des Überstands
                j0 = jut[k - 1] if k else 0
                p, q = P(-a, bb + j0), P(a, bb + j0)
                e = F * (j - j0)
                if np.linalg.norm(e) > .02:
                    b.quad(HOUSE, [(*p, z0), (*(p + e), z0), (*(q + e), z0), (*q, z0)], [cell("beam", *t) for t in ((0, 0), (1, 0), (1, 1), (0, 1))], (0, 0, -1), .5)
        over = .5
        B1 = bb + (jut[ups - 1] if plaster else 0)
        mid = (B1 - bb) / 2                                # Mitte der Dachlage, wegen des Überstands
        deep = (B1 + bb) / 2
        half, long = (a, deep) if gable else (deep, a)
        ridge = eave + half * pitch
        A2, F2 = (L, F) if gable else (F, L)               # A2 quer zum First
        M = C + F * mid
        snow = "snowy" if rng.random() < .62 else "slate"
        ru = seed * 3
        for k in (1, -1):                                  # zwei Dachflächen, unten mit Überstand
            low = M + A2 * k * (half + over)
            zl = eave - over * pitch
            n = np.array([*(A2 * k * pitch), 1.0])
            slope = math.hypot(half + over, ridge - zl)
            rowsn = 2 if slope > 3.6 else 1
            for q in range(rowsn):
                t0, t1 = q / rowsn, (q + 1) / rowsn
                p0, p1 = low + (M - low) * t0, low + (M - low) * t1
                h0, h1 = zl + (ridge - zl) * t0, zl + (ridge - zl) * t1
                e = F2 * (long + .35)
                name = snow if q or snow == "snowy" else "slate"
                w = 2 * (long + .35)
                b.grid(HOUSE, (*(p0 - e), h0), (*(2 * e), 0), (*(p1 - p0), h1 - h0), max(1, round(w / 3)) if fine else 1, 1, lambda s_, t_, nm=name: band(nm, ru + s_ * w / 9.5, 1 - t_), n, lambda s_, t_: tone * .98)
            if fine:                                       # Schneekante an der Traufe
                e = F2 * (long + .35)
                b.quad(HOUSE, [(*(low - e), zl - .14), (*(low + e), zl - .14), (*(low + e), zl + .04), (*(low - e), zl + .04)], [cell("snow", *t) for t in ((0, 1), (1, 1), (1, 0), (0, 0))], (*(A2 * k), 0), .9)
        for k in (1, -1):                                  # Giebeldreiecke
            p, q, t = M + F2 * k * long - A2 * half, M + F2 * k * long + A2 * half, M + F2 * k * long
            hh = ridge - eave
            U = lambda d, h: (seed + d / 11.2, (h % 2.56) / 2.56 * 0 + (252 - min(h, 2.6) / 2.6 * 246) / 1024)
            tex = HOUSE if plaster else RUBBLE
            if plaster:
                h1 = min(2.55, hh * .62)
                f1 = 1 - h1 / hh
                pm, qm = t + (p - t) * f1, t + (q - t) * f1
                b.quad(tex, [(*p, eave), (*q, eave), (*qm, eave + h1), (*pm, eave + h1)], [U(0, 0), U(2 * half, 0), U(half + half * f1, h1), U(half - half * f1, h1)], (*(F2 * k), 0), [tone * .85] * 4)
                b.quad(tex, [(*pm, eave + h1), (*qm, eave + h1), (*t, ridge)], [U(half - half * f1, 0), U(half + half * f1, 0), U(half, hh - h1)], (*(F2 * k), 0), [tone * .85] * 3)
            else:
                b.quad(tex, [(*p, eave), (*q, eave), (*t, ridge)], [(0, 0), (half / 2.1, 0), (half / 4.2, -hh / 4.2)], (*(F2 * k), 0), [tone * .8] * 3)
        # Fenster und Tür; ferne Häuser zeigen nur die Lichter
        def opening(name, p, z, w, h, n2, glow=None, out=.05):
            e = np.array([-n2[1], n2[0]]) * w / 2
            p = p + n2 * out
            b.quad(HOUSE, [(*(p - e), z), (*(p + e), z), (*(p + e), z + h), (*(p - e), z + h)], [cell(name, *t) for t in ((0, 1), (1, 1), (1, 0), (0, 0))], (*n2, 0), 1.25 if glow else 1.0, glow=glow)
            if fine and name in ("lit", "dark"):           # Sims mit Schnee und Läden
                b.box(HOUSE, (*(p + n2 * .10), z - .05), (*(e * 1.25), 0), (*(n2 * .13), 0), (0, 0, .05), lambda s_, t_: cell("snow", s_, t_), "yZ", .95)
                if w > .7:
                    for q in (1, -1):
                        h0 = p + e * q
                        h1 = h0 + e * q * .85 + n2 * .22
                        b.quad(HOUSE, [(*h0, z), (*h1, z), (*h1, z + h), (*h0, z + h)], [band("plank", *t) for t in ((.0, 1), (.08, 1), (.08, 0), (.0, 0))], None, .9, True)

        def dress(origin, dirx, n2, width, juts, door):
            count = max(1, int(width / 2.1))
            for k in range(ups):
                j = juts[k]
                for i in range(count):
                    u = (i + .5) / count * width - width / 2
                    nm = window_kinds(k * 3 + i + int(seed * 8))
                    if fine or nm == "lit":
                        opening(nm, origin + dirx * u + n2 * j, heights[k] + .85, .86, 1.28, n2, 1.0 if nm == "lit" else None)
            if door:
                u = (rng_house.random() - .5) * (width - 2.4) if width > 3 else 0
                opening("door", origin + dirx * u, floor - .06, 1.42, 2.25, n2)
                if fine and width > 5:
                    v = u + (2.1 if u < 0 else -2.1)
                    opening(window_kinds(7), origin + dirx * v, floor + 1.0, .84, 1.1, n2, 1.0 if lights[7] else None)
        rng_house = np.random.default_rng(int(seed * 1e6))
        J = [jut[k] if plaster else 0 for k in range(3)]
        if front_street or fine:
            dress(P(0, bb), L, F, 2 * a, J, True)
        if back_street:
            dress(P(0, -bb), L, -F, 2 * a, [0, 0, 0], False)
        for k, q in ((0, 1), (1, -1)):
            if sides[k]:
                dress(P(q * a, 0), F, L * q, 2 * bb, [0, 0, 0], False)
        if gable and half > 1.8:
            opening("lit" if lights[5] else "dark", M + F2 * long, eave + .55, .72, .95, F2, 1.0 if lights[5] else None)
        if fine:
            if plaster:                                    # Balkenköpfe unter dem Überstand
                n = max(3, round(2 * a / 1.0))
                for i in range(n):
                    p = P(-a + (i + .5) * 2 * a / n, bb + jut[0] / 2)
                    b.box(HOUSE, (*p, ceil - .10), (*(L * .09), 0), (*(F * (jut[0] / 2 + .06)), 0), (0, 0, .10), lambda s_, t_: cell("beam", s_, t_), "xXy", .75)
            if rng_house.random() < .28 and front_street:  # Wirtshausschild
                p = P(a * .7, bb + .75)
                b.box(HOUSE, (*(p - F * .2), ceil - .28), (*(L * .03), 0), (*(F * .62), 0), (0, 0, .03), lambda s_, t_: cell("beam", s_, t_), "xXy", .8)
                b.quad(HOUSE, [(*(p - F * .4), ceil - 1.0), (*(p + F * .4), ceil - 1.0), (*(p + F * .4), ceil - .34), (*(p - F * .4), ceil - .34)], [band("plank", *t) for t in ((.3, 1), (.42, 1), (.42, .2), (.3, .2))], None, 1.1, True)
        # Schornstein
        q = M + F2 * long * (.55 if seed > .5 else -.5) + A2 * half * .35
        zc = eave + half * pitch * .65
        b.box(RUBBLE, (*q, zc + .9), (.42, 0, 0), (0, .42, 0), (0, 0, 1.5), lambda s_, t_: (s_ * .2, t_ * .7), "xXyY", .8 * tone)
        b.quad(HOUSE, [(*(q + (-.48, -.48)), zc + 2.42), (*(q + (.48, -.48)), zc + 2.42), (*(q + (.48, .48)), zc + 2.42), (*(q + (-.48, .48)), zc + 2.42)], [cell("snow", *t) for t in ((0, 0), (1, 0), (1, 1), (0, 1))], (0, 0, 1), 1.0)
    lot.covers.append((x, y, c, s, a, bb, eave))
    block(x, y, yaw, a, bb, eave - foot)
    SHADES.append((x, y, c, s, a, bb, eave))
    LOTS.append(lot)
    return front_street, P(a * .45 * (1 if seed > .5 else -1), bb + .30), floor


# ----------------------------------------------------------- Mauern, Türme

def curtain(ax, ay, bx, by, high, inner=True, walk=True, thick=THICK, low=1.0, both=False):
    """Mauerstück mit Zinnen, außen rechts vom Weg a -> b. Oben der Wehrgang."""
    a, b_ = np.array([ax, ay]), np.array([bx, by])
    l = np.linalg.norm(b_ - a)
    d = (b_ - a) / l
    out = np.array([d[1], -d[0]])
    n = max(1, round(l / 12))
    for k in range(n):
        p, q = a + d * l * k / n, a + d * l * (k + 1) / n
        w = l / n
        lot = Lot()
        g = float(min(ground_at(*(p + out * thick)), ground_at(*(q + out * thick)), ground_at(*p), ground_at(*q))) - low
        for b, fine in ((lot.near, True), (lot.far, False)):
            u0 = k * w / 5
            nu, nv = (5, 4) if fine else (1, 1)
            for sgn, zt in ((1, high + 1.15), (-1, high)):
                o = p + out * sgn * thick
                b.grid(STONE, (*o, g), (*(q - p), 0), (0, 0, zt - g), nu, nv, lambda s, t: (u0 + s * w / 5, -(g + (zt - g) * t) / 5), (*(out * sgn), 0), lambda s, t: .55 + .42 * t)
            # Wehrgang, dahinter die Brustwehr mit Zinnen
            e = out * (thick - .5)
            b.grid(HOUSE, (*(p - out * thick), high), (*(q - p), 0), (*(out * thick + e), 0), 4 if fine else 1, 1, lambda s, t: band("snowy", u0 + s * w / 9.5, .2 + .7 * t), (0, 0, 1), lambda s, t: .85)
            b.grid(STONE, (*(p + e), high), (*(q - p), 0), (0, 0, 1.15), 4 if fine else 1, 1, lambda s, t: (u0 + s * w / 5, -t * .23), (*-out, 0), lambda s, t: .75 + .1 * t)
            m = round(w / 2.1)
            for i in range(m):
                c = p + (q - p) * (i + .5) / m + out * (thick - .25)
                z = high + 1.15 + .48
                b.box(STONE, (*c, z), (*(d * .58), 0), (*(out * .25), 0), (0, 0, .48), lambda s, t: (i * .3 + s * .23, t * .2), "xXyY" if fine else "yY", .95)
                b.quad(HOUSE, [(*(c - d * .6 - out * .27), z + .49), (*(c + d * .6 - out * .27), z + .49), (*(c + d * .6 + out * .27), z + .49), (*(c - d * .6 + out * .27), z + .49)], [cell("snow", *t) for t in ((0, 0), (1, 0), (1, 1), (0, 1))], (0, 0, 1), 1.0)
        c = (p + q) / 2
        lot.covers.append((*c, *d, w / 2, thick, high + 1.1))
        LOTS.append(lot)
    c, yaw = (a + b_) / 2, math.atan2(d[1], d[0])
    SHADES.append((*c, *d, l / 2, thick, high))
    return c, yaw, l / 2


def turret(x, y, r, top, roof=0., sides=10, windows=(), kind="lit", low=2.0, solid=True):
    lot = Lot()
    c = np.array([x, y])
    g = float(ground_at(x, y)) - low
    for b, fine in ((lot.near, True), (lot.far, False)):
        n = sides if fine else max(6, sides // 2 + 1)
        ring = [np.array([math.cos(2 * math.pi * k / n), math.sin(2 * math.pi * k / n)]) for k in range(n + 1)]
        around = 2 * math.pi * r / 5 / n
        for k in range(n):
            p, q = ring[k], ring[k + 1]
            m = (p + q) / 2
            nv = max(1, round((top - g) / (3.0 if fine else 14)))
            b.grid(STONE, (*(c + p * r), g), (*((q - p) * r), 0), (0, 0, top - g), 1, nv, lambda s, t: (k * around + s * around, -(g + (top - g) * t) / 5), (*m, 0), lambda s, t: .55 + .4 * t)
            R = r * 1.16
            b.quad(STONE, [(*(c + p * r), top), (*(c + q * r), top), (*(c + q * R), top + .7), (*(c + p * R), top + .7)], [(k * around, .14), (k * around + around, .14), (k * around + around, 0), (k * around, 0)], (*m, -.4), .6)
            b.quad(STONE, [(*(c + p * R), top + .7), (*(c + q * R), top + .7), (*(c + q * R), top + 2.2), (*(c + p * R), top + 2.2)], [(k * around, .3), (k * around + around, .3), (k * around + around, 0), (k * around, 0)], (*m, 0), .92)
            if roof:
                z = top + 2.0
                for r0, h0, r1, h1 in ((r * 1.34, 0, r * .66, .5), (r * .66, .5, .02, 1.)):
                    P = [(*(c + p * r0), z + h0 * roof), (*(c + q * r0), z + h0 * roof), (*(c + q * r1), z + h1 * roof), (*(c + p * r1), z + h1 * roof)]
                    b.quad(HOUSE, P, [band("slate" if (k * 7) % 3 else "snowy", *t) for t in ((k * .19, 1), (k * .19 + .16, 1), (k * .19 + .12, 0), (k * .19 + .04, 0))], (*(m * roof), r * 1.3), 1.0)
            else:
                e = (q - p) * R * .28
                w = c + m * R * .97
                b.box(STONE, (*w, top + 2.65), (*e, 0), (*(m * .22), 0), (0, 0, .5), lambda s, t: (s * .22, t * .2), "yYxX" if fine else "yY", .95)
        if not roof:
            for k in range(0, n - 1):
                b.quad(HOUSE, [(*c, top + 1.6), (*(c + ring[k] * r * 1.1), top + 1.6), (*(c + ring[k + 1] * r * 1.1), top + 1.6)], [cell("snow", *t) for t in ((.5, .5), (1, 0), (1, 1))], (0, 0, 1), .85)
        for a_, z in windows:
            m = np.array([math.cos(a_), math.sin(a_)])
            e = np.array([-m[1], m[0]]) * .55
            p = c + m * (r * 1.0 + .04)
            b.quad(HOUSE, [(*(p - e), z), (*(p + e), z), (*(p + e), z + 1.9), (*(p - e), z + 1.9)], [cell(kind, *t) for t in ((0, 1), (1, 1), (1, 0), (0, 0))], (*m, 0), 1.3, glow=1.0 if kind != "violet" else .0)
    if solid:
        s = r * .74
        lot.covers += [(x, y, 1, 0, s, s, top), (x, y, math.sqrt(.5), math.sqrt(.5), s, s, top)]
        block(x, y, 0, r * .92, r * .60)
        block(x, y, 0, r * .60, r * .92)
        SHADES.append((x, y, 1, 0, s, s, top))
    LOTS.append(lot)


def archway(x, y, wide, depth, spring, top, z0):
    """Torbau quer zur Straße (die läuft nach +y): Durchfahrt mit Rundbogen."""
    lot = Lot()
    half = wide / 2
    for b, fine in ((lot.near, True), (lot.far, False)):
        n = 8 if fine else 4
        arc = [(-half * math.cos(math.pi * k / n), spring + half * .8 * math.sin(math.pi * k / n)) for k in range(n + 1)]
        for sgn in (-1, 1):
            yy = y + sgn * depth
            for k in range(n):
                (u, h), (v, w) = arc[k], arc[k + 1]
                b.quad(STONE, [(x + u, yy, z0 + h), (x + v, yy, z0 + w), (x + v, yy, top), (x + u, yy, top)], [(u / 5, -(z0 + h) / 5), (v / 5, -(z0 + w) / 5), (v / 5, -top / 5), (u / 5, -top / 5)], (0, sgn, 0), .85)
        for k in range(n):
            (u, h), (v, w) = arc[k], arc[k + 1]
            b.grid(STONE, (x + u, y - depth, z0 + h), (v - u, 0, w - h), (0, 2 * depth, 0), 1, 2 if fine else 1, lambda s, t: ((k + s) * .2, t * depth * .4), (-(u + v) / 2, 0, -1 - (h + w) / 2 + spring), lambda s, t: .55)
        for sgn in (-1, 1):
            b.grid(STONE, (x + sgn * half, y - depth, z0 - 1), (0, 2 * depth, 0), (0, 0, spring + 1), 2 if fine else 1, 3 if fine else 1, lambda s, t: (s * depth * .4, -t * (spring + 1) / 5), (-sgn, 0, 0), lambda s, t: .5 + .3 * t)
    LOTS.append(lot)
    return lot


def rampart():
    """Südmauer mit Tor, Wehrgang, Treppen und Landungen."""
    z0 = 2.0
    top = z0 + WALK
    y, gx = GATE[1], GATE[0]
    x0, x1 = WALL[0][0], WALL[1][0]
    for a, b in ((x0 + 2, gx - 6.0), (gx + 6.0, x1 - 2)):
        c, yaw, half = curtain(a, y, b, y, top)
        block(*c, 0, half, THICK, WALK, top)
        block(c[0], y - THICK + .25, 0, half, .28, WALK + 1.2)            # Brustwehr
    DECKS.append(((x0 + gx - 6) / 2, y, 1, 0, (gx - 6 - x0) / 2, THICK, top, top))
    DECKS.append(((x1 + gx + 6) / 2, y, 1, 0, (x1 - gx - 6) / 2, THICK, top, top))
    DECKS.append((gx, y + .4, 1, 0, 6.2, THICK - .4, top, top))          # die Brücke über dem Tor, steht an Stelle 2
    # Torhaus: zwei Türme vor der Mauer, dazwischen der Bogen, oben der Gang
    for s in (-1, 1):
        turret(gx + s * 5.6, y - 2.3, 3.1, top + 3.5, 0, 10, [(-math.pi / 2 + s * .3, top - .5)])
        c = gx + s * 4.3
        block(c, y, 0, 1.75, THICK, WALK, top)
        lot = Lot()
        for b, fine in ((lot.near, True), (lot.far, False)):              # Mauer zwischen Turm und Durchfahrt
            for sg in (-1, 1):
                b.grid(STONE, (gx + s * 2.55, y + sg * THICK, z0 - 1), (s * 3.5, 0, 0), (0, 0, top - z0 + 1), 2 if fine else 1, 3 if fine else 1, lambda q, t: (q * .7, -t * 1.4), (0, sg, 0), lambda q, t: .55 + .4 * t)
        lot.covers.append((c, y, 1, 0, 1.75, THICK, top))
        LOTS.append(lot)
    lot = archway(gx, y, 5.1, THICK, 3.0, top, z0)
    for b, fine in ((lot.near, True), (lot.far, False)):
        b.grid(HOUSE, (gx - 6.2, y - THICK, top), (12.4, 0, 0), (0, 2 * THICK, 0), 5 if fine else 1, 1, lambda s, t: band("snowy", s * 1.3, .2 + .7 * t), (0, 0, 1), lambda s, t: .85)
        for yy, n in ((y - THICK, -1), (y - THICK + .5, 1)):
            b.grid(STONE, (gx - 2.8, yy, top), (5.6, 0, 0), (0, 0, 1.15), 2 if fine else 1, 1, lambda s, t: (s * 1.1, -t * .23), (0, n, 0), lambda s, t: .85)
        for i in range(3):
            b.box(STONE, (gx - 1.9 + i * 1.9, y - THICK + .25, top + 1.63), (.58, 0, 0), (0, .25, 0), (0, 0, .48), lambda s, t: (s * .23, t * .2), "xXyY", .95)
    SHADES.append((gx, y, 1, 0, 6, THICK, top))
    # Treppen innen
    for k, (sx, sy) in enumerate(STAIR):
        s = 1 if sx < gx else -1
        run = 12.0
        mid = sx + s * run / 2
        DECKS.append((mid, sy, s, 0, run / 2, 1.15, z0, top))
        DECKS.append((sx + s * (run + 1.6), sy - .3, 1, 0, 1.65, 1.5, top, top))
        # Stirnseite unter der Landung und die Wange zur Gasse
        block(sx + s * (run + 1.6), sy + .05, 0, 1.6, 1.1, WALK, top)
        block(sx + s * (run * .66), sy + 1.05, 0, run * .34, .12, WALK, z0 + WALK * .66)
        lot = Lot()
        steps = 24
        for b, fine in ((lot.near, True), (lot.far, False)):
            n = steps if fine else 1
            if fine:
                for i in range(n):
                    a, h = sx + s * run * i / n, z0 + WALK * i / n
                    e = s * run / n
                    b.quad(STONE, [(a, sy - 1.15, h), (a, sy + 1.15, h), (a, sy + 1.15, h + WALK / n), (a, sy - 1.15, h + WALK / n)], [(0, .05), (.46, .05), (.46, 0), (0, 0)], (-s, 0, 0), .62)
                    b.quad(HOUSE if i % 5 == 3 else STONE, [(a, sy - 1.15, h + WALK / n), (a + e, sy - 1.15, h + WALK / n), (a + e, sy + 1.15, h + WALK / n), (a, sy + 1.15, h + WALK / n)], [cell("snow", *t) for t in ((0, 0), (1, 0), (1, 1), (0, 1))] if i % 5 == 3 else [(0, .3), (.1, .3), (.1, .76), (0, .76)], (0, 0, 1), .9)
            else:
                b.quad(STONE, [(sx, sy - 1.15, z0), (sx + s * run, sy - 1.15, top), (sx + s * run, sy + 1.15, top), (sx, sy + 1.15, z0)], [(0, 0), (2.4, 0), (2.4, .46), (0, .46)], (-s * .4, 0, 1), .85)
            m = 6 if fine else 1
            for i in range(m):
                a, c = sx + s * run * i / m, sx + s * run * (i + 1) / m
                h, w = z0 + WALK * i / m, z0 + WALK * (i + 1) / m
                b.quad(STONE, [(a, sy + 1.15, z0 - .5), (c, sy + 1.15, z0 - .5), (c, sy + 1.15, w), (a, sy + 1.15, h)], [(i * .4, .1), (i * .4 + .4, .1), (i * .4 + .4, -(w - z0) / 5), (i * .4, -(h - z0) / 5)], (0, 1, 0), [.6, .6, .85, .85])
            a, c = sx + s * run, sx + s * (run + 3.2)
            b.grid(STONE, (a, sy + 1.15, z0 - .5), (c - a, 0, 0), (0, 0, WALK + .5), 2 if fine else 1, 3 if fine else 1, lambda q, t: (q * .64, -t * 1.3), (0, 1, 0), lambda q, t: .6 + .3 * t)
            b.grid(STONE, (c, sy + 1.15, z0 - .5), (0, -2.5, 0), (0, 0, WALK + .5), 1, 3 if fine else 1, lambda q, t: (q * .5, -t * 1.3), (s, 0, 0), lambda q, t: .6 + .3 * t)
            b.quad(HOUSE, [(a, sy + 1.15, top), (c, sy + 1.15, top), (c, sy - 1.3, top), (a, sy - 1.3, top)], [band("snowy", *t) for t in ((0, .3), (.3, .3), (.3, .6), (0, .6))], (0, 0, 1), .85)
        LOTS.append(lot)
        lamp(sx + s * 13.6, sy + 1.4, z0 + 2.6, 1.0)
        lamp(sx - s * .9, y + THICK + .25, z0 + 2.5, 1.0)
    for x in np.arange(x0 + 8, x1 - 4, 9.4):              # Fackeln auf der Brustwehr
        if abs(x - gx) > 8:
            lamp(x, y - THICK + .62, top + 1.55, 1.0)
    for s in (-1, 1):
        lamp(gx + s * 3.1, y + THICK + .28, z0 + 2.9, 1.15)
        lamp(gx + s * 3.0, y - THICK - .3, z0 + 2.9, 1.15)
        lamp(gx + s * 2.4, y, z0 + 2.6, .8)


def fortress():
    """Restliche Stadtmauer, Burgmauer, Halle, Türme."""
    for (ax, ay), (bx, by) in zip(WALL[1:], WALL[2:] + WALL[:1]):
        high = float(max(ground_at(ax, ay), ground_at(bx, by), ground_at((ax + bx) / 2, (ay + by) / 2)))
        d = np.array([bx - ax, by - ay]) / math.hypot(bx - ax, by - ay)
        c, yaw, half = curtain(ax + d[0] * 2, ay + d[1] * 2, bx - d[0] * 2, by - d[1] * 2, max(8.0, high + 5.5))
        block(*c, yaw, half + 2, THICK)
    for k, (x, y) in enumerate(WALL):
        turret(x, y, 3.8, float(ground_at(x, y)) + (11 if k < 2 else 10), 7.5 if k > 1 else 6.5, 10, [(math.atan2(150 - y, 144 - x) + .3, float(ground_at(x, y)) + 7)])
    y, gx = DROP, KEEP_GATE[0]
    z = float(ground_at(gx, y))
    side = lambda q: 79.3 if q < 0 else 208.7
    for a, b in ((side(-1) + 1, gx - 5.4), (gx + 5.4, side(1) - 1)):
        c, yaw, half = curtain(a, y, b, y, z + 6.2, thick=1.4)
        block(*c, 0, half, 1.4)
    for s in (-1, 1):
        turret(gx + s * 5.2, y - .6, 2.9, z + 9.5, 7, 10, [(-math.pi / 2, z + 6.4)])
    archway(gx, y, 5.0, 1.4, 3.0, z + 6.4, z)
    for s in (-1, 1):
        lamp(gx + s * 2.9, y - 1.4 - .3, z + 2.8, 1.1)
        lamp(gx + s * 2.9, y + 1.4 + .3, z + 2.8, 1.1)
        block(gx + s * 3.6, y, 0, 1.1, 1.4)
    turret(*TOWER, 5.2, z + 26, 13, 12, [(math.pi + .3, z + 9), (math.pi + .9, z + 15), (-1.7, z + 18), (math.pi + .1, z + 21), (-2.3, z + 23)], "violet")
    turret(99, 214, 4.2, z + 19, 10, 12, [(-1.3, z + 8), (-1.0, z + 14), (.4, z + 11), (-1.8, z + 16)])
    hall(z)


def hall(z):
    """Große Halle, begehbar: Mauern mit zwei Seiten, Säulen, Dachstuhl, Tafelrunde."""
    (cx, cy), (hx, hy) = HALL, HALL_SIZE
    top, ridge, t = z + 7.5, z + 15.5, .8
    door = 1.7
    outer, inner = Lot(), Lot()
    SQ = ((0, 1), (1, 1), (1, 0), (0, 0))
    for b, fine in ((outer.near, True), (outer.far, False)):
        for (ax, ay, bx, by, n) in ((cx - hx, cy - hy, cx + hx, cy - hy, (0, -1)), (cx + hx, cy + hy, cx - hx, cy + hy, (0, 1)), (cx - hx, cy + hy, cx - hx, cy - hy, (-1, 0)), (cx + hx, cy - hy, cx + hx, cy - door, (1, 0)), (cx + hx, cy + door, cx + hx, cy + hy, (1, 0))):
            facade(b, fine, np.array([ax, ay]), np.array([bx - ax, by - ay]), z - 1, top, np.array(n), STONE, 3.0, .95, .55)
        for q in (-1, 1):                                  # Giebel, Dach mit Schnee
            b.grid(STONE, (cx + q * hx, cy - door, z + 3.6), (0, 2 * door, 0), (0, 0, top - z - 3.6), 1, 1, lambda s, w: (s * .68, -w * .8), (q, 0, 0), lambda s, w: .9) if q > 0 else None
            for k in range(3):
                h0, h1 = k / 3, (k + 1) / 3
                a0, a1 = hy * (1 - h0), hy * (1 - h1)
                p = [(cx + q * hx, cy - a0, top + (ridge - top) * h0), (cx + q * hx, cy + a0, top + (ridge - top) * h0), (cx + q * hx, cy + a1, top + (ridge - top) * h1), (cx + q * hx, cy - a1, top + (ridge - top) * h1)]
                b.quad(STONE, p, [(v[1] / 5, -v[2] / 5) for v in p], (q, 0, 0), .9)
            n = np.array([0, q * (ridge - top), hy])
            for k in range(3):
                o0, o1 = (hy + .7) * (1 - k / 3), (hy + .7) * (1 - (k + 1) / 3)
                zz = lambda o: ridge - (ridge - top) * o / hy
                b.grid(HOUSE, (cx - hx - .5, cy + q * o0, zz(o0)), (2 * hx + 1, 0, 0), (0, q * (o1 - o0), zz(o1) - zz(o0)), 8 if fine else 2, 1, lambda s, w, k=k: band("slate" if k == 0 else "snowy", s * 3.2 + k * .3, 1 - w), n, lambda s, w: 1.0)
        for k in range(5):                                 # Strebepfeiler und Fenster
            for q in (-1, 1):
                x = cx - hx + (k + .5) * 2 * hx / 5
                p = np.array([x, cy + q * (hy + .06)])
                b.quad(HOUSE, [(x - .8 * -q, p[1], z + 2.6), (x + .8 * -q, p[1], z + 2.6), (x + .8 * -q, p[1], z + 5.9), (x - .8 * -q, p[1], z + 5.9)], [cell("gothic", *w) for w in SQ], (0, q, 0), 1.3, glow=1.0)
                b.box(STONE, (x + hx / 5, cy + q * (hy + .5), z + 2.5), (.45, 0, 0), (0, .55, 0), (0, 0, 3.4), lambda s, w: (s * .2, w * 1.3), "xXyYZ" if fine else "xXyY", .8)
        for q in (-1, 1):
            b.box(STONE, (cx + hx + .25, cy + q * (door + .35), z + 1.8), (.35, 0, 0), (0, .35, 0), (0, 0, 1.9), lambda s, w: (s * .14, w * .7), "xyY", .9)
        b.box(STONE, (cx + hx + .25, cy, z + 3.85), (.4, 0, 0), (0, door + .7, 0), (0, 0, .25), lambda s, w: (s * .8, w * .1), "xyYzZ", .9)
        b.quad(HOUSE, [(cx + hx + .06, cy - 1.7, z + 8.0), (cx + hx + .06, cy + 1.7, z + 8.0), (cx + hx + .06, cy + 1.7, z + 13), (cx + hx + .06, cy - 1.7, z + 13)], [cell("gothic", *w) for w in SQ], (1, 0, 0), 1.3, glow=1.0)
    for b, fine in ((inner.near, True), (inner.far, False)):
        ix, iy = hx - t, hy - t
        for (ax, ay, bx, by, n) in ((cx + ix, cy - iy, cx - ix, cy - iy, (0, 1)), (cx - ix, cy + iy, cx + ix, cy + iy, (0, -1)), (cx - ix, cy - iy, cx - ix, cy + iy, (1, 0)), (cx + ix, cy - door, cx + ix, cy - iy, (-1, 0)), (cx + ix, cy + iy, cx + ix, cy + door, (-1, 0))):
            facade(b, fine, np.array([ax, ay]), np.array([bx - ax, by - ay]), z, top, np.array(n), STONE, 1.9, .85, .65)
        for q in (-1, 1):
            b.quad(STONE, [(cx + ix, cy + q * door, z), (cx + hx, cy + q * door, z), (cx + hx, cy + q * door, z + 3.6), (cx + ix, cy + q * door, z + 3.6)], [(0, .7), (.2, .7), (.2, 0), (0, 0)], (0, -q, 0), .7)
            b.quad(STONE, [(cx - q * -ix, cy - iy, top), (cx - q * -ix, cy + iy, top), (cx - q * -ix, cy, ridge)], [(0, 0), (3, 0), (1.5, -1.6)], (-q, 0, 0), .6)
            for k in range(2):                             # Dachstuhl von unten
                o0, o1 = iy * (1 - k / 2), iy * (1 - (k + 1) / 2)
                zz = lambda o: ridge - (ridge - top) * o / iy - .3
                b.grid(HOUSE, (cx - ix, cy + q * o0, zz(o0)), (2 * ix, 0, 0), (0, q * (o1 - o0), zz(o1) - zz(o0)), 7 if fine else 1, 1, lambda s, w: band("plank", s * 5, 1 - w), (0, -q, -.8), lambda s, w: .75)
        b.quad(STONE, [(cx + ix, cy - door, z + 3.6), (cx + ix, cy + door, z + 3.6), (cx + ix, cy + door, top), (cx + ix, cy - door, top)], [(0, .8), (.7, .8), (.7, 0), (0, 0)], (-1, 0, 0), .8)
        b.quad(STONE, [(cx + ix, cy - door, z + 3.6), (cx + hx, cy - door, z + 3.6), (cx + hx, cy + door, z + 3.6), (cx + ix, cy + door, z + 3.6)], [(0, 0), (.2, 0), (.2, .7), (0, .7)], (0, 0, -1), .5)
        b.grid(STONE, (cx - ix, cy - iy, z + .03), (2 * ix + .9, 0, 0), (0, 2 * iy, 0), 12 if fine else 2, 7 if fine else 1, lambda s, w: (s * 5.8, w * 3.1), (0, 0, 1), lambda s, w: .72)
        b.grid(HOUSE, (cx - ix + 3, cy - .9, z + .05), (2 * ix - 3, 0, 0), (0, 1.8, 0), 10 if fine else 1, 1, lambda s, w: cell("red", (s * 10) % 1.001, w), (0, 0, 1), lambda s, w: 1.0)
        for k in range(5):
            x = cx - ix + (k + .5) * 2 * ix / 5
            if k < 4:
                xx = x + ix / 5
                for q in (-1, 1):                          # Säulen
                    s8 = 8 if fine else 4
                    yy = cy + q * 5.2
                    for i in range(s8):
                        a0, a1 = 2 * math.pi * i / s8, 2 * math.pi * (i + 1) / s8
                        p0, p1 = (xx + .42 * math.cos(a0), yy + .42 * math.sin(a0)), (xx + .42 * math.cos(a1), yy + .42 * math.sin(a1))
                        am = (a0 + a1) / 2
                        b.grid(STONE, (*p0, z), (p1[0] - p0[0], p1[1] - p0[1], 0), (0, 0, 7.4), 1, 4 if fine else 1, lambda s, w: (i * .07 + s * .07, -w * 1.5), (math.cos(am), math.sin(am), 0), lambda s, w: .85)
                    for zz, w in ((z + .22, .62), (z + 7.2, .62)):
                        b.box(STONE, (xx, yy, zz), (w, 0, 0), (0, w, 0), (0, 0, .22), lambda s, u: (s * .25, u * .09), "xXyYZ", .9)
                    if fine or q:
                        block(xx, yy, 0, .42, .42, 7) if fine else None
                # Binder: Zugbalken und Stiel
                b.box(HOUSE, (xx, cy, top + .1), (.2, 0, 0), (0, iy, 0), (0, 0, .24), lambda s, w: cell("beam", s, w), "xXz", .75)
                b.box(HOUSE, (xx, cy, (top + ridge) / 2), (.16, 0, 0), (0, .16, 0), (0, 0, (ridge - top) / 2), lambda s, w: cell("beam", s, w), "xXyY", .6)
            for q in (-1, 1):
                b.quad(HOUSE, [(x + .8 * -q, cy + q * (iy - .05), z + 2.6), (x - .8 * -q, cy + q * (iy - .05), z + 2.6), (x - .8 * -q, cy + q * (iy - .05), z + 5.9), (x + .8 * -q, cy + q * (iy - .05), z + 5.9)], [cell("glass", *w) for w in SQ], (0, -q, 0), .75, glow=.45)
        for k in range(2):                                 # Stufen zum Thron
            b.box(STONE, (cx - ix + 1.6 - k * .3, cy, z + .12 + k * .2), (1.7 - k * .4, 0, 0), (0, 2.6 - k * .5, 0), (0, 0, .12 + 0 * k), lambda s, w: (s * .8, w * .06 + .1), "xyYZ", .95)
        # Tafelrunde mit zwölf Stühlen
        tx, ty = TABLE
        m, R = 18 if fine else 9, 2.5
        ring = [np.array([math.cos(2 * math.pi * i / m), math.sin(2 * math.pi * i / m)]) for i in range(m + 1)]
        for i in range(m):
            p, q = ring[i], ring[i + 1]
            b.quad(HOUSE, [(tx, ty, z + .82), (tx + p[0] * R, ty + p[1] * R, z + .82), (tx + q[0] * R, ty + q[1] * R, z + .82)], [cell("table", .5 + v[0] * .5, .5 + v[1] * .5) for v in ((0, 0), p, q)], (0, 0, 1), 1.0)
            b.quad(HOUSE, [(tx + p[0] * R, ty + p[1] * R, z + .66), (tx + q[0] * R, ty + q[1] * R, z + .66), (tx + q[0] * R, ty + q[1] * R, z + .82), (tx + p[0] * R, ty + p[1] * R, z + .82)], [cell("beam", *w) for w in SQ], (*((p + q) / 2), 0), .8)
        b.box(HOUSE, (tx, ty, z + .34), (.5, 0, 0), (0, .5, 0), (0, 0, .34), lambda s, w: cell("beam", s, w), "xXyY", .6)
        for i in range(12):
            a_ = 2 * math.pi * (i + .5) / 12
            e, f = np.array([math.cos(a_), math.sin(a_)]), np.array([-math.sin(a_), math.cos(a_)])
            p = np.array([tx, ty]) + e * 3.15
            b.box(HOUSE, (*p, z + .24), (*(e * .24), 0), (*(f * .24), 0), (0, 0, .24), lambda s, w: cell("beam", s, w), "xXyYZ" if fine else "XZ", .85)
            b.box(HOUSE, (*(p + e * .26), z + .72), (*(e * .04), 0), (*(f * .26), 0), (0, 0, .72), lambda s, w: band("plank", s * .1, w), "xXyYZ" if fine else "xX", .9)
    block(*TABLE, 0, 2.4, 1.6, .9)
    block(*TABLE, 0, 1.6, 2.4, .9)
    outer.covers += [(cx, cy - hy + t / 2, 1, 0, hx, t / 2, top), (cx, cy + hy - t / 2, 1, 0, hx, t / 2, top), (cx - hx + t / 2, cy, 0, 1, hy, t / 2, top)]
    for q in (-1, 1):
        m = (hy - door) / 2
        outer.covers.append((cx + hx - t / 2, cy + q * (door + m), 0, 1, m, t / 2, top))
        block(cx + hx - t / 2, cy + q * (door + m), 0, t / 2 + .05, m, 9)
        block(cx, cy + q * (hy - t / 2), 0, hx, t / 2 + .05, 9)
        lamp(cx + hx + .35, cy + q * 2.6, z + 2.7, 1.1)
        for k in range(4):
            lamp(cx - 9 + k * 6, cy + q * (hy - t - .3), z + 2.5, .9)
    block(cx - hx + t / 2, cy, 0, t / 2 + .05, hy, 9)
    SHADES.extend(outer.covers)
    LOTS.extend([outer, inner])


def church():
    (cx, cy), (hx, hy) = CHURCH, CHURCH_SIZE
    lot = Lot()
    z = float(ground_at(cx, cy))
    top, ridge = z + 7, z + 14
    SQ = ((0, 1), (1, 1), (1, 0), (0, 0))
    for b, fine in ((lot.near, True), (lot.far, False)):
        for (ax, ay, bx, by, n) in ((cx - hx, cy - hy, cx + hx, cy - hy, (0, -1)), (cx + hx, cy - hy, cx + hx, cy + hy, (1, 0)), (cx + hx, cy + hy, cx - hx, cy + hy, (0, 1)), (cx - hx, cy + hy, cx - hx, cy - hy, (-1, 0))):
            facade(b, fine, np.array([ax, ay]), np.array([bx - ax, by - ay]), z - 1.2, top, np.array(n), STONE, 2.6, .95, .55)
        for q in (-1, 1):
            p = [(cx + q * hx, cy - hy, top), (cx + q * hx, cy + hy, top), (cx + q * hx, cy, ridge)]
            b.quad(STONE, p, [(v[1] / 5, -v[2] / 5) for v in p], (q, 0, 0), .9)
            for k in range(2):
                o0, o1 = (hy + .6) * (1 - k / 2), (hy + .6) * (1 - (k + 1) / 2)
                zz = lambda o: ridge - (ridge - top) * o / hy
                b.grid(HOUSE, (cx - hx - .4, cy + q * o0, zz(o0)), (2 * hx + .8, 0, 0), (0, q * (o1 - o0), zz(o1) - zz(o0)), 6 if fine else 1, 1, lambda s, w: band("snowy" if k else "slate", s * 2.2, 1 - w), (0, q * (ridge - top), hy), lambda s, w: 1.0)
            for k in range(4):
                x = cx - hx + (k + .5) * hx / 2
                b.quad(HOUSE, [(x + .75 * q, cy + q * (hy + .05), z + 2.2), (x - .75 * q, cy + q * (hy + .05), z + 2.2), (x - .75 * q, cy + q * (hy + .05), z + 5.6), (x + .75 * q, cy + q * (hy + .05), z + 5.6)], [cell("glass", *w) for w in SQ], (0, q, 0), 1.2, glow=.8)
                b.box(STONE, (x + hx / 4, cy + q * (hy + .4), z + 2.2), (.35, 0, 0), (0, .45, 0), (0, 0, 3), lambda s, w: (s * .2, w * 1.2), "xXyYZ" if fine else "xXyY", .8)
        b.quad(HOUSE, [(cx - hx - .08, cy + 1.3, z - .1), (cx - hx - .08, cy - 1.3, z - .1), (cx - hx - .08, cy - 1.3, z + 3.6), (cx - hx - .08, cy + 1.3, z + 3.6)], [cell("door", *w) for w in SQ], (-1, 0, 0), 1.0)
        b.quad(HOUSE, [(cx - hx - .08, cy + 1.2, z + 5), (cx - hx - .08, cy - 1.2, z + 5), (cx - hx - .08, cy - 1.2, z + 9.5), (cx - hx - .08, cy + 1.2, z + 9.5)], [cell("glass", *w) for w in SQ], (-1, 0, 0), 1.2, glow=.8)
    block(cx, cy, 0, hx, hy)
    lot.covers.append((cx, cy, 1, 0, hx, hy, top))
    SHADES.append(lot.covers[0])
    LOTS.append(lot)
    turret(cx + hx - 1, cy + hy + 1.5, 2.6, z + 15, 9, 8, [(math.pi, z + 11), (math.pi / 2, z + 11), (-1.0, z + 12)], "dark")
    lamp(cx - hx - .35, cy - 1.9, z + 2.6)
    lamp(cx - hx - .35, cy + 1.9, z + 2.6)


def smithy():
    """Offene Schmiede: Dach auf Pfosten, Esse mit Abzug."""
    x, y = SMITHY
    z = float(ground_at(x, y))
    lot = Lot()
    ox, oy = x - 1.6, y - 1.2
    SQ = ((0, 1), (1, 1), (1, 0), (0, 0))
    for b, fine in ((lot.near, True), (lot.far, False)):
        for sx in (-1, 1):
            for sy in (-1, 1):
                b.box(HOUSE, (ox + sx * 3, oy + sy * 2.6, z + 1.5), (.13, 0, 0), (0, .13, 0), (0, 0, 1.7), lambda s, w: cell("beam", s, w), "xXyY", .9)
        for q in (-1, 1):
            b.grid(HOUSE, (ox - 3.5, oy + q * 3.3, z + 2.8), (7, 0, 0), (0, -q * 3.3, 2.1), 3 if fine else 1, 1, lambda s, w: band("snowy", s * .75, 1 - w), (0, q * 2.1, 3.3), lambda s, w: 1.0)
            b.grid(HOUSE, (ox - 3.5, oy + q * 3.3, z + 2.75), (7, 0, 0), (0, -q * 3.3, 2.1), 3 if fine else 1, 1, lambda s, w: band("plank", s * 1.2, 1 - w), (0, -q * 2.1, -3.3), lambda s, w: .7)
        b.box(RUBBLE, (ox - 2.1, oy, z + .5), (.8, 0, 0), (0, 1.1, 0), (0, 0, .55), lambda s, w: (s * .4, w * .25), "xXyYZ", .8)
        b.box(RUBBLE, (ox - 2.4, oy, z + 3.6), (.42, 0, 0), (0, .5, 0), (0, 0, 2.3), lambda s, w: (s * .2, w * 1.1), "xXyY", .75)
    block(ox - 2.1, oy, 0, .8, 1.1, 1.1)
    for sx in (-1, 1):
        for sy in (-1, 1):
            block(ox + sx * 3, oy + sy * 2.6, 0, .16, .16, 3)
    LOTS.append(lot)
    lamp(ox - 2.0, oy, z + 1.15, 1.7)


def clutter():
    """Dinge, die fest zur Stadt gehören und kein eigenes Modell brauchen."""
    WELL, BARRELS, CRATES, BENCH, TROUGH, WOODPILE = 6, 7, 8, 9, 11, 12
    for x, y, yaw, kind in SITES:
        z = float(ground_at(x, y))
        c, s = math.cos(yaw), math.sin(yaw)
        X, Y = np.array([c, s, 0]), np.array([-s, c, 0])
        o = np.array([x, y, z])
        lot = Lot()
        r = np.random.default_rng(int(x * 97 + y * 31))
        for b, fine in ((lot.near, True), (lot.far, False)):
            def drum(p, rad, h, tex="plank", n=8, cap="beam"):
                n = n if fine else 5
                for i in range(n):
                    a0, a1 = 2 * math.pi * i / n, 2 * math.pi * (i + 1) / n
                    u0, u1 = np.array([math.cos(a0), math.sin(a0), 0]), np.array([math.cos(a1), math.sin(a1), 0])
                    for (k0, h0), (k1, h1) in ((((.86, 0), (1, .5)), ((1, .5), (.86, 1))) if fine else (((.92, 0), (.92, 1)),)):
                        b.quad(HOUSE if tex == "plank" else tex, [p + u0 * rad * k0 + (0, 0, h * h0), p + u1 * rad * k0 + (0, 0, h * h0), p + u1 * rad * k1 + (0, 0, h * h1), p + u0 * rad * k1 + (0, 0, h * h1)],
                               [band("plank", i * .04 + a, w) for a, w in ((0, 1 - h0), (.04, 1 - h0), (.04, 1 - h1), (0, 1 - h1))] if tex == "plank" else [(i * .2, .2), (i * .2 + .2, .2), (i * .2 + .2, 0), (i * .2, 0)], u0 + u1, .8)
                    b.quad(HOUSE, [p + (0, 0, h * .98), p + u0 * rad * .86 + (0, 0, h * .98), p + u1 * rad * .86 + (0, 0, h * .98)], [cell(cap, .5, .5), cell(cap, .5 + u0[0] * .5, .5 + u0[1] * .5), cell(cap, .5 + u1[0] * .5, .5 + u1[1] * .5)], (0, 0, 1), .95)
            wood = lambda s_, t_: band("plank", s_ * .16, t_)
            if kind == WELL:
                drum(o, 1.0, .95, RUBBLE, 10, "dark")
                for q in (-1, 1):
                    b.box(HOUSE, o + X * q * .95 + (0, 0, 1.5), X * .08, Y * .08, (0, 0, .9), lambda s_, t_: cell("beam", s_, t_), "xXyY", .9)
                    b.quad(HOUSE, [o - X * 1.3 + Y * q * .9 + (0, 0, 2.2), o + X * 1.3 + Y * q * .9 + (0, 0, 2.2), o + X * 1.3 + (0, 0, 2.95), o - X * 1.3 + (0, 0, 2.95)], [band("snowy", *t) for t in ((0, .6), (.27, .6), (.27, 0), (0, 0))], Y * q * .7 + (0, 0, .9), 1.0, True)
                b.box(HOUSE, o + (0, 0, 1.9), X * .95, Y * .09, (0, 0, .09), lambda s_, t_: cell("beam", s_, t_), "yYZz", .8)
            elif kind == BARRELS:
                for i, (u, v) in enumerate(((0, 0), (.75, .15), (.3, -.7))):
                    drum(o + X * u + Y * v, .34, .92)
                drum(o + X * .36 + Y * -.1 + (0, 0, .92), .33, .88)
            elif kind == CRATES:
                for u, v, w, h, t in ((0, 0, .42, 0, .1), (.95, .1, .36, 0, .5), (.2, -.05, .33, .84, .4), (-.2, .9, .38, 0, .9)):
                    a_ = X * math.cos(t) + Y * math.sin(t)
                    e_ = np.cross((0, 0, 1), a_)
                    b.box(HOUSE, o + X * u + Y * v + (0, 0, h + w), a_ * w, e_ * w, (0, 0, w), wood, "xXyYZ", .95)
            elif kind == BENCH:
                b.box(HOUSE, o + (0, 0, .45), X * .9, Y * .2, (0, 0, .05), wood, "xXyYZ", .95)
                for q in (-1, 1):
                    b.box(HOUSE, o + X * q * .7 + (0, 0, .2), X * .06, Y * .17, (0, 0, .2), wood, "xXyY", .7)
            elif kind == TROUGH:
                b.box(HOUSE, o + (0, 0, .35), X * 1.0, Y * .36, (0, 0, .35), wood, "xXyY", .85)
                b.quad(HOUSE, [o - X - Y * .36 + (0, 0, .66), o + X - Y * .36 + (0, 0, .66), o + X + Y * .36 + (0, 0, .66), o - X + Y * .36 + (0, 0, .66)], [cell("dark", *t) for t in ((.2, .1), (.4, .1), (.4, .2), (.2, .2))], (0, 0, 1), 1.2)
            elif kind == WOODPILE:
                for lay in range(4 if fine else 2):
                    k = 1 if fine else 2
                    b.box(HOUSE, o + (0, 0, .16 * k + lay * .32 * k), X * (.95 - lay * .08), Y * .4, (0, 0, .16 * k), lambda s_, t_: cell("beam", s_, t_), "xXyYZ", .8 + .1 * (lay % 2))
                b.quad(HOUSE, [o - X * .8 - Y * .45 + (0, 0, 1.33), o + X * .8 - Y * .45 + (0, 0, 1.33), o + X * .8 + Y * .45 + (0, 0, 1.33), o - X * .8 + Y * .45 + (0, 0, 1.33)], [cell("snow", *t) for t in ((0, 0), (1, 0), (1, 1), (0, 1))], (0, 0, 1), 1.0)
        size = {0: (1.3, .8), 1: (1.6, .9), 2: (.45, .3), 3: (.35, .35), 4: (.6, .6), 6: (1.05, 1.05), 7: (.75, .7), 8: (.75, .75), 9: (.9, .25), 11: (1.0, .4), 12: (.95, .45)}.get(int(kind))
        if size:
            shift = X * .35 if kind in (7, 8) else X * 0
            block(x + shift[0], y + shift[1], yaw, *size, 1.2)
        if kind == 3:
            lamp(x, y, z + 1.15, 1.6)
        if kind == 0:
            lamp(x + .2, y, z + 2.0, 1.1)
        if kind == 5:
            lamp(x, y, z + 5.2, 1.5)
        if lot.near.part:
            LOTS.append(lot)
    # Bögen über den engen Gassen
    made = []
    for s in STREETS[2:]:
        for a, b_ in zip(s, s[1:]):
            for t in np.arange(.15, .95, .1):
                p = np.array(a[:2]) * (1 - t) + np.array(b_[:2]) * t
                w = a[2] * (1 - t) + b_[2] * t
                if w > 3.75 or any(np.hypot(*(p - q)) < 17 for q in made) or any(math.hypot(p[0] - q[0], p[1] - q[1]) < q[2] + 3 for q in SQUARES):
                    continue
                d = np.array(b_[:2]) - a[:2]
                d /= np.hypot(*d)
                n = np.array([-d[1], d[0]])
                hits = [any(overlap(corners((*(p + n * q * (w / 2 + .7)), math.atan2(n[1], n[0]), .15, .5)), corners(h)) for h in HOUSES) for q in (-1, 1)]
                if not all(hits):
                    continue
                made.append(p)
                z = float(ground_at(*p))
                lot = Lot()
                R = w / 2 + .55
                for b, fine in ((lot.near, True), (lot.far, False)):
                    m = 6 if fine else 3
                    arc = [(-R * math.cos(math.pi * k / m), 3.1 + .9 * math.sin(math.pi * k / m)) for k in range(m + 1)]
                    for k in range(m):
                        (u, h), (v, g) = arc[k], arc[k + 1]
                        U, V = p + n * u, p + n * v
                        for q in (-1, 1):
                            e = d * q * .45
                            b.quad(RUBBLE, [(*(U + e), z + h), (*(V + e), z + g), (*(V + e), z + 4.7), (*(U + e), z + 4.7)], [(u / 4, .4), (v / 4, .4), (v / 4, 0), (u / 4, 0)], (*(d * q), 0), .8)
                        b.quad(RUBBLE, [(*(U - d * .45), z + h), (*(U + d * .45), z + h), (*(V + d * .45), z + g), (*(V - d * .45), z + g)], [(0, 0), (.2, 0), (.2, .3), (0, .3)], (0, 0, -1), .45)
                    b.quad(HOUSE, [(*(p - n * R - d * .5), z + 4.72), (*(p + n * R - d * .5), z + 4.72), (*(p + n * R + d * .5), z + 4.72), (*(p - n * R + d * .5), z + 4.72)], [cell("snow", *t_) for t_ in ((0, 0), (1, 0), (1, 1), (0, 1))], (0, 0, 1), 1.0)
                LOTS.append(lot)
    print(f"{len(made)} Bögen über den Gassen")


# ------------------------------------------------------------------- Licht

def lit(points, normals, lamps, shades, skip=.45):
    """Fackelschein je Punkt, 0..1, mit Schatten der Häuser und Mauern."""
    out = np.zeros(len(points))
    for x, y, z, size in lamps:
        R = 7.5 + 4.5 * size
        d = points - (x, y, z)
        r2 = (d ** 2).sum(1)
        near = np.nonzero(r2 < R * R)[0]
        if not len(near):
            continue
        r = np.sqrt(r2[near]) + 1e-6
        facing = np.clip(.30 - .85 * (d[near] * normals[near]).sum(1) / r, 0, 1)
        k = (1 - r2[near] / R ** 2) ** 2 * (.62 + .30 * size) * facing * (1 / (.55 + .06 * r2[near] / size))
        k = np.minimum(k, 1.3)
        o, e = np.array([x, y]), points[near][:, :2]
        for (sx, sy, c, s, a, b, top) in shades:
            if math.hypot(sx - x, sy - y) > R + math.hypot(a, b) or top < z - .5:
                continue
            q = o - (sx, sy)
            u0, v0 = q[0] * c + q[1] * s, q[1] * c - q[0] * s
            du, dv = (e[:, 0] - x) * c + (e[:, 1] - y) * s, (e[:, 1] - y) * c - (e[:, 0] - x) * s
            lo, hi = np.zeros(len(e)), np.ones(len(e))
            for p0, dp, h in ((u0, du, a - .06), (v0, dv, b - .06)):
                dp = np.where(np.abs(dp) < 1e-6, 1e-6, dp)
                t0, t1 = (-h - p0) / dp, (h - p0) / dp
                lo, hi = np.maximum(lo, np.minimum(t0, t1)), np.minimum(hi, np.maximum(t0, t1))
            zz = z + (points[near][:, 2] - z) * (lo + hi) / 2
            k = np.where((hi - lo) * r > skip * (1 + 0 * zz), np.where(zz < top, k * .06, k), k)
        out[near] += k
    return 1 - np.exp(-out * 1.15)


def bake(b):
    """Netz mit Licht als Bytes. Alpha: Fackeln. RGB: Eigenfarbe mal Himmelslicht."""
    blob = struct.pack("<I", len(b.part))
    verts = words = 0
    for tex, (v, f) in sorted(b.part.items()):
        p = np.array([q[0] for q in v])
        n = np.array([q[2] for q in v])
        glow = lit(p + n * .06, n, LAMPS, SHADES)
        own = np.array([np.nan if q[4] is None else q[4] for q in v])
        glow = np.where(np.isnan(own), glow, own)
        sky = .70 + .30 * np.clip(n[:, 2], -1, 1) + .28 * np.clip(n @ MOON, 0, 1)
        k = np.clip(np.array([q[3] for q in v]) * sky, 0, 1)
        k = np.where(np.isnan(own), k, np.clip([q[3] for q in v], 0, 1))
        blob += struct.pack("<III", tex, len(v), len(f))
        rec = np.zeros(len(v), dtype=[("p", "<f4", 3), ("t", "<f4", 2), ("c", "<u4")])
        rec["p"], rec["t"] = p, np.array([q[1] for q in v])
        g = np.rint(k * 255).astype("u4")
        rec["c"] = np.rint(glow * 255).astype("u4") << 24 | g << 16 | g << 8 | g
        blob += rec.tobytes()
        first = 0
        for normal, d, strips in f:
            w = [q for s_ in strips for q in (len(s_), *s_)] + [0]
            w += [0] * (len(w) % 2)
            # Jede Wand hat ihre eigenen Punkte, der Reihe nach: abgewandte überspringt das Spiel ganz
            own = {q for s_ in strips for q in s_}
            assert own == set(range(first, first + len(own))), "Wände teilen sich Punkte"
            first += len(own)
            blob += struct.pack("<ffffHH", *normal, d, len(w), len(own)) + np.array(w, "<u2").tobytes()
            words += len(w)
        assert first == len(v), "Punkte ohne Wand"
        verts += len(v)
        assert len(v) < 5000, "Bau zu groß"
    return blob, verts, p


# ------------------------------------------------------------- Zusammenbau

def clearance(X, Y):
    """Abstand jeder Zelle zum nächsten Kasten; Wehrgang und Treppen zählen nicht als Weg."""
    best = np.full(X.shape, 9.0)
    for x, y, c, s, a, b, h, top in BLOCKS:
        u, v = np.abs((X - x) * c + (Y - y) * s) - a, np.abs((Y - y) * c - (X - x) * s) - b
        best = np.minimum(best, np.hypot(np.maximum(u, 0), np.maximum(v, 0)) + np.minimum(np.maximum(u, v), 0))
    for x, y, c, s, a, b, z0, z1 in DECKS:
        u, v = np.abs((X - x) * c + (Y - y) * s) - a, np.abs((Y - y) * c - (X - x) * s) - b
        if y > GATE[1] + .5:
            best = np.where((u < .3) & (v < .3), 0, best)
    return best


def main():
    global Z, RESERVED
    textures()
    X, Y, H, n1, n2, n3 = terrain()
    # Plätze unter festen Bauten eben machen
    for (x, y), a, b in (((HALL[0], HALL[1]), HALL_SIZE[0] + 2, HALL_SIZE[1] + 2), (CHURCH, CHURCH_SIZE[0] + 1.5, CHURCH_SIZE[1] + 1.5), (SMITHY, 5, 4)):
        w = smooth(4, 0, np.maximum(np.abs(X - x) - a, np.abs(Y - y) - b))
        H = H * (1 - w) + H[int(y / CELL), int(x / CELL)] * w
    Z = np.rint((H + 16) * 512) / 512 - 16
    RESERVED = [corners((*CHURCH, 0, CHURCH_SIZE[0] + .6, CHURCH_SIZE[1] + 1)), corners((CHURCH[0] + 9, CHURCH[1] + 7, 0, 3, 3)), corners((*SMITHY, 0, 5.5, 4.6))]
    for x, y, yaw, kind in SITES:
        RESERVED.append(corners((x, y, yaw, 1.5, 1.3)))
    settle()
    # Ställe, Küche und Wachen im Burghof
    HOUSES.extend([(150 + 9.2 * k, 245.6, math.pi, 4.4, 3.4) for k in range(3)] + [(203.2 - 1.5 * k, 212 + 8.2 * k, math.pi / 2 + .18, 3.8, 3.0) for k in range(2)] + [(122 + 8.4 * k, 210.2, 0, 4, 2.9) for k in range(2)])
    last = []
    for r in HOUSES:
        front, p, floor = house(r)
        if front and all(math.hypot(p[0] - q[0], p[1] - q[1]) > 6.2 for q in last):
            last.append(p)
            lamp(*p, floor + 2.35)
    print(f"{len(HOUSES)} Häuser, {len(last)} Fackeln an ihren Fronten")
    rampart()
    fortress()
    church()
    smithy()
    clutter()
    for x, y in ((92, 222), (100, 245), (140, 246), (170, 206.2), (196, 206.2), (120, 206.2)):
        lamp(x, y, float(ground_at(x, y)) + 2.6)

    # Boden: Pflaster auf den Straßen, sonst Schnee; Licht vom Mond, das Feuer kommt extra
    gx, gy = np.meshgrid(np.arange(N + 1) * CELL, np.arange(N + 1) * CELL)
    road = np.full(X.shape, 99.0)
    for s in STREETS:
        w = np.mean([q[2] for q in s])
        road = np.minimum(road, path_distance(X, Y, [q[:2] for q in s]) - w / 2)
    for x, y, r in SQUARES:
        road = np.minimum(road, np.hypot(X - x, Y - y) - r)
    town = (Y > 97) & (road < 90)
    yard = np.minimum(np.hypot((X - 158) / 1.7, Y - 224) - 15, np.hypot(X - 146, Y - 208) - 8)
    road = np.minimum(road, yard)
    snow = np.clip(smooth(-.9, 1.0, road + (n3 - .5) * 2.2) * .9 + smooth(.55, .7, n2) * .35, 0, 1)
    field = Y < 96
    snow = np.where(field, np.clip(smooth(-.5, 1.6, road + (n3 - .5) * 2.4), .12, 1), snow)
    mud = np.where(field, smooth(4, 0, road), 0)[..., None]
    _, up = A.light(Z, [])
    base = np.clip((.62 + .30 * up)[..., None] * np.array([1.0, 1.0, 1.0]) * (1 + (n2 - .5)[..., None] * .25), 0, 1)
    dark = smooth(3.5, 0, np.minimum(clearance(X, Y), 3.5))[..., None] * .35 * (Y[..., None] > 97)     # an den Wänden dunkler
    # dieselbe Umgebung wie bei den Bauten: im Zeichner kommt die Tageszeit dazu
    ground = np.clip(base * (1 - dark) * (1 - mud * .4), 0, 1)
    top = np.clip(base * (1 - dark * .6) * .96, 0, 1)
    objs = trees(X, Y, n1)
    A.write_map("city", Z, ground, top, snow, np.zeros_like(Z), np.zeros_like(Z), objs, lambda kind, j, i: .8)

    pts = np.stack([gx, gy, Z + .05], -1).reshape(-1, 3)
    glow = lit(pts, np.tile([0, 0, 1.], (len(pts), 1)), LAMPS, SHADES)
    # Zellen des Wegenetzes
    cx, cy = np.meshgrid((np.arange(N) + .5) * CELL, (np.arange(N) + .5) * CELL)
    free = clearance(cx, cy)
    open_ = (free > .5) & (cy > 60) & (cx > 60) & (cx < 230)
    seen = np.zeros_like(open_)
    todo = [(int(158 / CELL), int(150 / CELL))]
    seen[todo[0]] = True
    while todo:
        j, i = todo.pop()
        for dj, di in ((0, 1), (1, 0), (0, -1), (-1, 0)):
            a, b = j + dj, i + di
            if 0 <= a < N and 0 <= b < N and open_[a, b] and not seen[a, b]:
                seen[a, b] = True
                todo.append((a, b))
    for name in ("PATH", "TALKS", "FOLK", "SQUARES", "STAIR"):
        for q in rows(name):
            for x, y in ((q[0], q[1]), (q[2], q[3])) if name == "FOLK" else ((q[0], q[1]),):
                j, i = int(y / CELL), int(x / CELL)
                assert seen[max(j - 2, 0):j + 3, max(i - 2, 0):i + 3].any(), f"{name}: {x}, {y} ist nicht erreichbar"
    for s in STREETS[1:]:
        for a, b in zip(s, s[1:]):
            for t in np.linspace(0, 1, 12):
                x, y = a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t
                j, i = int(y / CELL), int(x / CELL)
                assert seen[j - 1:j + 2, i - 1:i + 2].any(), f"Gasse bei {x:.0f}, {y:.0f} ist versperrt"
    # Kästen je Kachel von acht Zellen
    tile, m = 8 * CELL, N // 8
    first, lst = [], []
    for j in range(m):
        for i in range(m):
            first.append(len(lst))
            q = np.array([(i * tile - 1.5, j * tile - 1.5), (i * tile + tile + 1.5, j * tile - 1.5), (i * tile + tile + 1.5, j * tile + tile + 1.5), (i * tile - 1.5, j * tile + tile + 1.5)])
            for k, (x, y, c, s, a, b, h, top) in enumerate(BLOCKS):
                if math.hypot(x - q[:, 0].mean(), y - q[:, 1].mean()) < math.hypot(a, b) + tile and overlap(q, corners((x, y, math.atan2(s, c), a, b))):
                    lst.append(k)
    first.append(len(lst))
    first += [0] * (len(first) % 2)
    lst += [0] * (len(lst) % 2)
    head = struct.pack("<4sIIIIIII", b"SPC1", len(BLOCKS), len(DECKS), len(lst), len(LAMPS), len(LOTS), sum(len(q.covers) for q in LOTS), N)
    body = np.array(BLOCKS, "<f4").tobytes() + np.array(DECKS, "<f4").tobytes() + np.array(first, "<u2").tobytes() + np.array(lst, "<u2").tobytes()
    body += seen.astype("u1").tobytes() + np.rint(glow * 255).astype("u1").tobytes()
    body += b"\0" * (-len(body) % 4) + np.array(LAMPS, "<f4").tobytes()
    at = len(head) + len(body) + len(LOTS) * 40 + sum(len(q.covers) for q in LOTS) * 28
    table, covers, blobs = b"", [], []
    count = [0, 0]
    for q in LOTS:
        a, va, _ = bake(q.near)
        b, vb, _ = bake(q.far)
        p = np.concatenate([np.array([e[0] for e in v]) for v, f in q.near.part.values()])
        table += struct.pack("<6fIIII", *p.min(0), *p.max(0), at, at + len(a), len(covers), len(q.covers))
        covers += q.covers
        blobs += [a, b]
        at += len(a) + len(b)
        count[0] += va
        count[1] += vb
    data = head + body + table + np.array(covers, "<f4").tobytes() + b"".join(blobs)
    (A.OUT / "city.dat").write_bytes(data)
    print(f"Stadt: {len(LOTS)} Bauten, {len(LAMPS)} Fackeln, {len(BLOCKS)} Kästen, {count[0]} Punkte nah, {count[1]} fern, {len(data) // 1024} KB")
    plan(road, free, glow.reshape(N + 1, N + 1))


def trees(X, Y, n1):
    objs, put = [], []
    for _ in range(9000):
        x, y = rng.uniform(8, SIZE - 8, 2)
        out = max(66 - x, x - 222, y - 262, 12 - y)
        if out < 0 or (out < 6 and rng.random() < .6) or any((x - a) ** 2 + (y - b) ** 2 < 19 for a, b in put):
            continue
        put.append((x, y))
        objs.append((11, x, y, float(ground_at(x, y)), rng.uniform(0, 6.28), rng.uniform(.7, 1.3)))
        if len(objs) > 520:
            break
    return objs


def plan(road, free, glow):
    """Übersichtsbild für die Prüfung."""
    k = 6
    im = Image.new("RGB", (int(SIZE * k), int(SIZE * k)), (28, 32, 44))
    d = ImageDraw.Draw(im)
    g = Image.fromarray(np.dstack([40 + glow * 210, 44 + glow * 130, 60 + glow * 50]).clip(0, 255).astype("u1")).resize(im.size, Image.BILINEAR)
    im.paste(g)
    for h in HOUSES:
        d.polygon([(x * k, y * k) for x, y in corners(h)], fill=(110, 84, 62), outline=(20, 16, 12))
    for x, y, c, s, a, b, *_ in BLOCKS[len(HOUSES):]:
        d.polygon([(p * k, q * k) for p, q in corners((x, y, math.atan2(s, c), a, b))], outline=(200, 200, 210))
    for x, y, z, size in LAMPS:
        d.ellipse([x * k - 4, y * k - 4, x * k + 4, y * k + 4], fill=(255, 190, 60))
    im.transpose(Image.FLIP_TOP_BOTTOM).crop((60 * k, 20 * k, 230 * k, 240 * k)).save(A.PREVIEW / "stadtplan.png")


if __name__ == "__main__":
    main()
