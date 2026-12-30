"""Models as the Dreamcast takes them. (c) 2026 Pascal Papara, GPL v3.

name.SHM, little end first: SHM1, u32 pictures, meshes, blocks, batches, corners, indices, bytes of pictures; then
  pictures  u32 place, u16 width, height, flags, 0        VQ with smaller copies; flags 1: holes (1555), 4: soft (4444)
  meshes    char name[24], f32 x y z radius, u32 first block, u32 blocks, u32 part of the level (0: none), u32 0
  blocks    f32 x y z radius scale, u32 first corner, u32 first batch, u16 corners, batches
  batches   u16 picture (0xffff: none), u8 kind (0 solid, 1 holes, 2 see-through, 3 adds light), u8 0, u32 first index, u16 indices, u16 0
  corners   s16 x y z (times scale, plus the middle of the block), u16 colour (565; kinds 2 and 3: 4444), s16 u v (1024: once the picture)
  indices   u16 rows of triangles, the last of each with 0x8000; then from a multiple of 32 on the pictures"""
import struct

import numpy as np
from PIL import Image
from rk import tex
from rk.mesh import strips

SOLID, HOLES, CLEAR, LIGHT = range(4)
SOFT = 4
WIDE, MOST = 1500, 3000                                 # a block: longest side in units of the level, corners


