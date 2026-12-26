#!/usr/bin/env python3
"""Bürgerin: ein geschlossener Leinenkittel. Beim Vereinfachen des Netzes ging die Vorderseite
der Bluse verloren. Der Rumpf wird vorn zur glatten Stofffläche, Hauttöne unterhalb des Halses
werden Leinen; Gesicht, Hände und Füße bleiben.

Aufruf: dress_woman.py ein.skn ein.jpg aus.skn aus.jpg
"""
import struct
import sys

import numpy as np
from PIL import Image, ImageFilter

mesh, source, dressed, target = sys.argv[1:5]
d = bytearray(open(mesh, "rb").read())
bones, levels = struct.unpack_from("<II", d, 4)
B = np.frombuffer(d, "<f4", bones * 11, 12).reshape(bones, 11)
FRAME = []
for b in range(bones):
    x = B[b, 3:6] - B[b, :3]
    x = x / np.linalg.norm(x)
    FRAME.append(np.stack([x, np.cross(B[b, 6:9], x), B[b, 6:9]]))
ENTRY = np.dtype([("p", "<i2", 3), ("w", "<i2"), ("n", "i1", 3), ("x", "i1"), ("i", "<u2"), ("y", "<u2")])


def smock(y, z):
    """Vorderkante des Kittels: fällt vom Kragen gerade bis über den Bund."""
    out = np.interp(z, [.92, 1.02, 1.30, 1.40, 1.44], [.225, .235, .175, .105, .05])
    return out * np.sqrt(np.clip(1 - (y / .235) ** 2, 0, 1))


at = 12 + 44 * bones
for level in range(levels):
    n, m, w = struct.unpack_from("<III", d, at)
    count = np.frombuffer(bytes(d[at + 12:at + 12 + 4 * bones]), "<u4")
    q = at + 12 + 4 * bones
    I = np.frombuffer(d, ENTRY, m, q)
    P = np.zeros((n, 3))
    owner = np.repeat(np.arange(bones), count)
    for k in range(m):
        b = owner[k]
        P[I["i"][k]] += (I["p"][k] / 8192.0) @ FRAME[b] + B[b, :3] * (I["w"][k] / 8192.0)
    y, z = P[:, 1], P[:, 2]
    front = (P[:, 0] > .0) & (np.abs(y) < .20) & (z > .93) & (z < 1.43)
    goal = smock(y, z)
    e = .01
    slope = np.stack([np.ones(n), -(smock(y + e, z) - smock(y - e, z)) / (2 * e), -(smock(y, z + e) - smock(y, z - e)) / (2 * e)], 1)
    slope /= np.linalg.norm(slope, axis=1)[:, None]
    for k in range(m):
        v = I["i"][k]
        if front[v]:
            part = I["w"][k] / 8192.0
            I["p"][k] += np.round(FRAME[owner[k]] @ np.array([goal[v] - P[v, 0], 0, 0]) * part * 8192).astype("<i2")
            I["n"][k] = np.clip(np.round(FRAME[owner[k]] @ slope[v] * part * 127), -127, 127)
    at = q + m * 16 + n * 8 + w * 2
open(dressed, "wb").write(d)

at = 12 + 44 * bones
n, m, w = struct.unpack_from("<III", d, at)
count = np.frombuffer(d, "<u4", bones, at + 12)
q = at + 12 + 4 * bones
I = np.frombuffer(d, np.dtype([("p", "<i2", 3), ("w", "<i2"), ("n", "i1", 3), ("x", "i1"), ("i", "<u2"), ("y", "<u2")]), m, q)
q += m * 16
uv = np.frombuffer(d, "<f4", n * 2, q).reshape(n, 2)
W = np.frombuffer(d, "<u2", w, q + n * 8)
P, k = np.zeros((n, 3)), 0
for b in range(bones):
    h, t, z = B[b, :3], B[b, 3:6], B[b, 6:9]
    x = (t - h) / np.linalg.norm(t - h)
    R = np.stack([x, np.cross(z, x), z])
    for e in I[k:k + count[b]]:
        P[e["i"]] += (e["p"] / 8192.0) @ R + h * (e["w"] / 8192.0)
    k += count[b]
top = P[:, 2].max()
reach = np.abs(P[:, 1]).max()
bare = (P[:, 2] > top * .855) | (P[:, 2] < top * .05)
# Hände: das äußere Ende der Arme
far = np.linalg.norm(P - [0, 0, top * .8], axis=1)
arm = np.abs(P[:, 1]) > reach * .5
bare |= arm & (far > far[arm].max() - .20)
print("Höhe %.2f, Reichweite %.2f, bloße Punkte %d von %d" % (top, reach, bare.sum(), n))
pic = Image.open(source).convert("RGB")
X = np.asarray(pic).astype(float)
N = X.shape[0]
keep = np.zeros((N, N), bool)
body = np.zeros((N, N), bool)
torso = (np.abs(P[:, 1]) < .24) & (P[:, 2] > .93) & (P[:, 2] < top * .855) & (P[:, 0] > 0)
i = 0
while W[i]:
    s = W[i + 1:i + 1 + W[i]]
    for a in range(len(s) - 2):
        t = s[a:a + 3]
        if bare[t].sum() < 2 and torso[t].sum() < 3:
            continue
        x, y = uv[t, 0] * N, uv[t, 1] * N
        det = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0])
        if abs(det) < 1e-9:
            continue
        x0, x1, y0, y1 = int(max(x.min() - 2, 0)), int(min(x.max() + 3, N)), int(max(y.min() - 2, 0)), int(min(y.max() + 3, N))
        gx, gy = np.meshgrid(np.arange(x0, x1) + .5, np.arange(y0, y1) + .5)
        b = ((gx - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (gy - y[0])) / det
        c = ((x[1] - x[0]) * (gy - y[0]) - (gx - x[0]) * (y[1] - y[0])) / det
        (keep if bare[t].sum() > 1 else body)[y0:y1, x0:x1] |= np.minimum(np.minimum(1 - b - c, b), c) >= -.05
    i += 1 + W[i]
r, g, b = X[..., 0], X[..., 1], X[..., 2]
skin = (((r > g * 1.10) & (r > 70)) | body) & ~keep
soft = np.asarray(Image.fromarray((skin * 255).astype("u1")).filter(ImageFilter.MaxFilter(5)).filter(ImageFilter.GaussianBlur(1.5))) / 255.0 * ~keep
rng = np.random.default_rng(4)
yy, xx = np.mgrid[0:N, 0:N]
weave = 1 + .06 * np.sin(xx * 1.6) * np.sin(yy * 1.6) + rng.normal(0, .05, (N, N))
lum = X.mean(-1)
broad = np.asarray(Image.fromarray(lum.astype("u1")).filter(ImageFilter.GaussianBlur(5))).astype(float)
cloth = (np.clip(.46 + (lum - broad) / 500, .2, .6) * weave)[..., None] * np.array([232, 205, 165])
Image.fromarray(np.clip(X * (1 - soft[..., None]) + cloth * soft[..., None], 0, 255).astype("u1")).save(target, quality=93)
