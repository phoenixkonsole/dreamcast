"""Pictures for the screen, and their codes for the PowerVR2. (c) 2026 Pascal Papara, GPL v3.

NAME.CTS: CTS1, u32 pictures, bytes, 0; each: u32 place, u16 width, height of the texture, u16 width, height used,
u16 form (0: 565, 1: 4444, 2: 565 with VQ, 3: 4444 with VQ), 0; from a multiple of 32 on the pictures, twiddled. Their order is that of PACKS."""
import io
import struct

import numpy as np
from PIL import Image

from rk import tex

from . import texture

SOFT = 4
GA, GM, GS, MS, SS, TS, RS, PF = ("sprites/%s.art" % n for n in ("gamesprites", "gmcsprites", "gsprites", "msprites", "ssprites", "tsprites", "rsprites", "pfont"))
MOVIE = 45                                              # pictures of the loading movie: every other one
# file, number (or None: a png), form
PACKS = {
    "LOGO": [("sega.png", None, 0), ("hitmaker.png", None, 0), ("strange.png", None, 0)],
    "TITLE": [("j_title.png", "flip", 0), (GS, 6, 1), (PF, 11, 1), (PF, 5, 1)],
    "MENU": [(MS, 60, 0), (MS, 61, 0), (MS, 10, 0), (MS, 9, 0), (PF, 5, 1), ("j_guide_00.png", "glow", 1)],
    "DRIVER": [(SS, i, 1) for i in (7, 8, 9, 10, 65, 78, 104, 109, 125, 127)] + [("j_guide_00.png", "glow", 1)],
    "LOAD": [(GS, 0, 1), (TS, 0, 1), (TS, 6, 1)] + [("avi/loading.avi", 2 * i, 2) for i in range(MOVIE)],
    "HUD": [(GM, i, 3) for i in (7, 1, 5, 6, 4, 2, 3, 0, 20)] + [("bank00.art", 8, 1), (PF, 9, 3)] + [(GA, i, 3) for i in (0, 3, 5, 7)],
    "RESULT": [(RS, i, 1) for i in (61, 62, 63, 46, 49, 41)],
}


def needs(name):
    return sorted({f for f, _, _ in PACKS[name]})


def words4444(p):
    c = np.asarray(p).astype(np.uint16) >> 4
    return c[..., 3] << 12 | c[..., 0] << 8 | c[..., 1] << 4 | c[..., 2]


def book_of(x):
    """256 blocks that stand for all, and which one stands for each"""
    book = x[np.linspace(0, len(x) - 1, 256).astype(int)]
    for _ in range(6):
        near = tex._nearest(x, book)
        n = np.bincount(near, minlength=256)
        for k in range(16):
            book[:, k] = np.where(n > 0, np.bincount(near, x[:, k], 256) / np.maximum(n, 1), book[:, k])
        empty = np.flatnonzero(n == 0)
        worst = np.argsort(-((x - book[near]) ** 2).sum(1), kind="stable")[:len(empty)]
        book[empty[:len(worst)]] = x[worst]
    return book, tex._nearest(x, book)


