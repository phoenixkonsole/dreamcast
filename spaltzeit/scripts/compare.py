#!/usr/bin/env python3
"""Vergleicht zwei Bilderordner von shots.py Bildpunkt für Bildpunkt.

    spaltzeit/scripts/compare.py bilder/ bilder-offen/ [unterschiede/]
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

a, b = Path(sys.argv[1]), Path(sys.argv[2])
for p in sorted(a.glob("*.png")):
    if not (b / p.name).exists():
        print(p.stem, "fehlt im zweiten Ordner")
        continue
    x, y = (np.asarray(Image.open(d / p.name).convert("RGB")).astype(int) for d in (a, b))
    diff = np.abs(x - y).max(2) > 12
    print(f"{p.stem:12} {diff.sum():6} abweichende Bildpunkte ({100 * diff.mean():.2f} %)")
    if len(sys.argv) > 3:
        Path(sys.argv[3]).mkdir(parents=True, exist_ok=True)
        x = x // 3
        x[diff] = (255, 0, 0)
        Image.fromarray(x.astype("u1")).save(Path(sys.argv[3]) / p.name)
