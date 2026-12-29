#!/usr/bin/env python3
"""Stufenpyramide von Kapitel 2 und ihr Stein.

    python3 tools/make_pyramid.py romdisk

Schreibt stone.tex, je Seite ein Netz (pyr_s, pyr_e, pyr_n, pyr_w), die Treppe
nah und fern (stairs0, stairs1), das Tor auf der Spitze (gate) und die Säule
(pillar). Maße aus src/valley.h; Mound in src/world.cpp rechnet mit denselben.
Licht und Schatten der Sonne stecken in den Punktfarben.
"""
import math
import struct

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

import make_assets as A
from make_valley import BASE, FLOOR, FOOT, HIGH, PX, PY, STAIR, TIERS, TOP, mound

A.PREVIEW = A.OUT.parent / "preview"
STONE, TILE = 14, 5.12                  # Nummer in MESH_MAT, Meter je Kachel
WALL, FRIEZE, FLAG = (.004, .456), (.484, .716), (.754, .996)       # Streifen des Blatts
TIERS = int(TIERS)
RISE = HIGH / TIERS
half = lambda k: BASE - (BASE - TOP) * k / (TIERS - 1)
SLOPE = HIGH / (PY - TOP - FOOT)
CHEEK = STAIR + 1.1                     # Außenkante der Treppenwange
rng = np.random.default_rng(26)


# ---------------------------------------------------------------- Stein

