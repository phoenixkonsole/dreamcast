"""Triangles: rows of them for the chip, fewer of them, light on them.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import numpy as np

END = 0x8000


def strips(tris) -> list[int]:
    """rows in which each triangle shares two corners with the one before; the last corner of a row has END.
    Which way round does not matter: the chip shows both sides"""
    tris = [tuple(t) for t in np.asarray(tris).tolist() if len(set(t)) == 3]
    edges, free, out = {}, [True] * len(tris), []
    for i, (a, b, c) in enumerate(tris):
        for e in ((a, b), (b, c), (c, a)):
            edges.setdefault(e if e[0] < e[1] else e[::-1], []).append(i)

    def follow(i, order):
        row, used = [tris[i][k] for k in order], {i: 1}
        while True:
            a, b = row[-2:]
            for j in edges[(a, b) if a < b else (b, a)]:
                if free[j] and j not in used:
                    break
            else:
                return row, used
            used[j] = 1
            row.append(next(v for v in tris[j] if v != a and v != b))
    todo = list(range(len(tris)))
    for i in todo:
        if free[i]:
            row, used = max((follow(i, o) for o in ((0, 1, 2), (1, 2, 0), (2, 0, 1))), key=lambda x: len(x[0]))
            back, more = follow(i, (2, 1, 0)) if len(used) == 1 else (row, used)
            if len(more) > len(used):
                row, used = back, more
            for j in used:
                free[j] = False
            out += row[:-1] + [row[-1] | END]
    return out


def _joined(keys, tris):
    """corners with the same key become one; also says which old corner each new one is"""
    _, first, inv = np.unique(keys, axis=0, return_index=True, return_inverse=True)
    t = inv.reshape(-1)[tris]
    return first, t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 2] != t[:, 0])]


def fewer(pos, uv, tris, want):
    """a model with about so many triangles (meshoptimizer)"""
    pos, uv, tris = np.asarray(pos, np.float32), np.asarray(uv, np.float32), np.asarray(tris, int)
    if len(tris) <= want:
        return pos, uv, tris
    import ctypes as c
    from meshoptimizer import SIMPLIFY_PRUNE, _loader
    call = _loader.lib.meshopt_simplifyWithAttributes
    call.restype, z = c.c_size_t, c.c_size_t
    call.argtypes = [c.c_void_p, c.c_void_p, z, c.c_void_p, z, z, c.c_void_p, z, c.c_void_p, z, c.c_void_p, z, c.c_float, c.c_uint, c.c_void_p]
    size = np.ptp(pos, 0).max() + 1e-9
    place, pic = np.rint(pos / size * 3000).astype(int), np.rint(uv * 400).astype(int)

    def run(first, t):
        out, p, u, i, w = np.zeros(t.size, np.uint32), np.ascontiguousarray(pos[first]), np.ascontiguousarray(uv[first]), np.ascontiguousarray(t, np.uint32), np.array([.12, .12], np.float32)
        n = call(out.ctypes.data, i.ctypes.data, i.size, p.ctypes.data, len(p), 12, u.ctypes.data, 8, w.ctypes.data, 2, None, int(want) * 3, 1.0, SIMPLIFY_PRUNE, None)
        used, q = np.unique(out[:n], return_inverse=True)
        return p[used], u[used], q.reshape(-1, 3)
    first, t = _joined(np.hstack((place, pic)), tris)
    if len(t) <= want:
        return pos[first], uv[first], t
    p, u, q = run(first, t)
    if 4 <= len(q) <= want * 1.2:
        return p, u, q
    first, t = _joined(place, tris)                     # too many tears in the picture: the shape alone, then the picture again
    p, _, q = run(first, t) if len(t) > want else (pos[first], None, t)
    if len(q) > want * 1.2 or len(q) < 4:
        p, q = _clump(pos[first], t, max(want, 12))
    return _paint(p, q, pos, uv, tris)


def _clump(p, q, want):
    size, low, best = np.ptp(p, 0).max() + 1e-9, p.min(0), None
    a, b = 1.5, 64.0                                    # squares along the longest side
    for _ in range(9):
        n = (a * b) ** .5
        _, inv = np.unique(np.floor((p - low) / size * n + .25).astype(int), axis=0, return_inverse=True)
        inv = inv.reshape(-1)
        t = inv[q]
        t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 2] != t[:, 0])]
        if len(t):
            _, once = np.unique(np.sort(t, 1), axis=0, return_index=True)
            t = t[np.sort(once)]
        if len(t) <= want:
            many = np.bincount(inv)
            if len(t) >= 4 or best is None:
                best = np.stack([np.bincount(inv, p[:, k]) / many for k in range(3)], 1).astype(np.float32), t
            a = n
        else:
            b = n
    return best


def _paint(p, q, pos, uv, tris):
    """picture places of the new triangles: from the nearest old one that looks the same way"""
    a, b, c = pos[tris[:, 0]], pos[tris[:, 1]], pos[tris[:, 2]]
    n = np.cross(b - a, c - a)
    area = np.linalg.norm(n, axis=1) + 1e-12
    n, mid = n / area[:, None], (a + b + c) / 3
    P = p[q]
    m = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    m /= np.linalg.norm(m, axis=1, keepdims=True) + 1e-12
    centre, size = P.mean(1), np.ptp(pos, 0).max()
    out_uv = np.zeros((len(q), 3, 2), np.float32)
    for i in range(len(q)):
        d = np.linalg.norm(mid - centre[i], axis=1) - np.sqrt(area) * .5 + size * .15 * (1 - n @ m[i])
        k = int(np.argmin(d))
        e, f, g = b[k] - a[k], c[k] - a[k], P[i] - a[k]
        ee, ef, ff = e @ e, e @ f, f @ f
        det = ee * ff - ef * ef
        if det < 1e-14:
            out_uv[i] = uv[tris[k]].mean(0)
            continue
        ge, gf = g @ e, g @ f
        u, v = (ff * ge - ef * gf) / det, (ee * gf - ef * ge) / det
        u, v = u.clip(-.6, 1.6), v.clip(-.6, 1.6)
        A, B, C = uv[tris[k]]
        out_uv[i] = A + u[:, None] * (B - A) + v[:, None] * (C - A)
    return _weld(p, q, out_uv)


def _weld(p, q, uv, near=.035):
    """corners at one place with almost the same picture place become one: only then there are rows"""
    corners, idx, pos, out = {}, np.zeros_like(q), [], []
    for i, tri in enumerate(q.tolist()):
        for k, v in enumerate(tri):
            u = uv[i, k]
            for j in corners.setdefault(v, []):
                s, n = out[j]
                if abs(s[0] / n - u[0]) < near and abs(s[1] / n - u[1]) < near:
                    out[j] = (s + u, n + 1)
                    break
            else:
                j = len(out)
                corners[v].append(j)
                pos.append(p[v])
                out.append((u.astype(np.float64), 1))
            idx[i, k] = j
    return np.array(pos, np.float32), np.array([s / n for s, n in out], np.float32), idx


def normals(pos, tris, smooth=True):
    """of each corner, from the triangles around the same place"""
    p = pos[tris]
    n = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    key, inv = np.unique(np.rint(pos / (np.ptp(pos, 0).max() + 1e-9) * 4000).astype(int), axis=0, return_inverse=True)
    inv = inv.reshape(-1)
    s = np.zeros((len(key), 3))
    for k in range(3):
        np.add.at(s, inv[tris[:, k]], n)
    s = s[inv]
    return s / (np.linalg.norm(s, axis=1, keepdims=True) + 1e-12)
