"""bankNN.art: pictures. (c) 2026 Pascal Papara, GPL v3.

u32 count, u32 places; each: GXTX, u16 width, u16 height, u32 bytes, u16 sizes, u16 format. The first row is the lowest."""
import struct

import numpy as np

DXT1, DXT3 = 10, 11


def _blocks(data, w, h, alpha):
    size = 16 if alpha else 8
    bw, bh = max(1, w // 4), max(1, h // 4)
    a = np.frombuffer(data, np.uint8, bw * bh * size).reshape(-1, size)
    c = a[:, -8:].astype(np.uint32)
    ends = [c[:, k] | c[:, k + 1] << 8 for k in (0, 2)]
    p = np.zeros((len(a), 4, 4), int)
    p[:, :, 3] = 255
    for k, v in enumerate(ends):
        p[:, k, :3] = np.stack(((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31), 1)
    four = (ends[0] > ends[1]) | alpha
    p[:, 2, :3] = np.where(four[:, None], (2 * p[:, 0, :3] + p[:, 1, :3]) // 3, (p[:, 0, :3] + p[:, 1, :3]) // 2)
    p[:, 3, :3] = np.where(four[:, None], (p[:, 0, :3] + 2 * p[:, 1, :3]) // 3, 0)
    p[:, 3, 3] = np.where(four, 255, 0)
    bits = c[:, 4] | c[:, 5] << 8 | c[:, 6] << 16 | c[:, 7] << 24
    which = bits[:, None] >> 2 * np.arange(16, dtype=np.uint32) & 3
    out = p[np.arange(len(a))[:, None], which].reshape(bh, bw, 4, 4, 4)
    if alpha:
        out[..., 3] = np.stack((a[:, :8] & 15, a[:, :8] >> 4), 2).reshape(bh, bw, 4, 4) * 17
    return out.transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)[:h, :w].astype(np.uint8)


def _order(w, h):
    x, y = np.meshgrid(np.arange(w), np.arange(h))
    out, bit, i = np.zeros((h, w), int), 0, 0
    while 1 << i < max(w, h):
        for side, v in ((w, x), (h, y)):
            if 1 << i < side:
                out |= (v >> i & 1) << bit
                bit += 1
        i += 1
    return out


def decode(data, at=0):
    """the largest size as rows of red, green, blue, alpha"""
    if data[at:at + 4] != b"GXTX":
        raise ValueError("not a picture")
    w, h, size, _, kind = struct.unpack_from("<HHIHH", data, at + 4)
    d = data[at + 16:at + 16 + size]
    if len(d) < size or not w or not h:
        raise ValueError("a picture is cut off")
    if kind in (DXT1, DXT3):
        return _blocks(d, w, h, kind == DXT3)
    if kind & 255 == 15:                        # 256 colours; the high byte counts the palettes
        colours = np.frombuffer(d, np.uint8, 1024, w * h).reshape(256, 4)[:, [2, 1, 0, 3]]
        return colours[np.frombuffer(d, np.uint8, w * h)[_order(w, h)]]
    if kind == 3:
        g = np.frombuffer(d, np.uint8, w * h)[_order(w, h)]
        return np.stack((g, g, g, np.full_like(g, 255)), 2)
    v = np.frombuffer(d, "<u2", w * h)[_order(w, h)].astype(int)
    if kind == 5:
        c = (v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31, v * 0 + 255
    elif kind == 0:
        c = (v >> 10 & 31) * 255 // 31, (v >> 5 & 31) * 255 // 31, (v & 31) * 255 // 31, (v >> 15) * 255
    elif kind == 4:                             # grey and how solid
        c = v & 255, v & 255, v & 255, v >> 8
    elif kind == 1:
        c = (v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17, (v >> 12) * 17
    else:
        raise ValueError(f"unknown picture format {kind}")
    return np.stack(c, 2).astype(np.uint8)


def places(data):
    n, = struct.unpack_from("<I", data)
    if 4 + 4 * n > len(data):
        raise ValueError("the file of pictures is cut off")
    return struct.unpack_from(f"<{n}I", data, 4)
