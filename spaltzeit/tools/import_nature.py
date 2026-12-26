#!/usr/bin/env python3
"""Schneidet aus Fotovorlagen (siehe CREDITS.md) Blätter und Flächen zu.

    python3 tools/import_nature.py BLATTTEXTUREN POLYHAVEN art

Läuft nur, wenn sich eine Vorlage ändert; die Ergebnisse liegen in art/.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter
from scipy import ndimage

LEAF, PH, OUT = map(Path, sys.argv[1:4])
OUT.mkdir(parents=True, exist_ok=True)


def cut(im, name, box, size, alpha=None, turn=0):
    """Ausschnitt freistellen, Farbe über den Rand hinaus fortsetzen, zuschneiden."""
    a = np.asarray(im.convert("RGBA")).copy()
    if alpha is not None:
        a[..., 3] = alpha
    h, w = a.shape[:2]
    x0, y0, x1, y1 = (int(q * k) for q, k in zip(box, (w, h, w, h)))
    a = a[y0:y1, x0:x1]
    part, n = ndimage.label(a[..., 3] > 110)
    if n > 1:                                   # nur das größte Stück behalten
        big = np.bincount(part.ravel())[1:].argmax() + 1
        a[..., 3] = np.where(ndimage.binary_dilation(part == big, iterations=2), a[..., 3], 0)
    solid = a[..., 3] > 170
    y, x = ndimage.distance_transform_edt(~solid, return_distances=False, return_indices=True)
    a[..., :3] = a[y, x, :3]
    im = Image.fromarray(a).rotate(turn, expand=True)
    im = im.crop(Image.fromarray(np.asarray(im)[..., 3]).point(lambda v: 255 * (v > 110)).getbbox())
    im.thumbnail(size, Image.LANCZOS)
    im.save(OUT / f"{name}.png")


def leaf(f):
    return Image.open(LEAF / f)


def haven(model, part=""):
    d = PH / model / "textures"
    im = Image.open(next(d.glob(f"{model}{part}_diff*")))
    a = next((q for q in d.glob(f"{model}{part}_alpha*")), None)
    return im, np.asarray(Image.open(a).convert("L").resize(im.size)) if a else None


cut(leaf("26e787f2_Image_6.png"), "coconut", (0, 0, 1, 1), (256, 512))
cut(leaf("38531afd_Image_0.png"), "fern", (0, 0, 1, 1), (256, 512))
cut(leaf("7365d3fc_Image_0.png"), "banana", (0, 0, 1, 1), (256, 512))
m = leaf("3ee28072_Image_0.png")
cut(m, "monstera1", (.34, .25, 1, 1), (256, 256), turn=180)
cut(m, "monstera2", (0, 0, .45, .44), (200, 200), turn=90)
t = leaf("3c9390dd_Image_0.png")
black = np.asarray(t.convert("RGB")).max(2)
cut(t, "taro1", (0, .17, .56, 1), (256, 256), ((black > 24) * 255).astype("u1"))
cut(t, "taro2", (.45, 0, 1, .79), (256, 256), ((black > 24) * 255).astype("u1"), 180)
im, al = haven("island_tree_02", "_leaves")
if al is None:
    al = ((np.asarray(im.convert("RGB")).max(2) > 26) * 255).astype("u1")
for k, box in enumerate(((0, 0, .18, .42), (.16, 0, .36, .42), (.5, 0, .67, .42), (0, .55, .19, 1), (.2, .55, .4, 1))):
    cut(im, f"leaf{k}", box, (64, 128), al, 180 if k in (0, 1, 2) else 0)
im, al = haven("jacaranda_tree", "_leaves")
if al is None:
    al = ((np.asarray(im.convert("RGB")).max(2) > 26) * 255).astype("u1")
cut(im, "sprig", (.15, 0, 1, .47), (192, 256), al, 90)
im, al = haven("grass_bermuda_01")
if al is None:
    al = ((np.asarray(im.convert("RGB")).max(2) > 26) * 255).astype("u1")
for k, box in enumerate(((.03, .38, .2, .56), (.27, .38, .47, .56), (.53, .34, .74, .56), (.68, .66, .86, 1), (.24, .66, .43, 1))):
    cut(im, f"grass{k}", box, (128, 160), al)


def surface(name, photo, size=512, crop=1.0, sat=1.0):
    """Fläche mit eingerechneter Verschattung, ohne große Helligkeitsflecken."""
    d = np.asarray(Image.open(next(PH.glob(f"{photo}_Diffuse*"))).convert("RGB")).astype(float) / 255
    for f in PH.glob(f"{photo}_AO*"):
        d *= np.asarray(Image.open(f).convert("L").resize(d.shape[1::-1]))[..., None] / 255.
    for f in PH.glob(f"{photo}_nor*"):          # Licht von schräg oben gibt Relief
        n = np.asarray(Image.open(f).convert("RGB").resize(d.shape[1::-1])).astype(float) / 127.5 - 1
        d *= np.clip(1 + .55 * n[..., :1] + .55 * n[..., 1:2], .4, 1.7)
    broad = ndimage.gaussian_filter(d.mean(2), d.shape[0] / 7, mode="wrap")[..., None]
    d *= (broad.mean() / broad) ** .8
    grey = d.mean(2, keepdims=True)
    d = grey + (d - grey) * sat
    im = Image.fromarray((np.clip(d, 0, 1) * 255).astype("u1")).resize((size, size), Image.LANCZOS)
    im.filter(ImageFilter.UnsharpMask(1, 70, 1)).save(OUT / f"{name}.jpg", quality=92)


surface("sand", "coast_sand_01", sat=.8)
surface("floor", "leafy_grass")
surface("litter", "forest_leaves_03")
surface("cliff", "rock_face_03", sat=.5)
surface("bark", "bark_brown_02", sat=.8)
