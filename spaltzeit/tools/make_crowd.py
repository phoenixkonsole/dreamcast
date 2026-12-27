#!/usr/bin/env python3
"""Bilder des fernen Fußvolks in Kapitel 3 und 5, gezeichnet mit creature.cpp.

    python3 tools/make_crowd.py romdisk art [5|6|7|8|9]

Ergebnis: art/crowd.png, 512 x 512 mit 8 x 8 Feldern. Je Heer drei Zeilen: von
schräg vorn, von der Seite, von schräg hinten; je Zeile drei Laufbilder, dann
bereit, ausgeholt, Treffer, ausgeschwungen, Schild oben. Zeile 7 und 8: Gefallene.
Für Kapitel 5 art/crowd5.png: drei Schritte mit geschulterter Muskete, bereit,
im Anschlag, zweimal beim Laden, im Lauf. Für Kapitel 6 art/crowd6.png. Für Kapitel 7
art/crowd7.png: das kleine Volk, oben in Panik, unten bewaffnet. Für
Kapitel 9 art/crowd9.png: Bürger, Garde, Rand und Fremde, Felder siehe cell9 in ring.inc. Das Bild liegt im
Projekt; neu nötig ist es nur, wenn sich Ritter oder Haltungen ändern.
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

RD, OUT = Path(sys.argv[1]), Path(sys.argv[2])
ROOT = Path(__file__).resolve().parent.parent
WAR, LAND = sys.argv[3:] == ["5"], sys.argv[3:] == ["6"]
SMALL = sys.argv[3:] == ["7"]
CITY = sys.argv[3:] == ["8"]                                # Leute, Diener und Garde der Neonstadt, Felder siehe drawCrowd in neon.inc
RING = sys.argv[3:] in (["9"], ["9n"])
NEAR = sys.argv[3:] == ["9n"]                               # doppelt so scharf, für die eigene Linie gleich vor dem Spieler
K, N, WIDE = 4, 128 if NEAR else 64, 1.9 if SMALL else 2.7 if WAR else 2.4 if LAND or CITY or RING else 2.35                                   # Überabtastung, Feld, Meter je Feld
POSES = ["1,0,0,0,0,0,5,0", "1,0,0,0,0,0,5,.33", "1,0,0,0,0,0,5,.66", "1,0,0,0,0,0,0,0", "1,1,0,{c},0,0,0,0", "1,0,.62,{c},0,0,0,0", "1,0,.36,{c},0,0,0,0", "1,0,0,0,1,0,0,0"]
ARMIES = (("b", ("b1", "b0", "b1")), ("r", ("r0", "r0", "r0")))
if WAR:
    POSES = ["0,0,0,0,0,0,1.8,0", "0,0,0,0,0,0,1.8,.33", "0,0,0,0,0,0,1.8,.66", "k0,0,0,0,0,0,0,0", "k1,0,0,0,0,0,0,0", "k0,.22,0,0,0,0,0,0", "k0,.60,0,0,0,0,0,0", "k0,0,0,0,0,0,5,.25"]
    ARMIES = (("b", ("b0",) * 3), ("r", ("r0",) * 3))
if LAND:                                                    # laufen in vier Bildern, kniend und stehend im Anschlag, geduckt, bereit
    POSES = [f"0,0,0,0,0,0,4.6,{k / 4}" for k in range(4)] + ["1,1,0,0,0,0,0,0", "1,0,0,0,0,0,0,0", ".1,1,0,0,0,0,0,0", ".2,.2,0,0,0,0,0,0"]
    ARMIES = (("b", ("b0",) * 3), ("r", ("r0",) * 3))
if SMALL:                                                   # laufen in vier Bildern, arbeiten, stolpern, im Anschlag, stehen
    POSES = [f"0,0,0,0,0,0,4,{k / 4}" for k in range(4)] + ["w0,0,0,0,0,0,0,0", "a0,0,.8,0,0,0,3,.2", "1,0,0,0,0,0,0,0", "0,0,0,.7,0,0,0,0"]
    ARMIES = (("b", ("ka",) * 3), ("r", ("k",) * 3))
scenes = []
if CITY:                                                    # je Gestalt drei Blickwinkel zu zwei Schritten und Stand, dann gefallen; am Ende Diener im Anschlag und zwei weitere Schritte
    ARMIES = ()
    for look in range(5):
        for angle in (35, 90, 150):
            scenes += [f"c{look},{angle},0,0,0,0,0,0,1.5,.08,0,6", f"c{look},{angle},0,0,0,0,0,0,1.5,.58,0,6", f"c{look},{angle},0,0,0,0,0,0,0,0,0,6"]
        scenes.append(f"c{look},{40 + 70 * look},0,0,0,0,0,0,0,0,1,6")
    scenes += [f"s4,{angle},1,0,0,0,0,0,0,0,0,6" for angle in (35, 90, 150)] + [f"c4,{angle},0,0,0,0,0,0,1.5,{p},0,6" for angle in (35, 90, 150) for p in (.33, .83)]
    scenes += [f"s3,{angle},1,.8,0,0,0,0,0,0,0,6" for angle in (35, 90, 150)] + ["c2,35,0,0,0,0,0,0,5,.1,0,6", "c0,150,0,0,0,0,0,0,5,.1,0,6"]
tall = []
if RING:                                                    # fünf Gestalten wie in Kapitel 8, danach in größerem Maßstab Aufseher und Raubtier
    ARMIES = ()
    for look, (walk, aim, pace) in enumerate((("c0", "c0", 1.5), ("c1", "c1", 1.5), ("s2", "s2", 4.6), ("s3", "s3", 4.6), ("k", "k", 3))):
        on = int(look > 1)
        for angle in (35, 90, 150):
            scenes += [f"{walk},{angle},0,0,0,0,0,0,{pace},.08,0,6", f"{walk},{angle},0,0,0,0,0,0,{pace},.58,0,6", f"{aim},{angle},{on},0,0,0,0,0,0,0,0,6"]
        scenes.append(f"{walk},{40 + 70 * look},0,0,0,0,0,0,0,0,1,6")
    for angle in (35, 90, 150):
        tall += [f"g,{angle},0,0,0,0,0,0,1.9,.1,0,6", f"g,{angle},1,0,0,0,0,0,0,0,0,6"]
    tall.append("g,70,0,0,0,0,0,0,0,0,1,6")
    for angle in (35, 90, 150):
        tall += [f"hund,{angle},0,0,0,0,0,0,7,.05,0,6", f"hund,{angle},0,0,0,0,0,0,7,.55,0,6"]
    tall.append("hund,80,0,0,0,0,0,0,0,0,1,6")
if NEAR:                                                    # Garde und Rand: je drei Blickwinkel zu Anschlag und Schritt, dann Bürger beim Gehen
    tall = []
    scenes = [q for look in ("s2", "s3") for angle in (35, 90, 150) for q in (f"{look},{angle},1,0,0,0,0,0,0,0,0,6", f"{look},{angle},0,0,0,0,0,0,4.6,.08,0,6")]
    scenes += [f"{look},{angle},0,0,0,0,0,0,1.5,.08,0,6" for look in ("c0", "c1") for angle in (35, 150)]
for army, looks in ARMIES:
    for angle, look in zip((35, 90, 150), looks):
        for k, p in enumerate(POSES):
            if SMALL:
                scenes.append(f"{'k' + p[0] if p[0].isalpha() else look},{angle}," + p.lstrip("wa") + ",0,6")
                continue
            scenes.append(f"{look[0] + 'k' + look[1] if p[0] == 'k' else look},{angle}," + p.lstrip("k").format(c=2 if angle == 90 else 0) + ",0,6")
lying = []
for look in ("k", "k") if SMALL else ("b0" if WAR or LAND else "b1", "r0") if not CITY and not RING else ():               # Gefallene, aus acht Richtungen
    lying += [f"{look},{45 * k + 20},0,0,0,0,0,0,0,0,1,6" for k in range(8)]
with tempfile.TemporaryDirectory() as t:
    t = Path(t)
    for n in ("ward", "ranger", "stalker", "shepherd", "warden", "yapper", "clerk", "woman", "merlin", "things9", "hands") if RING else ("servant", "guard", "drifter", "clerk", "mira", "things8", "hands") if CITY else ("yapper", "things7", "hands") if SMALL else ("gi", "landser", "things6", "head_ruiz", "head_kowalski", "head_dale", "head_miller", "hands") if LAND else ("redcoat", "continental", "militia", "things3", "things5", "hands") if WAR else ("knight", "norman", "things3", "hands"):
        (t / f"{n}.rgb").write_bytes(Image.open(RD.parent / "preview" / f"{n}.png").convert("RGB").tobytes())
    subprocess.run(["g++", "-std=c++20", "-O2", "-w", ROOT / "tools/figures.cpp", *(ROOT / f"src/{n}.cpp" for n in "creature game night valley ice city war shore impact neon ring world text".split()), "-o", t / "figures"], check=True)
    def draw(scenes, size, WIDE=WIDE):
        """Zeichnet bei gleichem Maßstab auf ein Bild mit size Feldern Kantenlänge."""
        e = N * K * size
        subprocess.run([t / "figures", RD, t, t / "out.bin", str(e), str(e), str(WIDE * size), *scenes], check=True, env={**os.environ, **({"RING": "1"} if RING else {"NEON": "1"} if CITY else {"ENDZEIT": "1"} if SMALL else {"KRIEG": "2"} if WAR else {"LANDUNG": "2"} if LAND else {})})
        return np.fromfile(t / "out.bin", "u1").reshape(-1, e, e, 4)
    upright, wide = draw(scenes, 1), draw(lying, 2) if lying else []
    if tall:
        upright = np.concatenate([upright, draw(tall, 1, 3.0)])
crops = []
for p in wide:                                             # der Körper in die Mitte, unten auf den Boden
    solid = p[..., 3] > 100
    dense = np.where(solid.sum(0) > 12)[0]                 # ohne die Waffe, die danebenliegt
    x = int((dense.min() + dense.max()) / 2) - N * K // 2
    y = np.where(solid[:, max(x, 0):x + N * K].any(1))[0].max() - int(N * K * .95)
    p = np.pad(p, ((N * K, N * K), (N * K, N * K), (0, 0)))
    crops.append(p[y + N * K:y + 2 * N * K, x + N * K:x + 2 * N * K])
a = (np.concatenate([upright, np.stack(crops)]) if crops else upright).reshape(-1, N, K, N, K, 4).astype(float)
w = a[..., 3:] / 255
cover = w.mean((2, 4))
color = (a[..., :3] * w).sum((2, 4)) / np.maximum(w.sum((2, 4)), .01)
sheet = np.zeros((512, 512, 4), "u1")
for k in range(len(a)):
    c, al = np.clip(color[k] * (1.3 if WAR else 1.18 if LAND or SMALL or CITY or RING else 1.12), 0, 255), cover[k][..., 0]
    edge = c[al > .3].mean(0)
    c[al < .05] = edge                                     # Farbe am Rand, damit nichts dunkel ausfranst
    y, x = k // (512 // N) * N, k % (512 // N) * N
    sheet[y:y + N, x:x + N, :3] = c
    sheet[y:y + N, x:x + N, 3] = np.where(al > (.27 if WAR or LAND or SMALL or CITY or RING else .34), 255, 0)
Image.fromarray(sheet, "RGBA").save(OUT / ("crowd9n.png" if NEAR else "crowd9.png" if RING else "crowd8.png" if CITY else "crowd7.png" if SMALL else "crowd6.png" if LAND else "crowd5.png" if WAR else "crowd.png"))
print(f"Fußvolk: {len(a)} Bilder")
