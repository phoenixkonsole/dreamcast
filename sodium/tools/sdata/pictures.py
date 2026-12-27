"""Pictures for the video chip: squares with a book of 256 patterns and all smaller sizes behind them.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import numpy as np
from PIL import Image

PLAIN, HOLES, THROUGH, LIGHT = 0, 1, 2, 3            # covers, has holes, lets through, adds light


def _morton(n):
    a, r = np.arange(n), np.zeros(n, int)
    for b in range(11):
        r |= (a >> b & 1) << 2 * b
    return r[:, None] | r[None, :] << 1


def words(c, kind):
    c = c.astype(np.uint16)
    if kind == HOLES:
        return (c[..., 3] > 127) * np.uint16(0x8000) | (c[..., 0] >> 3) << 10 | (c[..., 1] >> 3) << 5 | c[..., 2] >> 3
    if kind == THROUGH:
        return (c[..., 3] >> 4) << 12 | (c[..., 0] >> 4) << 8 | (c[..., 1] >> 4) << 4 | c[..., 2] >> 4
    return (c[..., 0] >> 3) << 11 | (c[..., 1] >> 2) << 5 | c[..., 2] >> 3


def _nearest(x, book):
    out, sq = np.empty(len(x), int), (book ** 2).sum(1)
    for a in range(0, len(x), 8192):
        out[a:a + 8192] = (sq - 2 * x[a:a + 8192] @ book.T).argmin(1)
    return out


def side_of(shape, most):
    side = 8
    while side < min(most, max(shape[:2]) * .75):
        side *= 2
    return side


def size_of(side):
    return 2048 + sum((s // 2) ** 2 for s in (side >> k for k in range(11)) if s > 1) + 1


def encode(rgba, kind=PLAIN, side=128) -> bytes:
    a = rgba[:, :, 3]
    if kind in (HOLES, THROUGH) and (a > 8).any() and not (a > 8).all():       # what is not there takes the colour around it
        rgba = rgba.copy()
        rgba[a <= 8, :3] = rgba[a > 8, :3].mean(0)
    if kind == LIGHT and a.min() < 255:                                        # light has no alpha
        rgba = rgba.copy()
        rgba[:, :, :3] = (rgba[:, :, :3].astype(int) * a[..., None] // 255).astype(np.uint8)
    h, w = rgba.shape[:2]
    im, levels, s = [Image.fromarray(rgba[:, :, k]) for k in range(4)], [], side
    while s:
        how = (Image.BOX if s < min(w, h) else Image.BILINEAR)
        levels.append(np.stack([np.asarray(c.resize((s, s), how)) for c in im], 2).astype(np.float32))
        s //= 2
    levels[-1] = np.repeat(np.repeat(levels[-1], 2, 0), 2, 1)
    blocks = [p.reshape(p.shape[0] // 2, 2, p.shape[1] // 2, 2, 4).transpose(0, 2, 3, 1, 4).reshape(-1, 16) for p in levels]
    x = np.concatenate(blocks)
    weight = np.tile((1, 1.4, .8, 2.0 if kind in (HOLES, THROUGH) else 0), 4).astype(np.float32)
    x = x * weight
    some = x[np.linspace(0, len(x) - 1, 256).astype(int)]
    book, learn = some[np.argsort(some.sum(1))], x if len(x) < 6000 else x[::len(x) // 5000]
    for _ in range(5):
        near = _nearest(learn, book)
        count = np.bincount(near, minlength=256)
        for k in range(16):
            book[:, k] = np.where(count > 0, np.bincount(near, learn[:, k], 256) / np.maximum(count, 1), book[:, k])
        empty = np.flatnonzero(count == 0)
        if 0 < len(empty) <= len(learn):
            book[empty] = learn[np.argsort(-((learn - book[near]) ** 2).sum(1), kind="stable")[:len(empty)]]
    near = _nearest(x, book)
    colours = (book / np.where(weight > 0, weight, 1)).clip(0, 255)
    out, at, maps = words(np.rint(colours).astype(np.uint8).reshape(256, 4, 4), kind).astype("<u2").tobytes(), 0, []
    for b, p in zip(blocks, levels):
        n = p.shape[0] // 2
        m = np.zeros(n * n, np.uint8)
        m[_morton(n)] = near[at:at + len(b)].reshape(n, n)
        maps.append(m.tobytes())
        at += len(b)
    return out + b"".join(reversed(maps))


def kind_of(p):
    """from what a picture of the game says of itself; the second: it shines like a wet road"""
    if p.mix == 2:
        return LIGHT, False
    if p.mix == 1:
        return THROUGH, False
    return (HOLES if p.use == 1 else PLAIN), p.use == 2
