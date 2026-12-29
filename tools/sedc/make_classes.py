#!/usr/bin/env python3
"""Writes sedc/classes.json: which files each class of the game may load, from
the sources in engine/serious/Entities."""
import glob
import json
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
COMPONENT = re.compile(r'^\s*\d+\s+(?:class|model|texture|sound)\s+\w+\s+"([^"]+)"', re.M)
out = {}
for path in sorted(glob.glob(os.path.join(HERE, "../../engine/serious/Entities/*.es"))):
    with open(path, encoding="latin-1") as f:
        files = [m.replace("\\\\", "/").lower() for m in COMPONENT.findall(f.read())]
    if files:
        out[f"classes/{os.path.basename(path)[:-3].lower()}.ecl"] = files
with open(os.path.join(HERE, "sedc", "classes.json"), "w") as f:
    json.dump(out, f, indent=0, sort_keys=True)
    f.write("\n")
print(len(out), "classes")
