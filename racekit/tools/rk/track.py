"""Collects what is to be seen of a track and writes it: RKT1 with everything but the pictures, RKX1 with those. See rk_data.h.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import struct

import numpy as np

from . import tex as pictures
from .mesh import strips

SOLID, HOLES, GLASS, FADE = 0, 1, 2, 3
FAR = 1e9


def argb(c, a=255):
    r, g, b = (int(min(255, max(0, x * 255))) for x in c[:3])
    return a << 24 | r << 16 | g << 8 | b


class Track:
    def __init__(self, name):
        self.name, self.pics, self.parts, self.hgt, self.solid = name, [], [], b"", (b"", b"")
        self.ground, self.layers, self.trees, self.kinds, self.fluids, self.game = np.zeros(0, "<u2"), [], [], [], [], b""
        self.sun, self.ambient, self.direct, self.fog, self.fogs = (0, 0, 1), (.5, .5, .5), (.5, .5, .5), (.6, .7, .8), (200, 800)
        self.loose = []                                 # x, y, z, radius, height, first block, how many
        self.sky, self.skyyaw, self.map, self.mapat = 0xFFFF, 0.0, 0xFFFF, (0, 0, 1)
        self.start = self.start2 = (0,) * 8
        self._known = {}

    def picture(self, rgba, limit=128, mip=True, holes=None, key=None) -> int:
        if key is not None and key in self._known:
            return self._known[key]
        self.pics.append((rgba() if callable(rgba) else rgba, limit, mip, holes))
        if key is not None:
            self._known[key] = len(self.pics) - 1
        return len(self.pics) - 1

    def add(self, tex, pos, uv, col, kind=SOLID, alpha=255, near=0.0, far=FAR, cell=48.0, loose=None):
        """loose: number of a thing that can fly away. Triangles: pos[n, 3, 3], uv[n, 3, 2], col[n, 3, 3] from 0 to 1"""
        pos = np.asarray(pos, np.float32).reshape(-1, 3, 3)
        if len(pos):
            self.parts.append((tex, pos, np.asarray(uv, np.float32).reshape(-1, 3, 2), np.broadcast_to(np.asarray(col, np.float32), pos.shape), kind, alpha, near, far, cell, loose))

    def _blocks(self):
        groups = {}
        for tex, pos, uv, col, kind, alpha, near, far, cell, loose in self.parts:
            where = np.floor(pos[:, :, :2].mean(1) / cell).astype(int) if loose is None else np.tile((loose, -9999), (len(pos), 1))
            for w in np.unique(where, axis=0):
                m = (where == w).all(1)
                groups.setdefault((near, far, cell, *w), []).append((tex, kind, alpha, pos[m], uv[m], col[m]))
        blocks, batches, verts, index, nv, nb, ni = [], [], [], [], 0, 0, 0
        for (near, far, cell, *_), some in groups.items():
            every = np.concatenate([s[3].reshape(-1, 3) for s in some])
            centre = (every.min(0) + every.max(0)) / 2
            if _[1] == -9999:
                thing = self.loose[_[0]]
                thing[5:] = (thing[5] if thing[6] else len(blocks)), thing[6] + 1
            else:
                centre[:2] = (np.array(_[-2:]) + .5) * cell   # the same for every shape of this place, so one goes when the other comes
            scale = max(float(np.abs(every - centre).max()) / 32000, 1 / 1024)
            base, first = 0, nb
            for tex, kind, alpha in sorted({s[:3] for s in some}):
                pos, uv, col = (np.concatenate([s[k] for s in some if s[:3] == (tex, kind, alpha)]) for k in (3, 4, 5))
                shift = np.floor(uv.min((0, 1)) + 1e-4)
                uv = uv - shift if (uv - shift).max() < 31 else uv - np.floor(uv.min(1, keepdims=True) + 1e-4)
                rec = np.zeros(len(pos) * 3, [("p", "<i2", 3), ("c", "<u2"), ("uv", "<i2", 2)])
                rec["p"] = np.rint((pos.reshape(-1, 3) - centre) / scale)
                rec["c"] = pictures.words(np.rint(col.reshape(-1, 3).clip(0, 1) * 255), False)
                rec["uv"] = np.rint(uv.reshape(-1, 2) * 1024).clip(-32000, 32000)
                v, inv = np.unique(rec, return_inverse=True)
                if base + len(v) > 32000:
                    raise ValueError("a part of this track is too large")
                s = np.array(strips(inv.reshape(-1, 3)), "<u2")
                if not len(s):
                    continue
                s = ((s & 0x7FFF) + base) | (s & 0x8000)
                batches.append(struct.pack("<HBBII", tex, kind, alpha, ni, len(s)))
                verts.append(v.tobytes())
                index.append(s.astype("<u2").tobytes())
                base, ni, nb = base + len(v), ni + len(s), nb + 1
            if nb == first:
                continue
            r = float(np.linalg.norm(every - centre, axis=1).max())
            blocks.append(struct.pack("<7f2I2H", *centre, r, scale, near, min(far, FAR), nv, first, base, nb - first))
            nv += base
        return [b"".join(x) for x in (blocks, batches, verts, index)], [len(blocks), nb, nv, ni]

    def write(self, trees_in=64.0) -> tuple[bytes, bytes, dict]:
        table, body = b"", b""
        for p in self.pics:
            data, w, h, flags = pictures.encode(*p)
            table += struct.pack("<I4HI", len(body), w, h, flags, 0, 0)
            body += data + bytes(-len(data) % 32)
        (blocks, batches, verts, index), counts = self._blocks()
        t = np.array([(*x[:3],) for x in self.trees], np.float32).reshape(-1, 3)
        x0, y0 = (t[:, :2].min(0) if len(t) else np.zeros(2))
        nx, ny = ((np.floor((t[:, :2].max(0) - (x0, y0)) / trees_in).astype(int) + 1).tolist() if len(t) else (1, 1))
        where = np.floor((t[:, 1] - y0) / trees_in).astype(int) * nx + np.floor((t[:, 0] - x0) / trees_in).astype(int)
        order = np.argsort(where, kind="stable")
        rec = np.zeros(len(t), [("p", "<f4", 3), ("k", "<u2"), ("s", "<u2")])
        rec["p"] = t[order]
        rec["k"] = [self.trees[i][3] for i in order]
        rec["s"] = [min(65535, int(self.trees[i][4] * 256)) for i in order]
        starts = np.concatenate(([0], np.cumsum(np.bincount(where, minlength=nx * ny)))).astype("<u4")
        parts = [table, blocks, batches, verts, index, self.hgt, *self.solid, np.asarray(self.ground, "<u2").tobytes(),
                 b"".join(struct.pack("<HHf", *x) for x in self.layers), rec.tobytes(), b"".join(struct.pack("<HH4f", x[0], 0, *x[1:]) for x in self.kinds), starts.tobytes(),
                 b"".join(struct.pack("<7f2I", *f) for f in self.fluids), self.game, b"".join(struct.pack("<5f2I", *x) for x in self.loose if x[6])]
        n = [len(self.pics), *counts, len(self.hgt), len(self.solid[0]), len(self.solid[1]), len(self.ground), len(self.layers), len(t), len(self.kinds), len(starts), len(self.fluids), len(self.game), sum(x[6] > 0 for x in self.loose)]
        size, at, places = 352, 352, []
        for p in parts:
            places.append(at)
            at += len(p) + -len(p) % 32
        head = b"RKT1" + struct.pack("<I16I16I", at, *places, *n) + self.name.encode("ascii", "replace")[:31].ljust(32, b"\0") + struct.pack("<3f3I2f2H4f", *self.sun, argb(self.ambient), argb(self.direct), argb(self.fog), *self.fogs, self.sky, self.map, self.skyyaw, *self.mapat)
        head += struct.pack("<16f", *self.start, *self.start2) + struct.pack("<3f2I6I", x0, y0, trees_in, nx, ny, len(body), 0, 0, 0, 0, 0)
        assert len(head) <= size, len(head)
        out = head.ljust(size, b"\0") + b"".join(p + bytes(-len(p) % 32) for p in parts)
        info = dict(zip(("pictures", "blocks", "batches", "corners", "indices"), n), trees=len(t), bytes=len(out), texbytes=len(body))
        return out, b"RKX1" + struct.pack("<7I", len(body), 0, 0, 0, 0, 0, 0) + body, info
