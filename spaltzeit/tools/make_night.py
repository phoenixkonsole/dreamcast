#!/usr/bin/env python3
"""Karte des Vorspiels: Dorf an Reisfeldern, Pfad durch den Dschungel, Lichtung.

    python3 tools/make_night.py romdisk

Orte stehen in src/night.h und werden von dort gelesen. Licht: Mond, dazu
kommen im Spiel die Feuer.
"""
import math
import re
from pathlib import Path

import numpy as np

import make_assets as A
from make_assets import CELL, N, SIZE, SUN, hat, noise, path_distance, smooth

rng = np.random.default_rng(1911)
A.PREVIEW = A.OUT.parent / "preview"
text = (Path(__file__).resolve().parents[1] / "src" / "night.h").read_text()


def rows(name):
    body = re.search(rf"\b{name}\[\] = \{{(.*?)\}};", text, re.S)[1]
    return [[float(v.strip(" f")) for v in r.split(",") if v.strip()] for r in re.findall(r"\{([^{}]+)\}", body)]


TRAIL, FLIGHT, CAMP, FIELDS, SITES = (rows(n) for n in ("TRAIL", "FLIGHT", "CAMP", "FIELDS", "SITES"))
VILLAGE, LZ = ([float(v) for v in re.search(rf"\b{n}\{{([\d., ]+)\}}", text)[1].split(",")] for n in ("VILLAGE", "LZ"))


