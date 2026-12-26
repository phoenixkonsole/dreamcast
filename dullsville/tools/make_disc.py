#!/usr/bin/env python3
"""usage: make_disc.py 1ST_READ.BIN DATADIR OUTDIR
Writes dullsville.cdi (for a CD-R) and gdi/disc.gdi (emulators, drive emulators)."""
import os, shutil, sys
here = os.path.dirname(os.path.abspath(__file__)); gdi = os.path.join(here, "../../tools/gdicreator")
sys.path.insert(0, gdi)
from creator import image

boot = open(sys.argv[1], "rb").read(); data, out = sys.argv[2:4]
files = {n: open(os.path.join(data, n), "rb").read() for n in ["TEX.BIN", "SFX.BIN"] + ["MUS%02d.BIN" % k for k in range(10)]}
ip = bytearray(open(os.path.join(gdi, "resources/IP.BIN"), "rb").read())
ip[0x80:0x100] = b"DULLSVILLE".ljust(128)     # title of the boot block
shutil.rmtree(os.path.join(out, "gdi"), ignore_errors=True)
print(image.write_cdi(os.path.join(out, "dullsville.cdi"), files, boot, bytes(ip), label="DULLSVILLE"))
print(image.write_gdi(os.path.join(out, "gdi"), files, boot, bytes(ip), label="DULLSVILLE", note=b"Dullsville Drift for Dreamcast\r\n"))
