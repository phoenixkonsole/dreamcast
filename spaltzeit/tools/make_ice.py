#!/usr/bin/env python3
"""Karte von Kapitel 3: zugefrorener See, zwei Lager, Winterwald, Hügel der Burg.

    python3 tools/make_ice.py romdisk

Orte stehen in src/ice.h und werden von dort gelesen. Schreibt ice.bin und die
Schattenkarte shadow3.tex. Die Bodenschicht ist hier Eis, die Grasschicht Schnee.
"""
import math
import re
from pathlib import Path

import numpy as np
from PIL import Image

import make_assets as A
from make_assets import CELL, N, SIZE, hat, noise, path_distance, smooth

rng = np.random.default_rng(537)
A.PREVIEW = A.OUT.parent / "preview"
text = (Path(__file__).resolve().parents[1] / "src" / "ice.h").read_text()


def rows(name):
    body = re.search(rf"\b{name}\[\] = \{{(.*?)\}};", text, re.S)[1]
    return [[float(v.strip(" f")) for v in r.split(",") if v.strip()] for r in re.findall(r"\{([^{}]+)\}", body)]


def spot(n):
    return [float(v) for v in re.search(rf"\b{n}\{{([\d., f]+)\}}", text)[1].replace("f", "").split(",")]


TRAIL, SITES = rows("TRAIL"), rows("SITES")
LAKE, REACH, RING, CASTLE = spot("LAKE"), spot("REACH"), spot("RING"), spot("CASTLE")
LOOK = TRAIL[-1]
THIN = (200, 225, 280, 265)


def terrain():
    ax = np.arange(N + 1) * CELL
    X, Y = np.meshgrid(ax, ax)
    f = lambda period, seed, o=4: noise(256, period, seed, o)[:N + 1, :N + 1]
    n1, n2, n3 = f(6, 191), f(16, 192), f(40, 193, 2)
    trail = path_distance(X, Y, TRAIL)
    e = np.hypot((X - LAKE[0]) / REACH[0], (Y - LAKE[1]) / REACH[1])
    shore = (e - 1) * 90                                   # grob Meter bis zum Ufer
    H = smooth(0, 14, shore + (n2 - .5) * 6) * 2.4 + smooth(18, 95, shore + (n1 - .5) * 30) * (11 + 9 * n1) + smooth(4, 26, shore) * (n2 - .5) * 3
    edge = np.minimum(np.minimum(X, SIZE - X), np.minimum(Y, SIZE - Y)) + (n1 - .5) * 24
    H += smooth(52, 4, edge) * (12 + 16 * n2)
    # Senke zwischen Aussichtspunkt und Burg, dahinter steigt der Burghügel auf
    dale = path_distance(X, Y, [(150, 40), (236, 62), (330, 84)])
    H = H * (1 - .85 * smooth(34, 12, dale))
    hill = np.hypot(X - CASTLE[0], Y - CASTLE[1])
    w = smooth(44, 21, hill)
    H = H * (1 - w) + 17.5 * w
    soft = H.copy()
    for _ in range(50):
        p = np.pad(soft, 1, mode="edge")
        soft = (p[:-2, 1:-1] + p[2:, 1:-1] + p[1:-1, :-2] + p[1:-1, 2:]) / 4
    w = smooth(12, 4, trail)
    H = H * (1 - w) + soft * w
    w = smooth(17, 8, np.hypot(X - LOOK[0], Y - LOOK[1]))
    H = H * (1 - w) + 13.5 * w
    camp = np.full_like(H, 99)
    for s in SITES:
        d = np.hypot(X - s[0], Y - s[1])
        camp = np.minimum(camp, d)
    for (x, y), r, z in ((RING, 24, 2.1), ((212, 204), 16, 2.1), ((272, 206), 20, 2.1), ((240, 392), 40, 2.0)):
        w = smooth(r + 12, r, np.hypot(X - x, (Y - y) * 1.7))
        H = H * (1 - w) + (z + (n3 - .5) * .22) * w
    ramp = smooth(0, 9, shore)
    H *= ramp                                              # sanftes Ufer
    H += smooth(-3, 12, shore) * (n3 - .5) * .35 * smooth(1.5, 5, trail)
    ice = shore < 0
    H[ice] = 0
    thin = (X > THIN[0] + .1) & (X < THIN[2] - .1) & (Y > THIN[1] + .1) & (Y < THIN[3] - .1)
    assert shore[(X >= THIN[0]) & (X <= THIN[2]) & (Y >= THIN[1]) & (Y <= THIN[3])].max() < 0, "dünnes Eis reicht bis an Land"
    H[thin] = -2.4                                         # darüber liegen die Schollen, siehe src/render.cpp
    return X, Y, H, trail, shore, camp, hill, dale, thin, n1, n2, n3


