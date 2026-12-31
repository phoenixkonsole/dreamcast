"""Grass, flowers and other small things that stand in a level by the thousand: a picture of each kind, and where they stand.
(c) 2026 Pascal Papara, GPL v3"""
import struct

import numpy as np

CELL, MOST, SIDE = 768.0, 120000, 128      # how wide a square is, how many places a level may have, how large a picture is


def portrait(m, paint, side=SIDE):
    """A model seen from the side, as red green blue and how much is covered, 0 to 1, side x side x 4; then half its width, its height and how deep it begins.
    paint: for the number of a material (picture of its colour, picture of how thick it is), both light and not numbers for a screen"""
    n = side * 2
    p = np.asarray(m.points, float)
    low, high = p.min(0), p.max(0)
    half, tall = max(abs(low[0]), abs(high[0]), abs(low[1]), abs(high[1]), 1e-3), max(high[2] - low[2], 1e-3)
    along = 0 if np.ptp(p[:, 0]) >= np.ptp(p[:, 1]) else 1
    x, y, z = (p[:, along] / half + 1) / 2 * n, (high[2] - p[:, 2]) / tall * n, p[:, 1 - along] * (1 if along else -1)
    out, near = np.zeros((n, n, 4), np.float32), np.full((n, n), -1e30)
    for number, tris in m.parts:
        c, thick = paint(number)
        for t in np.asarray(tris):
            a, b, d = t
            x0, x1 = max(0, int(min(x[t]) - .5)), min(n - 1, int(max(x[t]) + .5))
            y0, y1 = max(0, int(min(y[t]) - .5)), min(n - 1, int(max(y[t]) + .5))
            area = (x[b] - x[a]) * (y[d] - y[a]) - (x[d] - x[a]) * (y[b] - y[a])
            if x1 < x0 or y1 < y0 or abs(area) < 1e-6:
                continue
            gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + .5, np.arange(y0, y1 + 1) + .5)
            v = ((gx - x[a]) * (y[d] - y[a]) - (x[d] - x[a]) * (gy - y[a])) / area
            w = ((x[b] - x[a]) * (gy - y[a]) - (gx - x[a]) * (y[b] - y[a])) / area
            u = 1 - v - w
            deep = u * z[a] + v * z[b] + w * z[d]
            uv = u[..., None] * m.uv[a] + v[..., None] * m.uv[b] + w[..., None] * m.uv[d]
            uv = np.nan_to_num(uv)

            def at(q):
                h, k = q.shape[:2]
                return q[np.floor(uv[..., 1] * h).astype(int) % h, np.floor(uv[..., 0] * k).astype(int) % k]
            on = (u >= 0) & (v >= 0) & (w >= 0) & (deep > near[y0:y1 + 1, x0:x1 + 1]) & (at(thick)[..., 0] > .4)
            if not on.any():
                continue
            up = abs(float(np.mean(m.normals[t][:, 2])))
            near[y0:y1 + 1, x0:x1 + 1][on] = deep[on]
            out[y0:y1 + 1, x0:x1 + 1][on] = np.concatenate([at(c)[..., :3] * (.75 + .25 * up), np.ones((*on.shape, 1))], 2)[on]
    # darker near the ground, where the others stand in the light
    out[..., :3] *= np.linspace(1.05, .6, n)[:, None, None]
    q = out.reshape(side, 2, side, 2, 4)
    cover = q[..., 3].mean((1, 3))
    colour = (q[..., :3] * q[..., 3:]).sum((1, 3)) / np.maximum(q[..., 3].sum((1, 3)), 1)[..., None]
    if cover.max() > 0:                     # what is not covered gets the colour of the rest, no dark edges
        colour[cover == 0] = colour[cover > 0].mean(0)
    return np.concatenate([colour, np.clip(cover * 2, 0, 1)[..., None]], 2), half, tall, low[2]


def places(matrices, share=1.0):
    """What the console reads of where they stand: squares, and in each of them the places in no order, so that any first part of them is spread evenly"""
    m = np.asarray(matrices, float)
    r = np.random.default_rng(7)
    m = m[r.permutation(len(m))[:max(1, int(len(m) * share))]]
    at = m[:, :3, 3]
    low = at[:, :2].min(0)
    wide, high = np.linalg.norm(m[:, :3, :2], axis=1).mean(1), np.linalg.norm(m[:, :3, 2], axis=1)
    top = np.array([wide.max(), high.max()]) + 1e-6
    turn = np.round(np.arctan2(m[:, 1, 0], m[:, 0, 0]) / (2 * np.pi) * 32).astype(int) % 32
    square = np.floor((at[:, :2] - low) / CELL).astype(int)
    order = np.lexsort((square[:, 0], square[:, 1]))        # keeps the order inside of a square
    square, at, wide, high, turn = (x[order] for x in (square, at, wide, high, turn))
    begin = np.flatnonzero(np.r_[True, np.any(np.diff(square, axis=0), axis=1)])
    cells, out = b"", np.zeros((len(at), 8), np.uint8)
    for a, b in zip(begin, np.r_[begin[1:], len(at)]):
        z = at[a:b, 2]
        cells += struct.pack("<hhffII", *(int(v) for v in square[a]), z.min(), np.ptp(z), a, b - a)
        out[a:b, 2:4] = np.round((z - z.min()) / max(np.ptp(z), 1e-6) * 65535).astype("<u2")[:, None].copy().view(np.uint8)
    out[:, :2] = np.clip((at[:, :2] - low - square * CELL) / CELL * 256, 0, 255)
    out[:, 4], out[:, 5] = np.round(wide / top[0] * 255), np.round(high / top[1] * 255)
    out[:, 6], out[:, 7] = turn, r.integers(0, 256, len(at))
    return len(begin), low, top, cells, out.tobytes()


def meadow(material, half, tall, sink, matrices, share=1.0):
    n, low, top, cells, spots = places(matrices, share)
    across = np.hypot(half * 2 * top[0], tall * top[1])
    seen = float(np.clip(across * 14 + 1000, 1500, 4000))
    return struct.pack("<III8f", material, n, len(spots) // 8, half * top[0], tall * top[1], sink * top[1], seen, low[0], low[1], CELL, 0.0) + cells + spots
