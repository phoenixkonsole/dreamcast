#!/usr/bin/env python3
"""Karte, Bäume, Bauten und Uniformen von Kapitel 5: Farm, Feld, Hügel und Dorf im Herbst.

    python3 tools/make_war.py romdisk

Orte stehen in src/war.h und werden von dort gelesen. Schreibt war.bin, die
Schattenkarte shadow5.tex, die Blätter autumn.tex und things5.tex, die
Uniformen und die Netze, die nicht aus art/ kommen.
"""
import math
import re
import struct
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

import make_assets as A
from make_assets import BARK, CELL, N, SIZE, THINGS, Mesh, art, hat, noise, path_distance, rgb, smooth, tone

rng = np.random.default_rng(1777)
A.PREVIEW = A.OUT.parent / "preview"
text = (Path(__file__).resolve().parents[1] / "src" / "war.h").read_text()
number = lambda v: float(v.strip().rstrip("f"))


def rows(name):
    body = re.sub(r"//.*", "", re.search(rf"\b{name}\[\] = \{{(.*?)\}};", text, re.S)[1])
    return [[number(v) for v in r.split(",") if v.strip()] for r in re.findall(r"\{([^{}]+)\}", body)]


def spot(n):
    return [number(v) for v in re.search(rf"\b{n}\{{([\d., f]+)\}}", text)[1].split(",")]


ROAD, PATH, FLANK, LANE, SITES = (rows(n) for n in ("ROAD", "PATH", "FLANK", "LANE", "SITES"))
START, CHEST, HILL, PIECE, PIECE2, BRIDGE, SQUARE, CHURCH = (spot(n) for n in ("START", "CHEST", "HILL", "PIECE", "PIECE2", "BRIDGE", "SQUARE", "CHURCH"))
FARM = (172, 178)
CREEK = [(10, 356), (70, 338), (120, 350), (165, 345), (195, 345), (240, 338), (300, 348), (380, 334), (470, 344)]
CORN = (134, 178, 124, 157)                                  # Feld x0, x1, y0, y1
AUTUMN, RUBBLE, HOUSE = 15, 17, 18                           # Nummern in MESH_MAT; 15 ist in Kapitel 3 die Tanne

# ---------------------------------------------------------------- Laub
#
# autumn: 512er Blatt. Oben Laubbüschel und Birkenrinde, in der Mitte die Fernbilder, unten Mais, Gras und Stauden.
MAPLE_C, OAK_C, BIRCH_C, BARK_C = (0, 0, 160, 160), (160, 0, 160, 160), (320, 0, 160, 160), (480, 0, 32, 160)
FAR_MAPLE, FAR_OAK, FAR_BIRCH, FAR_CORN = (0, 160, 128, 256), (128, 160, 176, 256), (304, 160, 112, 256), (416, 160, 96, 256)
LEAF_C, GRASS_C, WEED_C, FALLEN = (0, 416, 160, 40), (160, 416, 128, 96), (288, 416, 128, 96), (416, 416, 96, 96)
RUST = (0, 456, 160, 56)                                     # dürrer Maisstängel


def cell(f, pts, e=1.5):
    return [((f[0] + e + (f[2] - 2 * e) * u) / 512, (f[1] + e + (f[3] - 2 * e) * v) / 512) for u, v in pts]


UP = [(0, 1), (1, 1), (1, 0), (0, 0)]


def flush(im, w, h):
    """Verkleinern ohne dunkle Säume."""
    a = np.asarray(im.convert("RGBA")).astype(float)
    k, q = a.shape[0] // h, a.shape[1] // w
    al = a[..., 3:]
    c = (a[..., :3] * al).reshape(h, k, w, q, 3).sum((1, 3)) / (al.reshape(h, k, w, q, 1).sum((1, 3)) + .01)
    m = al[..., 0].reshape(h, k, w, q).mean((1, 3))
    c[m < 8] = c[m > 90].mean(0)
    return Image.fromarray(np.dstack([c, np.where(m > 90, 255, 0)]).clip(0, 255).astype("u1"), "RGBA")


def dyed(im, stops, t, light):
    """Laub in Herbstfarbe; Holz und Schatten bleiben, was sie sind."""
    a = np.asarray(im).astype(float) / 255
    lum = a[..., :3].mean(2, keepdims=True)
    lum = lum / np.quantile(lum[a[..., 3] > .5], .8)
    wood = smooth(-.01, .05, a[..., 0] - a[..., 1])[..., None]
    c = np.array(A.ramp(np.array(t), *stops))
    a[..., :3] = np.clip((c * np.clip(lum, .25, 1.35) * (1 - wood) + np.array((.34, .27, .22)) * lum * wood) * light, 0, 1)
    return Image.fromarray((a * 255).astype("u1"), "RGBA")


def clump(source, stops, count, size, r, spread=.36, ring=False):
    """Laubbüschel: viele Blätter oder Zweige übereinander, unten dunkel, oben hell."""
    k, n = 3, 160
    W = n * k
    im = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    for q in range(count):
        t = q / count
        d, a = math.sqrt(r.uniform(0, 1)) * spread * W, r.uniform(0, 2 * math.pi)
        x, y = W / 2 + d * math.cos(a), W / 2 + d * math.sin(a) * .92
        s = int(size * k * r.uniform(.75, 1.25))
        light = (.45 + .65 * t) * (1.12 - .42 * y / W)
        leaf = source[r.integers(len(source))]
        leaf = dyed(leaf.resize((max(2, int(leaf.width * s / leaf.height)), s), Image.LANCZOS), stops, np.clip(r.normal(.5, .27), 0, 1), light)
        out = math.degrees(math.atan2(-(y - W / 2), x - W / 2)) - 90 if ring else r.uniform(0, 360)
        leaf = leaf.rotate(out + r.uniform(-35, 35), Image.BICUBIC, expand=True)
        im.alpha_composite(leaf, (int(np.clip(x - leaf.width / 2, 0, W - leaf.width - 1)), int(np.clip(y - leaf.height / 2, 0, W - leaf.height - 1))))
    return flush(im, n, n)


def leaf_shape():
    """Umriss eines Ahornblatts, die Aderung kommt aus der Vorlage."""
    half = [(.50, .02), (.55, .16), (.60, .20), (.66, .17), (.63, .33), (.70, .36), (.80, .24), (.84, .31), (.97, .31), (.92, .42), (.96, .47), (.80, .60), (.82, .66), (.56, .72), (.52, .72), (.515, .98), (.50, .98)]
    pts = half + [(1 - x, y) for x, y in reversed(half)]
    im = Image.new("L", (768, 768))
    ImageDraw.Draw(im).polygon([(x * 768, y * 768) for x, y in pts], fill=255)
    m = im.resize((192, 192), Image.LANCZOS)
    a = np.asarray(art("mapleleaf").convert("RGB").resize((192, 192), Image.LANCZOS)).astype(float)
    y, x = np.mgrid[0:192, 0:192] / 192 - .5
    ribs = np.min([np.abs((x) * math.cos(t) - (y - .12) * math.sin(t)) + 9 * np.maximum(0, -(x * math.sin(t) + (y - .12) * math.cos(t))) for t in (math.pi, 2.2, -2.2, 1.45, -1.45)], axis=0)
    a = a * .55 + 60 + 50 * smooth(.012, .002, ribs)[..., None]
    a[..., 1] *= 1.12                                      # grün heißt hier: wird gefärbt
    return Image.fromarray(np.dstack([a.clip(0, 255), np.asarray(m)]).astype("u1"), "RGBA")


