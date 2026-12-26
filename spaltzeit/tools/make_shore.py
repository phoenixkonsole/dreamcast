#!/usr/bin/env python3
"""Karte, Bauten, Boote und Uniformen von Kapitel 6: der Strand in der Normandie.

    python3 tools/make_shore.py romdisk

Orte stehen in src/shore.h und werden von dort gelesen. Schreibt shore.bin, die
Schattenkarte shadow6.tex, die Blätter hedge.tex und things6.tex, die Uniformen
und die Netze, die nicht aus art/ kommen.
"""
import math
import re
import struct
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

import make_war as W                                         # Bausteine: Rohre, Balken, Laubbüschel
import make_assets as A
from make_assets import BARK, CELL, N, SIZE, THINGS, Mesh, art, hat, noise, path_distance, rgb, smooth, tone

rng = np.random.default_rng(1944)
text = (Path(__file__).resolve().parents[1] / "src" / "shore.h").read_text()
W.text = text                                                # rows() und spot() lesen jetzt hier
SITES, PATH, TRENCH, SIDE, CRATER = (W.rows(n) for n in ("SITES", "PATH", "TRENCH", "SIDE", "CRATER"))
NEST, GUN_AT, MG = (W.spot(n) for n in ("NEST", "GUN_AT", "MG"))
LEAF, CONCRETE, BOARDS = 15, 17, 18                          # Nummern in MESH_MAT: gestanztes Blatt, zwei Kacheln
STEEL, PLANK, GREY, TRACK = (512, 896, 128), (640, 896, 128), (768, 896, 128), (896, 896, 128)
BURLAP = (256, 512, 256)                                     # Sackleinen
TOP = 22.0                                                   # Höhe der Ebene über dem Hang
on, lathe, cell, flush = W.on, W.lathe, W.cell, W.flush
beam = lambda m, a, b, w, h, f=STEEL, col=(1, 1, 1), taper=1.0: W.beam(m, a, b, w, h, f, col, taper)

# ---------------------------------------------------------------- Texturen


def sheet6():
    im = Image.new("RGB", (1024, 1024), (88, 86, 74))
    for name, (x, y, n) in A.SHEET6.items():
        a = np.asarray(art(name).convert("RGB")).astype(float) / 255
        g = a.mean(2, keepdims=True)
        red = smooth(.06, .16, a[..., 0] - a[..., 2])[..., None]
        if name in ("garand", "thompson", "kar98"):          # Nussbaum statt Kirsche
            a = a * (1 - red) + (g * np.array((1.34, .98, .66)) * .92) * red
        if name == "hedgehog":                               # Rost, unten dunkel vom Wasser
            a = g * np.array((1.10, .74, .52)) * (.75 + .5 * noise(a.shape[0], 9, 601, 4)[..., None])
        if name == "ammobox":
            a = (.55 * g + .16) * np.array((.92, .96, .62))
        if name == "thompson":                               # brünierter Stahl, nicht blau
            steel = 1 - smooth(.05, .12, a.max(2) - a.min(2))[..., None]
            a = a * (1 - steel) + g * np.array((.60, .585, .56)) * steel
        if name in ("mg42", "kar98"):                                   # blanke Stellen: brüniert statt weiß
            pale = smooth(.34, .6, a.min(2))[..., None]
            a = a * (1 - pale) + np.array((.30, .30, .32)) * (.7 + .4 * g) * pale
        if name == "sherman":
            a = a * np.array((1.0, 1.02, .86)) * 1.12
        im.paste(rgb(a * 1.06).resize((n, n), Image.LANCZOS), (x, y))
    n = 128
    y, x = np.mgrid[0:n, 0:n] / n
    grain, spot = noise(n, 32, 611, 3), noise(n, 6, 612, 4)
    put = lambda f, a: im.paste(rgb(a), f[:2])
    put(STEEL, ((.38 + .12 * grain + .20 * (spot - .5))[..., None] * np.array((.98, 1.0, .98))) * (1 - smooth(.62, .74, spot)[..., None] * np.array((.05, .35, .55))))
    long = np.asarray(Image.fromarray((noise(n, 24, 613, 3) * 255).astype("u1")).resize((n * 7, n), Image.BICUBIC).crop((0, 0, n, n))) / 255.
    gap = smooth(0, .05, np.minimum(y * 4 % 1, 1 - y * 4 % 1))
    put(PLANK, ((.62 + .7 * (long - .5)) * (.42 + .58 * gap))[..., None] * np.array((.74, .64, .50)))
    put(GREY, (.60 + .16 * (grain - .5) + .3 * (spot - .5))[..., None] * np.array((.98, .96, .90)))
    n = 256                                                  # Sackleinen: grobes Gewebe, Flecken, oben und unten die Naht
    y, x = np.mgrid[0:n, 0:n] / n
    weave = .5 + .25 * np.sin(x * math.tau * 24) + .25 * np.sin(y * math.tau * 24)
    a = (.50 + .10 * (weave - .5) + .30 * (noise(n, 6, 615, 5) - .5)) * (1 - .35 * smooth(.02, .0, np.abs(x - .06))) * (1 - .35 * smooth(.02, .0, np.abs(x - .94)))
    a *= 1 - .45 * smooth(.012, .004, np.abs(y - .5)) * (np.sin(x * math.tau * 30) > -.2)
    put(BURLAP, a[..., None] * np.array((1.0, .87, .63)))
    n = 128
    y, x = np.mgrid[0:n, 0:n] / n
    # Kette mit Laufrollen von der Seite: u läuft den Panzer entlang
    t = np.full((n, n), .20) + .05 * grain
    lug = (np.minimum(y, 1 - y) < .12) & ((x * 16) % 1 < .62)
    t = np.where(np.minimum(y, 1 - y) < .15, .27, t)
    t = np.where(lug, .40, t)
    for k in range(6):
        d = np.hypot((x - (k + .5) / 6) * 6, (y - .60) * 3.1)
        t = np.where(d < .47, .34 + .06 * grain, t)
        t = np.where((d < .47) & (d > .38), .13, t)
        t = np.where(d < .13, .46, t)
    for k in range(3):                                       # Schwingen über je zwei Rollen
        t = np.where((np.abs(x - (k + .5) / 3) < .05) & (y > .22) & (y < .62), .36, t)
    put(TRACK, t[..., None] * np.array((1.0, .96, .82)))
    A.texture("things6", im, 0, vq=True)
    n = 256                                                  # Schalungsbeton: waagerechte Bretterspuren, Regenfahnen
    y, x = np.mgrid[0:n, 0:n] / n
    streak = np.asarray(Image.fromarray((noise(n, 20, 621, 3) * 255).astype("u1")).resize((n, n * 6), Image.BICUBIC).crop((0, 0, n, n))) / 255.
    a = .58 + .14 * (noise(n, 5, 622, 5) - .5) + .10 * (noise(n, 64, 623, 2) - .5) - .10 * smooth(.55, .85, streak)
    a *= 1 - .20 * smooth(.035, .0, np.minimum(y * 6 % 1, 1 - y * 6 % 1))
    a *= 1 - .5 * (noise(n, 40, 624, 1) > .93)
    A.texture("concrete", rgb(a[..., None] * np.array((1.0, .97, .89))), 0, vq=True)
    a = np.asarray(art("planks").convert("RGB").resize((256, 256), Image.LANCZOS)).astype(float) / 255
    g = a.mean(2, keepdims=True)
    A.texture("boards", rgb(np.clip(g / g.mean() * .56, 0, 1) * np.array((1.0, .95, .86))), 0, vq=True)


GREEN = [(.16, .22, .07), (.25, .33, .10), (.34, .41, .14), (.42, .46, .20)]
THORN = [(.13, .19, .07), (.22, .30, .11), (.33, .38, .17), (.55, .56, .44)]


