#!/usr/bin/env python3
"""usage: make_disc.py 1ST_READ.BIN RACERDIR OUTDIR
Converts the data of Racer 0.5 in RACERDIR and writes racer.cdi (for a CD-R) and gdi/disc.gdi.

(c) 2026 Pascal Papara. MIT licence, see ../LICENSE."""
import os
import shutil
import sys

here = os.path.dirname(os.path.abspath(__file__))
gdi = os.path.join(here, "../../tools/gdicreator")
sys.path[:0] = [here, gdi]
from creator import image  # noqa: E402
from racerdata import disc  # noqa: E402

boot = open(sys.argv[1], "rb").read()
source, out = sys.argv[2:4]
source = disc.find(source) or sys.exit(f"no Racer 0.5 in {source}")
data = os.path.join(out, "data")
shutil.rmtree(data, ignore_errors=True)
files = {n: open(os.path.join(data, n), "rb").read() for n in disc.build(source, data)}
files["LICENCE.TXT"] = open(os.path.join(here, "../LICENSE"), "rb").read()
ip = bytearray(open(os.path.join(gdi, "resources/IP.BIN"), "rb").read())
ip[0x80:0x100] = b"RACER".ljust(128)
shutil.rmtree(os.path.join(out, "gdi"), ignore_errors=True)
print(image.write_cdi(os.path.join(out, "racer.cdi"), files, boot, bytes(ip), label="RACER"))
print(image.write_gdi(os.path.join(out, "gdi"), files, boot, bytes(ip), label="RACER", note=b"Racer for Dreamcast\r\n"))