FIRE = [(.50, .10, .05), (.80, .20, .06), (.92, .42, .08), (.94, .66, .16)]
RUSTY = [(.34, .20, .09), (.56, .31, .11), (.66, .42, .15), (.52, .46, .18)]
GOLD = [(.62, .54, .12), (.86, .68, .13), (.95, .80, .24), (.80, .50, .10)]


def sheet():
    r = np.random.default_rng(1701)
    im = Image.new("RGBA", (512, 512), (130, 104, 60, 0))
    im.paste(clump([leaf_shape()], FIRE, 210, 21, r), MAPLE_C[:2])
    im.paste(clump([art(f"oaktwig{k}") for k in range(4)], RUSTY, 46, 62, r, .30, True), OAK_C[:2])
    im.paste(clump([art("birchtwig")], GOLD, 40, 66, r, .30, True), BIRCH_C[:2])
    b = np.asarray(art("birchbark").crop((0, 0, 128, 256)).resize((32, 160), Image.LANCZOS)).astype(float) * (1.0, .98, .94)
    im.paste(Image.fromarray(b.clip(0, 255).astype("u1")), BARK_C[:2])
    # ein dürres Maisblatt, der Stiel links
    a = np.asarray(art("cornleaf").rotate(-90, expand=True).resize((160 * 3, 40 * 3), Image.LANCZOS)).astype(float) / 255
    lum = a.mean(2, keepdims=True) / a.mean()
    x = np.linspace(0, 1, 480)[None, :, None]
    dry = np.clip(.45 + .8 * x + .5 * (noise(480, 6, 71, 3)[:120, :, None] - .5), 0, 1)
    a = lum * (np.array((.52, .56, .22)) * (1 - dry) + np.array((.76, .62, .34)) * dry)
    y = np.abs(np.linspace(-1, 1, 120))[:, None]
    wide = .95 * np.minimum(1, (np.linspace(0, 1, 480) * 7 + .25)) * np.sqrt(np.clip(1 - np.linspace(0, 1, 480) ** 2.2, 0, 1))
    ragged = wide * (1 - .25 * noise(480, 60, 72, 2)[0])
    im.paste(flush(Image.fromarray((np.dstack([a.clip(0, 1), y < ragged]) * 255).astype("u1"), "RGBA"), 160, 40), LEAF_C[:2])
    stalk = np.zeros((56, 160, 4), "u1")
    q = np.linspace(-1, 1, 56)[:, None]
    knot = 1 - .35 * (np.abs((np.linspace(0, 6, 160) % 1) - .5) < .05)
    stalk[..., :3] = (np.array((.66, .60, .34)) * ((1 - .45 * q ** 2) * knot)[..., None] * 255).astype("u1")
    stalk[..., 3] = 255
    im.paste(Image.fromarray(stalk, "RGBA"), RUST[:2])
    # Gras und Stauden
    k = 4
    for f, tall, cols, heads in ((GRASS_C, 1.0, [(188, 160, 92), (164, 146, 78), (206, 182, 116)], None), (WEED_C, .8, [(118, 116, 58), (142, 124, 66)], [(214, 164, 40), (196, 140, 40), (150, 110, 150)])):
        g = Image.new("RGBA", (f[2] * k, f[3] * k), (0, 0, 0, 0))
        d = ImageDraw.Draw(g)
        for q in range(90 if not heads else 46):
            c = cols[r.integers(len(cols))]
            s = r.uniform(.6, 1.12)
            x0, l, a = f[2] * k * r.uniform(.2, .8), f[3] * k * r.uniform(.5, .97) * tall, r.uniform(-.42, .42)
            A.blade(d, x0, f[3] * k * .99, -math.pi / 2 + a, l, k * r.uniform(2.4, 4.2), tuple(int(v * s) for v in c) + (255,), r.uniform(-.5, .5))
            if heads:
                h = heads[r.integers(len(heads))]
                for _ in range(16):
                    t = r.uniform(.7, 1.05)
                    px, py = x0 + math.sin(a) * l * t * 1.05 + r.normal(0, 3 * k), f[3] * k * .99 - math.cos(a) * l * t + r.normal(0, 2 * k)
                    e = k * r.uniform(1.2, 2.4)
                    d.ellipse([px - e, py - e, px + e, py + e], fill=tuple(int(v * r.uniform(.7, 1.1)) for v in h) + (255,))
        im.paste(flush(g, f[2], f[3]), f[:2])
    g = Image.new("RGBA", (96 * k, 96 * k), (0, 0, 0, 0))  # gefallenes Laub
    leaf = leaf_shape()
    for q in range(46):
        s = int(r.uniform(9, 15) * k)
        l = dyed(leaf.resize((s, s), Image.LANCZOS), FIRE + RUSTY, r.uniform(0, 1), r.uniform(.6, 1)).rotate(r.uniform(0, 360), expand=True)
        a, dd = r.uniform(0, 6.28), math.sqrt(r.uniform(0, 1)) * 36 * k
        g.alpha_composite(l, (int(48 * k + dd * math.cos(a) - l.width / 2), int(48 * k + dd * math.sin(a) - l.height / 2)))
    im.paste(flush(g, 96, 96), FALLEN[:2])
    return im


def crown(m, f, spots, tint=(1, 1, 1)):
    """Blätterdach aus schräg gestellten Büscheln."""
    for x, y, z, s, a, tilt, light in spots:
        e1 = np.array([-math.sin(a), math.cos(a), 0]) * s
        e2 = np.array([-math.cos(a) * math.sin(tilt), -math.sin(a) * math.sin(tilt), math.cos(tilt)]) * s
        c = np.array([x, y, z])
        lo, hi = light * .72, light * 1.12
        m.quad([c - e1 - e2, c + e1 - e2, c + e1 + e2, c - e1 + e2], cell(f, UP), tint, (math.cos(a) * .4, math.sin(a) * .4, .85), [lo, lo, hi, hi])


def oak():
    r = np.random.default_rng(11)
    t, m = Mesh(), Mesh()
    t.tube([(0, 0, -.5), (0, 0, .5), (.05, 0, 2.2), (.1, .1, 4.4), (0, .2, 7.5)], [1.05, .62, .50, .42, .18], 7, (.80, .76, .72), .35, 2)
    for k in range(6):
        a, z = k * 1.05 + .3, r.uniform(2.8, 5.0)
        l = r.uniform(3.2, 4.6)
        t.tube([(.05, .05, z), (l * .5 * math.cos(a), l * .5 * math.sin(a), z + l * .42), (l * math.cos(a), l * math.sin(a), z + l * .62)], [.26, .17, .06], 4, (.78, .74, .70), .4)
    spots = []
    for k in range(17):
        ring = 0 if k < 2 else 2.4 if k < 7 else 4.2
        a = k * 2.4
        z = 9.4 if k < 2 else r.uniform(8.0, 9.4) if k < 7 else r.uniform(4.9, 7.4)
        spots.append((ring * math.cos(a), ring * math.sin(a), z, r.uniform(1.9, 2.5), a, r.uniform(.25, .75), .62 + .045 * (z - 4)))
    crown(m, OAK_C, spots)
    return [(BARK, 0, t), (AUTUMN, 1, m)]