def plants(X, Y, H, trail, shore, camp, hill, n1, n2):
    gy, gx = np.gradient(H, CELL)
    slope = np.hypot(gx, gy)
    objs, trunks = [], []
    # Sichtschneise vom Aussichtspunkt zur Burg
    ax, ay, bx, by = *LOOK, *CASTLE
    dx, dy = bx - ax, by - ay
    t = ((X - ax) * dx + (Y - ay) * dy) / (dx * dx + dy * dy)
    lane = (t > -.02) & (np.abs((X - ax) * dy - (Y - ay) * dx) / math.hypot(dx, dy) < 8 + 26 * np.clip(t, 0, 1)) & (t < 1.1)
    land = (shore > 3) & (slope < 1.1)
    wild = land & (trail > 4.6) & (camp > 6.5) & (hill > 30) & ~((np.hypot((X - RING[0]) / 1.25, Y - RING[1]) < 24) | (np.hypot((X - 240) / 1.7, Y - 392) < 22))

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

    near = trail < 30
    scatter(90, 11, wild & (shore < 16) & ~lane, 4.2, .7, 1.15, True)           # Waldrand am See
    scatter(300, 11, wild & near & ~lane, 3.6, .65, 1.25, True)
    scatter(1250, 11, wild & ~lane & (n2 > .26), 4.2, .7, 1.35, True)
    scatter(60, 11, wild & lane & (H < 9), 6, .5, .8, True)                    # niedrige in der Senke
    scatter(30, 12, wild & near, 6, .8, 1.15, True)
    scatter(40, 12, land & (shore < 14) & (camp > 7) & (trail > 5), 7, .7, 1.1, True)
    scatter(60, 13, wild & near & (trail > 5), 5, .5, 1.1, True)
    scatter(90, 13, wild, 5, .7, 1.7, True)
    scatter(34, 13, (shore > 1) & (shore < 7) & (trail > 6) & (camp > 5), 6, .35, .8, True)
    scatter(700, 14, (shore > .5) & (shore < 9) & (trail > 3) & (camp > 2.5), 0, .7, 1.3, False)
    scatter(700, 14, land & near & (trail > 2.6) & (camp > 3), 0, .6, 1.2, False)
    return objs


def main():
    X, Y, H, trail, shore, camp, hill, dale, thin, n1, n2, n3 = terrain()
    objs = plants(X, Y, H, trail, shore, camp, hill, n1, n2)
    models = {"fir": MODELS["fir"], "snag": A.mesh_of("snag2"), "crag": A.mesh_of("crag2")}
    sun, up = A.light(np.maximum(H, 0), objs)
    cast = A.shadow_map(objs, models, H, "shadow3", None)
    amb, key = np.array([.60, .69, .84]), np.array([.62, .50, .36])            # tiefe Wintersonne, blaues Himmelslicht
    lightc = np.clip((amb * (.62 + .38 * up)[..., None] + key * sun[..., None]) * (1 + (n2 - .5)[..., None] * .18), 0, 1.2)
    # Schneewehen auf dem Eis, am Weg und in den Lagern zertreten
    drift = smooth(.50, .66, n1 * .45 + n2 * .55 + (n3 - .5) * .10)
    snow = np.where(shore < 0, drift * .85, 1.0) + smooth(-7, 0, shore) * smooth(.35, .55, n2)
    snow = np.clip(snow, 0, 1)
    worn = smooth(3.4, 1.0, trail + (n3 - .5) * 2) * .35 + smooth(5, 2, camp) * .3
    mud = np.array([.50, .43, .36])
    trodden = np.clip(worn * (shore > 0), 0, .6)[..., None]
    top = lightc * (1 - trodden) + lightc * mud * 1.25 * trodden
    rock = smooth(.80, .62, up)
    snow = np.maximum(snow, rock)                              # Fels liegt über dem Schnee, nicht über Eis
    A.write_map("ice", H, np.clip(lightc * np.array([.80, .90, .96]), 0, 1), np.clip(top, 0, 1), snow, rock, cast, objs,
                lambda kind, j, i: float(np.clip(.62 + .36 * sun[j, i] * (1 - .5 * cast[j, i]), 0, 1)) if kind != 11 else float(np.clip(.70 + .35 * n1[j, i], 0, 1)))


if __name__ == "__main__":
    A.SHEETS = {k: np.asarray(Image.open(A.PREVIEW / f"{n}.png").convert("RGBA")) for k, n in ((A.BARK, "bark"), (A.THINGS, "things3"))}
    keep, A.save_mesh = A.save_mesh, lambda name, parts: parts
    keep2, A.texture = A.texture, lambda *a, **k: None
    MODELS = A.conifers()
    main()
