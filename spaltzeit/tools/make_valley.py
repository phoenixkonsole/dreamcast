#!/usr/bin/env python3
"""Karte von Kapitel 2: Tal mit Pfad, Jagdlager, Dorf und Platz vor der Pyramide.

    python3 tools/make_valley.py romdisk

Orte stehen in src/valley.h und werden von dort gelesen. Schreibt valley.bin
und die Schattenkarte shadow2.tex. Die Pyramide selbst baut tools/make_pyramid.py.
"""
import math
import re
from pathlib import Path

import numpy as np

import make_assets as A
from make_assets import CELL, N, SIZE, hat, noise, path_distance, smooth

rng = np.random.default_rng(1487)
A.PREVIEW = A.OUT.parent / "preview"
text = (Path(__file__).resolve().parents[1] / "src" / "valley.h").read_text()


def rows(name):
    body = re.search(rf"\b{name}\[\] = \{{(.*?)\}};", text, re.S)[1]
    return [[float(v.strip(" f")) for v in r.split(",") if v.strip() not in ("", "true", "false")] for r in re.findall(r"\{([^{}]+)\}", body)]


TRAIL, SITES = rows("TRAIL"), rows("SITES")
ARRIVAL, CAMP, VILLAGE = ([float(v) for v in re.search(rf"\b{n}\{{([\d., f]+)\}}", text)[1].replace("f", "").split(",")] for n in ("ARRIVAL", "CAMP", "VILLAGE"))
PX, PY, BASE, TOP, HIGH, TIERS, STAIR, FOOT, FLOOR = (float(v.strip(" f")) for v in re.search(r"PYRAMID\{([^}]+)\}", text)[1].split(","))


def mound(X, Y):
    """Höhe der Pyramide wie Mound::at in src/world.cpp."""
    d = np.maximum(np.abs(X - PX), np.abs(Y - PY))
    half = [BASE - (BASE - TOP) * k / (TIERS - 1) for k in range(int(TIERS))]
    k = sum((d < h).astype(int) for h in half)
    z = np.where(d < BASE, FLOOR + k * HIGH / TIERS, -100)
    slope = HIGH / (PY - TOP - FOOT)
    stair = (np.abs(X - PX) < STAIR) & (Y > FOOT) & (Y < PY)
    return np.where(stair, np.maximum(z, FLOOR + np.minimum((Y - FOOT) * slope, HIGH)), z)


def terrain():
    ax = np.arange(N + 1) * CELL
    X, Y = np.meshgrid(ax, ax)
    f = lambda period, seed, o=4: noise(256, period, seed, o)[:N + 1, :N + 1]
    n1, n2, n3 = f(6, 91), f(16, 92), f(40, 93, 2)
    trail = path_distance(X, Y, TRAIL)
    H = 4.5 + (n1 - .5) * 7 + (n2 - .5) * 2.6 + (n3 - .5) * .6
    # Talflanken: links und rechts steigt es an, hinten ragt ein Kessel auf
    side = np.abs(X - 240) + (n1 - .5) * 40
    H += smooth(105, 215, side) * (24 + 16 * n2)
    edge = np.minimum(np.minimum(X, SIZE - X), np.minimum(Y, SIZE - Y)) + (n1 - .5) * 20
    H += smooth(34, 0, edge) * (10 + 9 * n2)
    soft = H.copy()
    for _ in range(40):
        p = np.pad(soft, 1, mode="edge")
        soft = (p[:-2, 1:-1] + p[2:, 1:-1] + p[1:-1, :-2] + p[1:-1, 2:]) / 4
    w = smooth(10, 3, trail)
    H = np.maximum(H * (1 - w) + soft * w, 1.2)
    for (x, y), r, z in ((ARRIVAL, 9, None), (CAMP, 13, None), (VILLAGE, 37, 3.4)):
        w = smooth(r + 13, r, np.hypot(X - x, Y - y))
        z = z or soft[int(y / CELL), int(x / CELL)]
        H = H * (1 - w) + (z + (n3 - .5) * .22) * w
    out = np.maximum(np.maximum(np.abs(X - PX) - BASE, np.abs(Y - PY) - BASE), 0)
    out = np.minimum(out, np.hypot((X - PX) / 1.3, Y - FOOT + 4))
    w = smooth(24, 9, out)
    H = H * (1 - w) + FLOOR * w
    H[np.maximum(np.abs(X - PX), np.abs(Y - PY)) < BASE - 3] = FLOOR - 1.5       # unter der Pyramide, dort sieht es keiner
    return X, Y, H, trail, out, n1, n2, n3


