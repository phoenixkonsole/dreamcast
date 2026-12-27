#!/usr/bin/env python3
"""usage: make_disc.py 1ST_READ.BIN CMR.PAK OUTDIR [cdi]
Writes gdi/disc.gdi for emulators and with "cdi" cromag.cdi as well, for tests with data converted before."""
import os
import shutil
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(here, "../../tools/gdicreator"))
from creator import image  # noqa: E402

boot, out = open(sys.argv[1], "rb").read(), sys.argv[3]
ip = bytearray(open(os.path.join(here, "../../tools/gdicreator/resources/IP.BIN"), "rb").read())
ip[0x80:0x100] = b"CRO-MAG RALLY".ljust(128)
os.makedirs(out, exist_ok=True)
shutil.rmtree(os.path.join(out, "gdi"), ignore_errors=True)
print(image.write_gdi(os.path.join(out, "gdi"), {"CMR.PAK": sys.argv[2]}, boot, bytes(ip), label="CROMAG_DC", note=b"Cro-Mag Rally\r\n"))
if "cdi" in sys.argv[4:]:
    print(image.write_cdi(os.path.join(out, "cromag.cdi"), {"CMR.PAK": sys.argv[2]}, boot, bytes(ip), label="CROMAG_DC"))
