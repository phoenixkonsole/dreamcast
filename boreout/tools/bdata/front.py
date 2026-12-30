"""Pictures of the screen for the program (BDP1): menus, dials, signs, effects and letters. The order is that of src/ui.h.

What the player's disc has comes from its dictionaries; what the game cannot do without is drawn here otherwise.
"""
import struct

import numpy as np
from PIL import Image, ImageDraw

from sdata.pictures import LIGHT, PLAIN, THROUGH, encode

from . import pictures

P, T, L = PLAIN, THROUGH, LIGHT
# name on the disc, tiles side by side, side of a tile, kind
PLAN = [("title", 1, 256, P), ("burnlogo", 1, 256, T), ("deflt_bg", 2, 256, P), ("car_bg", 2, 256, P), ("winscrn", 2, 256, P), ("legalgcn", 2, 256, P),
        ("acclaim", 2, 256, P), ("critgame", 2, 256, P), ("rendware", 2, 256, P), ("dolby", 2, 256, P), ("tyretrak", 1, 128, P), ("iconb_2_gc", 1, 128, T),
        ("speedo", 1, 256, T), ("brnmtr", 1, 128, T), ("pos", 1, 128, T), ("check", 1, 128, T), ("start", 1, 128, T), ("finish", 1, 128, T), ("d_arrws1", 1, 128, T), ("turnind", 1, 128, T),
        *((f"sign{i:02}_8", 1, 64, T) for i in range(1, 13)), ("warnsign", 1, 64, T), ("shadow", 1, 64, T), ("fxcorona", 1, 128, L), ("fxcarcor", 1, 64, L),
        ("fxglass", 1, 32, T), ("spark", 1, 32, L), ("puff", 1, 64, T), ("fxdust", 1, 64, T), ("fxfflash", 1, 64, T), ("fxskid", 1, 64, T), ("fxbodywk", 1, 64, T), ("fire", 1, 64, L), ("fxblksmk", 1, 64, T), ("glassb", 1, 256, T),
        *((f"track_{i}", 1, 256, T) for i in range(1, 8)), *((f"trackb{i:02}", 1, 256, P) for i in range(1, 17))]
FONTS = "headline", "haet", "smfnton2"          # smfntof2 is the outline of the last one
LETTERS = 224


def _dot(side, power, colour=(255, 255, 255)):
    y, x = np.mgrid[0:side, 0:side] / (side - 1) * 2 - 1
    a = np.clip(1 - np.hypot(x, y), 0, 1) ** power
    return np.dstack([np.full((side, side), c) for c in colour] + [a * 255]).astype(np.uint8)


def _drawn(w, h, draw):
    im = Image.new("RGBA", (w * 4, h * 4), (0, 0, 0, 0))
    draw(ImageDraw.Draw(im))
    return np.asarray(im.resize((w, h), Image.LANCZOS)).copy()


def _sign(way):
    def draw(d):
        d.polygon([(128, 6), (250, 128), (128, 250), (6, 128)], (20, 20, 20, 255))
        d.polygon([(128, 24), (232, 128), (128, 232), (24, 128)], (250, 210, 20, 255))
        x = lambda v: v if way > 0 else 256 - v
        d.line([(x(104), 190), (x(104), 104), (x(150), 104)], (20, 20, 20, 255), 24)
        d.polygon([(x(144), 70), (x(196), 104), (x(144), 138)], (20, 20, 20, 255))
    return _drawn(64, 64, draw)


def _gate(marks):
    def draw(d):
        for i in range(marks):
            d.rectangle((40 + i * 440 / marks, 40, 40 + (i + .6) * 440 / marks, 150), (20, 190, 40, 255))
        d.rectangle((0, 200, 512, 224), (20, 190, 40, 255))
    return _drawn(128, 64, draw)


def _puff():
    """smoke of tyres: the disc's own is an empty picture"""
    rng, p = np.random.default_rng(5), _dot(64, 1.2).astype(float)
    n = np.asarray(Image.fromarray(rng.integers(90, 256, (8, 8)).astype(np.uint8)).resize((64, 64), Image.BICUBIC)) / 255.
    p[..., 3] *= n
    return p.clip(0, 255).astype(np.uint8)


def _fire(px):
    """the ball of fire, cut to its size and soft at the edge, to be added to what is behind it"""
    y, x = np.nonzero(px[..., 3] > 40)
    if len(y):
        px = px[y.min():y.max() + 1, x.min():x.max() + 1]
    px = np.asarray(Image.fromarray(np.ascontiguousarray(px, np.uint8), "RGBA").resize((64, 64), Image.BILINEAR)).astype(float)
    y, x = np.mgrid[-1:1:64j, -1:1:64j]
    px[..., 3] *= np.clip(1.9 * (1 - np.hypot(x, y)), 0, 1)
    return px.clip(0, 255).astype(np.uint8)


