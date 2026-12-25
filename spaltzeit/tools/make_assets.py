#!/usr/bin/env python3
"""Erzeugt alle Daten von SPALTZEIT: Insel, Texturen, Modelle, Schrift, Töne.

    python3 tools/make_assets.py romdisk

Alles entsteht aus diesem Skript, es gibt keine fremden Vorlagen. Einzige
Ausnahme ist die Schrift (DejaVu, freie Lizenz). Einheit: Meter, z zeigt nach
oben. Formate stehen in src/world.h und src/assets.h.
"""
import math
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

OUT = Path(sys.argv[1] if len(sys.argv) > 1 else "romdisk")
N = 192            # Zellen je Seite
CELL = 2.5         # Meter
SIZE = N * CELL
rng = np.random.default_rng(1968)
SUN = np.array([-0.55, -0.35, 0.76])
SUN /= np.linalg.norm(SUN)

# Orte der Handlung, dieselben Zahlen stehen in src/story.h
WRECK, RADIO, LOOKOUT = (226, 152), (166, 232), (128, 330)
GORGE, RIFT, LAKE = (300, 400), (310, 455), (300, 290)
PATHS = [[WRECK, (205, 190), RADIO, (150, 280), LOOKOUT],
         [LOOKOUT, (175, 352), (240, 372), GORGE, RIFT],
         [WRECK, (262, 190), (268, 250), (252, 320), (240, 372)]]


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def noise(n, period, seed, octaves=4):
    """Kachelbares Rauschen, 0..1, n x n, `period` Gitterzellen je Seite."""
    r = np.random.default_rng(seed)
    total, amp, norm = np.zeros((n, n)), 1.0, 0.0
    for _ in range(octaves):
        g = r.random((period, period))
        p = np.arange(n) * period / n
        i = p.astype(int)
        f = p - i
        f = f * f * (3 - 2 * f)
        j = (i + 1) % period
        a = g[np.ix_(i, i)] * (1 - f) + g[np.ix_(i, j)] * f
        b = g[np.ix_(j, i)] * (1 - f) + g[np.ix_(j, j)] * f
        total += amp * (a * (1 - f[:, None]) + b * f[:, None])
        norm += amp
        amp *= 0.5
        period = min(period * 2, n)
    return total / norm


def path_distance(px, py, pts):
    best = np.full(np.broadcast(px, py).shape, 1e9)
    for (ax, ay), (bx, by) in zip(pts, pts[1:]):
        dx, dy = bx - ax, by - ay
        t = np.clip(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy), 0, 1)
        best = np.minimum(best, np.hypot(px - ax - t * dx, py - ay - t * dy))
    return best


# ------------------------------------------------------------------ Gelände

def terrain():
    ax = np.arange(N + 1) * CELL
    X, Y = np.meshgrid(ax, ax)            # [y][x]
    def field(period, seed, octaves=4):
        return noise(256, period, seed, octaves)[:N + 1, :N + 1]
    n1, n2, n3 = field(6, 1), field(16, 2), field(40, 3, 2)
    shore = 128 - 105 * ((X - 240) / 200) ** 2 + (n1 - .5) * 26
    d = Y - shore
    land = np.where(d < 0, np.maximum(d * 0.075, -7), 0)
    land += 2.6 * smooth(0, 34, d) + (2.5 + 7 * n1) * smooth(28, 120, d)
    land += (n2 - .5) * 3.0 * smooth(12, 60, d) + (n3 - .5) * 0.7 * smooth(6, 30, d)
    hill = smooth(62, 8, np.hypot(X - LOOKOUT[0], Y - LOOKOUT[1]))
    land += 24 * hill
    # Fluss vom See ins Meer und der See selbst
    river = path_distance(X, Y, [LAKE, (322, 235), (312, 180), (338, 130), (334, 60)])
    lake = np.hypot((X - LAKE[0]) / 1.25, Y - LAKE[1])
    wet = np.maximum(smooth(17, 4, river), smooth(46, 24, lake))
    land = np.where(d > -5, land * (1 - wet) + -0.9 * wet, land)
    # Felswände rundum, dazwischen die Schlucht zum Spalt
    side = np.abs(X - 240 + (n1 - .5) * 34)
    wall = smooth(172, 206, side) * smooth(-70, 20, d + 60)
    wall = np.maximum(wall, smooth(396, 428, Y + (n1 - .5) * 26))
    gorge = path_distance(X, Y, [(296, 385), GORGE, (298, 425), RIFT])
    wall *= smooth(7.5, 17, gorge + (n3 - .5) * 3)
    land += wall * (36 + 22 * n2 + 9 * n3)
    floor = smooth(14, 6, gorge)
    land = land * (1 - floor) + (7.5 + n3) * floor
    # begehbare Pfade: das Gelände folgt einer geglätteten Fassung seiner selbst
    trail = np.min([path_distance(X, Y, p) for p in PATHS], axis=0)
    soft = land.copy()
    for _ in range(24):
        p = np.pad(soft, 1, mode="edge")
        soft = (p[:-2, 1:-1] + p[2:, 1:-1] + p[1:-1, :-2] + p[1:-1, 2:]) / 4
    w = smooth(9, 2.5, trail) * (d > 4) * (1 - smooth(20, 10, gorge))
    land = land * (1 - w) + np.maximum(soft, 0.5) * w
    flat = smooth(15, 7, np.hypot(X - WRECK[0], Y - WRECK[1]))
    land = land * (1 - flat) + land[int(WRECK[1] / CELL), int(WRECK[0] / CELL)] * flat
    return X, Y, land, d, trail, wall, n1, n2, n3


def hat(H, x, y):
    fx, fy = np.clip(x / CELL, 0, N - 1e-4), np.clip(y / CELL, 0, N - 1e-4)
    i, j = int(fx), int(fy)
    u, v = fx - i, fy - j
    return (H[j, i] * (1 - u) + H[j, i + 1] * u) * (1 - v) + (H[j + 1, i] * (1 - u) + H[j + 1, i + 1] * u) * v


