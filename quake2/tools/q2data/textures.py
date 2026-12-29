"""Pictures of Quake II as textures for the PowerVR2. GPL-3.0-or-later."""
import io
import os
import struct
import sys

import numpy as np
from PIL import Image

try:
    from rtcwdata import convert as rtcw
except ImportError:         # in the source tree the shared parts are next door
    sys.path.insert(1, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "rtcw", "tools"))
    from rtcwdata import convert as rtcw

ARGB1555, RGB565, ARGB4444 = rtcw.ARGB1555, rtcw.RGB565, rtcw.ARGB4444


def pcx(data):
    """8 bit picture: (indexes [h, w], palette or None)"""
    x0, y0, x1, y1 = struct.unpack_from("<4H", data, 4)
    w, h, line = x1 - x0 + 1, y1 - y0 + 1, struct.unpack_from("<H", data, 66)[0]
    if data[0] != 10 or data[3] != 8 or w > 4096 or h > 4096:
        raise ValueError("not a PCX of this game")
    out, i, need, end = bytearray(), 128, line * h, len(data)
    while len(out) < need and i < end:
        b = data[i]
        i += 1
        if b >= 0xc0 and i < end:
            out += data[i:i + 1] * (b & 63)
            i += 1
        else:
            out.append(b)
    out = bytes(out[:need]).ljust(need, b"\0")
    palette = data[-768:] if len(data) > 897 and data[-769] == 12 else None
    return np.frombuffer(out, "u1").reshape(h, line)[:, :w], palette


def bleed(p):
    """Texels that are not seen get the colour of their neighbours: no seams with a filter."""
    seen = p[..., 3] > 0
    if seen.all() or not seen.any():
        return p
    p = p.copy()
    for _ in range(4):
        total, count = np.zeros(p.shape[:2] + (3,), np.float32), np.zeros(p.shape[:2], np.float32)
        for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
            s = np.roll(seen, (dy, dx), (0, 1))
            total += np.roll(p[..., :3], (dy, dx), (0, 1)) * s[..., None]
            count += s
        new = ~seen & (count > 0)
        p[new, :3] = total[new] / count[new][:, None]
        seen |= new
    p[~seen, :3] = 0
    return p


def paletted(index, palette, clear=True):
    """RGBA floats; colour 255 is a hole"""
    colours = np.frombuffer(palette, "u1").reshape(256, 3)
    p = np.empty(index.shape + (4,), np.float32)
    p[..., :3] = colours[index]
    p[..., 3] = np.where(index == 255, 0, 255) if clear else 255
    return bleed(p) if clear else p


def tga(data):
    return np.asarray(Image.open(io.BytesIO(data)).convert("RGBA"), np.float32).copy()


def power(n, low=8, high=256):
    p = low
    while p < n and p < high:
        p *= 2
    return p


def resize(p, w, h):
    if p.shape[1] == w and p.shape[0] == h:
        return p
    chans = [np.asarray(Image.fromarray(p[..., i].astype(np.float32)).resize((w, h), Image.Resampling.BICUBIC)) for i in range(4)]
    return np.clip(np.stack(chans, -1), 0, 255)


def head(w, h, ow, oh, fmt, vq, alpha, mips):
    return struct.pack("<4sHHHHBBBB", b"RTX1", w, h, ow, oh, fmt, vq, alpha, mips)


def format_of(p):
    a = p[..., 3]
    if a.min() >= 250:
        return RGB565, 0
    return (ARGB4444 if np.mean((a > 24) & (a < 232)) > .04 else ARGB1555), 1


