#!/usr/bin/env python3
"""usage: make_disc.py 1ST_READ.BIN DATADIR OUTDIR ID TITLE NAME [FILE...]
Writes ID.cdi (for a CD-R) and gdi/disc.gdi (emulators, drive emulators)."""
import os
import shutil
import sys

here = os.path.dirname(os.path.abspath(__file__))
gdi = os.path.join(here, "../../tools/gdicreator")
sys.path.insert(0, gdi)
from creator import image  # noqa: E402

boot = open(sys.argv[1], "rb").read()
data, out, key, title, name = sys.argv[2:7]
files = {n: os.path.join(data, n) for n in sorted(os.listdir(data))}
files.update({os.path.basename(p): p for p in sys.argv[7:]})
ip = bytearray(open(os.path.join(gdi, "resources/IP.BIN"), "rb").read())
ip[0x80:0x100] = title.encode().ljust(128)     # title of the boot block
shutil.rmtree(os.path.join(out, "gdi"), ignore_errors=True)
print(image.write_cdi(os.path.join(out, key + ".cdi"), files, boot, bytes(ip), label=key.upper()))
print(image.write_gdi(os.path.join(out, "gdi"), files, boot, bytes(ip), label=key.upper(), note=name.encode() + b" for Dreamcast\r\n"))