def plants(X, Y, H, trail, out, n1, n2):
    gy, gx = np.gradient(H, CELL)
    slope = np.hypot(gx, gy)
    objs, trunks = [], []
    homes = np.min([np.hypot(X - s[0], Y - s[1]) for s in SITES], axis=0)
    camp, village, start = (np.hypot(X - p[0], Y - p[1]) for p in (CAMP, VILLAGE, ARRIVAL))
    dry = (slope < .85) & (H > .6)
    wild = dry & (trail > 4.4) & (village > 36) & (camp > 14) & (out > 13) & (homes > 6) & (start > 8)

    def scatter(count, kind, ok, gap, lo, hi, solid):
        placed = tries = 0
        while placed < count and tries < count * 30:
            tries += 1
            x, y = rng.uniform(8, SIZE - 8, 2)
            j, i = int(y / CELL + .5), int(x / CELL + .5)
            if not ok[j, i] or (solid and any((x - a) ** 2 + (y - b) ** 2 < gap * gap for a, b in trunks)):
                continue
            if solid:
                trunks.append((x, y))
            objs.append((kind, x, y, hat(H, x, y), rng.uniform(0, 2 * math.pi), rng.uniform(lo, hi)))
            placed += 1

    near = trail < 28
    # Sichtschneise: vom Dorf aus steht die Pyramide frei
    lane = (np.abs(X - 246) < 26) & (Y > 236)
    scatter(46, 6, wild & (trail > 9) & ~lane, 13, .75, 1.0, True)
    scatter(1150, 1, wild & ~lane & (n2 > .24), 4.4, .7, 1.15, True)
    scatter(60, 0, dry & (village > 24) & (village < 48) & (homes > 6) & (trail > 5) & (out > 12), 5, .8, 1.2, True)
    scatter(130, 0, wild & ~lane, 5, .7, 1.2, True)
    scatter(110, 10, wild & near & (trail < 12) & (Y < 200), 3.2, .8, 1.2, True)
    scatter(90, 5, wild & near, 3, .7, 1.2, True)
    scatter(30, 9, wild & near & (trail > 6), 6, .8, 1.1, True)
    scatter(90, 3, dry & (trail > 4) & (homes > 4) & (village > 26) & (out > 6) & (camp > 9), 3, .5, 1.4, True)
    scatter(1400, 8, wild & near & (trail > 5) & (trail < 14), 0, .8, 1.3, False)
    scatter(2300, 8, wild & (n1 > .36), 0, .7, 1.3, False)
    scatter(1300, 7, wild & near & (trail > 4.8), 0, .7, 1.4, False)
    scatter(700, 7, wild & (n1 > .4), 0, .7, 1.4, False)
    # Deckung im Dorf: Inseln aus hohem Gras und Farn, dazwischen offene Plätze
    grass = (village < 40) & (homes > 2.6) & (n2 > .50) & (trail > 1.6)
    scatter(420, 4, grass, 0, .9, 1.5, False)
    scatter(170, 2, grass, 0, .8, 1.3, False)
    low = dry & (trail > 2.4) & (homes > 3) & (camp > 7) & (out > 5)
    scatter(2300, 2, low & near & (village > 34), 0, .7, 1.4, False)
    scatter(1500, 4, low & near & (village > 34), 0, .7, 1.3, False)
    scatter(500, 4, dry & (out > 4) & (out < 20) & (homes > 3) & (trail > 3), 0, .7, 1.2, False)
    return objs


def main():
    X, Y, H, trail, out, n1, n2, n3 = terrain()
    objs = plants(X, Y, H, trail, out, n1, n2)
    models = {n: raw_mesh(n) for n in ("palm", "tree", "giant", "boulder", "broadleaf", "shrub", "horsetail", "log")}
    sun, up = A.light(H, objs)
    # Die Pyramide wirft ihren Schatten nach +x, +y
    ax = np.arange(N + 1) * CELL
    shade = np.zeros_like(H)
    for t in np.arange(1, 60, 1.5):
        x, y, z = X + A.SUN[0] / A.SUN[2] * t, Y + A.SUN[1] / A.SUN[2] * t, H + t
        shade = np.maximum(shade, (mound(x, y) > z) * 1.0)
    cast = A.shadow_map(objs, models, H, "shadow2", None, lambda x, y, z: mound(x, y) > z)
    sun = sun * (1 - .8 * shade)
    village, camp = np.hypot(X - VILLAGE[0], Y - VILLAGE[1]), np.hypot(X - CAMP[0], Y - CAMP[1])
    grass = smooth(1.4, 4.6, trail + (n3 - .5) * 3) * (.30 + .70 * smooth(16, 36, village + (n2 - .5) * 34)) * (.3 + .7 * smooth(6, 15, camp + (n2 - .5) * 8)) * smooth(.62, .82, up)
    grass *= .25 + .75 * smooth(3, 13, out + (n2 - .5) * 12)
    rock = smooth(.84, .68, up)
    grass *= 1 - rock
    dirt = np.array([.72, .52, .34])
    amb, key = np.array([.36, .38, .44]), np.array([1.05, .80, .50])          # später Nachmittag
    lightc = np.clip((amb * (.55 + .45 * up)[..., None] + key * sun[..., None]) * (1 + (n2 - .5)[..., None] * .5), 0, 1.25)
    A.write_map("valley", H, np.clip(dirt * lightc, 0, 1), np.clip(lightc, 0, 1), grass, rock, cast, objs,
                lambda kind, j, i: float(np.clip(.40 + .75 * sun[j, i] * (1 - .55 * cast[j, i]), 0, 1)) if kind not in (0, 1, 5, 6) else float(np.clip(.62 + .5 * n1[j, i], 0, 1)))


def raw_mesh(name):
    """Pflanze aus make_assets neu bauen, ohne die Datei zu ändern."""
    return MODELS[name]


if __name__ == "__main__":
    keep, A.save_mesh = A.save_mesh, lambda name, parts: parts
    from PIL import Image
    A.SHEETS = {k: np.asarray(Image.open(A.PREVIEW / f"{n}.png").convert("RGBA")) for k, n in
                ((A.ROCK, "rock"), (A.BARK, "bark"), (A.FOLIAGE, "foliage"), (A.METAL, "metal"), (A.FOLIAGE2, "foliage2"), (A.THINGS, "things"))}
    MODELS = {"palm": A.palm(), "tree": A.tree(), "giant": A.giant(), "broadleaf": A.broadleaf(), "log": A.log(), "bamboo": A.bamboo(), "boulder": A.boulder()}
    A.small_plants(MODELS)
    main()
