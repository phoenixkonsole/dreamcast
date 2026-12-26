"""Pictures as twiddled PowerVR2 textures with a VQ code book. GPL-3.0-or-later. Needs numpy and Pillow."""
import io
import struct

import numpy as np

from PIL import Image

RGB565, ARGB1555, ARGB4444 = 1, 0, 2


# ------------------------------------------------------------------ textures
def twiddle(w, h):
    """Position in memory of every texel [y, x]."""
    m = min(w, h)
    x, y = np.arange(w, dtype=np.uint32), np.arange(h, dtype=np.uint32)

    def spread(v):
        r = np.zeros_like(v)
        for i in range(11):
            r |= (v >> i & 1) << (2 * i)
        return r
    r = spread(x & (m - 1))[None, :] << 1 | spread(y & (m - 1))[:, None]
    return r + (x // m * m * m)[None, :] + (y // m * m * m)[:, None]


def pack(p, fmt):
    r, g, b, a = (np.clip(np.rint(p[..., i]), 0, 255).astype(np.uint32) for i in range(4))
    if fmt == RGB565:
        return ((r * 31 + 127) // 255 << 11 | (g * 63 + 127) // 255 << 5 | (b * 31 + 127) // 255).astype("<u2")
    if fmt == ARGB1555:
        return ((a >= 128).astype(np.uint32) << 15 | (r * 31 + 127) // 255 << 10 | (g * 31 + 127) // 255 << 5
                | (b * 31 + 127) // 255).astype("<u2")
    return ((a * 15 + 127) // 255 << 12 | (r * 15 + 127) // 255 << 8 | (g * 15 + 127) // 255 << 4
            | (b * 15 + 127) // 255).astype("<u2")


def codebook(v, n=256, rounds=8):
    """k-means; v: [count, 16] floats. Returns (book, index)."""
    uniq, inverse, count = np.unique(v.astype(np.uint8), axis=0, return_inverse=True, return_counts=True)
    inverse = inverse.reshape(-1)
    u = uniq.astype(np.float32)
    if len(u) <= n:
        return np.concatenate([u, np.zeros((n - len(u), v.shape[1]), np.float32)]), inverse
    order = np.argsort(u @ np.array(([3, 6, 1, 4] * 4), np.float32), kind="stable")
    book = u[order[np.linspace(0, len(u) - 1, n).astype(int)]].copy()
    w = count.astype(np.float32)
    sq = (u * u).sum(1)
    for step in range(rounds):
        d = sq[:, None] - 2 * (u @ book.T) + (book * book).sum(1)[None, :]
        near = d.argmin(1)
        if step == rounds - 1:
            break
        total = np.bincount(near, w, n)
        for c in range(book.shape[1]):
            book[:, c] = np.where(total > 0, np.bincount(near, w * u[:, c], n) / np.maximum(total, 1), book[:, c])
        empty = np.flatnonzero(total == 0)
        if len(empty):      # move unused entries to the worst blocks
            worst = np.argsort(-(d[np.arange(len(u)), near] * w))[:len(empty)]
            book[empty] = u[worst]
    return book, near[inverse]


def texture(data, limit, solid=False):
    """solid: also drawn without its alpha, so the colors where that is 0 count too"""
    if data[-18:-2] == b"TRUEVISION-XFILE":     # what follows the picture may say it has no alpha; the game does not read that
        data = data[:-26]
    im = Image.open(io.BytesIO(data))
    alpha = im.mode in ("RGBA", "LA", "PA")
    im = im.convert("RGBA")
    ow, oh = im.size

    def side(n):
        p = 8
        while p * 2 <= min(limit, n * 1.34):
            p *= 2
        return p
    w, h = side(ow), side(oh)
    if (w, h) != im.size:
        how = Image.Resampling.LANCZOS if min(ow, oh) > 8 else Image.Resampling.NEAREST
        if solid:           # Pillow multiplies the colors by the alpha otherwise
            im = Image.merge("RGBA", [x.resize((w, h), how) for x in im.split()])
        else:
            im = im.resize((w, h), how)
    p = np.asarray(im, np.float32).copy()
    fmt = RGB565
    if alpha and p[..., 3].min() < 250:
        soft = np.mean((p[..., 3] > 24) & (p[..., 3] < 232))
        fmt = ARGB4444 if soft > 0.04 else ARGB1555
    else:
        p[..., 3] = 255
        alpha = False
    if w * h > 2048:
        return vq_texture(p, w, h, ow, oh, fmt, alpha)
    t = np.empty(w * h, "<u2")
    t[twiddle(w, h).reshape(-1)] = pack(p, fmt).reshape(-1)
    return texture_head(w, h, ow, oh, fmt, 0, alpha) + t.tobytes()


def texture_head(w, h, ow, oh, fmt, vq, alpha):
    return struct.pack("<4sHHHHBBBB", b"JKX1", w, h, min(ow, 65535), min(oh, 65535), fmt, vq, alpha, 0)


def vq_texture(p, w, h, ow, oh, fmt, alpha):
    b = p.reshape(h // 2, 2, w // 2, 2, 4).transpose(0, 2, 3, 1, 4).reshape(-1, 16)     # column by column
    book, index = codebook(b)
    order = np.empty(len(index), np.uint8)
    order[twiddle(w // 2, h // 2).reshape(-1)] = index
    return texture_head(w, h, ow, oh, fmt, 1, alpha) + pack(book.reshape(256, 4, 4), fmt).tobytes() + order.tobytes()
