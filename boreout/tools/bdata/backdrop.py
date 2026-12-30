"""What stands around a track of the player's disc (.pss): the sky, far houses, hills and water, and the colour of the haze.

A memory image for a fixed address. Its models are like the ones of cars.py, but with places as floats in metres of the world and with
colours; the sky is a small dome around the eye.
"""
import struct
from dataclasses import dataclass

import numpy as np

from . import cars, gx

BASE, HAZE, ATOMIC = 0x80DA0000, 0x58, 0x01000501
SKY = 400.0             # metres of the dome's radius in our files
LEFT_OUT = "beam", "envmap", "sun"
ENV = "envmap", "envmap2"


@dataclass
class Piece:
    sky: bool
    texture: str
    pos: np.ndarray         # t x 3 x 3, metres
    uv: np.ndarray
    rgb: np.ndarray


def _model(im, a):
    """-> [(texture, t x 3 corners)], places, uv, colours"""
    g = im.p(a + 0x18)
    mats, nmat, head, res, n = im.p(g + 0x20), im.u(g + 0x24), im.p(g + 0x60), im.p(g + 0x64), im.u(g + 0x14)
    get = lambda o, w, kind: np.frombuffer(im.b, kind, n * w, im.p(res + o)).reshape(n, w)
    order = [im.p(mats + 4 * i) for i in range(nmat)]
    wide = 1 if im.b[res + 0x1B] == 2 else 2
    out = []
    for i in range(struct.unpack_from(">H", im.b, head + 4)[0]):
        size, at, mat = im.u(res + 0x5C + 8 * i), im.p(res + 0x60 + 8 * i), im.p(head + 0x18 + 12 * i)
        if mat not in order or not im.p(mat):               # without a picture: glitter on the water
            continue
        t = [gx.triangles(k, x)[:, :, 0] for k, x in gx.draws(im.b[at:at + size], (wide,) * 4)]
        if t:
            out.append((im.p(mat), np.concatenate(t)))
    return [(m, t[:, ::-1]) for m, t in out], get(0x30, 3, ">f4").astype(np.float32) * np.array([-1, 1, 1], np.float32), get(0x3C, 2, ">f4").astype(np.float32), get(0x38, 4, np.uint8)[:, :3]


def load(data):
    """-> colour of the haze (r, g, b), pieces, name -> picture. envmap and envmap2 of these are what cars mirror: outside, and below a roof"""
    im = cars.Image.__new__(cars.Image)
    im.b, im.base = data, BASE
    pieces, pics, seen = [], {}, set()
    for i in np.nonzero(np.frombuffer(data[:len(data) // 4 * 4], ">u4") == ATOMIC)[0]:
        try:
            parts, pos, uv, rgb = _model(im, int(i) * 4)
        except (TypeError, ValueError, struct.error, IndexError):
            continue
        if pos.tobytes() in seen or not np.isfinite(pos).all() or not np.isfinite(uv).all():
            continue                                        # water lies there twice
        seen.add(pos.tobytes())
        for tex, t in parts:
            name, px = im.texture(tex)
            if any(w in name for w in LEFT_OUT) or not len(t) or t.max() >= len(pos):
                continue
            sky = name.startswith("sky") and np.abs(pos).max() < 50
            p = pos * (SKY / np.linalg.norm(pos, axis=1).max()) if sky else pos
            pics["~" + name] = px                           # may be called as one of the road's
            pieces.append(Piece(sky, "~" + name, p[t], uv[t], rgb[t]))
    for name in ENV:
        at = data.find(name.encode() + b"\0")
        if at >= 16:
            pics[name] = im.texture(at - 16)[1]
    haze, far = np.frombuffer(data, np.uint8, 3, HAZE).astype(float), [p for p in pieces if not p.sky]
    if far:                                                 # we see less far than the original: between the haze and what stands in it
        shade = np.mean([p.rgb.reshape(-1, 3).mean(0) * 2 * pics[p.texture][..., :3].reshape(-1, 3).mean(0) / 255 for p in far], 0)
        haze = (haze + shade) / 2
    return tuple(int(v) for v in np.clip(haze, 0, 255)), pieces, pics