def maple():
    r = np.random.default_rng(12)
    t, m = Mesh(), Mesh()
    t.tube([(0, 0, -.4), (0, 0, .4), (.08, 0, 3.0), (0, .12, 6), (.1, 0, 9.2)], [.52, .30, .24, .17, .05], 6, (.86, .83, .80), .4, 1)
    for k in range(5):
        a, z = k * 1.257 + .2, r.uniform(2.9, 5.0)
        t.tube([(0, 0, z), (1.9 * math.cos(a), 1.9 * math.sin(a), z + 1.7)], [.13, .04], 3, (.84, .80, .76), .4)
    spots = []
    for k in range(15):
        ring = 0 if k < 2 else 1.5 if k < 6 else 2.5
        a = k * 2.4
        z = 9.6 if k == 0 else 8.3 if k == 1 else r.uniform(7.2, 8.6) if k < 6 else r.uniform(4.3, 6.9)
        spots.append((ring * math.cos(a), ring * math.sin(a), z, r.uniform(1.5, 2.0), a, r.uniform(.2, .6), .62 + .05 * (z - 4)))
    crown(m, MAPLE_C, spots)
    return [(BARK, 0, t), (AUTUMN, 1, m)]


def birch():
    r = np.random.default_rng(13)
    t, m = Mesh(), Mesh()
    def stem(path, radii):
        n = len(m.v)
        t.tube(path, radii, 5, (1, 1, 1), .22, 1)
    stem([(0, 0, -.4), (.1, 0, 2.5), (.35, .1, 6), (.2, .3, 10)], [.24, .19, .14, .04])
    stem([(.05, .1, 1.6), (-.6, .5, 4.6), (-.9, .9, 8)], [.14, .10, .03])
    t.v = [(x, y, z, (BARK_C[0] + 2 + (u % 1.001) * 28) / 512, (2 + abs((v * 1.0) % 2 - 1) * 156) / 512, c, a) for x, y, z, u, v, c, a in t.v]
    spots = []
    for k in range(13):
        a = k * 2.4
        ring = .3 if k < 2 else r.uniform(1.0, 2.0)
        z = 10.4 - k * .1 if k < 2 else r.uniform(4.6, 9.6)
        spots.append((.1 + ring * math.cos(a), .3 + ring * math.sin(a), z, r.uniform(1.25, 1.7), a, r.uniform(.05, .5), .66 + .04 * (z - 4)))
    crown(m, BIRCH_C, spots)
    return [(AUTUMN, 0, t), (AUTUMN, 1, m)]


def corn():
    r = np.random.default_rng(14)
    m = Mesh()
    for k in range(3):
        x, y = [(-.42, -.1), (.12, .34), (.38, -.32)][k]
        h, a0 = r.uniform(2.0, 2.45), r.uniform(0, 6)
        lean = r.uniform(-.12, .12, 2)
        for a in (a0, a0 + 1.57):
            o = np.array([math.cos(a), math.sin(a), 0]) * .026
            b, e = np.array([x, y, -.05]), np.array([x + lean[0], y + lean[1], h])
            m.quad([b - o, b + o, e + o * .6, e - o * .6], [(u, v) for u, v in cell(RUST, [(0, 0), (0, 1), (1, 1), (1, 0)])], (1, 1, 1), (0, 0, 1), [.62, .62, 1, 1])
        for q in range(6):
            t = .22 + q * .145
            a = a0 + q * 2.4
            p = np.array([x + lean[0] * t, y + lean[1] * t, h * t])
            d, s = np.array([math.cos(a), math.sin(a), 0]), np.array([-math.sin(a), math.cos(a), 0]) * .055
            l = r.uniform(.62, .86)
            mid, tip = p + d * l * .5 + (0, 0, l * .36), p + d * l * .95 - (0, 0, l * r.uniform(.05, .35))
            lo = .66 + .34 * t
            m.quad([p - s, p + s, mid + s, mid - s], cell(LEAF_C, [(0, 0), (0, 1), (.52, 1), (.52, 0)]), (1, 1, 1), (d[0] * .3, d[1] * .3, 1), [lo * .85, lo * .85, lo, lo])
            m.quad([mid - s, mid + s, tip + s, tip - s], cell(LEAF_C, [(.52, 0), (.52, 1), (1, 1), (1, 0)]), (1, 1, 1), (d[0] * .5, d[1] * .5, 1), [lo, lo, lo * 1.08, lo * 1.08])
    return [(AUTUMN, 1, m)]


def weed():
    m = Mesh()
    for k, (a, f) in enumerate(((.3, GRASS_C), (1.87, WEED_C))):
        o = np.array([math.cos(a), math.sin(a), 0]) * .62
        lean = np.array([-o[1], o[0], 0]) * .25
        m.quad([(0, 0, -.06) - o, (0, 0, -.06) + o, lean + (0, 0, .85) + o, lean + (0, 0, .85) - o], cell(f, UP), (1, 1, 1), (0, 0, 1), [.72, .72, 1.05, 1.05])
    return [(AUTUMN, 1, m)]


def trees():
    im = sheet()
    A.SHEETS[AUTUMN] = np.asarray(im)
    models = {"oak": oak(), "maple": maple(), "birch": birch(), "corn": corn(), "weed": weed()}
    # Maße der Fernbilder: dieselben Zahlen stehen in src/render.cpp (KINDS)
    for name, f, half, height in (("maple", FAR_MAPLE, 4.2, 11.4), ("oak", FAR_OAK, 6.4, 11.6), ("birch", FAR_BIRCH, 3.6, 11.8), ("corn", FAR_CORN, .95, 2.5)):
        k = 2
        q = A.raster(models[name], lambda p: np.stack([(p[:, 0] + half) / (2 * half) * f[2] * k, (1 - p[:, 2] / height) * f[3] * k, -p[:, 1]], 1), f[2] * k, f[3] * k)
        im.paste(flush(Image.fromarray(q, "RGBA"), f[2], f[3]), f[:2])
    for name, parts in models.items():
        A.save_mesh(name, parts)
    A.texture("autumn", im, 1, vq=True)
    return models


# ---------------------------------------------------------------- Bauten und Geschütz

FLAG_US, FLAG_UK, IRON, BRASS, PLANK, KEG = (768, 640, 128), (896, 640, 128), (768, 768, 128), (896, 768, 128), (768, 896, 128), (896, 896, 128)


def on(f, pts, e=2):
    return [((f[0] + e + (f[2] - 2 * e) * u) / 1024, (f[1] + e + (f[2] - 2 * e) * v) / 1024) for u, v in pts]


def flags():
    n = 256
    y, x = np.mgrid[0:n, 0:n] / n
    weave = (.92 + .10 * noise(n, 64, 51, 2) + .18 * (noise(n, 5, 52, 4) - .5))[..., None]
    white, red, blue = np.array((.86, .82, .74)), np.array((.62, .10, .10)), np.array((.10, .15, .34))
    us = np.where(((y * 13).astype(int) % 2 == 0)[..., None], red, white)
    corner = (x < .46) & (y < 7 / 13)
    us[corner] = blue
    for k in range(13):
        a = k * math.tau / 13
        cx, cy = .23 + .145 * math.cos(a), .27 + .185 * math.sin(a)
        us[np.hypot(x - cx, (y - cy) * 1.0) < .026] = white
    u, v = (x - .5) * 2, (y - .5) * 2
    uk = np.broadcast_to(blue, (n, n, 3)).copy()
    uk[(np.abs(u - v) < .30) | (np.abs(u + v) < .30)] = white
    uk[(np.abs(u) < .33) | (np.abs(v) < .33)] = white
    uk[(np.abs(u) < .20) | (np.abs(v) < .20)] = red
    return us * weave, uk * weave


