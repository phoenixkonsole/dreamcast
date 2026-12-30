"""Pictures and draw lists as the GameCube's graphics chip takes them. Everything is big endian."""
import struct

import numpy as np

RGB565, RGB5A3, C4, C8, CMPR = 4, 5, 8, 9, 14


def cmpr(data, w, h):
    """S3TC in tiles of 8 x 8 -> array h, w, 4"""
    bw, bh = (w + 7) // 8 * 2, (h + 7) // 8 * 2
    raw = np.frombuffer(data, np.uint8, bw * bh * 8).reshape(-1, 8).astype(np.int32)
    a, b = raw[:, 0] << 8 | raw[:, 1], raw[:, 2] << 8 | raw[:, 3]

    def rgb(c):
        r, g, l = c >> 11, c >> 5 & 63, c & 31
        return np.stack([r << 3 | r >> 2, g << 2 | g >> 4, l << 3 | l >> 2, np.full_like(c, 255)], 1)
    ca, cb = rgb(a), rgb(b)
    four = (a > b)[:, None]
    c2 = np.where(four, (ca * 5 + cb * 3) >> 3, (ca + cb) >> 1)
    c3 = np.where(four, (ca * 3 + cb * 5) >> 3, (ca + cb) >> 1)
    c2[:, 3] = 255
    c3[:, 3] = np.where(four[:, 0], 255, 0)
    pal = np.stack([ca, cb, c2, c3], 1)
    idx = np.stack([raw[:, 4 + y] >> (6 - 2 * x) & 3 for y in range(4) for x in range(4)], 1)
    px = np.take_along_axis(pal, idx[:, :, None], 1).reshape(bh // 2, bw // 2, 2, 2, 4, 4, 4)
    return px.transpose(0, 2, 4, 1, 3, 5, 6).reshape(bh * 4, bw * 4, 4)[:h, :w].astype(np.uint8)


def _colours(raw, kind):
    """entries of a palette: 0 grey with alpha, 1 565, 2 555 or 3444"""
    c = np.frombuffer(raw[:len(raw) // 2 * 2], ">u2").astype(np.int32)
    five = lambda v: v << 3 | v >> 2
    full = np.full_like(c, 255)
    if kind == 0:
        return np.stack([c & 255] * 3 + [c >> 8], 1)
    if kind == 1:
        g = c >> 5 & 63
        return np.stack([five(c >> 11), g << 2 | g >> 4, five(c & 31), full], 1)
    a = c >> 12 & 7
    return np.where((c >> 15 & 1)[:, None], np.stack([five(c >> 10 & 31), five(c >> 5 & 31), five(c & 31), full], 1),
                    np.stack([(c >> 8 & 15) * 17, (c >> 4 & 15) * 17, (c & 15) * 17, a << 5 | a << 2 | a >> 1], 1))


def paletted(data, palette, w, h, kind, bits):
    """indices of 8 bits in tiles of 8 x 4, or of 4 bits in tiles of 8 x 8"""
    th = 4 if bits == 8 else 8
    bw, bh = (w + 7) // 8, (h + th - 1) // th
    raw = np.frombuffer(data, np.uint8, bw * bh * 32)
    i = raw if bits == 8 else np.stack([raw >> 4, raw & 15], 1).reshape(-1)
    i = i.reshape(bh, bw, th, 8).transpose(0, 2, 1, 3).reshape(bh * th, bw * 8)[:h, :w]
    pal = np.zeros((1 << bits, 4), np.int32)
    c = _colours(palette[:2 << bits], kind)
    pal[:len(c)] = c
    return pal[i].astype(np.uint8)


def raster(b, r, offset):
    """The picture of a raster at r in b; offset: address -> place in b or None. None: a kind this program does not know"""
    w, h, kind = (struct.unpack_from(">I", b, r + o)[0] for o in (0xC, 0x10, 0x40))
    px = offset(struct.unpack_from(">I", b, r + 0x50)[0])
    if px is None or not (0 < w <= 1024 and 0 < h <= 1024):
        return None
    if kind == CMPR:
        return cmpr(b[px:px + max(w, 8) * max(h, 8) // 2], w, h)
    if kind in (RGB565, RGB5A3):                            # tiles of 4 x 4
        bw, bh = (w + 3) // 4, (h + 3) // 4
        c = _colours(b[px:px + bw * bh * 32], 1 if kind == RGB565 else 2)
        return None if len(c) < bw * bh * 16 else c.reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)[:h, :w].astype(np.uint8)
    if kind in (C4, C8):
        pal = offset(struct.unpack_from(">I", b, r + 0x54)[0])
        return None if pal is None else paletted(b[px:], b[pal:], w, h, struct.unpack_from(">I", b, r + 0x44)[0], 8 if kind == C8 else 4)
    return None


GREY = np.full((8, 8, 4), (128, 128, 128, 255), np.uint8)        # in place of a picture that cannot be read


def draws(data, sizes):
    """Yields (primitive, indices n x attributes). sizes: bytes of each index, 1 or 2"""
    dt = np.dtype([(str(i), ">u2" if s == 2 else "u1") for i, s in enumerate(sizes)])
    p = 0
    while p + 3 <= len(data):
        op = data[p]
        if op == 0:
            p += 1
            continue
        if op & 0xF8 not in (0x80, 0x90, 0x98, 0xA0):
            raise ValueError(f"draw list: {op:#x} at {p:#x}")
        n, = struct.unpack_from(">H", data, p + 1)
        v = np.frombuffer(data, dt, n, p + 3)
        yield op & 0xF8, np.stack([v[k].astype(np.int32) for k in dt.names], 1)
        p += 3 + n * dt.itemsize


def triangles(prim, idx):
    """-> t x 3 x attributes, with one winding; those without area are dropped"""
    n = len(idx)
    if prim == 0x90:
        t = np.arange(n // 3 * 3).reshape(-1, 3)
    elif prim == 0x98:
        i = np.arange(max(n - 2, 0))
        t = np.stack([i, i + 1 + (i & 1), i + 2 - (i & 1)], 1)
    elif prim == 0xA0:
        i = np.arange(1, max(n - 1, 1))
        t = np.stack([np.zeros_like(i), i, i + 1], 1)
    else:
        i = np.arange(n // 4) * 4
        t = np.concatenate([np.stack([i, i + 1, i + 2], 1), np.stack([i, i + 2, i + 3], 1)])
    t = idx[t.reshape(-1)].reshape(-1, 3, idx.shape[1])
    p = t[:, :, 0]
    return t[(p[:, 0] != p[:, 1]) & (p[:, 1] != p[:, 2]) & (p[:, 0] != p[:, 2])]
