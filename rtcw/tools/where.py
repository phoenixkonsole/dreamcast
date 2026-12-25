#!/usr/bin/env python3
"""Names for the addresses of a log made with "make WATCH=1": where.py rtcw.elf log [last]"""
import bisect, os, subprocess, sys
elf, log = sys.argv[1:3]
nm = subprocess.run([os.environ.get("KOS_CC_BASE", "/opt/toolchains/dc/sh-elf") + "/bin/sh-elf-nm", "-n", elf], capture_output=True, text=True, check=True).stdout
syms = [(int(a, 16), n) for a, t, n in (l.split() for l in nm.split("\n") if len(l.split()) == 3) if t in "tT"]
at = [a for a, n in syms]
name = lambda a: syms[bisect.bisect_right(at, a) - 1][1].lstrip("_") if a >= at[0] else "?"
lines = [l.split()[1:] for l in open(log, errors="replace") if l.startswith("[AT]")]
for l in lines[-int(sys.argv[3]) if len(sys.argv) > 3 else 0:]:
    print(" < ".join(name(int(a, 16)) for a in l if len(a) == 8))
