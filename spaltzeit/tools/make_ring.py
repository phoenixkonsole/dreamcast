#!/usr/bin/env python3
"""Karte, Häuser und Gärten von Kapitel 9: Der Ring.

    python3 tools/make_ring.py romdisk

Straßen und Dinge stehen in src/ring.h. Aufbau wie make_neon.py, aber bei Tag:
Terrassenhäuser aus hellem Stein mit Gärten auf den Absätzen, ein Kanal, ein
Tempel. Sonne und Schatten liegen als Farbe in Wänden und Boden.

Schreibt ring.bin (Gelände, Bäume), ring.dat (Aufbau wie neon.dat), signs9.dat
und die Texturen slabs, lawn, marble, glass9, trim9, ringsky und things9.
"""
import math
import re
import struct
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

import make_assets as A
import make_city as C
from make_assets import art, noise, rgb, smooth

A.PREVIEW = A.OUT.parent / "preview"
N, CELL = 192, 1.5
A.N, A.CELL = N, CELL
rng = np.random.default_rng(3500)
text = re.sub(r"//.*", "", (Path(__file__).resolve().parents[1] / "src" / "ring.h").read_text())
KINDS = {k: n for n, k in enumerate(re.search(r"enum Kind : uint8_t \{ (LAMP[^}]*)\}", text)[1].replace(" ", "").split(",")[:-1])}
number = lambda v: float(KINDS[v]) if v in KINDS else float(v.rstrip("f"))


def rows(name):
    body = re.search(rf"\b{name}\[\] = \{{(.*?)\}};", text, re.S)[1]
    return [[number(v.strip()) for v in r.split(",") if v.strip()] for r in re.findall(r"\{([^{}]+)\}", body)]


STREETS, SITES, NODES, LINKS, TALKS = (rows(n) for n in ("STREETS", "SITES", "NODES", "LINKS", "TALKS"))
SOIL, TERRACE, RISE, CREST, BED = 2.0, 6.0, 210.0, 222.0, -1.3
CANAL = (99.0, 108.0)                                        # Wasser zwischen den Kais
TEMPLE = (111.0, 240.0, 177.0, 270.0)
MARBLE, GLASS, TRIM = 14, 17, 18                             # Nummern in MESH_MAT
SUN = np.array((-.56, .44, .60))
SUN /= np.linalg.norm(SUN)
WARM, SKY = np.array((.92, .60, .40)), np.array((.44, .45, .56))      # Licht der roten Sonne, Licht des Himmels
UP = np.array([0, 0, 1.])


# ---------------------------------------------------------------- Texturen

def grain(n, seed, lo=.85, hi=1.15):
    return lo + (hi - lo) * noise(n, 8, seed, 5)


def soft(im, r, k):
    return np.asarray(rgb(im).filter(ImageFilter.GaussianBlur(r))).astype(float) / 255 * k


def ground_textures():
    n = 512
    y, x = np.mgrid[0:n, 0:n]
    q = n // 4                                               # Platten von einem Meter mit eingelegten Bändern
    row, col = y // q, x // q
    joint = np.minimum(np.minimum(y % q, q - 1 - y % q), np.minimum(x % q, q - 1 - x % q))
    tone = np.random.default_rng(901).uniform(.86, 1.08, (4, 4))[row, col]
    vein = np.clip(1 - np.abs(noise(n, 5, 902, 5) - .5) * 26, 0, 1) * smooth(.4, .62, noise(n, 3, 903, 3))
    a = (.80 + .20 * (noise(n, 40, 904, 3) - .5)) * tone * (1 - .16 * vein) * np.where(joint < 2, .52, np.where(joint < 5, .9, 1))
    A.texture("slabs", rgb(a[..., None] * np.array((1.0, .96, .90))), 0, vq=True)
    g = np.asarray(art("floor").convert("RGB").resize((n, n))).astype(float) / 255
    k = g.mean(2, keepdims=True) / g.mean()
    blades = (.7 + .6 * noise(n, 90, 905, 2))[..., None]
    A.texture("lawn", rgb(np.array((.30, .42, .17)) * (.45 * k + .55) * blades * (.85 + .3 * noise(n, 5, 906, 4))[..., None]), 0, vq=True)


