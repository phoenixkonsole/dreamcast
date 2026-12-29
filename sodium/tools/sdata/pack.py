"""Writes the files the console loads; src/data.h describes them. (c) 2026 Pascal Papara. GPL v3."""
from __future__ import annotations

import struct

import numpy as np

from . import pictures
from .city import SWAP
from .town import CELL, PROFILE, spread

END = 0x8000
TEXTURES = 3_130_000                    # bytes of the video memory for one city


def strips(tris) -> list[int]:
    """rows of triangles in which each shares two corners with the one before; the last corner of a row has END"""
    tris = [tuple(map(int, t)) for t in tris if len(set(map(int, t))) == 3]
    edges, free, out = {}, [True] * len(tris), []
    for i, t in enumerate(tris):
        for a, b in ((0, 1), (1, 2), (2, 0)):
            edges.setdefault((min(t[a], t[b]), max(t[a], t[b])), []).append(i)

    def follow(i, order):
        row, used = [tris[i][k] for k in order], [i]
        while True:
            a, b = row[-2], row[-1]
            for j in edges[(a, b) if a < b else (b, a)]:
                if free[j] and j not in used:
                    break
            else:
                return row, used
            used.append(j)
            row.append(next(v for v in tris[j] if v != a and v != b))

    def alone(i):
        t = tris[i]
        return sum(free[j] for a, b in ((0, 1), (1, 2), (2, 0)) for j in edges[(min(t[a], t[b]), max(t[a], t[b]))])
    for i in sorted(range(len(tris)), key=alone):
        if free[i]:
            row, used = max((follow(i, o) for o in ((0, 1, 2), (1, 2, 0), (2, 0, 1))), key=lambda x: len(x[0]))
            for j in used:
                free[j] = False
            out += row[:-1] + [row[-1] | END]
    return out


def bright(c, by=2.0):
    """0x7f is once the picture in the colours of the corners. Lifted a little: a television is darker than a monitor"""
    x = np.clip(c[..., :3].astype(float) * by / 255, 0, 1) ** .82
    return (x * 255).astype(np.uint32)


VERT = np.dtype([("p", "<i2", 3), ("uv", "<i2", 2), ("z", "<i2"), ("c", "<u4")])


def _shape(job):
    """one shape: head without places, corners, batches [(picture, numbers)]"""
    v, uv, col, tris, tex, pics = job
    mid = (v.max(0) + v.min(0)) / 2
    scale = max(float(np.abs(v - mid).max()) / 32000, 1e-6)
    shift = np.zeros((len(v), 2))
    rec, rows, base = [], [], 0
    for t in np.unique(tex):                    # each picture has its own corners: where it repeats often it starts near nought
        k = tris[tex == t]
        use, at = np.unique(k, return_inverse=True)
        at = at.reshape(-1, 3)
        w = uv[use].astype(float)
        w = w - np.floor(np.median(w, 0))
        r = np.zeros(len(use), VERT)
        r["p"] = np.rint((v[use] - mid) / scale)[:, SWAP]
        r["uv"] = np.rint(w * 1024).clip(-32767, 32767)
        c = bright(col[use])
        a = np.minimum(col[use, 3].astype(np.uint32) * 2, 255)
        r["c"] = a << 24 | c[:, 0] << 16 | c[:, 1] << 8 | c[:, 2]
        r, back = np.unique(r, return_inverse=True)
        rows.append((int(t), np.array(strips(back.reshape(-1)[at] + base), "<u2")))
        rec.append(r)
        base += len(r)
    return mid, scale, np.concatenate(rec).tobytes(), base, [(pics[min(t, len(pics) - 1)] if len(pics) else 0, x) for t, x in rows if len(x)]


def _nothing(_):
    pass


def _picture(job):
    return pictures.encode(*job)


def choose_sides(pics, weight, budget):
    """how large each picture may be: what covers much of what is seen gets more"""
    order = np.argsort(-np.asarray(weight))
    sides, room = [0] * len(pics), budget - sum(pictures.size_of(min(32, pictures.side_of(p.shape, 32))) for p in pics)
    for k in range(len(pics)):
        sides[k] = pictures.side_of(pics[k].shape, 32)
    for most in (64, 128, 256):
        for k in order:
            s = pictures.side_of(pics[k].shape, most)
            more = pictures.size_of(s) - pictures.size_of(sides[k])
            if s > sides[k] and more <= room:
                sides[k], room = s, room - more
    return sides


