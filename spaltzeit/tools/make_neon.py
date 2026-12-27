#!/usr/bin/env python3
"""Karte, Häuser und Reklame von Kapitel 8: Neonregen.

    python3 tools/make_neon.py romdisk

Straßen und Dinge stehen in src/neon.h. Alles, was keine Straße ist, wird in
Häuserblöcke zerlegt; Wände entstehen nur, wo man sie sehen kann. Das Licht der
Reklame liegt als Farbe in Wänden und Boden.

Schreibt neon.bin (Gelände), neon.dat (Aufbau wie city.dat, siehe make_city.py;
hier sind die Farben der Punkte fertig und das Alpha ist frei), signs.dat und die
Texturen asphalt, paving, front, flats, office, neon und things8.

signs.dat: "SPN1", Zahl; je Tafel 64 Byte: Mitte (3), halbe Breite als Vektor (2),
halbe Höhe, Normale (2), Bildausschnitt (4), Farbe, Merkmale, zwei frei.
Merkmale: 1 flackert, 2 Schirm, 4 von beiden Seiten, 8 dreht sich zur Kamera, 16 Warnlicht
"""
import math
import re
import struct
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

import make_assets as A
import make_city as C
from make_assets import art, noise, rgb, smooth

A.PREVIEW = A.OUT.parent / "preview"
N, CELL, SIZE = 192, 1.5, 288.0
A.N, A.CELL = N, CELL
rng = np.random.default_rng(2187)
text = re.sub(r"//.*", "", (Path(__file__).resolve().parents[1] / "src" / "neon.h").read_text())
KINDS = {k: n for n, k in enumerate(re.search(r"enum Kind[^{]*\{([^}]*)\}", text)[1].replace(" ", "").split(",")[:-1])}
number = lambda v: float(KINDS[v]) if v in KINDS else float(v.replace("ROOF", "98").rstrip("f")) if "+" not in v else sum(number(q.strip()) for q in v.split("+"))


def rows(name):
    body = re.search(rf"\b{name}\[\] = \{{(.*?)\}};", text, re.S)[1]
    return [[number(v.strip()) for v in r.split(",") if v.strip()] for r in re.findall(r"\{([^{}]+)\}", body)]


STREETS, SITES, NODES, LINKS, TALKS, FLIGHT = (rows(n) for n in ("STREETS", "SITES", "NODES", "LINKS", "TALKS", "FLIGHT"))
SOIL, ROOF = 2.0, 98.0
TOWER = (138.0, 240.0, 183.0, 276.0)
OFFICE, FLATS, FRONT = 14, 17, 18                            # Nummern in MESH_MAT: Büroturm, Wohnturm, Ladenblatt
PINK, CYAN, AMBER, VIOLET, GREEN, RED, WHITE, BLUE = (1, .22, .58), (.20, .82, 1), (1, .60, .20), (.62, .34, 1), (.34, 1, .52), (1, .18, .14), (.86, .92, 1), (.28, .46, 1)
COLORS = [PINK, CYAN, AMBER, VIOLET, GREEN, RED, BLUE]
WEIGHT = np.array([.24, .24, .16, .13, .07, .10, .06])


# ---------------------------------------------------------------- Texturen

def grain(n, seed, lo=.85, hi=1.15):
    return lo + (hi - lo) * noise(n, 8, seed, 5)


def glow_lines(im, r, gain=1.0):
    a = np.asarray(im).astype(float)
    b = np.asarray(im.filter(ImageFilter.GaussianBlur(r))).astype(float)
    return Image.fromarray(np.clip(a + b * gain, 0, 255).astype("u1"))


