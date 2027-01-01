#!/usr/bin/env python3
"""Converts what a game with the Unreal Engine 4 brings along, from your own files, for PureReality.

    convert.py GAME check                                         tries everything and tells what cannot be read
    convert.py GAME list [WORD]                                   levels, figures, movements, models, sounds
    convert.py GAME scene OUT.PRS --level NAME [--at X,Y,Z --radius METRES] [--figure FIGURE,STAND,WALK ...] [--sound NAME ...]

GAME: a .pak file or a folder with loose packages. Encrypted files are not opened. (c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import argparse
import os
os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")    # several pictures are worked out side by side instead
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from assets import TEXTURES, Loader, PakError, movement, skeletal_mesh, skeleton, sound, static_mesh, texture  # noqa: E402
import numpy as np  # noqa: E402
from choose import one, source, things  # noqa: E402
from scene import LOW, Scene  # noqa: E402

READ = {**dict.fromkeys(TEXTURES, lambda *a: texture(*a).image()), "StaticMesh": static_mesh, "SkeletalMesh": skeletal_mesh, "AnimSequence": movement, "Skeleton": skeleton, "SoundWave": sound}


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("game")
    a.add_argument("do", choices=["check", "list", "scene"])
    a.add_argument("what", nargs="?", default="")
    a.add_argument("--level")
    a.add_argument("--at", help="centre of the part to take, in the units of the engine (centimetres)")
    a.add_argument("--radius", type=float, default=0, help="metres around the centre. 0: everything, and no ground to walk on")
    a.add_argument("--figure", action="append", default=[], metavar="FIGURE,STAND,WALK")
    a.add_argument("--figure-triangles", type=int, default=1400)
    a.add_argument("--plain", action="store_true", help="textures without compression")
    a.add_argument("--sound", action="append", default=[])
    a.add_argument("--size", type=int, default=512, choices=[64, 128, 256, 512], help="largest texture; how large each one becomes depends on what it is good for and on the room")
    a.add_argument("--triangles", type=int, default=2000, help="take a simpler version of models above this")
    a.add_argument("--photos", action="store_true", help="rebuild houses and trees out of pictures of themselves, for levels that are far too fine for the console")
    a.add_argument("--instead", action="append", default=[], metavar="MATERIAL=RRGGBB|TEXTURE", help="for materials whose colour is calculated")
    o = a.parse_args()
    try:
        loader = Loader(source(o.game))
        if o.do == "check":
            good, bad = Counter(), []
            for f, kind, name in things(loader):
                if kind is None:
                    bad.append(f"{f}: {name}")
                elif kind in READ:
                    try:
                        READ[kind](loader, f, name)
                        good[kind] += 1
                    except PakError as e:
                        bad.append(f"{kind} {name}: {e}")
            for k, n in good.most_common():
                print(f"{n:7}  {k}")
            print(f"{len(bad):7}  not read" + "".join("\n    " + b for b in bad[:40]))
            return 0
        if o.do == "list":
            for f, kind, name in things(loader):
                if kind in ("World", "SkeletalMesh", "AnimSequence", "StaticMesh", "SoundWave") and o.what.lower() in f.lower():
                    print(f"{kind:13} {name:32} {f}")
            return 0
        if not o.what or not o.level:
            a.error("scene needs a file to write and --level")
        instead = {}
        for s in o.instead:
            m, _, v = s.partition("=")
            try:
                instead[m] = tuple(bytes.fromhex(v)) if len(v) == 6 else None
            except ValueError:
                instead[m] = None
            instead[m] = instead[m] or one(loader, v, TEXTURES)
        s = Scene(loader, o.size, o.triangles, instead, not o.plain)
        centre = np.array([float(x) for x in o.at.split(",")]) if o.at else None
        if o.radius and centre is None:
            a.error("--radius needs --at")
        # names first: what follows takes a while
        figures = [(one(loader, f.split(",")[0], ("SkeletalMesh",)), [one(loader, x, ("AnimSequence",)) for x in f.split(",")[1:3]]) for f in o.figure]
        sounds = [one(loader, x, ("SoundWave",)) for x in o.sound]
        s.add_level(one(loader, o.level, ("World",)), centre, o.radius * 100, photos=o.photos)
        if centre is not None:
            s.start = np.eye(4)
            s.start[:3, 3] = centre
        for name, moves in figures:
            s.add_figure(name, moves, o.figure_triangles)
        for x in sounds:
            s.add_sound(x)
        data = s.write()
        with open(o.what, "wb") as f:
            f.write(data)
        print(f"{o.what}: {len(data) / 1024:.0f} KB, {sum(1 for t in s.textures.values() if t)} textures, {len(s.materials)} materials, {len(s.meshes)} models in {len(s.placed)} places" + f", {len(s.figures)} figures" + f", {len(s.sounds)} sounds")
        if s.grid:
            print(f"  ground to walk on: {(s.grid[0] > LOW).sum() * (s.grid[2] / 100) ** 2:.0f} square metres")
        for n in s.notes[:60]:
            print("  " + n)
    except (PakError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
