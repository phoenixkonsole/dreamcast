"""What can be seen from the road: every place on it looks round once with a small picture in which each thing leaves its number.

The console then only goes through the list of the place it is at. (c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import numpy as np

N, HIGH = 96, 60                        # the picture for a quarter turn: width, height
REACH = 340.0
_GRID = {}


def _grid(n):
    """n * n / 2 places spread over a triangle"""
    if n not in _GRID:
        i, j = np.meshgrid(np.arange(n), np.arange(n), indexing="ij")
        k = i + j < n
        a, b = (i[k] + 1 / 3) / n, (j[k] + 1 / 3) / n
        _GRID[n] = np.stack((1 - a - b, a, b), 1).astype(np.float32)
    return _GRID[n]


class Scene:
    """tris: corners (n, 3, 3), of: number of the thing each belongs to, solid: whether it hides what is behind"""

    def __init__(self, tris, of, solid, centre, radius):
        self.tris, self.of, self.solid = tris.astype(np.float32), of, solid
        self.centre, self.radius, self.count = centre, radius, len(centre)
        self.first = np.searchsorted(of, np.arange(self.count + 1))

    def look(self, eye, ahead, allowed=None):
        """picture points of each thing in the four directions, from ahead clockwise: (4, things)"""
        out = np.zeros((4, self.count), np.float32)
        d = np.linalg.norm(self.centre - eye, axis=1) - self.radius
        near = d < REACH
        if allowed is not None:
            near &= allowed
        who = np.flatnonzero(near)
        if not len(who):
            return out
        pick = np.concatenate([np.arange(self.first[k], self.first[k + 1]) for k in who])
        t, of, solid = self.tris[pick] - eye.astype(np.float32), self.of[pick], self.solid[pick]
        for q in range(4):
            c, s = (ahead, (ahead[1], -ahead[0]), (-ahead[0], -ahead[1]), (-ahead[1], ahead[0]))[q], None
            s = (c[1], -c[0])
            z = t[..., 0] * c[0] + t[..., 2] * c[1]
            x = t[..., 0] * s[0] + t[..., 2] * s[1]
            y = t[..., 1]
            k = (z.max(1) > .5) & ((x - z).min(1) < 0) & ((x + z).max(1) > 0) & (z.min(1) < REACH)
            p = np.stack((x[k], y[k], z[k]), 2)
            out[q] = self._picture(p, of[k], solid[k])
        return out

    def _picture(self, p, of, solid):
        if not len(p):
            return np.zeros(self.count, np.float32)
        w = N / 2 / np.maximum(p[..., 2], 1.0)
        sx, sy = p[..., 0] * w, p[..., 1] * w
        size = np.maximum(np.ptp(sx, 1), np.ptp(sy, 1))
        n = 1 << np.ceil(np.log2(np.clip(size * 1.15, 1, 64))).astype(int)
        pix, deep, who, hides, share = [], [], [], [], []
        for m in np.unique(n):
            k = np.flatnonzero(n == m)
            g = _grid(int(m))
            q = np.einsum("gc,tcx->tgx", g, p[k])
            z = q[..., 2]
            f = N / 2 / np.maximum(z, .3)
            u, v = np.floor(q[..., 0] * f + N / 2).astype(np.int32), np.floor(HIGH * .5 - q[..., 1] * f).astype(np.int32)
            ok = (z > .3) & (u >= 0) & (u < N) & (v >= 0) & (v < HIGH)
            row = np.broadcast_to(k[:, None], z.shape)[ok]
            pix.append((v * N + u)[ok])
            deep.append(z[ok])
            who.append(of[row])
            hides.append(solid[row])
        pix, deep, who, hides = (np.concatenate(x) for x in (pix, deep, who, hides))
        far = np.full(N * HIGH, 1e9, np.float32)
        np.minimum.at(far, pix[hides], deep[hides])
        k = deep <= far[pix] * 1.015 + .15
        both = np.unique(who[k].astype(np.int64) * (N * HIGH) + pix[k])         # a thing counts once for each point
        return np.bincount(both // (N * HIGH), minlength=self.count).astype(np.float32)
