#!/usr/bin/env python3
"""Erzeugt alle Daten von SPALTZEIT: Insel, Texturen, Modelle, Schrift, Töne.

    python3 tools/make_assets.py romdisk

Die Nachtkarte macht tools/make_night.py. Figuren, Blätter und Bodenfotos kommen fertig zugeschnitten aus art/ (Quellen
in CREDITS.md), der Rest entsteht hier. Braucht pvrtex aus KallistiOS für
komprimierte Texturen. Einheit: Meter, z zeigt nach oben. Formate stehen in
src/world.h und src/assets.h.
"""
import math
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

OUT = Path(sys.argv[1] if len(sys.argv) > 1 else "romdisk")
ART = Path(__file__).resolve().parents[1] / "art"
PVRTEX = os.environ.get("PVRTEX", os.environ.get("KOS_BASE", "/opt/toolchains/dc/kos") + "/utils/pvrtex/pvrtex")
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


# Arten wie PlantKind in src/world.h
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
    dense = jungle & (n2 > .30)
    deep = jungle & (trail > 7) & (clear > 17) & (slope < .5)
    under = (H > 1.6) & (d > 32) & (slope < .9) & (trail > 2.2) & (clear > 5)
    scatter(170, 0, lambda x, y, j, i: beach[j, i], 4.0, .8, 1.25, True)
    scatter(120, 6, lambda x, y, j, i: deep[j, i], 11.0, .8, 1.15, True)
    scatter(1000, 1, lambda x, y, j, i: dense[j, i], 3.9, .7, 1.3, True)
    scatter(46, 9, lambda x, y, j, i: deep[j, i] and slope[j, i] < .3, 5.0, .8, 1.2, True)
    scatter(120, 5, lambda x, y, j, i: H[j, i] > .5 and 34 < lake[j, i] < 62 and trail[j, i] > 3, 2.5, .7, 1.3, True)
    scatter(110, 3, lambda x, y, j, i: H[j, i] > -1 and trail[j, i] > 4 and clear[j, i] > 17, 3.0, .5, 1.9, True)
    # Dickicht: am Wegrand als Wand, dahinter in Gruppen. Verdeckt im Spiel viel (render.cpp)
    scatter(2400, 8, lambda x, y, j, i: under[j, i] and 5 < trail[j, i] < 14 and clear[j, i] > 14 and lake[j, i] > 50 and n1[j, i] > .34, 0, .85, 1.4, False)
    scatter(4200, 8, lambda x, y, j, i: under[j, i] and trail[j, i] > 5 and clear[j, i] > 13 and lake[j, i] > 46 and n2[j, i] > .34, 0, .7, 1.35, False)
    scatter(2200, 7, lambda x, y, j, i: under[j, i] and trail[j, i] > 4.6 and clear[j, i] > 11 and lake[j, i] > 46 and n1[j, i] > .36, 0, .7, 1.4, False)
    scatter(9500, 2, lambda x, y, j, i: under[j, i] and n1[j, i] > .3, 0, .7, 1.5, False)
    scatter(4600, 4, lambda x, y, j, i: H[j, i] > 1.3 and d[j, i] > 14 and slope[j, i] < .7 and trail[j, i] > 1.6, 0, .7, 1.4, False)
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
        if kind in (0, 1, 5, 6):             # nur die weiche Verdunklung, Schatten macht shadow_map
            r = {0: 1.2, 1: 2.4, 5: .8, 6: 3.4}[kind] * s
            cx, cy = x / CELL - .8, y / CELL - .5
            i0, j0 = int(cx), int(cy)
            for j in range(max(0, j0 - 4), min(N, j0 + 5) + 1):
                for i in range(max(0, i0 - 4), min(N, i0 + 5) + 1):
                    shade[j, i] += .24 * math.exp(-((i - cx) ** 2 + (j - cy) ** 2) / (r * r))
    sun = lit * open_ * np.exp(-shade)
    return sun, nrm[..., 2]


def world(models):
    X, Y, H, d, trail, wall, n1, n2, n3 = terrain()
    objs = place(X, Y, H, d, trail, n1, n2)
    sun, up = light(H, objs)
    cast = shadow_map(objs, models, H)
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
    write_map("world", H, ground, top, grass, rock, cast, objs, lambda kind, j, i: float(np.clip(.40 + .75 * sun[j, i] * (1 - .55 * cast[j, i]), 0, 1)) if kind not in (0, 1, 5, 6) else float(np.clip(.62 + .5 * n1[j, i], 0, 1)))
    return H


