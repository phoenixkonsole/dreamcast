#!/usr/bin/env python3
"""pack.py PROGRAM BUILD SDL OUT.zip: the program for PCs with what it needs, for the Disc Creator. The same
programs give the same file. GPL-3.0-or-later."""
import os
import subprocess
import sys
import tempfile
import zipfile

name, build, sdl, out = sys.argv[1:]
here = os.path.dirname(os.path.abspath(__file__))
with tempfile.TemporaryDirectory() as tmp:
    linux = os.path.join(tmp, "linux")
    subprocess.run(["strip", "-o", linux, os.path.join(build, "pc", name + ".bin")], check=True)
    files = [(name + ".exe", os.path.join(build, "win", name + ".exe"), 0o644), (name + ".x86_64", linux, 0o755),
             ("SDL2.dll", os.path.join(sdl, "SDL2.dll"), 0o644), ("SDL2.txt", os.path.join(here, "SDL2.txt"), 0o644),
             ("GPL-3.txt", os.path.join(here, "..", "..", "engine", "COPYING.txt"), 0o644),
             ("GPL-2.txt", os.path.join(here, "..", "..", "engine", "quake2", "COPYING.txt"), 0o644),
             ("README.txt", os.path.join(here, name + ".txt"), 0o644)]
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for to, path, mode in files:
            i = zipfile.ZipInfo(to)
            i.compress_type = zipfile.ZIP_DEFLATED
            i.external_attr = (0o100000 | mode) << 16
            with open(path, "rb") as f:
                z.writestr(i, f.read())
print(out, os.path.getsize(out) // 1024, "KB")