def blocks(p):
    h, w = p.shape[:2]
    return p.reshape(h // 2, 2, w // 2, 2, 4).transpose(0, 2, 3, 1, 4).reshape(-1, 16)      # column by column


def smaller(p):
    h, w = p.shape[:2]
    q = p.reshape(h // 2, 2, w // 2, 2, 4)
    a = q[..., 3:]
    out = q.mean((1, 3))
    total = a.sum((1, 3))
    seen = total[..., 0] > 0
    out[seen, :3] = ((q[..., :3] * a).sum((1, 3)) / np.maximum(total, 1))[seen]
    return out


def encode(p, ow, oh, mips, size=None):
    """p: RGBA floats, sides powers of two"""
    h, w = p.shape[:2]
    fmt, alpha = format_of(p)
    mips = mips and w == h
    chain = [p]
    if mips:
        while chain[0].shape[0] > 1:
            chain.insert(0, smaller(chain[0]))
    if w * h <= 1024:
        out = bytearray(6 if mips else 0)
        for q in chain:
            s = q.shape[0]
            t = np.empty(q.shape[0] * q.shape[1], "<u2")
            t[rtcw.twiddle(q.shape[1], s).reshape(-1)] = rtcw.pack(q, fmt).reshape(-1)
            out += t.tobytes()
        return head(w, h, ow, oh, fmt, 0, alpha, mips) + bytes(out)
    if mips:
        chain[0] = np.repeat(np.repeat(chain[0], 2, 0), 2, 1)      # 1x1 is a block of its own
    all_blocks = [blocks(q) for q in chain]
    book, index = rtcw.codebook(np.concatenate(all_blocks))
    out, at = bytearray(), 0
    for q, b in zip(chain, all_blocks):
        order = np.empty(len(b), np.uint8)
        order[rtcw.twiddle(q.shape[1] // 2, q.shape[0] // 2).reshape(-1)] = index[at:at + len(b)]
        at += len(b)
        out += order.tobytes()
    return head(w, h, ow, oh, fmt, 1, alpha, mips) + rtcw.pack(book.reshape(256, 4, 4), fmt).tobytes() + bytes(out)


def bright(p, by=2):
    """what the original did with the setting "intensity" """
    p[..., :3] = np.minimum(p[..., :3] * by, 255)
    return p


def wall(p, limit=256):
    h, w = p.shape[:2]
    s = power(max(w, h), 8, limit)
    return encode(resize(bright(p), s, s), w, h, True)


def skin(p, limit=256):
    h, w = p.shape[:2]
    return encode(resize(bright(p), power(w * .8, 8, limit), power(h * .8, 8, limit)), w, h, False)


def sky(p):
    h, w = p.shape[:2]
    return encode(resize(p, power(w), power(h)), w, h, False)


def picture(p):
    """Pictures on the screen keep their texels and get an edge; alpha 2 says so."""
    h, w = p.shape[:2]
    if w > 1024 or h > 1024:
        p = resize(p, min(w, 1024), min(h, 1024))
    th, tw = power(p.shape[0], 8, 1024), power(p.shape[1], 8, 1024)
    q = np.zeros((th, tw, 4), np.float32)
    q[:p.shape[0], :p.shape[1]] = p
    if p.shape[1] < tw:
        q[:p.shape[0], p.shape[1]:] = p[:, -1:] * (1, 1, 1, 1)
    if p.shape[0] < th:
        q[p.shape[0]:] = q[p.shape[0] - 1]
    if tw * th > 16384:
        data = bytearray(encode(q, w, h, False))
    else:
        fmt, alpha = format_of(q)
        t = np.empty(tw * th, "<u2")
        t[rtcw.twiddle(tw, th).reshape(-1)] = rtcw.pack(q, fmt).reshape(-1)
        data = bytearray(head(tw, th, w, h, fmt, 0, alpha, 0) + t.tobytes())
    if (w, h) != (tw, th) and max(w, h) <= 1024:
        data[14] |= 2
    return bytes(data)


def light(p):
    """[h, w, 3] bytes, not packed"""
    h, w = p.shape[:2]
    q = np.full((h, w, 4), 255, np.float32)
    q[..., :3] = p
    t = np.empty(w * h, "<u2")
    t[rtcw.twiddle(w, h).reshape(-1)] = rtcw.pack(q, RGB565).reshape(-1)
    return head(w, h, w, h, RGB565, 0, 0, 0) + t.tobytes()


def light_packed(p):
    h, w = p.shape[:2]
    q = np.full((h, w, 4), 255, np.float32)
    q[..., :3] = p
    return encode(q, w, h, False)