def ground_textures():
    n = 512
    n1, n2, n3 = noise(n, 60, 801, 3), noise(n, 5, 802, 4), noise(n, 3, 803, 3)
    crack = np.clip(1 - np.abs(noise(n, 6, 804, 5) - .5) * 60, 0, 1) * smooth(.45, .6, n3)
    a = (.50 + .34 * (n1 - .5) + .30 * (n2 - .5)) * (1 - .45 * crack)
    wet = smooth(.52, .62, n3)                               # Pfützen: glatt und dunkel
    a = a * (1 - .35 * wet)
    A.texture("asphalt", rgb(np.dstack([a * .94, a * .98, a * 1.06])), 0, vq=True)
    y, x = np.mgrid[0:n, 0:n]
    q = n // 8                                               # Platten von einem halben Meter, versetzt
    row = y // q
    xs = (x + (row % 2) * q // 2) % n
    joint = (y % q < 3) | (xs % q < 3)
    tone = np.random.default_rng(805).uniform(.82, 1.12, (8, 8))[row, xs // q]
    a = (.56 + .22 * (n1 - .5) + .2 * (n2 - .5)) * tone * np.where(joint, .45, 1)
    A.texture("paving", rgb(np.dstack([a * .97, a * .98, a * 1.05])), 0, vq=True)


def windows(name, n, floors, across, seed, wall, lit, rib):
    """Kachelbare Fassade: dunkle Wand, darin Fenster, manche hell."""
    r = np.random.default_rng(seed)
    g = grain(n, seed + 1, .7, 1.3)
    a = np.array(wall) * g[..., None]
    streak = noise(n, 40, seed + 2, 2)[0][None, :, None]     # Regen zieht Streifen
    a = a * (.72 + .5 * streak)
    fh, fw = n / floors, n / across
    glass = np.zeros((n, n, 3))
    for j in range(floors):
        y0 = int(j * fh)
        a[y0:y0 + max(2, int(fh * .10))] *= 1.55              # Geschossband fängt Licht
        a[y0 + max(2, int(fh * .10)):y0 + max(4, int(fh * .16))] *= .45
        run = 0
        for i in range(across):
            x0, x1 = int(i * fw + fw * rib), int((i + 1) * fw - fw * rib)
            t, b = int(y0 + fh * .26), int(y0 + fh * .84)
            if run <= 0 and r.random() < lit:
                run = r.integers(1, 4)
                tint = [(1, .74, .42), (1, .86, .62), (.62, .84, 1), (.95, .97, 1), (1, .42, .62), (.45, 1, .88)][r.choice(6, p=[.34, .22, .16, .14, .08, .06])]
                power = r.uniform(.55, 1.0)
            if run > 0:
                run -= 1
                yy = np.linspace(0, 1, b - t)[:, None]
                xx = np.linspace(0, 1, x1 - x0)[None]
                k = power * (1.0 - .45 * yy) * (1 - .25 * np.abs(2 * xx - 1))
                if r.random() < .45:                          # Jalousie
                    k = k * np.where((np.arange(b - t) // 2 % 2)[:, None], .55, 1)
                if r.random() < .3:                           # jemand steht am Fenster
                    c, w = r.uniform(.3, .7), .12
                    k = np.where((np.abs(xx - c) < w + .06 * smooth(.42, .55, yy)) & (yy > .43) | ((xx - c) ** 2 * 1.0 + (yy - .32) ** 2 * 1.6 < .011), k * .12, k)
                a[t:b, x0:x1] = k[..., None] * np.array(tint)
                glass[t:b, x0:x1] = a[t:b, x0:x1]
            else:
                a[t:b, x0:x1] = np.array((.035, .045, .07)) + .06 * np.linspace(1, 0, b - t)[:, None, None] * r.uniform(.3, 1.2)
            a[t - 2:t, x0:x1] *= .5
        if rib > .2:                                          # Pfeiler zwischen den Achsen
            for i in range(across):
                x = int(i * fw)
                a[y0:int(y0 + fh), x:x + 3] = a[y0:int(y0 + fh), x:x + 3] * .4 + np.array(wall) * .9
    halo = np.asarray(rgb(glass).filter(ImageFilter.GaussianBlur(n / 64))).astype(float) / 255
    A.texture(name, rgb(a + halo * .45), 0, vq=True)


# Blatt „front“, 1024: zwei umlaufende Bänder für das Erdgeschoss, darunter Felder
SHOPS, CLOSED = (0, 256), (256, 512)
CELLS = {"plain": (0, 512, 256, 256), "roof": (256, 512, 256, 256), "metal": (512, 512, 128, 128), "stripe": (640, 512, 128, 128), "white": (768, 512, 64, 64), "black": (832, 512, 64, 64), "lit": (896, 512, 128, 128),
         "bin": (512, 640, 128, 128), "hazard": (640, 640, 128, 128), "goods": (768, 640, 256, 128), "door": (0, 768, 128, 256), "pipes": (128, 768, 256, 256), "wall": (384, 768, 256, 256), "noren": (640, 768, 256, 128), "wood": (896, 768, 128, 128), "menu": (640, 896, 256, 128), "tile": (896, 896, 128, 128)}


def cell(name, u, t):
    x, y, w, h = CELLS[name]
    return (x + 2 + min(max(u, 0), 1) * (w - 4)) / 1024, (y + 2 + min(max(t, 0), 1) * (h - 4)) / 1024


def front():
    n = 1024
    r = np.random.default_rng(811)
    im = Image.new("RGB", (n, n), (20, 21, 26))
    d = ImageDraw.Draw(im)
    grey = np.asarray(art("plaster").convert("L").resize((n, n))).astype(float) / 255
    grey = grey / grey.mean()
    base = np.array((.15, .16, .19)) * (.55 * grey + .45 * grain(n, 812, .6, 1.4))[..., None]
    im.paste(rgb(base), (0, 0))
    font = lambda s: ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", s)
    # Läden: Fenster mit Ware, Türen, Schilderkästen darüber
    x = 0
    warm = [(255, 190, 110), (150, 220, 255), (255, 120, 170), (240, 240, 255), (255, 214, 150), (130, 255, 200)]
    while x < n:
        w = min(int(r.integers(120, 210)), n - x) if n - x > 330 else n - x
        c = warm[r.integers(len(warm))]
        d.rectangle([x, 0, x + 7, 255], fill=(34, 36, 42)); d.rectangle([x + 8, 26, x + w - 1, 62], fill=tuple(int(q * .20) for q in c))
        for k in range(6):                                   # Leuchtkasten mit unleserlicher Schrift
            a0 = x + 18 + k * (w - 36) // 6
            d.rectangle([a0, 34 + int(r.integers(0, 5)), a0 + (w - 36) // 6 - int(r.integers(4, 14)), 54 - int(r.integers(0, 5))], fill=c)
        door = x + w - 58
        for xa, xb, top in ((x + 14, door - 8, 78), (door, x + w - 10, 78)):
            for yy in range(top, 236):
                k = .30 + .70 * (1 - (yy - top) / 158) ** 1.3
                d.line([xa, yy, xb, yy], fill=tuple(int(q * k) for q in c))
            d.rectangle([xa, top, xb, 236], outline=(16, 17, 20), width=4)
        for sy in (128, 172, 214):                           # Regale voller Ware
            d.rectangle([x + 18, sy, door - 12, sy + 3], fill=(26, 22, 22))
            a0 = x + 20
            while a0 < door - 24:
                q, hh = int(r.integers(5, 15)), int(r.integers(9, 32))
                col = tuple(int(v) for v in np.array(warm[r.integers(len(warm))]) * r.uniform(.12, .75))
                d.rectangle([a0, sy - hh, a0 + q, sy - 1], fill=col)
                a0 += q + int(r.integers(2, 7))
        if r.random() < .7:                                  # Silhouette hinter der Scheibe
            cx = int(r.integers(x + 34, door - 24))
            d.ellipse([cx - 9, 112, cx + 9, 134], fill=(12, 11, 14)); d.rounded_rectangle([cx - 18, 134, cx + 18, 238], 9, fill=(12, 11, 14))
        d.line([(door + x + w - 10) // 2, 82, (door + x + w - 10) // 2, 236], fill=(16, 17, 20), width=4)
        d.rectangle([x, 237, x + w, 255], fill=(26, 27, 32))
        x += w
    # geschlossen: Rollläden, bemalt, dazwischen Rohre und Kästen
    x = 0
    while x < n:
        w = min(int(r.integers(130, 220)), n - x) if n - x > 340 else n - x
        tone = r.uniform(.10, .20)
        for yy in range(330, 500):
            k = tone * (1.35 if yy % 9 < 3 else .8 if yy % 9 > 6 else 1.05)
            d.line([x + 14, yy, x + w - 26, yy], fill=tuple(int(255 * k * q) for q in (.95, 1, 1.08)))
        for _ in range(2):                                   # Schmierereien: runde Züge, hell gerändert
            col = np.array(COLORS[r.integers(7)]) * r.uniform(.35, .6)
            q, cx = np.linspace(0, 6.28 * r.uniform(1.2, 2.2), 60), r.uniform(x + 50, max(x + w - 60, x + 51))
            q = [(float(cx - 34 + k * 1.2 + 15 * math.sin(v * 1.7)), float(420 + 26 * math.sin(v * r.uniform(2.38, 2.42)) + 10 * math.cos(v * .9))) for k, v in enumerate(q)]
            d.line(q, fill=tuple(int(255 * v) for v in col * .45), width=15, joint="curve")
            d.line(q, fill=tuple(int(255 * v) for v in np.clip(col * 1.3, 0, 1)), width=8, joint="curve")
        d.rectangle([x + 10, 318, x + w - 22, 330], fill=(48, 50, 56))
        d.rectangle([x + w - 20, 256, x + w - 13, 511], fill=(54, 52, 56)); d.rectangle([x + w - 10, 256, x + w - 6, 511], fill=(36, 34, 40))
        d.rectangle([x + w - 24, 400, x + w - 4, 436], fill=(44, 48, 50), outline=(18, 18, 20))
        if r.random() < .6:
            d.rounded_rectangle([x + w // 2 - 16, 282, x + w // 2 + 16, 304], 5, fill=(230, 214, 180))
        x += w
    paste = lambda name, a: im.paste(rgb(a).resize(CELLS[name][2:]), CELLS[name][:2])
    paste("plain", np.array((.20, .21, .25)) * (grey[:256, :256] * grain(256, 813, .7, 1.3))[..., None])
    a = np.array((.12, .125, .15)) * grain(256, 814, .5, 1.5)[..., None]
    a[:10], a[-10:], a[:, :10], a[:, -10:] = .26, .26, .26, .26
    paste("roof", a)
    m = np.array((.24, .25, .28)) * grain(128, 815, .7, 1.3)[..., None]
    m[::16] *= .5
    paste("metal", m)
    y, xx = np.mgrid[0:128, 0:128]
    paste("stripe", np.where(((xx // 16) % 2 == 0)[..., None], (.62, .10, .12), (.72, .70, .66)) * (.75 + .35 * (y / 128))[..., None])
    paste("white", np.full((64, 64, 3), .8) * grain(64, 816, .7, 1.1)[..., None])
    paste("black", np.full((64, 64, 3), .02))
    paste("lit", np.clip(1.1 - .35 * np.abs(2 * y / 127 - 1), 0, 1)[..., None] * np.array((1, .95, .9)))
    m = np.array((.11, .19, .17)) * grain(128, 817, .5, 1.5)[..., None]
    m[:14] = (.05, .06, .06)
    m[:, ::21] *= .5
    paste("bin", m)
    paste("hazard", np.where((((xx + y) // 18) % 2 == 0)[..., None], (.70, .46, .06), (.05, .05, .05)) * grain(128, 818, .6, 1.2)[..., None])
    g = np.zeros((128, 256, 3)) + .06
    for j in range(4):
        for i in range(12):
            c = np.array(warm[r.integers(6)]) / 255 * r.uniform(.4, 1)
            yy, x2 = np.mgrid[0:32, 0:21]
            g[j * 32:j * 32 + 32, i * 21:i * 21 + 21] = np.where((((yy - 17) / 13) ** 2 + ((x2 - 10) / 9) ** 2 < 1)[..., None], c * (1.1 - yy / 40)[..., None], .04)
    paste("goods", g)
    m = np.array((.17, .19, .22)) * grain(128, 819, .7, 1.3)[..., None]
    door = Image.fromarray((np.clip(m, 0, 1) * 255).astype("u1")).resize((128, 256))
    q = ImageDraw.Draw(door)
    q.rectangle([10, 16, 117, 255], outline=(12, 12, 14), width=6); q.rectangle([40, 40, 88, 90], fill=(120, 190, 210)); q.rectangle([98, 130, 106, 160], fill=(200, 60, 40))
    im.paste(door, CELLS["door"][:2])
    m = np.array((.13, .14, .165)) * (grey[300:556, 300:556] * grain(256, 820, .6, 1.4))[..., None]
    for k in range(9):
        w0, x0 = int(r.integers(6, 20)), int(r.integers(0, 236))
        s = np.sin(np.linspace(0, np.pi, w0))[None, :, None]
        m[:, x0:x0 + w0] = np.array((.26, .22, .21) if k % 3 else (.17, .24, .26)) * s * grain(256, 830 + k, .7, 1.3)[:, :1, None]
        for yy in range(int(r.integers(20, 60)), 256, 74):
            m[yy:yy + 7, max(x0 - 3, 0):x0 + w0 + 3] *= 1.5
    paste("pipes", m)
    # Nudelbar: rote Tücher, Holz, Speisetafel, Kacheln
    y, xx = np.mgrid[0:128, 0:256]
    a = np.array((.62, .07, .06)) * (.8 + .25 * np.sin(xx / 9.) * (y / 128))[..., None] * grain(256, 840, .85, 1.15)[:128, :, None]
    a[:, ::64] = a[:, 1::64] = 0
    cloth = Image.fromarray((np.clip(a, 0, 1) * 255).astype("u1"))
    script = Image.open(A.ART / "noren.png")                 # Schriftzeichen als Maske, oben Tuch, unten Tafel
    cloth.paste((236, 226, 208), (0, 0), script.crop((0, 0, 256, 128)))
    im.paste(cloth, CELLS["noren"][:2])
    y, xx = np.mgrid[0:128, 0:128]
    a = np.array((.46, .25, .13)) * (.75 + .25 * np.sin(y * .5 + 3 * np.sin(xx / 21.)))[..., None] * grain(128, 841, .7, 1.3)[..., None]
    a[::32] *= .35
    paste("wood", a)
    a = np.where(((xx % 8 < 1) | (y % 8 < 1))[..., None], .25, (.74, .70, .60)) * grain(128, 842, .75, 1.15)[..., None]
    paste("tile", a)
    board = Image.new("RGB", (256, 128), (34, 24, 18))
    dc = ImageDraw.Draw(board)
    for k in range(6):
        dc.rectangle((k * 42 + 5, 8, k * 42 + 39, 120), fill=(240, 214, 150))
    board.paste((60, 20, 16), (0, 0), script.crop((0, 128, 256, 256)))
    im.paste(board, CELLS["menu"][:2])
    paste("wall", np.array((.17, .16, .18)) * (grey[500:756, 100:356] * grain(256, 821, .5, 1.5))[..., None])
    A.texture("front", im, 0, vq=True)


# Blatt „neon“: oben 18 senkrechte Schriften, dann Namen, Schirme, Röhren
GLYPH = lambda k: (k % 8 * 128, k // 8 * 128, 128, 128)
NAMES = ["NUDELN", "HOTEL", "VESTA", "BAR 24", "TEMPO", "KREDIT", "ORAKEL", "KLINIK", "ZEIT", "RAUSCH", "LICHT", "HAUT"]
NAME = lambda k: (k % 4 * 256, 384 + k // 4 * 85, 256, 85)
SCREEN = lambda k: (k * 256, 640, 256, 256)
TUBE, ARROW, LANTERN, DOT, RING = (0, 896, 256, 64), (0, 960, 128, 64), (256, 896, 128, 128), (384, 896, 128, 128), (512, 896, 128, 128)


def neon_sheet():
    n = 1024
    im = Image.new("L", (n, n), 0)
    src = Image.open(A.ART / "neon.png").convert("L")
    for k in range(18):
        im.paste(src.crop((k % 6 * 128, k // 6 * 128, k % 6 * 128 + 128, k // 6 * 128 + 128)), GLYPH(k)[:2])
    d = ImageDraw.Draw(im)
    for k, t in enumerate(NAMES):
        x, y, w, h = NAME(k)
        q = Image.new("L", (w, h), 0)
        e = ImageDraw.Draw(q)
        size = 60
        while e.textlength(t, font=(f := ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", size))) > w - 26:
            size -= 2
        e.text((w / 2, h / 2), t, 40, font=f, anchor="mm", stroke_width=3, stroke_fill=255)
        if k % 3 == 1:
            e.rounded_rectangle([5, 5, w - 6, h - 6], 14, outline=230, width=4)
        im.paste(glow_lines(q, 6, 1.0), (x, y))
    r = np.random.default_rng(840)
    yy, xx = np.mgrid[0:256, 0:256] / 255 * 2 - 1
    rad, ang = np.hypot(xx, yy), np.arctan2(yy, xx)
    lines = .74 + .26 * np.sin(yy * 128 * np.pi * .5)
    # Schirm 0: VESTAs Zeichen, ein Auge in einer Flamme. 1: Gesicht. 2: Warenkurve. 3: Warnung
    eye = smooth(.16, .10, rad) + smooth(.03, .0, np.abs(rad - .30)) + smooth(.022, .0, np.abs(np.abs(yy) - .56 * np.clip(1 - (xx / .9) ** 2, 0, 1))) * (np.abs(xx) < .9) + .5 * (smooth(.02, 0, np.abs(rad - .42)) * (np.sin(ang * 24) > 0))
    s0 = np.clip(eye + .10 + .12 * smooth(1.2, .2, rad), 0, 1) * lines
    fx, fy = xx / .62, (yy + .05) / .82                      # ein Frauengesicht aus wenigen Formen
    skin = smooth(1.02, .92, np.hypot(fx, fy * (1 + .22 * np.clip(fy, 0, 1)))) * (.62 + .25 * (1 - np.abs(fx)) - .2 * np.clip(fx, 0, 1))
    hair = (smooth(1.3, 1.1, np.hypot(fx, (yy + .15) / .86)) * (np.hypot(fx, (yy - .10) / .80) > .93)) * (.18 + .12 * np.sin(xx * 60 + yy * 6))
    face = skin
    for q in (-1, 1):
        ex, ey = (xx - q * .245) / .13, (yy + .10) / .052
        face = face * (1 - .92 * smooth(1.15, .8, np.hypot(ex, ey))) + .8 * smooth(.95, .7, np.hypot(ex, ey)) * (np.hypot(ex * 1.0, ey * .4) > .42)
        face = face * (1 - .7 * smooth(.02, .008, np.abs(yy + .235 + .10 * (xx - q * .245) * q)) * (np.abs(xx - q * .245) < .17))
    face = face * (1 - .75 * smooth(1.1, .8, np.hypot(xx / .19, (yy - .42) / .055))) * (1 - .35 * smooth(.09, .02, np.hypot(xx / 1.4, yy - .20)))
    s1 = np.clip(face + hair + .07, 0, 1) * lines
    q = Image.new("L", (256, 256), 14)
    e = ImageDraw.Draw(q)
    p = [(k * 16, int(170 - 70 * noise(64, 5, 841, 3)[0, k] * 1.6 - k * 3)) for k in range(17)]
    e.polygon(p + [(256, 220), (0, 220)], fill=80); e.line(p, fill=255, width=6)
    f = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 42)
    e.text((14, 10), "VESTA", 255, font=f); e.text((14, 226), "SORGT FÜR DICH", 210, font=f.font_variant(size=23))
    s2 = np.asarray(glow_lines(q, 5, .8)) / 255 * lines
    q = Image.new("L", (256, 256), 20)
    e = ImageDraw.Draw(q)
    e.polygon([(128, 26), (232, 206), (24, 206)], outline=255, width=14); e.rectangle([119, 86, 137, 150], fill=255); e.ellipse([117, 162, 139, 184], fill=255)
    e.text((128, 232), "RUHE BEWAHREN", 255, font=f.font_variant(size=25), anchor="mm")
    s3 = np.asarray(glow_lines(q, 6, .8)) / 255 * lines
    for k, s in enumerate((s0, s1, s2, s3)):
        s = s * smooth(1.0, .95, np.maximum(np.abs(xx), np.abs(yy)))
        im.paste(Image.fromarray((np.clip(s, 0, 1) * 255).astype("u1")), SCREEN(k)[:2])
    y = np.abs(np.linspace(-1, 1, 64))[:, None]
    x = np.linspace(0, 1, 256)[None]
    t = (np.clip(1.15 - y * 4.2, 0, 1) + .5 * np.exp(-(y * 3) ** 2)) * smooth(0, .03, x) * smooth(1, .97, x)
    im.paste(Image.fromarray((np.clip(t, 0, 1) * 255).astype("u1")), TUBE[:2])
    q = Image.new("L", (128, 64), 0)
    ImageDraw.Draw(q).line([(10, 32), (112, 32), (86, 12), (112, 32), (86, 52)], fill=255, width=7)
    im.paste(glow_lines(q, 5), ARROW[:2])
    yy, xx = np.mgrid[0:128, 0:128] / 127 * 2 - 1
    ball = np.sqrt(np.clip(1 - (xx / .62) ** 2 - (yy / .52) ** 2, 0, 1))
    s = ball * (.8 + .2 * np.cos(np.arcsin(np.clip(xx / .62, -1, 1)) * 14)) + .30 * np.exp(-(xx ** 2 + yy ** 2) * 3.2) * smooth(1, .8, np.hypot(xx, yy))
    s = np.where((np.abs(np.abs(yy) - .53) < .05) & (np.abs(xx) < .24), .5, s)
    im.paste(Image.fromarray((np.clip(s, 0, 1) * 255).astype("u1")), LANTERN[:2])
    rad = np.hypot(xx, yy)
    im.paste(Image.fromarray((np.clip(np.exp(-rad ** 2 * 9) * 1.3 * smooth(1, .8, rad), 0, 1) * 255).astype("u1")), DOT[:2])
    im.paste(Image.fromarray((np.clip(smooth(.10, .0, np.abs(rad - .78)) + .25 * smooth(.3, 0, np.abs(rad - .78)), 0, 1) * 255 * (rad < .99)).astype("u1")), RING[:2])
    A.texture("neon", im.convert("RGB"), 0, vq=True)


def things():
    im = Image.new("RGB", (1024, 1024), (40, 42, 48))
    for name, (x, y, n) in A.SHEET8.items():
        im.paste(art(name).convert("RGB").resize((n, n), Image.LANCZOS), (x, y))
    A.texture("things8", im, 0, vq=True)
    for name, gain in (("servant", 1.0), ("strider", 1.0), ("guard", 1.0), ("mira", 1.0), ("clerk", 1.0), ("drifter", 1.0)):
        a = np.asarray(art(name).convert("RGB")).astype(float) / 255
        if name == "guard":                                  # Türkis wäre Spielzeug: graublauer Stahl
            g = a.mean(2, keepdims=True)
            hue = smooth(.06, .20, np.minimum(a[..., 1], a[..., 2]) - a[..., 0])[..., None]
            a = a * (1 - hue) + g * np.array((.62, .70, .82)) * hue
        A.texture(name, rgb(a * gain).resize((512, 512), Image.LANCZOS), 0, vq=True)


# --------------------------------------------------------------- Stadtplan

free = np.full((N, N), -1)                                   # Art der Straße je Zelle, -1 Haus
for x0, y0, x1, y1, kind in STREETS:
    free[round(y0 / CELL):round(y1 / CELL), round(x0 / CELL):round(x1 / CELL)] = int(kind)
owner = np.full((N, N), -1)
top = np.zeros((N, N))                                       # Traufhöhe je Zelle über dem Boden
HOUSES = []                                                  # i0, j0, i1, j1, Höhe, Fassade
CEIL = np.full((N, N), 400.0)                                # so hoch darf man bauen, sonst fliegt der Wagen hinein
gx, gy = np.meshgrid((np.arange(N) + .5) * CELL, (np.arange(N) + .5) * CELL)


def curve(s):
    k = min(int(s), len(FLIGHT) - 2)
    t = s - k
    p = [np.array(FLIGHT[min(max(k + d, 0), len(FLIGHT) - 1)]) for d in (-1, 0, 1, 2)]
    return .5 * (2 * p[1] + (p[2] - p[0]) * t + (2 * p[0] - 5 * p[1] + 4 * p[2] - p[3]) * t * t + (3 * p[1] - p[0] - 3 * p[2] + p[3]) * t ** 3)


for s in np.linspace(0, len(FLIGHT) - 1, 420):
    p = curve(s)
    CEIL = np.where(np.hypot(gx - p[0], gy - p[1]) < 11, np.minimum(CEIL, p[2] - 7), CEIL)


def near_street(i0, j0, i1, j1):
    q = free[max(j0 - 1, 0):j1 + 1, max(i0 - 1, 0):i1 + 1]
    return set(q[q >= 0])


def lots():
    q = [round(v / CELL) for v in TOWER]
    take(q[0], q[1], q[2], q[3], ROOF - SOIL, OFFICE)
    for j in range(N):
        for i in range(N):
            if free[j, i] >= 0 or owner[j, i] >= 0:
                continue
            w, h = int(rng.integers(8, 15)), int(rng.integers(8, 15))
            i1 = i
            while i1 < N and i1 - i < w and free[j, i1] < 0 and owner[j, i1] < 0:
                i1 += 1
            j1 = j + 1
            while j1 < N and j1 - j < h and (free[j1, i:i1] < 0).all() and (owner[j1, i:i1] < 0).all():
                j1 += 1
            if N - j1 < 4:
                j1 = N if (free[j1:, i:i1] < 0).all() and (owner[j1:, i:i1] < 0).all() else j1
            by = near_street(i, j, i1, j1)
            z = rng.choice([15, 18, 21, 24, 27]) if by & {1} and not by & {0} else rng.choice([24, 30, 36, 45, 54, 63]) if 0 in by else rng.choice([18, 27, 36, 48, 60, 75], p=[.2, .22, .2, .16, .12, .10])
            if min(i1 - i, j1 - j) < 5:
                z = min(z, 27)
            z = min(z, max(9, 3 * math.floor((CEIL[j:j1, i:i1].min() - SOIL) / 3)))
            take(i, j, i1, j1, float(z), OFFICE if z > 33 and rng.random() < .62 else FLATS)


def take(i0, j0, i1, j1, z, tex):
    owner[j0:j1, i0:i1] = len(HOUSES)
    top[j0:j1, i0:i1] = z
    HOUSES.append((i0, j0, i1, j1, z, tex))


# ------------------------------------------------------------------ Licht

LIGHTS = []                                                  # Ort, Normale (0 = rundum), Farbe, Stärke
SIGNS = []


def light(p, n, c, power):
    LIGHTS.append((*p, *n, *c, power))


def shine(p, n):
    """Farbe an Punkten p mit Normalen n: Himmel voller Reklame plus nahe Tafeln."""
    out = np.zeros((len(p), 3))
    L = np.array(LIGHTS)
    for a in range(0, len(p), 400):
        q, m = p[a:a + 400], n[a:a + 400]
        lo, hi = q.min(0) - 24, q.max(0) + 24
        near = L[((L[:, :3] > lo) & (L[:, :3] < hi)).all(1)]
        if not len(near):
            continue
        d = near[None, :, :3] - q[:, None]
        r2 = (d ** 2).sum(-1)
        r = np.sqrt(r2) + .3
        face = np.clip((d * m[:, None]).sum(-1) / r * .75 + .25, 0, 1)
        out_ = np.clip(-(d * near[None, :, 3:6]).sum(-1) / r * .8 + .35, 0, 1)
        k = near[None, :, 9] * face * out_ / (1 + r2 * .11) * np.clip(1 - r2 / 520, 0, 1)
        out[a:a + 400] = (k[..., None] * near[None, :, 6:9]).sum(1)
    return out


def sign(c, half, hz, n, box, color, flags=0, power=1.0, both=False):
    x, y, w, h = box
    col = [int(min(1, q * .82 + .18) * 255) for q in color]
    SIGNS.append(struct.pack("<12fIIff", *c, *half, hz, *n, (x + 1) / 1024, (y + 1) / 1024, (x + w - 1) / 1024, (y + h - 1) / 1024, 255 << 24 | col[0] << 16 | col[1] << 8 | col[2], flags | (4 if both else 0), 0, 0))
    if power:
        light((c[0] + n[0] * .4, c[1] + n[1] * .4, c[2]), (0, 0, 0) if both else (*n, 0), color, power)


pick = lambda: COLORS[rng.choice(7, p=WEIGHT)]


def signs_on(o, d, length, out, z, kind):
    """Reklame an einer Wand ab o in Richtung d; kind: Art der Straße davor."""
    o, d, out = np.array(o), np.array(d), np.array(out)
    s = rng.uniform(1, 3)
    while s < length - 1.2:
        what = rng.random()
        c = pick()
        p = o + d * s
        if what < (.55 if kind == 1 else .42):               # Fahne quer zur Wand, von beiden Seiten lesbar
            h = rng.uniform(.8, 1.25) if kind == 1 else rng.uniform(1.2, 2.5)
            zc = SOIL + rng.uniform(3.6, 6.5 if kind == 1 else 11) + h
            if zc + h < SOIL + z - .5:
                w = h * .5
                q = p + out * (w + .25)
                sign((q[0], q[1], zc), (out[0] * w, out[1] * w), h, (d[0], d[1]), GLYPH(rng.integers(18)), c, int(rng.random() < .12), .9 * h, True)
            s += rng.uniform(2.6, 5) if kind == 1 else rng.uniform(3.5, 7)
        elif what < .80:                                     # Name über dem Laden
            w = rng.uniform(1.4, 2.2) if kind == 1 else rng.uniform(1.8, 3.4)
            if s + w > length - .4 or s - w < .4:
                s += 1.5
                continue
            q = p + out * .14
            sign((q[0], q[1], SOIL + rng.uniform(3.9, 5.2)), (-d[0] * w * turn(d, out), -d[1] * w * turn(d, out)), w / 3, tuple(out), NAME(rng.integers(12)), c, int(rng.random() < .15), 1.0 * w)
            s += w + rng.uniform(1.5, 4)
        elif what < .92:                                     # Röhre den Sims entlang
            w = min(rng.uniform(3, 7), (length - 1) / 2, length - s)
            m = o + d * min(max(s, w + .3), length - w - .3) + out * .12
            sign((m[0], m[1], SOIL + rng.choice([4.4, 7.4, 10.4])), (d[0] * w, d[1] * w), .22, tuple(out), TUBE, c, 0, .35 * w)
            s += w * .6 + 2
        else:                                                # Schirm
            w = rng.uniform(1.2, 1.7) if kind == 1 else rng.uniform(2.6, 5.4)
            if w * 2 + 1 > length or z < 6 + w * 2 + 3:
                s += 1.5
                continue
            m = o + d * min(max(s, w + .5), length - w - .5) + out * .2
            zc = SOIL + (4.8 if kind == 1 else rng.uniform(7.5, max(7.6, min(z - w * 2 - 3, 22)))) + w
            sign((m[0], m[1], zc), (-d[0] * w * turn(d, out), -d[1] * w * turn(d, out)), w, tuple(out), SCREEN(rng.integers(3)), c if rng.random() < .6 else CYAN, 2, 1.5 * w)
            s += w + rng.uniform(3, 7)


turn = lambda d, out: 1 if d[0] * out[1] - d[1] * out[0] > 0 else -1     # damit Schrift von vorn lesbar ist


# ----------------------------------------------------------------- Wände

def runs(k):
    """Freie Wandstücke eines Hauses: Anfang, Richtung, Länge, Normale, ab welcher Höhe, Straße davor."""
    i0, j0, i1, j1, z, _ = HOUSES[k]
    sides = (([(i, j0) for i in range(i0, i1)], (0, -1), (1, 0), (i0, j0)), ([(i1 - 1, j) for j in range(j0, j1)], (1, 0), (0, 1), (i1, j0)),
             ([(i, j1 - 1) for i in range(i1 - 1, i0 - 1, -1)], (0, 1), (-1, 0), (i1, j1)), ([(i0, j) for j in range(j1 - 1, j0 - 1, -1)], (-1, 0), (0, -1), (i0, j1)))
    for cells, out, d, start in sides:
        state = []
        for i, j in cells:
            a, b = i + out[0], j + out[1]
            if not (0 <= a < N and 0 <= b < N):
                state.append((z, -1))
            elif free[b, a] >= 0:
                state.append((0.0, int(free[b, a])))
            else:
                state.append((min(top[b, a], z), -1))
        at = 0
        while at < len(state):
            to = at
            while to < len(state) and state[to] == state[at]:
                to += 1
            low, kind = state[at]
            if low < z - .1:
                yield ((start[0] + d[0] * at) * CELL, (start[1] + d[1] * at) * CELL), d, (to - at) * CELL, out, low, kind
            at = to


def wall(b, o, d, l, out, z0, z1, tex, seed, step, rise):
    """Fassadenstück mit Kacheltextur, 18 m je Kachel."""
    nu, nv = max(1, round(l / step)), max(1, round((z1 - z0) / rise))
    b.grid(tex, (*o, SOIL + z0), (d[0] * l, d[1] * l, 0), (0, 0, z1 - z0), nu, nv, lambda s, t: (seed + s * l / 18, -(z0 + (z1 - z0) * t) / 18), (*out, 0), lambda s, t: .80)


def shopfront(b, o, d, l, out, band, seed, step):
    y0, y1 = band
    b.grid(FRONT, (*o, SOIL), (d[0] * l, d[1] * l, 0), (0, 0, 4.5), max(1, round(l / step)), 1, lambda s, t: (seed + s * l / 18, (y1 - 2 - t * (y1 - y0 - 4)) / 1024), (*out, 0), lambda s, t: .92)


def build(k):
    lot = C.Lot()
    i0, j0, i1, j1, z, tex = HOUSES[k]
    x0, y0, x1, y1 = i0 * CELL, j0 * CELL, i1 * CELL, j1 * CELL
    seed = rng.integers(0, 12) / 12
    street = False
    for o, d, l, out, low, kind in runs(k):
        z0 = low
        if kind >= 0:
            street = True
            band = SHOPS if rng.random() < (.62 if kind == 1 else .75) else CLOSED
            u = rng.random()
            shopfront(lot.near, o, d, l, out, band, u, 3)
            shopfront(lot.far, o, d, l, out, band, u, 9)
            z0 = 4.5
            sill(lot.near, o, d, l, out, 4.5)
            details(lot.near, o, d, l, out, z, kind)
        if z - z0 > .1:
            m = min(z, 16.5)
            if kind >= 0 and m > z0:                          # wo die Reklame hinleuchtet, feiner geteilt
                wall(lot.near, o, d, l, out, z0, m, tex, seed, 4.5, 4)
                wall(lot.far, o, d, l, out, z0, m, tex, seed, 12, 12)
                z0 = m
            if z - z0 > .1:
                wall(lot.near, o, d, l, out, z0, z, tex, seed, 30, 60)
                wall(lot.far, o, d, l, out, z0, z, tex, seed, 30, 60)
    for b in (lot.near, lot.far):
        b.quad(FRONT, [(x0, y0, SOIL + z), (x1, y0, SOIL + z), (x1, y1, SOIL + z), (x0, y1, SOIL + z)], [cell("roof", *q) for q in ((0, 1), (1, 1), (1, 0), (0, 0))], (0, 0, 1), .8)
    if k:                                                    # Aufbauten auf dem Dach
        for _ in range(int(rng.integers(0, 3))):
            w, l, h = rng.uniform(1, 2.6), rng.uniform(1, 2.6), rng.uniform(1.2, 3.4)
            x, y = rng.uniform(x0 + 2.8, max(x1 - 2.8, x0 + 2.9)), rng.uniform(y0 + 2.8, max(y1 - 2.8, y0 + 2.9))
            for b in (lot.near, lot.far):
                b.box(FRONT, (x, y, SOIL + z + h / 2), (w, 0, 0), (0, l, 0), (0, 0, h / 2), lambda s, t: cell("pipes", s * .6, t), "xXyYZ", .8)
        if z > 40:
            sign((x0 + 1.2, y0 + 1.2, SOIL + z + 1.2), (.7, 0), .7, (0, 1), DOT, RED, 8 | 16, 0)
    lot.covers.append(((x0 + x1) / 2, (y0 + y1) / 2, 1, 0, (x1 - x0) / 2, (y1 - y0) / 2, SOIL + z))
    C.LOTS.append(lot)
    C.block((x0 + x1) / 2, (y0 + y1) / 2, 0, (x1 - x0) / 2, (y1 - y0) / 2, z, SOIL + z)


def sill(b, o, d, l, out, z):
    """Vordach über den Läden, darunter hell."""
    o, d, out = np.array([*o, SOIL + z]), np.array([*d, 0.]), np.array([*out, 0.])
    w = 1.1
    b.quad(FRONT, [o, o + d * l, o + d * l + out * w, o + out * w], [cell("metal", *q) for q in ((0, 0), (1, 0), (1, 1), (0, 1))], (0, 0, 1), .7)
    b.quad(FRONT, [o + out * w + (0, 0, -.22), o + d * l + out * w + (0, 0, -.22), o + d * l + out * w, o + out * w], [cell("metal", *q) for q in ((0, .3), (1, .3), (1, 0), (0, 0))], out, .9)


def details(b, o, d, l, out, z, kind):
    """Klimakästen, Rohre, Balkone: Kästen vor der Wand."""
    o, d, out = np.array([*o, SOIL]), np.array([*d, 0.]), np.array([*out, 0.])
    up = np.array([0, 0, 1.])
    for _ in range(int(l / (5 if kind == 1 else 9))):
        s = rng.uniform(1, l - 1)
        what = rng.random()
        if what < .55:
            h = rng.choice([5.6, 8.6, 11.6])
            if h < z - 1:
                b.box(FRONT, o + d * s + out * .3 + up * h, d * .55, out * .3, up * .36, lambda u, t: cell("metal", u, t), "xXyYZz", .85)
        elif what < .8 and z > 9:
            h = rng.choice([5.0, 8.0, 11.0])
            if h < z - 2 and 1.6 < s < l - 1.6:              # Balkon mit Wäsche und Gerümpel
                b.box(FRONT, o + d * s + out * .55 + up * (h + .5), d * 1.4, out * .55, up * .5, lambda u, t: cell("bin", u, .2 + t * .8), "xXyYz", .8)
        else:
            h = min(z, 13)
            b.box(FRONT, o + d * s + out * .12 + up * (h / 2 + 2.3), d * .12, out * .12, up * (h / 2 - 2.3), lambda u, t: cell("pipes", .1 + u * .06, t), "xXy", .8)


def furniture():
    """Was fest auf der Straße steht: Laternen, Stände, Container, Sperren, Streifen auf der Fahrbahn."""
    up = np.array([0, 0, 1.])
    for x, y, yaw, kind in SITES:
        kind = int(kind)
        z = SOIL if y < 240 else ROOF
        c, s = math.cos(yaw), math.sin(yaw)
        f, r = np.array([c, s, 0.]), np.array([-s, c, 0.])
        o = np.array([x, y, z])
        lot = C.Lot()
        any_ = lambda name, a=0., b_=1., t0=0., t1=1.: (lambda u, t: cell(name, a + (b_ - a) * u, t0 + (t1 - t0) * t))
        both = lambda *a: [b.box(FRONT, *a) for b in (lot.near, lot.far)]
        if kind == KINDS["LAMP"]:
            both(o + up * 3.1, f * .09, r * .09, up * 3.1, any_("metal", .2, .4), "xXyY", .8)
            both(o + f * 1.0 + up * 6.2, f * 1.1, r * .10, up * .07, any_("metal"), "xXyYZ", .8)
            lot.near.box(FRONT, o + f * 1.5 + up * 6.1, f * .5, r * .12, up * .05, any_("lit"), "xXyYz", 3.0)
            C.block(x, y, yaw, .14, .14, 6)
            p = o + f * 1.5 + up * 6.0
            sign(tuple(p), (.9, 0), .9, (0, 1), DOT, (.75, .88, 1), 8, 0)
            light(tuple(p), (0, 0, -1), (.72, .86, 1), 2.6)
        elif kind == KINDS["STALL"]:                         # Theke nach -y, Dach, Rückwand voller Ware
            both(o + r * -.55 + up * .5, f * 1.2, r * .3, up * .5, any_("bin"), "xXyYZ", .9)
            both(o + r * .5 + up * 1.15, f * 1.2, r * .12, up * 1.15, any_("goods"), "xXyY", 1.2)
            for b in (lot.near, lot.far):
                a = [o + f * u * 1.4 + r * v + up * h for u, v, h in ((-1, -1.2, 2.15), (1, -1.2, 2.15), (1, .7, 2.6), (-1, .7, 2.6))]
                b.quad(FRONT, a, [cell("stripe", *q) for q in ((0, 1), (1, 1), (1, 0), (0, 0))], None, 1.0, True)
            C.block(x, y, yaw, 1.3, .75, 2.3)
            col = AMBER if rng.random() < .6 else PINK
            p = o - r * 1.22 + up * 2.55
            sign(tuple(p), tuple(f[:2] * 1.05), .35, tuple(-r[:2]), NAME(int(rng.choice([0, 3, 10]))), col, 0, 1.2)
            light(tuple(o - r * .3 + up * 1.9), (0, 0, 0), (1, .72, .42), 1.6)
        elif kind == KINDS["NOODLES"]:                       # offene Bar, Theke nach -y; davor sitzen Mira und der Spieler
            both(o + r * -2.35 + up * .5, f * 3.2, r * .28, up * .5, any_("wood"), "xXyY", 1.5)
            both(o + r * -2.40 + up * 1.04, f * 3.3, r * .42, up * .05, any_("wood", 0, 1, 0, .4), "xXyYZ", 2.0)
            both(o + r * 2.55 + up * 1.6, f * 3.2, r * .15, up * 1.6, any_("tile"), "xXyY", 1.5)
            for q in (-1, 1):
                both(o + f * 3.2 * q + r * .9 + up * 1.6, f * .1, r * 1.7, up * 1.6, any_("tile"), "xXyY", 1.3)
                both(o + f * 3.2 * q + r * -2.6 + up * 1.6, f * .09, r * .09, up * 1.6, any_("wood", .1, .3), "xXyY", 1.4)
            both(o + r * -.2 + up * 3.28, f * 3.7, r * 3.1, up * .09, any_("metal"), "xXyYZz", 1.0)
            both(o + r * -3.32 + up * 3.4, f * 3.7, r * .06, up * .3, any_("wood"), "xXyYZ", 1.3)
            for b in (lot.near, lot.far):
                for q in range(2):                           # Tücher vor der Theke, von beiden Seiten zu sehen
                    for side in (1, -1):
                        a = [o + f * (-3.1 + 3.12 * q + 3.05 * u) + r * (-2.95 - .02 * side) + up * h for u, h in ((0, 2.42), (1, 2.42), (1, 3.18), (0, 3.18))]
                        t = [cell("noren", *w) for w in ((0, 1), (1, 1), (1, 0), (0, 0))]
                        b.quad(FRONT, a if side > 0 else [a[k] for k in (1, 0, 3, 2)], t if side > 0 else [t[k] for k in (1, 0, 3, 2)], None, 1.5)
                a = [o + f * u * 2.3 + r * 2.38 + up * h for u, h in ((-1, 2.05), (1, 2.05), (1, 2.95), (-1, 2.95))]
                b.quad(FRONT, a, [cell("menu", *w) for w in ((0, 1), (1, 1), (1, 0), (0, 0))], None, 2.2)
                a = [o + f * u * 2.3 + r * 2.38 + up * h for u, h in ((-1, 1.05), (1, 1.05), (1, 1.95), (-1, 1.95))]
                b.quad(FRONT, a, [cell("goods", *w) for w in ((0, 1), (1, 1), (1, 0), (0, 0))], None, 2.0)
            for q in (-2.4, -.2, 2.0):                       # Hocker
                lot.near.box(FRONT, o + f * q + r * -3.15 + up * .66, f * .2, r * .2, up * .05, any_("noren", .05, .2, .85, 1), "xXyYZ", 1.4)
                lot.near.box(FRONT, o + f * q + r * -3.15 + up * .31, f * .04, r * .04, up * .31, any_("metal"), "xXyY", 1.2)
            for q, a, e, h, name, k in ((1.0, .24, .24, .36, "metal", 1.7), (1.7, .20, .20, .50, "metal", 1.5), (-1.25, .06, .12, .09, "noren", 1.6), (-2.1, .06, .12, .09, "white", 1.7), (.25, .045, .045, .26, "bin", 2.2), (-.6, .06, .12, .09, "noren", 1.6)):
                ring = lambda rad, z: [o + f * (q + rad * math.cos(j * math.pi / 4)) + r * (-2.35 + rad * math.sin(j * math.pi / 4)) + up * (1.09 + z) for j in range(9)]
                low, top = ring(a, 0), ring(e, h)            # Töpfe, Flasche; Schalen werden nach oben weiter
                for j in range(8):
                    lot.near.quad(FRONT, [low[j], low[j + 1], top[j + 1], top[j]], [cell(name, *w) for w in ((j / 8, .95), (j / 8 + .1, .95), (j / 8 + .1, .7), (j / 8, .7))], None, k * (1 - .3 * abs(j - 4) / 4))
                    lot.near.quad(FRONT, [top[j], top[j + 1], o + f * q + r * -2.35 + up * (1.09 + h * .8), o + f * q + r * -2.35 + up * (1.09 + h * .8)], [cell("wood" if h < .1 else "black", *w) for w in ((0, .2), (.2, .2), (.1, .3), (.1, .3))], None, 1.2)
            C.block(x, y - 2.4, yaw, 3.3, .42, 1.1)
            C.block(x, y + 2.55, yaw, 3.3, .2, 3.2)
            for q in (-1, 1):
                C.block(x + 3.2 * q, y + .3, yaw, .12, 2.4, 3.2)
            sign((x, y - 3.42, z + 4.15), (2.6, 0), .55, (0, -1), NAME(0), RED, 0, 1.6)
            for q in (-3.4, 3.4):
                sign((x + q, y - 3.3, z + 2.75), (.30, 0), .36, (0, -1), LANTERN, AMBER, 8, .8)
            light((x - 1.6, y - .6, z + 2.7), (0, 0, 0), (1, .74, .42), 3.2)
            light((x + 1.6, y - .6, z + 2.7), (0, 0, 0), (1, .74, .42), 3.2)
        elif kind == KINDS["DUMPSTER"]:
            both(o + up * .6, f * .95, r * .55, up * .6, any_("bin"), "xXyYZ", .8)
            C.block(x, y, yaw, .95, .55, 1.2)
        elif kind == KINDS["BARRIER"]:                       # Betonsperre, oben schmal, mit Warnstreifen
            for b in (lot.near, lot.far):
                for q in (1, -1):
                    a = [o + f * u * 1.55 + r * q * v + up * h for u, v, h in ((-q, .42, 0), (q, .42, 0), (q, .16, 1.05), (-q, .16, 1.05))]
                    b.quad(FRONT, a, [cell("hazard", *w) for w in ((0, 1), (1, 1), (1, .3), (0, .3))], None, .8)
                b.box(FRONT, o + up * .54, f * 1.55, r * .16, up * .52, any_("plain", 0, 1, 0, .4), "xXZ", .8)
            C.block(x, y, yaw, 1.6, .40, 1.05)
        else:
            dims = {"COUPE": (2.3, .95, 1.2), "ATRA": (2.5, .85, 1.4), "VENDING": (.6, .6, 2.0), "AIRCON": (.66, .36, 1.0)}
            name = list(KINDS)[kind]
            if name == "GATEWAY":                            # zwei Pfeiler, dazwischen geht man durch
                for q in (-1, 1):
                    C.block(x + r[0] * 3.35 * q, y + r[1] * 3.35 * q, yaw, .4, .4, 5)
                light((x, y, z + 3.8), (0, 0, 0), RED, 2.2)
            else:
                C.block(x, y, yaw, *dims[name])
            if name == "VENDING":
                light((x + math.sin(yaw) * -.0, y, z + 1.2), (0, 0, 0), CYAN, 1.3)
            continue
        C.LOTS.append(lot)
    # Zebrastreifen und Mittellinie, je Stück ein kleiner Bau
    def paint(x0, y0, x1, y1, shade=.55):
        q = [(x0, y0, SOIL + .03), (x1, y0, SOIL + .03), (x1, y1, SOIL + .03), (x0, y1, SOIL + .03)]
        for b in (lot.near, lot.far):
            b.quad(FRONT, q, [cell("white", *w) for w in ((0, 1), (1, 1), (1, 0), (0, 0))], (0, 0, 1), shade)
    for y0 in range(40, 236, 28):
        lot = C.Lot()
        for y in range(y0, y0 + 28, 7):
            if not any(a - 3 < y < b + 3 for a, b in ((108, 123), (171, 183), (138, 146))):
                paint(160.35, y, 160.65, y + 3)
        if lot.near.part:
            C.LOTS.append(lot)
    for y in (104.5, 124, 167.5, 184.5):
        lot = C.Lot()
        for x in np.arange(150.5, 171, 1.8):
            paint(x, y, x + .9, y + 2.6)
        C.LOTS.append(lot)
    for x0 in range(30, 260, 28):
        lot = C.Lot()
        for x in range(x0, x0 + 28, 7):
            if not 145 < x < 176:
                paint(x, 115.35, x + 3, 115.65)
        if lot.near.part:
            C.LOTS.append(lot)
    # Brüstung und Aufbau auf dem Dach des Turms
    x0, y0, x1, y1 = TOWER
    lot = C.Lot()
    for x, y, a, b_ in (((x0 + x1) / 2, y0 + .3, (x1 - x0) / 2, .3), ((x0 + x1) / 2, y1 - .3, (x1 - x0) / 2, .3), (x0 + .3, (y0 + y1) / 2, .3, (y1 - y0) / 2), (x1 - .3, (y0 + y1) / 2, .3, (y1 - y0) / 2)):
        for b in (lot.near, lot.far):
            b.box(FRONT, (x, y, ROOF + .5), (a, 0, 0), (0, b_, 0), (0, 0, .5), lambda u, t: cell("plain", u, t * .3), "xXyYZ", .8)
        C.block(x, y, 0, a, b_, 1.0)
    for x, y, w, l, h in ((160.5, 271.6, 5, 2.6, 5.2), (144.5, 263.6, 1.2, 1.2, 3.2), (176.5, 263.6, 1.2, 1.2, 3.2)):
        for b in (lot.near, lot.far):
            b.box(FRONT, (x, y, ROOF + h / 2), (w, 0, 0), (0, l, 0), (0, 0, h / 2), lambda u, t: cell("pipes", u, t), "xXyYZ", .9)
        C.block(x, y, 0, w, l, h)
    C.LOTS.append(lot)
    light((160.5, 256, ROOF + 6), (0, 0, 0), RED, 9)
    for x in (142, 179):
        for y in (243, 272):
            light((x, y, ROOF + 2), (0, 0, 0), VIOLET, 4)
    C.DECKS.append((160.5, 258, 1, 0, 22.5, 18, ROOF, ROOF))


def lanterns():
    """Lampions an Leinen quer über die Gassen."""
    for a, b, y0, y1, step in ((45, 97, 66, 75, 5.2), (100, 124, 67, 86, 6)):
        for x in np.arange(a, b, step):
            for k in range(1, 5):
                t = k / 5
                z = SOIL + 5.6 - 1.1 * 4 * t * (1 - t)
                c = AMBER if rng.random() < .3 else RED
                sign((x + math.sin(k * 5) * .1, y0 + (y1 - y0) * t, z), (.42, 0), .42, (0, 1), LANTERN, (1, .42, .16) if c == RED else c, 8, .55)
    for y in np.arange(45, 65, 5):
        for k in (1, 2, 3):
            sign((54 + 7.5 * k / 4, y, SOIL + 5.0 - .6 * (k == 2)), (.38, 0), .38, (0, 1), LANTERN, (1, .42, .16), 8, .5)


# ------------------------------------------------------------- Zusammenbau

def bake(b):
    """Netz wie in make_city.py, aber mit fertigen Farben."""
    blob = struct.pack("<I", len(b.part))
    verts = 0
    for tex, (v, f) in sorted(b.part.items()):
        p, n = np.array([q[0] for q in v], float), np.array([q[2] for q in v], float)
        k = np.array([q[3] for q in v])[:, None]
        wash = shine(p + n * .1, n)
        # Die Fenster leuchten selbst: eigenes Licht hoch, dazu der Schein der Reklame
        self_ = np.array((.86, .88, .96)) if tex != FRONT else np.array((.62, .62, .68))
        high = np.clip((p[:, 2:3] - 60) / 60, 0, 1)
        c = np.clip(k * (self_ * (1 - .18 * high) + wash * (.85 if tex != FRONT else 1.15)), 0, 1)
        rec = np.zeros(len(v), dtype=[("p", "<f4", 3), ("t", "<f4", 2), ("c", "<u4")])
        rec["p"], rec["t"] = p, np.array([q[1] for q in v])
        q = np.rint(c * 255).astype("u4")
        rec["c"] = q[:, 0] << 16 | q[:, 1] << 8 | q[:, 2]
        blob += struct.pack("<III", tex, len(v), len(f)) + rec.tobytes()
        first = 0
        for normal, d, strips in f:
            w = [q for s_ in strips for q in (len(s_), *s_)] + [0]
            w += [0] * (len(w) % 2)
            own = {q for s_ in strips for q in s_}
            assert own == set(range(first, first + len(own)))
            first += len(own)
            blob += struct.pack("<ffffHH", *normal, d, len(w), len(own)) + np.array(w, "<u2").tobytes()
        verts += len(v)
        assert len(v) < 5000
    return blob, verts


def sounds():
    """Waffen, Maschinen, Regen und das Gemurmel der Straße. Alles errechnet."""
    r = np.random.default_rng(88)
    RATE = 11025
    T = lambda s: np.arange(int(RATE * s)) / RATE
    white = lambda t: r.standard_normal(len(t))
    fall = lambda t, at, l: np.where(t > at, np.exp(-np.maximum(t - at, 0) * l), 0)

    def band(a, lo, hi):
        f = np.fft.rfftfreq(len(a), 1 / RATE)
        return np.fft.irfft(np.fft.rfft(a) / (1 + (lo / np.maximum(f, 1)) ** 4) / (1 + (f / hi) ** 4), len(a))

    def sweep(t, f0, f1, l):
        return np.sin(2 * np.pi * np.cumsum(f1 + (f0 - f1) * np.exp(-t * l)) / RATE)

    def save(name, a, goal, fade=.04):
        """Gleiche Lautheit für alle, oben weich begrenzt, wie in make_shore.py."""
        w = band(a, 120, 5000)
        k = min(int(.12 * RATE), len(a))
        a = a * 10 ** (goal / 20) / np.sqrt(np.convolve(w * w, np.ones(k) / k, "valid").max())
        hot = np.abs(a) > .6
        a = np.where(hot, np.sign(a) * (.6 + .36 * np.tanh((np.abs(a) - .6) / .36)), a)
        if fade:
            n = int(fade * RATE)
            a[-n:] *= np.linspace(1, 0, n)
        d = np.rint(np.clip(a, -1, 1) * 32700).astype("<i2").tobytes()
        (A.OUT / f"{name}.wav").write_bytes(b"RIFF" + struct.pack("<I", 36 + len(d)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, RATE, RATE * 2, 2, 16) + b"data" + struct.pack("<I", len(d)) + d)

    def loop(a, x=.3):
        """Ende in den Anfang überblenden, damit die Schleife keine Naht hat."""
        x = int(x * RATE)
        q, w = a[:-x].copy(), np.sqrt(np.linspace(0, 1, x))
        q[:x] = q[:x] * w + a[-x:] * w[::-1]
        return q

    t = T(.46)                                               # Schienengewehr: Peitsche, Metall, tiefer Stoß
    save("railshot", band(white(t), 1200, 5200) * np.exp(-t * 42) * 2.6 + band(white(t), 50, 300) * 6 * np.exp(-t * 17) + sweep(t, 3200, 180, 34) * np.exp(-t * 15) * 1.3 + np.sin(2 * np.pi * 1730 * t) * np.exp(-t * 19) * .3, -10)
    t = T(.30)
    save("laser", (np.sign(sweep(t, 1900, 330, 13)) * .5 + sweep(t, 2850, 495, 13)) * np.exp(-t * 11) + band(white(t), 1500, 5000) * np.exp(-t * 50) * .8, -15)
    t = T(.34)                                               # Hundert Gelenke im Gleichschritt
    save("servo", (np.sin(2 * np.pi * np.cumsum(420 + 260 * np.sin(np.pi * np.clip(t / .2, 0, 1))) / RATE) * .35 + band(white(t), 700, 1900) * .5) * np.sin(np.pi * np.clip(t / .2, 0, 1)) + (band(white(t), 60, 420) * 6 + np.sin(2 * np.pi * 610 * t) * .5) * fall(t, .2, 34), -15)
    t = T(1.25)
    save("beamshot", band(np.tanh(4 * np.sin(2 * np.pi * np.cumsum(96 + 40 * np.exp(-t * 4)) / RATE + 2.4 * np.sin(2 * np.pi * 53 * t))), 60, 3200) * np.minimum(t * 40, 1) * np.exp(-np.maximum(t - .85, 0) * 9) + band(white(t), 900, 4500) * .7 * np.exp(-t * 2), -9, .2)
    t = T(.75)                                               # Blech bricht zusammen
    save("scrap", sum(np.sin(2 * np.pi * f * t + f) * fall(t, at, l) for f, at, l in ((523, 0, 16), (1190, .02, 20), (1711, .05, 23), (377, .19, 14), (880, .21, 19), (2210, .33, 26), (290, .36, 15))) * .5 + band(white(t), 300, 3500) * (fall(t, 0, 26) + .8 * fall(t, .19, 24) + .6 * fall(t, .35, 28)) * 1.7, -13)
    t = T(2.2)                                               # VESTA meldet sich: drei Töne, der letzte liegt falsch
    save("chime", sum((np.sin(2 * np.pi * f * t) + .4 * np.sin(2 * np.pi * f * 2.01 * t) + .15 * np.sin(2 * np.pi * f * 3.98 * t)) * fall(t, at, 2.6) * np.minimum(np.maximum(t - at, 0) * 90, 1) for f, at in ((587.3, 0), (880, .28), (830.6, .60))), -14, .3)
    t = T(2.3)                                               # der Läufer sammelt Licht
    save("charge", (np.sin(2 * np.pi * np.cumsum(120 * 2 ** (t * 1.55)) / RATE) + .5 * np.sin(2 * np.pi * np.cumsum(181 * 2 ** (t * 1.55)) / RATE)) * (t / 2.3) ** .8 * (.75 + .25 * np.sin(2 * np.pi * np.cumsum(6 + 9 * t) / RATE)) + band(white(t), 1500, 4500) * .4 * (t / 2.3) ** 2, -13, .02)
    t = T(2.4)                                               # Stahl, der nachgibt
    ph = np.cumsum(74 - 22 * t / 2.4 + 9 * np.sin(2 * np.pi * 1.3 * t) + band(white(t), 4, 20) * 40) / RATE
    save("groan", band(np.tanh(3 * np.sin(2 * np.pi * ph)) + .7 * np.sin(2 * np.pi * ph * 3.97) + .5 * np.sin(2 * np.pi * ph * 7.1), 60, 1800) * np.sin(np.pi * np.clip(t / 2.4, 0, 1)) ** .5, -10, .3)
    t = T(2.6)                                               # der Wagen kommt herunter
    save("hover", (np.sin(2 * np.pi * np.cumsum(210 - 90 * t / 2.6) / RATE) + .6 * np.sin(2 * np.pi * np.cumsum(317 - 130 * t / 2.6) / RATE) + band(white(t), 200, 1500) * 1.8) * np.sin(np.pi * np.clip(t / 2.6, 0, 1)) ** .7, -12, .3)
    t = T(4.3)                                               # Regen auf Asphalt, dazwischen einzelne Tropfen
    a = band(white(t), 900, 4600) * (.9 + .1 * np.sin(2 * np.pi * t / 2)) + band(white(t), 150, 600) * .5
    for _ in range(90):
        i = int(r.uniform(0, 4.1) * RATE)
        q = T(.03)
        a[i:i + len(q)] += np.sin(2 * np.pi * r.uniform(900, 2600) * q) * np.exp(-q * 160) * r.uniform(.5, 2.2)
    save("rain", loop(a), -21, 0)
    t = T(6.3)                                               # Stimmen, ein Zug, eine Ansage, die keiner versteht
    a = band(white(t), 200, 900) * .35
    for k in range(26):
        at, l, f = r.uniform(0, 5.4), r.uniform(.25, .8), r.choice((118, 140, 176, 210, 236))
        w = np.where((t > at) & (t < at + l), np.sin(np.pi * np.clip((t - at) / l, 0, 1)) * (.6 + .4 * np.sin(2 * np.pi * r.uniform(3, 6) * t)), 0)
        src = (2 * ((np.cumsum(f * (1 + .06 * np.sin(2 * np.pi * r.uniform(1, 3) * t))) / RATE) % 1) - 1) ** 3
        m = r.uniform(420, 900)
        a += (band(src, m * .8, m * 1.2) + .6 * band(src, m * 2.1, m * 2.7)) * w * r.uniform(.6, 1.6)
    save("murmur", loop(a, .5), -21, 0)


def main():
    ground_textures()
    windows("flats", 512, 6, 12, 851, (.13, .125, .15), .30, .16)
    windows("office", 512, 5, 10, 861, (.085, .10, .14), .34, .05)
    front()
    neon_sheet()
    things()
    A.texture("crowd8", Image.open(A.ART / "crowd8.png").convert("RGBA"), 1, vq=True)
    sounds()
    lots()
    for k in range(len(HOUSES)):
        for o, d, l, out, low, kind in runs(k):
            if kind >= 0 and k:
                signs_on(o, d, l, out, HOUSES[k][4], kind)
    # die großen Schirme: VESTAs Auge am Turm, Gesichter an der Allee
    sign((160.5, 239.7, 34), (13, 0), 13, (0, -1), SCREEN(0), RED, 2, 14)
    sign((160.5, 239.7, 64), (9, 0), 4, (0, -1), NAME(2), CYAN, 0, 6)
    for z in (12, 50, 76, 92):
        for q in (-1, 1):
            sign((160.5 + q * 11, 239.75, z), (10, 0), .4, (0, -1), TUBE, CYAN if z < 60 else RED, 0, 3)
    lanterns()
    furniture()
    for o, d, l, out in ((HOUSES[k][:2], 0, 0, 0) for k in range(0)):
        pass
    for k in range(len(HOUSES)):
        build(k)
    # warmes Licht aus den Ladenfenstern
    print(f"{len(HOUSES)} Häuser, {len(SIGNS)} Tafeln, {len(LIGHTS)} Lichter")

    ax = np.arange(N + 1) * CELL
    X, Y = np.meshgrid(ax, ax)
    Z = np.full(X.shape, SOIL)
    p = np.stack([X, Y, Z + .05], -1).reshape(-1, 3)
    inside = lambda a: np.max([a[np.clip((Y / CELL).astype(int) - dj, 0, N - 1), np.clip((X / CELL).astype(int) - di, 0, N - 1)] for dj in (0, 1) for di in (0, 1)], 0)
    kind = inside(free)
    wash = shine(p, np.tile([0, 0, 1.], (len(p), 1))).reshape(N + 1, N + 1, 3)
    n1 = noise(256, 9, 871, 4)[:N + 1, :N + 1]
    base = np.array((.17, .19, .26)) * (.8 + .5 * n1)[..., None]
    c = np.clip(base + wash * .95, 0, 1)
    c = np.where((kind >= 0)[..., None], c, base * .5)
    grass = np.where(kind >= 1, 1.0, 0.0)
    for x0, y0, x1, y1, k in STREETS:                         # Gehsteige an den Fahrbahnen
        if k == 0:
            e = np.minimum(np.minimum(X - x0, x1 - X), np.minimum(Y - y0, y1 - Y))
            road = np.zeros_like(X, bool)
            for a0, b0, a1, b1, m in STREETS:
                if m == 0:
                    road |= (X > a0 + 2.9) & (X < a1 - 2.9) & (Y > b0 - .1) & (Y < b1 + .1) if a1 - a0 < b1 - b0 else (Y > b0 + 2.9) & (Y < b1 - 2.9) & (X > a0 - .1) & (X < a1 + .1)
            grass = np.where((e >= 0) & ~road, 1.0, grass)
    A.write_map("neon", Z, c, c, grass, np.zeros_like(Z), np.zeros_like(Z), [], lambda *q: 0)

    # Wegenetz: Straßen, und für sich das Dach
    keep = list(C.BLOCKS)
    C.BLOCKS[:] = [b for b in keep if abs(b[1] - 258) > .01 or b[4] < 17]
    cx, cy = gx, gy
    best = np.full(cx.shape, 9.0)
    for x, y, co, si, a, b, h, t in C.BLOCKS:
        u, v = np.abs((cx - x) * co + (cy - y) * si) - a, np.abs((cy - y) * co - (cx - x) * si) - b
        best = np.minimum(best, np.hypot(np.maximum(u, 0), np.maximum(v, 0)) + np.minimum(np.maximum(u, v), 0))
    C.BLOCKS[:] = keep
    roof = (cx > TOWER[0]) & (cx < TOWER[2]) & (cy > TOWER[1]) & (cy < TOWER[3])
    open_ = ((free >= 0) | roof) & (best > .5)
    seen = np.zeros_like(open_)
    todo = [(int(75 / CELL), int(160 / CELL)), (int(250 / CELL), int(160 / CELL))]
    for q in todo:
        seen[q] = True
    while todo:
        j, i = todo.pop()
        for dj, di in ((0, 1), (1, 0), (0, -1), (-1, 0)):
            a, b = j + dj, i + di
            if 0 <= a < N and 0 <= b < N and open_[a, b] and roof[a, b] == roof[j, i] and not seen[a, b]:
                seen[a, b] = True
                todo.append((a, b))
    for name, q in [("NODES", q) for q in NODES] + [("TALKS", q) for q in TALKS]:
        j, i = int(q[1] / CELL), int(q[0] / CELL)
        assert seen[max(j - 1, 0):j + 2, max(i - 1, 0):i + 2].any(), f"{name}: {q[:2]} ist nicht erreichbar"
    tile, m = 8 * CELL, N // 8
    first, lst = [], []
    for j in range(m):
        for i in range(m):
            first.append(len(lst))
            q = np.array([(i * tile - 1.5, j * tile - 1.5), (i * tile + tile + 1.5, j * tile - 1.5), (i * tile + tile + 1.5, j * tile + tile + 1.5), (i * tile - 1.5, j * tile + tile + 1.5)])
            for k, (x, y, co, si, a, b, h, t) in enumerate(C.BLOCKS):
                if C.overlap(q, C.corners((x, y, math.atan2(si, co), a, b))):
                    lst.append(k)
    first.append(len(lst))
    first += [0] * (len(first) % 2)
    lst += [0] * (len(lst) % 2)
    covers_ = sum(len(q.covers) for q in C.LOTS)
    head = struct.pack("<4sIIIIIII", b"SPC1", len(C.BLOCKS), len(C.DECKS), len(lst), 0, len(C.LOTS), covers_, N)
    body = np.array(C.BLOCKS, "<f4").tobytes() + np.array(C.DECKS, "<f4").tobytes() + np.array(first, "<u2").tobytes() + np.array(lst, "<u2").tobytes()
    body += seen.astype("u1").tobytes() + bytes((N + 1) ** 2)
    body += b"\0" * (-len(body) % 4)
    at = len(head) + len(body) + len(C.LOTS) * 40 + covers_ * 28
    table, covers, blobs, count = b"", [], [], [0, 0]
    for q in C.LOTS:
        a, va = bake(q.near)
        b, vb = bake(q.far)
        p = np.concatenate([np.array([e[0] for e in v]) for v, f in q.near.part.values()])
        table += struct.pack("<6fIIII", *p.min(0), *p.max(0), at, at + len(a), len(covers), len(q.covers))
        covers += q.covers
        blobs += [a, b]
        at += len(a) + len(b)
        count[0] += va
        count[1] += vb
    data = head + body + table + np.array(covers, "<f4").tobytes() + b"".join(blobs)
    (A.OUT / "neon.dat").write_bytes(data)
    (A.OUT / "signs.dat").write_bytes(struct.pack("<4sI", b"SPN1", len(SIGNS)) + b"".join(SIGNS))
    print(f"Neonstadt: {len(C.LOTS)} Bauten, {len(C.BLOCKS)} Kästen, {count[0]} Punkte nah, {count[1]} fern, {len(data) // 1024} KB, Tafeln {len(SIGNS) * 64 // 1024} KB, begehbar {int(seen.sum())} Zellen")
    im = np.clip(c[:N, :N] * 1.4, 0, 1)
    im = np.where((free >= 0)[..., None], im, (top / 110)[..., None] * np.array((.7, .8, 1)))
    im = np.where((seen | ~(free >= 0))[..., None], im, (1, 0, 1))
    rgb(im[::-1]).resize((960, 960), Image.NEAREST).save(A.PREVIEW / "neonplan.png")


if __name__ == "__main__":
    main()