def _black(px):
    """the disc's black smoke is very thin; as dense as ours"""
    px = px.astype(float)
    px[..., 3] *= 215 / max(px[..., 3].max(), 1)
    return px.clip(0, 255).astype(np.uint8)


def _grain():
    rng = np.random.default_rng(9)
    p = np.zeros((64, 64, 4), np.uint8)
    p[..., 3] = (np.clip(1 - np.abs(np.linspace(-1.1, 1.1, 64)), 0, 1)[:, None] * rng.integers(150, 256, (64, 1)))
    return p


def own():
    arrow = _drawn(128, 128, lambda d: d.line([(60, 40), (200, 40), (440, 256), (200, 472), (60, 472), (190, 340), (60, 340), (60, 172), (190, 172), (60, 40)], (40, 255, 40, 255), 30, "curve"))
    shard = _drawn(32, 32, lambda d: d.polygon([(20, 30), (100, 14), (116, 80), (50, 116)], (215, 235, 240, 220)))
    metal = _drawn(64, 64, lambda d: d.polygon([(30, 60), (190, 20), (236, 150), (130, 180), (60, 230)], (150, 152, 158, 255)))
    return {"spark": _dot(32, 1.6, (255, 214, 130)), "puff": _puff(), "shadow": np.where(np.arange(4) < 3, 0, _dot(64, .55)), "fxcorona": _dot(128, 3), "fxcarcor": _dot(64, 3), "fxglass": shard, "fxdust": _dot(64, 1.5, (170, 150, 120)),
            "fxfflash": _dot(64, 1.2, (255, 190, 90)), "fxskid": _grain(), "fxbodywk": metal, "fxblksmk": (_puff() * np.array([.16, .16, .17, 1])).astype(np.uint8), "d_arrws1": arrow, "turnind": _drawn(64, 128, lambda d: d.polygon([(4, 8), (120, 8), (250, 256), (120, 504), (4, 504), (130, 256)], (255, 255, 255, 255))), "sign01_8": _sign(-1), "sign02_8": _sign(1),
            "check": _gate(3), "start": _gate(1), "finish": _gate(2)}


ALWAYS = "spark", "puff", "shadow", "fxskid"           # ours even with a disc


def _skid(px):
    """the picture of a skid as a dark trace that is densest where it was brightest"""
    a = px[..., :3].max(2).astype(float) * (np.clip(1.15 - np.abs(np.linspace(-1.1, 1.1, len(px))), 0, 1)[:, None])
    return np.dstack([np.zeros(px.shape[:2] + (3,)), a.clip(0, 255)]).astype(np.uint8)


def front(read=None, say=None):
    """read: name of a file on the disc -> its bytes or None"""
    have = own()
    mine = dict(have)
    for name in ("misc/texture.dic", "frontend/frontend.dic") if read else ():
        have.update(pictures.dictionary(read(name) or b"", say))
    have.update({k: mine[k] for k in ALWAYS})
    have["fire"], have["fxblksmk"] = _fire(have["fxfflash"]), _black(have["fxblksmk"])
    letters, pages = [], []
    for name in FONTS if read else ():
        table, px = pictures.font(read(f"fonts/{name}.fnt") or b"")
        letters.append(table if px is not None else [])
        pages.append(px)
    letters += [[]] * (len(FONTS) - len(letters))
    pages += [None] * (len(FONTS) - len(pages))
    table, data = b"", bytearray()
    for px, tiles, side, kind in [(have.get(n), t, s, k) for n, t, s, k in PLAN] + [(p, 1, 256, T) for p in pages]:
        if px is None:
            table += struct.pack("<IHBBHH", 0, 0, 0, 0, 0, 0)
            continue
        h, w = px.shape[:2]
        table += struct.pack("<IHBBHH", len(data), side, tiles, kind, w, h)
        for i in range(tiles):
            data += encode(px[:, w * i // tiles:w * (i + 1) // tiles].copy(), kind, side)
            data += bytes(-len(data) % 32)
    rows = b"".join(struct.pack("<7f", *(c or (0, 0, 0, 0)), wide, a, b) for t in letters for c, wide, a, b in (t or [(None, 0, 0, 0)] * LETTERS))
    at = 32 + len(table)
    at += -at % 32
    start = at + len(rows)
    start += -start % 32
    head = b"BDP1" + struct.pack("<6I", start + len(data), len(PLAN), len(FONTS), 32, at, start)
    return ((head.ljust(32, b"\0") + table).ljust(at, b"\0") + rows).ljust(start, b"\0") + bytes(data)