def facades():
    """Zwei kachelbare Fassaden, 18 m je Kachel: Bogenfenster in Stein, Glasbänder mit Brüstungen."""
    n = 512
    r = np.random.default_rng(911)
    stone = np.array((.86, .80, .71)) * (grain(n, 912, .86, 1.12) * (1 - .10 * np.clip(1 - np.abs(noise(n, 6, 913, 5) - .5) * 24, 0, 1)))[..., None]
    a = stone.copy()
    fh, fw = n // 4, n // 6
    y, x = np.mgrid[0:fh, 0:fw] / np.array([fh, fw])[:, None, None]
    arch = (np.abs(x - .5) < .27) & (y > .20) & (y < .86) & ((y > .40) | (((x - .5) / .27) ** 2 + ((y - .40) / .20) ** 2 < 1))
    big = np.asarray(Image.fromarray((arch * 255).astype("u1")).filter(ImageFilter.MaxFilter(9))) > 128
    for j in range(4):
        for i in range(n // fw + 1):
            y0, x0 = j * fh, i * fw
            h, w = fh, min(fw, n - x0)
            if w <= 0:
                continue
            cut = a[y0:y0 + h, x0:x0 + w]
            m, b = arch[:, :w], big[:, :w]
            cut[b & ~m] *= 1.10
            sky_ = np.array((.30, .40, .50)) * (1.35 - y[..., None]) * r.uniform(.6, 1.1)
            if r.random() < .22:
                sky_ = np.array((1.0, .72, .42)) * (.95 - .4 * y[..., None]) * r.uniform(.7, 1)
            cross = (np.abs(x - .5) < .022) | (np.abs(y - .56) < .016)
            pane = np.where(cross[..., None], np.array((.46, .34, .18)), sky_)[:, :w]
            cut[m] = pane[m]
            cut[m & ((y > .20) & (y < .46))[:, :w]] *= .74            # Schatten des Bogens
        a[j * fh:j * fh + 7] = np.array((.66, .48, .22)) * grain(n, 920 + j, .7, 1.4)[:7, :, None]      # goldenes Gesims
        a[j * fh + 7:j * fh + 16] *= .60
        a[j * fh + fh - 8:j * fh + fh] *= .86
    A.texture("marble", rgb(a), 0, vq=True)
    a = np.zeros((n, n, 3))
    fh = n // 6
    for j in range(6):
        y0 = j * fh
        white = np.array((.90, .87, .80)) * grain(n, 930 + j, .9, 1.06)[:fh, :, None]
        a[y0:y0 + fh] = white[:min(fh, n - y0)]
        t, b = y0 + int(fh * .34), y0 + int(fh * .92)
        for i in range(24):
            x0, x1 = i * n // 24, (i + 1) * n // 24
            c = np.array((.24, .36, .44)) * r.uniform(.7, 1.25)
            if r.random() < .16:
                c = np.array((1.0, .76, .48)) * r.uniform(.6, .95)
            a[t:b, x0:x1] = c * np.linspace(1.25, .7, b - t)[:, None, None]
            a[t:b, x0:x0 + 2] = (.55, .42, .24)
        a[t:t + 6] *= .5
        green = smooth(.42, .62, noise(n, 24, 940 + j, 4))[:14]                        # Ranken über der Brüstung
        a[y0:y0 + 14] = a[y0:y0 + 14] * (1 - green[..., None]) + np.array((.20, .32, .12)) * (.6 + .8 * noise(n, 60, 950, 2)[:14])[..., None] * green[..., None]
    a[(n // 6) * 6:] = (.8, .76, .70)
    A.texture("glass9", rgb(a), 0, vq=True)


# Blatt „trim9“, 1024: zwei umlaufende Bänder für das Erdgeschoss, darunter Felder
ARCADE, GALLERY = (0, 256), (256, 512)
CELLS = {"stone": (0, 512, 256, 256), "roof": (256, 512, 256, 256), "gold": (512, 512, 128, 128), "stripe": (640, 512, 128, 128), "white": (768, 512, 64, 64), "black": (832, 512, 64, 64), "lit": (896, 512, 128, 128),
         "hedge": (512, 640, 256, 128), "wood": (768, 640, 128, 128), "goods": (896, 640, 128, 128), "door": (0, 768, 256, 256), "column": (256, 768, 128, 256), "panel": (384, 768, 256, 128), "crest": (384, 896, 128, 128), "banner": (640, 768, 128, 256),
         "mosaic": (768, 768, 256, 256), "steel": (512, 896, 128, 128)}


def cell(name, u, t):
    x, y, w, h = CELLS[name]
    return (x + 2 + min(max(u, 0), 1) * (w - 4)) / 1024, (y + 2 + min(max(t, 0), 1) * (h - 4)) / 1024


def emblem(d, cx, cy, r, c, w):
    """Zeichen des Rings: ein Reif, darin steigt die Sonne über den Boden, der sich nach oben biegt."""
    d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=c, width=w)
    d.pieslice([cx - r * .42, cy - r * .30, cx + r * .42, cy + r * .54], 180, 360, fill=c)
    d.arc([cx - r * .78, cy - r * .95, cx + r * .78, cy + r * .50], 25, 155, fill=c, width=w)


def trim():
    n = 1024
    r = np.random.default_rng(961)
    g = grain(n, 962, .82, 1.14)
    im = rgb(np.array((.84, .78, .69)) * g[..., None])
    d = ImageDraw.Draw(im)
    # Arkaden: tiefe Bögen, dahinter Läden, Höfe, Treppen
    for i in range(8):
        x0 = i * 128
        d.rectangle([x0, 0, x0 + 127, 12], fill=(176, 130, 62)); d.rectangle([x0, 13, x0 + 127, 22], fill=(120, 108, 92))
        box = [x0 + 18, 48, x0 + 110, 256]
        glow = [(236, 176, 104), (120, 128, 132), (208, 150, 92), (88, 110, 84)][int(r.integers(4))]
        for yy in range(48, 256):
            k = .32 + .60 * smooth(48, 210, yy) if glow[0] > 200 else .30 + .34 * smooth(60, 250, yy)
            half = 46 if yy > 94 else 46 * math.sqrt(max(1 - ((94 - yy) / 46) ** 2, 0))
            d.line([x0 + 64 - half, yy, x0 + 64 + half, yy], fill=tuple(int(q * k) for q in glow))
        d.arc([x0 + 14, 44, x0 + 114, 144], 180, 360, fill=(240, 226, 200), width=6)
        what = r.integers(3)
        if what == 0:                                        # Ware auf Stufen
            for sy in (150, 186, 222):
                for q in range(6):
                    c = [(190, 90, 50), (210, 160, 60), (120, 140, 70), (170, 60, 60), (220, 200, 160)][int(r.integers(5))]
                    d.ellipse([x0 + 24 + q * 14, sy - 12, x0 + 36 + q * 14, sy], fill=tuple(int(v * .75) for v in c))
                d.rectangle([x0 + 20, sy, x0 + 108, sy + 5], fill=(92, 66, 42))
        elif what == 1:                                      # Treppe nach oben
            for q in range(9):
                d.rectangle([x0 + 24 + q * 5, 244 - q * 13, x0 + 104, 256 - q * 13], fill=tuple(int(v * (.45 + .05 * q)) for v in (214, 196, 170)))
        else:                                                # Hof mit Grün
            for q in range(26):
                cx, cy = r.uniform(x0 + 24, x0 + 104), r.uniform(120, 236)
                c = r.uniform(.4, 1)
                d.ellipse([cx - 11, cy - 9, cx + 11, cy + 9], fill=(int(70 * c), int(110 * c), int(44 * c)))
        d.rectangle([x0, 60, x0 + 13, 255], fill=(206, 190, 164)); d.rectangle([x0 + 114, 60, x0 + 127, 255], fill=(170, 154, 132))
        d.rectangle([x0 - 2, 52, x0 + 17, 62], fill=(188, 142, 72)); d.rectangle([x0 + 111, 52, x0 + 129, 62], fill=(188, 142, 72))
    # Mauer mit Nischen, Rankpflanzen und Bannern
    for i in range(4):
        x0 = i * 256
        d.rectangle([x0, 256, x0 + 255, 268], fill=(176, 130, 62)); d.rectangle([x0, 269, x0 + 255, 280], fill=(122, 110, 94)); d.rectangle([x0, 486, x0 + 255, 511], fill=(150, 136, 118))
        for q in range(2):
            a0 = x0 + 28 + q * 128
            d.rounded_rectangle([a0, 304, a0 + 72, 486], 34, fill=(148, 132, 112)); d.rounded_rectangle([a0 + 6, 312, a0 + 66, 486], 30, fill=(112, 100, 88))
            if (i + q) % 3 == 0:
                d.rectangle([a0 + 14, 300, a0 + 58, 440], fill=(28, 78, 84)); emblem(d, a0 + 36, 352, 16, (230, 180, 90), 3)
                d.polygon([(a0 + 14, 440), (a0 + 58, 440), (a0 + 36, 460)], fill=(28, 78, 84))
            else:
                for _ in range(46):
                    cx, cy = r.uniform(a0 + 2, a0 + 70), 300 + 180 * r.random() ** 1.6
                    c = r.uniform(.45, 1.1)
                    d.ellipse([cx - 8, cy - 6, cx + 8, cy + 6], fill=(int(74 * c), int(112 * c), int(42 * c)))
                for _ in range(9):
                    cx, cy = r.uniform(a0 + 4, a0 + 68), 300 + 130 * r.random()
                    d.ellipse([cx - 4, cy - 4, cx + 4, cy + 4], fill=[(236, 206, 214), (232, 150, 160), (240, 230, 200)][int(r.integers(3))])
    paste = lambda name, a: im.paste(rgb(a).resize(CELLS[name][2:]), CELLS[name][:2])
    paste("stone", np.array((.84, .79, .70)) * grain(256, 963, .84, 1.12)[..., None])
    a = np.array((.62, .58, .52)) * grain(256, 964, .8, 1.15)[..., None]
    a[::32] *= .7; a[:, ::32] *= .7
    paste("roof", a)
    y, x = np.mgrid[0:128, 0:128]
    paste("gold", np.array((.80, .58, .26)) * ((.72 + .5 * np.exp(-((y - 40) / 18.) ** 2)) * grain(128, 965, .85, 1.15))[..., None])
    paste("stripe", np.where(((x // 16) % 2 == 0)[..., None], (.70, .30, .16), (.90, .84, .72)) * (.8 + .3 * y / 128)[..., None])
    paste("white", np.full((64, 64, 3), .94)); paste("black", np.full((64, 64, 3), .05)); paste("lit", np.full((128, 128, 3), (1, .92, .74)))
    leaf = noise(256, 34, 966, 3)[:128]
    a = np.array((.24, .37, .14)) * (.35 + 1.3 * leaf)[..., None]
    flower = noise(256, 70, 967, 1)[:128] > .80
    a[flower] = (.88, .62, .66)
    paste("hedge", a)
    paste("wood", np.array((.50, .33, .19)) * (.8 + .2 * np.sin(y * .5 + 3 * np.sin(x / 21.)))[..., None] * grain(128, 968, .8, 1.2)[..., None])
    a = np.zeros((128, 128, 3)) + .10
    for j in range(4):
        for i in range(6):
            c = np.array([(.80, .42, .20), (.84, .66, .26), (.50, .60, .28), (.70, .22, .22), (.90, .82, .64)][int(r.integers(5))]) * r.uniform(.7, 1.1)
            yy, xx = np.mgrid[0:32, 0:21]
            a[j * 32:j * 32 + 32, i * 21:i * 21 + 21] = np.where((((yy - 16) / 13) ** 2 + ((xx - 10) / 9) ** 2 < 1)[..., None], c * (1.15 - yy / 50)[..., None], .12)
    paste("goods", a)
    door = Image.fromarray((np.clip(np.array((.44, .30, .16)) * grain(256, 969, .75, 1.2)[..., None], 0, 1) * 255).astype("u1"))
    q = ImageDraw.Draw(door)
    for x0 in (0, 128):
        q.rectangle([x0 + 6, 4, x0 + 121, 251], outline=(196, 150, 74), width=7)
        for k in range(4):
            q.rectangle([x0 + 22, 20 + k * 58, x0 + 105, 66 + k * 58], outline=(150, 108, 52), width=4)
    emblem(q, 128, 104, 56, (226, 178, 92), 8)
    im.paste(door, CELLS["door"][:2])
    f = np.linspace(0, 1, 128)[None]
    flute = (.80 + .20 * np.cos(f * 2 * np.pi * 8)) * (.62 + .42 * np.sin(f * np.pi))
    paste("column", np.array((.95, .90, .81)) * np.broadcast_to(flute[..., None], (256, 128, 3)) * grain(256, 970, .92, 1.05)[:, :128, None])
    p = Image.new("RGB", (256, 128), (74, 80, 88))           # Schutzwand: Stahl, leuchtende Naht, Kratzer
    q = ImageDraw.Draw(p)
    q.polygon([(0, 127), (18, 14), (238, 14), (255, 127)], fill=(112, 116, 120)); q.rectangle([30, 28, 226, 40], fill=(120, 214, 255)); q.rectangle([30, 52, 122, 118], outline=(66, 70, 76), width=5); q.rectangle([134, 52, 226, 118], outline=(66, 70, 76), width=5)
    for _ in range(40):
        x0, y0 = r.uniform(20, 230), r.uniform(44, 120)
        q.line([x0, y0, x0 + r.uniform(-14, 14), y0 + r.uniform(-6, 6)], fill=(150, 152, 150))
    im.paste(p, CELLS["panel"][:2])
    p = Image.new("RGB", (128, 128), (206, 190, 164)); emblem(ImageDraw.Draw(p), 64, 64, 50, (176, 126, 56), 7); im.paste(p, CELLS["crest"][:2])
    p = Image.new("RGB", (128, 256), (26, 74, 82)); q = ImageDraw.Draw(p)
    q.rectangle([6, 6, 121, 249], outline=(224, 174, 88), width=5); emblem(q, 64, 92, 42, (232, 184, 96), 7)
    for k in range(3):
        q.rectangle([30, 160 + k * 24, 98, 168 + k * 24], fill=(214, 164, 82))
    im.paste(p, CELLS["banner"][:2])
    yy, xx = np.mgrid[0:256, 0:256] / 127.5 - 1               # Mosaik unter der Statue
    rad, ang = np.hypot(xx, yy), np.arctan2(yy, xx)
    a = np.where((rad < .96)[..., None], np.where((np.sin(ang * 16) * np.where((rad * 6).astype(int) % 2, 1, -1) > 0)[..., None], (.72, .56, .34), (.88, .83, .74)), (.80, .75, .66))
    a = np.where(((np.abs(rad - .93) < .03) | (np.abs(rad - .52) < .02))[..., None], (.42, .20, .14), a)
    paste("mosaic", a * grain(256, 971, .8, 1.15)[..., None])
    a = np.array((.40, .42, .45)) * grain(128, 972, .75, 1.2)[..., None]
    a[::32] *= .6
    paste("steel", a)
    A.texture("trim9", im, 0, vq=True)


# Blatt „ringsky“, wird addiert: oben die Innenseite des Rings bei Tag, darunter seine Lichter bei Nacht
STRIP_DAY, STRIP_NIGHT = (0, 0, 1024, 256), (0, 256, 1024, 256)
SEAL, DOT, BEAM, FORCE = (0, 512, 256, 256), (256, 512, 128, 128), (384, 512, 128, 256), (512, 512, 256, 256)


def sky_sheet():
    n = 1024
    im = np.zeros((n, n, 3))
    y, x = np.mgrid[0:256, 0:1024]
    v = np.abs(y / 127.5 - 1)
    land, cloud = noise(n, 14, 981, 6)[:256], noise(n, 22, 982, 5)[:256]
    m = smooth(.48, .54, land)[..., None]
    sea = np.array((.20, .30, .40)) * (.7 + .6 * noise(n, 8, 983, 3)[:256])[..., None]
    soil = np.array((.44, .42, .26)) * (.5 + 1.0 * noise(n, 30, 984, 5)[:256])[..., None]
    a = sea * (1 - m) + soil * m
    a = a + smooth(.56, .74, cloud)[..., None] * .55
    rim = smooth(1.0, .90, v)[..., None]
    a = a * rim + np.array((.85, .80, .72)) * (np.exp(-((v - .94) / .03) ** 2))[..., None]
    im[0:256] = a
    town = smooth(.55, .70, noise(n, 30, 985, 4)[:256]) * m[..., 0]
    spark = (np.random.default_rng(986).random((256, 1024)) < .05 + .28 * town) * (.15 + town)
    a = spark[..., None] * np.array((1.0, .74, .40)) * 1.5
    grid_ = ((x % 128 < 2) | (y % 64 < 2)) * smooth(.42, .6, noise(n, 10, 987, 3)[:256]) * .5
    a = a + soft(a, 2, 1.6) + grid_[..., None] * np.array((1.0, .66, .34)) + np.exp(-((v - .94) / .02) ** 2)[..., None] * np.array((.5, .7, 1.0)) * .7
    im[256:512] = a * rim
    q = Image.new("RGB", (256, 256))
    emblem(ImageDraw.Draw(q), 128, 128, 104, (255, 255, 255), 9)
    a = np.asarray(q).astype(float) / 255
    im[512:768, 0:256] = np.clip(a * .8 + soft(a, 7, .9), 0, 1)
    yy, xx = np.mgrid[0:128, 0:128] / 63.5 - 1
    rad = np.hypot(xx, yy)
    im[512:640, 256:384] = (np.clip(np.exp(-rad ** 2 * 9) * 1.3 * smooth(1, .8, rad), 0, 1))[..., None]
    yy, xx = np.mgrid[0:256, 0:128]
    im[512:768, 384:512] = (np.exp(-((xx - 63.5) / 22.) ** 2) * smooth(0, 40, yy) * smooth(256, 216, yy))[..., None]
    yy, xx = np.mgrid[0:256, 0:256]                           # Schutzfeld: Waben
    d1 = np.minimum.reduce([np.hypot((xx - a0) % 64 - 32, ((yy - b0) % 110 - 55)) for a0, b0 in ((0, 0), (32, 55))])
    im[512:768, 512:768] = (smooth(20, 31, d1) * .8 + .12)[..., None]
    A.texture("ringsky", rgb(im).resize((512, 512), Image.LANCZOS), 0, vq=True)      # mehr zeigt der Bildschirm nicht


def things():
    im = Image.new("RGB", (1024, 1024), (90, 88, 82))
    for name, (x, y, n) in {**{k: A.SHEET7[k] for k in ("plasma", "spitter", "flyer")}, **A.SHEET9}.items():
        a = np.asarray(art(name).convert("RGB").resize((n, n), Image.LANCZOS)).astype(float) / 255
        if name == "helix":                                  # Fernes Hochhaus: heller Stein statt dunkler Träger
            k = a.mean(2, keepdims=True)
            blue = smooth(.02, .12, a[..., 2] - a[..., 0])[..., None]
            a = np.clip(k * 1.5 + .34, 0, 1) * np.array((.92, .86, .76)) * (1 - blue) + a * 1.1 * blue
        if name == "figure":
            a = np.clip(a * np.array((1.15, 1.02, .84)) + .04, 0, 1)
        im.paste(rgb(a), (x, y))
    A.texture("things9", im, 0, vq=True)
    for name, gain in (("ward", 1.12), ("ranger", 1.55), ("shepherd", 1.25), ("stalker", 1.25)):
        A.texture(name, rgb(np.asarray(art(name).convert("RGB").resize((512, 512), Image.LANCZOS)).astype(float) / 255 * gain), 0, vq=True)


# --------------------------------------------------------------- Stadtplan

free = np.full((N, N), -1)                                   # Art der Straße je Zelle, -1 Haus
for x0, y0, x1, y1, kind in STREETS:
    free[round(y0 / CELL):round(y1 / CELL), round(x0 / CELL):round(x1 / CELL)] = int(kind)
owner = np.full((N, N), -1)
top = np.zeros((N, N))                                       # Höhe über dem Boden der Stadt, für Wände und Schatten
crown = np.zeros((N, N))                                     # dasselbe mit den oberen Stufen, nur für Schatten
HOUSES = []                                                  # i0, j0, i1, j1, Höhe, Fassade, Stufen


def land(x, y):
    """Boden: Stadt, Treppe, Halle, Kanal."""
    z = SOIL + (TERRACE - SOIL) * np.clip((y - RISE) / (CREST - RISE), 0, 1) * ((x > 110) & (x < 178) & (y > RISE - .1) & (y < 241))
    wet = (((x > 70.6) & (x < 131.9)) | ((x > 156.1) & (x < 217.4))) & (y > CANAL[0] - .1) & (y < CANAL[1] + .1)
    return np.where(wet, BED, z)


def take(i0, j0, i1, j1, z, tex, tiers=()):
    owner[j0:j1, i0:i1] = len(HOUSES)
    top[j0:j1, i0:i1] = crown[j0:j1, i0:i1] = z
    for d, h in tiers:
        crown[j0 + d:j1 - d, i0 + d:i1 - d] = h
    HOUSES.append((i0, j0, i1, j1, z, tex, tiers))


def lots():
    q = [round(v / CELL) for v in TEMPLE]
    take(q[0], q[1], q[2], q[3], 14.0, MARBLE, ((4, 20.0),))
    for j in range(N):
        for i in range(N):
            if free[j, i] >= 0 or owner[j, i] >= 0:
                continue
            w, h = int(rng.integers(10, 17)), int(rng.integers(10, 17))
            i1 = i
            while i1 < N and i1 - i < w and free[j, i1] < 0 and owner[j, i1] < 0:
                i1 += 1
            j1 = j + 1
            while j1 < N and j1 - j < h and (free[j1, i:i1] < 0).all() and (owner[j1, i:i1] < 0).all():
                j1 += 1
            around = free[max(j - 1, 0):j1 + 1, max(i - 1, 0):i1 + 1]
            by = set(around[around >= 0])
            # An den Gärten und am Wasser niedrig, damit der Himmel offen bleibt; dahinter höher
            z = rng.choice([12, 13.5, 16.5]) if by & {2, 3, 4, 5} else rng.choice([12, 15, 18]) if by else rng.choice([18, 24, 30, 36])
            tiers, d, h_ = [], 0, z
            slim = min(i1 - i, j1 - j)
            while slim - 2 * (d + 3) >= 5 and len(tiers) < 3:
                d += int(rng.integers(2, 4))
                h_ += rng.choice([6, 9, 12]) if by else rng.choice([9, 12, 18])
                tiers.append((d, float(h_)))
            take(i, j, i1, j1, float(z), MARBLE if rng.random() < .56 else GLASS, tuple(tiers))


# ------------------------------------------------------------------ Licht

GLOWS, SIGNS, TREES = [], [], []                             # warme Lampen; Tafeln; Pflanzen (Art, x, y, z, Drehung, Größe)


def sunlit(p, n, spread=2):
    """Anteil Sonne je Punkt: läuft zur Sonne und fragt nach höheren Häusern."""
    p, n = np.asarray(p, float), np.asarray(n, float)
    out = np.zeros(len(p))
    side = np.cross(SUN, UP)
    for k in range(-spread, spread + 1):
        d = SUN + side * (k * .035)
        o = p + n * .35 + d * .8
        lit = np.ones(len(p), bool)
        for s in np.arange(.5, 85, 1.1):
            q = o + d * s
            i, j = np.clip((q[:, 0] / CELL).astype(int), 0, N - 1), np.clip((q[:, 1] / CELL).astype(int), 0, N - 1)
            lit &= ~((crown[j, i] + SOIL > q[:, 2]) & (owner[j, i] >= 0))
            # Dach der Vorhalle
            lit &= ~((q[:, 1] > 221) & (q[:, 1] < 240) & (q[:, 0] > 110) & (q[:, 0] < 178) & (q[:, 2] > 15.0) & (q[:, 2] < 16.6))
        out += lit
    return out / (2 * spread + 1)


def lightAt(p, n):
    p, n = np.asarray(p, float), np.asarray(n, float)
    lit = sunlit(p, n)
    face = np.clip(n @ SUN, 0, 1)
    c = SKY * (.72 + .28 * n[:, 2:3]) + WARM * (lit * face * 1.02)[:, None]
    # vom hellen Boden kommt Licht zurück an die Wände
    c = c + np.array((.30, .22, .15)) * (np.clip(1 - np.abs(n[:, 2:3]), 0, 1) * np.exp(-np.clip(p[:, 2:3] - SOIL, 0, 99) / 7))
    if GLOWS:
        L = np.array(GLOWS)
        for a in range(0, len(p), 400):
            d = L[None, :, :3] - p[a:a + 400, None]
            r2 = (d ** 2).sum(-1)
            c[a:a + 400] += ((L[None, :, 3] / (1 + r2 * .35) * (r2 < 60))[..., None] * np.array((.55, .38, .20))).sum(1)
    return c


def sign(c, half, hz, n, box, color, flags=0):
    x, y, w, h = box
    SIGNS.append(struct.pack("<12fIIff", *c, *half, hz, *n, (x + 1) / 1024, (y + 1) / 1024, (x + w - 1) / 1024, (y + h - 1) / 1024, 255 << 24 | int(color[0] * 255) << 16 | int(color[1] * 255) << 8 | int(color[2] * 255), flags, 0, 0))


# ----------------------------------------------------------------- Bauten

def runs(k):
    """Freie Wandstücke eines Hauses: Anfang, Richtung, Länge, Normale, ab welcher Höhe, Straße davor."""
    i0, j0, i1, j1, z = HOUSES[k][:5]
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
    nu, nv = max(1, round(l / step)), max(1, round((z1 - z0) / rise))
    b.grid(tex, (*o, SOIL + z0), (d[0] * l, d[1] * l, 0), (0, 0, z1 - z0), nu, nv, lambda s, t: (seed + s * l / 18, -(z0 + (z1 - z0) * t) / 18), (*out, 0), lambda s, t: 1)


def band(b, o, d, l, out, box, seed, step, base, h=4.5):
    y0, y1 = box
    b.grid(TRIM, (*o, base), (d[0] * l, d[1] * l, 0), (0, 0, h), max(1, round(l / step)), 1, lambda s, t: (seed + s * l / 18, (y1 - 2 - t * (y1 - y0 - 4)) / 1024), (*out, 0), lambda s, t: 1 if t > .5 else .84)


def ledge(b, o, d, l, out, z, w=.5, h=.35, name="gold"):
    o, d, out = np.array([*o, z]), np.array([*d, 0.]), np.array([*out, 0.])
    b.quad(TRIM, [o, o + d * l, o + d * l + out * w, o + out * w][::1], [cell("stone", *q) for q in ((0, 0), (1, 0), (1, .1), (0, .1))], UP, 1)
    b.quad(TRIM, [o + out * w - UP * h, o + d * l + out * w - UP * h, o + d * l + out * w, o + out * w], [cell(name, *q) for q in ((0, 1), (1, 1), (1, 0), (0, 0))], out, 1)


def hedge(b, o, d, l, out, z, h=.9, w=.7):
    """Hecke auf der Kante einer Terrasse."""
    o, d, out = np.array([*o, z]), np.array([*d, 0.]), np.array([*out, 0.])
    p, q = o - out * .25, o - out * (.25 + w)
    u = max(1, l / 4)
    face = lambda a0, n, k: b.grid(TRIM, a0, d * l, UP * h, max(1, round(u)), 1, lambda s, t: cell("hedge", (s * u) % 1 if s < 1 else 1, 1 - t), n, lambda s, t: k)
    face(p, out, 1)
    b.quad(TRIM, [p + UP * h, p + d * l + UP * h, q + d * l + UP * h, q + UP * h], [cell("hedge", *e) for e in ((0, 1), (1, 1), (1, .5), (0, .5))], UP, 1.1)


def build(k):
    lot = C.Lot()
    i0, j0, i1, j1, z, tex, tiers = HOUSES[k]
    x0, y0, x1, y1 = i0 * CELL, j0 * CELL, i1 * CELL, j1 * CELL
    seed = rng.integers(0, 6) / 6
    for o, d, l, out, low, kind in runs(k):
        z0 = low
        if kind >= 0:
            z0 = 4.5
            base = SOIL
            if kind == 5 and out == (0, -1):                 # Stirnseite der Halle, eigens gebaut
                base = TERRACE
            box, u = ARCADE if rng.random() < .68 and kind != 3 else GALLERY, rng.integers(0, 8) / 8
            if k:
                band(lot.near, o, d, l, out, box, u, 3, base)
                band(lot.far, o, d, l, out, box, u, 9, base)
                ledge(lot.near, o, d, l, out, SOIL + 4.5)
            else:
                z0 = 0
        if z - z0 > .1:
            wall(lot.near, o, d, l, out, z0, z, tex, seed, 5, 5)
            wall(lot.far, o, d, l, out, z0, z, tex, seed, 14, 14)
        if kind >= 0:
            ledge(lot.near, o, d, l, out, SOIL + z, .6, .5, "stone")
            if tiers and k:
                hedge(lot.near, o, d, l, out, SOIL + z)
    steps = [(0, z), *tiers]
    for q, (d, h) in enumerate(steps):                       # Dach oder Terrasse je Stufe
        e = d * CELL
        a0, b0, a1, b1 = x0 + e, y0 + e, x1 - e, y1 - e
        for b in (lot.near, lot.far):
            b.quad(TRIM, [(a0, b0, SOIL + h), (a1, b0, SOIL + h), (a1, b1, SOIL + h), (a0, b1, SOIL + h)], [cell("roof", *w) for w in ((0, 1), (1, 1), (1, 0), (0, 0))], (0, 0, 1), .9)
        if q:
            low = steps[q - 1][1]
            for o, dd, l, out in (((a0, b0), (1, 0), a1 - a0, (0, -1)), ((a1, b0), (0, 1), b1 - b0, (1, 0)), ((a1, b1), (-1, 0), a1 - a0, (0, 1)), ((a0, b1), (0, -1), b1 - b0, (-1, 0))):
                wall(lot.near, o, dd, l, out, low, h, tex, seed + q / 6, 9, 9)
                wall(lot.far, o, dd, l, out, low, h, tex, seed + q / 6, 20, 30)
                if q == 1 and k:
                    hedge(lot.near, (o[0] + out[0] * .9, o[1] + out[1] * .9), dd, l, out, SOIL + low, .7, .5)
        if q + 1 < len(steps) and k and h < 19:                # Bäume auf den unteren Terrassen
            for _ in range(2):
                side = rng.integers(4)
                t, w = rng.uniform(.1, .9), 2.0
                p = [(a0 + (a1 - a0) * t, b0 + w), (a1 - w, b0 + (b1 - b0) * t), (a0 + (a1 - a0) * t, b1 - w), (a0 + w, b0 + (b1 - b0) * t)][side]
                TREES.append((8 if rng.random() < .6 else 0, *p, SOIL + h, rng.uniform(0, 6.28), rng.uniform(.6, .9)))
    lot.covers.append(((x0 + x1) / 2, (y0 + y1) / 2, 1, 0, (x1 - x0) / 2, (y1 - y0) / 2, SOIL + z))
    if tiers:
        e = tiers[0][0] * CELL
        lot.covers.append(((x0 + x1) / 2, (y0 + y1) / 2, 1, 0, (x1 - x0) / 2 - e, (y1 - y0) / 2 - e, SOIL + tiers[0][1]))
    C.LOTS.append(lot)
    C.block((x0 + x1) / 2, (y0 + y1) / 2, 0, (x1 - x0) / 2, (y1 - y0) / 2, z, SOIL + z)


def drum(b, c, r0, r1, z0, z1, name, sides, v0=0., v1=1., u=1.0, inside=False, shade=1.0):
    """Mantel eines Kegelstumpfs."""
    c = np.array(c, float)
    for k in range(sides):
        a, e = 2 * math.pi * k / sides, 2 * math.pi * (k + 1) / sides
        p = lambda q, r, z: (c[0] + r * math.cos(q), c[1] + r * math.sin(q), z)
        m = (a + e) / 2
        n = np.array((math.cos(m), math.sin(m), (r0 - r1) / max(z1 - z0, .01)))
        s0, s1 = (k / sides * u) % 1, (k / sides * u) % 1 + u / sides
        t = [cell(name, s0, v1), cell(name, s1, v1), cell(name, s1, v0), cell(name, s0, v0)]
        q = [p(a, r0, z0), p(e, r0, z0), p(e, r1, z1), p(a, r1, z1)]
        if inside:
            q, t, n = [q[w] for w in (1, 0, 3, 2)], [t[w] for w in (1, 0, 3, 2)], n * (-1, -1, 1)
        b.quad(TRIM, q, t, n, shade)


def disc(b, c, r, z, name, sides, shade=1.0):
    p = lambda k: (c[0] + r * math.cos(k * 2 * math.pi / sides), c[1] + r * math.sin(k * 2 * math.pi / sides), z)
    t = lambda k: cell(name, .5 + .5 * math.cos(k * 2 * math.pi / sides), .5 - .5 * math.sin(k * 2 * math.pi / sides))
    for k in range(0, sides - 1, 2):
        if k + 2 < sides:
            b.quad(TRIM, [(c[0], c[1], z), p(k), p(k + 1), p(k + 2)], [cell(name, .5, .5), t(k), t(k + 1), t(k + 2)], UP, shade)
        else:
            b.quad(TRIM, [(c[0], c[1], z), p(k), p(k + 1), p(0)], [cell(name, .5, .5), t(k), t(k + 1), t(0)], UP, shade)


def column(lot, x, y, z, h, r=.55):
    for b, n in ((lot.near, 10), (lot.far, 5)):
        drum(b, (x, y), r, r * .86, z + .4, z + h - .6, "column", n, u=1)
        b.box(TRIM, (x, y, z + .2), (r * 1.3, 0, 0), (0, r * 1.3, 0), (0, 0, .2), lambda s, t: cell("stone", s * .3, t * .1), "xXyYZ")
        b.box(TRIM, (x, y, z + h - .3), (r * 1.35, 0, 0), (0, r * 1.35, 0), (0, 0, .3), lambda s, t: cell("gold", s, t), "xXyYz")
    C.block(x, y, 0, r, r, h)


def temple():
    """Haus der Erinnerung: Säulenhalle über der Treppe, dahinter ein Tor, darauf eine Kuppel."""
    x0, x1 = 111.0, 177.0
    lot = C.Lot()
    for k in range(10):
        x = 116.4 + k * (171.6 - 116.4) / 9
        if abs(x - 144) > 1:
            column(lot, x, 226.4, TERRACE, 9, .75)
    for b in (lot.near, lot.far):
        b.box(TRIM, (144, 231.6, 15.8), (33, 0, 0), (0, 8.6, 0), (0, 0, .8), lambda s, t: cell("stone", s, t * .15), "xXyYZz")
        b.box(TRIM, (144, 222.95, 16.1), (33, 0, 0), (0, .06, 0), (0, 0, .36), lambda s, t: cell("gold", s, t), "Y")
        a, c = np.array((111, 223.2, 16.6)), np.array((177, 223.2, 16.6))
        m = np.array((144, 223.2, 23.5))                      # Giebel
        b.quad(TRIM, [a, c, m], [cell("stone", *q) for q in ((0, 1), (1, 1), (.5, 0))], (0, -1, 0), 1)
        back = np.array((0, 17, 0.))
        b.quad(TRIM, [a, m, m + back, a + back], [cell("roof", *q) for q in ((0, 1), (1, 1), (1, 0), (0, 0))], None, 1, True)
        b.quad(TRIM, [m, c, c + back, m + back], [cell("roof", *q) for q in ((0, 1), (1, 1), (1, 0), (0, 0))], None, 1, True)
        b.quad(TRIM, [(140.6, 223.1, 16.9), (147.4, 223.1, 16.9), (147.4, 223.1, 21.6), (140.6, 223.1, 21.6)], [cell("crest", *q) for q in ((0, 1), (1, 1), (1, 0), (0, 0))], (0, -1, 0), 1.1)
        b.quad(TRIM, [(140, 239.9, TERRACE), (148, 239.9, TERRACE), (148, 239.9, TERRACE + 7), (140, 239.9, TERRACE + 7)], [cell("door", *q) for q in ((0, 1), (1, 1), (1, 0), (0, 0))], (0, -1, 0), 1)
        for x in (120, 130, 158, 168):
            b.quad(TRIM, [(x - 1.3, 239.85, TERRACE + 1), (x + 1.3, 239.85, TERRACE + 1), (x + 1.3, 239.85, TERRACE + 7), (x - 1.3, 239.85, TERRACE + 7)], [cell("banner", *q) for q in ((0, 1), (1, 1), (1, 0), (0, 0))], (0, -1, 0), 1.2)
        n = 16 if b is lot.near else 9
        z = SOIL + 20
        drum(b, (144, 255), 11, 11, z, z + 5, "column", n, u=4)
        r = 11.4
        for q in range(4):
            a0, a1 = q * math.pi / 8, (q + 1) * math.pi / 8
            drum(b, (144, 255), r * math.cos(a0), r * math.cos(a1), z + 5 + r * math.sin(a0), z + 5 + r * math.sin(a1), "gold", n, .2, .7)
    lot.covers.append((144, 231.6, 1, 0, 33, 8.6, 16.6))
    C.LOTS.append(lot)
    for x in (137, 151):
        GLOWS.append((x, 238, TERRACE + 3, 1.6))
    lot = C.Lot()                                            # Stufen: flache Kanten über der Schräge
    n = 16
    for k in range(n):
        y, z = RISE + (CREST - RISE) * k / n, SOIL + (TERRACE - SOIL) * (k + 1) / n + .02
        dy, dz = (CREST - RISE) / n, (TERRACE - SOIL) / n
        for b, m in ((lot.near, 1), (lot.far, 4)):
            if k % m:
                continue
            b.grid(TRIM, (117, y, z - dz * (1 if m == 1 else 1)), (54, 0, 0), (0, 0, dz), 9, 1, lambda s, t: cell("stone", s, .5 + t * .06), (0, -1, 0), lambda s, t: .80)
            b.grid(TRIM, (117, y, z), (54, 0, 0), (0, dy * m, dz * (m - 1)), 9, 1, lambda s, t: cell("stone", s, t * .1), (0, 0, 1), lambda s, t: 1.04)
    C.LOTS.append(lot)


def furniture():
    for x, y, yaw, kind in SITES:
        name = list(KINDS)[int(kind)]
        z = float(land(x, y))
        c, s = math.cos(yaw), math.sin(yaw)
        f, r = np.array([c, s, 0.]), np.array([-s, c, 0.])
        o = np.array([x, y, z])
        lot = C.Lot()
        pick = lambda n, a=0., b_=1., t0=0., t1=1.: (lambda u, t: cell(n, a + (b_ - a) * u, t0 + (t1 - t0) * t))
        both = lambda *a: [b.box(TRIM, *a) for b in (lot.near, lot.far)]
        if name == "LAMP":                                   # schlanker Stab, darauf eine Lichtkugel im Reif
            for b, n in ((lot.near, 6), (lot.far, 3)):
                drum(b, (x, y), .13, .07, z, z + 4.4, "gold", n)
            lot.near.box(TRIM, o + UP * .15, f * .32, r * .32, UP * .15, pick("stone", 0, .2, 0, .1), "xXyYZ")
            drum(lot.near, (x, y), .10, .24, z + 4.4, z + 4.6, "gold", 6)
            drum(lot.near, (x, y), .24, .0, z + 4.6, z + 4.95, "lit", 6, shade=2)
            C.block(x, y, 0, .16, .16, 4.5)
            sign((x, y, z + 4.7), (.8, 0), .8, (0, 1), DOT, (1, .80, .52), 8)
            GLOWS.append((x, y, z + 4.3, .9))
        elif name == "BENCH":
            both(o + UP * .46, f * 1.3, r * .32, UP * .06, pick("wood"), "xXyYZ")
            for q in (-1, 1):
                both(o + f * q + UP * .2, f * .12, r * .28, UP * .2, pick("stone", 0, .1, 0, .1), "xXyY")
            C.block(x, y, yaw, 1.3, .32, .5)
        elif name == "PLANTER":
            for b, n in ((lot.near, 8), (lot.far, 4)):
                drum(b, (x, y), .85, 1.15, z, z + .75, "stone", n, .1, .3)
                drum(b, (x, y), 1.17, 1.17, z + .62, z + .78, "gold", n)
                disc(b, (x, y), 1.1, z + .7, "hedge", n)
            C.block(x, y, 0, .95, .95, 1.6)
            TREES.append((0 if rng.random() < .35 else 8, x, y, z + .6, rng.uniform(0, 6.28), rng.uniform(.62, .85)))
        elif name == "FOUNTAIN":
            for b, n in ((lot.near, 14), (lot.far, 7)):
                drum(b, (x, y), 3.0, 3.0, z, z + .62, "stone", n, .1, .3, 2)
                drum(b, (x, y), 2.62, 2.62, z + .2, z + .62, "stone", n, .1, .3, 2, True)
                drum(b, (x, y), 3.06, 2.62, z + .62, z + .64, "gold", n)
                drum(b, (x, y), .34, .22, z + .2, z + 1.7, "column", max(n // 2, 4))
                drum(b, (x, y), .25, 1.05, z + 1.7, z + 2.05, "stone", max(n // 2, 4), .3, .5)
                disc(b, (x, y), 1.04, z + 2.03, "panel", max(n // 2, 4), .6)
            C.block(x, y, 0, 2.7, 2.7, .7)
        elif name == "PERGOLA":                               # vier Säulen, darüber Ranken; man geht hindurch
            for u in (-1, 1):
                for v in (-1, 1):
                    p = o + f * u * 3.6 + r * v * 2.6
                    column(lot, p[0], p[1], z, 3.6, .24)
            both(o + UP * 3.75, f * 4.4, r * 3.4, UP * .16, pick("hedge"), "xXyYZz")
        elif name == "COLUMN":                                # Ehrensäule mit Banner
            column(lot, x, y, z, 7, .5)
            for b in (lot.near, lot.far):
                q = 1 if x < 144 else -1
                a = [o + np.array((q * .75, v * .8, h)) for v, h in ((-1, 2.8), (1, 2.8), (1, 6.0), (-1, 6.0))]
                b.quad(TRIM, a, [cell("banner", *w) for w in ((0, 1), (1, 1), (1, 0), (0, 0))], None, 1.1, True)
            drum(lot.near, (x, y), .5, .0, z + 7, z + 8.2, "gold", 6)
        elif name == "OBELISK":
            for b in (lot.near, lot.far):
                drum(b, (x, y), .95, .55, z + .5, z + 7.5, "stone", 4, 0, 1)
                drum(b, (x, y), .55, 0, z + 7.5, z + 8.6, "gold", 4)
                b.box(TRIM, o + UP * .25, f * 1.1, r * 1.1, UP * .25, pick("stone", 0, .4, 0, .1), "xXyYZ")
            C.block(x, y, 0, .9, .9, 8)
            TREES.append((8, x + 2.0, y + .4, z, 1, .5)); TREES.append((8, x - 1.9, y - .5, z, 2, .55))
        elif name == "SHIELD":                                # tragbare Schutzwand, nach beiden Seiten schräg
            for b in (lot.near, lot.far):
                for q in (1, -1):
                    a = [o + f * u * 1.5 + r * q * v + UP * h for u, v, h in ((-q, -.45, 0), (q, -.45, 0), (q * .9, -.12, 1.12), (-q * .9, -.12, 1.12))]
                    b.quad(TRIM, a, [cell("panel", *w) for w in ((0, 1), (1, 1), (1, 0), (0, 0))], None, 1.0)
                b.box(TRIM, o + UP * .57, f * 1.4, r * .12, UP * .55, pick("steel"), "xXZ")
            C.block(x, y, yaw, 1.5, .36, 1.1)
        elif name == "STALL":
            both(o + r * -.5 + UP * .45, f * 1.3, r * .4, UP * .45, pick("wood"), "xXyY")
            both(o + r * -.5 + UP * .96, f * 1.35, r * .45, UP * .08, pick("goods"), "xXyYZ")
            for q in (-1, 1):
                both(o + f * 1.3 * q + r * -.9 + UP * 1.2, f * .05, r * .05, UP * 1.2, pick("wood", 0, .1), "xXyY")
            for b in (lot.near, lot.far):
                a = [o + f * u * 1.6 + r * v + UP * h for u, v, h in ((-1, -1.3, 2.25), (1, -1.3, 2.25), (1, .7, 2.75), (-1, .7, 2.75))]
                b.quad(TRIM, a, [cell("stripe", *q) for q in ((0, 1), (1, 1), (1, 0), (0, 0))], None, 1.0, True)
            C.block(x, y, yaw, 1.4, .6, 2.3)
        C.LOTS.append(lot)
    # Brüstungen am Kanal; auf der Allee bilden sie das Geländer der Brücke
    ends = ((70.5, 132.0), (156.0, 217.5))
    for x0, x1 in ends:
        for y in CANAL:
            out = 1 if y == CANAL[0] else -1
            for a in np.arange(x0, x1 - 1, 15.375):
                b_ = min(a + 15.375, x1)
                lot = C.Lot()
                for b in (lot.near, lot.far):
                    b.box(TRIM, ((a + b_) / 2, y - out * .3, SOIL + .45), ((b_ - a) / 2, 0, 0), (0, .16, 0), (0, 0, .45), lambda s, t: cell("stone", s, t * .1), "xXyYZ")
                    b.quad(TRIM, [(a, y, BED), (b_, y, BED), (b_, y, SOIL), (a, y, SOIL)] if out > 0 else [(b_, y, BED), (a, y, BED), (a, y, SOIL), (b_, y, SOIL)], [cell("stone", *q) for q in ((0, .6), (1, .6), (1, .4), (0, .4))], (0, out, 0), .7)
                if b_ < x1 - .1:
                    lot.near.box(TRIM, (b_, y - out * .3, SOIL + .6), (.32, 0, 0), (0, .32, 0), (0, 0, .6), lambda s, t: cell("gold", s, t), "xXyYZ")
                C.LOTS.append(lot)
            C.block((x0 + x1) / 2, y - out * .3, 0, (x1 - x0) / 2, .2, .95)
    for x, q in ((132.0, 1), (156.0, -1)):
        lot = C.Lot()
        for b in (lot.near, lot.far):
            b.box(TRIM, (x + q * .3, 103.5, SOIL + .45), (.16, 0, 0), (0, 4.8, 0), (0, 0, .45), lambda s, t: cell("stone", s, t * .1), "xXyYZ")
            b.quad(TRIM, [(x, 99, BED), (x, 108, BED), (x, 108, SOIL), (x, 99, SOIL)], [cell("black", *w) for w in ((0, 1), (1, 1), (1, 0), (0, 0))], (-q, 0, 0), .7, True)
        for y in CANAL:
            lot.near.box(TRIM, (x + q * .3, y, SOIL + .8), (.4, 0, 0), (0, .4, 0), (0, 0, .8), lambda s, t: cell("gold", s, t), "xXyYZ")
        C.LOTS.append(lot)
        C.block(x + q * .3, 103.5, 0, .2, 4.9, .95)
    for x in (70.5, 217.5):
        C.block(x, 103.5, 0, .2, 4.9, .95)
        lot = C.Lot()
        for b in (lot.near, lot.far):
            b.box(TRIM, (x - (.3 if x < 144 else -.3), 103.5, SOIL + .45), (.16, 0, 0), (0, 4.8, 0), (0, 0, .45), lambda s, t: cell("stone", s, t * .1), "xXyYZ")
        C.LOTS.append(lot)
    lot = C.Lot()                                            # Sockel und Mosaik der Statue
    for b, n in ((lot.near, 14), (lot.far, 7)):
        disc(b, (144, 184), 7.5, SOIL + .04, "mosaic", n)
        drum(b, (144, 184), 2.6, 2.4, SOIL, SOIL + .5, "stone", n, .1, .3, 2)
        drum(b, (144, 184), 2.0, 1.8, SOIL + .5, SOIL + 1.6, "stone", n, .2, .5, 2)
        drum(b, (144, 184), 1.86, 1.86, SOIL + 1.45, SOIL + 1.62, "gold", n)
        disc(b, (144, 184), 1.82, SOIL + 1.61, "stone", n)
        disc(b, (144, 184), 2.5, SOIL + .5, "stone", n)
    C.block(144, 184, 0, 1.9, 1.9, 9)
    C.LOTS.append(lot)
    pit()


def pit():
    """Die Grube: runder Sand, eine hohe Mauer, darüber drei Ränge, vier Tore."""
    cx, cy, R, sides = 252.0, 252.0, 13.5, 20
    for part in range(4):
        lot = C.Lot()
        for k in range(part * 5, part * 5 + 5):
            a, e = 2 * math.pi * k / sides, 2 * math.pi * (k + 1) / sides
            m = (a + e) / 2
            p = lambda q, r, z: np.array((cx + r * math.cos(q), cy + r * math.sin(q), z))
            n = np.array((-math.cos(m), -math.sin(m), 0))
            gate = k % 5 == 2
            for b in (lot.near, lot.far):
                b.quad(TRIM, [p(a, R, SOIL), p(e, R, SOIL), p(e, R, SOIL + 3.6), p(a, R, SOIL + 3.6)], [cell("steel", *q) for q in ((0, 1), (1, 1), (1, 0), (0, 0))], n, .8)
                if gate:
                    b.quad(TRIM, [p(a + .05, R - .05, SOIL), p(e - .05, R - .05, SOIL), p(e - .05, R - .05, SOIL + 2.7), p(a + .05, R - .05, SOIL + 2.7)], [cell("black", *q) for q in ((0, 1), (1, 1), (1, 0), (0, 0))], n, .5)
                    for q in range(6):
                        w = a + .06 + (e - a - .12) * q / 5
                        b.box(TRIM, p(w, R - .1, SOIL + 1.35), (.05, 0, 0), (0, .05, 0), (0, 0, 1.35), lambda s, t: cell("steel", s * .2, t), "xXyY", .9)
                z = SOIL + 3.6
                for q in range(3):
                    r0, r1 = R + q * 2.6, R + (q + 1) * 2.6
                    b.quad(TRIM, [p(a, r0, z), p(e, r0, z), p(e, r1, z), p(a, r1, z)], [cell("roof", *w) for w in ((0, 1), (1, 1), (1, 0), (0, 0))], UP, .7)
                    h = 1.3 if q < 2 else 6
                    b.quad(TRIM, [p(a, r1, z), p(e, r1, z), p(e, r1, z + h), p(a, r1, z + h)], [cell("stone" if q < 2 else "steel", *w) for w in ((0, 1), (1, 1), (1, 0), (0, 0))], n, .55)
                    z += 1.3
            q = p(m, R + .6, 0)
            C.block(q[0], q[1], m, .6, 2.4, 4)
        C.LOTS.append(lot)
    for k in range(6):
        a = k * math.pi / 3 + .3
        GLOWS.append((cx + 11 * math.cos(a), cy + 11 * math.sin(a), SOIL + 4, 3.0))


def garden():
    """Pflanzen: Palmen an der Allee, Büsche, Blumen und Farn auf dem Rasen."""
    def put(kind, x, y, s):
        i, j = int(x / CELL), int(y / CELL)
        if free[j, i] >= 0 and all(math.hypot(x - q[0], y - q[1]) > (3.6 if list(KINDS)[int(q[3])] in ("FOUNTAIN", "PERGOLA") else 1.3) for q in SITES):
            TREES.append((kind, x, y, float(land(x, y)), rng.uniform(0, 6.28), s))
    for y in np.arange(69, 150, 7.3):
        for x in (133.6, 154.4):
            if not 96 < y < 111 and not 84 < y < 93 and not 128 < y < 138 and not 114 < y < 124:
                put(0, x, y, rng.uniform(.85, 1.1))
    for x in (112.6, 175.4):
        for y in np.arange(153, 208, 7.5):
            put(0, x, y, rng.uniform(.8, 1.05))
    for _ in range(420):                                       # Beete im Garten, die Wege bleiben frei
        x, y = rng.uniform(112, 176), rng.uniform(19, 65)
        if abs(x - 144) < 5.5 or abs(y - 42) < 3 and abs(x - 144) < 24 or math.hypot(x - 144, y - 28) < 7 or min(abs(x - 120), abs(x - 168)) < 2.4:
            continue
        put(*[(8, x, y, rng.uniform(.35, .8)), (2, x, y, rng.uniform(.5, .9)), (7, x, y, rng.uniform(.4, .7)), (4, x, y, rng.uniform(.8, 1.2))][rng.choice(4, p=[.22, .26, .12, .40])])
    for x, y in ((114.5, 34), (113.6, 50), (128, 24), (160, 24), (174, 34), (173.6, 50), (126, 57), (162, 57), (128, 33), (160, 33)):
        put(0, x, y, rng.uniform(.95, 1.25))
    for x in np.arange(74, 130, 9.0):
        for q in (x, 288 - x):
            put(0 if rng.random() < .5 else 8, q, 96.2 + rng.uniform(-.4, .4), rng.uniform(.6, .9))
            put(8, q + 3, 111.4, rng.uniform(.5, .75))
    for y in np.arange(98, 170, 8.0):
        for x in (61.4, 226.6):
            put(8 if rng.random() < .6 else 0, x, y, rng.uniform(.5, .85))


# ------------------------------------------------------------- Zusammenbau

def bake(b):
    """Netz wie in make_city.py, aber mit fertigen Farben."""
    blob = struct.pack("<I", len(b.part))
    verts = 0
    for tex, (v, f) in sorted(b.part.items()):
        p, n = np.array([q[0] for q in v], float), np.array([q[2] for q in v], float)
        k = np.array([q[3] for q in v])[:, None]
        c = np.clip(k * lightAt(p, n), 0, 1)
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
    """Waffen, Gong, Horn der Fremden, Ketten; Schleifen für Frieden und Krieg. Alles errechnet."""
    r = np.random.default_rng(99)
    RATE = 11025
    T = lambda s: np.arange(int(RATE * s)) / RATE
    white = lambda t: r.standard_normal(len(t))
    fall = lambda t, at, l: np.where(t > at, np.exp(-np.maximum(t - at, 0) * l), 0)

    def cut(a, lo, hi):
        f = np.fft.rfftfreq(len(a), 1 / RATE)
        return np.fft.irfft(np.fft.rfft(a) / (1 + (lo / np.maximum(f, 1)) ** 4) / (1 + (f / hi) ** 4), len(a))

    def sweep(t, f0, f1, l):
        return np.sin(2 * np.pi * np.cumsum(f1 + (f0 - f1) * np.exp(-t * l)) / RATE)

    def save(name, a, goal, fade=.04):
        w = cut(a, 120, 5000)
        k = min(int(.12 * RATE), len(a))
        a = a * 10 ** (goal / 20) / np.sqrt(np.convolve(w * w, np.ones(k) / k, "valid").max())
        hot = np.abs(a) > .6
        a = np.where(hot, np.sign(a) * (.6 + .36 * np.tanh((np.abs(a) - .6) / .36)), a)
        if fade:
            n = int(fade * RATE)
            a[-n:] *= np.linspace(1, 0, n)
        d = np.rint(np.clip(a, -1, 1) * 32700).astype("<i2").tobytes()
        (A.OUT / f"{name}.wav").write_bytes(b"RIFF" + struct.pack("<I", 36 + len(d)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, RATE, RATE * 2, 2, 16) + b"data" + struct.pack("<I", len(d)) + d)

    def loop(a, x=.5):
        x = int(x * RATE)
        q, w = a[:-x].copy(), np.sqrt(np.linspace(0, 1, x))
        q[:x] = q[:x] * w + a[-x:] * w[::-1]
        return q

    t = T(.26)                                               # Impulsgewehr: trockener Schlag, singender Nachklang
    save("pulseshot", cut(white(t), 700, 4200) * np.exp(-t * 48) * 2.2 + sweep(t, 1500, 210, 26) * np.exp(-t * 17) * 1.2 + cut(white(t), 60, 320) * 5 * np.exp(-t * 26), -12)
    t = T(.34)
    save("sentryshot", cut(white(t), 300, 3800) * np.exp(-t * 30) * 2.2 + sweep(t, 620, 60, 22) * np.exp(-t * 11) * 1.8 + cut(white(t), 40, 220) * 9 * np.exp(-t * 15), -8)
    t = T(4.0)                                               # Gong des Rates
    save("gong", sum(np.sin(2 * np.pi * f * t + k) * np.exp(-t * l) * g for k, (f, l, g) in enumerate(((98, .7, 1), (163, .9, .8), (211, 1.2, .7), (297, 1.5, .5), (418, 2.2, .4), (590, 3, .3)))) * np.minimum(t * 60, 1), -11, .8)
    t = T(4.2)                                               # das Horn des Schiffs, tief und falsch
    ph = np.cumsum(58 * (1 + .10 * np.sin(np.pi * np.clip(t / 4.2, 0, 1))) + 1.2 * np.sin(2 * np.pi * 4.6 * t)) / RATE
    save("alienhorn", cut(np.tanh(2.4 * (np.sin(2 * np.pi * ph) + .8 * np.sin(2 * np.pi * ph * 1.498) + .5 * np.sin(2 * np.pi * ph * 3.02))), 50, 1500) * np.sin(np.pi * np.clip(t / 4.2, 0, 1)) ** .4, -7, .5)
    t = T(.8)
    save("chains", sum(np.sin(2 * np.pi * f * t) * fall(t, at, 34) for f, at in zip(r.uniform(1400, 4300, 16), np.sort(r.uniform(0, .5, 16)))) + cut(white(t), 1500, 5000) * .3 * sum(fall(t, at, 40) for at in (.02, .14, .31, .42)), -19)
    t = T(6.5)                                               # Frieden: Wind, Wasser, Stimmen, Vögel
    a = cut(white(t), 200, 900) * (.35 + .15 * np.sin(2 * np.pi * t / 6)) + cut(white(t), 1200, 3800) * .22 * (1 + .4 * np.sin(2 * np.pi * t / 1.5))
    for _ in range(26):
        at, f = r.uniform(0, 5.8), r.uniform(2100, 3600)
        w = np.where((t > at) & (t < at + .14), np.sin(np.pi * np.clip((t - at) / .14, 0, 1)), 0)
        a += np.sin(2 * np.pi * np.cumsum(f * (1 + .16 * np.sin(2 * np.pi * 21 * t))) / RATE) * w * r.uniform(.12, .4)
    for _ in range(12):
        at, l, f = r.uniform(0, 5.4), r.uniform(.25, .8), r.choice((130, 170, 210, 240))
        w = np.where((t > at) & (t < at + l), np.sin(np.pi * np.clip((t - at) / l, 0, 1)), 0)
        src = (2 * ((f * t) % 1) - 1) ** 3
        m = r.uniform(420, 900)
        a += (cut(src, m * .8, m * 1.2) + .6 * cut(src, m * 2.1, m * 2.7)) * w * r.uniform(.4, 1)
    save("ringair", loop(a), -23, 0)
    a = cut(white(t), 60, 420) * 1.6 * (1 + .4 * np.sin(2 * np.pi * t / 3)) + cut(white(t), 400, 1500) * .3      # Krieg: Feuer, fernes Grollen, Schreie
    for _ in range(12):
        a += cut(white(t), 40, 260) * fall(t, r.uniform(0, 5.6), r.uniform(2.5, 7)) * r.uniform(2, 6)
    for _ in range(18):
        a += cut(white(t), 600, 3000) * fall(t, r.uniform(0, 6.1), 26) * r.uniform(.6, 1.6)
    save("ringwar", loop(a), -19, 0)


def main():
    ground_textures()
    facades()
    trim()
    sky_sheet()
    things()
    if (A.ART / "crowd9.png").exists():
        A.texture("crowd9", Image.open(A.ART / "crowd9.png").convert("RGBA"), 1, vq=True)
        A.texture("near9", Image.open(A.ART / "crowd9n.png").convert("RGBA"), 1, vq=True)
    sounds()
    lots()
    furniture()
    temple()
    for k in range(len(HOUSES)):
        build(k)
    garden()
    print(f"{len(HOUSES)} Häuser, {len(SIGNS)} Lichter, {len(TREES)} Pflanzen")

    ax = np.arange(N + 1) * CELL
    X, Y = np.meshgrid(ax, ax)
    Z = land(X, Y)
    p = np.stack([X, Y, Z + .05], -1).reshape(-1, 3)
    c = lightAt(p, np.tile(UP, (len(p), 1))).reshape(N + 1, N + 1, 3)
    for kind, x, y, z, rot, s in TREES:                       # Schattenflecken unter den Pflanzen
        size, h, k = {0: (2.3, 6.5, .62), 8: (1.5, 1.4, .5), 7: (1.2, 1, .35)}.get(kind, (0, 0, 0))
        if not size or z > TERRACE + 1:
            continue
        d = np.hypot(X - x + SUN[0] / SUN[2] * h * s * .8, Y - y + SUN[1] / SUN[2] * h * s * .8)
        c *= 1 - (k * smooth(size * s * 1.25, size * s * .3, d))[..., None]
    inside = lambda a, v: np.max([a[np.clip((Y / CELL).astype(int) - dj, 0, N - 1), np.clip((X / CELL).astype(int) - di, 0, N - 1)] == v for dj in (0, 1) for di in (0, 1)], 0)
    lawn = np.where(inside(free, 3), 1.0, 0.0)
    way = (np.abs(X - 144) < 4.4) | ((np.abs(Y - 42) < 2.2) & (np.abs(X - 144) < 22)) | (np.hypot(X - 144, Y - 28) < 6.4) | (np.abs(np.abs(X - 144) - 24) < 1.4)
    lawn = np.where(way, 0, lawn)
    arena = np.hypot(X - 252, Y - 252) < 16
    c = np.where(arena[..., None], np.array((.80, .50, .34)) * (.75 + .5 * noise(256, 12, 990, 4)[:N + 1, :N + 1])[..., None], c)
    c *= (.93 + .14 * noise(256, 9, 991, 4)[:N + 1, :N + 1])[..., None]
    c = np.clip(c, 0, 1)
    glow = {}
    light_ = sunlit(np.array([(q[1], q[2], q[3] + 1.5) for q in TREES]), np.tile(UP, (len(TREES), 1)), 1)
    for q, l in zip(TREES, light_):
        glow[int(q[2] / CELL), int(q[1] / CELL)] = .56 + .44 * l
    A.write_map("ring", Z, c, c, lawn, np.zeros_like(Z), np.zeros_like(Z), TREES, lambda kind, j, i: glow[j, i])

    # Wegenetz
    gx, gy = np.meshgrid((np.arange(N) + .5) * CELL, (np.arange(N) + .5) * CELL)
    best = np.full(gx.shape, 9.0)
    for x, y, co, si, a, b, h, t in C.BLOCKS:
        u, v = np.abs((gx - x) * co + (gy - y) * si) - a, np.abs((gy - y) * co - (gx - x) * si) - b
        best = np.minimum(best, np.hypot(np.maximum(u, 0), np.maximum(v, 0)) + np.minimum(np.maximum(u, v), 0))
    dry = land(gx, gy) > 1.5
    open_ = (free >= 0) & (best > .5) & dry
    seen = np.zeros_like(open_)
    todo = [(int(75 / CELL), int(144 / CELL)), (int(252 / CELL), int(252 / CELL))]
    for q in todo:
        seen[q] = True
    while todo:
        j, i = todo.pop()
        for dj, di in ((0, 1), (1, 0), (0, -1), (-1, 0)):
            a, b = j + dj, i + di
            if 0 <= a < N and 0 <= b < N and open_[a, b] and not seen[a, b]:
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
    (A.OUT / "ring.dat").write_bytes(data)
    for k in range(3):                                      # das Mutterschiff aus Kapitel 7; seine Hülle liegt hier auf dem Platz des Schildes
        d, at = bytearray((A.OUT / f"mother{k}.msh").read_bytes()), 8
        for _ in range(struct.unpack_from("<I", d, 4)[0]):
            tex, _, points, tris = struct.unpack_from("<4I", d, at)
            if tex == 17:
                struct.pack_into("<I", d, at, 16)
            at += 16 + points * 24 + ((tris & 0x7fffffff) * 2 if tris >> 31 else tris * 6)
            at = (at + 3) & ~3
        (A.OUT / f"mothr9{k}.msh").write_bytes(d)
    (A.OUT / "signs9.dat").write_bytes(struct.pack("<4sI", b"SPN1", len(SIGNS)) + b"".join(SIGNS))
    print(f"Ringstadt: {len(C.LOTS)} Bauten, {len(C.BLOCKS)} Kästen, {count[0]} Punkte nah, {count[1]} fern, {len(data) // 1024} KB, begehbar {int(seen.sum())} Zellen")
    im = np.where((free >= 0)[..., None], c[:N, :N] * np.where(lawn[:N, :N, None] > .5, (.5, .8, .3), 1), (crown / 60)[..., None] * np.array((.7, .8, 1)))
    im = np.where((seen | ~(free >= 0))[..., None], im, (1, 0, 1))
    rgb(im[::-1]).resize((960, 960), Image.NEAREST).save(A.PREVIEW / "ringplan.png")


if __name__ == "__main__":
    main()
