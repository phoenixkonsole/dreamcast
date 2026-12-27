"""Makes an island for the console: a square of heights, and places to land, to work and to meet machines.

(c) 2026 Pascal Papara. GPL v3.

ATL1: magic, u32 cells a side, f32 metres per cell, f32 metres per step, f32 sea (always 0), u32 masts, u32 machines, char name[24],
      f32 start x, z, then masts * (f32 x, z), machines * (f32 x, z, u32 kind, u32 mast), (cells + 1)^2 u16: step above the deepest ground
      The sea is at 0, the lowest height comes before the places as f32.
"""
from __future__ import annotations

import struct

import numpy as np

MASTS, CELLS, FINEST = 5, 1024, 4.0
CRAB, KITE = 0, 1
STEEP = .75                # nobody walks up steeper than this


class NoLand(Exception):
    pass


def _noise(rng, n, waves):
    g = rng.random((waves + 1, waves + 1)).astype(np.float32)
    at = np.linspace(0, waves, n, endpoint=False)
    i = at.astype(int)
    f = (at - i).astype(np.float32)
    f = f * f * (3 - 2 * f)
    a = g[:, i] * (1 - f) + g[:, i + 1] * f
    return a[i] * (1 - f)[:, None] + a[i + 1] * f[:, None]


def own():
    """our own atoll: a ring with a lagoon that opens to the south, and two hills. -> heights above the sea, metres per cell"""
    n, rng = 513, np.random.default_rng(2611)
    y, x = np.mgrid[0:n, 0:n].astype(np.float32) / (n - 1) * 2 - 1
    big = sum(_noise(rng, n, 4 << k) / (1 << k) for k in range(6)) / 1.97 - .5
    fold = sum((1 - abs(2 * _noise(rng, n, 5 << k) - 1)) / (1 << k) for k in range(5)) / 1.94
    r = np.hypot(x, y) + big * .32
    angle = np.arctan2(x, y)                                  # 0: south
    ring = np.exp(-((r - .52) / .19) ** 2) * (1 - .97 * np.exp(-(angle / .24) ** 2))
    hills = np.exp(-(((x + .36) / .23) ** 2 + ((y + .34) / .21) ** 2)) * 150 + np.exp(-(((x - .47) / .15) ** 2 + ((y + .1) / .2) ** 2)) * 85
    h = ring * 34 - 13 + hills * (.45 + .75 * fold) * np.clip(ring * 1.6, 0, 1) + big * 9
    low = np.abs(h) < 6
    h = np.where(low, h * (.35 + .65 * np.abs(h) / 6), h)      # wide beaches
    edge = np.clip((np.maximum(abs(x), abs(y)) - .86) / .14, 0, 1)
    return (h * (1 - edge) - 34 * edge).astype(np.float32), 4.0


def fit(land, unit):
    """fewer heights where there are more than the console holds"""
    k = 1
    while (len(land) - 1) // k > CELLS or unit * k < FINEST:
        k *= 2
    return land[::k, ::k], float(unit * k)


def _walk(h, cell):
    """where one can walk, and how steep it is"""
    dx, dy = np.abs(np.diff(h, axis=1)) / cell, np.abs(np.diff(h, axis=0)) / cell
    slope = np.zeros_like(h)
    for part, d in ((slope[:, :-1], dx), (slope[:, 1:], dx), (slope[:-1], dy), (slope[1:], dy)):
        np.maximum(part, d, out=part)                          # the steepest of the four ways
    ok = (h > .4) & (slope < STEEP * .8)
    edge = 6
    ok[:edge] = ok[-edge:] = ok[:, :edge] = ok[:, -edge:] = False
    return ok, slope


def _areas(ok):
    """numbers the connected pieces, the largest first"""
    label = np.where(ok, np.arange(1, ok.size + 1).reshape(ok.shape), 0)
    while True:
        new = label.copy()
        for axis in (0, 1):
            for flip in (False, True):
                a = np.flip(new, axis) if flip else new
                a = np.moveaxis(a, axis, 0)
                for i in range(1, len(a)):                     # whole lines at a time
                    a[i] = np.where(a[i] > 0, np.where(a[i - 1] > 0, np.maximum(a[i], a[i - 1]), a[i]), 0)
        if (new == label).all():
            return label
        label = new


def places(h, cell, seed=7):
    rng = np.random.default_rng(seed)
    # thinner maps are searched on a coarser grid, that is quicker
    k = max(1, (len(h) - 1) // 512)
    s, step = h[::k, ::k], cell * k
    ok, slope = _walk(s, step)
    if ok.sum() < 200:
        raise NoLand("there is no land to walk on")
    label = _areas(ok)
    names, count = np.unique(label[label > 0], return_counts=True)
    ok = label == names[count.argmax()]
    ys, xs = np.nonzero(ok)
    if len(xs) < 200:
        raise NoLand("the land is in too many pieces")
    p = np.stack([xs, ys], 1) * step
    hh, sl = s[ys, xs], slope[ys, xs]
    beach = np.flatnonzero((hh < 4) & (sl < .3))
    if not len(beach):
        beach = np.argsort(hh)[:max(20, len(hh) // 50)]
    start = p[beach[np.argmax(p[beach, 1])]]                   # the southernmost beach
    flat = np.flatnonzero((sl < .3) & (hh > 1.5))
    if len(flat) < MASTS * 4:
        flat = np.argsort(sl)[:max(MASTS * 4, len(sl) // 4)]
    reach = min(1100.0, max(np.ptp(p[:, 0]), np.ptp(p[:, 1])))          # nobody wants to walk for an hour
    near = flat[np.hypot(*(p[flat] - start).T) < reach]
    if len(near) >= MASTS * 4:
        flat = near
    masts, took = [], [start]
    for _ in range(MASTS):                                     # each as far as possible from the others
        d = np.min([np.hypot(*(p[flat] - t).T) for t in took], 0) * rng.uniform(.8, 1, len(flat))
        took.append(p[flat[d.argmax()]])
        masts.append(took[-1])
    order, at = [], start                                      # the next one is always the nearest
    while masts:
        i = int(np.argmin([np.hypot(*(m - at)) for m in masts]))
        at = masts.pop(i)
        order.append(at)
    machines = []
    for m, at in enumerate(order):
        d = np.hypot(*(p - at).T)
        around = np.flatnonzero((d > 10) & (d < 55) & (np.hypot(*(p - start).T) > 60))
        if not len(around):
            continue
        for i in range(3 + m // 2):
            machines.append((*p[rng.choice(around)], CRAB, m))
        for i in range(1 + m // 2):
            machines.append((*p[rng.choice(around)], KITE, m))
    return start, order, machines


def pack(name, h, cell, seed=7):
    """h: metres above the sea, [y, x] with y to the north for imported ones; the console wants z to the south"""
    h = np.clip(h, -60, 1200)
    low, high = float(h.min()), float(h.max())
    scale = max((high - low) / 65535, 1 / 256)
    start, masts, machines = places(h, cell, seed)
    out = struct.pack("<4sI3f2I24sf2f", b"ATL1", len(h) - 1, cell, scale, 0., len(masts), len(machines),
                      name.encode("ascii", "replace")[:23], low, *start)
    out += b"".join(struct.pack("<2f", *m) for m in masts) + b"".join(struct.pack("<2f2I", *m) for m in machines)
    return out + np.clip(np.rint((h - low) / scale), 0, 65535).astype("<u2").tobytes()
