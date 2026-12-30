#!/usr/bin/env python3
"""usage: make_disc.py 1ST_READ.BIN DATADIR OUTDIR
Writes boreout.cdi (for a CD-R) and gdi/disc.gdi (emulators, drive emulators)."""
import os
import shutil
import sys

here = os.path.dirname(os.path.abspath(__file__))
gdi = os.path.join(here, "../../tools/gdicreator")
sys.path.insert(0, gdi)
from creator import image  # noqa: E402

boot = open(sys.argv[1], "rb").read()
data, out = sys.argv[2:4]
files = {n: open(os.path.join(data, n), "rb").read() for n in sorted(os.listdir(data)) if n.endswith(".BIN")}
ip = bytearray(open(os.path.join(gdi, "resources/IP.BIN"), "rb").read())
ip[0x80:0x100] = b"BOREOUT DC".ljust(128)     # title of the boot block
shutil.rmtree(os.path.join(out, "gdi"), ignore_errors=True)
print(image.write_cdi(os.path.join(out, "boreout.cdi"), files, boot, bytes(ip), label="BOREOUT"))
print(image.write_gdi(os.path.join(out, "gdi"), files, boot, bytes(ip), label="BOREOUT", note=b"Boreout DC for Dreamcast. With tracks or cars of another game on it: do not distribute.\r\n"))