def _blocks(p):
    return p.reshape(p.shape[0] // 2, 2, p.shape[1] // 2, 2, 4).transpose(0, 2, 3, 1, 4).reshape(-1, 16).astype(np.float32)


def soft(rgba, limit):
    """VQ with smaller copies and 16 steps of transparency"""
    side = 8
    while side < min(limit, max(rgba.shape[:2]) * .75):
        side *= 2
    im, levels = Image.fromarray(rgba), []
    for k in range(side.bit_length()):
        levels.append(np.asarray(im.resize((side >> k,) * 2, Image.BOX)).astype(np.float32))
    levels[-1] = np.repeat(np.repeat(levels[-1], 2, 0), 2, 1)       # the last texel uses a block as well
    blocks = [_blocks(p) for p in levels]
    x = np.concatenate(blocks)
    book = x[np.linspace(0, len(x) - 1, 256).astype(int)]
    for _ in range(6):
        near = tex._nearest(x, book)
        n = np.bincount(near, minlength=256)
        for k in range(16):
            book[:, k] = np.where(n > 0, np.bincount(near, x[:, k], 256) / np.maximum(n, 1), book[:, k])
        empty = np.flatnonzero(n == 0)
        worst = np.argsort(-((x - book[near]) ** 2).sum(1), kind="stable")[:len(empty)]
        book[empty[:len(worst)]] = x[worst]
    near, at, maps = tex._nearest(x, book), 0, []
    for b, p in zip(blocks, levels):
        h, w = p.shape[0] // 2, p.shape[1] // 2
        m = np.zeros(h * w, np.uint8)
        m[tex._twiddle(w, h)] = near[at:at + len(b)].reshape(h, w)
        maps.append(m.tobytes())
        at += len(b)
    c = np.rint(book).clip(0, 255).astype(np.uint16).reshape(256, 4, 4) >> 4
    return (c[..., 3] << 12 | c[..., 0] << 8 | c[..., 1] << 4 | c[..., 2]).astype("<u2").tobytes() + b"".join(reversed(maps)), side, side, SOFT


def encode(rgba, limit, use):
    if use >= CLEAR and (rgba[..., 3] < 250).any():
        return soft(rgba, limit)
    return tex.encode(rgba, limit, holes=use == HOLES)


def kind_of(picture, colour, alpha):
    """how a model's part is to be drawn. alpha: the least of its corners"""
    if colour[3] < 250 or alpha < 250:
        return CLEAR
    if picture is None or not picture.alpha:
        return SOLID
    a = picture.pixels[..., 3]
    between = ((a > 24) & (a < 232)).mean()
    return CLEAR if between > .12 else HOLES if (a < 128).any() else SOLID


def pack565(c):
    c = np.rint(np.clip(c, 0, 1) * (31, 63, 31)).astype(int)
    return c[:, 0] << 11 | c[:, 1] << 5 | c[:, 2]


def pack4444(c, a):
    c = np.rint(np.clip(np.column_stack((a, c)), 0, 1) * 15).astype(int)
    return c[:, 0] << 12 | c[:, 1] << 8 | c[:, 2] << 4 | c[:, 3]


def split(p, tris, wide):
    """parts of at most MOST corners and not too wide, halved along the longest side"""
    if len(tris) <= 20 or (len(np.unique(tris)) <= MOST and np.ptp(p[tris].reshape(-1, 3), 0).max() < wide):
        return [tris]
    mid = p[tris].mean(1)
    order = np.argsort(mid[:, int(np.argmax(np.ptp(mid, 0)))], kind="stable")
    half = len(order) // 2
    return split(p, tris[order[:half]], wide) + split(p, tris[order[half:]], wide)


class Bank:
    """add( name, parts ) for each model, then write()"""
    def __init__(self, pictures, limit=128, wide=WIDE):
        self.have, self.limit, self.wide = pictures, limit, wide
        self.use, self.meshes, self.blocks, self.batches, self.corners, self.index, self.nv, self.ni = {}, [], [], [], [], [], 0, 0
        self.missing = set()

    def add(self, name, parts, area=0):
        """parts: (pos, uv or None, colour 0 to 1 with alpha, tris, name of the picture, kind)"""
        first, groups = len(self.blocks), []
        for pos, uv, colour, tris, pic, kind in parts:
            tris = tris[(tris[:, 0] != tris[:, 1]) & (tris[:, 1] != tris[:, 2]) & (tris[:, 0] != tris[:, 2])]
            if pic is not None and pic not in self.have:
                self.missing.add(pic)
                pic = None
            if uv is None:
                pic = None
            if pic is not None and len(tris):
                self.use[pic] = max(self.use.get(pic, 0), kind)
            groups += [(pos, uv, colour, t, pic, kind) for t in split(pos, tris, self.wide)] if len(tris) else []
        groups.sort(key=lambda g: tuple(np.floor(g[0][g[3]].reshape(-1, 3).mean(0) / self.wide)))
        pile, room, cell = [], 0, None
        for g in groups:
            where, n = tuple(np.floor(g[0][g[3]].reshape(-1, 3).mean(0) / self.wide)), len(np.unique(g[3]))
            if pile and (where != cell or room + n > MOST):
                self._block(pile)
                pile, room = [], 0
            pile.append(g)
            cell, room = where, room + n
        if pile:
            self._block(pile)
        at = np.concatenate([g[0][g[3]].reshape(-1, 3) for g in groups]) if groups else np.zeros((1, 3))
        mid = (at.min(0) + at.max(0)) / 2
        self.meshes.append(struct.pack("<24s4f4I", name.encode("ascii", "replace")[:23], *mid, float(np.linalg.norm(at - mid, axis=1).max()), first, len(self.blocks) - first, area, 0))

    def _block(self, pile):
        at = np.concatenate([g[0][g[3]].reshape(-1, 3) for g in pile])
        low, high = at.min(0), at.max(0)
        mid, scale = (low + high) / 2, max(float((high - low).max()) / 2 / 32000, 1e-6)
        start, batches, count = self.nv, len(self.batches), 0
        for pos, uv, colour, tris, pic, kind in sorted(pile, key=lambda g: (g[5], g[4] or "")):
            used, t = np.unique(tris, return_inverse=True)
            t = t.reshape(-1, 3)
            v = np.zeros(len(used), [("p", "<i2", 3), ("c", "<u2"), ("uv", "<i2", 2)])
            v["p"] = np.rint((pos[used] - mid) / scale)
            c = colour[used]
            v["c"] = pack4444(c[:, :3], c[:, 3]) if kind >= CLEAR else pack565(c[:, :3])
            if pic is not None:
                u = uv[used].astype(np.float64)
                u -= np.round((u.min(0) + u.max(0)) / 2)
                v["uv"] = np.clip(np.rint(u * 1024), -32768, 32767)
            v, same = np.unique(v, return_inverse=True)
            t = same.reshape(-1)[t]
            t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
            if not len(t):
                continue
            row = np.array(strips(t), int) + count
            self.batches.append((pic, kind, self.ni, len(row)))
            self.corners.append(v.tobytes())
            self.index.append(row.astype("<u2").tobytes())
            self.ni, self.nv, count = self.ni + len(row), self.nv + len(v), count + len(v)
        self.blocks.append(struct.pack("<5f2I2H", *mid, float(np.linalg.norm(at - mid, axis=1).max()), scale, start, batches, count, len(self.batches) - batches))

    def write(self, run=map):
        names, heads, body = sorted(self.use), [], []
        size = 0
        for data, w, h, flags in run(encode, [self.have[n].pixels for n in names], [self.limit] * len(names), [self.use[n] for n in names]):
            heads.append(struct.pack("<I4H", size, w, h, flags, 0))
            body.append(data + bytes(-len(data) % 32))
            size += len(body[-1])
        number = {n: i for i, n in enumerate(names)}
        batches = [struct.pack("<HBBIHH", number.get(p, 0xffff), k, 0, a, n, 0) for p, k, a, n in self.batches]
        out = b"SHM1" + struct.pack("<7I", len(heads), len(self.meshes), len(self.blocks), len(batches), self.nv, self.ni, size)
        out += b"".join(heads + self.meshes + self.blocks + batches + self.corners + self.index)
        return out + bytes(-len(out) % 32) + b"".join(body)
