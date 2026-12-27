"""Pictures and letters, all drawn here. Writes ART.BIN.

(c) 2026 Pascal Papara. GPL v3. Letters: DejaVu Sans (Bitstream Vera licence).

ART1, u32 n, n * (u16 side, u8 kind, u8 mips, u32 offset), then 128 bytes: widths of the letters; kind 0: 565, 1: 4444, twiddled
"""
from __future__ import annotations

import struct

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from .world import _noise

UMLAUTS = "ÄÖÜäöüß"
LETTERS = [chr(c) for c in range(32, 127)] + list(UMLAUTS)
WIDE, HIGH = 24, 23                                       # 10 letters a line, 11 lines in a square of 256


def _twiddle(p):
    n = len(p)
    r = np.zeros(n, int)
    for b in range(11):
        r |= (np.arange(n) >> b & 1) << 2 * b
    out = np.zeros(n * n, "<u2")
    out[(r[:, None] | r[None, :] << 1).ravel()] = p.ravel()
    return out.tobytes()


def _words(a, kind):
    c = np.clip(np.rint(a), 0, 255).astype(np.uint16)
    if kind:
        return (c[..., 3] >> 4) << 12 | (c[..., 0] >> 4) << 8 | (c[..., 1] >> 4) << 4 | c[..., 2] >> 4
    return (c[..., 0] >> 3) << 11 | (c[..., 1] >> 2) << 5 | c[..., 2] >> 3


def _encode(a, kind, mips):
    if not mips:
        return _twiddle(_words(a, kind))
    out, n = [], len(a)
    while n:
        out.append(_twiddle(_words(a, kind)))
        n //= 2
        if n:
            a = a.reshape(n, 2, n, 2, -1).mean((1, 3))
    return bytes(6) + b"".join(reversed(out))


def _tiling(rng, n, waves):
    a = np.zeros((n, n), np.float32)
    for k in range(waves[1]):
        w = waves[0] << k
        g = rng.random((w, w)).astype(np.float32)
        g = np.pad(g, ((0, 1), (0, 1)), "wrap")
        at = np.arange(n) * w / n
        i, f = at.astype(int), (at % 1).astype(np.float32)
        f = f * f * (3 - 2 * f)
        b = g[:, i] * (1 - f) + g[:, i + 1] * f
        a += (b[i] * (1 - f)[:, None] + b[i + 1] * f[:, None]) / (1 << k)
    return (a - a.min()) / np.ptp(a)


def _ground(rng):
    a = _tiling(rng, 256, (8, 5)) * .6 + _tiling(rng, 256, (64, 2)) * .4
    return np.repeat((128 + 127 * a)[..., None], 3, 2)


def _water(rng):
    a, b = _tiling(rng, 128, (4, 4)), _tiling(rng, 128, (6, 4))
    line = np.clip(1 - np.abs(a - b) * 5, 0, 1) ** 2
    return np.stack([120 + 110 * line, 150 + 100 * line, 170 + 85 * line], 2)


def _metal(rng):
    a = 175 + 50 * _tiling(rng, 64, (8, 3))
    a[::32] = a[:, ::32] = 90
    a[1::32] += 25
    for y in (6, 38):
        for x in (6, 26, 38, 58):
            a[y:y + 2, x:x + 2] = 80
    return np.repeat(a[..., None], 3, 2)


def _drawn(n, paint):
    """four times as large, then made smaller: smooth edges. What is not there has the colour of its surroundings"""
    im = Image.new("RGBA", (n * 4, n * 4), (0, 0, 0, 0))
    paint(ImageDraw.Draw(im), n * 4)
    a = np.asarray(im).astype(np.float32).reshape(n, 4, n, 4, 4)
    w = a[..., 3:].sum((1, 3))
    c = (a[..., :3] * a[..., 3:]).sum((1, 3)) / np.maximum(w, 1)
    c = np.where(w > 0, c, (a[..., :3] * a[..., 3:]).sum((0, 1, 2, 3)) / max(w.sum(), 1))
    return np.concatenate([c, w / 16], 2)