# Arten: 0 Palme, 1 Baum, 2 Farn, 3 Fels, 4 Gras, 5 Schachtelhalm, 6 Baum schräg
def place(X, Y, H, d, trail, n1, n2):
    gy, gx = np.gradient(H, CELL)
    slope = np.hypot(gx, gy)
    objs, trunks = [], []

    def scatter(count, kind, ok, gap, lo, hi, solid):
        placed = tries = 0
        while placed < count and tries < count * 25:
            tries += 1
            x, y = rng.uniform(6, SIZE - 6, 2)
            j, i = int(y / CELL), int(x / CELL)
            if not ok(x, y, j, i):
                continue
            if solid and any((x - a) ** 2 + (y - b) ** 2 < gap * gap for a, b in trunks):
                continue
            if solid:
                trunks.append((x, y))
            objs.append((kind, x, y, hat(H, x, y), rng.uniform(0, 2 * math.pi), rng.uniform(lo, hi)))
            placed += 1

    lake = np.hypot((X - LAKE[0]) / 1.25, Y - LAKE[1])
    clear = np.min([np.hypot(X - a, Y - b) for a, b in (WRECK, RADIO, LOOKOUT)], axis=0)
    beach = (H > .8) & (H < 4.2) & (d > 5) & (d < 62) & (slope < .5) & (trail > 3.5) & (clear > 12)
    jungle = (H > 2.2) & (d > 38) & (slope < .8) & (trail > 4.5) & (clear > 12) & (lake > 50)
    dense = jungle & (n2 > .36)
    under = (H > 1.6) & (d > 32) & (slope < .9) & (trail > 2.2) & (clear > 5)
    scatter(170, 0, lambda x, y, j, i: beach[j, i], 4.0, .8, 1.25, True)
    scatter(560, 1, lambda x, y, j, i: dense[j, i], 5.0, .75, 1.35, True)
    scatter(120, 5, lambda x, y, j, i: H[j, i] > .5 and 34 < lake[j, i] < 62 and trail[j, i] > 3, 2.5, .7, 1.3, True)
    scatter(110, 3, lambda x, y, j, i: H[j, i] > -1 and trail[j, i] > 4 and clear[j, i] > 17, 3.0, .5, 1.9, True)
    scatter(4600, 2, lambda x, y, j, i: under[j, i] and n1[j, i] > .3, 0, .7, 1.5, False)
    scatter(3000, 4, lambda x, y, j, i: H[j, i] > 1.3 and d[j, i] > 14 and slope[j, i] < .7 and trail[j, i] > 1.6, 0, .7, 1.4, False)
    return objs


def light(H, objs):
    gy, gx = np.gradient(H, CELL)
    nrm = np.dstack([-gx, -gy, np.ones_like(H)])
    nrm /= np.linalg.norm(nrm, axis=2, keepdims=True)
    lit = np.clip(nrm @ SUN, 0, 1)
    # Schlagschatten der Felsen: ein Strahl zur Sonne je Punkt
    ax = np.arange(N + 1)
    I, J = np.meshgrid(ax, ax)
    open_ = np.ones_like(H)
    for step in range(1, 40):
        x, y = I + SUN[0] / .65 * step, J + SUN[1] / .65 * step
        z = H + SUN[2] / .65 * step * CELL
        xi, yi = np.clip(np.rint(x).astype(int), 0, N), np.clip(np.rint(y).astype(int), 0, N)
        inside = (x >= 0) & (x <= N) & (y >= 0) & (y <= N)
        open_ = np.minimum(open_, np.where(inside, np.clip(1 - (H[yi, xi] - z) / 2.5, 0, 1), 1))
    shade = np.zeros((N + 1, N + 1))
    for kind, x, y, _, _, s in objs:
        if kind in (0, 1, 5):
            r = {0: 1.2, 1: 2.4, 5: .8}[kind] * s
            cx, cy = x / CELL - .8, y / CELL - .5
            i0, j0 = int(cx), int(cy)
            for j in range(max(0, j0 - 4), min(N, j0 + 5) + 1):
                for i in range(max(0, i0 - 4), min(N, i0 + 5) + 1):
                    shade[j, i] += .62 * math.exp(-((i - cx) ** 2 + (j - cy) ** 2) / (r * r))
    sun = lit * open_ * np.exp(-shade)
    return sun, nrm[..., 2]


