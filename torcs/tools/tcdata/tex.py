"""Pictures for the PowerVR2: a book of 256 blocks of four texels, square, with smaller versions before the larger ones.

As the small ones come first, the console can leave out the largest when the video memory is short.
(c) 2026 Pascal Papara, GPL v3
"""
from __future__ import annotations

import hashlib
import struct
from pathlib import Path

import numpy as np
from PIL import Image

from rdata import pack as base

ALPHA, NOMIPS = 1, 2
CACHE: Path | None = None
VERSION = b"1"


def load(path: Path) -> np.ndarray:
    with Image.open(path) as im:
        return np.asarray(im.convert("RGBA"))


def over(rgba, colour):
    """what can be seen through gets this colour behind it"""
    a = rgba[..., 3:].astype(np.float32) / 255
    out = rgba.copy()
    out[..., :3] = np.rint(rgba[..., :3] * a + np.array(colour, np.float32) * (1 - a))
    out[..., 3] = 255
    return out


def side_of(rgba, limit):
    side = 8
    while side < min(limit, max(rgba.shape[:2]) * .75):
        side *= 2
    return side


def encode(rgba: np.ndarray, limit=256, mips=True, alpha=None) -> tuple[bytes, int, int]:
    """data, side and flags"""
    if alpha is None:
        alpha = bool((rgba[:, :, 3] < 128).mean() > .002)
    key = hashlib.sha256(VERSION + struct.pack("<3I2?", limit, *rgba.shape[:2], mips, alpha) + rgba.tobytes()).hexdigest()[:32]
    if CACHE:
        try:
            raw = (CACHE / key).read_bytes()
            return raw[8:], *struct.unpack("<2I", raw[:8])
        except OSError:
            pass
    data, side = _encode(rgba, limit, mips, alpha)
    flags = (ALPHA if alpha else 0) | (0 if mips else NOMIPS)
    if CACHE:
        part = CACHE / f"{key}.{id(rgba)}"
        part.write_bytes(struct.pack("<2I", side, flags) + data)
        part.replace(CACHE / key)
    return data, side, flags


def _encode(rgba, limit, mips, alpha):
    h, w = rgba.shape[:2]
    side = side_of(rgba, limit)
    im = Image.fromarray(base._bleed(rgba) if alpha else rgba)
    levels, s = [], side
    solid = (rgba[..., 3] > 127).mean()
    while s:
        px = np.asarray(im.resize((s, s), Image.BOX if s < min(w, h) else Image.BILINEAR)).astype(np.float32)
        if alpha and s < side:                      # leaves must not get fewer with the distance
            edge = max(np.quantile(px[..., 3], 1 - solid), 8)
            px = px.copy()
            px[..., 3] = np.where(px[..., 3] >= edge, 255, 0)
        levels.append(px)
        s = s // 2 if mips else 0
    if mips:
        levels[-1] = np.repeat(np.repeat(levels[-1], 2, 0), 2, 1)
    blocks = [p.reshape(p.shape[0] // 2, 2, p.shape[1] // 2, 2, 4).transpose(0, 2, 3, 1, 4).reshape(-1, 16) for p in levels]
    weight = np.tile((1, 1.4, .8, 2.5 if alpha else 0), 4).astype(np.float32)
    every = np.concatenate(blocks) * weight
    x = every[:: len(every) // 12000 + 1]           # some are enough to find the book
    start = x[np.linspace(0, len(x) - 1, 256).astype(int)]
    book = start[np.argsort(start.sum(1))].copy()
    for _ in range(6):
        near = base._nearest(x, book)
        count = np.bincount(near, minlength=256)
        for k in range(16):
            book[:, k] = np.where(count > 0, np.bincount(near, x[:, k], 256) / np.maximum(count, 1), book[:, k])
        empty = np.flatnonzero(count == 0)
        if 0 < len(empty) <= len(x):
            book[empty] = x[np.argsort(-((x - book[near]) ** 2).sum(1), kind="stable")[:len(empty)]]
    near = base._nearest(every, book)
    colours = (book / np.where(weight > 0, weight, 1)).clip(0, 255)
    if not alpha:
        colours[:, 3::4] = 255
    out, at, maps = base._words(np.rint(colours).astype(np.uint8).reshape(256, 4, 4), alpha).astype("<u2").tobytes(), 0, []
    for b, p in zip(blocks, levels):
        n = p.shape[0] // 2
        m = np.zeros(n * n, np.uint8)
        m[base._morton(n)] = near[at:at + len(b)].reshape(n, n)
        maps.append(m.tobytes())
        at += len(b)
    return out + b"".join(reversed(maps)), side


def book(some: list[tuple[bytes, int, int]]) -> bytes:
    """number, then for each: place, side, flags. The console wants each at a multiple of 32"""
    at = 4 + 8 * len(some)
    at += -at % 32
    head, body = struct.pack("<I", len(some)), b""
    for data, side, flags in some:
        head += struct.pack("<IHH", at + len(body), side, flags)
        body += data + bytes(-len(data) % 32)
    return head.ljust(at, b"\0") + body
