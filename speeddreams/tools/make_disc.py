#!/usr/bin/env python3
"""usage: make_disc.py 1ST_READ.BIN DATADIR OUTDIR
Writes speeddreams.cdi (for a CD-R) and gdi/disc.gdi (emulators, drive emulators). (c) 2026 Pascal Papara, GPL v3."""
import os
import shutil
import sys

gdi = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../tools/gdicreator")
sys.path.insert(0, gdi)
from creator import image  # noqa: E402

with open(sys.argv[1], "rb") as f:
    boot = f.read()
data, out = sys.argv[2:4]
files = {}
for n in sorted(os.listdir(data)):
    if n.endswith((".BIN", ".TXT")):
        with open(os.path.join(data, n), "rb") as f:
            files[n] = f.read()
with open(os.path.join(gdi, "resources/IP.BIN"), "rb") as f:
    ip = bytearray(f.read())
ip[0x80:0x100] = b"SPEED DREAMS".ljust(128)     # title of the boot block
shutil.rmtree(os.path.join(out, "gdi"), ignore_errors=True)
print(image.write_cdi(os.path.join(out, "speeddreams.cdi"), files, boot, bytes(ip), label="SPEEDDREAMS"))
print(image.write_gdi(os.path.join(out, "gdi"), files, boot, bytes(ip), label="SPEEDDREAMS", note=b"Speed Dreams for Dreamcast\r\n"))
