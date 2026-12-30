#!/usr/bin/env python3
"""disc.py 1ST_READ.BIN OUTDIR [SCENE.PRS]: writes purereality.cdi (for a CD-R) and gdi/disc.gdi (emulators, drive emulators).

(c) 2026 Pascal Papara. GPL v3."""
import os
import shutil
import sys

gdi = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../tools/gdicreator")
sys.path.insert(0, gdi)
from creator import image  # noqa: E402

out = sys.argv[2]
with open(sys.argv[1], "rb") as f:
    boot = f.read()
with open(os.path.join(gdi, "resources/IP.BIN"), "rb") as f:
    ip = bytearray(f.read())
ip[0x80:0x100] = b"PUREREALITY MORGENAU".ljust(128)     # title of the boot block
shutil.rmtree(os.path.join(out, "gdi"), ignore_errors=True)
files = {"README.TXT": b"PureReality: Morgenau. GPL v3, https://github.com/phoenixkonsole/dreamcast\r\n"}
if len(sys.argv) > 3:                           # made from somebody's own game: not to be passed on
    with open(sys.argv[3], "rb") as f:
        files["SCENE.PRS"] = f.read()
print(image.write_cdi(os.path.join(out, "purereality.cdi"), files, boot, bytes(ip), label="PUREREALITY"))
print(image.write_gdi(os.path.join(out, "gdi"), files, boot, bytes(ip), label="PUREREALITY", note=b"PureReality for Dreamcast\r\n"))
