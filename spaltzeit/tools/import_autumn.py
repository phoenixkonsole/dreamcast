#!/usr/bin/env python3
"""Zieht Blätter, Zweige und Rinde für Kapitel 5 aus den Baummodellen (siehe CREDITS.md).

    python3 tools/import_autumn.py GLB-ORDNER art

Läuft nur, wenn sich eine Vorlage ändert; die Ergebnisse liegen in art/.
"""
import io
import json
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage

GLB, OUT = map(Path, sys.argv[1:3])


def picture(model, k):
    d = (GLB / f"{model}.glb").read_bytes()
    n, = struct.unpack_from("<I", d, 12)
    j = json.loads(d[20:20 + n])
    v = j["bufferViews"][j["images"][k]["bufferView"]]
    at = 28 + n + v.get("byteOffset", 0)
    return Image.open(io.BytesIO(d[at:at + v["byteLength"]]))


def cut(im, name, size, turn=0):
    """Farbe über den Rand hinaus fortsetzen, drehen, zuschneiden."""
    a = np.asarray(im.convert("RGBA")).copy()
    solid = a[..., 3] > 150
    y, x = ndimage.distance_transform_edt(~solid, return_distances=False, return_indices=True)
    a[..., :3] = a[y, x, :3]
    im = Image.fromarray(a).rotate(turn, Image.BICUBIC, expand=True)
    im = im.crop(im.getchannel("A").point(lambda v: 255 * (v > 100)).getbbox())
    im.thumbnail((size, size), Image.LANCZOS)
    im.save(OUT / f"{name}.png")


picture("aa842dff", 0).convert("RGB").resize((256, 256), Image.LANCZOS).save(OUT / "birchbark.jpg", quality=92)
cut(picture("aa842dff", 3), "birchtwig", 384, -135)
im = picture("3dc59560", 2).convert("RGBA")
w, h = im.size
for k, box in enumerate(((.10, .05, .36, .53), (.37, .05, .75, .58), (.77, .08, .97, .56), (.10, .57, .38, .98))):
    q = im.crop(tuple(int(b * s) for b, s in zip(box, (w, h, w, h))))
    a = np.asarray(q).copy()
    part, n = ndimage.label(ndimage.binary_dilation(a[..., 3] > 60, iterations=2))
    big = np.bincount(part.ravel())[1:].argmax() + 1
    a[..., 3] = np.where(part == big, a[..., 3], 0)
    cut(Image.fromarray(a), f"oaktwig{k}", 256, 180)
# Beim Ahorn fehlt die Deckkraft: das Blatt ist dunkler als der gestreckte Grund
a = np.asarray(picture("4b27adcf", 6).convert("RGB")).astype(float)
a = a[int(.50 * len(a)):int(.965 * len(a)), int(.19 * len(a)):int(.72 * len(a))]
fine = ndimage.gaussian_filter(np.abs(a.mean(2) - ndimage.gaussian_filter(a.mean(2), 2)), 2.2)
leaf = (fine > np.quantile(fine, .42)) & (ndimage.gaussian_filter(a[..., 1], 1.5) < 118)
part, n = ndimage.label(ndimage.binary_opening(leaf, iterations=2))
leaf = ndimage.binary_fill_holes(part == np.bincount(part.ravel())[1:].argmax() + 1)
cut(Image.fromarray(np.dstack([a, leaf * 255]).astype("u1"), "RGBA"), "mapleleaf", 192, 180)
im = picture("5fd3b104", 0).convert("RGB")
w, h = im.size
im.crop((int(.27 * w), 0, int(.50 * w), int(.72 * h))).resize((64, 256), Image.LANCZOS).save(OUT / "cornleaf.jpg", quality=93)