def pack_town(t, name="", lamps=(), sky=None) -> bytes:
    """SNT1"""
    city, shapes, number, jobs = t.city, [], {}, []
    for c in t.cells + t.small:
        for i, m in c:
            s = t.things[i].shapes[m]
            if id(s) not in number:
                number[id(s)] = len(shapes)
                shapes.append(s)
    if sky is not None:
        number[id(sky)] = len(shapes)
        shapes.append(sky)
    for s in shapes:
        jobs.append((s.v, s.uv, s.col, s.tris, s.tex, [int(p) for p in s.pics]))
    done = spread(_shape, jobs, _nothing, None)
    # --- pictures: how much each is used, by the triangles it lies on in all lists
    used, weight = {}, {}
    area = [float(np.linalg.norm(np.cross(s.v[s.tris[:, 1]] - s.v[s.tris[:, 0]], s.v[s.tris[:, 2]] - s.v[s.tris[:, 0]]), axis=1).sum()) for s in shapes]
    times = np.zeros(len(shapes))
    for c in t.cells:
        for i, m in c:
            times[number[id(t.things[i].shapes[m])]] += 1
    for k, d in enumerate(done):
        for p, x in d[4]:
            used.setdefault(p, len(used))
            weight[p] = weight.get(p, 0) + (area[k] + 5) * (times[k] + 1) / len(d[4])
    raw, kinds, wet = [], [], []
    for p in used:
        q = city.pictures.get(p)
        rgba = q.rgba() if q else np.full((8, 8, 4), (60, 60, 66, 255), np.uint8)
        k, w = pictures.kind_of(q) if q else (0, False)
        if k == pictures.PLAIN:
            w = float(rgba[:, :, 3].mean()) if w else 0
        raw.append(rgba)
        kinds.append(k)
        wet.append(int(w))
    sides = choose_sides(raw, [weight[p] for p in used], TEXTURES)
    data = spread(_picture, list(zip(raw, kinds, sides)), _nothing, None)
    table, body = b"", b""
    for d, s, k, w in zip(data, sides, kinds, wet):
        table += struct.pack("<IHBB", len(body), s, k, w)
        body += d + bytes(-len(d) % 32)
    # --- shapes
    heads, verts, batches, index, nv, nb, ni, most = b"", [], b"", [], 0, 0, 0, 0
    order = {pictures.PLAIN: 0, pictures.HOLES: 1, pictures.THROUGH: 2, pictures.LIGHT: 3}
    for (mid, scale, v, n, rows) in done:
        rows = sorted(rows, key=lambda r: (order[kinds[used[r[0]]]], used[r[0]]))
        some = sum(kinds[used[r[0]]] == pictures.PLAIN for r in rows)
        heads += struct.pack("<fIIHBB", scale, nv, nb, n, len(rows), some)
        for p, x in rows:
            batches += struct.pack("<HHI", used[p], len(x), ni)
            index.append(x.tobytes())
            ni += len(x)
        nb += len(rows)
        nv += n
        verts.append(v)
        most = max(most, n)
    # --- things
    rec = np.zeros(len(t.things), [("turn", "<f4", 9), ("at", "<f4", 3), ("r", "<f4"), ("shape", "<u2", 3), ("flags", "<u2")])
    for i, x in enumerate(t.things):
        w = x.turn[:, SWAP][SWAP]               # rows: where x, y and z of the shape go
        rec[i]["turn"], rec[i]["r"], rec[i]["flags"] = w.ravel(), t.radius[i], x.flags & 12
        rec[i]["at"] = t.centre[i]
        rec[i]["shape"] = [number.get(id(s), 0xFFFF) if s is not None else 0xFFFF for s in x.shapes]
    for k, i in enumerate(t.loose):             # what a car can knock over: which one
        rec[i]["flags"] |= 1 | (k + 1) << 4
    cells, lists = b"", []
    at = 0
    for c in t.cells + t.small:
        cells += struct.pack("<II", at, len(c))
        lists += [i | m << 14 for i, m in c]
        at += len(c)
    if len(t.things) >= 1 << 14 or len(shapes) >= 0xFFFF:
        raise ValueError("too many things along this race")
    # --- road
    n = len(t.pos)
    node = np.zeros(n, [("p", "<f4", 3), ("r", "<f4", 3), ("w", "<f4", 2), ("h", "<i2", PROFILE), ("z", "<u2", 3)])
    node["p"], node["r"], node["w"] = t.pos, t.right, np.stack((t.left_w, t.right_w), 1)
    node["h"] = np.rint((t.height - t.pos[:, 1:2]) * 100).clip(-32000, 32000)
    node["z"][:, 0] = t.leaves
    light = b"".join(struct.pack("<4fI", *x) for x in lamps)
    parts = [node.tobytes(), rec.tobytes(), cells, np.array(lists, "<u2").tobytes(), heads, batches, b"".join(index), b"".join(verts), light, table, body]
    at, offsets = 160, []
    for k, p in enumerate(parts):
        parts[k] = p + bytes(-len(p) % 32)
        offsets.append(at)
        at += len(parts[k])
    head = b"SNT1" + struct.pack("<12I", at, n, len(t.things), len(t.cells) * 2, CELL, len(shapes), len(used), len(lamps), most, int(t.closed),
                                 number[id(sky)] if sky is not None else 0xFFFFFFFF, len(parts[10])) + struct.pack("<11I", *offsets)
    return (head + name.encode("ascii", "replace")[:31].ljust(32, b"\0")).ljust(160, b"\0") + b"".join(parts)
