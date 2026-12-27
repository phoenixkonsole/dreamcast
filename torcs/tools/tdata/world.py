"""Packs a track of TORCS for the console: DCT1, see sys/data.h. (c) 2026 Pascal Papara, GPL v3."""
from __future__ import annotations

import os
import struct
import xml.etree.ElementTree as ET

import numpy as np
from PIL import Image

from . import ac3d
from .simple import CORNER, simplify
from .tex import encode, strips

CELL = 60.0                             # metres; the console looks at these squares as a whole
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


def sample(g, uv):
    """brightness of the grey shadow picture at these places, 0..1"""
    h, w = g.shape
    u, v = uv[..., 0] % 1 * w - .5, uv[..., 1] % 1 * h - .5
    x, y = np.floor(u).astype(int), np.floor(v).astype(int)
    a, b = u - x, v - y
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


def settle(ids, uv):
    """the picture repeats: what hangs together moves by whole pictures to where the numbers are small. ids: n, 3 places"""
    root = list(range(int(ids.max()) + 1)) if len(ids) else []

    def top(a):
        while root[a] != a:
            root[a] = root[root[a]]
            a = root[a]
        return a
    for a, b, c in ids.tolist():
        root[top(b)] = top(a)
        root[top(c)] = top(a)
    part = np.array([top(a) for a in ids[:, 0].tolist()])
    out = uv.copy()
    for p in np.unique(part):
        k = part == p
        w = uv[k]
        lo, hi = w.reshape(-1, 2).min(0), w.reshape(-1, 2).max(0)
        if (hi - lo).max() < 60:
            out[k] = w - np.floor((lo + hi) / 2)
        else:                                               # too long: each triangle by itself
            out[k] = w - np.floor(w.mean(1, keepdims=True))
    return out


# how far a form may be from the original: metres, light, pictures
NEAR, FAR = (.03, .03, .01), (.35, .14, .12)


def form(c, tex, limits):
    m, l, u = limits
    return simplify(c, tex, 0, lock=True, worst=m, wcol=(m / l) ** 2, wuv=(m / u) ** 2, step=6)[:2]


def pack(model, finder: Finder, xml_text, background, name, budget=2_600_000):
    parts = ac3d.load(model)
    amb, dif, sun, sky, kind = light_of(xml_text)
    pos, uv, col, tex, size = [], [], [], [], []
    names, missing, grey = {}, set(), {}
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
            if p.shade not in grey:
                grey[p.shade] = s[..., :3].mean(-1) / 255
            c = c * sample(grey[p.shade], p.uv2)[..., None]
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
    total = [0, 0, 0]
    for c in cells:
        m = np.flatnonzero(code == c)
        full = np.zeros((len(m), 3), CORNER)
        full["p"], full["uv"], full["c"] = pos[m], uv[m], col[m]
        # kinds of detail: 0 small, 1 middle, 2 large and always, 3 large and near, 4 the same from far away
        big = np.digitize(size[m], (6, 25))
        forms = [(d, full[big == d], tex[m][big == d]) for d in (1, 0)]
        near = form(full[big == 2], tex[m][big == 2], NEAR)
        far = form(*near, FAR)
        forms = [(3, *near), *forms, (4, *far)] if len(far[0]) < .85 * len(near[0]) else [(2, *near), *forms]
        total[0] += (big == 2).sum()
        total[1] += len(near[0])
        total[2] += len(far[0])
        p = np.concatenate([f[1]["p"].reshape(-1, 3) for f in forms]).astype(float)
        # one grid for all squares, or the sky shines through the seams between them
        scale = 1 / 256
        while (p.max(0) - p.min(0)).max() / 2 > 32700 * scale - 1:
            scale *= 2
        centre = np.rint((p.max(0) + p.min(0)) / 2 / scale) * scale
        first, cv = nb, 0
        for d, f, t in forms:
            for x in np.unique(t):
                g = f[t == x]
                rec = np.zeros(g.shape, [("p", "<i2", 3), ("c", "<u2"), ("uv", "<i2", 2)])
                rec["p"], rec["c"] = np.rint((g["p"] - centre) / scale), rgb565(g["c"])
                ids = np.unique(np.concatenate((rec["p"], np.rint(g["uv"] % 1 * 512) % 512), -1).reshape(-1, 5), axis=0, return_inverse=True)[1].reshape(-1, 3)
                rec["uv"] = np.rint(settle(ids, g["uv"].astype(float)) * 1024).clip(-32767, 32767)
                v, inv = np.unique(rec.reshape(-1), return_inverse=True)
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
        heads += struct.pack("<5fIHH", *centre, float(np.linalg.norm(p - centre, axis=1).max()), scale, first, nb - first, 0)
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
    print(f"{name}: {len(pos)} triangles, large {total}, {nv} corners, {ni} in strips, {len(cells)} squares, {nb} batches, {len(done)} pictures up to {limit}: "
          f"{len(blob) // 1024} KB, all {at // 1024} KB, missing {sorted(missing)}")
    return head.ljust(128, b"\0") + b"".join(parts)
