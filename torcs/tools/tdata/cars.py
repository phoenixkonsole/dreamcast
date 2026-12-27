"""Packs a car of TORCS for the console: DCC1, see sys/data.h. (c) 2026 Pascal Papara, GPL v3.

The models have more than 4000 triangles, much of it seats and dashboards behind the glass. The glass is dark here,
so what nobody can see is left out, and the rest gets simpler forms for further away.
"""
from __future__ import annotations

import heapq
import struct
from types import SimpleNamespace

import numpy as np

from . import ac3d
from .tex import encode, mesh_bytes

FORMS = (1100, 420, 130)                # triangles near, middle, far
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


def simplify(pos, norm, uv, goal):
    """collapses edges, the one that changes the form least first, until so many triangles are left. Corners keep their place in the picture"""
    v, idx = np.unique(np.rint(pos.reshape(-1, 3) * 2000).astype(int), axis=0, return_inverse=True)
    v = v / 2000
    tri = [list(map(int, t)) for t in idx.reshape(-1, 3)]
    at = [[(tuple(np.round(uv[i, k], 4)), tuple(norm[i, k])) for k in range(3)] for i in range(len(tri))]
    alive = [len(set(t)) == 3 for t in tri]
    of = [set() for _ in v]
    quad = np.zeros((len(v), 4, 4))
    edges = {}
    for i, t in enumerate(tri):
        if not alive[i]:
            continue
        n = np.cross(v[t[1]] - v[t[0]], v[t[2]] - v[t[0]])
        area = np.linalg.norm(n)
        if area < 1e-10:
            alive[i] = False
            continue
        n /= area
        p = np.append(n, -n @ v[t[0]])
        for k in range(3):
            of[t[k]].add(i)
            quad[t[k]] += np.outer(p, p) * area
            edges.setdefault(frozenset((t[k], t[(k + 1) % 3])), []).append((i, n))
    for e, who in edges.items():                        # open edges stay where they are
        if len(who) == 1:
            a, b = e
            d = v[b] - v[a]
            m = np.cross(d, who[0][1])
            l = np.linalg.norm(m)
            if l > 1e-9:
                p = np.append(m / l, -(m / l) @ v[a])
                for x in (a, b):
                    quad[x] += np.outer(p, p) * (d @ d) * 3
    version = [0] * len(v)
    heap = []

    def push(a, b):
        p = np.append(v[b], 1)
        q = quad[a] + quad[b]
        heapq.heappush(heap, (float(p @ q @ p) + 1e-7 * float(((v[a] - v[b]) ** 2).sum()), a, b, version[a], version[b]))
    for a, b in map(tuple, edges):
        push(a, b)
        push(b, a)
    left = sum(alive)
    while left > goal and heap:
        cost, a, b, va, vb = heapq.heappop(heap)
        if version[a] != va or version[b] != vb or not of[a] or not of[b]:
            continue
        gone = of[a] & of[b]
        if not gone:
            continue
        becomes = {}
        for i in gone:
            becomes[at[i][tri[i].index(a)][0]] = at[i][tri[i].index(b)]
        ok = True
        for i in of[a] - gone:
            t = tri[i]
            k = t.index(a)
            if at[i][k][0] not in becomes:              # a seam in the picture
                ok = False
                break
            p, q = v[t[(k + 1) % 3]], v[t[(k + 2) % 3]]
            n0, n1 = np.cross(p - v[a], q - v[a]), np.cross(p - v[b], q - v[b])
            l0, l1 = np.linalg.norm(n0), np.linalg.norm(n1)
            if l1 < 1e-9 or n0 @ n1 < .25 * l0 * l1:
                ok = False
                break
        if not ok:
            continue
        for i in gone:
            alive[i] = False
            left -= 1
            for x in tri[i]:
                of[x].discard(i)
        for i in list(of[a]):
            k = tri[i].index(a)
            at[i][k] = becomes[at[i][k][0]]
            tri[i][k] = b
            of[b].add(i)
        of[a] = set()
        quad[b] += quad[a]
        version[a] += 1
        version[b] += 1
        for x in {x for i in of[b] for x in tri[i]} - {b}:
            push(x, b)
            push(b, x)
    keep = [i for i in range(len(tri)) if alive[i]]
    return (np.array([[v[x] for x in tri[i]] for i in keep]), np.array([[at[i][k][1] for k in range(3)] for i in keep]),
            np.array([[at[i][k][0] for k in range(3)] for i in keep]))


def mesh(pos, norm, uv):
    n = len(pos)
    return mesh_bytes(SimpleNamespace(verts=pos.reshape(-1, 3), norms=norm.reshape(-1, 3), tris=np.arange(n * 3).reshape(-1, 3), uv=uv))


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
    for goal in FORMS:
        if goal < len(pos):
            pos, norm, uv = simplify(pos, norm, uv, goal)
        forms.append((pos, norm, uv))
    wheels = [wheel(14), wheel(8)]
    for p, n, t in forms + wheels:
        nv, ni, data = mesh(p, n, t)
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
