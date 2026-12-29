#!/usr/bin/env python3
"""Writes sedc/start.txt from what the PC build says with SAM_TRACE=1:

  make_start.py TRACE GAME.GRO

The names of the files that no level asks for, in the order the game reads them."""
import os
import re
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from sedc import order  # noqa: E402

with open(sys.argv[1], errors="replace") as f:
    asked = list(dict.fromkeys(m.lower() for m in re.findall(r"open (.*?) \(\d+\)", f.read())))
with zipfile.ZipFile(sys.argv[2]) as z:
    names = z.namelist()
    known = {n.lower() for n in names}
    used = set()
    components = order.classes()
    todo = [n for level in names if level.lower().endswith(".wld") for n in order.mentioned(z.read(level), known)]
    while todo:
        n = todo.pop()
        if n not in used:
            used.add(n)
            todo += components.get(n, ())
# the player loads its things before any level
first = asked.index(next(n for n in asked if n.endswith(".wld")))
out = [n for i, n in enumerate(asked) if n in known and not n.endswith((".wld", ".mp3", ".ecl"))
       and (i < first or n not in used)]
with open(os.path.join(HERE, "sedc", "start.txt"), "w") as f:
    f.write("\n".join(out) + "\n")
print(len(out), "files")
