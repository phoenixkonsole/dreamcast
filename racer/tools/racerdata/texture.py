"""Pictures for the PowerVR: square, twiddled, compressed with a book of 256 blocks (VQ), with smaller copies (mipmaps).

(c) 2026 Pascal Papara. MIT licence, see ../../LICENSE.
"""
from __future__ import annotations

import io

import numpy as np
from PIL import Image

F565, F1555, F4444 = range(3)
SOLID, HOLES, CLEAR = range(3)


def load(data: bytes) -> tuple[np.ndarray, int]:
    """picture as RGBA and how see-through it is. Pink is the hole colour of .bmp files"""
    im = Image.open(io.BytesIO(data))
    keyed = im.format == "BMP"
    px = np.asarray(im.convert("RGBA")).copy()
    if keyed:
        r, g, b = (px[..., k].astype(int) for k in range(3))
        hole = (r > 200) & (b > 200) & (g < 60)
        px[..., 3] = np.where(hole, 0, 255)
        return px, HOLES if hole.mean() > .001 else SOLID
    a = px[..., 3]
    if a.min() > 250:
        return px, SOLID
    return px, CLEAR if ((a > 24) & (a < 232)).mean() > .02 else HOLES


def _spread(px):
    """gives the holes the colour of what is next to them, so that no edge shines"""
    rgb, w = px[..., :3].astype(np.float32), (px[..., 3:] > 20).astype(np.float32)
    if w.all() or not w.any():
        return rgb
    levels, c, m = [], rgb * w, w
    while c.shape[0] > 1:
        levels.append((c, m))
        c = (c[::2, ::2] + c[1::2, ::2] + c[::2, 1::2] + c[1::2, 1::2])
        m = (m[::2, ::2] + m[1::2, ::2] + m[::2, 1::2] + m[1::2, 1::2])
        c, m = c / np.maximum(m, 1), np.minimum(m, 1)
    out = c
    for c, m in reversed(levels):
        out = out.repeat(2, 0).repeat(2, 1)
        out = np.where(m > 0, c, out)
    return out


def _half(rgb, a):
    s = lambda x: (x[::2, ::2] + x[1::2, ::2] + x[::2, 1::2] + x[1::2, 1::2]) / 4
    w = a + 1e-3
    return s(rgb * w) / s(w), s(a)


def _order(n):
    """where each block lies: the bits of x and y take turns, y first"""
    v = np.arange(n)
    spread = np.zeros(n, int)
    for bit in range(12):
        spread |= (v >> bit & 1) << 2 * bit
    return spread[:, None] | spread[None, :] << 1


def _nearest(x, book):
    norm = (book * book).sum(1)
    return np.concatenate([(norm - 2 * x[i:i + 16384] @ book.T).argmin(1) for i in range(0, len(x), 16384)])


def _book(x, rounds=8):
    rng = np.random.default_rng(1)
    train = np.unique(x[rng.permutation(len(x))[:16384]].round(3), axis=0)
    if len(train) <= 256:
        return np.concatenate([train, np.zeros((256 - len(train), x.shape[1]), np.float32)])
    # begins with blocks spread over the brightness, so that no shade is forgotten
    book = train[train.sum(1).argsort()][np.linspace(0, len(train) - 1, 256).astype(int)].copy()
    for turn in range(rounds):
        which = _nearest(train, book)
        count = np.bincount(which, minlength=256)
        total = np.zeros_like(book)
        np.add.at(total, which, train)
        full = count > 0
        book[full] = total[full] / count[full, None]
        if turn < rounds - 1 and not full.all():
            far = ((train - book[which]) ** 2).sum(1).argsort()[::-1]
            book[~full] = train[far[:(~full).sum()]]
    return book


def _words(px, kind):
    c = np.clip(px, 0, 255)
    q = lambda v, bits: np.round(v * ((1 << bits) - 1) / 255).astype(np.uint16)
    r, g, b, a = (c[..., k] for k in range(4))
    if kind == F565:
        return q(r, 5) << 11 | q(g, 6) << 5 | q(b, 5)
    if kind == F1555:
        return (a > 127).astype(np.uint16) << 15 | q(r, 5) << 10 | q(g, 5) << 5 | q(b, 5)
    return q(a, 4) << 12 | q(r, 4) << 8 | q(g, 4) << 4 | q(b, 4)


def encode(px: np.ndarray, look: int, limit=256) -> tuple[bytes, int, int]:
    """bytes, size of a side and format"""
    side = 8
    while side < min(limit, max(px.shape[:2])):
        side *= 2
    if px.shape[:2] != (side, side):
        im = Image.fromarray(np.dstack([_spread_any(px), px[..., 3]]).astype(np.uint8))
        px = np.asarray(im.resize((side, side), Image.LANCZOS if max(px.shape[:2]) < side * 4 else Image.BOX))
    rgb, a = _spread(px), px[..., 3:].astype(np.float32)
    levels = [(rgb, a)]
    while levels[-1][0].shape[0] > 1:
        levels.append(_half(*levels[-1]))
    kind = (F565, F1555, F4444)[look]
    blocks, sizes = [], []
    weight = np.float32([.55, .77, .33, 1])
    for rgb, a in levels:
        if look == HOLES:
            a = np.where(a > 100, 255., 0.)             # thin twigs stay when they get small
        px = np.dstack([rgb, a]).astype(np.float32)
        if px.shape[0] == 1:
            px = px.repeat(2, 0).repeat(2, 1)
        n = px.shape[0] // 2
        q = px.reshape(n, 2, n, 2, 4).transpose(0, 2, 3, 1, 4).reshape(n * n, 4, 4)
        blocks.append(q[_order(n).ravel().argsort()])
        sizes.append(n * n)
    x = (np.concatenate(blocks) * weight).reshape(-1, 16) / 255
    book = _book(x)
    which = _nearest(x, book).astype(np.uint8)
    words = _words(book.reshape(256, 4, 4) / weight * 255, kind).astype("<u2")
    parts = np.split(which, np.cumsum(sizes)[:-1])
    data = words.tobytes() + b"".join(p.tobytes() for p in reversed(parts))
    return data + bytes(-len(data) % 32), side, kind


def _spread_any(px):
    h, w = px.shape[:2]
    if h == w and not h & h - 1:
        return _spread(px)
    side = 8
    while side < max(h, w):
        side *= 2
    full = np.zeros((side, side, 4), np.uint8)
    full[:h, :w] = px
    return _spread(full)[:h, :w]
