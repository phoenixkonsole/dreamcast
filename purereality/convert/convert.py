#!/usr/bin/env python3
"""Converts what a game with the Unreal Engine 4 brings along, from your own files, for PureReality.

    convert.py GAME check                                         tries everything and tells what cannot be read
    convert.py GAME list [WORD]                                   levels, figures, movements, models, sounds
    convert.py GAME scene OUT.PRS --level NAME [--figure NAME --stand NAME --walk NAME] [--sound NAME ...]

GAME: a .pak file or a folder with loose packages. Encrypted files are not opened. (c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import argparse
import os
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from assets import TEXTURES, Loader, PakError, movement, skeletal_mesh, skeleton, sound, static_mesh, texture  # noqa: E402
from scene import Scene  # noqa: E402

READ = {**dict.fromkeys(TEXTURES, lambda *a: texture(*a).image()), "StaticMesh": static_mesh, "SkeletalMesh": skeletal_mesh, "AnimSequence": movement, "Skeleton": skeleton, "SoundWave": sound}


def source(path):
    from pak import Pak
    if os.path.isfile(path):
        return Pak(path)
    from ue4scan import Folder
    return Folder(path, [os.path.relpath(os.path.join(at, f), path) for at, _, files in os.walk(path) for f in files])


def things(loader):
    for f in sorted(loader.source.entries):
        if f.lower().endswith((".uasset", ".umap")):
            try:
                l = loader.load(f)
                for i, e in enumerate(l.package.exports, 1):
                    yield f, l.kind(i), e.name
            except PakError as e:
                yield f, None, str(e)


def one(loader, name, kinds):
    found = sorted({f for f, k, n in things(loader) if k in kinds and name.lower() in (n.lower(), f.lower(), f.rsplit("/", 1)[-1].rsplit(".", 1)[0].lower())})
    if len(found) != 1:
        raise PakError(f"{name}: " + ("not found" if not found else "more than one: " + ", ".join(found)))
    return found[0]


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("game")
    a.add_argument("do", choices=["check", "list", "scene"])
    a.add_argument("what", nargs="?", default="")
    a.add_argument("--level")
    a.add_argument("--figure")
    a.add_argument("--stand")
    a.add_argument("--walk")
    a.add_argument("--sound", action="append", default=[])
    a.add_argument("--size", type=int, default=128, choices=[32, 64, 128, 256], help="largest texture")
    a.add_argument("--triangles", type=int, default=2000, help="take a simpler version of models above this")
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
        s = Scene(loader, o.size, o.triangles, instead)
        s.add_level(one(loader, o.level, ("World",)))
        if o.figure:
            s.add_figure(one(loader, o.figure, ("SkeletalMesh",)), [one(loader, x, ("AnimSequence",)) for x in (o.stand, o.walk) if x])
        for x in o.sound:
            s.add_sound(one(loader, x, ("SoundWave",)))
        data = s.write()
        with open(o.what, "wb") as f:
            f.write(data)
        print(f"{o.what}: {len(data) / 1024:.0f} KB, {sum(1 for t in s.textures.values() if t)} textures, {len(s.materials)} materials, {len(s.meshes)} models in {len(s.placed)} places" + (", a figure" if s.figure else "") + f", {len(s.sounds)} sounds")
        for n in s.notes:
            print("  " + n)
    except (PakError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
