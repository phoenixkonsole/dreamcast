"""Packs a car of TORCS for the console: DCC1, see sys/data.h. (c) 2026 Pascal Papara, GPL v3.

The models have more than 4000 triangles, much of it seats and dashboards behind the glass. The glass is dark here,
so what nobody can see is left out, and the rest gets simpler forms for further away.
"""
from __future__ import annotations

import struct

import numpy as np

from . import ac3d
from .simple import CORNER, simplify
from .tex import encode, mesh_bytes

FORMS = (1200, 480, 230, 90)                # triangles near, middle, far
GLASS = np.array((22, 26, 32))


def seen(tris, size=300):
    """which triangles show from somewhere outside"""
    out = np.zeros(len(tris), bool)
    mid = (tris.reshape(-1, 3).max(0) + tris.reshape(-1, 3).min(0)) / 2
    r = np.linalg.norm(tris.reshape(-1, 3) - mid, axis=1).max()
    for el in (-.15, .12, .45, .9, 1.45):
        for az in np.arange(0, 2 * np.pi, np.pi / 6 if el < 1 else np.pi / 2):
            d = np.array((np.cos(az) * np.cos(el), np.sin(az) * np.cos(el), np.sin(el)))
            x = np.array((-np.sin(az), np.cos(az), 0))
            y = np.cross(d, x)
            p = tris - mid
            q = np.stack((p @ x, p @ y), -1) / r * size / 2 + size / 2
            z = p @ d
            depth, who = np.full((size, size), -1e9), np.full((size, size), -1)
            lo, hi = np.floor(q.min(1)).astype(int).clip(0), np.ceil(q.max(1)).astype(int).clip(None, size - 1)
            for i in range(len(tris)):
                a, b, c = q[i]
                det = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
                if abs(det) < 1e-6:
                    continue
                gx, gy = np.arange(lo[i, 0], hi[i, 0] + 1), np.arange(lo[i, 1], hi[i, 1] + 1)[:, None]
                u = ((gx - a[0]) * (c[1] - a[1]) - (gy - a[1]) * (c[0] - a[0])) / det
                v = ((b[0] - a[0]) * (gy - a[1]) - (b[1] - a[1]) * (gx - a[0])) / det
                h = z[i, 0] + u * (z[i, 1] - z[i, 0]) + v * (z[i, 2] - z[i, 0])
                part = np.s_[lo[i, 1]:hi[i, 1] + 1, lo[i, 0]:hi[i, 0] + 1]
                m = (u >= 0) & (v >= 0) & (u + v <= 1) & (h > depth[part])
                depth[part][m] = h[m]
                who[part][m] = i
            out[np.unique(who[who >= 0])] = True
    return out


def flat(rgba):
    a = rgba[..., 3:4] / 255
    out = np.full(rgba.shape, 255, np.uint8)
    out[..., :3] = np.rint(rgba[..., :3] * a + GLASS * (1 - a))
    return out


def wheel(sides, faces=True):
    """a wheel of radius 1 and half width 1, its axle along y. The picture: four times the rim, the faster the more blurred; the edge is rubber"""
    a = np.arange(sides + 1) * 2 * np.pi / sides
    c, s = np.cos(a), np.sin(a)
    pos, norm, uv = [], [], []
    dark = (.01, .01)

    def quad(p, n, t):
        for k in ((0, 1, 2), (0, 2, 3)):
            pos.append([p[i] for i in k])
            norm.append([n[i] for i in k])
            uv.append([t[i] for i in k])
    for i in range(sides):
        p = [(c[i], -1, s[i]), (c[i], 1, s[i]), (c[i + 1], 1, s[i + 1]), (c[i + 1], -1, s[i + 1])]
        n = [(c[i], 0, s[i]), (c[i], 0, s[i]), (c[i + 1], 0, s[i + 1]), (c[i + 1], 0, s[i + 1])]
        quad(p, n, [dark] * 4)
    for side in (1, -1):                    # fans as strips
        for i in range(1, sides - 1):
            k = (0, i, i + 1)
            pos.append([(c[j], side, s[j]) for j in k])
            norm.append([(0, side, 0)] * 3)
            uv.append([(.25 + .25 * c[j], .25 + .25 * s[j]) for j in k])
    return np.array(pos, float), np.array(norm, float), np.array(uv, float)


def pack(model, finder, skins, wheel_pic, name):
    parts = [p for p in ac3d.load(model) if len(p.pos)]
    pos, norm, uv = (np.concatenate([getattr(p, k) for p in parts]) for k in ("pos", "norm", "uv"))
    was = len(pos)
    m = seen(pos)
    pos, norm, uv = pos[m], norm[m], uv[m]
    blob, table, counts = b"", b"", []
    base = 128
    forms = []
    full = np.zeros((len(pos), 3), CORNER)
    full["p"], full["n"], full["uv"] = pos, norm, uv
    look = flat(skins[0])
    for goal in FORMS:                                  # each from the full one, and what its picture shows stays where it is
        if "ow" in name:                                    # thin wings all over
            goal = max(goal, 400) if goal > 100 else goal
        c = simplify(full, np.zeros(len(full)), goal, look, wcol=.02, step=.03)[0]
        forms.append((c["p"].astype(float), c["n"].astype(float), c["uv"].astype(float)))
    wheels = [wheel(14), wheel(8)]
    for p, n, t in forms[:3] + wheels + forms[3:]:
        nv, ni, data = mesh_bytes(p, n, t)
        table += struct.pack("<HHI", nv, ni, base + len(blob))
        blob += data
        counts.append(len(p))
    done = [encode(flat(s), 256) for s in skins]
    side = max(d[1] for d in done)
    done = [d if d[1] == side else encode(np.repeat(np.repeat(flat(s), 2, 0), 2, 1), side) for d, s in zip(done, skins)]
    rim = encode(flat(wheel_pic), 128)
    a = forms[0][0].reshape(-1, 3)
    out = b""
    blob += bytes(-(base + len(blob)) % 32)
    head = b"DCC1" + struct.pack("<6I", len(done), side, len(done[0][0]), rim[1], len(rim[0]), base + len(blob))
    head += struct.pack("<6f", *a.min(0), *a.max(0)) + table
    assert len(head) <= base
    out = head.ljust(base, b"\0") + blob + b"".join(d[0] for d in [rim] + done)
    print(f"{name}: {was} triangles, {counts} left, {len(done)} paints of {side}, {len(out) // 1024} KB")
    return out
