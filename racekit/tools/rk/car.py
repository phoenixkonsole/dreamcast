"""Cars for the console, RKC1: see rk_data.h. Leaves out what nobody can see and makes the rest coarser.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import struct

import numpy as np

from . import mesh, tex

BODY, INSIDE, GLASS, FRONT, REAR = range(5)
HEAD = 392


def visible(parts, clear=(), turns=40, res=360):
    """for each part which triangles are seen from somewhere outside; parts: tris[n, 3, 3]; clear: numbers of parts one can look through"""
    pts, who, base = [], [], 0
    rand = np.random.RandomState(7)
    for i, t in enumerate(parts):
        area = np.linalg.norm(np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]), axis=1) / 2
        k = np.clip(np.ceil(area * 2500), 1, 400).astype(int)
        w = np.repeat(np.arange(len(t)), k)
        a, b = rand.rand(2, len(w), 1)
        over = (a + b > 1)
        a, b = np.where(over, 1 - a, a), np.where(over, 1 - b, b)
        pts.append(t[w, 0] + a * (t[w, 1] - t[w, 0]) + b * (t[w, 2] - t[w, 0]))
        who.append(w + base)
        base += len(t)
    see_through = np.concatenate([np.full(len(p), i in clear) for i, p in enumerate(pts)])
    pts, who = np.concatenate(pts), np.concatenate(who)
    pts = pts - (pts.min(0) + pts.max(0)) / 2
    size, hits = np.linalg.norm(pts, axis=1).max() * 2.02, np.zeros(base, int)
    for i in range(turns):
        z = 1 - (i + .5) / turns * 1.35                 # not from far below
        a = i * 2.39996
        d = np.array((np.cos(a) * (1 - z * z) ** .5, np.sin(a) * (1 - z * z) ** .5, z))
        u = np.cross(d, (0, 0, 1.0))
        u /= np.linalg.norm(u)
        v = np.cross(u, d)
        cell = ((pts @ u / size + .5) * res).astype(int) * res + ((pts @ v / size + .5) * res).astype(int)
        deep, solid = pts @ d, ~see_through
        top = np.full(res * res, -1e9)
        np.maximum.at(top, cell[solid], deep[solid])
        hits += np.bincount(who[deep > top[cell] - .02], minlength=base)
    out, at = [], 0
    for t in parts:
        out.append(hits[at:at + len(t)] > 0)
        at += len(t)
    return out


def _mesh(pos, uv, tris, shine):
    used, tris = np.unique(tris, return_inverse=True)
    pos, uv, tris = pos[used], uv[used], tris.reshape(-1, 3)
    nrm = mesh.normals(pos, tris)
    uv = uv - np.floor(uv.min(0) + 1e-4)
    rec = np.zeros(len(pos), [("p", "<i2", 3), ("n", "i1", 4), ("uv", "<i2", 2)])
    rec["p"] = np.rint(pos * 4096).clip(-32767, 32767)
    rec["n"][:, :3] = np.rint(nrm * 127)
    rec["n"][:, 3] = shine
    rec["uv"] = np.rint(uv * 1024).clip(-32767, 32767)
    v, inv = np.unique(rec, return_inverse=True)
    s = np.array(mesh.strips(inv.reshape(-1)[tris]), "<u2")
    data = v.tobytes() + s.tobytes()
    return data + bytes(-len(data) % 32), len(v), len(s)


def write(name, parts, skins, pics, nwheel, paints, places=(), near=2300, far=450, wheel=(200, 48)) -> bytes:
    """parts: {BODY..REAR: (pos, uv, tris, shine)}, axes of the car; skins: pictures of the body; pics: those of the others"""
    parts = dict(parts)
    shown = [k for k in (BODY, INSIDE, GLASS) if k in parts]
    for k, ok in zip(shown, visible([parts[k][0][parts[k][2]] for k in shown], [i for i, k in enumerate(shown) if k == GLASS])):
        pos, uv, tris, shine = parts[k]
        parts[k] = (pos, uv, tris[ok], shine)
    area = {k: float(np.linalg.norm(np.cross(*(parts[k][0][parts[k][2]][:, i] - parts[k][0][parts[k][2]][:, 0] for i in (1, 2))), axis=1).sum()) for k in shown}
    total = sum(area.values())
    body, table = b"", []
    size = HEAD + 0
    size += -size % 32
    for lod in (0, 1):
        for k in range(5):
            if k not in parts or not len(parts[k][2]):
                table.append((0, 0, 0, 0, 0))
                continue
            pos, uv, tris, shine = parts[k]
            want = wheel[lod] if k in (FRONT, REAR) else max(24, (near, far)[lod] * area[k] / total)
            p, t, i = mesh.fewer(pos, uv, tris, int(want)) if len(tris) > want else (pos, uv, tris)
            data, nv, ni = _mesh(p, t, i, shine)
            table.append((size + len(body), nv, ni, k, 0))
            body += data
    recs, step = [], 0
    for k, some in enumerate([skins] + [[pics[x]] if x in pics else [] for x in (INSIDE, GLASS, FRONT, REAR)]):
        for j, rgba in enumerate(some):
            data, w, h, flags = tex.encode(rgba, 256 if k < 2 else 128, holes=False)
            data += bytes(-len(data) % 32)
            if j == 0:
                recs.append((size + len(body), len(data), w, h, flags, 0))
                step = len(data) if k == 0 else step
            body += data
        if not some:
            recs.append((0, 0, 0, 0, 0, 0))
    r = max(float(np.linalg.norm(parts[k][0], axis=1).max()) for k in shown)
    head = b"RKC1" + struct.pack("<3I", size + len(body), len(skins), nwheel) + name.encode()[:31].ljust(32, b"\0") + struct.pack("<2f", r, 1) + b"".join(struct.pack("<I4H", *t) for t in table) + b"".join(struct.pack("<2I4H", *t) for t in recs)
    head += struct.pack("<2I8I", step, 0, *(list(paints) + [0] * 8)[:8])
    head += np.array([*places, *[(0, 0, 0)] * 8][:8], "<f4").tobytes()
    assert len(head) <= size, len(head)
    return head.ljust(size, b"\0") + body