def _leaf(d, x, y, dx, dy, droop, long, width, rng):
    """a bent rib with fingers on both sides"""
    p = []
    for i in range(27):
        t = i / 26
        p.append((x + dx * long * t, y + dy * long * t + droop * long * t * t))
    for i in range(1, 26):
        t = i / 26
        (ax, ay), (bx, by) = p[i - 1], p[i + 1]
        l = np.hypot(bx - ax, by - ay) + 1e-6
        tx, ty, s = (bx - ax) / l, (by - ay) / l, width * np.sin(np.pi * min(1, t * .9 + .12)) ** .7
        g = int(rng.integers(95, 165))
        for side in (-1, 1):
            q = p[i][0] + tx * s * .7 - ty * s * side, p[i][1] + ty * s * .7 + tx * s * side + abs(droop) * s * .5
            h = l * .28
            d.polygon([(p[i][0] - tx * h, p[i][1] - ty * h), (p[i][0] + tx * h, p[i][1] + ty * h), q], fill=(g // 2, g, g // 4, 255))
    d.line(p, fill=(150, 165, 80, 255), width=max(2, int(long * .015)))


def _frond(rng):
    return _drawn(64, lambda d, n: _leaf(d, 0, n / 2, 1, 0, 0, n, n * .46, rng))


def _palm(rng):
    def paint(d, n):
        c = [(n * (.5 + .07 * np.sin(t * 1.6)), n * (1 - .66 * t)) for t in np.linspace(0, 1, 14)]
        for i, (a, b) in enumerate(zip(c, c[1:])):
            d.line([a, b], fill=(128 - i % 2 * 22, 104 - i % 2 * 18, 76 - i % 2 * 14, 255), width=int(n * (.045 - .0015 * i)))
        for a in np.linspace(-.35, np.pi + .35, 11):
            _leaf(d, *c[-1], np.cos(a), -np.sin(a) * .75, .55, n * .40, n * .055, rng)
    return _drawn(128, paint)


def _bush(rng):
    def paint(d, n):
        for a in np.linspace(.15, np.pi - .15, 13):
            _leaf(d, n / 2, n * .98, np.cos(a), -np.sin(a) * 1.25, .35, n * rng.uniform(.4, .5), n * .07, rng)
    return _drawn(64, paint)


def _glow():
    y, x = np.mgrid[0:64, 0:64] / 31.5 - 1
    a = np.clip(1 - np.hypot(x, y), 0, 1) ** 2 * 255
    return np.stack([np.full_like(a, 255)] * 3 + [a], 2)


def _font():
    im, d, wide = Image.new("L", (256, 256), 0), None, []
    d = ImageDraw.Draw(im)
    f = ImageFont.truetype("DejaVuSans-Bold.ttf", 17)
    for i, c in enumerate(LETTERS):
        d.text((i % 10 * WIDE + 2, i // 10 * HIGH), c, 255, font=f)
        wide.append(int(np.ceil(f.getlength(c))) + 1)
    a = np.asarray(im).astype(np.float32)
    return np.stack([np.full_like(a, 255)] * 3 + [a], 2), bytes(wide).ljust(128, b"\0")


def make() -> bytes:
    rng = np.random.default_rng(5)
    font, wide = _font()
    pictures = [(_ground(rng), 0, 1), (_water(rng), 0, 1), (_metal(rng), 0, 1), (_frond(rng), 1, 1), (_palm(rng), 1, 1),
                (_bush(rng), 1, 1), (_glow(), 1, 0), (font, 1, 0)]
    at = 8 + 8 * len(pictures) + 128
    head, body = struct.pack("<4sI", b"ART1", len(pictures)), b""
    for a, kind, mips in pictures:
        b = _encode(a, kind, mips)
        b += bytes(-len(b) % 32)
        head += struct.pack("<HBBI", len(a), kind, mips, at + len(body))
        body += b
    return head + wide + body
