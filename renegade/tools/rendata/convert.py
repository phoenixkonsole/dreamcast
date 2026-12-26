"""From the files of the Renegade demo to the files for the Dreamcast.

    convert.py FOLDER OUT [world | game]

FOLDER: with ALWAYS.DAT, ALWAYS.DBS and C&C_UNDER.MIX; world, game: only this half

(c) 2026 Pascal Papara. GPL v3. The result contains data of the game: do not pass it on.
"""
import os
import sys
import time

import numpy as np

from . import figures
from . import images
from . import level
from . import mix
from . import music
from . import out
from . import rules
from . import sounds
from . import ways

# pictures of the display
HUD = ("hud_c&c_gdilogo", "hud_c&c_nodlogo", "hud_6x4_reticle_01", "smoke01", "fireball01", "fireball02", "sparks", "tracer", "p_glow")


def find(folder, name):
    for n in os.listdir(folder):
        if n.lower() == name.lower():
            return os.path.join(folder, n)
    raise SystemExit(f"{name} is missing in {folder}")


def font(files, look, tables):
    """The letters of the game lie in one long row. 95 of them to a square; FONT: x, y, width of each."""
    a = images.load(files, "fontnew4.tga").astype(float)
    ink = np.concatenate([[0], (a[..., 3] > 40).any(0).astype(int), [0]])
    first, last = np.nonzero(np.diff(ink) == 1)[0], np.nonzero(np.diff(ink) == -1)[0]
    page, x, y, rows = np.full((256, 256, 4), 255.0), 1, 0, b""
    page[..., 3] = 0
    for c in range(32, 127):
        s = a[:, first[c]:last[c], 3]
        w = max(2, round(s.shape[1] * 2 / 3))
        fine = np.repeat(np.repeat(s, 2, 0), 2 * w, 1)          # to two thirds: 3 of 6 lines, then the width
        small = fine.reshape(24, 3, w, -1).mean((1, 3))
        if x + w + 1 > 256:
            x, y = 1, y + 25
        page[y:y + 24, x:x + w, 3] = small if c > 32 else 0
        rows += bytes((x, y, w if c > 32 else 7))
        x += w + 2
    look.material(look.picture("font", page), out.BLEND)
    tables.add("FONT", rows)


def splash(folder, path):
    """the title picture, 640x480 RGB565"""
    p = images.resize(images.tga(open(find(folder, "MULTISPLASH01.TGA"), "rb").read()), 640, 480).astype(int)
    (p[..., 0] >> 3 << 11 | p[..., 1] >> 2 << 5 | p[..., 2] >> 3).astype("<u2").tofile(path)


FILES = ("level.dat", "level.tex", "game.dat", "game.tex", "sounds.dat", "music.dat", "title.565")


def main(folder, target, part="", step=lambda part: None):
    """step: called now and then with a number up to 1; may raise to stop"""
    os.makedirs(target, exist_ok=True)
    start = time.time()
    files = mix.Files(*(find(folder, n) for n in ("C&C_UNDER.MIX", "ALWAYS.DAT", "ALWAYS.DBS")))
    lev, look, tables = level.Level(files, "c&c_under"), out.Look(files), out.Tables()
    step(.05)
    boxes, mct, corners, faces = level.convert(lev, look, tables)
    starts = level.spawns(lev)
    values = rules.Rules(files)
    works = level.works(lev, values, mct)
    step(.3)
    if part != "game":
        consoles = [mct[k] for k in sorted(mct)]
        ground = ways.ground(corners, faces)
        ways.build(ground, [p for _, p, _ in starts], consoles, tables)
        step(.45)
        # vehicles: near every building, before both docks, to the tiberium
        docks = [p + 10 * np.array([np.cos(a), np.sin(a), 0]) for p, a in works[2:4]]
        ways.build(ground, [works[0][0], works[1][0]], consoles + docks + [works[4][0]], tables, ("RWAY", "RNOD", "RCEL", "RGOA"), True)
        step(.55)
        look.write(tables, os.path.join(target, "level.tex"), lambda n: step(.55 + .3 * n))
        print("level.dat", tables.write(os.path.join(target, "level.dat")), "missing textures:", sorted(look.missing) or "none")
    if part != "world":
        step(.85)
        game(files, folder, target, lev, boxes, mct, starts, works, values)
        step(.9)
        music.write(folder, os.path.join(target, "music.dat"), lambda n: step(.9 + .1 * n))
    print(f"{time.time() - start:.0f} s")


def game(files, folder, target, lev, boxes, mct, starts, works, values):
    look, tables = out.Look(files, 64), out.Tables()
    font(files, look, tables)
    for name in HUD:
        look.material(look.texture(name + ".tga", largest=128), out.BLEND)
    models = figures.Figures(files, look)
    info = [*lev.sun, *lev.sun_colour, *lev.ambient, .374, .418, .516, 150, 300]
    names = values.write(models, tables, look, info, boxes, mct, starts, lev.doors, works)
    models.write(tables)
    look.write(tables, os.path.join(target, "game.tex"))
    print("game.dat", tables.write(os.path.join(target, "game.dat")), "missing textures:", sorted(look.missing) or "none")
    sounds.write(files, names, os.path.join(target, "sounds.dat"))
    splash(folder, os.path.join(target, "title.565"))


def command():
    if len(sys.argv) not in (3, 4):
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