def write_map(file, H, ground, top, grass, rock, cast, objs, glow):
    """Format wie in src/world.h; `glow` liefert die Helligkeit einer Pflanze."""
    hq = np.clip(np.rint((H + 16) * 512), 0, 65535).astype("<u2")
    rec = np.zeros((N + 1, N + 1), dtype=[("h", "<u2"), ("grass", "u1"), ("rock", "u1"), ("g", "u1", 4), ("t", "u1", 4)])
    rec["h"], rec["grass"], rec["rock"] = hq, np.rint(grass * 255), np.rint(rock * 255)
    for name, c in (("g", ground), ("t", top)):
        rec[name][..., :3] = np.rint(c[..., ::-1] * 255)          # b, g, r wie im PVR
        rec[name][..., 3] = 255
    rec["g"][..., 3] = np.rint(cast * 255)          # Alpha des Bodens trägt die Beschattung
    # Pflanzen nach Kacheln von 8 Zellen sortiert
    chunk = lambda o: int(o[2] / (8 * CELL)) * (N // 8) + int(o[1] / (8 * CELL))
    objs.sort(key=lambda o: (chunk(o), o[0] in (2, 4, 7, 14, 19)))       # was verdeckt, zuerst
    first = np.zeros((N // 8) ** 2 + 1, "<u4")
    for o in objs:
        first[chunk(o) + 1] += 1
    first = np.cumsum(first).astype("<u4")
    data = struct.pack("<4sIfI", b"SPW1", N, CELL, len(objs)) + rec.tobytes() + first.tobytes()
    for kind, x, y, z, rot, s in objs:
        j, i = int(y / CELL), int(x / CELL)
        data += struct.pack("<fffBBBB", x, y, z, kind, int(rot / (2 * math.pi) * 255), int(s * 100), int(glow(kind, j, i) * 255))
    (OUT / f"{file}.bin").write_bytes(data)
    print(f"Karte {file}: {len(objs)} Pflanzen und Felsen, {len(data) // 1024} KB, höchster Punkt {H.max():.0f} m")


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


def texture(name, img, fmt, mip=True, vq=False):
    """Kopf: Seite, Format (0 565, 1 1555, 2 4444, +8 komprimiert), Mipmaps,
    Bytes, mittlere Farbe. Dann verschränkte Texel oder, bei `vq`, Codebuch
    und Verweise (8:1), gerechnet von pvrtex aus KallistiOS."""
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
        levels.append(im)
        if not mip or size == 1:
            break
        size //= 2
    img.save(PREVIEW / f"{name}.png")
    mean = 0
    for c in np.asarray(levels[-1].convert("RGB")).reshape(-1, 3).mean(0):
        mean = mean << 8 | int(c)
    if vq:
        with tempfile.TemporaryDirectory() as d:
            args = [PVRTEX, "-f", ("RGB565", "ARGB1555", "ARGB4444")[fmt], "-c", *(["-m"] if mip else []), "-o", f"{d}/t.tex"]
            for k, im in enumerate(levels[:10]):     # mehr nimmt pvrtex nicht, den Rest rechnet es selbst
                if fmt == 1:                     # durchsichtig oder nicht, dazwischen gibt es nichts
                    a = np.asarray(im.convert("RGBA")).copy()
                    a[..., 3] = (a[..., 3] > 127) * 255
                    im = Image.fromarray(a, "RGBA")
                im.save(f"{d}/{k}.png")
                args += ["-i", f"{d}/{k}.png"]
            subprocess.run(args, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            raw = Path(f"{d}/t.tex").read_bytes()
        assert raw[:4] == b"DTEX" and struct.unpack("<I", raw[12:16])[0] == len(raw) - 16
        body = raw[16:]
        fmt |= 8
    else:
        body = b"\0" * 6 if mip else b""
        for im in reversed(levels):
            flat = np.zeros(im.width ** 2, "<u2")
            flat[twiddle_index(im.width)] = pack(im, fmt)
            body += flat.tobytes()
        body += b"\0" * (-len(body) % 32)
    (OUT / f"{name}.tex").write_bytes(struct.pack("<IIIII12x", n, fmt, int(mip), len(body), mean) + body)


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


def art(name):
    f = ART / f"{name}.png"
    return Image.open(f if f.exists() else ART / f"{name}.jpg")


def tone(im, mean, contrast=1.0):
    """Mittlere Farbe vorgeben: die Eckpunktfarben der Insel bauen darauf auf."""
    a = np.asarray(im.convert("RGB")).astype(float) / 255
    m = a.mean((0, 1))
    return rgb(np.array(mean) * np.clip(1 + (a - m) / m * contrast, 0, 9))


def lit(im, k, tint=(1, 1, 1)):
    a = np.asarray(im).astype(float)
    a[..., :3] *= np.array(tint) * k
    return Image.fromarray(np.clip(a, 0, 255).astype("u1"), "RGBA")


def fit(im, w, h):
    """Blatt aufs Feld ziehen, Stiel unten; die Farbe läuft unter dem Rand weiter."""
    a = np.asarray(im.resize((w, h), Image.LANCZOS)).copy()
    return Image.fromarray(a, "RGBA")


def heap(w, h, leaves, spots, r):
    """Busch aus Fotoblättern, hinten dunkel, vorn hell. `spots` liefert je
    Blatt Stielpunkt, Winkel (0 nach oben) und Länge, von hinten nach vorn."""
    k = 2
    im = Image.new("RGBA", (w * k, h * k), (0, 0, 0, 0))
    for x, y, ang, length, light in spots:
        q = leaves[r.integers(len(leaves))]
        l = int(length * k)
        q = q.resize((max(2, int(q.width * l / q.height * r.uniform(.8, 1.05))), l), Image.LANCZOS)
        q = lit(q, light, (r.uniform(.9, 1.1), 1, r.uniform(.85, 1.1)))
        box = Image.new("RGBA", (l * 2 + 2, l * 2 + 2), (0, 0, 0, 0))
        box.paste(q, (l - q.width // 2, 0))         # Stiel in der Mitte des Quadrats
        box = box.rotate(-math.degrees(ang), Image.BICUBIC)
        px, py = int(x * k) - l, int(y * k) - l
        layer = Image.new("RGBA", im.size, (0, 0, 0, 0))
        layer.paste(box, (px, py))
        im = Image.alpha_composite(im, layer)
    a = np.asarray(im).astype(float)
    w4 = a[..., 3:] + .01
    c = (a[..., :3] * w4).reshape(h, k, w, k, 3).sum((1, 3)) / w4.reshape(h, k, w, k, 1).sum((1, 3))
    al = a[..., 3].reshape(h, k, w, k).mean((1, 3))
    # Farbe in die Lücken ziehen, sonst gibt es schwarze Säume
    solid = al > 100
    for _ in range(6):
        grow = np.zeros_like(c)
        n = np.zeros_like(al)
        for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0)):
            s2 = np.roll(solid, (dy, dx), (0, 1))
            grow += np.roll(c, (dy, dx), (0, 1)) * s2[..., None]
            n += s2
        new = ~solid & (n > 0)
        c[new] = grow[new] / n[new][:, None]
        solid = solid | new
    return Image.fromarray(np.dstack([c, al]).clip(0, 255).astype("u1"), "RGBA")


def textures():
    r = np.random.default_rng(3)
    # Boden hell, die Eckpunktfarbe gibt Sand oder Erde vor
    texture("ground", tone(art("sand"), (.84, .82, .79), 1.0), 0, vq=True)
    # Dschungelboden: Grün mit Laubstreu dazwischen
    n = 512
    a, b = (np.asarray(tone(art(q), c, 1.0)).astype(float) / 255 for q, c in (("floor", (.27, .33, .14)), ("litter", (.30, .27, .15))))
    k = smooth(.50, .62, noise(n, 4, 5, 5))[..., None]
    texture("grass", rgb(a * (1 - k) + b * k), 0, vq=True)
    texture("rock", tone(art("cliff"), (.56, .54, .49), 1.25), 0, vq=True)
    texture("bark", tone(art("bark"), (.50, .45, .37), 1.0), 0, vq=True)
    foliage(r)
    # Wasser
    m = 128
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
    figures()
    effects()


def foliage(r):
    up = lambda q: art(q).convert("RGBA").rotate(180)
    coconut, fern, banana = art("coconut").convert("RGBA"), up("fern"), up("banana")
    taro, monstera = [art("taro1"), art("taro2")], [art("monstera1"), art("monstera2")]
    small, grass = [art(f"leaf{k}") for k in range(5)], [art(f"grass{k}") for k in range(5)]
    n = 256
    fol = Image.new("RGBA", (2 * n, 2 * n), (0, 0, 0, 0))
    fol.paste(fit(lit(coconut, 1.35, (1.05, 1.1, .8)), n, n), (0, 0))
    fol.paste(fit(lit(fern, .95, (.85, .95, 1)), n // 2, n), (n, 0))
    fol.paste(fit(lit(taro[0], 1.15, (1, 1, .8)), n // 2, n // 2), (n + n // 2, 0))
    fol.paste(fit(lit(monstera[0], 1.5, (1, 1, .9)), n // 2, n // 2), (n + n // 2, n // 2))
    # Baumkrone: viele kleine Blätter
    spots = []
    for k in range(420):
        q, a, d = k / 420, r.uniform(0, 6.28), math.sqrt(r.random()) * .40
        x, y = n * (.5 + d * math.cos(a)), n * (.52 + d * .9 * math.sin(a) - q * .05)
        spots.append((x, y, r.uniform(-2.2, 2.2), n * r.uniform(.09, .15), np.clip(.45 + .75 * q - (y / n - .5) * .5 + r.uniform(-.12, .12), .35, 1.5)))
    fol.paste(heap(n, n, [lit(q, .95, (.72, .95, .8)) for q in small], spots, r), (0, n))
    spots = [(n * r.uniform(.28, .72), n * .995, r.uniform(-.45, .45), n * r.uniform(.45, .97), .75 + .7 * k / 34) for k in range(34)]
    fol.paste(heap(n, n, [lit(q, 1.0, (.95, 1.1, .75)) for q in grass], spots, r), (n, n))
    texture("foliage", fol, 1, vq=True)

    fol = Image.new("RGBA", (2 * n, 2 * n), (0, 0, 0, 0))
    fol.paste(fit(lit(banana, .95, (.85, .95, 1)), n, n), (0, 0))
    # Lianen: gedrehte Stränge mit Blättern
    im = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    dr = ImageDraw.Draw(im)
    spots = []
    for x0, amp in ((60, 12), (128, 18), (196, 10)):
        pts = [(x0 + amp * math.sin(q * .11 + x0), q) for q in range(0, 256, 4)]
        dr.line(pts, fill=(92, 74, 46, 255), width=7)
        dr.line([(x + 1.5, q) for x, q in pts], fill=(134, 112, 70, 255), width=3)
        spots += [(x0 + amp * math.sin(q * .11 + x0), q, r.choice([1.9, -1.9]) + r.uniform(-.4, .4), r.uniform(26, 40), r.uniform(.6, 1.15)) for q in range(6, 246, 8)]
    im.alpha_composite(heap(n, n, small, spots, r))
    fol.paste(im, (n, 0))
    # Strauch: Taro und Fensterblatt, unten im Schatten
    spots = []
    for k in range(120):
        q, a, d = k / 120, r.uniform(0, 6.28), math.sqrt(r.random())
        x, y = n * .5 + 78 * d * math.cos(a), n * .56 + 74 * d * math.sin(a) + 22 * (1 - q)
        spots.append((x, min(y, 236), (x - 128) / 70 + r.uniform(-.7, .7), r.uniform(48, 82), np.clip(.42 + .75 * q - (y - 140) / 300 + r.uniform(-.1, .1), .3, 1.35)))
    fol.paste(heap(n, n, [lit(taro[0], 1.05, (1, 1, .75)), lit(monstera[0], 1.6, (1, 1, .9)), lit(monstera[1], 1.5), lit(taro[1], 1.0, (.95, 1.05, .8))], spots, r), (0, n))
    spots = [(r.uniform(14, 242), 4 + 190 * r.random() ** 1.5, math.pi + r.uniform(-.6, .6), r.uniform(24, 44), .5 + .75 * k / 190) for k in range(190)]
    fol.paste(heap(n, n, [lit(q, .95, (.75, .95, .85)) for q in small], spots, r), (n, n))
    texture("foliage2", fol, 1, vq=True)


SHEET = {"huey": (0, 0, 512), "hut_a": (512, 0, 512), "hut_b": (0, 512, 512), "bunker": (512, 512, 256), "crate": (768, 512, 256), "pots": (512, 768, 256)}
SHEET2 = {"tent": (0, 0, 512), "totem": (512, 0, 256), "face": (768, 0, 256), "column": (512, 256, 256), "basket": (768, 256, 256), "skulls": (0, 512, 256), "headdress": (256, 512, 256),
          "bow": (512, 512, 256), "arrow": (768, 512, 128), "spear": (896, 512, 128), "logs": (768, 640, 128), "quiver": (896, 640, 128), "feather": (512, 768, 128)}      # Kapitel 2

SHEET3 = {"tent3": (0, 0, 256), "catapult": (256, 0, 256), "cart": (512, 0, 256), "crag": (768, 0, 256), "snag": (0, 256, 256), "sword": (256, 256, 256), "heater": (512, 256, 256), "kite_r": (768, 256, 256),
          "kite_b": (0, 512, 256), "helm": (256, 512, 256), "axe": (0, 768, 256), "crown": (256, 768, 128), "crown2": (384, 768, 128), "lance": (256, 896, 128), "pyre": (384, 896, 128), "rock3": (512, 768, 256)}      # Kapitel 3
# Kapitel 4: was die Stadt nicht braucht, weicht neuen Dingen; der Rest bleibt an seinem Platz
SHEET4 = {"treb": (0, 0, 256), "chandelier": (256, 0, 256), "trebarm": (512, 0, 256), "stall": (768, 0, 256), "haycart": (0, 256, 256), "throne": (512, 768, 256), "brazier": (384, 768, 128), "anvil": (384, 896, 128)}
SHEET5 = {"farmhouse": (0, 0, 512), "barn": (512, 0, 512), "brownbess": (0, 512, 512), "house5": (512, 512, 256), "bridge": (512, 768, 256), "haybale": (768, 512, 128), "fence": (896, 512, 128), "church": (0, 0, 1024)}
SHEET6 = {"garand": (0, 0, 512), "sherman": (512, 0, 512), "pillbox": (0, 512, 256), "thompson": (512, 512, 256), "mg42": (768, 512, 256), "p47": (0, 768, 256), "kar98": (256, 768, 256),
          "ammobox": (512, 768, 128), "hedgehog": (640, 768, 128)}      # Kapitel 6
# Kapitel 7: Garand und Thompson bleiben an ihrem Platz
SHEET8 = {"noodles": (0, 0, 512), "rail": (512, 0, 256), "coupe": (768, 0, 256), "atra": (512, 256, 256), "car8": (768, 256, 256), "drone": (0, 512, 256), "archway": (256, 512, 256), "vending": (512, 512, 128), "aircon": (640, 512, 128)}
SHEET9 = {"sentry": (0, 0, 256), "figure": (256, 0, 256), "helix": (512, 512, 256), "pulse": (768, 512, 256)}      # dazu Plasma, Spucker und Gleiter wie im Blatt von Kapitel 7
SHEET7 = {"garand": (0, 0, 512), "plasma": (512, 0, 512), "thompson": (512, 512, 256), "brood": (768, 512, 256), "desk": (0, 512, 256), "spitter": (256, 512, 128), "flyer": (384, 512, 128)}
# dazu gemalte Felder: Banner, Holz, Schindeln, Fenster, Tor
FLAG_BLUE, FLAG_RED, WOOD, SHINGLE, WINDOW, PORTAL = (512, 512, 256), (768, 512, 256), (768, 768, 128), (896, 768, 128), (768, 896, 128), (896, 896, 128)


def banner(blue):
    """Tuch mit Wappen: drei goldene Kronen auf Blau, schwarzer Rabe auf Rot."""
    n = 512
    y, x = np.mgrid[0:n, 0:n] / n
    weave = .90 + .10 * noise(n, 64, 81, 2) + .16 * (noise(n, 5, 82 + blue, 4) - .5) + .05 * np.sin(x * 40 + 3 * noise(n, 4, 83, 2))
    im = rgb(np.array((.10, .20, .52) if blue else (.56, .07, .06)) * weave[..., None])
    mark = Image.new("L", (n, n))
    d = ImageDraw.Draw(mark)
    if blue:
        for cx, cy in ((256, 120), (150, 300), (362, 300)):
            d.polygon([(cx - 62, cy + 46), (cx - 78, cy - 38), (cx - 40, cy + 2), (cx, cy - 58), (cx + 40, cy + 2), (cx + 78, cy - 38), (cx + 62, cy + 46)], fill=255)
            d.rectangle([cx - 62, cy + 54, cx + 62, cy + 70], fill=255)
            for q in (-78, 0, 78):
                d.ellipse([cx + q - 10, cy - (68 if q == 0 else 48) - 10, cx + q + 10, cy - (68 if q == 0 else 48) + 10], fill=255)
    else:
        for s in (-1, 1):                              # Schwingen mit fünf Federn
            for k in range(5):
                a = math.radians(-34 + k * 23)
                blade(d, 256 + s * 22, 190 + k * 12, a if s > 0 else math.pi - a, 205 - k * 18, 62, 255, .5 * s)
        d.ellipse([214, 150, 298, 330], fill=255)
        d.ellipse([220, 62, 292, 140], fill=255)
        d.rectangle([232, 110, 280, 200], fill=255)
        d.polygon([(284, 78), (346, 106), (282, 120)], fill=255)
        d.polygon([(226, 300), (286, 300), (316, 412), (256, 384), (196, 412)], fill=255)
    m = np.asarray(mark.filter(ImageFilter.GaussianBlur(1.5))).astype(float)[..., None] / 255
    a = np.asarray(im).astype(float) / 255
    a = a * (1 - m) + np.array((.86, .64, .20) if blue else (.05, .04, .05)) * weave[..., None] * m
    edge = (np.minimum(np.minimum(x, 1 - x), 1 - y) < .035)[..., None]         # Borte
    a = np.where(edge, np.array((.80, .60, .22)) * weave[..., None], a)
    return rgb(a * (.72 + .28 * smooth(1.0, .55, y))[..., None])


def bricks(n, rows, seed, snow=True):
    """Quadermauer, die sich in beiden Richtungen wiederholt."""
    r = np.random.default_rng(seed)
    y, x = np.mgrid[0:n, 0:n] / n
    row = (y * rows).astype(int)
    count = 6
    u = x * count + (row % 2) * .5
    tone_ = r.uniform(.72, 1.08, (rows, count))[row, u.astype(int) % count]
    fx, fy = np.minimum(u % 1, 1 - u % 1) / count, np.minimum(y * rows % 1, 1 - y * rows % 1) / rows
    joint = smooth(.0015, .006, np.minimum(fx, fy) + (noise(n, 24, seed + 1, 3) - .5) * .004)
    k = tone_ * (.55 + .45 * joint) * (.80 + .42 * (noise(n, 12, seed + 2, 5) - .3))
    a = k[..., None] * np.array((.60, .60, .62))
    if snow:                                           # auf den Fugen liegt Schnee
        top = smooth(.10, .02, y * rows % 1) * smooth(.45, .62, noise(n, 10, seed + 3, 4))
        a = a * (1 - top[..., None] * .85) + np.array((.88, .92, 1.0)) * top[..., None] * .85
    return a


def winter():
    """Texturen von Kapitel 3: Schnee, Eis, Tanne, Mauer, Dinge und Figuren."""
    n = 512
    y, x = np.mgrid[0:n, 0:n] / n
    grain = np.asarray(tone(art("sand"), (.5, .5, .5), 1.0)).astype(float).mean(2) / 255 - .5
    drift = noise(n, 4, 301, 4)
    ripple = np.sin((y * 14 + 1.8 * drift) * 2 * math.pi) * .5 + .5
    k = np.clip(.84 + .10 * (drift - .5) + .045 * ripple * smooth(.35, .65, noise(n, 5, 302, 2)) + grain * .30, 0, 1)
    glint = (np.random.default_rng(303).random((n, n)) > .9975) * .2
    texture("snow", rgb(np.dstack([k * .955 + glint, k * .985 + glint, k * 1.03 + glint])), 0, vq=True)
    # Eis: dunkle Tiefe, milchige Schlieren, helle Risse als Grenzen von Zellen, Luftblasen
    r = np.random.default_rng(304)
    def cells(count, seed):
        q = np.random.default_rng(seed).random((count, 2))
        wx, wy = x + (noise(n, 6, seed + 1, 3) - .5) * .09, y + (noise(n, 6, seed + 2, 3) - .5) * .09
        d = np.full((n, n, 2), 9.)
        for a, b in q:
            e = np.hypot((wx - a + .5) % 1 - .5, (wy - b + .5) % 1 - .5)
            far = np.maximum(d[..., 0], np.minimum(d[..., 1], e))
            d = np.dstack([np.minimum(d[..., 0], e), np.where(e < d[..., 0], d[..., 0], np.minimum(d[..., 1], e))])
        return d[..., 1] - d[..., 0]
    big, small = cells(9, 305), cells(34, 306)
    crack = np.maximum(smooth(.010, .001, big), .55 * smooth(.006, .001, small) * smooth(.42, .6, noise(n, 5, 307, 3)))
    haze = smooth(.030, .0, big) * .30
    milk = smooth(.38, .72, noise(n, 4, 308, 5))
    a = ramp(milk, (.40, .53, .60), (.58, .70, .76), (.82, .89, .92))
    a = a + (noise(n, 48, 309, 2)[..., None] - .5) * .07 + haze[..., None] * np.array((.5, .55, .55))
    dots = Image.new("L", (n, n))
    d = ImageDraw.Draw(dots)
    for _ in range(130):
        px, py, s = *r.uniform(6, n - 6, 2), r.uniform(1, 4)
        d.ellipse([px - s, py - s, px + s, py + s], fill=int(r.uniform(60, 170)))
    a = a + np.asarray(dots.filter(ImageFilter.GaussianBlur(.8))).astype(float)[..., None] / 255 * .35
    # Der eigene Schild füllt das halbe Bild: Bretter, Stahl und Leder in eigener Größe
    m = 256
    y, x = np.mgrid[0:m, 0:m] / m
    plank = np.minimum((x / .75 * 6).astype(int), 5)
    seam = np.abs(x / .75 * 6 % 1 - .5) * 2
    warp = noise(m, 6, 321, 3)
    strand = noise(m, 128, 322, 1)[:, (np.arange(m) * 1) % m]
    grain = np.stack([np.interp((x[:, k] * 0 + k / m * 46 + warp[:, k] * 3.2 + plank[:, k] * 7.3) % 46, np.arange(46), r.uniform(0, 1, 46)) for k in range(m)], 1)
    board = np.array([.92, 1.06, .97, 1.10, .90, 1.02])[plank] * (.78 + .30 * grain + .14 * strand) * (1 - .62 * smooth(.90, 1.0, seam))
    wood = board[..., None] * np.array((.47, .33, .20)) * (.85 + .3 * noise(m, 5, 323, 4))[..., None]
    steel = (.50 + .16 * noise(m, 40, 324, 3) + .10 * noise(m, 128, 325, 1))[..., None] * np.array((.98, 1.0, 1.04)) * (1 - .35 * smooth(.6, .75, noise(m, 12, 326, 4)))[..., None]
    hide = (.75 + .35 * noise(m, 24, 327, 4))[..., None] * np.array((.27, .17, .10))
    texture("shield", rgb(np.where((x < .75)[..., None], wood, np.where((x < .875)[..., None], steel, hide))), 0, vq=True)
    d = bytearray((ART / "heater0.msh").read_bytes())
    n_, = struct.unpack_from("<I", d, 16)
    struct.pack_into("<I", d, 8, SHIELD)
    v = np.frombuffer(d, "<f4", n_ * 6, 24).reshape(-1, 6)
    look = np.asarray(art("heater").convert("RGB")).astype(int)
    c = look[np.clip((v[:, 4] * len(look)).astype(int), 0, len(look) - 1), np.clip((v[:, 3] * len(look)).astype(int), 0, len(look) - 1)]
    metal = np.ptp(c, axis=1) < 18
    strap = ~metal & (v[:, 4] > .58)
    v[:, 3] = np.where(metal, .81 + (v[:, 0] + .1) * .2, np.where(strap, .90 + (v[:, 1] + .3) * .12, .02 + (v[:, 1] + .30) / .60 * .71))
    v[:, 4] = .5 + v[:, 2] * 1.3
    (OUT / "shield.msh").write_bytes(d)
    # Topfhelm für die Ferne: Rohr mit Deckel, das Kreuz als aufgelegte Streifen
    f = (ART / "helm0.msh").read_bytes()
    n_, = struct.unpack_from("<I", f, 16)
    V = np.frombuffer(f, "<f4", n_ * 6, 24).reshape(-1, 6)
    look = np.asarray(art("helm").convert("RGB")).astype(float)
    c = look[np.clip((V[:, 4] * len(look)).astype(int), 0, len(look) - 1), np.clip((V[:, 3] * len(look)).astype(int), 0, len(look) - 1)]
    gold = V[np.argmax(c[:, 0] - c[:, 2]), 3:5]
    plain = V[np.argmin(np.abs(c.mean(1) - np.quantile(c.mean(1), .985)) + 4 * np.ptp(c, axis=1)), 3:5]
    hx, hy, hz = SHEET3["helm"]
    own_uv = lambda q: [((hx + q[0] * hz) / 1024, (hy + q[1] * hz) / 1024)] * 4
    lo, hi = V[:, :3].min(0), V[:, :3].max(0)
    mid, half = (lo + hi) / 2, (hi - lo) / 2
    M = Mesh()
    rings = [(lo[2], .93), (lo[2] + .45 * (hi[2] - lo[2]), 1.0), (hi[2] - .01, .86)]
    at = lambda k, s: np.array([mid[0] + half[0] * s * math.cos(k * math.pi / 5), mid[1] + half[1] * s * math.sin(k * math.pi / 5), 0])
    for (z0, s0), (z1, s1) in zip(rings, rings[1:]):
        for k in range(10):
            M.quad([at(k, s0) + (0, 0, z0), at(k + 1, s0) + (0, 0, z0), at(k + 1, s1) + (0, 0, z1), at(k, s1) + (0, 0, z1)], own_uv(plain), (1, 1, 1), at(k + .5, 1) - at(k + 5.5, 1))
    for k in range(4):
        M.quad([at(q, .86) + (0, 0, hi[2] - .01) for q in (k, k + 1, 8 - k, 9 - k)], own_uv(plain), (1, 1, 1), (0, 0, 1))
    front, eye = mid[0] + half[0] * 1.04, rings[1][0]
    for w, z0, z1 in ((.016, lo[2] + .02, hi[2] - .02), (half[1] * .62, eye - .014, eye + .014)):
        M.quad([(front, -w, z0), (front, w, z0), (front, w, z1), (front, -w, z1)], own_uv(gold), (1, 1, 1), (1, 0, 0))
    for w in (-1, 1):                                       # Sehschlitze
        M.quad([(front + .004, w * .022, eye + .001), (front + .004, w * half[1] * .56, eye + .001), (front + .004, w * half[1] * .56, eye + .012), (front + .004, w * .022, eye + .012)], own_uv(gold), (.08, .08, .08), (1, 0, 0))
    save_mesh("helm2", [(THINGS, 0, M)])
    texture("ice", rgb(a * (1 - crack[..., None]) + np.array((.97, 1, 1)) * crack[..., None]), 0, vq=True)
    texture("stone3", rgb(bricks(256, 8, 321)), 0, vq=False)

    sheet = Image.new("RGB", (1024, 1024), (96, 92, 88))
    gain = {"tent3": 2.6, "catapult": 1.5, "cart": 1.35, "sword": 1.2, "axe": 1.25, "heater": 1.15, "helm": 1.35, "lance": 1.3, "pyre": 1.1, "crown2": 1.2}
    for name, (px, py, m) in SHEET3.items():
        a = np.asarray(art(name).convert("RGB")).astype(float) / 255
        a = a * gain.get(name, 1.1)
        if name in ("crown", "helm"):                  # Messing statt Gelb
            gold = smooth(.25, .45, a[..., 0] - a[..., 2])[..., None]
            a = a * (1 - gold) + a.mean(2, keepdims=True) ** 1.3 * np.array((1.08, .80, .38)) * gold
        if name == "tent3":                            # graues Tuch wird Leinen
            a = np.clip(a, 0, .92) ** .85 * np.array((1.0, .96, .88))
        sheet.paste(rgb(a).resize((m, m), Image.LANCZOS), (px, py))
    paint = lambda f, a: sheet.paste((a if isinstance(a, Image.Image) else rgb(a)).resize((f[2], f[2]), Image.LANCZOS), f[:2])
    paint(FLAG_BLUE, banner(1))
    paint(FLAG_RED, banner(0))
    m = 256
    v, u = np.mgrid[0:m, 0:m] / m
    wood = .55 + .5 * (np.asarray(Image.fromarray((noise(m, 32, 331, 3) * 255).astype("u1")).resize((m, m * 6), Image.BICUBIC).crop((0, 0, m, m))) / 255. - .5)
    paint(WOOD, wood[..., None] * np.array((.62, .46, .32)))
    rows = 9
    row = (v * rows).astype(int)
    q = u * 8 + (row % 2) * .5
    shade = np.random.default_rng(332).uniform(.75, 1.1, (rows, 9))[row, q.astype(int) % 9] * (.45 + .55 * smooth(.0, .30, v * rows % 1)) * (.7 + .3 * smooth(0, .08, np.minimum(q % 1, 1 - q % 1)))
    white = smooth(.40, .56, noise(m, 5, 333, 4) * .7 + .30 * smooth(.25, .95, v))[..., None]
    paint(SHINGLE, shade[..., None] * np.array((.24, .31, .46)) * (1 - white) + np.array((.90, .94, 1.0)) * white * (.9 + .1 * noise(m, 16, 334, 2)[..., None]))
    wall = bricks(256, 8, 322, False)
    im = rgb(wall)
    d = ImageDraw.Draw(im)
    for a, c in ((26, (150, 150, 152)), (18, (24, 22, 26))):              # Rundbogen mit warmem Licht
        d.ellipse([128 - a * 2, 52 - a, 128 + a * 2, 52 + a * 3], fill=c)
        d.rectangle([128 - a * 2, 52 + a, 128 + a * 2, 214 + (a - 18)], fill=c)
    d.rectangle([100, 120, 156, 206], fill=(236, 170, 84))
    d.ellipse([100, 84, 156, 150], fill=(250, 196, 110))
    d.line([(128, 60), (128, 210)], fill=(40, 34, 34), width=7)
    d.line([(96, 140), (160, 140)], fill=(40, 34, 34), width=6)
    paint(WINDOW, im.filter(ImageFilter.GaussianBlur(1)))
    im = rgb(wall)
    d = ImageDraw.Draw(im)
    d.ellipse([20, 10, 236, 226], fill=(168, 168, 170)); d.rectangle([20, 118, 236, 256], fill=(168, 168, 170))
    d.ellipse([44, 34, 212, 202], fill=(20, 16, 16)); d.rectangle([44, 118, 212, 256], fill=(20, 16, 16))
    for q in range(58, 212, 26):
        d.line([(q, 40), (q, 256)], fill=(74, 58, 44), width=8)
    for q in range(66, 256, 34):
        d.line([(48, q), (208, q)], fill=(74, 58, 44), width=7)
    paint(PORTAL, im)
    texture("things3", sheet, 0, vq=True)
    for name, (px, py, m) in SHEET4.items():
        sheet.paste(rgb(np.asarray(art(name).convert("RGB")).astype(float) / 255 * 1.1).resize((m, m), Image.LANCZOS), (px, py))
    texture("things4", sheet, 0, vq=True)
    for name, gamma, gain in (("man", .85, 1.15), ("woman", .85, 1.15), ("mabon", .80, 1.25), ("merlin", 1.0, .82)):
        im = art(name).convert("RGB")
        texture(name, rgb((np.asarray(im.resize((512, 512), Image.LANCZOS)).astype(float) / 255) ** gamma * gain), 0, vq=True)

    # Artus' Ritter tragen Blau mit goldenem Kreuz
    a = np.asarray(art("knight").convert("RGB")).astype(float) / 255
    box = np.zeros(a.shape[:2])
    for x0, y0, x1, y1 in ((0, 290, 222, 500), (0, 566, 212, 856), (0, 838, 204, 1024), (376, 696, 634, 1000)):
        box[y0:y1, x0:x1] = 1
    lum, sat = a.mean(2), a.max(2) - a.min(2)
    cloth = box * smooth(.13, .24, lum) * smooth(.34, .24, sat)
    red = box * smooth(.18, .30, a[..., 0] - a[..., 1]) * smooth(.10, .02, a[..., 1] - a[..., 2])
    a = a * (1 - cloth[..., None]) + lum[..., None] * (.10 + .92 * lum[..., None]) * np.array((.21, .34, .72)) / np.maximum(lum[..., None], .05) * cloth[..., None]
    a = a * (1 - red[..., None]) + np.array((.88, .66, .22)) * red[..., None]
    size = lambda a: rgb(a).resize((512, 512), Image.LANCZOS)
    texture("knight", size(a ** .92 * 1.22), 0, vq=True)
    grade = lambda name, gamma, gain, tint=(1, 1, 1): (np.asarray(art(name).convert("RGB")).astype(float) / 255) ** gamma * gain * np.array(tint)
    texture("norman", size(grade("norman", .80, 1.35)), 0, vq=True)
    texture("artus", size(grade("artus", .85, 1.25)), 0, vq=True)
    texture("morcant", size(grade("morcant", 1.05, .95, (.98, .96, 1.02))), 0, vq=True)
    # Der Vorlage fehlt das Fell der linken Flanke, dort ist das Bild schwarz: Fuchs mit Striemen
    a = grade("horse", .72, 1.35, (.82, .80, .84))
    m = a.shape[0]
    y, x = np.mgrid[0:m, 0:m] / m
    fur = a[int(m * .27):int(m * .33), int(m * .42):int(m * .5)].mean((0, 1))
    coat = fur * (.74 + .30 * noise(m, 7, 341, 4) + .16 * noise(m, 90, 342, 2))[..., None]
    bare = (smooth(.17, .08, a.mean(2)) * (y > .585) * (x > .17))[..., None]
    texture("horse", size(a * (1 - bare) + coat * bare), 0, vq=True)
    texture("crowd", Image.open(ART / "crowd.png").convert("RGBA"), 1, vq=True)


def branch(r, w, h, white):
    """Tannenzweig von oben, der Stiel unten in der Mitte: Nadeln Strich für Strich, darauf Schnee."""
    k = 3
    im = Image.new("RGBA", (w * k, h * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    twigs = [((w / 2, h * .995), (w / 2, h * .03), 1.0)]
    for q in np.linspace(.90, .10, 15):
        for s in (-1, 1):
            l = w * .52 * (1 - abs(q - .72) * .95) * r.uniform(.8, 1.05) * (1 - .50 * (1 - q))
            a = math.radians(r.uniform(36, 50))
            y0 = h * (q + r.uniform(-.02, .02))
            twigs.append(((w / 2, y0), (min(w * .985, max(w * .015, w / 2 + s * l * math.sin(a) * 1.25)), y0 - l * math.cos(a)), .8))
    for turn in range(2):                              # erst dunkle Nadeln, dann helle und der Schnee
        for (x0, y0), (x1, y1), f in twigs:
            l = math.hypot(x1 - x0, y1 - y0)
            ux, uy = (x1 - x0) / l, (y1 - y0) / l
            if not turn:
                d.line([x0 * k, y0 * k, x1 * k, y1 * k], fill=(70, 52, 38, 255), width=int(2.2 * k * f))
            for t in np.arange(.02, 1.0, 1.15 / l):
                for s in (-1, 1):
                    e = r.uniform(5.5, 9.5) * (w / 128) * (1 - .45 * t)
                    a = r.uniform(.55, .95)
                    dx, dy = ux * math.cos(a) - s * uy * math.sin(a), uy * math.cos(a) + s * ux * math.sin(a)
                    px, py = x0 + ux * l * t, y0 + uy * l * t
                    snow = turn and r.random() < white * (.65 + .7 * (py < h * .6))
                    g = r.uniform(.6, 1.15) if turn else .5
                    c = tuple(int(q * r.uniform(.9, 1.0)) for q in (226, 236, 250)) if snow else (int(44 * g), int(78 * g), int(58 * g))
                    d.line([px * k, py * k, (px + dx * e) * k, (py + dy * e) * k], fill=(*c, 255), width=k if not snow else int(k * 1.7))
    a = np.asarray(im).astype(float)
    w4 = a[..., 3:]
    al = a[..., 3].reshape(h, k, w, k).mean((1, 3))
    c = (a[..., :3] * w4).reshape(h, k, w, k, 3).sum((1, 3)) / (w4.reshape(h, k, w, k, 1).sum((1, 3)) + .01)
    c[al < 20] = (120, 134, 136)
    return Image.fromarray(np.dstack([c, np.where(al > 80, 255, 0)]).astype("u1"), "RGBA")


SHIELD = 16     # eigener Schild in Kapitel 3
FIR = 15        # viertes Blattbild, nur in Kapitel 3; Felder in Bildpunkten von 512
BOUGH, BOUGH2, FAR_FIR, FAR_SNAG, FAR_FIR2, REEDS = (0, 0, 256, 256), (256, 0, 256, 256), (0, 256, 128, 256), (128, 256, 128, 256), (256, 256, 128, 256), (384, 256, 128, 128)


def cell(f, pts, e=1.5):
    return [((f[0] + e + (f[2] - 2 * e) * u) / 512, (f[1] + e + (f[3] - 2 * e) * v) / 512) for u, v in pts]


def fir(seed=61, boughs=30):
    """Tanne: Quirle aus Zweigen, nach oben kürzer, die unteren hängen unter dem Schnee."""
    r = np.random.default_rng(seed)
    trunk, m = Mesh(), Mesh()
    trunk.tube([(0, 0, -.4), (0, 0, 4), (.05, 0, 10.6)], [.24, .16, .03], 5, (.62, .60, .62), .4)
    for k in range(boughs):
        t = (k + .5) / boughs
        z, a = 1.9 + 8.3 * t ** .92, k * 2.39996 + r.uniform(-.15, .15)
        l = (2.75 * (1 - t) ** .85 + .42) * r.uniform(.88, 1.1)
        d, o = np.array([math.cos(a), math.sin(a), 0]), np.array([-math.sin(a), math.cos(a), 0]) * l * .50
        droop = .98 - .75 * t
        p0, p1, p2 = np.array([0, 0, z]) + d * .05, np.array([0, 0, z - droop * l * .34]) + d * l * .50, np.array([0, 0, z - droop * l * .92]) + d * l * .93
        f = BOUGH if k % 3 else BOUGH2
        lo, hi = .50 + .30 * t, .82 + .24 * t
        n = (d[0] * .45, d[1] * .45, 1)
        m.quad([p0 - o * .8, p0 + o * .8, p1 + o, p1 - o], cell(f, [(0, 1), (1, 1), (1, .48), (0, .48)]), (1, 1, 1), n, [lo, lo, hi, hi])
        m.quad([p1 - o, p1 + o, p2 + o * .8, p2 - o * .8], cell(f, [(0, .48), (1, .48), (1, 0), (0, 0)]), (1, 1, 1), n, [hi, hi, hi + .08, hi + .08])
    for a in (.4, 1.97):                               # Spitze
        o = np.array([math.cos(a), math.sin(a), 0]) * .42
        m.quad([(0, 0, 9.5) - o, (0, 0, 9.5) + o, (0, 0, 11.2) + o, (0, 0, 11.2) - o], cell(BOUGH2, [(0, 1), (1, 1), (1, 0), (0, 0)]), (1, 1, 1), (0, 0, 1), [.95] * 4)
    return trunk, m


def mesh_of(name):
    """Eingelesenes Netz für raster()."""
    tex, v, c, tris = load_mesh(name)
    m = Mesh()
    m.v, m.t = [(*v[k], tuple(c[k]), 1.) for k in range(len(v))], tris
    return [(tex, 0, m)]


def conifers():
    r = np.random.default_rng(71)
    im = Image.new("RGBA", (512, 512), (110, 124, 128, 0))
    im.paste(branch(r, 256, 256, .34), BOUGH[:2])
    im.paste(branch(r, 256, 256, .62), BOUGH2[:2])
    k = 4                                              # trockene Halme im Schnee
    reed = Image.new("RGBA", (128 * k, 128 * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(reed)
    for q in range(46):
        g = r.uniform(.6, 1.15)
        blade(d, 128 * k * r.uniform(.25, .75), 128 * k * .99, -math.pi / 2 + r.uniform(-.45, .45), 128 * k * r.uniform(.45, .95), k * r.uniform(2.2, 3.6), (int(172 * g), int(146 * g), int(98 * g), 255), r.uniform(-.7, .7))
    reed = np.asarray(reed.resize((128, 128), Image.BOX)).copy()
    reed[..., :3] = np.where(reed[..., 3:] > 0, np.minimum(reed[..., :3] / np.maximum(reed[..., 3:] / 255., .2), 255), (150, 130, 96))
    reed[..., 3] = np.where(reed[..., 3] > 70, 255, 0)
    im.paste(Image.fromarray(reed.astype("u1"), "RGBA"), REEDS[:2])
    SHEETS[FIR], SHEETS[THINGS] = np.asarray(im), np.asarray(Image.open(PREVIEW / "things3.png").convert("RGBA"))
    def far(parts, f, half, height):
        q = raster(parts, lambda p: np.stack([(p[:, 0] + half) / (2 * half) * f[2], (1 - p[:, 2] / height) * f[3], -p[:, 1]], 1), f[2], f[3])
        solid = q[..., 3] > 0
        c = np.where(solid[..., None], q[..., :3], q[solid][:, :3].mean(0)).astype("u1")
        im.paste(Image.fromarray(np.dstack([c, q[..., 3]]), "RGBA"), f[:2])
    models = {}
    for f, seed, count in ((FAR_FIR2, 62, 90), (FAR_FIR, 61, 100)):
        trunk, m = fir(seed, count)
        far([(BARK, 0, trunk), (FIR, 1, m)], f, 2.9, 11.2)
    far(mesh_of("snag1"), FAR_SNAG, 2.6, 6.3)
    SHEETS[FIR] = np.asarray(im)
    trunk, m = fir()
    for a in (.9, 2.47):                               # innen füllt das Fernbild die Lücken
        o = np.array([math.cos(a), math.sin(a), 0]) * 2.0
        m.quad([(0, 0, .1) - o, (0, 0, .1) + o, (0, 0, 10.6) + o, (0, 0, 10.6) - o], cell(FAR_FIR, [(0, 1), (1, 1), (1, 0), (0, 0)]), (.62, .64, .66), (0, 0, 1), [1] * 4)
    models["fir"] = save_mesh("fir", [(BARK, 0, trunk), (FIR, 1, m)])
    m = Mesh()
    for a in (.3, 1.87):
        o = np.array([math.cos(a), math.sin(a), 0]) * .5
        m.quad([(0, 0, -.05) - o, (0, 0, -.05) + o, (o[1] * .3, 0, .85) + o, (o[1] * .3, 0, .85) - o], cell(REEDS, [(0, 1), (1, 1), (1, 0), (0, 0)]), (1, 1, 1), (0, 0, 1), [.75, .75, 1.05, 1.05])
    models["reed"] = save_mesh("reed", [(FIR, 1, m)])
    texture("fir", im, 1, vq=True)
    return models


def field(f, pts, e=1.5):
    return [((f[0] + e + (f[2] - 2 * e) * u) / 1024, (f[1] + e + (f[2] - 2 * e) * v) / 1024) for u, v in pts]


def camelot():
    """Die Burg gegenüber dem Aussichtspunkt. Ursprung im Hof, Tor nach -x, Maße in Metern."""
    wall, extra = Mesh(), Mesh()
    SQ = [(0, 1), (1, 1), (1, 0), (0, 0)]
    def curtain(a, b, z0, z1, thick=1.6):              # Mauer mit Zinnen und verschneitem Wehrgang
        a, b = np.array([*a, 0.]), np.array([*b, 0.])
        l = np.linalg.norm(b - a)
        d = (b - a) / l
        o = np.array([d[1], -d[0], 0]) * thick / 2
        n = max(1, round(l / 7))
        for s in (1, -1):
            for k in range(n):
                p, q = a + d * l * k / n + o * s, a + d * l * (k + 1) / n + o * s
                w, h = l / n / 5, (z1 - z0) / 5
                wall.quad([p + (0, 0, z0), q + (0, 0, z0), q + (0, 0, z1), p + (0, 0, z1)], [(k * w, h), (k * w + w, h), (k * w + w, 0), (k * w, 0)], (1, 1, 1), o * s, [.72, .72, 1, 1])
        extra.quad([a + o + (0, 0, z1), b + o + (0, 0, z1), b - o + (0, 0, z1), a - o + (0, 0, z1)], field(SHINGLE, [(.3, .98), (.6, .98), (.6, .9), (.3, .9)]), (1, 1, 1), (0, 0, 1))
        for k in range(int(l / 2.2)):
            c = a + d * (k + .5) * l / int(l / 2.2)
            merlon(c + o * .75 + (0, 0, z1 + .55), d, 1.15, 1.1, .5)
    def merlon(c, d, w, h, t):
        o = np.array([d[1], -d[0], 0]) * t / 2
        e = d * w / 2
        for s in (1, -1):
            wall.quad([c - e + o * s - (0, 0, h / 2), c + e + o * s - (0, 0, h / 2), c + e + o * s + (0, 0, h / 2), c - e + o * s + (0, 0, h / 2)], [(0, .2), (.22, .2), (.22, 0), (0, 0)], (1, 1, 1), o * s)
        extra.quad([c - e + o + (0, 0, h / 2), c + e + o + (0, 0, h / 2), c + e - o + (0, 0, h / 2), c - e - o + (0, 0, h / 2)], field(SHINGLE, [(.3, .98), (.6, .98), (.6, .9), (.3, .9)]), (1, 1, 1), (0, 0, 1))
    def tower(x, y, r, z0, z1, roof, sides=10, lights=()):
        c = np.array([x, y, 0.])
        ring = [np.array([math.cos(2 * math.pi * k / sides), math.sin(2 * math.pi * k / sides), 0]) for k in range(sides + 1)]
        def band(r0, h0, r1, h1, mesh, uv, shade):
            for k in range(sides):
                a, b = ring[k], ring[k + 1]
                mesh.quad([c + a * r0 + (0, 0, h0), c + b * r0 + (0, 0, h0), c + b * r1 + (0, 0, h1), c + a * r1 + (0, 0, h1)], uv(k), (1, 1, 1), (a + b) / 2 + (0, 0, (r0 - r1) / max(h1 - h0, .1)), shade)
        around = 2 * math.pi * r / 5 / sides
        for q in range(max(1, round((z1 - z0) / 12))):
            n = max(1, round((z1 - z0) / 12))
            h0, h1 = z0 + (z1 - z0) * q / n, z0 + (z1 - z0) * (q + 1) / n
            band(r, h0, r, h1, wall, lambda k: [(k * around, (h1 - h0) / 5), (k * around + around, (h1 - h0) / 5), (k * around + around, 0), (k * around, 0)], [.70 if q == 0 else .9] * 2 + [1, 1])
        band(r, z1, r * 1.18, z1 + 1.0, wall, lambda k: [(k * around, .2), (k * around + around, .2), (k * around + around, 0), (k * around, 0)], [.6, .6, .8, .8])
        band(r * 1.18, z1 + 1.0, r * 1.18, z1 + 2.6, wall, lambda k: [(k * around, .32), (k * around + around, .32), (k * around + around, 0), (k * around, 0)], [.95] * 4)
        if roof:
            t = z1 + 2.6
            band(r * 1.32, t - .3, r * .62, t + roof * .52, extra, lambda k: field(SHINGLE, [(k % 2 * .5, 1), (k % 2 * .5 + .5, 1), (k % 2 * .5 + .38, .35), (k % 2 * .5 + .12, .35)]), [.95, .95, 1.05, 1.05])
            band(r * .62, t + roof * .52, .02, t + roof, extra, lambda k: field(SHINGLE, [(.05, .5), (.45, .5), (.27, .02), (.23, .02)]), [1.05, 1.05, 1.1, 1.1])
            pole = c + (0, 0, t + roof)
            extra.quad([pole - (.06, 0, .3), pole + (.06, 0, -.3), pole + (.06, 0, 2.6), pole + (-.06, 0, 2.6)], field(WOOD, SQ), (.8, .8, .8), (0, 0, 1))
        else:
            for k in range(sides):
                d = ring[k + 1] - ring[k]
                merlon(c + (ring[k] + ring[k + 1]) / 2 * r * 1.12 + (0, 0, z1 + 3.0), d / np.linalg.norm(d), r * .36, .9, .4)
        for a, z in lights:
            n = np.array([math.cos(a), math.sin(a), 0])
            o = np.array([-n[1], n[0], 0]) * .8
            p = c + n * (r * 1.01 + .05) + (0, 0, z)
            extra.quad([p - o, p + o, p + o + (0, 0, 2.2), p - o + (0, 0, 2.2)], field(WINDOW, SQ), (1.5, 1.5, 1.5), (0, 0, 1))
    W = math.pi                                        # die Schauseite zeigt nach -x
    corners = [(-17, -15), (-17, 15), (15, 17), (15, -17)]
    z = -6
    curtain((-17, -15), (-17, -4.2), z, 8); curtain((-17, 4.2), (-17, 15), z, 8)
    curtain(corners[1], corners[2], z, 8); curtain(corners[2], corners[3], z, 8); curtain(corners[3], corners[0], z, 8)
    for k, (x, y) in enumerate(corners):
        tower(x, y, 3.2, z - 2, 12 + (k % 2) * 2, 8.5, 10, [(W - .3, 7), (W + .5, 10)])
    for y in (-4.4, 4.4):
        tower(-17.6, y, 2.5, z, 11, 0, 8, [(W, 6)])
    curtain((-17.2, -3), (-17.2, 3), z, 9.4, 2.4)
    extra.quad([(-18.5, -2.4, -3.2), (-18.5, 2.4, -3.2), (-18.5, 2.4, 3.4), (-18.5, -2.4, 3.4)], field(PORTAL, SQ), (1, 1, 1), (-1, 0, .3))
    # Palas und Bergfried
    def hall(x0, y0, x1, y1, h, roof):
        for (ax, ay), (bx, by) in (((x0, y0), (x0, y1)), ((x0, y1), (x1, y1)), ((x1, y1), (x1, y0)), ((x1, y0), (x0, y0))):
            l = math.hypot(bx - ax, by - ay)
            wall.quad([(ax, ay, z), (bx, by, z), (bx, by, h), (ax, ay, h)], [(0, (h - z) / 5), (l / 5, (h - z) / 5), (l / 5, 0), (0, 0)], (1, 1, 1), (-(by - ay), bx - ax, 0), [.72, .72, 1, 1])
        ym, e = (y0 + y1) / 2, .7
        for a, s in ((y0 - e, -1), (y1 + e, 1)):
            n = 3
            for k in range(n):
                p, q = x0 - e + (x1 - x0 + 2 * e) * k / n, x0 - e + (x1 - x0 + 2 * e) * (k + 1) / n
                extra.quad([(p, a, h - .5), (q, a, h - .5), (q, ym, h + roof), (p, ym, h + roof)], field(SHINGLE, SQ), (1, 1, 1), (0, s, .8))
        for x in (x0, x1):
            i = [wall.vert(p, t, wall.light((x - x0 - 1, 0, .2), (1, 1, 1))) for p, t in (((x, y0, h), (0, 0)), ((x, y1, h), ((y1 - y0) / 5, 0)), ((x, ym, h + roof), ((y1 - y0) / 10, -roof / 5)))]
            wall.t.append(tuple(i))
        for k in range(3):
            y = y0 + (y1 - y0) * (k + .5) / 3
            extra.quad([(x0 - .08, y - .9, h - 4.6), (x0 - .08, y + .9, h - 4.6), (x0 - .08, y + .9, h - 1.6), (x0 - .08, y - .9, h - 1.6)], field(WINDOW, SQ), (1.5, 1.5, 1.5), (-1, 0, .4))
    hall(-6, -9, 9, 3, 13, 7)
    tower(3, 9, 5.0, z, 25, 13, 12, [(W - .35, 12), (W + .3, 18), (W - .1, 23)])
    tower(-6.5, 4.5, 2.4, z, 18, 9, 8, [(W, 14)])
    tower(9, -9, 3.0, z, 20, 11, 10, [(W + .3, 15)])
    return save_mesh("castle", [(STONE, 0, wall), (THINGS, 0, extra)])


STONE = 14


def clench(d, start=.095, r=.026):
    """Offene Hände zur Faust um einen Griff schließen: was hinter den Knöcheln
    liegt, wird um eine Walze quer zur Handfläche gewickelt."""
    d = bytearray(d)
    bones, levels = struct.unpack_from("<II", d, 4)
    at = 12 + 44 * bones
    kind = np.dtype([("p", "<i2", 3), ("w", "<i2"), ("n", "i1", 3), ("x", "i1"), ("i", "<u2"), ("y", "<u2")])
    for _ in range(levels):
        points, pulls, words = struct.unpack_from("<III", d, at)
        first = np.cumsum([0, *np.frombuffer(d, "<u4", bones, at + 12)])
        at += 12 + 4 * bones
        e = np.frombuffer(d, kind, pulls, at).copy()
        for b in (7, 10):                                  # linke und rechte Hand
            q = e[first[b]:first[b + 1]]
            w = np.maximum(q["w"], 1).astype(float)
            x, z = (q["p"][:, k] / w for k in (0, 2))
            far = (x > start) & (q["w"] > 300)
            if far.sum() < 3:
                continue
            row = ((x - start) / .02).astype(int)
            mid = np.array([(z[far & (row == k)].min() + z[far & (row == k)].max()) / 2 if (far & (row == k)).any() else np.nan for k in range(12)])
            good = ~np.isnan(mid)
            line = np.interp((x - start) / .02 - .5, np.flatnonzero(good), mid[good])
            turn = np.minimum((x - start) / r, 3.9)
            h = np.clip(z - line, -.012, .016)
            nx = start + (r + h) * np.sin(turn)
            nz = mid[good][0] - r + (r + h) * np.cos(turn)
            q["p"][far, 0] = np.rint(nx * w)[far]
            q["p"][far, 2] = np.rint(nz * w)[far]
            a, c = q["n"][:, 0].astype(float), q["n"][:, 2].astype(float)
            q["n"][far, 0] = np.rint(np.clip(a * np.cos(turn) + c * np.sin(turn), -127, 127))[far]
            q["n"][far, 2] = np.rint(np.clip(c * np.cos(turn) - a * np.sin(turn), -127, 127))[far]
        d[at:at + 16 * pulls] = e.tobytes()
        at += 16 * pulls + 8 * points + 2 * words
    return bytes(d)


def figures():
    """Texturen der Figuren aus tools/import_models.py, Farben für das Spiel."""
    def grade(name, gamma, gain, tint=(1, 1, 1), sat=1.0):
        a = np.asarray(art(name).convert("RGB")).astype(float) / 255
        g = a.mean(2, keepdims=True)
        return np.clip(np.maximum(g + (a - g) * sat, 0) ** gamma * gain * np.array(tint), 0, 1)
    texture("raptor", rgb(grade("raptor", 1.0, 1.12)), 0, vq=True)
    texture("tyrant", rgb(grade("tyrant", 1.5, 1.05, (1.0, .90, .78), 1.1)), 0, vq=True)
    texture("longneck", rgb(grade("longneck", 1.15, 1.35, (.92, .95, .78))), 0, vq=True)
    a = grade("soldier", 1.0, 1.25)
    # Ruiz: dunklere Haut, verblichene und verdreckte Uniform
    skin = smooth(.06, .16, a[..., 0] - a[..., 2] - .15 * a[..., 0])[..., None] * smooth(.25, .4, a[..., 0])[..., None]
    texture("soldier", rgb(a * (1 - skin * (.13, .15, .15))), 0, vq=True)      # Hände wie die Gesichter
    dirt = (.72 + .5 * noise(a.shape[0], 6, 63, 5))[..., None]
    texture("ruiz", rgb(a * skin * (.74, .62, .54) + a * (1 - skin) * dirt * (1.08, .98, .86)).resize((512, 512), Image.LANCZOS), 0, vq=True)
    for f in sorted(ART.glob("head_*.png")):              # Gesichter: gröbere Stufen etwas geschärft
        texture(f.stem, Image.open(f).convert("RGB"), 0, vq=True)
    texture("rifle", rgb(grade("rifle", .9, 1.1)), 0, vq=True)
    a = grade("enemy", 1.0, 1.2)
    skin = smooth(.12, .22, a[..., 0] - a[..., 2] - .15 * a[..., 0])[..., None] * smooth(.4, .55, a[..., 0])[..., None]
    texture("enemy", rgb(a * (1 - skin * (.24, .24, .20))), 0, vq=True)
    texture("hands", rgb(grade("hands", 1.0, 1.1)), 0, vq=True)
    y, x = np.mgrid[0:128, 0:128] / 128                    # Stahl: Bürstspuren, Flecken, blanke Kratzer
    brush = noise(128, 64, 41, 1)
    steel = .78 + .07 * (np.roll(brush, 1, 1) + brush + np.roll(brush, -1, 1) - 1.5) / 1.5 + .16 * (noise(128, 5, 42, 3) - .5)
    steel += .16 * (noise(128, 32, 43, 2) > .84)
    texture("m60", rgb(np.clip(np.dstack([steel] * 3), 0, 1)), 0, vq=False)
    texture("ak", rgb(grade("ak", .9, 1.15)), 0, vq=True)
    # Hubschrauber, Hütten und Hausrat teilen sich ein Blatt
    sheet = Image.new("RGB", (1024, 1024))
    for name, (x, y, n) in SHEET.items():
        a = grade(name, 1.0, 1.15)
        if name in ("huey", "hut_b"):                  # helle Stellen der Vorlage: Grundierung, freigestelltes Stroh
            pale = smooth(.42, .62, a.min(2))[..., None]
            if name == "huey":
                a = np.maximum(a, (.17, .18, .15))         # Kabine: sonst schwarz in der Nacht
            a = a * (1 - pale) + np.array((.34, .36, .25) if name == "huey" else (.50, .40, .26)) * pale * (.6 + .5 * a.mean(2, keepdims=True))
        sheet.paste(rgb(a).resize((n, n), Image.LANCZOS), (x, y))
    texture("things", sheet, 0, vq=True)
    sheet = Image.new("RGB", (1024, 1024), (90, 76, 58))
    for name, (x, y, n) in SHEET2.items():
        a = grade(name, 1.0, 1.15)
        if name == "face":                             # wie der Stein der Pyramide
            a = a.mean(2, keepdims=True) * np.array((1.15, 1.02, .80))
        if name == "totem":
            a = a * np.array((1.9, 1.6, 1.25))
        sheet.paste(rgb(a).resize((n, n), Image.LANCZOS), (x, y))
    texture("things2", sheet, 0, vq=True)
    for name in ("warrior", "warrior2", "priest"):
        texture(name, rgb(grade(name, .88, 1.3)), 0, vq=True)
    for f in [*ART.glob("*.skn"), *ART.glob("*.msh")]:
        if f.name == "helm2.msh":
            continue                                       # kommt aus winter()
        if f.name in ("knight.skn", "norman.skn", "artus.skn", "mabon.skn", "merlin.skn"):
            (OUT / f.name).write_bytes(clench(f.read_bytes()))
            continue
        d = f.read_bytes()
        name = f.stem[:-1] if f.stem[-1].isdigit() and f.stem != "m60" else f.stem
        sheets = {**SHEET, **SHEET2, **SHEET3, **SHEET4, **SHEET5, **SHEET6, **SHEET7, **SHEET8, **SHEET9, "wingl": SHEET7["flyer"], "wingr": SHEET7["flyer"]}
        if name in sheets:
            x, y, n = sheets[name]
            d = bytearray(d)
            if name == "church":
                d[8:12] = struct.pack("<I", 18)            # eigenes Bild an der Stelle der Häuser von Camelot
            count, = struct.unpack_from("<I", d, 16)
            v = np.frombuffer(d, "<f4", count * 6, 24).reshape(-1, 6)
            e = 1.5 / n                                # Rand gegen Überlaufen in kleineren Stufen
            v[:, 3:5] = (np.array([x, y]) + np.clip(v[:, 3:5], e, 1 - e) * n) / 1024
        elif name in ("m60", "ak", "ak_far"):
            d = d[:8] + struct.pack("<I", M60 if name == "m60" else AK) + d[12:]
        (OUT / f.name).write_bytes(d)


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
    # Flammen: 16 Bilder zu 64 x 64, Rauschen zieht nach oben durch eine Zungenform
    fire = np.zeros((256, 256, 4))
    y, x = np.mgrid[0:64, 0:64] / 63
    n1, n2 = noise(64, 4, 73, 4), noise(64, 6, 74, 3)
    for k in range(16):
        a, b = np.roll(n1, -k * 4, 0), np.roll(n2, -k * 8, 0)
        up = 1 - y
        bend = (a - .5) * .55 * up
        width = .40 * (1 - up) ** .55 * smooth(0, .10, up) + .03
        body = 1 - np.abs(x - .5 + bend) / width
        heat = np.clip(body * 1.1 + (b - .5) * 1.6 - up * .35, 0, 1) * smooth(.0, .06, up) * smooth(1, .86, up)
        col = ramp(heat, (.55, .06, .0), (.95, .30, .03), (1, .62, .12), (1, .93, .55))
        cell = np.dstack([col, np.clip(heat * 2.2, 0, 1)])
        cy, cx = k // 4 * 64, k % 4 * 64
        fire[cy:cy + 64, cx:cx + 64] = cell
    texture("fire", Image.fromarray((fire * 255).astype("u1"), "RGBA"), 2, False, vq=True)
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


GROUND, GRASS, ROCK, BARK, FOLIAGE, WATER, METAL, SOLDIER, FOLIAGE2, RIFLE, HANDS, THINGS, M60, AK = range(14)
Q = .5   # ein Feld des Blattatlas
FROND, FERN, CLUMP, TUFT = (0, 0), (Q, 0), (0, Q), (Q, Q)            # im Feld FERN: links Wedel, rechts Taro und Fensterblatt
BROAD, LIANA, SHRUB, CURTAIN = (0, 0), (Q, 0), (0, Q), (Q, Q)      # zweiter Atlas


def atlas(cell, pts):
    e = .008
    return [(cell[0] + e + (Q - 2 * e) * u, cell[1] + e + (Q - 2 * e) * v) for u, v in pts]


def half(cell, pts):                       # linke Hälfte eines Feldes
    return [(cell[0] + .006 + (Q / 2 - .012) * u, cell[1] + .004 + (Q - .008) * v) for u, v in pts]


def quarter(k, pts):                       # einzelnes Blatt: 0 Taro, 1 Fensterblatt
    return [(.75 + .006 + .238 * u, .25 * k + .006 + .238 * v) for u, v in pts]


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


def small_plants(models):
    def cross(cell, w, h, n, lean):
        m = Mesh()
        for k in range(n):
            a = math.pi * k / n + .3
            d = np.array([math.cos(a), math.sin(a), 0]) * w / 2
            o = np.array([-d[1], d[0], 0]) * lean
            m.quad([-d + (0, 0, -.06), d + (0, 0, -.06), d + o + (0, 0, h), -d + o + (0, 0, h)], atlas(cell, [(0, 1), (1, 1), (1, 0), (0, 0)]), (1, 1, 1), (0, 0, 1), [.62, .62, 1, 1])
        return m
    r = np.random.default_rng(31)
    m = Mesh()                             # Farn aus gebogenen Wedeln
    for k in range(9):
        a, l, rise = k * 2.4 + r.uniform(-.2, .2), r.uniform(.95, 1.25), r.uniform(.45, 1.05)
        d, o = np.array([math.cos(a), math.sin(a), 0]), np.array([-math.sin(a), math.cos(a), 0]) * r.uniform(.24, .30)
        prev = None
        for t in (0, .5, 1):
            p = d * l * (.03 + .97 * t ** 1.1) * (1.25 - rise * .45) + np.array([0, 0, -.03 + rise * math.sin(t * 2.1)])
            row = (p - o, p + o, 1 - t)
            if prev:
                m.quad([prev[0], prev[1], row[1], row[0]], half(FERN, [(0, prev[2]), (1, prev[2]), (1, row[2]), (0, row[2])]), (1, 1, 1), (d[0] * .4 * t, d[1] * .4 * t, 1), [.55 if t < .6 else .9] * 2 + [.9 if t < .6 else 1.05] * 2)
            prev = row
    models["fern"] = save_mesh("fern", [(FOLIAGE, 1, m)])
    models["tuft"] = save_mesh("tuft", [(FOLIAGE, 1, cross(TUFT, 1.3, .75, 2, .3))])
    # Schachtelhalm: gegliederter Stängel mit Quirlen
    stem, whorl = Mesh(), Mesh()
    stem.tube([(0, 0, -.2), (.05, 0, 2.4), (.2, .1, 5.0)], [.14, .11, .03], 4, (.62, .95, .5), 1)
    for z, s in ((1.2, 1.0), (2.1, .95), (3.0, .8), (3.8, .6), (4.5, .4)):
        for a in (.2, .2 + math.pi / 2):
            d = np.array([math.cos(a), math.sin(a), 0]) * s
            c = np.array([.03 * z, 0, z])
            whorl.quad([c - d - (0, 0, .15), c + d - (0, 0, .15), c + d + (0, 0, s * .7), c - d + (0, 0, s * .7)], atlas(TUFT, [(0, 1), (1, 1), (1, 0), (0, 0)]), (.85, 1, .8), (0, 0, 1))
    m = Mesh()                             # einzelne große Blätter ragen aus dem Strauch
    for k in range(7):
        a, l = k * 2.4 + .5, r.uniform(.62, .85)
        d, o = np.array([math.cos(a), math.sin(a), 0]), np.array([-math.sin(a), math.cos(a), 0]) * l * .5
        c = d * r.uniform(.55, .95) + (0, 0, r.uniform(1.15, 1.75))
        m.quad([c - o, c + o, c + o + d * l * .8 - (0, 0, l * .45), c - o + d * l * .8 - (0, 0, l * .45)], quarter(k % 2, [(0, 1), (1, 1), (1, 0), (0, 0)]), (1, 1, 1), (d[0] * .5, d[1] * .5, 1), [.75, .75, 1.05, 1.05])
    models["shrub"] = save_mesh("shrub", [(FOLIAGE2, 1, cross(SHRUB, 3.0, 2.1, 4, .25)), (FOLIAGE, 1, m)])
    models["horsetail"] = save_mesh("horsetail", [(BARK, 0, stem), (FOLIAGE, 1, whorl)])


def giant():
    """Urwaldriese mit Brettwurzeln, breiter Krone und Lianen."""
    r = np.random.default_rng(21)
    trunk, leaves, vines = Mesh(), Mesh(), Mesh()
    trunk.tube([(0, 0, -.8), (0, 0, 1.6), (.1, 0, 6), (.2, .2, 12), (.1, .3, 17)], [1.05, .74, .60, .48, .22], 8, (.92, .92, .86), .25, 3)
    for k in range(5):
        a = k * 1.257 + r.uniform(-.2, .2)
        d, o = np.array([math.cos(a), math.sin(a), 0]), np.array([-math.sin(a), math.cos(a), 0]) * .10
        foot, top, inner = d * r.uniform(1.9, 2.5) - (0, 0, .4), d * .55 + (0, 0, r.uniform(2.4, 3.4)), d * .4 - (0, 0, .4)
        for side in (-1, 1):
            q = [inner + o * side, foot + o * side * .4, foot + o * side * .4 + (0, 0, .35), top + o * side * .5]
            trunk.quad(q, [(0, 1), (.8, 1), (.8, .8), (0, 0)], (.85, .86, .78), o * side)
    for k in range(5):
        a, z = k * 1.257 + .5, r.uniform(11, 14.5)
        trunk.tube([(.1, .2, z), (4.2 * math.cos(a), 4.2 * math.sin(a), z + 2.6)], [.28, .10], 4, (.88, .88, .8), .3)
    for k in range(17):
        a, ring = k * 2.4, 0 if k < 2 else 2.6 if k < 7 else 5.4
        z = 18.4 if k < 2 else r.uniform(16.4, 17.8) if k < 7 else r.uniform(13.6, 16)
        c = np.array([ring * math.cos(a), ring * math.sin(a), z]) + r.uniform(-.4, .4, 3)
        s = r.uniform(2.7, 3.4)
        e1, e2 = np.array([-math.sin(a), math.cos(a), 0]) * s, np.array([-math.cos(a) * .6, -math.sin(a) * .6, .78]) * s
        lo, hi = .50 + .03 * (z - 13), .80 + .05 * (z - 13)
        leaves.quad([c - e1 - e2, c + e1 - e2, c + e1 + e2, c - e1 + e2], atlas(CLUMP, [(0, 1), (1, 1), (1, 0), (0, 0)]), (.92, .98, .92), (math.cos(a) * .5, math.sin(a) * .5, .8), [lo, lo, hi, hi])
    for k in range(6):
        a, ring, w = k * 1.05 + .3, r.uniform(2.2, 4.8), r.uniform(.5, .8)
        c, o = np.array([ring * math.cos(a), ring * math.sin(a), 0]), np.array([-math.sin(a), math.cos(a), 0]) * w
        lo, hi = r.uniform(2.2, 7), 14.5
        vines.quad([c - o + (0, 0, lo), c + o + (0, 0, lo), c + o + (0, 0, hi), c - o + (0, 0, hi)], atlas(LIANA, [(0, 1), (1, 1), (1, 0), (0, 0)]), (.95, 1, .9), (0, 0, 1), [.62, .62, .8, .8])
    for a in (.8, 2.9, 5.0):
        c, o = np.array([.72 * math.cos(a), .72 * math.sin(a), 0]), np.array([-math.sin(a), math.cos(a), 0]) * .8
        vines.quad([c - o + (0, 0, 3), c + o + (0, 0, 3), c + o + (0, 0, 8), c - o + (0, 0, 8)], atlas(CURTAIN, [(0, 1), (1, 1), (1, 0), (0, 0)]), (.9, 1, .9), (0, 0, 1), [.7, .7, .85, .85])
    return save_mesh("giant", [(BARK, 0, trunk), (FOLIAGE, 1, leaves), (FOLIAGE2, 1, vines)])


def broadleaf():
    r = np.random.default_rng(22)
    m = Mesh()
    for k in range(6):
        a, l, rise = k * 2.4, r.uniform(1.7, 2.3), r.uniform(1.1, 2.0)
        d, o = np.array([math.cos(a), math.sin(a), 0]), np.array([-math.sin(a), math.cos(a), 0])
        prev = None
        for q in range(4):
            t = q / 3
            p = d * l * (.06 + .56 * t) + np.array([0, 0, .05 + rise * math.sin(t * 1.45) * 1.15])
            row = (p - o * .46, p + o * .46, 1 - t)
            if prev:
                m.quad([prev[0], prev[1], row[1], row[0]], atlas(BROAD, [(0, prev[2]), (1, prev[2]), (1, row[2]), (0, row[2])]), (1, 1, .95), (d[0] * .4 * t, d[1] * .4 * t, 1), [.58 + .3 * (t - .5)] * 2 + [.72 + .28 * t] * 2)
            prev = row
    return save_mesh("broadleaf", [(FOLIAGE2, 1, m)])


def bamboo():
    """Horst aus schlanken Halmen, oben überhängend, mit Blattbüscheln."""
    r = np.random.default_rng(41)
    stems, leaves = Mesh(), Mesh()
    for k in range(7):
        a, d = k * 2.4, r.uniform(.05, .42)
        x, y = d * math.cos(a), d * math.sin(a)
        h, lean = r.uniform(5.6, 8.2), r.uniform(.5, 1.5)
        pts = [(x + lean * t * t * math.cos(a), y + lean * t * t * math.sin(a), h * t - .2 - .5 * t ** 4) for t in (0, .35, .7, 1)]
        stems.tube(pts, [.055, .05, .036, .012], 4, tuple(np.array((.72, .92, .42)) * r.uniform(.75, 1.05)), .8)
        for t in (.45, .62, .78, .93):
            b, s = a + r.uniform(-1.6, 1.6), r.uniform(.8, 1.25)
            c = np.array([x + lean * t * t * math.cos(a), y + lean * t * t * math.sin(a), h * t + .1])
            e1, out = np.array([-math.sin(b), math.cos(b), 0]) * s, np.array([math.cos(b), math.sin(b), 0]) * s
            leaves.quad([c - e1, c + e1, c + e1 + out * .7 - (0, 0, s * 1.3), c - e1 + out * .7 - (0, 0, s * 1.3)], atlas(TUFT, [(0, 1), (1, 1), (1, 0), (0, 0)]), (.95, 1, .75), (math.cos(b) * .5, math.sin(b) * .5, 1), [1, 1, .62, .62])
    return save_mesh("bamboo", [(BARK, 0, stems), (FOLIAGE, 1, leaves)])


def log():
    """Umgestürzter, bewachsener Stamm längs der x-Achse."""
    m, moss = Mesh(), Mesh()
    m.tube([(-3.3, .1, .35), (-1.2, 0, .38), (1.2, -.05, .34), (3.2, .1, .22)], [.46, .42, .38, .30], 8, (.80, .84, .70), .3, 2, True)
    m.tube([(.6, 0, .5), (1.2, .5, 1.3)], [.12, .05], 4, (.8, .84, .7), .3)
    for x, w, a in ((-2.2, 1.0, .3), (.2, 1.2, -.2), (2.1, .8, .5)):
        d = np.array([math.cos(a), math.sin(a), 0]) * w
        moss.quad([(x, 0, .55) - d, (x, 0, .55) + d, (x, .1, 1.35) + d, (x, .1, 1.35) - d], atlas(TUFT, [(0, 1), (1, 1), (1, 0), (0, 0)]), (.95, 1, .95), (0, 0, 1), [.7, .7, 1, 1])
    return save_mesh("log", [(BARK, 0, m), (FOLIAGE, 1, moss)])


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
    return save_mesh("boulder", [(ROCK, 0, m)])


def load_mesh(name):
    """Netz aus tools/import_models.py als Ecken und Dreiecke, Streifen aufgelöst."""
    d = (OUT / f"{name}.msh").read_bytes()
    tex, _, n, words = struct.unpack_from("<IIII", d, 8)
    v = np.frombuffer(d, "<f4", n * 6, 24).reshape(-1, 6)
    c = np.frombuffer(d, "<u4", n * 6, 24).reshape(-1, 6)[:, 5]
    w, tris, i = np.frombuffer(d, "<u2", words & 0x7fffffff, 24 + n * 24), [], 0
    while w[i]:
        q = w[i + 1:i + 1 + w[i]]
        tris += [(q[k], q[k + 1], q[k + 2]) if k % 2 == 0 else (q[k + 1], q[k], q[k + 2]) for k in range(len(q) - 2)]
        i += 1 + w[i]
    return tex, v[:, :5].astype(float), np.stack([c >> 16 & 255, c >> 8 & 255, c & 255], 1) / 255, tris


def helicopter():
    """Der Hubschrauber aus dem Vorspiel nach dem Aufschlag: auf die Seite
    gekippt, Heck abgerissen, die Blätter im Sand."""
    tex, V, C, tris = load_mesh("huey0")
    m, metal = Mesh(), Mesh()
    cut = -3.1
    for tail in (0, 1):
        # Rumpf: 24 Grad gerollt, Nase tief. Heck: ein Stück weiter, verdreht
        roll, yaw, pitch, at = ((.34, 0, -.07, (0, 0, -.12)), (-1.0, .75, .05, (-2.2, -1.9, -.75)))[tail]
        cr, sr, cy, sy, cp, sp = math.cos(roll), math.sin(roll), math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch)
        R = np.array([[cy, -sy, 0], [sy, cy, 0], [0, 0, 1]]) @ np.array([[cp, 0, -sp], [0, 1, 0], [sp, 0, cp]]) @ np.array([[1, 0, 0], [0, cr, -sr], [0, sr, cr]])
        base = np.array([-4.0, 0, 1.45]) if tail else np.zeros(3)
        new = {}
        for t in tris:
            x = V[list(t), 0]
            if (x.max() > cut) == bool(tail) or (not tail and x.min() < cut - .9):
                continue
            idx = []
            for q in t:
                if q not in new:
                    p = V[q, :3].copy()
                    p[0] = max(p[0], cut - .35) if not tail else p[0]
                    p = R @ (p - base) + base + at
                    n = 1.35 * (.62 + .25 * p[2] / 2.5)
                    dirt = 1 - .55 * float(smooth(1.6, .1, abs(V[q, 0] - cut)))   # Ruß an der Bruchstelle
                    new[q] = m.vert(p, V[q, 3:5], np.clip(C[q] * n * dirt, 0, 1))
                idx.append(new[q])
            m.t.append(tuple(idx))
    dark = (.42, .43, .40)
    metal.tube([(-.3, -.75, 2.35), (-.32, -.95, 2.95)], [.09, .07], 6, dark, 1)
    metal.box((2.6, -1.6, 2.35), (6.2, .5, .05), dark, -.32, 3)
    metal.box((-1.9, -4.6, .12), (4.8, .5, .05), dark, 1.1, 2)
    metal.box((3.4, 4.4, .08), (3.2, .5, .05), dark, .6, 2)
    return save_mesh("wreck", [(tex, 0, m), (METAL, 0, metal)])


def trap():
    """Peitschenfalle: gespannter Bambusarm längs x mit Rahmen voller Spieße,
    die nach +y zeigen. Dazu Wundflächen für die Opfer."""
    m = Mesh()
    cane = (.80, .88, .46)
    m.tube([(0, 0, 0), (1.8, .06, .02), (3.5, .0, .0)], [.055, .05, .04], 5, cane, .8)
    for z in (-.38, 0, .38):
        m.tube([(2.75, .03, z), (3.75, .03, z)], [.028, .024], 4, cane, .8)
        for x in (2.9, 3.2, 3.5):
            m.tube([(x, .0, z + .06), (x + .02, .40, z + .07)], [.024, .019], 4, (.95, .92, .66), .8)
            m.tube([(x + .02, .40, z + .07), (x + .03, .80, z + .08)], [.019, .003], 4, (.55, .10, .06), .8)
    for x in (2.85, 3.65):
        m.tube([(x, .05, -.48), (x, .05, .48)], [.026, .022], 4, cane, .8)
    save_mesh("whip", [(BARK, 0, m)])
    m = Mesh()                                          # Stumpf, Achse x
    m.tube([(-.05, 0, 0), (.02, 0, 0), (.06, .01, 0), (.085, 0, .01)], [.062, .066, .05, .012], 7, (.42, .05, .04), 3)
    m.tube([(.05, 0, 0), (.13, .01, .01)], [.016, .012], 5, (.85, .78, .66), 3, 1, True)
    save_mesh("stump", [(GROUND, 0, m)])


def props():
    """Funkgerät und Verband, Mitte unten im Ursprung."""
    m = Mesh()
    green, dark = (1, 1, .9), (.45, .46, .42)
    m.box((0, 0, .20), (.15, .30, .40), green, uv=1)
    m.box((0, 0, .415), (.145, .29, .035), dark, uv=.5)
    m.box((.085, 0, .22), (.03, .26, .30), (.8, .82, .7), uv=.6)
    for y in (-.09, -.03, .03, .09):
        m.tube([(.02, y, .43), (.02, y, .455)], [.017, .015], 6, dark, 1, 1, True)
    m.tube([(-.05, .12, .42), (-.05, .12, 1.0), (-.03, .10, 1.55)], [.007, .004, .002], 4, (.35, .36, .30), 1)
    m.tube([(.03, -.02, .47), (.10, -.10, .475)], [.022, .022], 6, dark, 1, 1, True)      # Hörer
    save_mesh("radio", [(METAL, 0, m)])
    m = Mesh()
    white = (1, .97, .88)
    m.tube([(-.085, 0, 0), (-.03, 0, 0), (.03, 0, 0), (.085, 0, 0)], [.096, .101, .101, .094], 10, white, 6)
    m.quad([(-.05, -.032, .098), (.045, -.036, .098), (.055, .030, .098), (-.04, .036, .098)], [(0, 0), (.2, 0), (.2, .2), (0, .2)], (.62, .10, .08), (0, 0, 1))
    save_mesh("bandage", [(GROUND, 0, m)])


def raster(parts, project, W, H):
    """Zeichnet ein Modell mit Textur und Tiefe in ein RGBA-Bild. `project`
    macht aus Punkten (n, 3) Bildpunkte und Tiefe (n, 3)."""
    img, zb = np.zeros((H, W, 4), "u1"), np.full((H, W), -1e9)
    for tex, _, m in parts:
        T = SHEETS[tex]
        h = T.shape[0]
        V = np.array([v[:5] for v in m.v])
        C = np.array([v[5] for v in m.v])
        P = project(V[:, :3])
        for tri in m.t:
            t = list(tri)
            p, v, col = P[t], V[t], C[t]
            x0, y0 = np.maximum(np.floor(p[:, :2].min(0)), 0).astype(int)
            x1, y1 = np.minimum(np.ceil(p[:, :2].max(0)), (W - 1, H - 1)).astype(int)
            den = (p[1, 0] - p[0, 0]) * (p[2, 1] - p[0, 1]) - (p[2, 0] - p[0, 0]) * (p[1, 1] - p[0, 1])
            if abs(den) < 1e-6 or x1 < x0 or y1 < y0:
                continue
            gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + .5, np.arange(y0, y1 + 1) + .5)
            b1 = ((gx - p[0, 0]) * (p[2, 1] - p[0, 1]) - (p[2, 0] - p[0, 0]) * (gy - p[0, 1])) / den
            b2 = ((p[1, 0] - p[0, 0]) * (gy - p[0, 1]) - (gx - p[0, 0]) * (p[1, 1] - p[0, 1])) / den
            w = np.stack([1 - b1 - b2, b1, b2])
            uv, z = np.tensordot(w, v[:, 3:5], (0, 0)), np.tensordot(w, p[:, 2], (0, 0))
            px = T[(uv[..., 1] * h).astype(int) % h, (uv[..., 0] * h).astype(int) % h]
            ok = (w.min(0) >= 0) & (px[..., 3] > 90) & (z > zb[y0:y1 + 1, x0:x1 + 1])
            c = np.tensordot(w, col, (0, 0))
            sub = img[y0:y1 + 1, x0:x1 + 1]
            sub[ok, :3] = (px[ok, :3] * np.clip(c[ok], 0, 1)).astype("u1")
            sub[ok, 3] = 255
            zb[y0:y1 + 1, x0:x1 + 1][ok] = z[ok]
    return img


# Fernbilder: Feld im Bild, halbe Breite und Höhe in Metern. Dieselben Zahlen
# stehen in src/render.cpp (KINDS).
SLOTS = {"palm": (0, 0, 128, 256, 4.6, 9.2), "tree": (128, 0, 128, 256, 4.6, 14.6), "giant": (256, 0, 256, 256, 9.0, 21.0),
         "broadleaf": (0, 256, 128, 128, 1.9, 2.8), "shrub": (128, 256, 128, 128, 1.7, 2.3), "horsetail": (256, 256, 128, 256, 1.5, 5.6),
         "fern": (384, 256, 128, 128, 1.15, 1.2), "tuft": (384, 384, 128, 128, .8, .8), "bamboo": (0, 384, 256, 128, 3.0, 8.4)}


def billboards(models):
    img = np.zeros((1024, 1024, 4), "u1")
    for name, (*place, half, height) in SLOTS.items():
        x, y, w, h = (q * 2 for q in place)
        img[y:y + h, x:x + w] = raster(models[name], lambda p: np.stack([(p[:, 0] + half) / (2 * half) * w, (1 - p[:, 2] / height) * h, -p[:, 1]], 1), w, h)
    texture("billboard", Image.fromarray(img, "RGBA"), 1, vq=True)


# ------------------------------------------------------------- Schattenkarte

def shadow_map(objs, models, H, name="shadow", wreck=WRECK, behind=None):
    """Schatten aller festen Dinge, 1024 x 1024 mit 16 Stufen über der Insel.
    Jede Pflanze wirft ihre echte Silhouette in Richtung der Sonne."""
    big, res = 2048, SIZE / 2048
    canvas = Image.new("L", (big, big), 0)
    names = {15: "oak", 16: "maple", 17: "birch", 18: "corn", 0: "palm", 1: "tree", 3: "boulder", 5: "horsetail", 6: "giant", 7: "broadleaf", 8: "shrub", 9: "log", 11: "fir", 12: "snag", 13: "crag"}
    stamps, turns, half = {}, 12, 26.0
    n = int(2 * half / res)

    def stamp(name, rot):
        c, q = math.cos(rot), math.sin(rot)
        def project(p):
            z = np.maximum(p[:, 2], 0)
            x, y = p[:, 0] * c - p[:, 1] * q - SUN[0] / SUN[2] * z, p[:, 0] * q + p[:, 1] * c - SUN[1] / SUN[2] * z
            return np.stack([(x + half) / res, (y + half) / res, z], 1)
        return Image.fromarray(raster(models[name], project, n, n)[..., 3], "L")

    def paste(im, x, y):
        at = (int(x / res - im.width / 2), int(y / res - im.height / 2))
        canvas.paste(255, at, im)

    dr = ImageDraw.Draw(canvas)
    for kind, x, y, _, _, s in objs:                   # weicher Fleck unter Kleinpflanzen
        if kind in (2, 4):
            r = (.75 if kind == 2 else .4) * s / res
            dr.ellipse([x / res - r, y / res - r, x / res + r, y / res + r], fill=120 if kind == 2 else 70)
    for kind, x, y, _, rot, s in objs:
        if kind not in names:
            continue
        key = (kind, int(rot / (2 * math.pi) * turns) % turns)
        if key not in stamps:
            stamps[key] = stamp(names[kind], (key[1] + .5) * 2 * math.pi / turns)
        im = stamps[key]
        paste(im.resize((max(1, int(n * s)),) * 2, Image.BILINEAR), x, y)
    if wreck:
        paste(stamp("wreck", 2.5), *wreck)
    if behind:                                         # Bauwerk als Höhenfunktion: Strahl zur Sonne
        g = (np.arange(1024) + .5) * SIZE / 1024
        X, Y = np.meshgrid(g, g)
        i, j = (np.minimum((q / CELL).astype(int), N) for q in (X, Y))
        dark = np.zeros((1024, 1024), bool)
        for t in np.arange(.5, 60, .7):
            dark |= behind(X + SUN[0] / SUN[2] * t, Y + SUN[1] / SUN[2] * t, H[j, i] + t)
        canvas.paste(235, (0, 0), Image.fromarray((dark * 255).astype("u1")).resize((big, big)))
    a = np.asarray(canvas.filter(ImageFilter.GaussianBlur(1.1)).resize((1024, 1024), Image.BOX)) / 255
    # Texel als Halbbytes, verschränkt wie der PVR sie erwartet
    level = np.rint(a * 15).astype("u1")
    flat = np.zeros(1024 * 1024, "u1")
    flat[twiddle_index(1024)] = level
    (OUT / f"{name}.tex").write_bytes(struct.pack("<IIIII12x", 1024, 3, 0, 1024 * 512, 0) + (flat[0::2] | flat[1::2] << 4).tobytes())
    Image.fromarray((255 - a * 200).astype("u1")[::-1]).save(PREVIEW / f"{name}.png")
    # mittlere Beschattung je Geländepunkt, für die Ferne und das Licht der Pflanzen
    soft = np.asarray(Image.fromarray((a * 255).astype("u1")).filter(ImageFilter.GaussianBlur(3.5))) / 255
    k = np.minimum((np.arange(N + 1) * CELL / SIZE * 1024).astype(int), 1023)
    return soft[np.ix_(k, k)]


# ------------------------------------------------------------ Schrift, Töne

def font():
    chars = [chr(c) for c in range(32, 127)] + list("ÄÖÜäöüß–…„“”’")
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
    t = T(.42)
    pitch = np.where(t < .16, 1250 + 3200 * t, 1900 - 1400 * (t - .2))       # Pfiff als Warnung
    save("whistle", (np.sin(2 * np.pi * np.cumsum(pitch) / rate) + .12 * band(r.standard_normal(len(t)), 900, 2600)) * np.minimum(t * 60, 1) * np.minimum((.42 - t) * 25, 1) * (abs(t - .18) > .02), .7)
    # Vorspiel
    t = T(.42)
    save("ak", r.standard_normal(len(t)) * np.exp(-t * 34) + band(r.standard_normal(len(t)), 90, 520) * 4 * np.exp(-t * 14))
    t = T(.30)
    save("gun", r.standard_normal(len(t)) * np.exp(-t * 38) * .8 + band(r.standard_normal(len(t)), 45, 300) * 6 * np.exp(-t * 15))
    t = T(2.3)
    boom = band(r.standard_normal(len(t)), 25, 130) * 7 * np.exp(-t * 2.0) + band(r.standard_normal(len(t)), 100, 900) * 2.2 * np.exp(-t * 4.5) + r.standard_normal(len(t)) * np.exp(-t * 16)
    save("boom", np.tanh(boom * 1.3) * np.minimum((2.3 - t) * 4, 1))
    t = T(3.2)
    swell = np.exp(-((t - 1.35) / .55) ** 2) + .25 * np.exp(-((t - 1.9) / .8) ** 2)
    save("jet", (band(r.standard_normal(len(t)), 180, 2600) + 1.6 * band(r.standard_normal(len(t)), 60, 260) + .25 * np.sin(2 * np.pi * np.cumsum(1500 - 620 * smooth(1.0, 1.9, t)) / rate)) * swell)
    t = T(.85)
    save("scream", voice(430 + 260 * np.sin(np.pi * np.minimum(t / .8, 1)) + 18 * np.sin(t * 60), .45, t, 14, .5) * np.minimum(t * 25, 1) * np.minimum((.85 - t) * 6, 1))
    t = T(1.9)
    save("agony", voice(300 + 120 * np.sin(np.pi * t / 1.9) + 45 * np.sin(t * 9.5) + 14 * np.sin(t * 47), .5, t, 16, .6) * np.minimum(t * 9, 1) * (.55 + .45 * np.sin(t * 9.5) ** 2) * np.minimum((1.9 - t) * 3, 1))
    t = T(.9)
    save("whoosh", band(r.standard_normal(len(t)), 250, 3000) * np.exp(-((t - .3) / .2) ** 2) + .5 * band(r.standard_normal(len(t)), 80, 400) * np.exp(-t * 3), .8)
    t = T(.35)
    save("snap", band(r.standard_normal(len(t)), 700, 4500) * np.exp(-t * 60) + band(r.standard_normal(len(t)), 300, 1400) * np.exp(-np.maximum(t - .12, 0) * 25) * (t > .12) * .9)
    # Kapitel 2
    t = T(.5)
    save("bowshot", np.sin(2 * np.pi * np.cumsum(150 - 90 * np.minimum(t * 6, 1)) / rate) * np.exp(-t * 16) + .8 * band(r.standard_normal(len(t)), 500, 3200) * np.exp(-t * 11) * np.minimum(t * 90, 1), .8)
    t = T(.28)
    save("thunk", band(r.standard_normal(len(t)), 90, 700) * 3 * np.exp(-t * 34) + np.sin(2 * np.pi * 190 * t) * np.exp(-t * 26) + .2 * np.sin(2 * np.pi * 47 * t) * np.exp(-t * 9), .8)
    t = T(.8)
    cry = sum(voice((205 + d + 150 * np.sin(np.pi * np.minimum(t / .55, 1))) * (1 + .02 * np.sin(t * 37 + d)), .35, t, 14, .3) for d in (0, 23, -31))
    save("shout", cry * np.minimum(t * 18, 1) * np.minimum((.8 - t) * 5, 1))
    t = T(2.8)
    syll = np.abs(np.sin(np.pi * t / .47)) ** .6 * (.6 + .4 * (np.floor(t / .47) % 3 != 1))
    notes = np.array([92, 92, 104, 82, 92, 70])[np.minimum((t / .47).astype(int), 5)]
    low = sum(voice(notes * m * (1 + .012 * np.sin(t * 29 + m)), .12, t, 22, .25) * w for m, w in ((1, 1), (.5, .9), (1.5, .35)))
    low += .5 * np.roll(low, rate // 7) + .3 * np.roll(low, rate // 4)      # Hall
    save("chant", low * syll * np.minimum(t * 12, 1) * np.minimum((2.8 - t) * 3, 1))
    t = T(.7)
    crack = band(r.standard_normal(len(t)), 600, 4800) * (r.random(len(t) // 60 + 1)[(np.arange(len(t)) // 60)] > .55)
    save("bolts", crack * np.exp(-t * 6) + np.sin(2 * np.pi * np.cumsum(900 * np.exp(-t * 5) + 90) / rate) * np.exp(-t * 6), .8)
    t = T(.9)
    save("tearing", (band(r.standard_normal(len(t)), 250, 4200) * (.5 + .5 * np.sin(2 * np.pi * (26 + 60 * t) * t)) + np.sin(2 * np.pi * np.cumsum(120 + 900 * t ** 2) / rate) * .5) * np.minimum(t * 9, 1) * np.minimum((.9 - t) * 6, 1))
    # Kapitel 4: Sturmglocke mit ihren schiefen Teiltönen, der knarrende Arm eines Triboks
    t = T(3.4)
    bell = np.zeros(len(t))
    for from_, w in ((0, 1), (1.05, .8), (2.1, .9)):
        q = np.maximum(t - from_, 0)
        for f, l, k in ((.5, 1.1, .5), (1, 1.6, 1), (1.19, 2.0, .7), (1.5, 2.6, .45), (2, 2.4, .8), (2.74, 4.5, .4), (3.76, 7, .25)):
            bell += (t >= from_) * w * k * np.sin(2 * np.pi * 262 * f * q) * np.exp(-q * l)
        bell += (t >= from_) * w * .5 * band(r.standard_normal(len(t)), 900, 4000) * np.exp(-q * 60)
    save("bells", bell * np.minimum((3.4 - t) * 3, 1), .85)
    t = T(1.1)
    pull = np.cumsum(38 + 60 * np.sin(np.pi * np.minimum(t / .7, 1)) + 12 * np.sin(t * 23)) / rate
    creak = band(((pull * 1.0) % 1 < .16) * r.uniform(.5, 1, len(t)), 180, 1900) * np.minimum(t * 8, 1) * (t < .74)
    creak = creak / np.abs(creak).max() + 1.3 * band(r.standard_normal(len(t)), 35, 260) / 1.2 * np.exp(-np.maximum(t - .72, 0) * 12) * (t > .72)
    save("creak", creak * np.minimum((1.1 - t) * 8, 1), .85)
    n = int(rate * 3.2)                                  # Trommeln: vier Takte, in sich geschlossen
    drums = np.zeros(n)
    for b in range(32):
        hit = {0: 1, 3: .5, 4: .8, 6: .45, 7: .6}.get(b % 8, 0) * (1.15 if b % 16 == 0 else 1)
        for f, l, w in (((58, .5, hit),) if b % 8 in (0, 4) else ((104, .25, hit),)):
            if not w:
                continue
            q = T(l)
            s = (np.sin(2 * np.pi * np.cumsum(f * (1 + .7 * np.exp(-q * 40))) / rate) * np.exp(-q * (9 if f < 80 else 17)) + .25 * band(r.standard_normal(len(q)), 150, 1500) * np.exp(-q * 60)) * w
            drums[(b * n // 32 + np.arange(len(q))) % n] += s
    save("drums", drums + .25 * np.roll(drums, rate // 5), .85)
    n = rate * 12 // 11                                  # Rotor: zwölf Schläge, nahtlos
    t = np.arange(n) / rate
    beat = (t * 11) % 1
    chop = band(r.standard_normal(n), 40, 420) * (np.exp(-beat * 7) + .5 * np.exp(-(1 - beat) * 14)) * 2.4 + np.sin(2 * np.pi * 55 * t) * np.exp(-beat * 5) * .8
    whine = .10 * np.sin(2 * np.pi * round(610 * 12 / 11) * 11 / 12 * t) + .35 * band(r.standard_normal(n), 300, 1800)
    save("rotor", chop + whine, .8)
    t = T(2.0)
    crackle = np.zeros(len(t))
    for q in r.integers(0, len(t) - 200, 90):
        crackle[q:q + 180] += r.uniform(.3, 1.4) * r.standard_normal(180) * np.exp(-np.arange(180) / r.uniform(8, 40))
    save("fire", band(r.standard_normal(len(t)), 60, 700) * 1.5 + crackle, .7)
    t = T(5.5)
    # Umgebung: Brandung, Grillen, in sich geschlossene Schleife
    swell = .35 + .65 * np.sin(np.pi * t / 5.5) ** 2
    s = band(r.standard_normal(len(t)), 120, 1300) * swell * 1.6
    s += band(r.standard_normal(len(t)), 3300, 4300) * (.35 + .35 * (np.sin(2 * np.pi * 121 * t / 5.5) > 0))
    save("ambient", s, .55)
    t = T(4.0)
    hum = sum(np.sin(2 * np.pi * round(f * 4) / 4 * t) / k for k, f in enumerate((55, 82.5, 110.25, 165.5, 221), 1))
    save("rift", hum * (.7 + .3 * np.sin(2 * np.pi * t * .5)), .6)

    for f in (ART / "sfx").glob("*.wav"):                # Aufnahmen aus tools/import_sounds.py ersetzen Errechnetes
        (OUT / f.name).write_bytes(f.read_bytes())

    def load(name):
        return np.frombuffer((OUT / f"{name}.wav").read_bytes()[44:], "<i2") / 32768

    # Untergrund: Pflaster klackt, Schnee knirscht
    t = T(.17)
    save("stepstone", band(r.standard_normal(len(t)), 700, 3000) * np.exp(-t * 85) + .8 * band(r.standard_normal(len(t)), 90, 420) * 2 * np.exp(-t * 40) + .35 * band(r.standard_normal(len(t)), 900, 2600) * np.exp(-np.maximum(t - .055, 0) * 80) * (t > .055), .6)
    t = T(.30)
    grain = (r.random(len(t) // 26 + 1) > .45)[np.arange(len(t)) // 26] * r.uniform(.4, 1, len(t))
    save("stepsnow", band(r.standard_normal(len(t)) * grain, 500, 3600) * np.sin(np.pi * np.minimum(t / .27, 1)) ** .7 + .5 * band(r.standard_normal(len(t)), 80, 300) * np.exp(-t * 18), .6)

    def scatter(n, parts):
        """Verteilt Töne über eine geschlossene Schleife: Name, Zahl, Lautstärke, Tonhöhe von bis, dumpf ab."""
        out = np.zeros(n)
        for name, count, loud, lo, hi, dull in parts:
            a = load(name)
            for k in range(count):
                speed = r.uniform(lo, hi)
                q = np.interp(np.arange(0, len(a) - 1, speed), np.arange(len(a)), a)
                q = band(np.concatenate([q, np.zeros(400)]), 60, dull) * loud * r.uniform(.5, 1)
                at = int((k + r.uniform(0, 1)) * n / count)
                np.add.at(out, (at + np.arange(len(q))) % n, q)
        return out + .35 * np.roll(out, rate // 6) + .2 * np.roll(out, rate // 3)
    # Schlacht in der Ferne: Klingen, Schilde, Rufe, alles gedämpft und mit Hall
    save("din", scatter(int(rate * 5.8), (("clash", 26, .8, .8, 1.25, 2600), ("block", 18, .8, .7, 1.1, 1500), ("shout", 11, .5, .75, 1.2, 1700), ("cheer", 5, .8, .7, .95, 1300), ("agony2", 2, .35, .8, 1.1, 1500))), .7)
    # Markt am Abend: Stimmengewirr, aus der Schmiede der Hammer
    n = int(rate * 5.8)
    t = np.arange(n) / rate
    talk = scatter(n, (("cheer", 12, .5, .55, .75, 900), ("shout", 5, .12, .6, .9, 900)))
    anvil = np.zeros(n)
    for k in (0, .62, 1.24, 2.9, 3.52, 4.14):
        q = T(.5)
        ring = sum(np.sin(2 * np.pi * f * q) * np.exp(-q * l) * w for f, l, w in ((1480, 9, 1), (2310, 13, .6), (3890, 22, .4))) + band(r.standard_normal(len(q)), 700, 4000) * np.exp(-q * 90)
        np.add.at(anvil, (int(k * rate) + np.arange(len(q))) % n, ring * r.uniform(.7, 1))
    save("market", talk / np.abs(talk).max() + .16 * anvil / np.abs(anvil).max() + .05 * band(r.standard_normal(n), 100, 500), .6)

    # Kapitel 5: Schwarzpulver. Erst zischt die Pfanne, dann der Schlag, danach rollt es nach
    t = T(1.05)
    late = np.maximum(t - .035, 0)
    save("musketshot", .30 * band(r.standard_normal(len(t)), 1800, 5000) * np.exp(-t * 60) + (t > .035) * (r.standard_normal(len(t)) * np.exp(-late * 30) * 1.1 + band(r.standard_normal(len(t)), 45, 330) * 6 * np.exp(-late * 10) + band(r.standard_normal(len(t)), 300, 1500) * 1.1 * np.exp(-late * 6)) * np.minimum((1.05 - t) * 5, 1))
    a = load("musketshot")
    n = int(rate * 1.9)
    out = np.zeros(n)
    for k in range(26):                                  # Salve: 26 Musketen, nie ganz zugleich
        q = np.interp(np.arange(0, len(a) - 1, r.uniform(.82, 1.25)), np.arange(len(a)), a) * r.uniform(.35, 1)
        at = int(rate * min(abs(r.normal(.10, .12)), .5))
        m = min(len(q), n - at)
        out[at:at + m] += q[:m]
    out += .4 * np.roll(band(out, 60, 900), rate // 5) + .22 * np.roll(band(out, 60, 600), rate // 2)
    save("muskets", np.tanh(out / np.abs(out).max() * 2.4) * np.minimum((1.9 - np.arange(n) / rate) * 3, 1))
    t = T(4.1)                                           # Laden: Papier, Pulver, Ladestock, zwei Stöße, Hahn
    burst = lambda at, lo, hi, w, l: np.where(t > at, band(r.standard_normal(len(t)), lo, hi) * np.exp(-np.maximum(t - at, 0) * l) * w, 0)
    rub = lambda a, b, lo, hi, w: band(r.standard_normal(len(t)), lo, hi) * np.clip((t - a) * 12, 0, 1) * np.clip((b - t) * 12, 0, 1) * w
    ping = lambda at, f, w: np.where(t > at, np.sin(2 * np.pi * f * t) * np.exp(-np.maximum(t - at, 0) * 26) * w, 0)
    save("ramrod", burst(.45, 1500, 5000, 1.0, 30) + rub(.75, 1.15, 2500, 5000, .22) + rub(1.35, 1.65, 1200, 3600, .8) + ping(1.62, 2350, .5) + rub(1.75, 2.05, 900, 2600, .5) + burst(2.05, 200, 1800, 1.5, 45)
         + rub(2.2, 2.45, 900, 2600, .5) + burst(2.5, 200, 1800, 1.5, 45) + rub(2.7, 3.1, 1200, 3600, .7) + ping(3.1, 2100, .5) + burst(3.55, 900, 3800, 1.3, 70) + burst(3.72, 900, 3800, 1.6, 60))
    t = T(2.2)
    s = (np.sin(2 * np.pi * np.cumsum(38 + 60 * np.exp(-t * 14)) / rate) * 3.2 * np.exp(-t * 4) + r.standard_normal(len(t)) * 1.4 * np.exp(-t * 22) + band(r.standard_normal(len(t)), 30, 260) * 7 * np.exp(-t * 3.2) + band(r.standard_normal(len(t)), 200, 1200) * 1.5 * np.exp(-t * 3))
    save("cannonshot", np.tanh(s * .8) * np.minimum((2.2 - t) * 3, 1))
    t = T(1.1)                                           # die Kugel kommt
    save("shell", (np.sin(2 * np.pi * np.cumsum(1150 - 520 * t / 1.1) / rate) * .5 + band(r.standard_normal(len(t)), 500, 1700)) * np.minimum(t * 3, 1) * np.minimum((1.1 - t) * 12, 1) * (.3 + t))
    save("din5", scatter(int(rate * 5.8), (("musketshot", 34, .7, .7, 1.05, 1500), ("cannonshot", 3, 1.0, .75, .95, 700), ("shout", 9, .4, .75, 1.1, 1500), ("cheer", 3, .5, .7, .9, 1200), ("agony2", 2, .3, .8, 1.1, 1400))), .7)

    # Gleiche Bühne für alle: Lautheit des stärksten Augenblicks in dB, oben weich begrenzt
    for name, goal in dict(snap=-16, reload=-19, step=-20, stepstone=-19, stepsnow=-19, stomp=-17, thunk=-16, bells=-12, bowshot=-14, chant=-14, bolts=-14, tearing=-13, creak=-13,
                           scream=-10.5, whistle=-12, agony=-11.5, agony2=-11, cut=-14, clash=-12.5, musketshot=-9.5, muskets=-8, ramrod=-19, cannonshot=-7, shell=-15).items():
        a = load(name)
        f = np.fft.rfftfreq(len(a), 1 / rate)
        w = np.fft.irfft(np.fft.rfft(a) * (f / (f + 200)), len(a))
        k = min(int(.12 * rate), len(a))
        g = 10 ** (goal / 20) / np.sqrt(np.convolve(w * w, np.ones(k) / k, "valid").max())
        a = a * g
        hot = np.abs(a) > .6
        a = np.where(hot, np.sign(a) * (.6 + .36 * np.tanh((np.abs(a) - .6) / .36)), a)
        save(name, a, np.abs(a).max())
    for f in (ART / "music").glob("*.snm"):              # aus tools/make_music.py
        (OUT / f.name).write_bytes(f.read_bytes())


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    PREVIEW = OUT.parent / "preview"
    PREVIEW.mkdir(exist_ok=True)
    textures()
    SHEETS = {k: np.asarray(Image.open(PREVIEW / f"{n}.png").convert("RGBA")) for k, n in
              ((ROCK, "rock"), (BARK, "bark"), (FOLIAGE, "foliage"), (METAL, "metal"), (FOLIAGE2, "foliage2"), (THINGS, "things"))}
    models = {"palm": palm(), "tree": tree(), "giant": giant(), "broadleaf": broadleaf(), "log": log(), "bamboo": bamboo(), "boulder": boulder(), "wreck": helicopter()}
    small_plants(models)
    billboards(models)
    world(models)
    winter()
    conifers()
    camelot()
    props()
    trap()
    font()
    sounds()
    print(f"Fertig: {sum(f.stat().st_size for f in OUT.iterdir()) // 1024} KB in {OUT}")