def world():
    X, Y, H, d, trail, wall, n1, n2, n3 = terrain()
    objs = place(X, Y, H, d, trail, n1, n2)
    sun, up = light(H, objs)
    grass = smooth(18, 38, d + (n2 - .5) * 26) * smooth(1.0, 2.4, H) * smooth(.62, .82, up)
    grass *= .15 + .85 * smooth(1.4, 4.4, trail + (n3 - .5) * 3)
    rock = smooth(.84, .68, up) * smooth(.5, 2, H)
    grass *= 1 - rock
    sand = np.array([.98, .88, .66])
    dirt = np.array([.58, .44, .29])
    t = smooth(24, 60, d)[..., None]
    base = sand * (1 - t) + dirt * t
    base = base * (1 - .45 * smooth(1.0, .05, H)[..., None])      # nasser Sand
    amb, key = np.array([.34, .42, .50]), np.array([.92, .84, .66])
    tint = 1 + (n2 - .5)[..., None] * .5
    lightc = np.clip((amb * (.55 + .45 * up)[..., None] + key * sun[..., None]) * tint, 0, 1.25)
    ground = np.clip(base * lightc, 0, 1)
    top = np.clip(lightc * 1.0, 0, 1)
    hq = np.clip(np.rint((H + 16) * 512), 0, 65535).astype("<u2")
    rec = np.zeros((N + 1, N + 1), dtype=[("h", "<u2"), ("grass", "u1"), ("rock", "u1"), ("g", "u1", 4), ("t", "u1", 4)])
    rec["h"], rec["grass"], rec["rock"] = hq, np.rint(grass * 255), np.rint(rock * 255)
    for name, c in (("g", ground), ("t", top)):
        rec[name][..., :3] = np.rint(c[..., ::-1] * 255)          # b, g, r wie im PVR
        rec[name][..., 3] = 255
    # Pflanzen nach Kacheln von 8 Zellen sortiert
    chunk = lambda o: int(o[2] / (8 * CELL)) * (N // 8) + int(o[1] / (8 * CELL))
    objs.sort(key=chunk)
    first = np.zeros((N // 8) ** 2 + 1, "<u4")
    for o in objs:
        first[chunk(o) + 1] += 1
    first = np.cumsum(first).astype("<u4")
    data = struct.pack("<4sIfI", b"SPW1", N, CELL, len(objs)) + rec.tobytes() + first.tobytes()
    for kind, x, y, z, rot, s in objs:
        j, i = int(y / CELL), int(x / CELL)
        l = float(np.clip(.42 + .75 * sun[j, i], 0, 1)) if kind not in (0, 1, 5) else float(np.clip(.62 + .5 * n1[j, i], 0, 1))
        data += struct.pack("<fffBBBB", x, y, z, kind, int(rot / (2 * math.pi) * 255), int(s * 100), int(l * 255))
    (OUT / "world.bin").write_bytes(data)
    print(f"Insel: {len(objs)} Pflanzen und Felsen, {len(data) // 1024} KB, höchster Punkt {H.max():.0f} m")
    return H


# ----------------------------------------------------------------- Texturen

def twiddle_index(n):
    bits = np.zeros(n, "u4")
    v = np.arange(n, dtype="u4")
    for b in range(12):
        bits |= ((v >> b) & 1) << (2 * b)
    return bits[:, None] | (bits[None, :] << 1)      # [y][x], y liegt unten


def pack(img, fmt):
    a = np.asarray(img.convert("RGBA")).astype("u4")
    r, g, b, al = (a[..., i] for i in range(4))
    if fmt == 0:
        return (r >> 3 << 11 | g >> 2 << 5 | b >> 3).astype("<u2")
    if fmt == 1:
        return ((al > 100).astype("u4") << 15 | r >> 3 << 10 | g >> 3 << 5 | b >> 3).astype("<u2")
    return (al >> 4 << 12 | r >> 4 << 8 | g >> 4 << 4 | b >> 4).astype("<u2")


def texture(name, img, fmt, mip=True):
    """Kopf: Seite, Format (0 565, 1 1555, 2 4444), Mipmaps, Bytes. Dann verschränkte Texel."""
    n = img.width
    assert img.height == n and n & (n - 1) == 0
    levels = []
    size = n
    while True:
        im = img
        if size != n:
            a = np.asarray(img.convert("RGBA")).astype(float)
            k = n // size
            w = a[..., 3:] + .01
            rgb = (a[..., :3] * w).reshape(size, k, size, k, 3).sum((1, 3)) / w.reshape(size, k, size, k, 1).sum((1, 3))
            al = a[..., 3].reshape(size, k, size, k).mean((1, 3))
            if fmt == 1:
                al = al * 1.9            # Blätter bleiben in der Ferne dicht
            im = Image.fromarray(np.dstack([rgb, np.clip(al, 0, 255)]).astype("u1"), "RGBA")
        t = pack(im, fmt)
        flat = np.zeros(size * size, "<u2")
        flat[twiddle_index(size)] = t
        levels.append(flat.tobytes())
        if not mip or size == 1:
            break
        size //= 2
    body = (b"\0" * 6 if mip else b"") + b"".join(reversed(levels))
    body += b"\0" * (-len(body) % 32)
    (OUT / f"{name}.tex").write_bytes(struct.pack("<IIII16x", n, fmt, int(mip), len(body)) + body)
    img.save(PREVIEW / f"{name}.png")


def rgb(arr):
    return Image.fromarray((np.clip(arr, 0, 1) * 255).astype("u1"), "RGB")


def ramp(t, *stops):
    c = np.array(stops, float)
    p = np.clip(t, 0, 1) * (len(c) - 1)
    i = np.minimum(p.astype(int), len(c) - 2)
    return c[i] + (c[i + 1] - c[i]) * (p - i)[..., None]


def blade(dr, x, y, ang, length, width, col, bend=.4):
    pts, back = [], []
    for k in range(9):
        t = k / 8
        a = ang + bend * t * t
        w = width * math.sin(math.pi * min(1, .15 + t * .85)) * .5
        pts.append((x + w * math.sin(a), y - w * math.cos(a)))
        back.append((x - w * math.sin(a), y + w * math.cos(a)))
        x += math.cos(a) * length / 8
        y += math.sin(a) * length / 8
    dr.polygon(pts + back[::-1], fill=col)


def frond_image(w, h, r, base=(70, 120, 34), n=30, thick=.045):
    """Gefiederter Wedel, Stiel unten in der Mitte, wächst nach oben."""
    im = Image.new("RGBA", (w * 4, h * 4), (0, 0, 0, 0))
    dr = ImageDraw.Draw(im)
    W, H = w * 4, h * 4
    for k in range(n):
        t = k / n
        y = H * (.97 - .92 * t)
        length = W * .5 * math.sin(math.pi * (.12 + .84 * t)) ** .7
        for side in (-1, 1):
            g = r.uniform(.72, 1.25)
            col = tuple(int(min(255, c * g)) for c in base) + (255,)
            a = -math.pi / 2 + side * (1.12 - .45 * t)
            blade(dr, W / 2, y, a, length, W * thick, col, side * .35)
    dr.line([(W / 2, H), (W / 2, H * .04)], fill=(150, 140, 70, 255), width=max(2, W // 48))
    return im.resize((w, h), Image.LANCZOS)


def leaf_clump(w, h, r, n=230, tones=((30, 64, 22), (92, 140, 44))):
    im = Image.new("RGBA", (w * 4, h * 4), (0, 0, 0, 0))
    dr = ImageDraw.Draw(im)
    for k in range(n):
        q = k / n
        rad, a = math.sqrt(r.random()) * .43, r.uniform(0, 2 * math.pi)
        x, y = w * 4 * (.5 + rad * math.cos(a)), h * 4 * (.52 + rad * .86 * math.sin(a) - q * .06)
        g = min(1, max(0, q * .7 + .35 * (.5 - (y / h / 4 - .5)) + r.uniform(-.15, .15)))
        col = tuple(int(tones[0][i] + (tones[1][i] - tones[0][i]) * g) for i in range(3)) + (255,)
        blade(dr, x, y, r.uniform(-.5, 3.6), w * 4 * r.uniform(.11, .19), w * .28, col, r.uniform(-.6, .6))
    return im.resize((w, h), Image.LANCZOS)


def textures():
    n = 256
    a, b, c = noise(n, 8, 11, 6), noise(n, 32, 12, 3), noise(n, 64, 13, 2)
    # Boden: hell, die Eckpunktfarbe gibt Sand oder Erde vor
    ground = ramp(a * .5 + b * .3 + c * .2 + .06, (.62, .6, .57), (.82, .81, .79), (1, 1, .98))
    ripple = np.sin(np.arange(n)[:, None] / n * 2 * np.pi * 9 + a * 9) * .035
    im = rgb(ground + ripple[..., None])
    dr = ImageDraw.Draw(im)
    r = np.random.default_rng(3)
    for _ in range(90):
        x, y, s, g = r.uniform(4, 250), r.uniform(4, 250), r.uniform(.6, 2.2), int(r.uniform(120, 215))
        dr.ellipse([x - s, y - s * .7 + 1, x + s, y + s * .7 + 1], fill=(g // 2,) * 3)
        dr.ellipse([x - s, y - s * .7, x + s, y + s * .7], fill=(g, g, g - 8))
    texture("ground", im, 0)
    # Dschungelboden aus Halmen und Laub
    im = rgb(ramp(a, (.10, .15, .06), (.22, .27, .10)))
    dr = ImageDraw.Draw(im)
    for k in range(5200):
        x, y, q = r.uniform(0, n), r.uniform(0, n), k / 5200
        g = .35 + .65 * q * r.uniform(.6, 1.1)
        col = (int(118 * g), int(150 * g), int(52 * g)) if r.random() < .93 else (int(170 * g), int(120 * g), int(60 * g))
        ang, l = r.uniform(0, 6.3), r.uniform(4, 11)
        for ox in (-n, 0, n):
            for oy in (-n, 0, n):
                if -12 < x + ox < n + 12 and -12 < y + oy < n + 12:
                    dr.line([x + ox, y + oy, x + ox + math.cos(ang) * l, y + oy + math.sin(ang) * l], fill=col, width=1 + (k % 5 == 0))
    texture("grass", im, 0)
    # Fels: waagerechte Schichten mit Rissen
    warp = (np.arange(n)[:, None] / n * 7 + a * 1.3) % 1
    strata = noise(n, 16, 21, 4)
    crack = np.abs(noise(n, 8, 22, 5) - .5)
    v = .35 + .35 * strata + .25 * smooth(0, .3, warp) * smooth(1, .8, warp) - .4 * smooth(.035, 0, crack)
    texture("rock", rgb(ramp(v, (.16, .15, .14), (.50, .46, .40), (.86, .79, .68))), 0)
    # Rinde
    m = 128
    y = np.arange(m)[:, None] / m
    ring = np.abs(((y * 9 + noise(m, 8, 31, 3) * .5) % 1) - .5) * 2
    v = .25 + .45 * noise(m, 16, 32, 3) + .3 * smooth(0, .4, ring)
    texture("bark", rgb(ramp(v, (.17, .12, .08), (.45, .35, .25), (.72, .62, .48))), 0)
    # Blattwerk: vier Felder zu 128
    fol = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
    fol.paste(frond_image(128, 128, r), (0, 0))
    fern = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
    for ang, s in ((-62, .8), (62, .8), (-36, .95), (36, .95), (-12, 1), (14, .98)):
        f = frond_image(56, 118, r, (84, 142, 46), 15, .15).resize((150, int(440 * s)), Image.LANCZOS)
        layer = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
        layer.paste(f, (256 - 75, 500 - f.height), f)
        fern.alpha_composite(layer.rotate(-ang, center=(256, 500), resample=Image.BICUBIC))
    fol.paste(fern.resize((128, 128), Image.LANCZOS), (128, 0))
    fol.paste(leaf_clump(128, 128, r), (0, 128))
    tuft = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
    dr = ImageDraw.Draw(tuft)
    for k in range(46):
        g = r.uniform(.6, 1.2)
        blade(dr, r.uniform(150, 362), 511, -math.pi / 2 + r.uniform(-.5, .5), r.uniform(240, 470), 17,
              (int(112 * g), int(146 * g), int(50 * g), 255), r.uniform(-.7, .7))
    fol.paste(tuft.resize((128, 128), Image.LANCZOS), (128, 128))
    texture("foliage", fol, 1)
    # Wasser
    w = noise(m, 6, 41, 4)
    w2 = np.abs(noise(m, 8, 42, 3) - .5) * 2
    texture("water", rgb(ramp(.55 * w + .45 * (1 - w2) ** 3, (.50, .62, .66), (.72, .84, .86), (1, 1, 1))), 0)
    # Blech: Platten, Nieten, Schmauchspuren
    im = rgb(ramp(noise(m, 6, 51, 5), (.42, .46, .28), (.60, .63, .42)))
    dr = ImageDraw.Draw(im)
    for k in range(0, m, 32):
        dr.line([0, k, m, k], fill=(62, 68, 42))
        dr.line([k, 0, k, m], fill=(62, 68, 42))
        for q in range(4, m, 8):
            dr.point([(q, k + 3), (k + 3, q)], fill=(170, 176, 128))
    soot = smooth(.52, .75, noise(m, 4, 52, 4))[..., None]
    texture("metal", rgb(np.asarray(im) / 255 * (1 - .75 * soot) + .04), 0)
    skins(m)
    effects()


def skins(m):
    """u läuft um den Körper (0 Rücken, .5 Bauch, 1 Rücken), v von Schwanz bis Schnauze."""
    u = np.abs(np.arange(m)[None, :] / m - .5) * 2          # 1 Rücken, 0 Bauch
    v = np.arange(m)[:, None] / m
    fine, mid = noise(m, 32, 61, 3), noise(m, 10, 62, 3)
    # Räuber im Federkleid: rostbraun, dunkle Bänder, heller Bauch
    streak = noise(m, 4, 63, 2) * .3 + .7 * np.random.default_rng(5).random((1, m)).repeat(m, 0)
    band = smooth(.35, .7, np.sin(v * 44 + mid * 3) * .5 + .5) * smooth(.25, .55, u)
    body = ramp(u + (fine - .5) * .2, (.90, .80, .60), (.76, .46, .20), (.48, .24, .12))
    body = body * (1 - .72 * band[..., None]) * (.8 + .4 * streak[..., None])
    texture("raptor", rgb(body), 0)
    # Langhals: schiefergrün, Netz aus Falten, große Flecken
    net = np.abs(noise(m, 20, 64, 2) - .5) * 2
    spots = smooth(.52, .6, noise(m, 7, 65, 2)) * smooth(.3, .6, u)
    body = ramp(u + (mid - .5) * .3, (.74, .70, .54), (.46, .52, .42), (.27, .36, .35))
    body = body * (.72 + .34 * smooth(0, .22, net)[..., None]) * (1 - .3 * spots[..., None])
    texture("longneck", rgb(body), 0)
    # Großer Räuber: fast schwarz, ziegelrote Flanken, vernarbt
    scale = noise(m, 48, 66, 2)
    body = ramp(u + (mid - .5) * .35, (.62, .52, .40), (.46, .20, .14), (.13, .13, .15), (.09, .10, .12))
    scar = smooth(.03, 0, np.abs(noise(m, 6, 67, 4) - .47))
    body = body * (.7 + .5 * scale[..., None]) + scar[..., None] * np.array([.2, .12, .1])
    texture("tyrant", rgb(body), 0)
    # Soldat: links Stoff, rechts Haut
    cloth = ramp(noise(m, 8, 68, 4) * .6 + fine * .4, (.24, .27, .15), (.40, .43, .25))
    skin = ramp(fine * .4 + .3, (.55, .36, .25), (.82, .60, .45))
    texture("soldier", rgb(np.where((np.arange(m) < m // 2)[None, :, None], cloth, skin)), 0)


def effects():
    m = 64
    y, x = np.mgrid[0:m, 0:m] / (m - 1) * 2 - 1
    rad = np.hypot(x, y)
    puff = np.clip(1 - rad, 0, 1) ** .8 * (.45 + .9 * noise(m, 6, 71, 4))
    a = np.dstack([np.full((m, m, 3), 235), np.clip(puff * 255, 0, 255)]).astype("u1")
    texture("smoke", Image.fromarray(a, "RGBA"), 2, False)
    g = np.clip(1 - rad, 0, 1) ** 2
    a = np.dstack([np.full((m, m, 3), 255), np.clip(g * 255, 0, 255)]).astype("u1")
    texture("glow", Image.fromarray(a, "RGBA"), 2, False)
    m = 128
    y, x = np.mgrid[0:m, 0:m] / m
    nn = noise(m, 5, 72, 5)
    vein = 1 - np.clip(np.abs(nn - .5) * 9, 0, 1)
    texture("rift", rgb(ramp(vein * .8 + nn * .2, (.02, .05, .14), (.10, .42, .62), (.85, 1, .95))), 0)


# --------------------------------------------------------------------- Netze

class Mesh:
    """Dreiecke mit Lage, Textur und fest eingerechnetem Licht."""

    def __init__(self):
        self.v, self.t = [], []

    def light(self, n, col, amb=.42):
        n = np.array(n, float)
        n /= np.linalg.norm(n) + 1e-9
        k = amb + (1 - amb) * max(0, float(n @ SUN)) + .12 * n[2]
        return [min(1, max(0, c * k)) for c in col]

    def vert(self, p, uv, c, a=1.0):
        self.v.append((*map(float, p), *map(float, uv), tuple(c), a))
        return len(self.v) - 1

    def quad(self, p, uv, col=(1, 1, 1), n=None, shade=None):
        p = [np.array(q, float) for q in p]
        n = np.cross(p[1] - p[0], p[3] - p[0]) if n is None else n
        i = [self.vert(q, t, self.light(n, tuple(c * (shade[k] if shade else 1) for c in col))) for k, (q, t) in enumerate(zip(p, uv))]
        self.t += [(i[0], i[1], i[2]), (i[0], i[2], i[3])]

    def tube(self, path, radii, sides=6, col=(1, 1, 1), vrep=1.0, urep=1.0, caps=False, u0=0.0):
        path = [np.array(p, float) for p in path]
        rings, dist = [], 0
        for k, p in enumerate(path):
            t = path[min(k + 1, len(path) - 1)] - path[max(k - 1, 0)]
            t /= np.linalg.norm(t)
            ref = np.array([0, 0, 1.]) if abs(t[2]) < .9 else np.array([1., 0, 0])
            s = np.cross(t, ref)
            s /= np.linalg.norm(s)
            up = np.cross(s, t)
            if k:
                dist += np.linalg.norm(p - path[k - 1])
            rw, rh = radii[k] if isinstance(radii[k], tuple) else (radii[k], radii[k])
            ring = []
            for q in range(sides + 1):
                a = 2 * math.pi * q / sides
                d = s * math.sin(a) * rw + up * math.cos(a) * rh
                nn = s * math.sin(a) / max(rw, .01) + up * math.cos(a) / max(rh, .01)
                ring.append(self.vert(p + d, (u0 + q / sides * urep, dist * vrep), self.light(nn, col)))
            rings.append(ring)
        for a, b in zip(rings, rings[1:]):
            for q in range(sides):
                self.t += [(a[q], b[q], b[q + 1]), (a[q], b[q + 1], a[q + 1])]
        if caps:
            for ring in (rings[0], rings[-1]):
                self.t += [(ring[0], ring[q], ring[q + 1]) for q in range(1, sides - 1)]

    def box(self, c, s, col=(1, 1, 1), rot=0.0, uv=1.0):
        co, si = math.cos(rot), math.sin(rot)
        def P(x, y, z):
            x, y = x * s[0] / 2, y * s[1] / 2
            return (c[0] + x * co - y * si, c[1] + x * si + y * co, c[2] + z * s[2] / 2)
        faces = [((1, -1, -1), (1, 1, -1), (1, 1, 1), (1, -1, 1)), ((-1, 1, -1), (-1, -1, -1), (-1, -1, 1), (-1, 1, 1)),
                 ((1, 1, -1), (-1, 1, -1), (-1, 1, 1), (1, 1, 1)), ((-1, -1, -1), (1, -1, -1), (1, -1, 1), (-1, -1, 1)),
                 ((-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1)), ((-1, 1, -1), (1, 1, -1), (1, -1, -1), (-1, -1, -1))]
        for f in faces:
            self.quad([P(*q) for q in f], [(0, uv), (uv, uv), (uv, 0), (0, 0)], col)


def save_mesh(name, parts):
    """Teile: (Textur, Liste 0 deckend / 1 gestanzt, Netz)."""
    out = struct.pack("<4sI", b"SPM1", len(parts))
    tris = 0
    for tex, lst, m in parts:
        out += struct.pack("<IIII", tex, lst, len(m.v), len(m.t))
        for x, y, z, u, v, c, a in m.v:
            r, g, b = (int(q * 255) for q in c)
            out += struct.pack("<fffffI", x, y, z, u, v, int(a * 255) << 24 | r << 16 | g << 8 | b)
        out += b"".join(struct.pack("<HHH", *t) for t in m.t)
        out += b"\0" * (-len(out) % 4)
        tris += len(m.t)
    (OUT / f"{name}.msh").write_bytes(out)
    print(f"Modell {name}: {tris} Dreiecke")
    return parts


GROUND, GRASS, ROCK, BARK, FOLIAGE, WATER, METAL, SOLDIER = range(8)
Q = .5   # ein Feld des Blattatlas
FROND, FERN, CLUMP, TUFT = (0, 0), (Q, 0), (0, Q), (Q, Q)


def atlas(cell, pts):
    e = .008
    return [(cell[0] + e + (Q - 2 * e) * u, cell[1] + e + (Q - 2 * e) * v) for u, v in pts]


def palm():
    r = np.random.default_rng(8)
    trunk, leaves = Mesh(), Mesh()
    pts = [(1.5 * (t ** 1.8), .25 * math.sin(t * 2), 7.2 * t - .3) for t in np.linspace(0, 1, 6)]
    trunk.tube(pts, [.30, .21, .17, .15, .14, .17], 5, (1, .95, .85), .45)
    top = np.array(pts[-1])
    for k in range(9):
        a = 2 * math.pi * k / 9 + r.uniform(-.2, .2)
        d, s = np.array([math.cos(a), math.sin(a), 0]), np.array([-math.sin(a), math.cos(a), 0])
        lift, l = r.uniform(.2, .8), r.uniform(3.0, 3.7)
        prev = None
        for q in range(4):
            t = q / 3
            p = top + d * l * t + np.array([0, 0, lift * math.sin(t * 2.2) * 1.5 - 2.0 * t * t])
            row = (p - s * .85, p + s * .85, 1 - t)
            if prev:
                uv = atlas(FROND, [(0, prev[2]), (1, prev[2]), (1, row[2]), (0, row[2])])
                leaves.quad([prev[0], prev[1], row[1], row[0]], uv, (1, 1, .92), (d[0] * t * .6, d[1] * t * .6, 1), [.7 + .3 * (1 - prev[2])] * 2 + [.75 + .3 * t] * 2)
            prev = row
    return save_mesh("palm", [(BARK, 0, trunk), (FOLIAGE, 1, leaves)])


def tree():
    r = np.random.default_rng(9)
    trunk, leaves = Mesh(), Mesh()
    trunk.tube([(0, 0, -.5), (0, 0, .7), (.15, .05, 4), (0, .2, 8.5), (.3, 0, 12)], [.85, .46, .36, .28, .12], 6, (.9, .9, .82), .3, 2)
    for a in (.4, 2.4, 4.6):
        z = r.uniform(6, 8.5)
        trunk.tube([(0, .1, z), (1.9 * math.cos(a), 1.9 * math.sin(a), z + 2.2)], [.17, .06], 4, (.9, .9, .82), .3)
    for k in range(11):
        a, ring = k * 2.4, 0 if k < 3 else 2.5
        c = np.array([ring * math.cos(a), ring * math.sin(a), 12.0 if k < 3 else r.uniform(8.3, 11.4)]) + r.uniform(-.4, .4, 3)
        s, tilt = r.uniform(2.1, 2.9), r.uniform(-.3, .3)
        e1 = np.array([-math.sin(a + tilt), math.cos(a + tilt), 0]) * s
        e2 = np.array([-math.cos(a) * .55, -math.sin(a) * .55, .84]) * s
        n = np.array([math.cos(a) * .5, math.sin(a) * .5, .8])
        lo, hi = .55 + .03 * (c[2] - 8), .85 + .06 * (c[2] - 8)
        leaves.quad([c - e1 - e2, c + e1 - e2, c + e1 + e2, c - e1 + e2], atlas(CLUMP, [(0, 1), (1, 1), (1, 0), (0, 0)]), (1, 1, 1), n, [lo, lo, hi, hi])
    return save_mesh("tree", [(BARK, 0, trunk), (FOLIAGE, 1, leaves)])


def small_plants():
    def cross(cell, w, h, n, lean):
        m = Mesh()
        for k in range(n):
            a = math.pi * k / n + .3
            d = np.array([math.cos(a), math.sin(a), 0]) * w / 2
            o = np.array([-d[1], d[0], 0]) * lean
            m.quad([-d + (0, 0, -.06), d + (0, 0, -.06), d + o + (0, 0, h), -d + o + (0, 0, h)], atlas(cell, [(0, 1), (1, 1), (1, 0), (0, 0)]), (1, 1, 1), (0, 0, 1), [.62, .62, 1, 1])
        return m
    save_mesh("fern", [(FOLIAGE, 1, cross(FERN, 2.0, 1.15, 3, .5))])
    save_mesh("tuft", [(FOLIAGE, 1, cross(TUFT, 1.3, .75, 2, .3))])
    # Schachtelhalm: gegliederter Stängel mit Quirlen
    stem, whorl = Mesh(), Mesh()
    stem.tube([(0, 0, -.2), (.05, 0, 2.4), (.2, .1, 5.0)], [.14, .11, .03], 4, (.62, .95, .5), 1)
    for z, s in ((1.2, 1.0), (2.1, .95), (3.0, .8), (3.8, .6), (4.5, .4)):
        for a in (.2, .2 + math.pi / 2):
            d = np.array([math.cos(a), math.sin(a), 0]) * s
            c = np.array([.03 * z, 0, z])
            whorl.quad([c - d - (0, 0, .15), c + d - (0, 0, .15), c + d + (0, 0, s * .7), c - d + (0, 0, s * .7)], atlas(TUFT, [(0, 1), (1, 1), (1, 0), (0, 0)]), (.85, 1, .8), (0, 0, 1))
    save_mesh("horsetail", [(BARK, 0, stem), (FOLIAGE, 1, whorl)])


def boulder():
    r = np.random.default_rng(12)
    m = Mesh()
    rows, cols = 5, 8
    bump = r.uniform(.78, 1.2, (rows + 1, cols))
    P = np.zeros((rows + 1, cols + 1, 3))
    for j in range(rows + 1):
        for i in range(cols + 1):
            th, ph = math.pi * j / rows, 2 * math.pi * (i % cols) / cols
            k = bump[j, i % cols] if 0 < j < rows else 1
            P[j, i] = (1.25 * k * math.sin(th) * math.cos(ph), k * math.sin(th) * math.sin(ph), .85 * k * math.cos(th) + .25)
    for j in range(rows):
        for i in range(cols):
            q = [P[j + 1, i], P[j + 1, i + 1], P[j, i + 1], P[j, i]]
            m.quad(q, [(i / 4, (j + 1) / 4), ((i + 1) / 4, (j + 1) / 4), ((i + 1) / 4, j / 4), (i / 4, j / 4)], (1, 1, .97), np.mean(q, 0) - (0, 0, .2))
    save_mesh("boulder", [(ROCK, 0, m)])


def helicopter():
    """Eigener Transporthubschrauber ohne Vorbild und Hoheitszeichen: Rumpf auf
    der Seite, Heck abgerissen, zwei von drei Blättern im Sand."""
    m, dark = Mesh(), Mesh()
    ol = (.95, 1, .85)
    hull = [(-3.4, 0, 1.75), (-2.6, 0, 1.6), (-1.2, 0, 1.5), (1.6, 0, 1.5), (2.7, 0, 1.35), (3.5, 0, 1.05), (3.9, 0, .9)]
    # Rumpf als Schalen: hinten geschlossen, in der Mitte seitlich offen
    m.tube(hull[:3], [(.55, .6), (1.05, 1.0), (1.25, 1.2)], 10, ol, .3, 2)
    m.tube(hull[3:], [(1.25, 1.2), (1.15, 1.1), (.75, .75), (.2, .2)], 10, ol, .3, 2, True)
    m.box((.2, 0, .38), (2.9, 2.3, .16), ol, uv=2)
    m.box((.2, 0, 2.62), (2.9, 2.0, .2), ol, uv=2)
    for x in (-.6, .9):
        m.box((x, 0, 1.0), (.5, 1.7, .12), (.9, .7, .5))
        m.box((x - .25, 0, 1.35), (.1, 1.7, .75), (.9, .7, .5))
    m.box((-.3, 0, 3.0), (2.2, .9, .6), ol, uv=1)
    m.tube([(0, 0, 3.2), (.06, 0, 3.95)], [.13, .11], 6, (.5, .5, .5), 1)
    m.box((3.1, 0, 4.0), (6.2, .46, .07), (.55, .55, .5), 0, 3)
    m.box((-1.3, 1.9, 3.75), (4.4, .46, .07), (.55, .55, .5), 2.2, 2)
    m.box((2.2, -5.2, .15), (5.0, .46, .07), (.55, .55, .5), .5, 2)
    # Kufen
    for y in (-1.25, 1.25):
        m.tube([(-1.9, y, .12), (1.9, y, .06), (2.6, y, .32)], [.06, .06, .05], 5, (.6, .6, .6), 1)
    # abgerissenes Heck
    m.tube([(-6.0, -.5, .55), (-8.0, -1.6, .5), (-10.6, -3.1, .8)], [(.5, .5), (.34, .36), (.2, .22)], 8, ol, .3, 2)
    m.quad([(-10.1, -2.8, .7), (-11.0, -3.3, .8), (-11.5, -3.5, 2.7), (-10.8, -3.2, 2.7)], [(0, 1), (1, 1), (1, 0), (0, 0)], ol)
    # dunkle Scheiben
    dark.quad([(2.75, -.88, 1.45), (3.35, -.56, 1.2), (3.12, -.45, 1.82), (2.7, -.7, 2.12)], [(.1, .1)] * 4, (.12, .2, .22), (0, -1, .5))
    dark.quad([(3.35, .56, 1.2), (2.75, .88, 1.45), (2.7, .7, 2.12), (3.12, .45, 1.82)], [(.1, .1)] * 4, (.12, .2, .22), (0, 1, .5))
    dark.quad([(3.5, -.5, 1.35), (3.5, .5, 1.35), (2.95, .52, 2.02), (2.95, -.52, 2.02)], [(.1, .1)] * 4, (.2, .32, .34), (1, 0, .8))
    save_mesh("wreck", [(METAL, 0, m), (METAL, 0, dark)])


def rifle():
    """Gewehr aus der Sicht des Schützen: x nach vorn, y nach links."""
    m = Mesh()
    k, wood, st = (.30, .31, .33), (.62, .42, .26), (.5, .5, .52)
    m.box((.10, 0, 0), (.34, .046, .075), k)
    m.box((.40, 0, .004), (.30, .056, .062), wood)
    m.tube([(.5, 0, .012), (.86, 0, .012)], [.0115, .0105], 6, st, 4)
    m.tube([(.84, 0, .012), (.91, 0, .012)], [.017, .016], 6, k, 4, 1, True)
    m.box((-.22, 0, -.018), (.32, .042, .092), wood)
    m.box((-.03, 0, -.085), (.045, .036, .13), wood)
    m.box((.13, 0, -.105), (.075, .030, .16), k)
    m.box((.03, 0, .046), (.03, .034, .022), k)
    for y in (-.012, .012):
        m.box((.03, y, .067), (.012, .007, .024), k)
    m.box((.80, 0, .047), (.014, .006, .06), k)
    # Hände und Ärmel
    arms, white = Mesh(), (1, 1, 1)
    hand = lambda *a: arms.tube(*a, 6, white, 1, .4, True, .55)
    sleeve = lambda *a: arms.tube(*a, 8, white, 2, .4, False, .05)
    hand([(-.07, -.04, -.07), (-.03, -.012, -.085), (.01, .03, -.075)], [(.034, .042), (.042, .048), (.022, .032)])
    sleeve([(-.06, -.035, -.09), (-.42, -.12, -.28)], [.040, .068])
    hand([(.30, .05, -.045), (.35, .022, -.045), (.41, .034, -.012), (.44, .036, .012)], [(.030, .034), (.042, .040), (.030, .034), (.012, .014)])
    sleeve([(.32, .045, -.055), (.02, .22, -.27)], [.036, .062])
    save_mesh("rifle", [(METAL, 0, m), (SOLDIER, 0, arms)])


def billboards(palm_parts, tree_parts):
    """Rendert Palme und Baum von der Seite in eine Textur für die Ferne."""
    img = np.zeros((256, 256, 4), "u1")
    fol = np.asarray(Image.open(PREVIEW / "foliage.png").convert("RGBA"))
    bark = np.asarray(Image.open(PREVIEW / "bark.png").convert("RGBA"))
    for slot, (parts, half, height) in enumerate(((palm_parts, 4.6, 9.2), (tree_parts, 4.6, 14.6))):
        zb = np.full((256, 128), -1e9)
        for tex, _, m in parts:
            T = fol if tex == FOLIAGE else bark
            for tri in m.t:
                v = [m.v[i] for i in tri]
                p = np.array([((q[0] + half) / (2 * half) * 128, (1 - q[2] / height) * 256) for q in v])
                depth = np.array([-q[1] for q in v])
                x0, y0 = np.maximum(np.floor(p.min(0)), 0).astype(int)
                x1, y1 = np.minimum(np.ceil(p.max(0)), (127, 255)).astype(int)
                den = (p[1, 0] - p[0, 0]) * (p[2, 1] - p[0, 1]) - (p[2, 0] - p[0, 0]) * (p[1, 1] - p[0, 1])
                if abs(den) < 1e-6 or x1 < x0 or y1 < y0:
                    continue
                gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + .5, np.arange(y0, y1 + 1) + .5)
                b1 = ((gx - p[0, 0]) * (p[2, 1] - p[0, 1]) - (p[2, 0] - p[0, 0]) * (gy - p[0, 1])) / den
                b2 = ((p[1, 0] - p[0, 0]) * (gy - p[0, 1]) - (gx - p[0, 0]) * (p[1, 1] - p[0, 1])) / den
                b0 = 1 - b1 - b2
                mix = lambda k: b0 * v[0][k] + b1 * v[1][k] + b2 * v[2][k]
                z = b0 * depth[0] + b1 * depth[1] + b2 * depth[2]
                h = T.shape[0]
                s = T[(mix(4) * h).astype(int) % h, (mix(3) * h).astype(int) % h]
                ok = (b0 >= 0) & (b1 >= 0) & (b2 >= 0) & (s[..., 3] > 90) & (z > zb[y0:y1 + 1, x0:x1 + 1])
                c = sum(b[..., None] * np.array(q[5]) for b, q in zip((b0, b1, b2), v))
                sub = img[y0:y1 + 1, slot * 128 + x0:slot * 128 + x1 + 1]
                sub[ok, :3] = (s[ok, :3] * np.clip(c[ok], 0, 1)).astype("u1")
                sub[ok, 3] = 255
                zb[y0:y1 + 1, x0:x1 + 1][ok] = z[ok]
    texture("billboard", Image.fromarray(img, "RGBA"), 1)


# ------------------------------------------------------------ Schrift, Töne

def font():
    chars = [chr(c) for c in range(32, 127)] + list("ÄÖÜäöüß–…")
    path = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
    if not Path(path).exists():
        path = "DejaVuSans-Bold.ttf"
    f = ImageFont.truetype(path, 19)
    im = Image.new("L", (256, 256), 0)
    dr = ImageDraw.Draw(im)
    x = y = 0
    table = b""
    for c in chars:
        w = int(math.ceil(f.getlength(c)))
        if x + w + 2 > 256:
            x, y = 0, y + 24
        dr.text((x + 1, y), c, 255, f)
        table += struct.pack("<HBBBB", ord(c), x, y, w + 2, w)
        x += w + 3
    assert y + 24 <= 256
    a = np.asarray(im)
    texture("font", Image.fromarray(np.dstack([np.full((256, 256, 3), 255, "u1"), a]), "RGBA"), 2, False)
    (OUT / "font.tab").write_bytes(struct.pack("<I", len(chars)) + table)


def sounds():
    rate = 11025
    r = np.random.default_rng(77)

    def band(x, lo, hi):
        f = np.fft.rfft(x)
        q = np.fft.rfftfreq(len(x), 1 / rate)
        return np.fft.irfft(f * np.exp(-(np.maximum(lo - q, 0) / (lo * .3 + 1)) ** 2 - (np.maximum(q - hi, 0) / (hi * .3)) ** 2), len(x))

    def voice(pitch, breath, t, partials=24, rough=.0):
        ph = 2 * np.pi * np.cumsum(pitch) / rate
        ph = ph + rough * band(r.standard_normal(len(t)), 20, 90) * 6
        s = sum(np.sin(ph * k) / k ** .8 for k in range(1, partials) if pitch.max() * k < rate / 2)
        return s / 3 + breath * band(r.standard_normal(len(t)), 300, 3500)

    def save(name, s, peak=.9):
        s = s / np.abs(s).max() * peak
        pcm = np.rint(s * 32767).astype("<i2")
        n = len(pcm) & ~15
        body = pcm[:n].tobytes()
        (OUT / f"{name}.wav").write_bytes(b"RIFF" + struct.pack("<I", 36 + len(body)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16) + b"data" + struct.pack("<I", len(body)) + body)

    T = lambda sec: np.arange(int(rate * sec)) / rate
    t = T(.55)
    save("shot", r.standard_normal(len(t)) * np.exp(-t * 26) + band(r.standard_normal(len(t)), 40, 260) * 5 * np.exp(-t * 9))
    t = T(.7)
    env = np.minimum(t * 18, 1) * np.exp(-np.maximum(t - .3, 0) * 8)
    save("screech", voice(520 + 420 * np.sin(np.pi * np.minimum(t / .5, 1)) + 40 * np.sin(t * 190), .6, t, 12) * env)
    t = T(.32)
    save("bark", voice(240 - 180 * t, .8, t, 16, .3) * np.minimum(t * 40, 1) * np.exp(-t * 11))
    t = T(2.4)
    env = np.minimum(t * 3, 1) * np.minimum((2.4 - t) * 1.2, 1)
    save("roar", voice(62 + 40 * np.exp(-((t - .7) / .5) ** 2), .5, t, 40, .55) * env)
    t = T(3.0)
    save("call", voice(88 + 34 * np.sin(np.pi * t / 3) ** 2, .06, t, 10) * np.sin(np.pi * t / 3) ** 1.4)
    t = T(.16)
    save("step", band(r.standard_normal(len(t)), 60, 900) * np.exp(-t * 34), .6)
    t = T(.5)
    save("stomp", (np.sin(2 * np.pi * 46 * t) * 2 + band(r.standard_normal(len(t)), 30, 160) * 2) * np.exp(-t * 9))
    t = T(.9)
    clicks = sum(band(r.standard_normal(len(t)), 900, 3800) * np.exp(-np.maximum(t - q, 0) * 70) * (t > q) for q in (.05, .38, .74))
    save("reload", clicks, .6)
    t = T(.3)
    save("hurt", voice(190 - 220 * t, .4, t, 14, .15) * np.exp(-t * 9) * np.minimum(t * 60, 1))
    t = T(5.5)
    # Umgebung: Brandung, Grillen, in sich geschlossene Schleife
    swell = .35 + .65 * np.sin(np.pi * t / 5.5) ** 2
    s = band(r.standard_normal(len(t)), 120, 1300) * swell * 1.6
    s += band(r.standard_normal(len(t)), 3300, 4300) * (.35 + .35 * (np.sin(2 * np.pi * 121 * t / 5.5) > 0))
    save("ambient", s, .55)
    t = T(4.0)
    hum = sum(np.sin(2 * np.pi * round(f * 4) / 4 * t) / k for k, f in enumerate((55, 82.5, 110.25, 165.5, 221), 1))
    save("rift", hum * (.7 + .3 * np.sin(2 * np.pi * t * .5)), .6)


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    PREVIEW = OUT.parent / "preview"
    PREVIEW.mkdir(exist_ok=True)
    H = world()
    textures()
    p, t = palm(), tree()
    billboards(p, t)
    small_plants()
    boulder()
    helicopter()
    rifle()
    font()
    sounds()
    print(f"Fertig: {sum(f.stat().st_size for f in OUT.iterdir()) // 1024} KB in {OUT}")