def sheet5():
    im = Image.new("RGB", (1024, 1024), (90, 80, 68))
    gain = {"brownbess": 1.0, "farmhouse": .96, "barn": 1.12, "haybale": 1.25}
    for name, (x, y, n) in A.SHEET5.items():
        if name == "church":
            continue
        a = np.asarray(art(name).convert("RGB")).astype(float) / 255 * gain.get(name, 1.05)
        if name == "house5":                               # Schindeln statt grünem Blech
            green = smooth(.02, .06, a[..., 2] - a[..., 0])[..., None]
            a = a * (1 - green) + a.mean(2, keepdims=True) * np.array((1.05, .92, .80)) * green
        if name == "brownbess":                            # blankes Eisen, nicht weiß
            pale = smooth(.55, .8, a.min(2))[..., None]
            a = a * (1 - pale * .42)
            a = a * np.array((.74, .66, .58))                  # dunkles Nussholz
            grey = smooth(.10, .05, a.max(2) - a.min(2))[..., None]
            worn = noise(a.shape[0], 9, 411, 4)[..., None]
            a = a * (1 - grey) + (a * (.40 + .34 * worn) * np.array((1.38, 1.50, 1.68))) * grey
        im.paste(rgb(a).resize((n, n), Image.LANCZOS), (x, y))
    put = lambda f, a: im.paste(rgb(a).resize((f[2], f[2]), Image.LANCZOS), f[:2])
    us, uk = flags()
    put(FLAG_US, us)
    put(FLAG_UK, uk)
    n = 128
    y, x = np.mgrid[0:n, 0:n] / n
    grain = noise(n, 32, 61, 3)
    put(IRON, (.17 + .10 * grain + .05 * noise(n, 6, 62, 3))[..., None] * np.array((1.0, .98, .98)))
    put(BRASS, (.62 + .22 * noise(n, 5, 63, 4) + .10 * (grain - .5))[..., None] * np.array((.78, .56, .26)))
    long = np.asarray(Image.fromarray((noise(n, 24, 64, 3) * 255).astype("u1")).resize((n * 7, n), Image.BICUBIC).crop((0, 0, n, n))) / 255.
    gap = smooth(0, .05, np.minimum(y * 4 % 1, 1 - y * 4 % 1))
    put(PLANK, ((.55 + .75 * (long - .5) + .1) * (.45 + .55 * gap))[..., None] * np.array((.66, .52, .36)))
    hoop = (np.abs(y - .2) < .05) | (np.abs(y - .8) < .05)
    stave = .60 + .4 * smooth(0, .1, np.minimum(x * 8 % 1, 1 - x * 8 % 1))
    keg = (stave * (.62 + .5 * (long.T - .5)))[..., None] * np.array((.58, .42, .26))
    keg[hoop] = (.16, .15, .15)
    put(KEG, keg)
    A.texture("things5", im, 0, vq=True)
    a = np.asarray(art("church").convert("RGB")).astype(float) / 255
    g = a.mean(2, keepdims=True)
    a = g ** .72 * (np.array((1.02, .97, .88)) * .75 + .25 * a / np.maximum(g, .05))        # verwittertes, einst weißes Holz
    A.texture("church", rgb(a).resize((512, 512), Image.LANCZOS), 0, vq=True)


def lathe(m, axis0, axis1, rings, sides, f, col, turns=1.0):
    """Drehkörper zwischen zwei Punkten; `rings` sind (Weg 0..1, Halbmesser)."""
    p, q = np.array(axis0, float), np.array(axis1, float)
    d = (q - p) / np.linalg.norm(q - p)
    ref = np.array([0, 0, 1.]) if abs(d[2]) < .9 else np.array([1., 0, 0])
    s = np.cross(d, ref); s /= np.linalg.norm(s)
    u = np.cross(s, d)
    at = lambda k, t, r: p + (q - p) * t + (s * math.cos(k * math.tau / sides) + u * math.sin(k * math.tau / sides)) * r
    for (t0, r0), (t1, r1) in zip(rings, rings[1:]):
        for k in range(sides):
            pts = [at(k, t0, r0), at(k + 1, t0, r0), at(k + 1, t1, r1), at(k, t1, r1)]
            i = []
            for (kk, t, r), uv in zip(((k, t0, r0), (k + 1, t0, r0), (k + 1, t1, r1), (k, t1, r1)), on(f, [(k / sides * turns % 1.0001, t0), ((k + 1) / sides * turns, t0), ((k + 1) / sides * turns, t1), (k / sides * turns % 1.0001, t1)])):
                n = s * math.cos(kk * math.tau / sides) + u * math.sin(kk * math.tau / sides)
                slope = (r0 - r1) / (abs(t1 - t0) * np.linalg.norm(q - p) + 1e-6)
                i.append(m.vert(at(kk, t, r), uv, m.light(n + d * np.clip(slope, -3, 3), col)))
            m.t += [(i[0], i[1], i[2]), (i[0], i[2], i[3])]