def terrain():
    ax = np.arange(N + 1) * CELL
    X, Y = np.meshgrid(ax, ax)
    f = lambda period, seed, o=4: noise(256, period, seed, o)[:N + 1, :N + 1]
    n1, n2, n3 = f(6, 81), f(16, 82), f(40, 83, 2)
    H = 3.0 + (n1 - .5) * 5 + (n2 - .5) * 2.2 + (n3 - .5) * .6
    edge = np.minimum(np.minimum(X, SIZE - X), np.minimum(Y, SIZE - Y)) + (n1 - .5) * 22
    H += smooth(34, 0, edge) * (9 + 8 * n2)
    trail = path_distance(X, Y, TRAIL)
    soft = H.copy()
    for _ in range(30):
        p = np.pad(soft, 1, mode="edge")
        soft = (p[:-2, 1:-1] + p[2:, 1:-1] + p[1:-1, :-2] + p[1:-1, 2:]) / 4
    w = smooth(9, 2.5, trail)
    H = np.maximum(H * (1 - w) + soft * w, .7)
    for (x, y), r in ((VILLAGE, 40), (LZ, 19)):
        w = smooth(r + 12, r, np.hypot((X - x) / 1.15, Y - y))
        H = H * (1 - w) + (2.2 + (n3 - .5) * .25) * w
    # Reisfelder: flaches Wasser, dazwischen Dämme
    field = np.zeros_like(H)
    for x, y, a, b in FIELDS:
        field = np.maximum(field, smooth(1.12, .96, np.hypot((X - x) / a, (Y - y) / b)))
    i, j = np.meshgrid(np.arange(N + 1), np.arange(N + 1))
    dike = ((i + (j // 5) * 3) % 7 == 0) | (j % 5 == 0)
    H = H * (1 - field) + np.where(dike, .40, -.28) * field
    return X, Y, H, trail, field, dike, n1, n2, n3


def plants(X, Y, H, trail, field, dike, n1, n2):
    gy, gx = np.gradient(H, CELL)
    slope = np.hypot(gx, gy)
    objs, trunks = [], []
    homes = np.min([np.hypot(X - s[0], Y - s[1]) for s in SITES], axis=0)
    camp = np.min([np.hypot(X - c[0], Y - c[1]) for c in CAMP], axis=0)
    village, lz = np.hypot((X - VILLAGE[0]) / 1.2, Y - VILLAGE[1]), np.hypot(X - LZ[0], Y - LZ[1])
    fly = path_distance(X, Y, [f[:2] for f in FLIGHT])
    dry = (field < .05) & (slope < .8) & (H > .6)
    wild = dry & (trail > 4.2) & (village > 38) & (lz > 21) & (camp > 13) & (homes > 7)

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

    near = trail < 26
    scatter(60, 6, wild & (trail > 7) & (fly > 13), 12, .75, 1.0, True)
    scatter(150, 10, wild & near & (trail < 11), 3.0, .8, 1.2, True)          # Bambus säumt den Pfad
    scatter(170, 10, wild & (n2 > .52), 3.4, .7, 1.25, True)
    scatter(1300, 1, wild & (n2 > .24), 4.0, .7, 1.15, True)
    scatter(26, 0, dry & (village > 16) & (village < 46) & (homes > 6) & (trail > 4), 4.5, .8, 1.15, True)
    scatter(110, 0, wild, 5, .7, 1.2, True)
    scatter(26, 9, wild & near & (trail > 6), 6, .8, 1.1, True)
    scatter(40, 3, wild, 3, .5, 1.3, True)
    scatter(1500, 8, wild & near & (trail > 5) & (trail < 13), 0, .8, 1.3, False)
    scatter(2900, 8, wild & (n1 > .36), 0, .7, 1.3, False)
    scatter(1500, 7, wild & near & (trail > 4.6), 0, .7, 1.4, False)
    scatter(900, 7, wild & (n1 > .4), 0, .7, 1.4, False)
    low = dry & (trail > 2.4) & (homes > 4) & (camp > 6)
    scatter(2600, 2, low & near & (village > 34) & (lz > 14), 0, .7, 1.4, False)
    scatter(1500, 4, low & (near | (village < 46)), 0, .7, 1.3, False)
    scatter(1500, 4, (field > .9) & ~dike, 0, .7, 1.0, False)                 # Reis
    return objs


def main():
    X, Y, H, trail, field, dike, n1, n2, n3 = terrain()
    objs = plants(X, Y, H, trail, field, dike, n1, n2)
    gy, gx = np.gradient(H, CELL)
    nrm = np.dstack([-gx, -gy, np.ones_like(H)])
    nrm /= np.linalg.norm(nrm, axis=2, keepdims=True)
    lit = np.clip(nrm @ SUN, 0, 1)
    shade = np.zeros_like(H)
    ax = np.arange(N + 1)
    for kind, x, y, _, _, s in objs:
        if kind in (0, 1, 6, 10):
            r, cx, cy = {0: 1.2, 1: 2.4, 6: 3.4, 10: 1.6}[kind] * s, x / CELL, y / CELL
            i, j = slice(max(0, int(cx) - 4), int(cx) + 6), slice(max(0, int(cy) - 4), int(cy) + 6)
            shade[j, i] += .24 * np.exp(-((ax[i][None] - cx) ** 2 + (ax[j][:, None] - cy) ** 2) / (r * r))
    moon = lit * np.exp(-shade)
    light = np.array([.17, .22, .31]) * (.8 + .4 * n2[..., None]) + np.array([.20, .26, .34]) * moon[..., None]
    village, lz = np.hypot((X - VILLAGE[0]) / 1.2, Y - VILLAGE[1]), np.hypot(X - LZ[0], Y - LZ[1])
    grass = smooth(1.4, 4.0, trail + (n3 - .5) * 3) * smooth(20, 38, village + (n2 - .5) * 16) * (.45 + .55 * smooth(8, 20, lz)) * (1 - field * .7)
    grass[grass < .08] = 0
    dirt = np.array([.80, .66, .47])
    mud = 1 - .45 * field[..., None]
    A.write_map("night", H, np.clip(dirt * light * 1.25 * mud, 0, 1), np.clip(light * 1.1, 0, 1), grass, np.zeros_like(H), np.zeros_like(H), objs,
                lambda kind, j, i: float(np.clip(.55 + .45 * moon[j, i] + .2 * (n1[j, i] - .5), 0, 1)))


if __name__ == "__main__":
    main()
