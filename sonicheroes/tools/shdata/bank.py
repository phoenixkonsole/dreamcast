"""Models as the Dreamcast takes them. (c) 2026 Pascal Papara, GPL v3.

name.SHM, little end first: SHM2, u32 pictures, meshes, blocks, batches, corners, indices, bytes of pictures, moves, bones, extras, shapes, 4 x 0; then
  pictures  u32 place, u16 width, height, flags, 0        VQ with smaller copies; flags 1: holes (1555), 4: soft (4444)
  meshes    char name[24], f32 x y z radius, u32 first block, blocks, part of the level (0: none), first bone, u16 bones, shapes,
            u32 first extra (0xffffffff: none), u32 first of the shapes, u32 0
  moves     u32 kind (1: the picture slides, 2: one picture after the other), u32 steps, f32 length in 60ths of a second, then 26 x 4 bytes:
            1: steps x f32 time u v; 2: steps x u16 picture, u16 time it comes
  blocks    f32 x y z radius scale, u32 first corner, u32 first batch, u16 corners, batches
  batches   u16 picture (0xffff: none), u8 kind (0 solid, 1 holes, 2 see-through, 3 adds light, 4 takes light away), u8 0, u32 first index, u16 indices, u16 move + 1 (0: none),
            u16 picture that it mirrors (0xffff: none), u16 how much (256: all): added on top, where the normal looks to right and up, seen from the eye
  bones     s32 bone above (-1: none), u32 number, f32 x 12: from the model at rest to the bone, 3 rows of directions and a place
  extras    one for each corner of a mesh that has them: s8 normal x y z, u8 how much light it takes (0: none, the colour is all), u8 bones[4], u8 how much[4]
  shapes    for each shape, for each corner of the mesh: s16 how far x y z, as the corners; then 0 to a multiple of 4
  corners   s16 x y z (times scale, plus the middle of the block), u16 colour (565; kinds 2 and 3: 4444), s16 u v (1024: once the picture)
  indices   u16 rows of triangles, the last of each with 0x8000; then from a multiple of 32 on the pictures
With an extra, light is added to the colour: colour + how much x (all around + the sun x how far the normal looks at it)."""
import struct

import numpy as np
from PIL import Image
from rk import tex
from rk.mesh import strips

SOLID, HOLES, CLEAR, LIGHT, DARK = range(5)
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


class Part:
    """extra: 12 bytes for each corner; shapes: how far each corner goes; move: see slide() and turns(); shine: (picture, how much)"""
    def __init__(self, pos, uv, colour, tris, pic, kind, extra=None, shapes=(), move=None, shine=None):
        self.pos, self.uv, self.colour, self.tris, self.pic, self.kind, self.extra, self.shapes = pos, uv, colour, tris, pic, kind, extra, shapes
        self.move, self.shine = move, shine


def slide(length, keys):
    """keys: (time, u, v), at most 4"""
    if len(keys) > 4:
        raise ValueError("a picture slides in too many steps")
    return 1, float(length), tuple(tuple(map(float, k)) for k in keys)


def turns(length, steps):
    """steps: (name of the picture, time it comes)"""
    if len(steps) > 26:
        raise ValueError("too many pictures in a row")
    return 2, float(length), tuple(steps)