def stone():
    n = 512
    big = 2048
    k = big // n
    h = Image.new("L", (big, big), 0)
    d = ImageDraw.Draw(h)
    tone = Image.new("L", (big, big), 128)
    dt = ImageDraw.Draw(tone)

    def block(x0, y0, x1, y1, gap=7, r=16):
        lift, shade = int(rng.integers(150, 215)), int(rng.integers(88, 168))
        for o in (0, big, -big):
            d.rounded_rectangle((x0 + o + gap, y0 + gap, x1 + o - gap, y1 - gap), r, fill=lift)
            dt.rectangle((x0 + o, y0, x1 + o, y1), fill=shade)

    def rows(y0, y1, count, widths):
        ys = np.linspace(y0, y1, count + 1).astype(int)
        for a, b in zip(ys, ys[1:]):
            x = int(rng.integers(0, 260))
            end = x + big
            while x < end:
                w = int(rng.integers(*widths))
                if end - x - w < widths[0]:
                    w = end - x
                block(x, a, x + w, b)
                x += w
    rows(0, int(.47 * big), 5, (230, 470))
    rows(int(.74 * big), big, 2, (240, 400))
    # Fries: Rahmen, Mäander, dazwischen Raptoren, Sonnen und Schädel
    y0, y1 = int(.47 * big), int(.74 * big)
    d.rectangle((0, y0, big, y1), fill=95)
    for y in (y0 + 8, y1 - 48):
        d.rectangle((0, y, big, y + 40), fill=205)
    step = big // 32
    for i in range(32):
        x, y = i * step, y0 + 66
        d.line([(x, y + 34), (x + step * .5, y + 34), (x + step * .5, y), (x + step, y), (x + step, y + 34)], fill=215, width=13)
    c = (y0 + y1) // 2 + 34

    def raptor(x, s, m):
        P = lambda *q: [(x + m * a * s, c + b * s) for a, b in q]
        d.polygon(P((-125, -18), (-60, -8), (-22, -26), (22, -40), (38, -78), (60, -92), (100, -82), (104, -70), (66, -64), (52, -30), (30, 0), (12, 16), (-24, 14), (-60, 6)), fill=225)
        d.line(P((8, 6), (30, 36), (10, 62), (34, 74)), fill=225, width=int(13 * s), joint="curve")
        d.line(P((-14, 8), (-34, 34), (-14, 60), (-40, 76)), fill=225, width=int(13 * s), joint="curve")
        d.line(P((34, -14), (58, 0), (76, -10)), fill=225, width=int(9 * s), joint="curve")
        d.ellipse(P((70, -86), (78, -78)) if m > 0 else P((78, -86), (70, -78)), fill=60)

    def sun(x):
        for a in np.arange(0, 2 * math.pi, math.pi / 6):
            d.line([(x + 62 * math.cos(a), c + 62 * math.sin(a)), (x + 96 * math.cos(a), c + 96 * math.sin(a))], fill=225, width=15)
        for r, v in ((56, 225), (42, 95), (28, 225), (12, 80)):
            d.ellipse((x - r, c - r, x + r, c + r), fill=v)

    def skull(x):
        d.ellipse((x - 62, c - 92, x + 62, c + 28), fill=225)
        d.rectangle((x - 36, c + 10, x + 36, c + 84), fill=225)
        for q in (-1, 1):
            d.ellipse((x + q * 28 - 19, c - 42, x + q * 28 + 19, c - 2), fill=50)
        d.polygon([(x, c - 4), (x - 11, c + 20), (x + 11, c + 20)], fill=50)
        for q in range(-3, 4):
            d.line([(x + q * 10, c + 42), (x + q * 10, c + 80)], fill=70, width=4)
    for i, what in enumerate((lambda x: raptor(x, 1, 1), sun, lambda x: raptor(x, 1, -1), skull) * 2):
        what(int((i + .5) * big / 8))
    for i in range(8):
        d.rectangle((i * big // 8 - 7, y0 + 120, i * big // 8 + 7, y1 - 60), fill=190)

    raw = np.asarray(h).astype(float) / 255
    soft = np.asarray(h.filter(ImageFilter.GaussianBlur(5))).astype(float) / 255
    g = np.asarray(A.art("cliff").convert("L").resize((big // 2, big // 2), Image.LANCZOS)).astype(float) / 255
    g = np.tile(g, (2, 2))
    g = g - np.asarray(Image.fromarray((g * 255).astype("u1")).filter(ImageFilter.GaussianBlur(60))) / 255
    chip = np.repeat(np.repeat(A.noise(512, 24, 61, 5), k, 0), k, 1)
    height = soft * 1.0 + g * .55 - .35 * A.smooth(.62, .8, chip) * (soft > .4)
    gy, gx = np.gradient(height)
    light = np.clip(1 + (gx * 6.5 + gy * 9.5), .35, 1.7)          # Licht von links oben
    dip = np.asarray(Image.fromarray((np.clip(raw, 0, 1) * 255).astype("u1")).filter(ImageFilter.GaussianBlur(16))) / 255
    ao = np.clip(.55 + .85 * (soft - dip) + .5 * dip, .35, 1.15)
    t = np.asarray(tone.filter(ImageFilter.GaussianBlur(3))).astype(float)[..., None] / 128
    big_n, fine = (np.repeat(np.repeat(A.noise(512, p, s, 5), k, 0), k, 1)[..., None] for p, s in ((5, 62), (30, 63)))
    base = np.array([.72, .635, .50]) * (.80 + .20 * t) * (1 + g[..., None] * .9)
    base = base * (1 - .30 * A.smooth(.5, .8, big_n)) + np.array([.30, .34, .17]) * .8 * A.smooth(.56, .80, big_n * .6 + fine * .5) * (.5 + .5 * (1 - soft[..., None]))
    row = (np.arange(big)[:, None, None] >= y0) & (np.arange(big)[:, None, None] < y1)
    ochre = np.array([.52, .17, .09]) * (.8 + .5 * fine)
    worn = A.smooth(.60, .42, fine) * row
    base = base * (1 - .75 * worn * (soft[..., None] < .55)) + ochre * .75 * worn * (soft[..., None] < .55)
    a = np.clip(base * (light * ao)[..., None], 0, 1)
    A.texture("stone", Image.fromarray((a * 255).astype("u1")).resize((n, n), Image.LANCZOS), 0, vq=True)


# ------------------------------------------------------------------ Netze

GATE = [((PX - 3.5, 357.5), (.75, .8), 8.2), ((PX + 3.5, 357.5), (.75, .8), 8.2)]       # Pfosten des Tors
PLAT = FLOOR + HIGH


def blocked(x, y, z):
    b = mound(x, y) > z
    # Treppenwangen
    dx = np.abs(x - PX)
    b |= (dx > STAIR) & (dx < CHEEK) & (y > FOOT) & (y < PY - TOP) & (z < FLOOR + (y - FOOT) * SLOPE + .55)
    for (gx, gy), (a, c), h in GATE:
        b |= (np.abs(x - gx) < a) & (np.abs(y - gy) < c) & (z < PLAT + h)
    return b


def light(P, N):
    """Sonne mit Schatten, dazu offener Himmel, je Punkt."""
    P, N = np.array(P, float), np.array(N, float)
    o = P + N * np.where(np.abs(N[:, 2:]) < .5, .48, .12) + np.array([0, 0, .04])     # vor die geneigte Mauer
    s = A.SUN / np.linalg.norm(A.SUN)
    lit = np.ones(len(P), bool)
    for t in np.arange(.1, 40, .35):
        q = o + s * t
        lit &= ~blocked(*q.T)
    rays = rng.standard_normal((40, 3))
    rays /= np.linalg.norm(rays, axis=1)[:, None]
    open_, all_ = np.zeros(len(P)), np.zeros(len(P))
    for r in rays:
        c = np.maximum(N @ r, 0)
        free = np.ones(len(P), bool)
        for t in (.15, .4, .8, 1.4, 2.2, 3.4, 5):
            q = o + r * t
            free &= ~(blocked(*q.T) | (q[:, 2] < FLOOR))
        w = c * (1.1 + .5 * r[2])
        open_ += w * free
        all_ += w
    ao = open_ / np.maximum(all_, 1e-6)
    sun = lit * np.maximum(N @ s, 0)
    return np.clip(np.array([1.18, .92, .62]) * sun[:, None] * 1.25 + np.array([.50, .52, .60]) * (.25 + .75 * ao[:, None]) + np.array([.08, .06, .03]) * ao[:, None], 0, 1)


class Rows:
    """Streifen aus zwei Punktreihen, Licht am Ende für alle zusammen."""

    def __init__(self):
        self.p, self.n, self.uv, self.k, self.s = [], [], [], [], []

    def row(self, a, b, n, va, vb, ca=1.0, cb=1.0, us=None):
        at = len(self.p)
        for i, (p, q) in enumerate(zip(a, b)):
            along = us[i] if us is not None else (p[0] - PX + p[1] - PY) / TILE if abs(n[2]) > .5 or abs(n[0]) + abs(n[1]) == 0 else ((p[0] - PX) if abs(n[1]) > abs(n[0]) else (p[1] - PY)) / TILE
            self.p += [p, q]
            self.n += [n, n]
            self.uv += [(along, va), (along, vb)]
            self.k += [ca, cb]
        self.s.append(list(range(at, at + 2 * len(a))))

    def save(self, name):
        c = light(self.p, self.n) * np.array(self.k)[:, None]
        words = [w for s in self.s for w in [len(s), *s]] + [0]
        words += [0] * (len(words) & 1)
        out = struct.pack("<4sIIIII", b"SPM1", 1, STONE, 0, len(self.p), 1 << 31 | len(words))
        for (x, y, z), (u, v), q in zip(self.p, self.uv, np.clip(c, 0, 1)):
            r, g, b = (int(e * 255) for e in q)
            out += struct.pack("<fffffI", x, y, z, u, v, 0xff000000 | r << 16 | g << 8 | b)
        out += struct.pack(f"<{len(words)}H", *words)
        assert len(self.p) < 5000, name
        (A.OUT / f"{name}.msh").write_bytes(out + b"\0" * (-len(out) % 4))
        print(f"Modell {name}: {len(self.p)} Punkte, {sum(len(s) - 2 for s in self.s)} Dreiecke")

    def box(self, c, s, h, z, band=FRIEZE, us=1.0):
        """Aufrechter Block: vier Seiten und Deckel."""
        for n, a, b in (((0, -1, 0), (-1, -1), (1, -1)), ((1, 0, 0), (1, -1), (1, 1)), ((0, 1, 0), (1, 1), (-1, 1)), ((-1, 0, 0), (-1, 1), (-1, -1))):
            e = [(c[0] + q[0] * s[0], c[1] + q[1] * s[1]) for q in (a, b)]
            w = us * math.dist(*e) / TILE
            self.row([(*q, z + h) for q in e], [(*q, z) for q in e], n, *band, 1, .9, [0, w])
        self.row([(c[0] - s[0], c[1] + s[1], z + h), (c[0] + s[0], c[1] + s[1], z + h)], [(c[0] - s[0], c[1] - s[1], z + h), (c[0] + s[0], c[1] - s[1], z + h)], (0, 0, 1), FLAG[0], FLAG[1])


def side(name, turn):
    """Eine Seite; `turn` dreht die Seite nach -y viermal um 90 Grad."""
    c, s = (1, 0, -1, 0)[turn], (0, 1, 0, -1)[turn]
    R = lambda p: (PX + p[0] * c - p[1] * s, PY + p[0] * s + p[1] * c, p[2])
    m = Rows()

    def row(a, b, n, *more):
        nn = (n[0] * c - n[1] * s, n[0] * s + n[1] * c, n[2])
        us = [p[0] / TILE for p in a]
        m.row([R(p) for p in a], [R(p) for p in b], nn, *more, us=us)
    for k in range(TIERS):
        w, z0, z1 = half(k), FLOOR + k * RISE, FLOOR + (k + 1) * RISE
        inner = half(k + 1) if k + 1 < TIERS else 0
        spans = [(-w, w)] if turn else [(-w, -CHEEK + .05), (CHEEK - .05, w)]
        for a, b in spans:
            xs = np.linspace(a, b, max(2, int(round((b - a) / 5.6)) + 1))
            at = lambda y, z, e=0: [(np.clip(x, -w - e, w + e) + (e if x == w else -e if x == -w else 0), -(w + y), z) for x in xs]
            lip, neck = z1 - .55, z1 - 1.75
            row(at(-.22, neck, -.22), at(0, z0 - .15), (0, -.998, .05), *WALL)                  # Mauer, leicht geneigt
            row(at(-.20, lip, -.20), at(-.24, neck, -.24), (0, -1, 0), *FRIEZE)
            row(at(.14, lip, .14), at(-.20, lip, -.20), (0, 0, -1), FLAG[0], FLAG[0] + .03)     # Unterseite des Simses
            row(at(.14, z1, .14), at(.14, lip, .14), (0, -1, 0), .88, .975)
            if k + 1 == TIERS:                      # die Plattform liegt beim Tor
                continue
            # Absatz mit Gehrung zur nächsten Seite
            y1 = -(inner - .1)
            mid = -(w + .14 + -y1) / 2
            f = lambda y: [(np.clip(x, y, -y), y, z1) if abs(x) > -y - 1e-6 else (x, y, z1) for x in xs * (1 if len(spans) > 1 else 1)]
            edge = [(p[0], p[1], z1) for p in at(.14, z1, .14)]
            row(f(mid), edge, (0, 0, 1), FLAG[0], FLAG[1])
            row(f(y1), f(mid), (0, 0, 1), FLAG[1], FLAG[0])
    m.save(name)


def stairs():
    y1, run = PY - TOP, PY - TOP - FOOT
    n = int(round(HIGH / .40))
    dy, dz = run / n, HIGH / n
    near, far = Rows(), Rows()
    xs = [PX - STAIR, PX - STAIR * .33, PX + STAIR * .33, PX + STAIR]
    for i in range(n):
        y, z = FOOT + i * dy - dy * .35, FLOOR + i * dz
        v = FLAG[0] + .01 + (i % 5) * .045
        q = .93 + .14 * float(rng.random())
        near.row([(x, y, z + dz) for x in xs], [(x, y + .02, z) for x in xs], (0, -1, 0), v, v + .035, q * 1.12, q * .62)
        near.row([(x, y + dy + .02, z + dz) for x in xs], [(x, y, z + dz) for x in xs], (0, 0, 1), v + .04, v, q * .80, q * 1.12)
    m = 12
    for i in range(m):
        a, b = FOOT + run * i / m, FOOT + run * (i + 1) / m
        za, zb = FLOOR + HIGH * i / m, FLOOR + HIGH * (i + 1) / m
        far.row([(x, b, zb) for x in xs], [(x, a, za) for x in xs], (0, -.594, .804), FLAG[1], FLAG[0], .88, .88)
    # Wangen
    for r in (near, far):
        parts = 12 if r is near else 6
        ys = np.linspace(FOOT - .7, y1 + .25, parts + 1)
        zs = FLOOR + np.clip((ys - FOOT) * SLOPE, 0, HIGH) + .55
        for sgn in (-1, 1):
            a, b = PX + sgn * STAIR, PX + sgn * CHEEK
            r.row([(b, y, z) for y, z in zip(ys, zs)], [(a, y, z) for y, z in zip(ys, zs)], (0, -.594, .804), FLAG[0], FLAG[0] + .1, us=[y / TILE for y in ys])
            r.row([(a, y, z) for y, z in zip(ys, zs)], [(a, y, z - .75) for y, z in zip(ys, zs)], (-sgn, 0, 0), .88, .95, us=[y / TILE for y in ys])
            r.row([(b, y, z) for y, z in zip(ys, zs)], [(b, y, max(z - 5, FLOOR - .2)) for y, z in zip(ys, zs)], (sgn, 0, 0), *WALL, us=[y / TILE for y in ys])
            r.row([(PX + sgn * STAIR, ys[0], zs[0]), (PX + sgn * CHEEK, ys[0], zs[0])], [(PX + sgn * STAIR, ys[0], FLOOR - .2), (PX + sgn * CHEEK, ys[0], FLOOR - .2)], (0, -1, 0), .88, .95, us=[0, .2])
    near.save("stairs0")
    far.save("stairs1")


def gate():
    m = Rows()
    xs, ys = np.linspace(-TOP - .14, TOP + .14, 9), np.linspace(-TOP - .14, TOP + .14, 9)
    for i in range(8):                              # Plattform
        v = FLAG if i & 1 else FLAG[::-1]
        m.row([(PX + x, PY + ys[i + 1], PLAT) for x in xs], [(PX + x, PY + ys[i], PLAT) for x in xs], (0, 0, 1), v[0], v[1], us=[x / TILE for x in xs])
    for c, s, h in GATE:
        m.box(c, (s[0] + .25, s[1] + .25), .7, PLAT, (.88, .975))
        for i in range(3):
            m.box(c, s, 2.3, PLAT + .7 + i * 2.3, FRIEZE, 1.6 if i & 1 else 1.0)
        m.box(c, (s[0] + .22, s[1] + .22), .6, PLAT + 7.6, (.88, .975))
    m.box((PX, 357.5), (5.2, .95), 1.5, PLAT + 8.2, FRIEZE)
    m.box((PX, 357.5), (5.6, 1.15), .5, PLAT + 9.7, (.88, .975))
    m.save("gate")


def pillar():
    """Säule im Ursprung, 3,4 m hoch."""
    global PX, PY
    m = Rows()
    m.box((0, 0), (.62, .62), .45, 0, (.88, .975))
    m.box((0, 0), (.46, .46), 1.25, .45, FRIEZE, 1.3)
    m.box((0, 0), (.46, .46), 1.25, 1.70, FRIEZE, 1.3)
    m.box((0, 0), (.64, .64), .45, 2.95, (.88, .975))
    m.save("pillar")


if __name__ == "__main__":
    stone()
    for k, n in enumerate("senw"):
        side(f"pyr_{n}", k)
    stairs()
    gate()
    pillar()
