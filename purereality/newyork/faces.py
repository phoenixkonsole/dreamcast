"""The fronts of looks.py and a map of the whole city for the graphics chip: OUT/FACES.DAT.

faces.py DATA OUT. DATA is the directory of sources.py. (c) 2026 Pascal Papara. Licensed under the GPL v3."""
from __future__ import annotations

import os
import struct
import sys

import numpy as np
from PIL import Image

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../convert"))
import looks  # noqa: E402
from scene import squeezed, twiddled  # noqa: E402
from town import PALETTE, STYLES  # noqa: E402

FLOORS = ("shops", "shops2", "lobby", "lobby2")
GROUNDS = ("road", "pavement", "lot", "grass", "water", "sand", "roof", "blank_red", "blank_tan", "blank_lime", "blank_concrete")
BIG = ("deco", "tower", "black", "grey", "grid", "glass", "green", "bands", "office", "slab", "pier")


def packed(im, size):
    sizes, n = [], size
    while n >= 1:                               # a little crisper than an average, so that windows stay windows
        a = np.asarray(im.resize((n, n), Image.BOX if n > 4 else Image.BILINEAR), np.uint8)
        sizes.append(twiddled(np.dstack([a, np.full(a.shape[:2], 255, np.uint8)]), 0))
        n //= 2
    d = squeezed(sizes, 0)
    return d + b"\0" * (-len(d) % 32)


def water(rng):
    x = np.zeros((256, 256))
    for k in range(40):                         # waves that fit their own other side
        a, b = rng.integers(-9, 10, 2)
        y, z = np.mgrid[:256, :256] * 2 * np.pi / 256
        x += np.sin(a * y + b * z + rng.uniform(0, 6.3)) / (1 + .25 * np.hypot(a, b))
    x = (x - x.min()) / np.ptp(x)
    return Image.fromarray(np.clip(np.stack([34 + 22 * x ** 3, 55 + 24 * x ** 2.4, 74 + 26 * x ** 2], -1), 0, 255).astype(np.uint8))


def main():
    fronts, grounds = looks.make(os.path.join(sys.argv[1], "tx"))
    grounds["water"] = water(np.random.default_rng(3)), 44.0
    grounds["sand"] = looks.toned(grounds["lot"][0], (196, 180, 142), .2), 9.0
    rows, data = [], []

    def add(im, size, across, up):
        rows.append(struct.pack("<IIff", size, sum(map(len, data)), across * 100, up * 100))
        data.append(packed(im, size))
    for n in (*STYLES, *FLOORS):
        day, night, across, up = fronts[n]
        size = 512 if n in BIG else 256
        add(day, size, across, up)
        add(night, size, across, up)
    for n in GROUNDS:
        add(grounds[n][0], 256, grounds[n][1], grounds[n][1])
    chart = os.path.join(sys.argv[2], "chart.png")
    if os.path.exists(chart):                   # the whole city from very high
        im = Image.open(chart).convert("RGB")
        add(im, 1024, 1, 1)
    with open(os.path.join(sys.argv[2], "FACES.DAT"), "wb") as f:
        f.write(struct.pack("<4s3I", b"NYF1", len(rows), len(STYLES), len(FLOORS)) + b"".join(rows) + np.array([(r >> 3) << 11 | (g >> 2) << 5 | b >> 3 for r, g, b in PALETTE.astype(int).tolist()], "<u2").tobytes())
        f.write(b"\0" * (-f.tell() % 2048) + b"".join(data))
    print(f"{len(rows)} pictures, {sum(map(len, data)) / 1e6:.2f} MB")


if __name__ == "__main__":
    main()
