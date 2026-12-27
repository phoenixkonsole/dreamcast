"""Pictures for the PowerVR2: one code of two bytes a pixel for 2 x 2 pixels each (VQ), with or without smaller copies.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import numpy as np
from PIL import Image

HOLES, PLAIN = 1, 2                                     # flags: holes in it; no smaller copies


def _twiddle(w, h):
    """number of each texel: y in the lower bit; a long one is a row of squares"""
    n = min(w, h)
    y, x = np.arange(h)[:, None], np.arange(w)[None, :]
    r = np.zeros((h, w), int)
    for b in range(11):
        if 1 << b < n:
            r |= (y >> b & 1) << 2 * b | (x >> b & 1) << 2 * b + 1
    return r + (np.maximum(y, x) // n) * n * n


def words(rgba, alpha):
    c = np.asarray(rgba).astype(np.uint16)
    if alpha:
        return (c[..., 3] > 127) * np.uint16(0x8000) | (c[..., 0] >> 3) << 10 | (c[..., 1] >> 3) << 5 | c[..., 2] >> 3
    return (c[..., 0] >> 3) << 11 | (c[..., 1] >> 2) << 5 | c[..., 2] >> 3


def bleed(px, turns=12):
    """holes take the colour around them, or it shows at the edges"""
    a = px[..., 3] > 127
    if a.all() or not a.any():
        return px
    c, know = px[..., :3].astype(np.float32) * a[..., None], a.astype(np.float32)
    for _ in range(turns):
        s = sum(np.roll(c, d, (0, 1)) for d in ((0, 1), (0, -1), (1, 0), (-1, 0)))
        k = sum(np.roll(know, d, (0, 1)) for d in ((0, 1), (0, -1), (1, 0), (-1, 0)))
        new = (know == 0) & (k > 0)
        c[new] = s[new] / k[new][:, None]
        know[new] = 1
    c[know == 0] = px[a][:, :3].mean(0)
    return np.dstack((np.where(a[..., None], px[..., :3], c).astype(np.uint8), px[..., 3]))


def _nearest(x, book):
    out, sq = np.empty(len(x), int), (book ** 2).sum(1)
    for a in range(0, len(x), 8192):
        out[a:a + 8192] = (sq - 2 * x[a:a + 8192] @ book.T).argmin(1)
    return out


def encode(rgba, limit=128, mip=True, holes=None):
    """gives the data, width, height, flags"""
    rgba = np.asarray(rgba)
    if rgba.shape[2] == 3:
        rgba = np.dstack((rgba, np.full(rgba.shape[:2], 255, np.uint8)))
    h, w = rgba.shape[:2]
    alpha = bool((rgba[:, :, 3] < 128).mean() > .002) if holes is None else holes
    if mip:
        side = 8
        while side < min(limit, max(w, h) * .75):
            side *= 2
        sizes = [(side >> k, side >> k) for k in range(side.bit_length())]
    else:
        sizes = [(w, h)]
    im, levels = Image.fromarray(bleed(rgba) if alpha else rgba), []
    cover = (rgba[:, :, 3] > 127).mean()
    for sw, sh in sizes:
        px = np.asarray(im if (sw, sh) == (w, h) else im.resize((sw, sh), Image.BOX if sw < w else Image.BILINEAR)).astype(np.float32).copy()
        if alpha:                                       # leaves do not get fewer with the distance
            cut = np.quantile(px[..., 3], 1 - cover) if sw > 2 else 128
            px[..., 3] = np.where(px[..., 3] >= max(cut, 1), 255, 0)
        levels.append(px)
    if mip:
        levels[-1] = np.repeat(np.repeat(levels[-1], 2, 0), 2, 1)       # the last texel uses a block as well
    blocks = [p.reshape(p.shape[0] // 2, 2, p.shape[1] // 2, 2, 4).transpose(0, 2, 3, 1, 4).reshape(-1, 16) for p in levels]
    weight = np.tile((1, 1.4, .8, 2.5 if alpha else 0), 4).astype(np.float32)
    x = np.concatenate(blocks) * weight
    learn = x if len(x) < 12000 else x[np.linspace(0, len(x) - 1, 12000).astype(int)]
    book = learn[np.linspace(0, len(learn) - 1, 256).astype(int)]
    for _ in range(6):
        near = _nearest(learn, book)
        count = np.bincount(near, minlength=256)
        for k in range(16):
            book[:, k] = np.where(count > 0, np.bincount(near, learn[:, k], 256) / np.maximum(count, 1), book[:, k])
        empty = np.flatnonzero(count == 0)
        if len(empty):                                  # unused ones go where the error is largest
            worst = np.argsort(-((learn - book[near]) ** 2).sum(1), kind="stable")[:len(empty)]
            book[empty[:len(worst)]] = learn[worst]
    near = _nearest(x, book)
    colours = (book / np.where(weight > 0, weight, 1)).clip(0, 255)
    if not alpha:
        colours[:, 3::4] = 255
    out, at, maps = words(np.rint(colours).astype(np.uint8).reshape(256, 4, 4), alpha).astype("<u2").tobytes(), 0, []
    for b, p in zip(blocks, levels):
        nh, nw = p.shape[0] // 2, p.shape[1] // 2
        m = np.zeros(nh * nw, np.uint8)
        m[_twiddle(nw, nh)] = near[at:at + len(b)].reshape(nh, nw)
        maps.append(m.tobytes())
        at += len(b)
    return out + b"".join(reversed(maps)), sizes[0][0], sizes[0][1], (HOLES if alpha else 0) | (0 if mip else PLAIN)