def hedge_sheet():
    """Aufteilung wie das Herbstblatt; statt Birke steht dort Stacheldraht."""
    r = np.random.default_rng(1066)
    im = Image.new("RGBA", (512, 512), (70, 78, 40, 0))
    im.paste(W.clump([art(f"oaktwig{k}") for k in range(4)], THORN, 90, 44, r, .33), W.MAPLE_C[:2])
    im.paste(W.clump([art(f"oaktwig{k}") for k in range(4)], GREEN, 50, 62, r, .30, True), W.OAK_C[:2])
    k = 4                                                    # Drahtrolle von der Seite
    f = W.BIRCH_C
    g = Image.new("RGBA", (160 * k, 160 * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(g)
    for q in range(-1, 8):
        for half, c in ((80, (92, 80, 68, 255)), (80, (120, 106, 90, 255))):
            cx, cy, rx, ry = (q * 23 + (12 if c[0] > 100 else 0)) * k, 80 * k, 34 * k, 70 * k
            d.ellipse([cx - rx, cy - ry, cx + rx, cy + ry], outline=c, width=int(1.7 * k))
            for w in range(14):                              # Stacheln
                a = w * math.tau / 14 + q
                x, y = cx + rx * math.cos(a), cy + ry * math.sin(a)
                for s in (-1, 1):
                    d.line([x - 4 * k * math.cos(a + s), y - 4 * k * math.sin(a + s), x + 4 * k * math.cos(a + s), y + 4 * k * math.sin(a + s)], fill=c, width=int(1.3 * k))
    d.line([0, 84 * k, 160 * k, 78 * k], fill=(104, 92, 78, 255), width=int(1.6 * k))
    a = np.asarray(g).astype(float)
    small = a.reshape(160, k, 160, k, 4)
    al = small[..., 3].mean((1, 3))
    c = (small[..., :3] * small[..., 3:]).sum((1, 3)) / (small[..., 3:].sum((1, 3)) + 1)
    c[al < 4] = (98, 86, 72)
    im.paste(Image.fromarray(np.dstack([c, np.where(al > 62, 255, 0)]).clip(0, 255).astype("u1"), "RGBA"), f[:2])
    b = np.asarray(art("bark").convert("RGB").resize((64, 320), Image.LANCZOS).resize((32, 160), Image.LANCZOS)).astype(float)
    im.paste(Image.fromarray((b.mean(2, keepdims=True) * (.46, .43, .40)).clip(0, 255).astype("u1")), W.BARK_C[:2])
    k = 4                                                    # Strandhafer, daneben Wiese mit Mohn
    for f, tall, cols, heads in ((W.GRASS_C, 1.0, [(150, 152, 96), (128, 138, 80), (176, 168, 112)], None), (W.WEED_C, .85, [(98, 118, 52), (116, 132, 62), (84, 104, 48)], [(176, 34, 22), (190, 44, 26), (214, 206, 180)])):
        g = Image.new("RGBA", (f[2] * k, f[3] * k), (0, 0, 0, 0))
        d = ImageDraw.Draw(g)
        for q in range(84 if not heads else 60):
            c = cols[r.integers(len(cols))]
            s = r.uniform(.6, 1.12)
            x0, l, a = f[2] * k * r.uniform(.2, .8), f[3] * k * r.uniform(.45, .97) * tall, r.uniform(-.45, .45)
            A.blade(d, x0, f[3] * k * .99, -math.pi / 2 + a, l, k * r.uniform(2.2, 3.8), tuple(int(v * s) for v in c) + (255,), r.uniform(-.6, .6))
            if heads and q % 5 == 0:
                px, py, e = x0 + math.sin(a) * l, f[3] * k * .99 - math.cos(a) * l * .96, k * r.uniform(2.4, 4)
                d.ellipse([px - e, py - e, px + e, py + e], fill=heads[r.integers(len(heads))] + (255,))
        im.paste(flush(g, f[2], f[3]), f[:2])
    return im


def bush():
    """Heckenstück: dichtes Dornengestrüpp, 5 m breit."""
    r = np.random.default_rng(21)
    m = Mesh()
    spots = []
    for k in range(13):
        a = k * 2.4
        ring = .5 if k < 3 else 1.7
        z = 2.7 - k * .1 if k < 3 else r.uniform(.9, 2.3)
        spots.append((ring * 1.25 * math.cos(a), ring * .7 * math.sin(a), z, r.uniform(1.15, 1.55), a, r.uniform(.1, .5), .66 + .17 * z))
    W.crown(m, W.MAPLE_C, spots)
    return [(LEAF, 1, m)]


def snag():
    """Zerschossener Baum: verkohlter Stamm, zwei Aststümpfe."""
    m = Mesh()
    def stem(path, radii, sides):
        t = Mesh()
        t.tube(path, radii, sides, (1, 1, 1), .22, 1)
        o = len(m.v)
        c = W.BARK_C
        m.v += [(x, y, z, (c[0] + 2 + (u % 1.001) * 28) / 512, (2 + abs(v % 2 - 1) * 156) / 512, q, a) for x, y, z, u, v, q, a in t.v]
        m.t += [tuple(i + o for i in q) for q in t.t]
    stem([(0, 0, -.4), (.05, 0, 1.6), (.22, .1, 3.8), (.18, .22, 5.8), (.5, .3, 7.2)], [.34, .25, .20, .13, .01], 7)
    stem([(.12, .05, 2.9), (.9, -.3, 4.0), (1.3, -.5, 5.1)], [.12, .08, .01], 4)
    stem([(.2, .1, 4.2), (-.6, .5, 5.0), (-.9, .9, 5.3)], [.10, .06, .01], 4)
    return [(LEAF, 0, m)]


def nature():
    im = hedge_sheet()
    A.SHEETS[LEAF] = np.asarray(im)
    tree = W.oak()
    models = {"shoak": tree, "shhedge": bush(), "shsnag": snag(), "shweed": W.weed()}
    # Maße der Fernbilder: dieselben Zahlen stehen in src/render.cpp (KINDS)
    for name, f, half, height in (("shhedge", W.FAR_MAPLE, 3.0, 3.8), ("shoak", W.FAR_OAK, 6.4, 11.6), ("shsnag", W.FAR_BIRCH, 1.7, 7.4)):
        k = 2
        q = A.raster(models[name], lambda p: np.stack([(p[:, 0] + half) / (2 * half) * f[2] * k, (1 - p[:, 2] / height) * f[3] * k, -p[:, 1]], 1), f[2] * k, f[3] * k)
        im.paste(flush(Image.fromarray(q, "RGBA"), f[2], f[3]), f[:2])
    for name, parts in models.items():
        A.save_mesh(name, parts)
    A.texture("hedge", im, 1, vq=True)
    return models


def uniforms():
    dog = np.asarray(art("hund").convert("RGB")).astype(float) / 255
    dog = np.where(dog[..., 2:] > dog[..., :1], dog.mean(2, keepdims=True) * (1.02, .98, .92), dog)      # kein blauer Schimmer im Fell
    A.texture("hund", rgb(np.clip(dog * 1.18 + .012, 0, 1)).resize((256, 256), Image.LANCZOS), 0, vq=True)
    a = np.asarray(art("gi").convert("RGB")).astype(float) / 255 * 1.25
    skin = smooth(.06, .16, a[..., 0] - a[..., 2] - .15 * a[..., 0])[..., None] * smooth(.25, .4, a[..., 0])[..., None]
    g = a.mean(2, keepdims=True)
    n = a.shape[0]
    wet = (.80 + .34 * noise(n, 6, 631, 5))[..., None]         # Salz und nasser Sand
    cloth = (g * .82 + .18 * a) * np.array((1.38, 1.25, .94)) * wet
    A.texture("gi", rgb(a * skin * (.87, .85, .85) + cloth * (1 - skin)).resize((512, 512), Image.LANCZOS), 0, vq=True)
    a = np.asarray(art("landser").convert("RGB")).astype(float) / 255
    A.texture("landser", rgb(np.clip(a, 0, 1) ** .92 * 1.08), 0, vq=True)


# ---------------------------------------------------------------- Bauten


def tile(m, p, s, col=(1, 1, 1), n=None, shade=None, axes=None, at=(0, 0)):
    """Fläche mit gekachelter Textur; s ist die Kantenlänge der Kachel in Metern."""
    p = [np.array(q, float) for q in p]
    if axes is None:
        k = np.abs(np.cross(p[1] - p[0], p[-1] - p[0]))
        axes = ((1, 2), (0, 2), (0, 1))[int(np.argmax(k))]
    m.quad(p, [(q[axes[0]] / s + at[0], -q[axes[1]] / s + at[1]) for q in p], col, n, shade)


def boxed(m, lo, hi, s, col=(1, 1, 1), skip=(), shade=(1, 1)):
    """Quader mit Kacheln; skip nennt fehlende Seiten wie '-z'."""
    lo, hi = np.array(lo, float), np.array(hi, float)
    for ax in range(3):
        for sg in (-1, 1):
            if ("-" if sg < 0 else "+") + "xyz"[ax] in skip:
                continue
            b, c = [q for q in range(3) if q != ax]
            p = []
            for u, v in ((0, 0), (1, 0), (1, 1), (0, 1)):
                q = np.zeros(3)
                q[ax] = hi[ax] if sg > 0 else lo[ax]
                q[b], q[c] = (hi if u else lo)[b], (hi if v else lo)[c]
                p.append(q)
            n = np.zeros(3)
            n[ax] = sg
            tile(m, p, s, col, n, [shade[1] if q[2] > (lo[2] + hi[2]) / 2 else shade[0] for q in p] if ax < 2 else None)


def seawall(fine):
    """Ufermauer, 5 m, Vorderseite zum Meer (-y), geneigt, die Krone angeschlagen."""
    m = Mesh()
    r = np.random.default_rng(31)
    n = 5 if fine else 1
    x = np.linspace(-2.5, 2.5, n + 1)
    top = 1.36 - np.where((np.arange(n + 1) % n) == 0, 0, r.uniform(0, .16, n + 1))
    for k in range(n):
        a, b, ta, tb = x[k], x[k + 1], top[k], top[k + 1]
        wet = [.52, .52, .95, .95]
        tile(m, [(a, -.52, -.6), (b, -.52, -.6), (b, -.30, tb), (a, -.30, ta)], 2.5, (.98, .97, .93), (0, -1, .15), wet)
        tile(m, [(a, -.30, ta), (b, -.30, tb), (b, .30, tb), (a, .30, ta)], 2.5, (1.05, 1.03, .98), (0, 0, 1))
        tile(m, [(b, .30, -.4), (a, .30, -.4), (a, .30, ta), (b, .30, tb)], 2.5, (.95, .93, .90), (0, 1, .1), [.6, .6, .95, .95])
    for e in (-1, 1):
        tile(m, [(e * 2.5, -.52, -.6), (e * 2.5, .30, -.6), (e * 2.5, .30, 1.36), (e * 2.5, -.30, 1.36)], 2.5, (.9, .88, .85), (e, 0, 0))
    return [(CONCRETE, 0, m)]


def wire():
    """Zwei Rollen Stacheldraht an Holzpfählen, 5 m."""
    w, p = Mesh(), Mesh()
    f = W.BIRCH_C
    uv = cell((f[0], f[1], 160, 160), [(0, 1), (1, 1), (1, 0), (0, 0)], 1)
    for x0 in (-2.5, 0):
        for y0, y1, z0, z1, s in ((-.55, .05, 0, .95, .85), (.55, -.05, 0, .95, 1), (-.45, .45, .62, 1.18, 1.05)):
            w.quad([(x0, y0, z0), (x0 + 2.5, y0, z0), (x0 + 2.5, y1, z1), (x0, y1, z1)], uv, (1, 1, 1), (0, -.3, 1), [s * .8, s * .8, s, s])
    for x in (-1.6, 1.3):
        beam(p, (x, .02, -.3), (x + .05, -.03, 1.35), .09, .09, PLANK, (.72, .68, .62))
    return [(LEAF, 1, w), (THINGS, 0, p)]


def revet(fine):
    """Grabenwand, 5 m: Pfosten, Bretter, obenauf Erde und Sandsäcke. Die Schauseite zeigt nach -y, dahinter liegt die Böschung."""
    m, t, e = Mesh(), Mesh(), Mesh()
    r = np.random.default_rng(41)
    H = 1.62
    rows = 5 if fine else 1
    for k in range(rows):
        z0, z1 = -.25 + (H + .25) * k / rows, -.25 + (H + .25) * (k + 1) / rows
        o = 0
        tile(m, [(-2.5, o, z0), (2.5, o, z0), (2.5, o, z1), (-2.5, o, z1)], 1.7, (.78, .74, .66), (0, -1, .25), [.42 + .5 * k / rows] * 2 + [.42 + .5 * (k + 1) / rows] * 2, (0, 2), (r.uniform(0, 1), 0))
    for x in ((-2.4, -.8, .8, 2.4) if fine else (-1.6, 1.6)):
        beam(t, (x, -.09, -.3), (x + r.uniform(-.04, .04), -.07, H + .12), .14, .12, PLANK, (.82, .78, .72))
    if fine:
        beam(t, (-2.5, -.06, H * .62), (2.5, -.06, H * .62), .07, .13, PLANK, (.80, .76, .70))
    # die Krone läuft zum Gelände hin aus
    tile(e, [(-2.5, 0, H), (2.5, 0, H), (2.5, .5, H + .12), (-2.5, .5, H + .12)], 5, (.50, .42, .31), (0, -.2, 1))
    tile(e, [(-2.5, .5, H + .12), (2.5, .5, H + .12), (2.5, 2.9, H - .02), (-2.5, 2.9, H - .02)], 5, (.50, .44, .32), (0, .1, 1))
    return [(BOARDS, 0, m), (THINGS, 0, t), (0, 0, e)]


def casemate(state):
    """Geschützbunker: Front +x mit Scharte, hinten eine Tür bei y = +3. 0 ganz, 1 fern, 2 gesprengt."""
    m, t, e = Mesh(), Mesh(), Mesh()
    X, Y, T, R0, R1 = 7.0, 8.0, 1.6, 3.4, 5.0
    c, soot = (.96, .95, .91), .55 if state == 2 else 1
    D0, D1, DH = 1.9, 4.1, 2.3                               # Tür
    s = 3.2
    up = [.62, .62, 1, 1]
    # außen
    for sg in (-1, 1):
        tile(m, [(-X, sg * Y, -.5), (X, sg * Y, -.5), (X, sg * Y, R1), (-X, sg * Y, R1)], s, c, (0, sg, .1), up)
    for y0, y1, z0, z1 in ((-Y, D0, -.5, R1), (D1, Y, -.5, R1), (D0, D1, DH, R1)):
        tile(m, [(-X, y0, z0), (-X, y1, z0), (-X, y1, z1), (-X, y0, z1)], s, c, (-1, 0, .1), up)
    A_, B_, Z0, Z1 = 3.1, 1.7, .95, 2.75                     # Scharte: außen weit, innen eng
    for y0, y1, z0, z1 in ((-Y, -A_, -.5, R1), (A_, Y, -.5, R1), (-A_, A_, -.5, Z0 - .25), (-A_, A_, Z1 + .3, R1)):
        tile(m, [(X, y0, z0), (X, y1, z0), (X, y1, z1), (X, y0, z1)], s, c, (1, 0, .1), up)
    if state == 1:
        tile(m, [(X - .3, -A_, Z0 - .25), (X - .3, A_, Z0 - .25), (X - .3, A_, Z1 + .3), (X - .3, -A_, Z1 + .3)], s, (.06, .06, .07), (1, 0, 0))
        tile(m, [(-X + .3, D0, 0), (-X + .3, D1, 0), (-X + .3, D1, DH), (-X + .3, D0, DH)], s, (.05, .05, .06), (-1, 0, 0))
        tile(e, [(-X, -Y, R1), (X, -Y, R1), (X, Y, R1), (-X, Y, R1)], 5, (.42, .44, .24), (0, 0, 1))
        return [(CONCRETE, 0, m), (0, 0, e)]
    xi = X - T
    for sg in (-1, 1):                                       # Laibung der Scharte, abgetreppt
        tile(m, [(X, sg * A_, Z0 - .25), (xi, sg * B_, Z0), (xi, sg * B_, Z1), (X, sg * A_, Z1 + .3)], s, c, (.3, -sg, .1), [.75, .45, .45, .75], (0, 2))
    tile(m, [(X, -A_, Z0 - .25), (X, A_, Z0 - .25), (xi, B_, Z0), (xi, -B_, Z0)], s, c, (0, 0, 1), [.95, .95, .6, .6])
    tile(m, [(X, -A_, Z1 + .3), (X, A_, Z1 + .3), (xi, B_, Z1), (xi, -B_, Z1)], s, c, (0, 0, -1), [.6, .6, .35, .35])
    # Türlaibung
    x0, x1 = -X, -X + T
    for y, sg in ((D0, 1), (D1, -1)):
        tile(m, [(x0, y, 0), (x1, y, 0), (x1, y, DH), (x0, y, DH)], s, c, (0, sg, .1), [.8, .45, .4, .75])
    tile(m, [(x0, D0, DH), (x0, D1, DH), (x1, D1, DH), (x1, D0, DH)], s, c, (0, 0, -1), [.5, .5, .3, .3])
    # innen: Licht fällt durch Scharte und Tür, die Ecken bleiben dunkel
    yi = Y - T
    def glim(p):
        d1 = math.dist(p, (xi, 0, 1.8))
        d2 = math.dist(p, (x1, 3, 1.0))
        v = .24 + .85 * math.exp(-d1 / 3.2) + .55 * math.exp(-d2 / 2.4)
        if state == 2:
            v += .85 * math.exp(-math.dist(p, (-.4, 0, R0)) / 3.6)
        return min(1.15, v)
    def grid(p0, eu, ev, nu, nv, n, col=c, hole=None):
        p0, eu, ev = (np.array(q, float) for q in (p0, eu, ev))
        for i in range(nu):
            for j in range(nv):
                p = [p0 + eu * (a / nu) + ev * (b / nv) for a, b in ((i, j), (i + 1, j), (i + 1, j + 1), (i, j + 1))]
                if hole and hole(sum(p) / 4):
                    continue
                k = 1 / max(.3, m.light(n, (1, 1, 1))[0])
                tile(m, p, s, tuple(q * soot for q in col), n, [glim(q) * k * .8 for q in p])
    opening = lambda q: abs(q[1]) < B_ and Z0 < q[2] < Z1
    # die Vorderwand um die Scharte herum in vier Feldern
    for y0, y1, z0, z1, nu, nv in ((-yi, -B_, 0, R0, 3, 2), (B_, yi, 0, R0, 3, 2), (-B_, B_, 0, Z0, 2, 1), (-B_, B_, Z1, R0, 2, 1)):
        grid((xi, y0, z0), (0, y1 - y0, 0), (0, 0, z1 - z0), nu, nv, (-1, 0, 0))
    for y0, y1, z0, z1, nu, nv in ((-yi, D0, 0, R0, 4, 2), (D1, yi, 0, R0, 1, 2), (D0, D1, DH, R0, 1, 1)):
        grid((x1, y0, z0), (0, y1 - y0, 0), (0, 0, z1 - z0), nu, nv, (1, 0, 0))
    for sg in (-1, 1):
        grid((x1, sg * yi, 0), (xi - x1, 0, 0), (0, 0, R0), 5, 2, (0, -sg, 0))
    grid((x1, -yi, .03), (xi - x1, 0, 0), (0, 2 * yi, 0), 6, 7, (0, 0, 1), (.80, .77, .70))
    r = np.random.default_rng(51)
    gone = (lambda q: math.hypot(q[0] + .4, q[1] * .8) < 2.9) if state == 2 else None
    grid((x1, -yi, R0), (xi - x1, 0, 0), (0, 2 * yi, 0), 6, 7, (0, 0, -1), c, gone)
    n = 7
    for i in range(n):                                       # Dach mit Grasnarbe
        for j in range(n):
            p = [(-X + 2 * X * a / n, -Y + 2 * Y * b / n, R1) for a, b in ((i, j), (i + 1, j), (i + 1, j + 1), (i, j + 1))]
            if gone and gone(np.mean(p, 0)):
                continue
            tile(e, p, 5, (.42, .44, .24) if state == 0 else (.30, .28, .22), (0, 0, 1))
    if state == 2:                                           # Bruchkante und Trümmer
        k = 12
        for q in range(k):
            a, b = q * math.tau / k, (q + 1) * math.tau / k
            P = lambda a, z, w: (-.4 + 3.1 * w * math.cos(a), 3.7 * w * math.sin(a), z)
            tile(m, [P(a, R0, .92), P(b, R0, .92), P(b, R1, 1.12), P(a, R1, 1.12)], 2, (.86, .84, .78), (-math.cos(a), -math.sin(a), .3), axes=(1, 2))
        for q in range(16):
            a, d = r.uniform(0, 6.28), r.uniform(1.4, 4.2)
            x, y, w = d * math.cos(a) - .4, d * math.sin(a), r.uniform(.25, .8)
            if x < -2.8 and 1 < y < 5:
                continue
            b = Mesh()
            b.box((0, 0, w * .3), (w * 1.6, w, w * .7), (.72, .70, .65), r.uniform(0, 3), .5)
            tilt = r.uniform(-.4, .4)
            o = len(m.v)
            m.v += [(x + vx, y + vy, max(0, vz + tilt * vx), u, v, cc, al) for vx, vy, vz, u, v, cc, al in b.v]
            m.t += [tuple(i + o for i in f) for f in b.t]
        for q in range(9):                                   # Bewehrung ragt aus der Kante
            a = q * .7 + .2
            x, y = -.4 + 3.0 * math.cos(a), 3.5 * math.sin(a)
            beam(t, (x, y, 4.2), (x - math.cos(a) * 1.1, y - math.sin(a) * 1.1, 3.9 + r.uniform(-.7, .5)), .035, .035, STEEL, (.8, .55, .4))
    else:                                                    # Regale mit Kartuschen, Kabel
        for y in (-5.9, -5.0):
            beam(t, (-4.6, y, .0), (-4.6, y, 1.7), .07, .07, STEEL, (.5, .5, .5))
            beam(t, (-1.6, y, .0), (-1.6, y, 1.7), .07, .07, STEEL, (.5, .5, .5))
        for z in (.35, 1.05):
            beam(t, (-4.7, -5.45, z), (-1.5, -5.45, z), 1.0, .05, PLANK, (.5, .47, .42))
            for q in range(7):
                x = -4.3 + q * .43
                lathe(t, (x, -5.4, z + .03), (x, -5.4, z + .60), [(0, .09), (.7, .09), (.9, .055), (1, .0)], 6, STEEL, (.85, .74, .42))
        beam(t, (-5.3, 5.9, 2.9), (5.3, 5.9, 2.9), .06, .06, STEEL, (.3, .3, .3))
        for x in (-2.2, 1.6):
            beam(t, (x, -6.3, 3.36), (x, 6.3, 3.36), .22, .10, STEEL, (.42, .42, .42))
    return [(CONCRETE, 0, m), (THINGS, 0, t), (0, 0, e)]


def fieldgun(fine):
    """Küstengeschütz auf Drehsockel, Mündung nach +x."""
    m = Mesh()
    g = (.86, .84, .66)
    k = 12 if fine else 6
    lathe(m, (-.9, 0, 1.72), (4.7, 0, 1.86), [(0, .0), (0, .24), (.17, .24), (.18, .19), (.40, .17), (.41, .145), (.90, .105), (.905, .165), (.965, .165), (.97, .12), (1, .12), (1, .075), (.93, .07)], k, STEEL, g)
    for y in (-.17, .17):
        lathe(m, (.1, y, 1.42), (2.0, y, 1.47), [(0, .0), (0, .085), (1, .085), (1, 0)], 6, STEEL, g)
    beam(m, (-1.05, 0, 1.72), (-.35, 0, 1.73), .56, .52, STEEL, (.78, .77, .62))      # Verschluss
    for sg in (-1, 1):                                       # Schild, nach hinten geneigt
        m.quad([(.75, sg * .24, .75), (.60, sg * 1.35, .75), (.35, sg * 1.30, 2.45), (.45, sg * .24, 2.55)], on(STEEL, [(0, 1), (1, 1), (1, 0), (0, 0)]), g, (1, sg * .15, .2))
        m.quad([(.60, sg * 1.35, .75), (.0, sg * 1.62, .75), (-.1, sg * 1.5, 2.2), (.35, sg * 1.30, 2.45)], on(STEEL, [(0, 1), (.6, 1), (.6, 0), (0, 0)]), g, (.6, sg, .2))
        beam(m, (.35, sg * .36, .55), (-.55, sg * .36, 1.70), .10, .55, STEEL, g)
    m.quad([(.75, -.24, .75), (.75, .24, .75), (.62, .24, 1.45), (.62, -.24, 1.45)], on(STEEL, [(0, 1), (.4, 1), (.4, 0), (0, 0)]), g, (1, 0, .2))
    lathe(m, (0, 0, 0), (0, 0, .62), [(0, 1.25), (.25, 1.25), (.3, .8), (1, .55), (1, 0)], k + 2, STEEL, (.74, .73, .62))
    if fine:
        for sg in (-1, 1):
            lathe(m, (-.35, sg * .52, 1.3), (-.35, sg * .60, 1.3), [(0, .20), (1, .20), (1, .15), (0, .15)], 10, STEEL, (.6, .6, .55))
            beam(m, (-.35, sg * .40, 1.3), (-.35, sg * .60, 1.3), .05, .05, STEEL, (.6, .6, .55))
        beam(m, (-.9, .75, .55), (-.4, .75, .55), .42, .06, PLANK, (.7, .6, .5))
    return [(THINGS, 0, m)]


GREYBOAT = (1.02, 1.08, 1.10)


def craft(fine, wreck=False):
    """Landungsboot, Bug nach +x, die Wasserlinie bei z = 0; die Rampe ist ein eigenes Netz."""
    m, t = Mesh(), Mesh()
    L, B, IN, G = 5.4, 1.62, 1.22, 1.62
    c = tuple(q * (.55 if wreck else 1) for q in GREYBOAT)
    n = 5 if fine else 2
    xs = np.linspace(-L, L - .15, n + 1)
    rise = lambda x: G + .22 * max(0, (x - 2) / 3.4) ** 1.5
    keel = lambda x: -.75 + .55 * max(0, (x - 1.5) / 3.9) ** 1.5
    for sg in (-1, 1):
        for a, b in zip(xs, xs[1:]):
            tile(m, [(a, sg * (B - .12), keel(a)), (b, sg * (B - .12), keel(b)), (b, sg * B, rise(b)), (a, sg * B, rise(a))], 1.9, c, (0, sg, .1), [.42, .42, 1, 1], (0, 2))
            if b > -3.1:
                a_ = max(a, -3.2)
                tile(m, [(a_, sg * IN, .2), (b, sg * IN, .2), (b, sg * IN, rise(b)), (a_, sg * IN, rise(a_))], 1.4, tuple(q * .92 for q in c), (0, -sg, .2), [.42, .42, .95, .95], (0, 2))
            tile(m, [(a, sg * IN, rise(a)), (b, sg * IN, rise(b)), (b, sg * B, rise(b)), (a, sg * B, rise(a))], 1.9, tuple(q * 1.05 for q in c), (0, 0, 1))
        if fine:                                             # Spanten und Scheuerleiste
            for x in (-2.4, -1.0, .4, 1.8, 3.2, 4.6):
                beam(t, (x, sg * (IN - .03), .22), (x, sg * (IN - .03), rise(x) - .02), .10, .07, PLANK, (.62, .66, .68))
            beam(t, (-L, sg * (B + .03), 1.05), (L - .3, sg * (B + .03), 1.12), .08, .12, STEEL, (.9, .9, .9))
    tile(m, [(-3.2, -IN, .22), (L - .1, -IN, .22), (L - .1, IN, .22), (-3.2, IN, .22)], 1.3, tuple(q * .62 for q in c), (0, 0, 1))
    tile(m, [(-3.2, -IN, .2), (-3.2, IN, .2), (-3.2, IN, G), (-3.2, -IN, G)], 1.4, c, (1, 0, .1), [.45, .45, .95, .95])
    tile(m, [(-L, -B, -.7), (-L, B, -.7), (-L, B, G), (-L, -B, G)], 1.9, c, (-1, 0, .1), [.45, .45, 1, 1])
    tile(m, [(-L, -IN, 1.15), (-3.2, -IN, 1.15), (-3.2, IN, 1.15), (-L, IN, 1.15)], 1.5, tuple(q * .8 for q in c), (0, 0, 1))
    tile(m, [(-3.2, -IN, 1.15), (-3.2, IN, 1.15), (-3.2, IN, G), (-3.2, -IN, G)], 1.5, c, (-1, 0, .1))
    if fine:
        boxed(m, (-4.7, -.55, 1.15), (-3.5, .55, 1.62), 1.2, tuple(q * .95 for q in c), ("-z",))          # Motorkasten
        beam(t, (-3.35, .72, 1.15), (-3.35, .72, 2.05), .10, .10, STEEL, (.9, .95, 1))
        lathe(t, (-3.45, .72, 2.0), (-3.52, .72, 2.04), [(0, .21), (1, .21), (1, .17), (0, .17)], 10, STEEL, (.6, .6, .6))
        for sg in (-1, 1):
            beam(t, (4.9, sg * 1.42, 1.9), (4.9, sg * 1.42, 2.35), .12, .12, STEEL, (.8, .8, .85))
    return [(BOARDS, 0, m)] + ([(THINGS, 0, t)] if t.v else [])


def bags(fine):
    """Sandsackmauer, 1,9 m lang: drei Lagen im Verband, jeder Sack ein Kissen mit Naht."""
    r = np.random.default_rng(77)
    m = Mesh()
    def sack(x, y, z, a, l, w, h):
        c, s = math.cos(a), math.sin(a)
        put = lambda p: (x + p[0] * c - p[1] * s, y + p[0] * s + p[1] * c, z + p[2])
        tone_ = r.uniform(.80, 1.08)
        rings = [(-1, .12, .06), (-.80, .88, .86), (0, 1, 1), (.80, .88, .86), (1, .12, .06)] if fine else [(-1, .5, .3), (0, 1.06, 1), (1, .5, .3)]
        sides = 8 if fine else 4
        P = []
        for t, wide, high in rings:
            row = []
            for k in range(sides):
                b = 2 * math.pi * (k + .5) / sides
                cb, sb = math.cos(b), math.sin(b)
                e = .62                                      # eher Kissen als Walze
                cy, cz = math.copysign(abs(cb) ** e, cb), math.copysign(abs(sb) ** e, sb)
                row.append(((t * l / 2, cy * w / 2 * wide, h / 2 + cz * h / 2 * high - .02 * (1 - t * t)), (t * .35, cb, sb)))
            P.append(row)
        for i in range(len(P) - 1):
            for k in range(sides):
                if not fine and k == 2: continue             # die Unterseite sieht aus der Ferne niemand
                q = [P[i][k], P[i + 1][k], P[i + 1][(k + 1) % sides], P[i][(k + 1) % sides]]
                u0, u1 = i / (len(P) - 1), (i + 1) / (len(P) - 1)
                v0, v1 = k / sides, (k + 1) / sides
                n = np.mean([p[1] for p in q], axis=0)
                shade = [tone_ * (.60 + .42 * max(p[1][2], -.6)) for p in q]
                m.quad([put(p[0]) for p in q], on(BURLAP, [(u0, v0), (u1, v0), (u1, v1), (u0, v1)]), (1, 1, 1), (n[0] * c - n[1] * s, n[0] * s + n[1] * c, n[2]), shade)
    for k in range(3):
        n = 4 if k % 2 == 0 else 3
        for q in range(n):
            l = 1.98 / 4 * 1.08
            sack((q - (n - 1) / 2) * 1.98 / 4 + r.uniform(-.02, .02), r.uniform(-.03, .03), k * .185, r.uniform(-.09, .09), l, .34, .21)
    return m


def ramp():
    """Bugrampe, das Gelenk im Ursprung; geschlossen steht sie nach +z, die Innenseite zeigt nach -x."""
    m, t = Mesh(), Mesh()
    H, w = 2.15, 1.24
    c = GREYBOAT
    tile(m, [(0, -w, 0), (0, w, 0), (0, w, H), (0, -w, H)], 1.6, tuple(q * .9 for q in c), (-1, 0, .3), [.7, .7, 1, 1])
    tile(m, [(.09, -w, 0), (.09, w, 0), (.09, w, H), (.09, -w, H)], 1.6, c, (1, 0, .2), [.6, .6, 1, 1])
    for a, b in ((-w, 0), (w, 0)):
        tile(m, [(0, a, 0), (.09, a, 0), (.09, a, H), (0, a, H)], 1.6, c, (0, a, 0))
    tile(m, [(0, -w, H), (.09, -w, H), (.09, w, H), (0, w, H)], 1.6, c, (0, 0, 1))
    for z in (.25, .7, 1.15, 1.6, 2.02):
        beam(t, (-.03, -w + .05, z), (-.03, w - .05, z), .07, .09, STEEL, (1.0, 1.05, 1.1))
    for y in (-w + .08, w - .08):
        beam(t, (-.04, y, .02), (-.04, y, H - .03), .09, .09, STEEL, (1.0, 1.05, 1.1))
    return [(BOARDS, 0, m), (THINGS, 0, t)]


def treads(rough):
    """Laufwerk des Panzers: zwei Ketten mit gemalten Rollen."""
    m = Mesh()
    xs = [(-2.78, .62), (-2.55, .22), (-2.05, .0), (2.0, .0), (2.62, .30), (2.90, .72), (2.62, .98), (-2.55, .98)]
    c = (1.05, 1.02, .95)
    for sg in (-1, 1):
        y0, y1 = sg * .86, sg * 1.29
        low, high = xs[:4] + xs[4:6], None
        # Seitenfläche als Streifen zwischen Unter- und Oberkante
        cols = [-2.78, -2.55, -2.05, 2.0, 2.62, 2.90]
        lo = np.interp(cols, [-2.78, -2.55, -2.05, 2.0, 2.62, 2.90], [.62, .22, 0, 0, .30, .72])
        hi = np.interp(cols, [-2.78, -2.55, 2.62, 2.90], [.66, .98, .98, .74])
        for k in range(5):
            q = [(cols[k], y1, lo[k]), (cols[k + 1], y1, lo[k + 1]), (cols[k + 1], y1, hi[k + 1]), (cols[k], y1, hi[k])]
            m.quad(q, on(TRACK, [((x + 2.9) / 5.8, 1 - z / .98) for x, _, z in q]), c, (0, sg, .35))
        ring = xs if not rough else [xs[0], xs[2], xs[3], xs[5], xs[6], xs[7]]
        for a, b in zip(ring, ring[1:] + ring[:1]):
            n = np.array([b[1] - a[1], 0, a[0] - b[0]])
            n = n if n @ np.array([(a[0] + b[0]) / 2, 0, (a[1] + b[1]) / 2 - .5]) > 0 else -n
            l = math.dist(a, b) / 2.6
            m.quad([(a[0], y0, a[1]), (a[0], y1, a[1]), (b[0], y1, b[1]), (b[0], y0, b[1])], on(TRACK, [(0, .0), (0, .13), (l, .13), (l, 0)]), (.9, .88, .82), n)
    return [(THINGS, 0, m)]


def small():
    log, sign, post, far = Mesh(), Mesh(), Mesh(), Mesh()
    # Pfahl, schräg zum Meer (+x), obenauf eine Tellermine; zwei Stützen
    beam(log, (-1.1, 0, -.3), (1.5, 0, 2.15), .26, .26, PLANK, (.52, .47, .40))
    for s in (-1, 1):
        beam(log, (-.5, s * .75, -.3), (.75, s * .05, 1.35), .17, .17, PLANK, (.46, .42, .36))
    lathe(log, (1.46, 0, 2.22), (1.40, 0, 2.36), [(0, .0), (0, .17), (.7, .15), (1, .05), (1, 0)], 8, STEEL, (.7, .68, .6))
    beam(sign, (0, 0, -.2), (.03, 0, 1.15), .06, .06, PLANK, (.8, .76, .7))
    sign.quad([(.06, -.36, .78), (.06, .36, .82), (.06, .36, 1.16), (.06, -.36, 1.12)], on(PLANK, [(0, .5), (.6, .5), (.6, .24), (0, .24)]), (1.25, 1.18, 1.05), (1, 0, .1))
    sign.quad([(-.02, -.36, .78), (-.02, .36, .82), (-.02, .36, 1.16), (-.02, -.36, 1.12)], on(PLANK, [(0, .5), (.6, .5), (.6, .24), (0, .24)]), (1.0, .95, .85), (-1, 0, .1))
    for y in (-.24, -.12, 0, .12, .24):                      # gepinselte Schrift, aus der Nähe nur Striche
        for z0, z1 in ((.86, .96), (1.0, 1.08)):
            sign.quad([(.064, y - .035, z0), (.064, y + .035, z0), (.064, y + .035, z1), (.064, y - .035, z1)], on(STEEL, [(0, 0), (.1, 0), (.1, .1), (0, .1)]), (.35, .08, .06), (1, 0, .1))
    beam(post, (0, 0, -.3), (.04, .03, 1.3), .12, .12, PLANK, (.66, .62, .55))
    for z in (.55, .95):
        beam(post, (0, 0, z), (6.0, .5, z + .02), .018, .018, STEEL, (.7, .6, .5))
    return {"shlog0": [(THINGS, 0, log)], "shsign0": [(THINGS, 0, sign)], "shpost0": [(THINGS, 0, post)], "steelgate0": gate(True), "steelgate1": gate(False)}


def gate(fine):
    """Stahltor aus Winkeleisen gegen Landungsboote, Schauseite zum Meer (+x), hinten abgestützt."""
    m = Mesh()
    c, d = (.62, .56, .50), (.46, .40, .35)
    for y in (-1.45, -.5, .5, 1.45) if fine else (-1.45, 0, 1.45):
        beam(m, (0, y, -.3), (0, y, 2.35), .11, .11, STEEL, c)
    for z in (.25, .95, 1.65, 2.3) if fine else (.3, 1.3, 2.3):
        beam(m, (.05, -1.5, z), (.05, 1.5, z), .09, .09, STEEL, d if z < 1 else c)
    for y in (-1.45, 1.45):
        beam(m, (0, y, 2.2), (-2.1, y * .9, -.2), .10, .10, STEEL, d)
        if fine:
            beam(m, (0, y, .3), (-1.95, y * .9, .02), .10, .10, STEEL, d)
    if fine:
        beam(m, (.04, -1.45, .3), (.04, 1.45, 2.25), .07, .07, STEEL, d)
        for y in (-1.0, 0, 1.0):                             # obenauf Tellerminen
            lathe(m, (.02, y, 2.34), (.02, y, 2.46), [(0, 0), (0, .17), (.7, .15), (1, .05), (1, 0)], 8, STEEL, (.72, .70, .62))
    return [(THINGS, 0, m)]


def join(name, *more):
    """Hängt Teile an ein fertiges Netz an, ohne es anzufassen."""
    f = A.OUT / f"{name}.msh"
    d = bytearray(f.read_bytes())
    A.save_mesh("fuge", more)
    e = (A.OUT / "fuge.msh").read_bytes()
    (A.OUT / "fuge.msh").unlink()
    d[4:8] = struct.pack("<I", struct.unpack_from("<I", d, 4)[0] + len(more))
    f.write_bytes(bytes(d) + e[8:])


def stack():
    """Zwei Lagen Sandsäcke übereinander und drei Kisten, aus den Vorlagen zusammengesetzt."""
    def read(name):
        d = (A.OUT / f"{name}.msh").read_bytes()
        n, words = struct.unpack_from("<II", d, 16)
        v = np.frombuffer(d, "<f4", n * 6, 24).reshape(-1, 6)
        col = np.frombuffer(d, "u1", n * 24, 24).reshape(-1, 24)[:, 20:]
        w = np.frombuffer(d, "<u2", (words & 0x7fffffff) if words >> 31 else words * 3, 24 + n * 24)
        T = []
        if words >> 31:
            i = 0
            while w[i]:
                q = w[i + 1:i + 1 + w[i]]
                T += [(int(q[k]), int(q[k + 1]), int(q[k + 2])) if k % 2 == 0 else (int(q[k + 1]), int(q[k]), int(q[k + 2])) for k in range(len(q) - 2)]
                i += 1 + w[i]
        else:
            T = [tuple(map(int, t)) for t in w.reshape(-1, 3)]
        return v, col, T
    def compose(name, source, puts):
        v, col, T = read(source)
        m = Mesh()
        for x, y, z, a, s, k in puts:
            o, c, q = len(m.v), math.cos(a), math.sin(a)
            for p, cc in zip(v, col):
                m.v.append((x + (p[0] * c - p[1] * q) * s, y + (p[0] * q + p[1] * c) * s, z + p[2] * s, p[3], p[4], tuple(min(1, float(e) / 255 * k) for e in cc[2::-1]), 1.0))
            m.t += [tuple(i + o for i in t) for t in T]
        A.save_mesh(name, [(THINGS, 0, m)])
    for fine in (True, False):
        A.save_mesh(f"shbags{int(not fine)}", [(THINGS, 0, bags(fine))])
    compose("shcrates0", "ammobox0", [(0, 0, 0, .1, 1.1, .9), (.05, .02, .21, .25, 1.1, 1), (.15, .62, 0, 1.4, 1.1, .95)])
    compose("shcrates1", "ammobox1", [(0, 0, 0, .1, 1.1, .9), (.05, .02, .21, .25, 1.1, 1), (.15, .62, 0, 1.4, 1.1, .95)])


# ---------------------------------------------------------------- Karte


def terrain():
    ax = np.arange(N + 1) * CELL
    X, Y = np.meshgrid(ax, ax)
    f = lambda period, seed, o=4: noise(256, period, seed, o)[:N + 1, :N + 1]
    n1, n2, n3 = f(6, 691), f(16, 692), f(40, 693, 2)
    path = path_distance(X, Y, PATH)
    trench = np.minimum(path_distance(X, Y, TRENCH[:3]), path_distance(X, Y, SIDE[:2]))
    lane = np.minimum(path_distance(X, Y, TRENCH), path_distance(X, Y, SIDE))
    H = np.interp(Y, [0, 60, 90, 104, 114, 121, 135, 170, 204, 212.5, 217.5, 262], [-8, -5, -2.4, -1.2, -.55, 0, .32, 1.1, 2.1, 3.2, 3.4, 3.6])
    beach = smooth(118, 126, Y) * smooth(212, 206, Y)
    H += beach * ((n2 - .5) * .5 + (n1 - .5) * .5)            # flache Priele
    H += smooth(220, 228, Y) * smooth(262, 256, Y) * ((n2 - .5) * 1.1 + (n3 - .5) * .35)
    shift = (n1 - .5) * 16 * smooth(12, 34, np.abs(X - NEST[0])) * smooth(12, 34, np.abs(X - 205)) * smooth(16, 40, np.abs(X - 260))
    bluff = np.interp(Y + shift, [262, 268, 279, 284], [0, .14, .93, 1])
    H = H + (TOP - H) * bluff
    H += smooth(290, 330, Y) * ((n1 - .5) * 1.6 + (n2 - .5) * .7) * smooth(6, 14, lane) + smooth(330, 470, Y) * 1.5
    # Schlucht
    grade = np.interp(Y, [258, 264, 300], [3.6, 4.2, TOP])
    d = path_distance(X, Y, PATH[4:])
    w = smooth(11, 3.2, d) * smooth(254, 262, Y) * smooth(306, 300, Y)
    H = H * (1 - w) + grade * w
    # ebene Plätze: MG-Nester, Geschützbunker, das erbeutete MG
    for (x, y), r in ((NEST, 7), ((205, 287), 6), ((140, 288), 6), ((348, 288), 6), (MG, 9), ((226, 331), 4)):
        w = smooth(r + 5, r, np.hypot(X - x, Y - y))
        H = H * (1 - w) + TOP * w
    w = smooth(6, 2.5, np.maximum(np.maximum(np.abs(X - GUN_AT[0]) - 8, np.abs(Y - 318) - 7), 0))
    H = H * (1 - w) + TOP * w
    pits = np.full_like(H, 99)
    for k, (x, y) in enumerate(CRATER):
        big = k < 3                                          # die Trichter auf dem Weg müssen einen Mann decken
        r = 5.6 if big else 3.6 + 1.4 * ((x * 7 + y * 3) % 5) / 5
        d = np.hypot(X - x, Y - y)
        pits = np.minimum(pits, d / r)
        H += np.where(d < r * 1.6, (-2.0 if big else -1.55) * smooth(1, .3, d / r) + (.55 if big else .30) * np.exp(-((d / r - 1.12) / .22) ** 2), 0)
    d = np.hypot(X - 245, Y - 106)                           # hier geht der Spieler über Bord: eine Bombe hat das tief ausgehoben
    H = np.minimum(H, H * smooth(3, 6, d) - 3.1 * smooth(6, 3, d))
    H = np.where(Y > 122, np.maximum(H, -.95), H)            # vollgelaufene Trichter: man watet, ertrinkt aber nicht
    for x in np.arange(GUN_AT[0] - 40, GUN_AT[0] + 42, 5):   # die Bomber haben die Ebene umgepflügt
        if abs(x - GUN_AT[0]) > 12:
            d = np.hypot(X - x - 6 * math.sin(x), Y - (296 + 7 * math.sin(x * 3)))
            H += -.9 * smooth(3.4, .6, d) * smooth(5, 9, lane)
    near = lane + 0
    w = smooth(3.8, 1.26, trench)                            # der Graben: zwei Gitterlinien breit
    H = np.where(trench < 1.6, np.minimum(H, TOP - 1.7), H)
    ring = (trench >= 1.6) & (trench < 5.2)
    H = np.where(ring, TOP - .05, H)
    w = smooth(2.6, .5, np.abs(Y - 214))                     # die Mauer steht eben
    H = H * (1 - w) + 3.3 * w
    return X, Y, H, path, lane, trench, bluff, pits, n1, n2, n3


def plants(X, Y, H, path, lane, bluff, pits, n1, n2):
    objs, trunks = [], []
    sites = np.full_like(H, 99)
    for x, y, yaw, k in SITES:
        sites = np.minimum(sites, np.hypot(X - x, Y - y) - {8: 9, 6: 3.5}.get(int(k), 0))
    open_ = (lane > 5) & (sites > 3) & (np.hypot(X - MG[0], Y - MG[1]) > 9)

    def put(kind, x, y, s, rot=None):
        objs.append((kind, x, y, hat(H, x, y), rng.uniform(0, 2 * math.pi) if rot is None else rot % (2 * math.pi), s))

    def scatter(count, kind, ok, gap, lo, hi, solid, box):
        placed = tries = 0
        while placed < count and tries < count * 40:
            tries += 1
            x, y = rng.uniform(*box[:2]), rng.uniform(*box[2:])
            if not ok[int(y / CELL + .5), int(x / CELL + .5)] or (solid and any((x - a) ** 2 + (y - b) ** 2 < gap * gap for a, b in trunks)):
                continue
            if solid:
                trunks.append((x, y))
            put(kind, x, y, rng.uniform(lo, hi))
            placed += 1
    # Hecken: eine lange quer über das Feld, zwei an den Seiten; Lücken lassen die Angreifer durch
    def row(a, b, gaps, step=3.3):
        l = math.dist(a, b)
        for t in np.arange(0, l, step):
            x, y = a[0] + (b[0] - a[0]) * t / l + rng.uniform(-.5, .5), a[1] + (b[1] - a[1]) * t / l + rng.uniform(-.5, .5)
            if any(abs(t - g) < 3.2 for g in gaps):
                continue
            put(16, x, y, rng.uniform(.85, 1.15), math.atan2(b[1] - a[1], b[0] - a[0]) + rng.uniform(-.25, .25))
            trunks.append((x, y))
    row((110, 408), (350, 404), (44, 76, 104, 132, 168))
    row((112, 344), (118, 404), (30,))
    row((318, 330), (312, 402), (36,))
    row((60, 330), (110, 344), ())
    row((318, 330), (430, 322), (50,))
    top = bluff > .98
    scatter(90, 15, top & open_ & (Y > 414), 6, .75, 1.15, True, (60, 420, 414, 474))
    scatter(26, 15, top & open_ & (Y > 335) & ((X < 104) | (X > 326)), 7, .7, 1.05, True, (20, 460, 335, 412))
    scatter(26, 17, top & open_ & (Y < 400), 9, .6, 1.1, True, (130, 330, 290, 400))
    scatter(10, 17, open_ & (Y > 226) & (Y < 260) & (path > 5), 9, .5, .8, True, (150, 330, 226, 260))
    dune = (Y > 219) & (Y < 264)
    scatter(560, 19, dune & (path > 1.8), 0, .7, 1.25, False, (150, 330, 219, 264))
    scatter(260, 19, (bluff > .02) & (bluff < .98) & (path > 3), 0, .7, 1.2, False, (170, 330, 262, 290))
    scatter(980, 19, top & (lane > 3.2) & (sites > 1.5) & (pits > 1) & (Y < 404), 0, .55, 1.0, False, (150, 310, 288, 402))
    scatter(40, 3, (Y > 205) & (Y < 213), 1.5, .16, .42, False, (150, 330, 205, 212))
    return objs


RATE = 11025


def sounds():
    """Gewehre, MG, Rampe, Jagdbomber und die Schleifen für Brandung, Bootsmotor und ferne Schlacht."""
    r = np.random.default_rng(66)
    T = lambda s: np.arange(int(RATE * s)) / RATE

    def load(name):
        return np.frombuffer((A.OUT / f"{name}.wav").read_bytes()[44:], "<i2").astype(float) / 32768

    def band(a, lo, hi):
        f = np.fft.rfftfreq(len(a), 1 / RATE)
        return np.fft.irfft(np.fft.rfft(a) / (1 + (lo / np.maximum(f, 1)) ** 4) / (1 + (f / hi) ** 4), len(a))

    def save(name, a, goal, fade=.04):
        """Gleiche Lautheit für alle, oben weich begrenzt, wie in make_assets.py."""
        w = band(a, 200, 5000)
        k = min(int(.12 * RATE), len(a))
        a = a * 10 ** (goal / 20) / np.sqrt(np.convolve(w * w, np.ones(k) / k, "valid").max())
        hot = np.abs(a) > .6
        a = np.where(hot, np.sign(a) * (.6 + .36 * np.tanh((np.abs(a) - .6) / .36)), a)
        n = int(fade * RATE)
        if n:
            a[-n:] *= np.linspace(1, 0, n)
        d = np.rint(np.clip(a, -1, 1) * 32700).astype("<i2").tobytes()
        (A.OUT / f"{name}.wav").write_bytes(b"RIFF" + struct.pack("<I", 36 + len(d)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, RATE, RATE * 2, 2, 16) + b"data" + struct.pack("<I", len(d)) + d)

    white = lambda t: r.standard_normal(len(t))
    ring = lambda t, at, f, l, w: np.where(t > at, np.sin(2 * np.pi * f * (t - at)) * np.exp(-np.maximum(t - at, 0) * l) * w, 0)

    def bang(length, crack, body, tail, low=70, roll=5):
        """Knall: Riss der Kugel, Schlag der Ladung, Hall vom Hang."""
        t = T(length)
        a = white(t) * np.exp(-t * crack) * 1.5 + band(white(t), low, 420) * body * np.exp(-t * 15) + band(white(t), 300, 1900) * tail * np.exp(-t * roll)
        a += np.sin(2 * np.pi * np.cumsum(low + 170 * np.exp(-t * 55)) / RATE) * 1.3 * np.exp(-t * 22)
        late = t > .11
        a[late] += .35 * band(a, 60, 1300)[:late.sum()]
        return np.tanh(a * 1.1)
    save("garandshot", bang(.75, 46, 5.5, .9), -9.5)
    save("karshot", bang(.95, 60, 4.4, 1.1, 85, 4), -10.5)
    save("tommyshot", bang(.30, 60, 5.0, .4, 80, 12), -11.5)
    t = T(.62)                                               # der leere Rahmen springt heraus
    save("ping", ring(t, 0, 2930, 9, 1) + ring(t, 0, 4180, 14, .6) + ring(t, 0, 1510, 24, .5) + band(white(t), 1500, 5000) * np.exp(-t * 120) * 1.2 + ring(t, .33, 3350, 40, .25), -17)
    n = int(RATE * .62)                                      # MG 42: zwanzig Schuss je Sekunde, ein Reißen
    a = np.zeros(n)
    one = bang(.16, 75, 3.4, .5, 90, 20)
    for k in range(10):
        at = int((k * .050 + r.uniform(0, .003)) * RATE)
        m = min(len(one), n - at)
        a[at:at + m] += one[:m] * r.uniform(.8, 1)
    a += .3 * np.roll(band(a, 60, 1200), int(.13 * RATE))
    save("mgburst", np.tanh(a), -10)
    t = T(1.5)                                               # Kette rasselt, die Rampe schlägt auf, Wasser rauscht
    links = sum(ring(t, .04 * k + r.uniform(0, .015), r.uniform(1300, 3600), 60, .5) for k in range(16)) * (t < .72)
    slam = np.where(t > .66, 1, 0) * (band(white(t), 40, 330) * 9 * np.exp(-np.maximum(t - .66, 0) * 9) + ring(t, .66, 143, 8, 1.6) + ring(t, .66, 391, 14, .7))
    save("rampfall", links + slam + np.where(t > .78, band(white(t), 700, 4000) * np.exp(-np.maximum(t - .78, 0) * 5) * .8, 0), -9)
    t = T(4.4)                                               # Doppelsternmotor: kommt, dröhnt vorbei, wird tiefer
    near = np.exp(-((t - 2.0) / .85) ** 2)
    f0 = 96 * (1 + .10 * np.tanh((2.0 - t) * 2.2))
    ph = 2 * np.pi * np.cumsum(f0) / RATE
    save("plane", (sum(np.sin(ph * k + k) / k ** .7 for k in (1, 1.5, 2, 3, 4, 5, 7)) + band(white(t), 200, 1800) * 1.4) * (.06 + near), -9, .5)

    def close(a, x=.25):
        """Schleife schließen: das Ende in den Anfang überblenden."""
        x = int(x * RATE)
        w = np.sqrt(np.linspace(0, 1, x))
        q = a[:-x].copy()
        q[:x] = q[:x] * w + a[-x:] * w[::-1]
        return q
    t = T(5.4)                                               # unter Wasser: alles dumpf, der eigene Puls, Blasen, ferne Einschläge
    deep = band(white(t), 30, 170) * 3.2 * (.7 + .3 * np.sin(t * 2.1)) + band(white(t), 500, 900) * .10
    for at in np.arange(.35, 5.2, .74):                      # Herzschlag
        for off, w in ((0, 1.0), (.21, .7)):
            q = t - at - off
            deep += np.where(q > 0, np.sin(2 * np.pi * (48 + 30 * np.exp(-np.maximum(q, 0) * 30)) * q) * np.exp(-np.maximum(q, 0) * 15) * 2.1 * w, 0)
    for k in range(34):                                      # Blasen steigen: kurze Töne, die nach oben ziehen
        at, f0 = r.uniform(0, 1) ** 1.6 * 4.6, r.uniform(260, 760)
        q = np.maximum(t - at, 0)
        deep += np.where(t > at, np.sin(2 * np.pi * (f0 * q + f0 * 2.6 * q * q)) * np.exp(-q * 26) * r.uniform(.3, .9), 0)
    for at in (1.7, 3.3, 4.4):
        q = np.maximum(t - at, 0)
        deep += np.where(t > at, band(white(t), 35, 140) * 9 * np.exp(-q * 6), 0)
    save("beneath", np.tanh(deep * .8), -12, .5)
    t = T(3.6)                                               # Ohrensausen nach dem Einschlag
    save("ringing", (np.sin(2 * np.pi * 3130 * t) + .6 * np.sin(2 * np.pi * 3171 * t) + .25 * np.sin(2 * np.pi * 1890 * t)) * np.exp(-t * .9) * np.minimum(t * 8, 1), -20, .8)
    t = T(6.0)                                               # Brandung und Wind
    swell = .45 + .55 * np.sin(np.pi * (t / 2.87 % 1)) ** 2
    save("brandung", close(band(white(t), 250, 2600) * swell + band(white(t), 60, 300) * 1.2 + band(white(t), 1500, 4500) * .35 * swell ** 3), -17, 0)
    t = T(2.25)                                              # Diesel unter den Bodenplatten, Wasser am Rumpf
    ph = 2 * np.pi * 26 * t
    knock = sum(np.sin(ph * k + k * k) / k ** .55 for k in range(1, 16)) * (.8 + .2 * np.sin(ph / 2))
    save("diesel", close(band(knock, 40, 700) + band(white(t), 300, 2200) * .55), -15, 0)

    def scatter(n, parts):
        out = np.zeros(n)
        for name, count, loud, lo, hi, dull in parts:
            a = load(name)
            for k in range(count):
                q = np.interp(np.arange(0, len(a) - 1, r.uniform(lo, hi)), np.arange(len(a)), a)
                q = band(np.concatenate([q, np.zeros(400)]), 60, dull) * loud * r.uniform(.5, 1)
                np.add.at(out, (int((k + r.uniform(0, 1)) * n / count) + np.arange(len(q))) % n, q)
        return out + .35 * np.roll(out, RATE // 6) + .2 * np.roll(out, RATE // 3)
    save("din6", scatter(int(RATE * 5.8), (("mgburst", 13, .8, .75, 1.0, 1500), ("garandshot", 22, .55, .7, 1.05, 1700), ("karshot", 14, .5, .7, 1.05, 1500), ("cannonshot", 4, 1.1, .7, .9, 600), ("shout", 7, .4, .75, 1.1, 1500), ("agony2", 3, .35, .8, 1.1, 1400))), -15, 0)


def main():
    A.SHEETS = {k: np.asarray(Image.open(A.PREVIEW / f"{n}.png").convert("RGBA")) for k, n in ((A.BARK, "bark"), (A.ROCK, "rock"))}
    sheet6()
    A.SHEETS[THINGS] = np.asarray(Image.open(A.PREVIEW / "things6.png").convert("RGBA"))
    uniforms()
    models = nature()
    for name, parts in {"seawall0": seawall(True), "seawall1": seawall(False), "wire0": wire(), "revet0": revet(True), "revet1": revet(False), "casemate0": casemate(0), "casemate1": casemate(1), "casemate2": casemate(2),
                        "fieldgun0": fieldgun(True), "fieldgun1": fieldgun(False), "craft0": craft(True), "craft1": craft(False), "craft2": craft(False, True), "bowramp0": ramp(), **small()}.items():
        A.save_mesh(name, parts)
    join("sherman0", *treads(False))
    join("sherman1", *treads(True))
    stack()
    A.texture("crowd6", Image.open(A.ART / ("crowd6.png" if (A.ART / "crowd6.png").exists() else "crowd5.png")).convert("RGBA"), 1, vq=True)
    n = 512                                                  # Küstenwiese
    a, b = (np.asarray(tone(art(q), c, 1.0)).astype(float) / 255 for q, c in (("floor", (.36, .38, .22)), ("litter", (.40, .37, .26))))
    k = smooth(.50, .70, noise(n, 5, 705, 5))[..., None] * .6
    A.texture("downs", rgb(a * (1 - k) + b * k), 0, vq=True)

    sand = np.asarray(tone(art("sand"), (.80, .78, .75), 1.0)).astype(float) / 255
    y, x = np.mgrid[0:512, 0:512] / 512
    ripple = .5 + .5 * np.sin(2 * math.pi * (y * 14 + .55 * (noise(512, 4, 711, 4) - .5) * 4))       # Rippel vom ablaufenden Wasser
    A.texture("strand", rgb(np.asarray(rgb(sand).resize((512, 512), Image.LANCZOS)).astype(float) / 255 * (.90 + .14 * ripple)[..., None]), 0, vq=True)
    sounds()

    X, Y, H, path, lane, trench, bluff, pits, n1, n2, n3 = terrain()
    objs = plants(X, Y, H, path, lane, bluff, pits, n1, n2)
    sun, up = A.light(np.maximum(H, 0), objs)
    keep = {"oak": models["shoak"], "maple": models["shhedge"], "birch": models["shsnag"], "corn": models["shweed"], "boulder": models["shweed"]}
    cast = A.shadow_map(objs, keep, H, "shadow6", None)
    amb, key = np.array([.78, .80, .84]), np.array([.30, .28, .23])        # bedeckter Himmel: viel Streulicht
    lit = np.clip((amb * (.46 + .54 * up)[..., None] + key * sun[..., None]) * (1 + (n2 - .5)[..., None] * .22), 0, 1.2)
    burnt = smooth(1.55, .7, pits)
    ditch = smooth(4, 1.5, trench)
    grass = smooth(217, 222, Y + (n2 - .5) * 6) * (1 - .92 * burnt) * (1 - ditch) * smooth(.8, 2.2, np.minimum(path, lane) + (n3 - .5) * 1.4)
    grass *= 1 - .7 * smooth(12, 5, np.hypot(X - MG[0], Y - MG[1]) + (n2 - .5) * 6)
    grass *= 1 - smooth(4, 0, np.maximum(np.abs(X - GUN_AT[0]) - 8, np.abs(Y - 318) - 7))
    rock = smooth(.84, .66, up) * (Y > 255) * (1 - ditch) * smooth(5, 9, path)
    grass = np.maximum(grass, rock)
    hue = n1[..., None]
    top = lit * (np.array([1.04, 1.02, .86]) * (1 - hue) + np.array([.90, 1.0, .80]) * hue)
    top = top * (1 - rock[..., None]) + lit * np.array([.98, .84, .62]) * rock[..., None]     # Lehm und Kreide im Hang
    wet = smooth(152, 122, Y + (n1 - .5) * 26)[..., None]
    sand = np.array([.86, .77, .60]) * (1 - wet) + np.array([.52, .47, .38]) * wet
    shingle = (smooth(203, 207, Y) * smooth(220, 215, Y))[..., None]
    sand = sand * (1 - shingle) + np.array([.68, .65, .58]) * shingle
    dirt = np.array([.50, .41, .29])
    land = smooth(216, 226, Y)[..., None]
    earth = lit * (sand * (1 - land) + dirt * land)
    earth *= 1 - .45 * burnt[..., None]
    earth *= 1 - .25 * ditch[..., None]
    A.write_map("shore", H, np.clip(earth, 0, 1), np.clip(top, 0, 1), grass, rock, cast, objs,
                lambda kind, j, i: float(np.clip(.80 + .28 * n1[j, i], 0, 1)))
    im = Image.fromarray((np.clip(top * grass[..., None] * np.array([.5, .55, .3]) + earth * (1 - grass[..., None]), 0, 1) * np.where(H < 0, .45, 1)[..., None] * 230).astype("u1")).resize((960, 960), Image.BILINEAR)
    d = ImageDraw.Draw(im)
    for kind, x, y, _, _, s in objs:
        r = {15: 6, 16: 3, 17: 1, 19: .3}.get(kind, .5) * s
        d.ellipse([x * 2 - r * 2, y * 2 - r * 2, x * 2 + r * 2, y * 2 + r * 2], fill={15: (40, 70, 24), 16: (54, 84, 34), 17: (50, 40, 34)}.get(kind, (130, 140, 80)))
    for x, y, yaw, kind in SITES:
        a, b = {0: (.8, .8), 1: (1, .2), 2: (3.1, 1.3), 3: (.95, .36), 4: (2.5, .4), 5: (2.5, .6), 6: (3.5, 2.2), 7: (2.5, .15), 8: (7, 8), 10: (4, .3), 11: (5.4, 1.6)}.get(int(kind), (.5, .5))
        c, s = math.cos(yaw), math.sin(yaw)
        d.polygon([((x + u * a * c - v * b * s) * 2, (y + u * a * s + v * b * c) * 2) for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1))], outline=(240, 240, 245))
    d.line([(x * 2, y * 2) for x, y in PATH], fill=(255, 255, 255))
    d.line([(x * 2, y * 2) for x, y in TRENCH], fill=(255, 220, 90))
    im.transpose(Image.FLIP_TOP_BOTTOM).save(A.PREVIEW / "strandplan.png")


if __name__ == "__main__":
    main()