def blocks_of(p):
    return p.reshape(p.shape[0] // 2, 2, p.shape[1] // 2, 2, 4).transpose(0, 2, 3, 1, 4).reshape(-1, 16).astype(np.float32)


def book_bytes(book):
    return words4444(np.rint(book).clip(0, 255).reshape(256, 4, 4)).astype("<u2").tobytes()


def still(rgba):
    """4444 with VQ, one size, sides may differ"""
    book, near = book_of(blocks_of(rgba))
    h, w = rgba.shape[0] // 2, rgba.shape[1] // 2
    m = np.zeros(h * w, np.uint8)
    m[tex._twiddle(w, h)] = near.reshape(h, w)
    return book_bytes(book) + m.tobytes()


def soft(rgba, limit):
    """VQ with smaller copies and 16 steps of being seen through: data, side, side, flags"""
    side = 8
    while side < min(limit, max(rgba.shape[:2]) * .75):
        side *= 2
    im, levels = Image.fromarray(rgba), []
    for k in range(side.bit_length()):
        levels.append(np.asarray(im.resize((side >> k,) * 2, Image.BOX)).astype(np.float32))
    levels[-1] = np.repeat(np.repeat(levels[-1], 2, 0), 2, 1)
    blocks = [blocks_of(p) for p in levels]
    book, near = book_of(np.concatenate(blocks))
    at, maps = 0, []
    for b, p in zip(blocks, levels):
        h, w = p.shape[0] // 2, p.shape[1] // 2
        m = np.zeros(h * w, np.uint8)
        m[tex._twiddle(w, h)] = near[at:at + len(b)].reshape(h, w)
        maps.append(m.tobytes())
        at += len(b)
    return book_bytes(book) + b"".join(reversed(maps)), side, side, SOFT


def encode(rgba, limit, use, part=0):
    """use: 0 solid, 1 holes, 2 see-through; part: how much of its light is a soft copy"""
    rgba = np.asarray(rgba)
    if use and (rgba.shape[2] == 3 or (rgba[..., 3] >= 250).all()):
        use = 0
    if part > .02 and use == 0:
        from . import halo
        return halo.encode(rgba[..., :3], limit, part)
    if use == 2 and rgba.shape[2] == 4 and (rgba[..., 3] < 250).any():
        return soft(rgba, limit)
    return tex.encode(rgba, limit, holes=False if use != 1 else None)


def movie(data, n):
    """picture n of an AVI with plain pictures of 24 bits"""
    w, h = struct.unpack_from("<ii", data, data.index(b"strf") + 12)
    at = data.index(b"movi") + 4
    while True:
        tag, size = data[at:at + 4], struct.unpack_from("<I", data, at + 4)[0]
        if tag in (b"00db", b"00dc"):
            if not n:
                row = (3 * w + 3) & ~3
                return np.frombuffer(data, "u1", row * h, at + 8).reshape(h, row)[::-1, :3 * w].reshape(h, w, 3)[..., ::-1]
            n -= 1
        elif tag not in (b"JUNK", b"LIST"):
            raise ValueError("the loading movie ends early")
        at += 8 + (4 if tag == b"LIST" else size + (size & 1))


def picture(files, source, which):
    if source.endswith(".avi"):
        return movie(files[source], which)
    if source.endswith(".png"):
        p = np.asarray(Image.open(io.BytesIO(files[source])).convert("RGB"))
        if which == "glow":                             # white writing on black: what is black is not there
            return np.dstack((np.full(p.shape, 255, np.uint8), p.max(2)))
        if which == "flip":
            return p[::-1]
        if p.shape[1] == 640:                           # logos: the part with something on it, fit for 512 wide
            some = (np.abs(p.astype(int) - p[0, 0]) > 24).any(2)
            y, x = np.flatnonzero(some.any(1)), np.flatnonzero(some.any(0))
            p = p[y[0]:y[-1] + 1, x[0]:x[-1] + 1]
            if p.shape[1] > 512:
                p = np.asarray(Image.fromarray(p).resize((512, p.shape[0]), Image.BOX))
        return p
    art = files[source]
    return texture.decode(art, texture.places(art)[which])[::-1]


def pack(name, files):
    heads, body = [], b""
    for source, which, form in PACKS[name]:
        p = picture(files, source, which)
        if p.shape[2] == 3:
            p = np.dstack((p, np.full(p.shape[:2], 255, np.uint8)))
        h, w = p.shape[:2]
        W, H = max(8, 1 << (w - 1).bit_length()), max(8, 1 << (h - 1).bit_length())
        if (W, H) != (w, h):
            p = np.pad(p, ((0, H - h), (0, W - w), (0, 0)), "edge" if form not in (1, 3) else "constant")
        if form == 3:
            data = still(p)
        elif form == 2:
            data = tex.encode(p, mip=False, holes=False)[0]
        else:
            c = words4444(p) if form == 1 else tex.words(p, False)
            out = np.zeros(W * H, "<u2")
            out[tex._twiddle(W, H)] = c
            data = out.tobytes()
        heads.append(struct.pack("<I6H", len(body), W, H, w, h, form, 0))
        body += data + bytes(-len(data) % 32)
    head = b"CTS1" + struct.pack("<3I", len(heads), len(body), 0) + b"".join(heads)
    return name, head + bytes(-len(head) % 32) + body