class Bank:
    """add( name, parts ) for each model, then write()"""
    def __init__(self, pictures, limit=256, wide=WIDE):
        self.have, self.limit, self.wide = pictures, limit, wide
        self.use, self.meshes, self.blocks, self.batches, self.corners, self.index, self.nv, self.ni = {}, [], [], [], [], [], 0, 0
        self.missing, self.moves, self.bones, self.extras, self.shapes, self.names = set(), [], [], [], [], {}
        self.nb, self.ne, self.ns = 0, 0, 0

    def add(self, name, parts, area=0, bones=()):
        """parts: Part, colour 0 to 1 with alpha; bones: (above, number, 4 x 3)"""
        first, groups, extra, shapes, at_extra, at_shape = len(self.blocks), [], None, None, self.ne, self.ns
        for part in parts:
            pos, uv, colour, tris, pic, kind = part.pos, part.uv, part.colour, part.tris, part.pic, part.kind
            if extra not in (None, part.extra is not None) or shapes not in (None, len(part.shapes)):
                raise ValueError("the parts of a model do not fit together")
            extra, shapes = part.extra is not None, len(part.shapes)
            tris = tris[(tris[:, 0] != tris[:, 1]) & (tris[:, 1] != tris[:, 2]) & (tris[:, 0] != tris[:, 2])]
            if pic is not None and pic not in self.have:
                self.missing.add(pic)
                pic = None
            if uv is None:
                pic = None
            if part.shine and part.shine[0] not in self.have:
                self.missing.add(part.shine[0])
                part.shine = None
            if part.shine and len(tris):
                self.use.setdefault(part.shine[0], SOLID)
            if pic is not None and len(tris):
                for n in [q for q, _ in part.move[2] if q in self.have] if part.move and part.move[0] == 2 else [pic]:
                    self.use[n] = max(self.use.get(n, 0), kind)
            groups += [(pos, uv, colour, t, pic, kind, part) for t in split(pos, tris, self.wide)] if len(tris) else []
        cell_of = lambda g: tuple(np.floor(g[0][g[3]].reshape(-1, 3).mean(0) / self.wide)) if self.wide < 1e8 else 0  # noqa: E731
        groups.sort(key=cell_of)
        pile, room, cell = [], 0, None
        for g in groups:
            where, n = cell_of(g), len(np.unique(g[3]))
            if pile and (where != cell or room + n > MOST):
                self._block(pile)
                pile, room = [], 0
            pile.append(g)
            cell, room = where, room + n
        if pile:
            self._block(pile)
        at = np.concatenate([g[0][g[3]].reshape(-1, 3) for g in groups]) if groups else np.zeros((1, 3))
        mid = (at.min(0) + at.max(0)) / 2
        if shapes and len(self.blocks) - first > 1:
            raise ValueError("a model that changes its shape is too large")
        self.names[name] = len(self.meshes)
        self.meshes.append(struct.pack("<24s4f4I2H3I", name.encode("ascii", "replace")[:23], *mid, float(np.linalg.norm(at - mid, axis=1).max()), first,
                                       len(self.blocks) - first, area, self.nb, len(bones), shapes or 0, at_extra if extra else 0xffffffff, at_shape, 0))
        self.bones += [struct.pack("<iI12f", up, number, *np.asarray(m)[:, :3].ravel()) for up, number, m in bones]
        self.nb += len(bones)

    def _move(self, move):
        if move is None:
            return 0
        if move not in self.moves:
            self.moves.append(move)
        return self.moves.index(move) + 1

    def _block(self, pile):
        at = np.concatenate([g[0][g[3]].reshape(-1, 3) for g in pile])
        low, high = at.min(0), at.max(0)
        far = max((float(np.abs(x).max()) for g in pile for x in g[6].shapes), default=0)
        mid, scale = (low + high) / 2, max(float((high - low).max()) / 2 / 32000, far / 32000, 1e-6)
        start, batches, count, far = self.nv, len(self.batches), 0, []
        for pos, uv, colour, tris, pic, kind, part in sorted(pile, key=lambda g: (g[5], g[4] or "")):
            used, t = np.unique(tris, return_inverse=True)
            t = t.reshape(-1, 3)
            v = np.zeros(len(used), [("p", "<i2", 3), ("c", "<u2"), ("uv", "<i2", 2), ("e", "u1", 12)] + ([("s", "<i2", 3 * len(part.shapes))] if part.shapes else []))
            v["p"] = np.rint((pos[used] - mid) / scale)
            c = colour[used]
            v["c"] = pack4444(c[:, :3], c[:, 3]) if kind >= CLEAR else pack565(c[:, :3])
            if pic is not None:
                u = uv[used].astype(np.float64)
                u -= np.round((u.min(0) + u.max(0)) / 2)
                v["uv"] = np.clip(np.rint(u * 1024), -32768, 32767)
            if part.extra is not None:
                v["e"] = part.extra[used]
            if part.shapes:
                v["s"] = np.clip(np.rint(np.concatenate([x[used] for x in part.shapes], 1) / scale), -32768, 32767)
            _, first, same = np.unique(v.view(f"V{v.itemsize}"), return_index=True, return_inverse=True)
            v = v[first]
            t = same.reshape(-1)[t]
            t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
            if not len(t):
                continue
            row = np.array(strips(t), int) + count
            self.batches.append((pic, kind, self.ni, len(row), self._move(part.move), part.shine))
            c = np.zeros(len(v), [("p", "<i2", 3), ("c", "<u2"), ("uv", "<i2", 2)])
            c["p"], c["c"], c["uv"] = v["p"], v["c"], v["uv"]
            self.corners.append(c.tobytes())
            if part.extra is not None:
                self.extras.append(v["e"].tobytes())
                self.ne += len(v)
            if part.shapes:
                far.append(v["s"].reshape(len(v), -1, 3))
            self.index.append(row.astype("<u2").tobytes())
            self.ni, self.nv, count = self.ni + len(row), self.nv + len(v), count + len(v)
        if far:
            far = np.concatenate(far).transpose(1, 0, 2)
            self.shapes.append(far.astype("<i2").tobytes())
            self.ns += far.shape[0] * far.shape[1]
        self.blocks.append(struct.pack("<5f2I2H", *mid, float(np.linalg.norm(at - mid, axis=1).max()), scale, start, batches, count, len(self.batches) - batches))

    def write(self, run=map):
        names, heads, body = sorted(self.use), [], []
        size = 0
        for data, w, h, flags in run(encode, [self.have[n].pixels for n in names], [self.limit] * len(names), [self.use[n] for n in names]):
            heads.append(struct.pack("<I4H", size, w, h, flags, 0))
            body.append(data + bytes(-len(data) % 32))
            size += len(body[-1])
        number = {n: i for i, n in enumerate(names)}
        batches = [struct.pack("<HBBI4H", number.get(p, 0xffff), k, 0, a, n, m, number[s[0]] if s else 0xffff, round(s[1] * 256) if s else 0) for p, k, a, n, m, s in self.batches]
        moves = []
        for kind, length, steps in self.moves:
            steps = [(number[n], int(t)) for n, t in steps if n in number] if kind == 2 else steps
            body_ = b"".join(struct.pack("<2H" if kind == 2 else "<3f", *k) for k in steps)
            moves.append(struct.pack("<2If", kind, len(steps), length) + body_ + bytes(104 - len(body_)))
        out = b"SHM2" + struct.pack("<15I", len(heads), len(self.meshes), len(self.blocks), len(batches), self.nv, self.ni, size, len(moves), self.nb, self.ne, self.ns, 0, 0, 0, 0)
        out += b"".join(heads + self.meshes + moves + self.blocks + batches + self.bones + self.extras + self.shapes)
        out += bytes(-len(out) % 4) + b"".join(self.corners + self.index)
        return out + bytes(-len(out) % 32) + b"".join(body)
