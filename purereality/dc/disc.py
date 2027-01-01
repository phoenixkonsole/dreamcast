#!/usr/bin/env python3
"""disc.py 1ST_READ.BIN OUTDIR [SCENE.PRS [WORLD.PRB | GAME.PRG] [MUSIC.PRM ...]]
disc.py LIVE.BIN OUTDIR --level NAME BASE [--level NAME BASE ...] [PILOT.TXT]: several levels, BASE.prs and BASE.prg each; the first one begins
writes purereality.cdi (for a CD-R) and gdi/disc.gdi (emulators, drive emulators).

(c) 2026 Pascal Papara. GPL v3."""
import os
import shutil
import sys

gdi = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../tools/gdicreator")
sys.path.insert(0, gdi)
from creator import image  # noqa: E402

out = sys.argv[2]
with open(os.path.join(gdi, "resources/IP.BIN"), "rb") as f:
    ip = bytearray(f.read())
ip[0x80:0x100] = (b"PUREREALITY MORGENAU" if len(sys.argv) == 3 and sys.argv[1] != "--ip" else b"PUREREALITY").ljust(128)      # title of the boot block
if sys.argv[1] == "--ip":                       # only that, for the disc creator
    with open(out, "wb") as f:
        f.write(ip)
    sys.exit()
with open(sys.argv[1], "rb") as f:
    boot = f.read()
shutil.rmtree(os.path.join(out, "gdi"), ignore_errors=True)
files = {"README.TXT": b"PureReality: Morgenau. GPL v3, https://github.com/phoenixkonsole/dreamcast\r\n"}
more, levels = sys.argv[3:], []
while "--level" in more:
    i = more.index("--level")
    levels.append(more[i + 1:i + 3])
    del more[i:i + 3]
if levels:                                      # the program starts itself again for the next one
    files["LEVELS.TXT"] = "".join(f"{name} L{k}\n" for k, (name, _) in enumerate(levels)).encode()
    files["LIVE.BIN"] = boot
    for k, (_, base) in enumerate(levels):
        for end in ("PRS", "PRG"):
            with open(f"{base}.{end.lower()}", "rb") as f:
                files[f"L{k}.{end}"] = f.read()
        for name in sorted(os.listdir(base + ".music")) if os.path.isdir(base + ".music") else ():      # long sounds: OUT.music/*.PRM
            with open(os.path.join(base + ".music", name), "rb") as f:
                files[name.upper()] = f.read()
if len(sys.argv) > 3:                           # made from somebody's own game: not to be passed on
    for path in more:
        name = {".prs": "SCENE.PRS", ".prb": "WORLD.PRB", ".prg": "GAME.PRG", ".prt": "CAST.PRT"}.get(os.path.splitext(path)[1].lower(), os.path.basename(path).upper())
        with open(path, "rb") as f:
            files[name] = f.read()
print(image.write_cdi(os.path.join(out, "purereality.cdi"), files, boot, bytes(ip), label="PUREREALITY"))
print(image.write_gdi(os.path.join(out, "gdi"), files, boot, bytes(ip), label="PUREREALITY", note=b"PureReality for Dreamcast\r\n"))
