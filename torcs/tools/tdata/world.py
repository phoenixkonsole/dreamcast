"""Packs a track of TORCS for the console: DCT1, see sys/data.h. (c) 2026 Pascal Papara, GPL v3."""
from __future__ import annotations

import os
import struct
import xml.etree.ElementTree as ET

import numpy as np
from PIL import Image

from . import ac3d
from .tex import encode, strips

CELL = 90.0                             # metres; the console looks at these squares as a whole
HOLES = ("tree", "trans-", "arbor")     # as in grtexture.cpp: these pictures have holes


def read_picture(path):
    try:
        return np.asarray(Image.open(path).convert("RGBA"))
    except (OSError, ValueError):
        pass
    with open(path, "rb") as f:         # SGI with two channels, grey and alpha, which PIL does not know
        b = f.read()
    magic, packed, size, _, w, h, z = struct.unpack_from(">HBBHHHH", b)
    if magic != 474 or size != 1 or z > 2:
        raise ValueError(f"{path}: unknown picture")
    if packed:
        at = np.frombuffer(b, ">u4", h * z, 512)
        px = np.zeros((z, h, w), np.uint8)
        for k, a in enumerate(at.tolist()):
            x = 0
            while b[a] & 127:
                n, a = b[a], a + 1
                m = n & 127
                px[k // h, k % h, x:x + m] = np.frombuffer(b, np.uint8, m, a) if n & 128 else b[a]
                x, a = x + m, a + (m if n & 128 else 1)
    else:
        px = np.frombuffer(b, np.uint8, w * h * z, 512).reshape(z, h, w)
    grey, alpha = px[0, ::-1], px[-1, ::-1] if z > 1 else np.full((h, w), 255, np.uint8)
    return np.stack((grey, grey, grey, alpha), -1)


class Finder:
    """pictures by the name in the model"""
    def __init__(self, folders):
        self.at, self.pics = {}, {}
        for folder in folders:          # the first one wins
            for n in sorted(os.listdir(folder)):
                self.at.setdefault(n.lower(), os.path.join(folder, n))

    def get(self, name) -> np.ndarray | None:
        name = name.lower()
        if name not in self.pics:
            path = self.at.get(name)
            self.pics[name] = read_picture(path) if path else None
        return self.pics[name]


def sample(pic, uv):
    """brightness of the shadow picture at these places, 0..1"""
    h, w = pic.shape[:2]
    u, v = uv[..., 0] % 1 * w - .5, uv[..., 1] % 1 * h - .5
    x, y = np.floor(u).astype(int), np.floor(v).astype(int)
    a, b = u - x, v - y
    g = pic[..., :3].mean(-1) / 255
    at = lambda i, j: g[(y + j) % h, (x + i) % w]  # noqa: E731
    return (at(0, 0) * (1 - a) + at(1, 0) * a) * (1 - b) + (at(0, 1) * (1 - a) + at(1, 1) * a) * b


def rgb565(c):
    c = np.rint(np.clip(c, 0, 1) * (31, 63, 31)).astype(np.uint16)
    return c[..., 0] << 11 | c[..., 1] << 5 | c[..., 2]


def light_of(xml_text):
    """ambient, diffuse, direction of the light; from the track file without its entities"""
    import re
    get = lambda k, d: float((re.search(r'name="%s"\s+(?:unit="[^"]*"\s+)?val="([^"]*)"' % k, xml_text) or [0, d])[1])  # noqa: E731
    amb = np.array([get(f"ambient color {c}", .2) for c in "RGB"])
    dif = np.array([get(f"diffuse color {c}", .8) for c in "RGB"])
    way = np.array([get(f"light position {c}", d) for c, d in zip("xyz", (0, 0, 10))])
    sky = np.array([get(f"background color {c}", .5) for c in "RGB"])
    return amb, dif, way / np.linalg.norm(way), sky, int(get("background type", 0))


def pack(model, finder: Finder, xml_text, background, name, budget=2_600_000):
    parts = ac3d.load(model)
    amb, dif, sun, sky, kind = light_of(xml_text)
    pos, uv, col, tex, size = [], [], [], [], []
    names, missing = {}, set()
    for p in parts:
        if len(p.pos) == 0:
            continue
        pic = finder.get(p.texture) if p.texture else None
        if pic is None:
            missing.add(p.texture)
        key = p.texture.lower() if pic is not None else ""
        rgb, ma, emis = (np.array(c) for c in p.colour)
        up = np.clip(p.norm @ sun, 0, 1)[..., None]
        c = emis + ma * amb + rgb * dif * up
        if p.shade and (s := finder.get(p.shade)) is not None:
            c = c * sample(s, p.uv2)[..., None]
        pos.append(p.pos)
        col.append(np.clip(c, 0, 1))
        uv.append(p.uv)
        tex.append(np.full(len(p.pos), names.setdefault(key, len(names))))
        # an object is as large as the part of the model it belongs to
        a = p.pos.reshape(-1, 3)
        size.append(np.full(len(p.pos), np.linalg.norm(a.max(0) - a.min(0))))
    pos, uv, col, tex, size = (np.concatenate(x) for x in (pos, uv, col, tex, size))
    # pictures
    pics = []
    for n in names:
        rgba = finder.get(n) if n else np.full((8, 8, 4), 255, np.uint8)
        if not any(h in n for h in HOLES):
            rgba = rgba.copy()
            rgba[..., 3] = 255
        pics.append(rgba)
    if background is not None:
        pics.append(background)
    limit = 256
    while True:
        done = [encode(p, limit) for p in pics]
        if sum(len(d[0]) for d in done) <= budget:
            break
        limit //= 2
    # squares
    mid = pos.mean(1)
    lo = pos.reshape(-1, 3).min(0)
    cell = np.floor((mid[:, :2] - lo[:2]) / CELL).astype(int)
    code = cell[:, 0] * 10000 + cell[:, 1]
    heads, verts, batches, index, nv, nb, ni, most = b"", [], [], [], 0, 0, 0, 0
    cells = np.unique(code)
    for c in cells:
        m = np.flatnonzero(code == c)
        p = pos[m].reshape(-1, 3)
        centre = (p.max(0) + p.min(0)) / 2
        rel = p - centre
        scale = max(np.abs(rel).max() / 32000, 1 / 256)
        t = np.repeat(tex[m], 3)
        # the picture repeats: each triangle can move by whole pictures so that the numbers stay small
        w = uv[m] - np.floor(uv[m].mean(1, keepdims=True))
        rec = np.zeros(len(p), [("p", "<i2", 3), ("c", "<u2"), ("uv", "<i2", 2)])
        rec["p"], rec["c"] = np.rint(rel / scale), rgb565(col[m].reshape(-1, 3))
        rec["uv"] = np.rint(w.reshape(-1, 2) * 1024).clip(-32767, 32767)
        # kinds of detail: what is small ends sooner
        s = np.repeat(np.digitize(size[m], (6, 25)), 3)          # 0 small, 1 middle, 2 large
        first, cv = nb, 0
        for d in (2, 1, 0):
            for x in np.unique(t[s == d]):
                k = np.flatnonzero((s == d) & (t == x))
                v, inv = np.unique(rec[k], return_inverse=True)
                # the corners of a batch follow each other, so only those of what is drawn are turned
                row = np.array(strips(inv.reshape(-1, 3)), "<u2")
                if not len(row):
                    continue
                batches.append(struct.pack("<HHIIHH", x, d, nv + cv, ni, len(v), len(row)))
                verts.append(v.tobytes())
                index.append(row.tobytes())
                cv += len(v)
                ni += len(row)
                nb += 1
                most = max(most, len(v))
        heads += struct.pack("<5fIHH", *centre, float(np.linalg.norm(rel, axis=1).max()), scale, first, nb - first, 0)
        nv += cv
    table, blob = b"", b""
    for k, (data, side, alpha) in enumerate(done):
        table += struct.pack("<IHH", len(blob), side, int(alpha))
        blob += data + bytes(-len(data) % 32)
    parts = [heads, b"".join(batches), b"".join(verts), b"".join(index), table, blob]
    parts = [x + bytes(-len(x) % 32) for x in parts]
    at, off = 128, []
    for x in parts:
        off.append(at)
        at += len(x)
    if background is not None:          # the haze is as the picture just above the horizon
        n = background.shape[0]
        row = {4: .5, 0: 2 / 3, 2: 5 / 6}[kind] * n
        sky = background[int(row - n * .06):int(row), :, :3].reshape(-1, 3).mean(0) / 255
    head = b"DCT1" + struct.pack("<8I", at, len(cells), nb, nv, ni, len(done), most, len(parts[5])) + struct.pack("<6I", *off)
    head += struct.pack("<2i3f3f", len(done) - 1 if background is not None else -1, kind, *sky, *sun) + name.encode()[:27].ljust(28, b"\0")
    print(f"{name}: {len(pos)} triangles, {nv} corners, {ni} in strips, {len(cells)} squares, {nb} batches, {len(done)} pictures up to {limit}: "
          f"{len(blob) // 1024} KB, all {at // 1024} KB, missing {sorted(missing)}")
    return head.ljust(128, b"\0") + b"".join(parts)
