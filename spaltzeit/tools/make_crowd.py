#!/usr/bin/env python3
"""Bilder des fernen Fußvolks in Kapitel 3, gezeichnet mit creature.cpp.

    python3 tools/make_crowd.py romdisk art

Ergebnis: art/crowd.png, 512 x 512 mit 8 x 8 Feldern. Je Heer drei Zeilen: von
schräg vorn, von der Seite, von schräg hinten; je Zeile drei Laufbilder, dann
bereit, ausgeholt, Treffer, ausgeschwungen, Schild oben. Das Bild liegt im
Projekt; neu nötig ist es nur, wenn sich Ritter oder Haltungen ändern.
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

RD, OUT = Path(sys.argv[1]), Path(sys.argv[2])
ROOT = Path(__file__).resolve().parent.parent
K, N, WIDE = 4, 64, 2.35                                   # Überabtastung, Feld, Meter je Feld
POSES = ["1,0,0,0,0,0,5,0", "1,0,0,0,0,0,5,.33", "1,0,0,0,0,0,5,.66", "1,0,0,0,0,0,0,0", "1,1,0,{c},0,0,0,0", "1,0,.62,{c},0,0,0,0", "1,0,.36,{c},0,0,0,0", "1,0,0,0,1,0,0,0"]
scenes = []
for army, looks in (("b", ("b1", "b0", "b1")), ("r", ("r0", "r0", "r0"))):
    for angle, look in zip((35, 90, 150), looks):
        for k, p in enumerate(POSES):
            scenes.append(f"{look},{angle}," + p.format(c=2 if angle == 90 else 0) + ",0,6")
with tempfile.TemporaryDirectory() as t:
    t = Path(t)
    for n in ("knight", "norman", "things3", "hands"):
        (t / f"{n}.rgb").write_bytes(Image.open(RD.parent / "preview" / f"{n}.png").convert("RGB").tobytes())
    subprocess.run(["g++", "-std=c++20", "-O2", "-w", ROOT / "tools/figures.cpp", *(ROOT / f"src/{n}.cpp" for n in "creature game night valley ice world".split()), "-o", t / "figures"], check=True)
    subprocess.run([t / "figures", RD, t, t / "out.bin", str(N * K), str(N * K), str(WIDE), *scenes], check=True)
    a = np.fromfile(t / "out.bin", "u1").reshape(-1, N, K, N, K, 4).astype(float)
w = a[..., 3:] / 255
cover = w.mean((2, 4))
color = (a[..., :3] * w).sum((2, 4)) / np.maximum(w.sum((2, 4)), .01)
sheet = np.zeros((512, 512, 4), "u1")
for k in range(len(a)):
    c, al = np.clip(color[k] * 1.12, 0, 255), cover[k][..., 0]
    edge = c[al > .3].mean(0)
    c[al < .05] = edge                                     # Farbe am Rand, damit nichts dunkel ausfranst
    y, x = k // 8 * N, k % 8 * N
    sheet[y:y + N, x:x + N, :3] = c
    sheet[y:y + N, x:x + N, 3] = np.where(al > .34, 255, 0)
Image.fromarray(sheet, "RGBA").save(OUT / "crowd.png")
print(f"Fußvolk: {len(a)} Bilder")