def beam(m, a, b, w, h, f=PLANK, col=(1, 1, 1), taper=1.0):
    a, b = np.array(a, float), np.array(b, float)
    d = (b - a) / np.linalg.norm(b - a)
    s = np.cross(d, (0, 0, 1)); s = s / np.linalg.norm(s) if np.linalg.norm(s) > .01 else np.array([1., 0, 0])
    u = np.cross(s, d)
    ca = [a + s * x * w / 2 + u * y * h / 2 for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    cb = [b + s * x * w / 2 * taper + u * y * h / 2 * taper for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    l = min(1, np.linalg.norm(b - a) / 2)
    for k in range(4):
        n = (k + 1) % 4
        m.quad([ca[k], cb[k], cb[n], ca[n]], on(f, [(0, 0), (l, 0), (l, .24), (0, .24)]), col, (ca[k] + ca[n]) / 2 - a)
    m.quad(ca, on(f, [(0, 0), (.2, 0), (.2, .24), (0, .24)]), col, -d)
    m.quad(cb, on(f, [(0, 0), (.2, 0), (.2, .24), (0, .24)]), col, d)


def wheel(m, y, fine, grey, R=.71):
    """Speichenrad um die Achse über dem Ursprung."""
    sides, spokes = (18, 12) if fine else (8, 4)
    o = np.array([0, y, R])
    at = lambda k, r, w: o + (r * math.cos(k * math.tau / sides), w, r * math.sin(k * math.tau / sides))
    for k in range(sides):
        for (r0, w0), (r1, w1), f, c in (((R, -.045), (R, .045), IRON, (1.9, 1.85, 1.8)), ((R, .045), (R - .10, .045), PLANK, grey), ((R - .10, -.045), (R, -.045), PLANK, grey), ((R - .10, .045), (R - .10, -.045), PLANK, (.7, .7, .72))):
            mid = np.array([math.cos((k + .5) * math.tau / sides), 0, math.sin((k + .5) * math.tau / sides)])
            n = mid if f is IRON else -mid if r0 == r1 else (0, 1 if w0 > 0 and w1 > 0 else -1, 0)
            m.quad([at(k, r0, w0), at(k + 1, r0, w0), at(k + 1, r1, w1), at(k, r1, w1)], on(f, [(0, 0), (.25, 0), (.25, .24), (0, .24)]), c, n)
    for k in range(spokes):
        a = (k + .5) * math.tau / spokes
        beam(m, o + (0, y * .06, 0), o + ((R - .08) * math.cos(a), 0, (R - .08) * math.sin(a)), .055, .045, col=grey) if fine else m.quad(
            [o + ((R - .08) * math.cos(a + e), 0, (R - .08) * math.sin(a + e)) if s else o + (.05 * math.cos(a + e), 0, .05 * math.sin(a + e)) for s, e in ((0, 0), (1, -.05), (1, .05), (0, .1))], on(PLANK, [(0, 0), (.3, 0), (.3, .2), (0, .2)]), grey, (0, 1, 0))
    lathe(m, o - (0, .11, 0), o + (0, .11, 0), [(0, 0), (0, .07), (.5, .095), (1, .07), (1, 0)], 8 if fine else 5, PLANK, (.85, .85, .85))


def cart():
    """Zweirädriger Karren mit Säcken und Fässern, die Deichsel vorn am Boden."""
    m = Mesh()
    grey = (.86, .82, .78)
    for y in (-.82, .82):
        wheel(m, y, True, grey)
    beam(m, (0, -.9, .71), (0, .9, .71), .10, .10, col=grey)
    t = lambda x, z: (x * math.cos(.16) - z * math.sin(.16) * -1, z * math.cos(.16) - x * math.sin(.16) + .82)      # nach vorn geneigt
    P = lambda x, y, z: (t(x, z)[0], y, t(x, z)[1])
    for y in (-.5, -.25, 0, .25, .5):
        beam(m, P(-1.25, y, 0), P(1.25, y, 0), .24, .05, col=grey)
    for y in (-.62, .62):
        for z in (.16, .40):
            beam(m, P(-1.25, y, z), P(1.25, y, z), .05, .16, col=grey)
        for x in (-1.2, 0, 1.2):
            beam(m, P(x, y, -.05), P(x, y, .5), .07, .07, col=grey)
        beam(m, P(1.2, y * .8, 0), P(3.1, y * .62, -.05), .08, .08, col=grey)
    for z in (.16, .40):
        beam(m, P(-1.25, -.62, z), P(-1.25, .62, z), .05, .16, col=grey)
    for x, y in ((-.8, -.25), (-.3, .25), (.35, -.2)):
        lathe(m, P(x, y, .03), P(x, y, .70), [(0, 0), (0, .19), (.5, .25), (1, .19), (.97, 0)], 9, KEG, (1, 1, 1), 1)
    return [(THINGS, 0, m)]


def cannon(fine):
    """Feldgeschütz, Mündung nach +x, Räder bei y = ±.78, die Achse über dem Ursprung."""
    m = Mesh()
    grey = (.98, 1.0, 1.04)
    R = .71
    muzzle = [(0, .02), (.012, .055), (.03, .055), (.05, .10), (.07, .155), (.10, .165), (.12, .145), (.36, .138), (.37, .150), (.39, .150), (.40, .128), (.62, .115), (.63, .126), (.65, .126), (.66, .108), (.92, .092), (.95, .112), (.985, .122), (1, .112), (1, .056), (.93, .05)]
    coarse = [(0, .02), (.06, .14), (.36, .14), (.66, .11), (.92, .092), (1, .115), (1, .05), (.95, .02)]
    lathe(m, (-.62, 0, 1.12), (1.18, 0, 1.17), muzzle if fine else coarse, 12 if fine else 6, BRASS, (1, 1, 1), 1)
    for y in (-.19, .19):                                  # Wangen, nach hinten zum Schwanz
        beam(m, (.36, y, .98), (-.5, y, .86), .07, .30, col=grey)
        beam(m, (-.5, y, .86), (-1.35, y * .55, .42), .07, .24, col=grey, taper=.85)
    beam(m, (-1.3, 0, .44), (-2.15, 0, .10), .26, .17, col=grey, taper=.8)
    beam(m, (0, -.86, R), (0, .86, R), .13, .15, col=grey)
    if fine:
        lathe(m, (.02, -.26, 1.13), (.02, .26, 1.13), [(0, .0), (0, .05), (1, .05), (1, 0)], 8, BRASS, (.9, .9, .9))
        beam(m, (.22, -.23, .84), (.22, .23, .84), .05, .05, IRON, (1.6, 1.6, 1.6))
        beam(m, (-.45, -.23, .78), (-.45, .23, .78), .05, .05, IRON, (1.6, 1.6, 1.6))
        lathe(m, (-.52, 0, .84), (-.52, 0, 1.02), [(0, .03), (1, .03), (1, .06), (1.1, .06), (1.1, 0)], 6, IRON, (1.6, 1.6, 1.6))
    for y in (-.78, .78):
        wheel(m, y, fine, grey)
    return [(THINGS, 0, m)]


def stonewall(n, seed=5):
    """Trockenmauer aus Feldsteinen, 6,1 m lang, die Krone unregelmäßig."""
    m = Mesh()
    r = np.random.default_rng(seed)
    L, B, H = 6.1, .62, 1.10
    xs = np.linspace(-L / 2, L / 2, n + 1)
    top = H + np.where((np.arange(n + 1) % n) == 0, 0, r.uniform(-.13, .10, n + 1))
    bulge = np.where((np.arange(n + 1) % n) == 0, 0, r.uniform(-.05, .06, n + 1))
    for side in (-1, 1):
        for k in range(n):
            for z0, z1, w0, w1 in ((-.35, .55, B / 2 + .05, B / 2 + .02), (.55, None, B / 2 + .02, B / 2 - .07)):
                p = [(xs[k], side * (w0 + bulge[k]), z0), (xs[k + 1], side * (w0 + bulge[k + 1]), z0), (xs[k + 1], side * (w1 + bulge[k + 1]), z1 or top[k + 1] - .08), (xs[k], side * (w1 + bulge[k]), z1 or top[k] - .08)]
                sh = [.55 if z0 < 0 else .82, .55 if z0 < 0 else .82, .82 if z1 else 1.02, .82 if z1 else 1.02]
                m.quad(p, [(q[0] / 2.2, -q[2] / 2.2) for q in p], (.98, .95, .90), (0, side, .25), sh)
            for w0, w1, z in ((B / 2 - .07, 0, 0),):
                p = [(xs[k], side * (w0 + bulge[k]), top[k] - .08), (xs[k + 1], side * (w0 + bulge[k + 1]), top[k + 1] - .08), (xs[k + 1], 0, top[k + 1]), (xs[k], 0, top[k])]
                m.quad(p, [(q[0] / 2.2, .3 + side * q[1] / 2.2) for q in p], (1.05, 1.02, .96), (0, side * .2, 1))
    for e in (-1, 1):
        x = e * L / 2
        p = [(x, -B / 2, -.35), (x, B / 2, -.35), (x, B / 2 - .07, H - .08), (x, -B / 2 + .07, H - .08)]
        m.quad(p, [(q[1] / 2.2, -q[2] / 2.2) for q in p], (.95, .92, .88), (e, 0, .1), [.55, .55, 1, 1])
    return [(RUBBLE, 0, m)]


def barrels():
    """Pulverfässer und Kisten."""
    m = Mesh()
    for x, y, z, s in ((-.42, .05, 0, 1), (.10, .34, 0, .95), (-.16, .2, .76, .8)):
        lathe(m, (x, y, z), (x, y, z + .74 * s), [(0, .0), (0, .21 * s), (.25, .27 * s), (.5, .285 * s), (.75, .27 * s), (1, .21 * s), (.96, .20 * s), (.96, 0)], 10, KEG, (1, 1, 1), 1)
    m2 = Mesh()
    m2.box((.42, -.22, .24), (.72, .46, .48), (.95, .92, .88), .25, .5)
    m.t += [tuple(i + len(m.v) for i in t) for t in m2.t]
    m.v += [(x, y, z, *on(PLANK, [(u * 2, v * 2)])[0], c, a) for x, y, z, u, v, c, a in m2.v]
    return [(THINGS, 0, m)]


def camp():
    """Feuerstelle: Steinring, Scheite, Kessel am Dreibein."""
    m = Mesh()
    for k in range(5):
        a = k * 1.257
        beam(m, (.42 * math.cos(a), .42 * math.sin(a), .04), (-.1 * math.cos(a), -.1 * math.sin(a), .20), .09, .09, col=(.42, .36, .32))
    for k in range(3):
        a = k * math.tau / 3 + .4
        beam(m, (.62 * math.cos(a), .62 * math.sin(a), 0), (.02 * math.cos(a), .02 * math.sin(a), 1.5), .045, .045, IRON, (1.6, 1.6, 1.6))
    lathe(m, (0, 0, .48), (0, 0, .82), [(0, .02), (.05, .13), (.35, .19), (.8, .17), (1, .19), (.9, .16), (.8, .02)], 8, IRON, (1.5, 1.45, 1.4))
    return [(THINGS, 0, m)]


def logs():
    m = Mesh()
    for y, z, l in ((-.24, .2, 1.6), (.24, .19, 1.5), (.02, .55, 1.4)):
        m.tube([(-l, y, z), (l, y * .8, z)], [.22, .19], 7, (.86, .82, .76), .5, 1, True)
    return [(BARK, 0, m)]


def coarse_barn():
    """Scheune für die Ferne: Wände und Dach mit den Farben der Vorlage."""
    f = (A.OUT / "barn0.msh").read_bytes()
    n, = struct.unpack_from("<I", f, 16)
    V = np.frombuffer(f, "<f4", n * 6, 24).reshape(-1, 6)
    look = np.asarray(Image.open(A.PREVIEW / "things5.png").convert("RGB")).astype(float) / 255
    c = look[(V[:, 4] * 1024).astype(int).clip(0, 1023), (V[:, 3] * 1024).astype(int).clip(0, 1023)]
    roof, wall = np.quantile(c[V[:, 2] > 6], .75, axis=0), np.quantile(c[V[:, 2] < 4], .82, axis=0)
    m = Mesh()
    pale = (672, 700, 52, 52)                              # helle Bretter vom Haus
    plain = look[pale[1]:pale[1] + 52, pale[0]:pale[0] + 52].mean((0, 1))
    x, y, eave, knee, ridge = 7.8, 5.8, 3.9, 6.9, 8.8
    uv = lambda: [((pale[0] + u * pale[2]) / 1024, (pale[1] + v * pale[3]) / 1024) for u, v in ((0, 0), (0, 1), (1, 1), (1, 0))]
    for s in (-1, 1):
        m.quad([(-x, s * y, 0), (x, s * y, 0), (x, s * y, eave), (-x, s * y, eave)], uv(), wall / plain, (0, s, .1))
        for (ya, za), (yb, zb) in (((y + .3, eave - .1), (y * .55, knee)), ((y * .55, knee), (0, ridge))):
            m.quad([(-x - .3, s * ya, za), (x + .3, s * ya, za), (x + .3, s * yb, zb), (-x - .3, s * yb, zb)], uv(), roof / plain, (0, s * (zb - za), ya - yb))
        m.quad([(s * x, -y, 0), (s * x, y, 0), (s * x, y, eave), (s * x, -y, eave)], uv(), wall / plain, (s, 0, .1))
        m.quad([(s * x, -y, eave), (s * x, y, eave), (s * x, y * .55, knee), (s * x, -y * .55, knee)], uv(), wall / plain * .9, (s, 0, .1))
        m.quad([(s * x, -y * .55, knee), (s * x, y * .55, knee), (s * x, 0, ridge), (s * x, 0, ridge)], uv(), wall / plain * .85, (s, 0, .1))
    return [(THINGS, 0, m)]


def sabre(steps):
    """Säbel der Offiziere und Dragoner, die Klinge nach +x, die Schneide in der Hochkante."""
    m = Mesh()
    steel = (272, 522, 88)                                 # blankes Metall der Muskete
    at = lambda t: np.array([.05 + .80 * t, 0, .11 * t * t - .02 * t])
    for k in range(steps):
        a, b = at(k / steps), at((k + 1) / steps)
        wa, wb = (.019 if k else .021), (.019 if k < steps - 1 else .002)
        for s in (-1, 1):
            m.quad([a + (0, 0, -wa), b + (0, 0, -wb), b + (0, s * .003, wb), a + (0, s * .003, wa)], on(steel, [(k / steps, 0), ((k + 1) / steps, 0), ((k + 1) / steps, .3), (k / steps, .3)]), (1, 1, 1), (0, s, .1))
    beam(m, (-.10, 0, -.004), (.05, 0, 0), .026, .032, IRON)
    beam(m, (.045, 0, -.055), (.045, 0, .045), .05, .014, BRASS)
    if steps > 2:                                          # Bügel
        for p, q in (((.045, 0, -.05), (-.02, 0, -.065)), ((-.02, 0, -.065), (-.08, 0, -.045)), ((-.08, 0, -.045), (-.105, 0, -.005))):
            beam(m, p, q, .012, .010, BRASS)
    return [(THINGS, 0, m)]


def coarse_musket(sides):
    """Muskete aus drei Stäben für ferne Soldaten."""
    f = (A.OUT / "brownbess0.msh").read_bytes()
    n, = struct.unpack_from("<I", f, 16)
    V = np.frombuffer(f, "<f4", n * 6, 24).reshape(-1, 6)
    steel = V[(V[:, 2] > .012) & (V[:, 0] > .3) & (V[:, 0] < .9)]
    wood = V[(V[:, 2] < -.02) & (V[:, 0] < -.1)]
    m = Mesh()
    def rod(rings, uv, col):
        prev = None
        for x, z, w, h in rings:
            ring = [(x, w * math.cos(k * math.tau / sides + .8), z + h * math.sin(k * math.tau / sides + .8)) for k in range(sides)]
            if prev:
                for k in range(sides):
                    q = (k + 1) % sides
                    m.quad([prev[k], ring[k], ring[q], prev[q]], [uv] * 4, col, (0, math.cos((k + .5) * math.tau / sides + .8), math.sin((k + .5) * math.tau / sides + .8)))
            prev = ring
    lo = V[:, 0].min()
    rod([(lo, -.075, .021, .055), (-.12, -.035, .018, .032), (.05, -.008, .024, .034), (.9, -.008, .015, .018)], tuple(np.median(wood[:, 3:5], 0)), (1, 1, 1))
    rod([(.1, .016, .013, .013), (1.05, .016, .011, .011), (1.12, .006, .010, .010), (1.5, .004, .003, .003)], tuple(np.median(steel[:, 3:5], 0)), (1, 1, 1))
    return [(THINGS, 0, m)]


def uniforms():
    a = np.asarray(art("redcoat").convert("RGB")).astype(float) / 255
    y, x = np.mgrid[0:1024, 0:1024] / 1024
    a = np.where(a < 1, a ** .86, a)
    red = smooth(.10, .22, a[..., 0] - np.maximum(a[..., 1], a[..., 2]) * 1.05) * smooth(.42, .30, a[..., 1])
    red *= 1 - ((y < .33) & (x < .72))                     # Haut bleibt Haut
    red = red[..., None]
    cloth = (a[..., 0:1] / .62)
    white = (smooth(.50, .66, a.min(2)) * smooth(.14, .07, np.ptp(a, axis=2)))[..., None] * ((y > .20) | (x > .4))[..., None]
    black = (smooth(.20, .12, a.max(2)) * smooth(.42, .5, x) * (y > .36))[..., None]
    dirt = (.80 + .36 * noise(1024, 7, 65, 5))[..., None]
    mud = smooth(.5, .8, noise(1024, 12, 66, 4))[..., None] * .35
    save = lambda name, a: A.texture(name, rgb(a).resize((512, 512), Image.LANCZOS), 0, vq=True)
    dull = lambda a, k: a * (1 - k) + a * np.array((.70, .58, .42)) * k
    save("redcoat", dull(a * (1 - red) + cloth * np.array((.56, .075, .065)) * red, white * (.25 + mud)))
    save("continental", dull(a * (1 - red) + cloth * np.array((.13, .18, .34)) * red, white * (.35 + mud)) * (.9 + .1 * dirt))
    save("militia", dull(a * (1 - red) + cloth * np.array((.36, .25, .15)) * red * dirt + black * np.array((.12, .08, .04)), white * (.80 + mud)) * (.86 + .14 * dirt))


# ---------------------------------------------------------------- Karte

def terrain():
    ax = np.arange(N + 1) * CELL
    X, Y = np.meshgrid(ax, ax)
    f = lambda period, seed, o=4: noise(256, period, seed, o)[:N + 1, :N + 1]
    n1, n2, n3 = f(6, 291), f(16, 292), f(40, 293, 2)
    road = path_distance(X, Y, ROAD)
    trail = np.minimum.reduce([path_distance(X, Y, PATH), path_distance(X, Y, FLANK), path_distance(X, Y, LANE), path_distance(X, Y, [(172, 178), (172, 196)])])
    H = 4.2 + (n1 - .5) * 7 + (n2 - .5) * 2.2
    # Farm und Feld liegen sanft und fallen zum Bach hin ab, das Dorf steigt dahinter wieder an
    slope = np.interp(Y, [0, 120, 200, 235, 330, 350, 380, 440, 480], [5.2, 4.4, 4.6, 4.2, 2.6, 2.4, 3.2, 4.0, 5])
    calm = smooth(150, 105, np.abs(X - 180) + np.abs(np.minimum(Y - 100, 0)) * .6)
    H = H * (1 - calm) + (slope + (n1 - .5) * 1.0 + (n2 - .5) * .7) * calm
    hill = np.hypot((X - HILL[0]) / 1.1, Y - HILL[1])
    H += 11.5 * smooth(52, 11, hill + (n2 - .5) * 9)
    edge = np.minimum(np.minimum(X, SIZE - X), np.minimum(Y, SIZE - Y)) + (n1 - .5) * 30
    H += smooth(62, 6, edge) * (9 + 12 * n2)
    soft = H.copy()
    for _ in range(40):
        p = np.pad(soft, 1, mode="edge")
        soft = (p[:-2, 1:-1] + p[2:, 1:-1] + p[1:-1, :-2] + p[1:-1, 2:]) / 4
    for d, r0, r1 in ((road, 14, 5), (trail, 9, 3)):
        w = smooth(r0, r1, d) * (hill > 22)
        H = H * (1 - w) + soft * w
    top = float(hat(H, *HILL))
    w = smooth(18, 10, np.hypot(X - 289, Y - 291))
    H = H * (1 - w) + top * w
    sites = np.full_like(H, 99)
    for x, y, yaw, k in SITES:
        r = {0: 9, 1: 11, 2: 6, 3: 11}.get(int(k), 0)
        d = np.hypot(X - x, Y - y)
        sites = np.minimum(sites, d - r * .7 if r else d)
        if r:
            w = smooth(r + 6, r, d)
            H = H * (1 - w) + float(hat(soft if hill.min() > 0 else H, x, y)) * w
    w = smooth(5, 2, np.abs(Y - 200)) * smooth(118, 126, X) * smooth(222, 214, X)
    H = H * (1 - w) + 4.6 * w                               # die Mauer steht eben
    H += (n3 - .5) * .30 * smooth(1.5, 5, np.minimum(trail, road)) * smooth(3, 8, sites)
    creek = path_distance(X, Y, CREEK)
    bank = 2.3
    w = smooth(13, 7.5, creek)
    H = H * (1 - w) + np.minimum(H, bank) * w
    H = np.where(creek < 8.2, np.minimum(H, -1.15 + (bank + 1.15) * smooth(2.6, 8.2, creek)), H)
    for s in (-1, 1):                                       # Widerlager der Brücke
        w = smooth(5, 2.4, np.hypot(X - BRIDGE[0], Y - (BRIDGE[1] + s * 10)))
        H = H * (1 - w) + bank * w
    return X, Y, H, road, trail, hill, creek, sites, edge, n1, n2, n3


def plants(X, Y, H, road, trail, hill, creek, sites, edge, n1, n2):
    gy, gx = np.gradient(H, CELL)
    slope = np.hypot(gx, gy)
    objs, trunks = [], []

    def scatter(count, kind, ok, gap, lo, hi, solid, box=(8, SIZE - 8, 8, SIZE - 8)):
        placed = tries = 0
        while placed < count and tries < count * 40:
            tries += 1
            x, y = rng.uniform(*box[:2]), rng.uniform(*box[2:])
            j, i = int(y / CELL + .5), int(x / CELL + .5)
            if not ok[j, i] or (solid and any((x - a) ** 2 + (y - b) ** 2 < gap * gap for a, b in trunks)):
                continue
            if solid:
                trunks.append((x, y))
            objs.append((kind, x, y, hat(H, x, y), rng.uniform(0, 2 * math.pi), rng.uniform(lo, hi)))
            placed += 1

    dry = (creek > 9) & (slope < .9)
    free = dry & (road > 6) & (sites > 6) & (trail > 3.2)
    field = (X > 118) & (X < 236) & (Y > 184) & (Y < 340)          # hier stehen die Heere
    line = path_distance(X, Y, [(284, 291), (180, 268)]) < 9 + .25 * np.clip(284 - X, 0, 100)      # Schussfeld der Geschütze
    corn_ = (X > CORN[0] - 3) & (X < CORN[1] + 3) & (Y > CORN[2] - 3) & (Y < CORN[3] + 3)
    hamlet = (X > 140) & (X < 236) & (Y > 352) & (Y < 440)
    meadow = field | line | corn_ | hamlet | ((X > 100) & (X < 262) & (Y > 84) & (Y < 200) & ~((X > 222) & (Y > 168)))
    woods = free & ~meadow & (hill > 17)
    flank = woods & (X > 212) & (X < 312) & (Y > 166) & (Y < 276)
    # Farmbäume und Dorf: von Hand
    for kind, x, y, s in ((15, 146, 170, 1.05), (16, 206, 172, .9), (15, 212, 158, .9), (16, 152, 184, .8), (17, 188, 178, .8), (16, 172, 370, .95), (15, 214, 382, 1.0), (16, 146, 384, .9), (17, 208, 420, .9), (16, 172, 424, 1.0), (15, 236, 402, 1.0),
                          (16, 126, 214, .9), (15, 232, 224, 1.0), (17, 128, 250, .9), (16, 230, 262, .95), (15, 124, 290, 1.0), (17, 236, 300, .9)):
        objs.append((kind, x, y, hat(H, x, y), rng.uniform(0, 6.28), s))
        trunks.append((x, y))
    near = (trail < 26) | (road < 26)
    for count, ok, gap in ((250, flank, 3.4), (240, woods & near, 4.2), (520, woods & (n2 > .34), 5.0)):
        for kind, share in ((16, .38), (15, .27), (17, .35)):
            scatter(int(count * share), kind, ok, gap, .62, 1.12, True)
    scatter(54, 13, woods, 6, .4, 1.1, True)
    scatter(26, 9, flank & (trail > 4.5), 5, .7, 1.1, True)
    # Mais in Reihen, der Weg hindurch bleibt frei
    path = lambda x, y: float(path_distance(np.array([x]), np.array([y]), PATH)[0])
    for y in np.arange(CORN[2] + .6, CORN[3], 1.25):
        for x in np.arange(CORN[0], CORN[1], 1.12):
            x_, y_ = x + rng.uniform(-.2, .2), y + rng.uniform(-.12, .12)
            if path(x_, y_) > 1.35 and rng.random() < .93:
                objs.append((18, x_, y_, hat(H, x_, y_), rng.uniform(0, 6.28), rng.uniform(.82, 1.08)))
    low = dry & (sites > 2.2) & (trail > 1.8) & (road > 3.6)
    scatter(900, 19, low & field, 0, .55, 1.05, False, (116, 238, 184, 342))
    scatter(620, 19, low & (near | hamlet) & ~corn_, 0, .6, 1.2, False)
    scatter(420, 19, low & flank, 0, .6, 1.1, False)
    scatter(260, 19, (creek > 5.5) & (creek < 11), 0, .8, 1.4, False)
    return objs


def main():
    A.SHEETS = {k: np.asarray(Image.open(A.PREVIEW / f"{n}.png").convert("RGBA")) for k, n in ((A.BARK, "bark"), (A.ROCK, "rock"), (THINGS, "things3"))}
    sheet5()
    uniforms()
    models = trees()
    for name, parts in (("stonewall0", stonewall(10)), ("stonewall1", stonewall(3)), ("cannon0", cannon(True)), ("cannon1", cannon(False)), ("kegs0", barrels()), ("cart50", cart()), ("sabre0", sabre(7)), ("sabre1", sabre(3)), ("sabre2", sabre(2)), ("camp50", camp()), ("logs50", logs()), ("barn1", coarse_barn()), ("brownbess2", coarse_musket(4)), ("brownbess3", coarse_musket(3))):
        A.save_mesh(name, parts)
    A.texture("crowd5", Image.open(A.ART / "crowd5.png").convert("RGBA"), 1, vq=True)
    n = 512                                                # Wiese im Oktober, dazwischen Laub
    a, b = (np.asarray(tone(art(q), c, 1.0)).astype(float) / 255 for q, c in (("floor", (.45, .41, .23)), ("litter", (.44, .33, .19))))
    k = smooth(.52, .66, noise(n, 5, 305, 5))[..., None]
    A.texture("meadow", rgb(a * (1 - k) + b * k), 0, vq=True)

    X, Y, H, road, trail, hill, creek, sites, edge, n1, n2, n3 = terrain()
    objs = plants(X, Y, H, road, trail, hill, creek, sites, edge, n1, n2)
    sun, up = A.light(np.maximum(H, 0), objs)
    keep = {**models, "boulder": models["corn"], "log": A.mesh_of("log"), "crag": A.mesh_of("crag2")}
    cast = A.shadow_map(objs, keep, H, "shadow5", None)
    amb, key = np.array([.60, .62, .66]), np.array([.58, .48, .34])
    lightc = np.clip((amb * (.62 + .38 * up)[..., None] + key * sun[..., None]) * (1 + (n2 - .5)[..., None] * .22), 0, 1.2)
    corn_ = (X > CORN[0] - 1) & (X < CORN[1] + 1) & (Y > CORN[2] - 1) & (Y < CORN[3] + 1)
    yard = smooth(20, 9, np.hypot((X - 176) / 1.5, Y - 180)) * .75
    worn = np.maximum.reduce([smooth(4.4, 2.6, road + (n3 - .5) * 1.6), smooth(2.6, 1.0, trail + (n3 - .5) * 1.4) * .85, yard * smooth(.35, .6, n2), smooth(9, 3, np.hypot(X - 289, Y - 291)) * .7, smooth(18, 8, np.hypot(X - SQUARE[0], Y - 398)) * .7])
    grass = np.clip(1 - worn, 0, 1)
    grass = np.where(corn_, .22, grass)
    grass = np.where(creek < 6.5, np.minimum(grass, smooth(4.5, 6.5, creek)), grass)
    rock = smooth(.80, .62, up)
    grass = np.maximum(grass, rock)
    leafy = smooth(.1, .45, cast)[..., None] * .6
    hue = n1[..., None]
    top = lightc * (np.array([1.06, 1.0, .86]) * (1 - hue) + np.array([.88, .98, .76]) * hue) * (1 - leafy) + lightc * np.array([1.05, .80, .58]) * leafy
    earth = lightc * np.array([.66, .55, .42])
    A.write_map("war", H, np.clip(earth, 0, 1), np.clip(top, 0, 1), grass, rock, cast, objs,
                lambda kind, j, i: float(np.clip(.80 + .30 * n1[j, i] + (-.10 if kind == 18 else 0), 0, 1)))
    k = 4                                                  # Plan zur Prüfung
    im = Image.fromarray((np.clip(top * grass[..., None] + earth * (1 - grass[..., None]), 0, 1) * np.where(H < 0, .5, 1)[..., None] * 200).astype("u1")).resize((480 * k // 2,) * 2, Image.BILINEAR)
    d = ImageDraw.Draw(im)
    for kind, x, y, _, _, s in objs:
        r = {15: 5, 16: 3.6, 17: 3, 18: .7, 19: .3, 13: 1}.get(kind, 1) * s * k / 2
        d.ellipse([x * 2 - r, y * 2 - r, x * 2 + r, y * 2 + r], fill={15: (120, 78, 30), 16: (190, 80, 24), 17: (210, 170, 50), 18: (170, 160, 80), 19: (150, 130, 70)}.get(kind, (120, 120, 120)))
    for x, y, yaw, kind in SITES:
        a, b = {0: (4.7, 7), 1: (7.6, 5.7), 2: (2.7, 3.7), 3: (7.4, 4.4), 4: (1.7, 8.6), 5: (3, .4), 6: (1.6, .2)}.get(int(kind), (.8, .8))
        c, s = math.cos(yaw), math.sin(yaw)
        d.polygon([((x + u * a * c - v * b * s) * 2, (y + u * a * s + v * b * c) * 2) for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1))], fill=(230, 230, 235))
    im.transpose(Image.FLIP_TOP_BOTTOM).save(A.PREVIEW / "feldplan.png")


if __name__ == "__main__":
    main()
