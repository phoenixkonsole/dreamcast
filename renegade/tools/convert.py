#!/usr/bin/env python3
"""From the files of the Renegade demo to the files for the Dreamcast.

    convert.py FOLDER OUT       FOLDER: with ALWAYS.DAT, ALWAYS.DBS and C&C_UNDER.MIX

(c) 2026 Pascal Papara. GPL v3. The result contains data of the game: do not pass it on.
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import level
import mix
import out


def find(folder, name):
    for n in os.listdir(folder):
        if n.lower() == name.lower():
            return os.path.join(folder, n)
    raise SystemExit(f"{name} is missing in {folder}")


def main(folder, target):
    os.makedirs(target, exist_ok=True)
    start = time.time()
    files = mix.Files(*(find(folder, n) for n in ("C&C_UNDER.MIX", "ALWAYS.DAT", "ALWAYS.DBS")))
    lev, look, tables = level.Level(files, "c&c_under"), out.Look(files), out.Tables()
    boxes, mct = level.convert(lev, look, tables)
    size = look.write(tables, os.path.join(target, "level.tex"))
    print("missing textures:", sorted(look.missing) or "none")
    print(f"level.dat {tables.write(os.path.join(target, 'level.dat'))}, level.tex {size} bytes, {time.time() - start:.0f} s")
    print({k: v.round() for k, v in mct.items()})


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
