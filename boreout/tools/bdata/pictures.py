"""Picture collections of the player's disc (.dic): RenderWare streams with textures as the GameCube holds them.

Chunks have a little endian head (kind, size, version); what is inside a native texture is big endian: platform 6, filter, names of
32 bytes at 24 and 56, then format, alpha, width, height, depth, levels, type, the chip's own format (0xff: as
the format word says), then a palette if there is one, the size of the picture and its texels.
"""
import struct

import numpy as np

from . import gx

DICTIONARY, NATIVE, GREY_ALPHA = 0x16, 0x15, 3


def _tiles(data, w, h, tw, th, size):
    """rows of texels out of tiles of tw x th with size bytes each"""
    bw, bh = (w + tw - 1) // tw, (h + th - 1) // th
    a = np.frombuffer(data, np.uint8, bw * bh * tw * th * size).reshape(bh, bw, th, tw, size)
    return a.transpose(0, 2, 1, 3, 4).reshape(bh * th, bw * tw, size)[:h, :w]


def picture(data, w, h, kind, compression):
    """kind: format word of RenderWare, 0x100 1555, 0x200 565, 0x300 4444, 0x400 grey, 0x500 8888, 0x600 888; + 0x2000 / 0x4000 palettes"""
    if compression == gx.CMPR:
        return gx.cmpr(data[4:], w, h)
    colour = kind & 0xF00
    if kind & 0x6000:
        bits = 8 if kind & 0x2000 else 4
        size = 2 << bits
        return gx.paletted(data[size + 4:], data[:size], w, h, 1 if colour == 0x200 else 2, bits)
    data = data[4:]
    if compression == GREY_ALPHA:
        t = _tiles(data, w, h, 4, 4, 2)
        return np.stack([t[:, :, 1]] * 3 + [t[:, :, 0]], 2)
    if colour in (0x500, 0x600):                        # 64 bytes a tile: 16 x alpha and red, then 16 x green and blue
        bw, bh = (w + 3) // 4, (h + 3) // 4
        a = np.frombuffer(data, np.uint8, bw * bh * 64).reshape(bh, bw, 2, 4, 4, 2).transpose(0, 3, 1, 4, 2, 5).reshape(bh * 4, bw * 4, 4)[:h, :w]
        return a[:, :, [1, 2, 3, 0]].copy()
    if colour == 0x400:
        g = _tiles(data, w, h, 8, 4, 1)[:, :, 0]
        return np.stack([g, g, g, g], 2)
    if colour in (0x100, 0x200, 0x300):
        t = _tiles(data, w, h, 4, 4, 2)
        return gx._colours(t.tobytes(), 1 if colour == 0x200 else 2).reshape(t.shape[0], t.shape[1], 4).astype(np.uint8)
    return None


def dictionary(data, say=None):
    """-> name -> picture"""
    out = {}
    if len(data) < 28 or struct.unpack_from("<I", data)[0] != DICTIONARY:
        return out
    at, end = 12, min(len(data), 12 + struct.unpack_from("<I", data, 4)[0])
    while at + 12 <= end:
        kind, size = struct.unpack_from("<II", data, at)
        body = at + 12
        if kind == NATIVE and size > 12 + 108:
            b = body + 12
            name = data[b + 24:b + 56].split(b"\0")[0].decode("latin-1").lower()
            form, _, w, h, _, _, _, compression = struct.unpack_from(">IIHH4B", data, b + 88)
            px = None
            if 0 < w <= 1024 and 0 < h <= 1024:
                try:
                    px = picture(data[b + 104:body + size], w, h, form, compression)
                except ValueError:
                    pass
            if px is None and say:
                say(f"picture {name}: {w} x {h}, format {form:#x}/{compression:#x} is not known")
            elif px is not None:
                out[name] = px
        at = body + size
    return out


def font(data):
    """A font (.fnt): 224 letters from the space on, 32 bytes each: -1 if it has no picture, its corners in the picture, its width in
    heights of a line, and the gaps on both sides. Then a name and a dictionary. -> [(corners or None, width, before, after)], picture"""
    out, at = [], 12
    for i in range(224):
        if at + 32 > len(data):
            return [], None
        none, u0, v0, u1, v1, width, before, after = struct.unpack_from("<i7f", data, at + 32 * i)
        ok = none == 0 and 0 <= u0 < u1 <= 1 and 0 <= v0 < v1 <= 1
        out.append(((u0, v0, u1, v1) if ok else None, width if 0 < width < 4 else .5, before, after))
    start = data.find(struct.pack("<I", DICTIONARY), at + 224 * 32)
    pics = dictionary(data[start:]) if start > 0 else {}
    return out, next(iter(pics.values()), None)
