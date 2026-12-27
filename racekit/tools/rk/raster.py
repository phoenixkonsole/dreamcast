"""Takes a picture of a model from the side: what stands for a tree on the console.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import numpy as np


def side_view(parts, size=256):
    """parts: (pos[n, 3, 3] with y up, uv[n, 3, 2], rgba picture). Gives rgba, width, low, high"""
    every = np.concatenate([p[0].reshape(-1, 3) for p in parts])
    half, low, high = float(np.abs(every[:, 0]).max()) * 1.02, float(every[:, 1].min()), float(every[:, 1].max())
    big = size * 2
    out, depth = np.zeros((big, big, 4), np.float32), np.full((big, big), -1e9, np.float32)
    for pos, uv, pic in parts:
        h, w = pic.shape[:2]
        n = np.cross(pos[:, 1] - pos[:, 0], pos[:, 2] - pos[:, 0])
        n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-12
        shade = .80 + .20 * np.abs(n[:, 1]) + .10 * n[:, 0] * np.sign(n[:, 2] + 1e-9)
        sx, sy = (pos[..., 0] + half) / (2 * half) * big, (high - pos[..., 1]) / (high - low + 1e-9) * big
        x0, x1 = np.floor(sx.min(1)).clip(0, big - 1).astype(int), np.ceil(sx.max(1)).clip(0, big - 1).astype(int)
        y0, y1 = np.floor(sy.min(1)).clip(0, big - 1).astype(int), np.ceil(sy.max(1)).clip(0, big - 1).astype(int)
        det = (sx[:, 1] - sx[:, 0]) * (sy[:, 2] - sy[:, 0]) - (sx[:, 2] - sx[:, 0]) * (sy[:, 1] - sy[:, 0])
        for i in np.flatnonzero(np.abs(det) > 1e-3):
            X, Y = np.arange(x0[i], x1[i] + 1)[None] + .5, np.arange(y0[i], y1[i] + 1)[:, None] + .5
            a = ((X - sx[i, 0]) * (sy[i, 2] - sy[i, 0]) - (sx[i, 2] - sx[i, 0]) * (Y - sy[i, 0])) / det[i]
            b = ((sx[i, 1] - sx[i, 0]) * (Y - sy[i, 0]) - (X - sx[i, 0]) * (sy[i, 1] - sy[i, 0])) / det[i]
            z = pos[i, 0, 2] + a * (pos[i, 1, 2] - pos[i, 0, 2]) + b * (pos[i, 2, 2] - pos[i, 0, 2])
            part = np.s_[y0[i]:y1[i] + 1, x0[i]:x1[i] + 1]
            ok = (a >= 0) & (b >= 0) & (a + b <= 1) & (z > depth[part])
            if not ok.any():
                continue
            t = uv[i, 0] + a[ok][:, None] * (uv[i, 1] - uv[i, 0]) + b[ok][:, None] * (uv[i, 2] - uv[i, 0])
            c = pic[(t[:, 1] * h).astype(int) % h, (t[:, 0] * w).astype(int) % w].astype(np.float32)
            solid = c[:, 3] > 110
            yy, xx = np.nonzero(ok)
            yy, xx = yy[solid] + y0[i], xx[solid] + x0[i]
            out[yy, xx, :3], out[yy, xx, 3], depth[yy, xx] = c[solid, :3] * shade[i], 255, z[ok][solid]
    a = out[..., 3:4] / 255
    s = (out[..., :3] * a).reshape(size, 2, size, 2, 3).sum((1, 3)) / np.maximum(a.reshape(size, 2, size, 2, 1).sum((1, 3)), 1e-6)
    return np.dstack((s, a.reshape(size, 2, size, 2, 1).mean((1, 3)) * 255)).clip(0, 255).astype(np.uint8), 2 * half, low, high
