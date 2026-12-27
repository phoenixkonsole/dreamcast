"""Shapes with pictures for the demo mode: MODELS and PICTURES. (c) 2026 Pascal Papara. GPL v3.

pictures: "DTX1", u32 n, n * (u16 side, u8 alpha, u8 smaller ones, u32 place, 3 u8 mean colour, u8), then the lists of small.vq
models: "DMD1", u32 n, n * u32 place; each
  f32 scale, 3 f32 middle, 3 f32 half the size, f32 radius, u16 corners, groups, groups farther away, strips, groups far away, u16
  corners * (3 s16 place, 2 s16 picture in 256ths, 3 s8 normal, u8, 2 of nothing)
  groups * (u16 picture or 65535, u16 how: 1 leaves, 2 from both sides, 4 nothing to bump into, 8 not to be seen, u32 colour, u16 first, u16 many)
  strips * u16: number of a corner, the highest bit at the last one of a strip
"""
from __future__ import annotations

import heapq
import io
import struct
import xml.etree.ElementTree as ET
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image

from . import bank, cgf, small
from .cgf import FormatError

GROUP = struct.Struct("<2HI2H")
HEAD = struct.Struct("<8f6H")
VERTEX = np.dtype([("p", "<i2", 3), ("uv", "<i2", 2), ("n", "i1", 3), ("a", "u1"), ("x", "<i2")])
LEAVES, BOTH, SOFT, UNSEEN = 1, 2, 4, 8


def materials(files, name, path):
    """[(file of the picture or None, colour, leaves, hidden)]"""
    folder = path.rsplit("/", 1)[0] + "/" if "/" in path else ""
    name = name.replace("\\", "/").lower()
    root = None
    for n in (name, folder + name.rsplit("/", 1)[-1], path.rsplit(".", 1)[0]):
        raw = files.read(n + ("" if n.endswith(".mtl") else ".mtl")) if n else None
        if raw:
            try:
                root = ET.fromstring(raw)
                break
            except ET.ParseError:
                pass
    if root is None:
        return []
    subs, out = root.find("SubMaterials"), []
    for m in [root] if subs is None else list(subs):
        shader = m.get("Shader", "").lower()
        picture = next((t.get("File", "").replace("\\", "/").lower() for t in m.iter("Texture") if t.get("Map") == "Diffuse"), None)
        try:
            leaves = float(m.get("AlphaTest", 0)) > .05
            glass = float(m.get("Opacity", 1)) < .3
        except ValueError:
            leaves = glass = False
        def also(what):
            return next((t.get("File", "").replace("\\", "/").lower() for t in m.iter("Texture") if t.get("Map") == what), None)
        # surface last
        out.append((picture, cgf._floats(m.get("Diffuse"), (.7, .7, .7)), leaves, shader == "nodraw" or glass or "decal" in shader, also("Bumpmap"), also("Specular"), (m.get("SurfaceType") or "").lower()))
    return out


def picture(files, name):
    base = (name or "").rsplit(".", 1)[0]
    for end in (".dds", ".tif", ".jpg", ".tga"):
        raw = files.read(base + end) if base else None
        if raw:
            try:
                im = Image.open(io.BytesIO(raw))
                return None if im.width * im.height > 1 << 24 else im.convert("RGBA")
            except (OSError, ValueError, NotImplementedError, struct.error):
                return None
    return None


class Pictures:
    """gives every picture a number; the same file with leaves and without counts twice. todo: [picture, leaves, least side, by how much brighter,
    normals, gloss, weight]; what weighs most becomes largest, until the room is used up"""
    def __init__(self, files):
        self.files, self.number, self.todo, self.bumps = files, {}, [], {}

    def add(self, name, leaves=False, side=32, bump=None, gloss=None):
        key = name, bool(leaves)
        if key not in self.number:
            im = picture(self.files, name)
            if im is None:
                self.number[key] = None
                return None
            self.number[key] = len(self.todo)
            self.todo.append([im, bool(leaves), side, 0, bump and picture(self.files, bump), gloss and picture(self.files, gloss), 0.])
        k = self.number[key]
        if k is not None:
            self.todo[k][2] = max(self.todo[k][2], side)
        return k

    def lift(self, name, by):
        for leaves in (False, True):
            k = self.number.get((name, leaves))
            if k is not None:
                self.todo[k][3] = by

    def drawn(self, im, leaves=True, soft=False):
        """one that was made here; soft: smoke and the like, of which also what is thin is seen"""
        self.todo.append([im, leaves, im.width, -2 if soft else -1, None, None, 0.])
        return len(self.todo) - 1

    def share(self, room):
        """how large each one gets: those that are seen most and largest first"""
        side = [e[2] for e in self.todo]
        most = [max(min(max(e[0].width, e[0].height), 256), s) if e[3] >= 0 else s for e, s in zip(self.todo, side)]
        left = room - sum(small.vq_size(s, True) + 32 for s in side)
        heap = [(-e[6] / s ** 2, k) for k, (e, s) in enumerate(zip(self.todo, side)) if s < most[k]]
        heapq.heapify(heap)
        while heap:
            _, k = heapq.heappop(heap)
            more = small.vq_size(side[k] * 2, True) - small.vq_size(side[k], True)
            if more <= left:
                left -= more
                side[k] *= 2
                if side[k] < most[k]:
                    heapq.heappush(heap, (-self.todo[k][6] / side[k] ** 2, k))
        for e, s in zip(self.todo, side):
            e[2] = s

    def relief(self, k):
        """the bumps of picture k for the chip itself -> number"""
        e = self.todo[k]
        if e[4] is None:
            return None
        if k not in self.bumps:
            self.bumps[k] = len(self.todo)
            self.todo.append([e[4], 2, 256, -1, None, None, 0.])
            e[4] = None                             # so they are not painted on as well
        return self.bumps[k]

    def pack(self, run=map, room=0):
        if room:
            self.share(room)
        out, table, at = [], [], 8 + 12 * len(self.todo)
        for (b, side, alpha, mean) in run(_picture, self.todo):
            at += -at % 32
            table.append(struct.pack("<H2BI4B", side, alpha, 1, at, *mean, 0))
            out.append((at, b))
            at += len(b)
        file = bytearray(at + -at % 32)
        file[:8] = struct.pack("<4sI", b"DTX1", len(table))
        file[8:8 + 12 * len(table)] = b"".join(table)
        for at, b in out:
            file[at:at + len(b)] = b
        return bytes(file)


SUN = np.array([-.42, -.50, .76])                   # as the light falls on a picture that hangs on a wall: from the left above


def lit(a, bump, gloss, how=.85, sun=SUN):
    """a: [y, x, 3 ..] with the light of its normals and what it mirrors put into it, for that costs nothing later"""
    size = a.shape[1], a.shape[0]
    n = np.asarray(bump.convert("RGB").resize(size, Image.LANCZOS)).astype(np.float32)[..., :2] / 127.5 - 1
    z = np.sqrt(np.clip(1 - (n ** 2).sum(-1), .05, 1))
    light = np.clip((n[..., 0] * sun[0] + n[..., 1] * sun[1] + z * sun[2]) / sun[2], .25, 1.9)
    a = a.copy()
    a[..., :3] *= (1 + (light - 1) * how)[..., None]
    if gloss is not None:
        g = np.asarray(gloss.convert("RGB").resize(size, Image.BILINEAR)).astype(np.float32) / 255
        h = SUN + (0, 0, 1)
        h = h / np.linalg.norm(h)
        a[..., :3] += g * (np.clip(n[..., 0] * h[0] + n[..., 1] * h[1] + z * h[2], 0, 1) ** 24)[..., None] * .30
    return np.clip(a, 0, 1)


def _picture(e):
    im, leaves, side, lift, bump, gloss, _ = e
    if leaves == 2:
        n = np.asarray(im.convert("RGB").resize((side, side), Image.LANCZOS)).astype(np.float32)[..., :2] / 127.5 - 1
        n = np.concatenate([n * 1.3, np.sqrt(np.clip(1 - (n ** 2).sum(-1, keepdims=True), .05, 1))], -1)
        return small.vq(n / np.linalg.norm(n, axis=-1, keepdims=True), 2), side, 2, [128, 128, 128]
    if not leaves:
        im = im.convert("RGB")                      # what looks like a hole is how much it shines, and Pillow would make it black there
    side = max(min(side, 1 << max(im.width, im.height).bit_length() - 1), 8)
    big = min(max(im.width, im.height, side), side * 4)
    a = np.asarray(im.resize((big, big), Image.BOX if im.width >= big else Image.BICUBIC)).astype(np.float32) / 255
    if bump is not None:
        a = lit(a, bump, gloss, 1.1 if lift > 0 else .85)
    if leaves:
        w = a[..., 3:]                              # what lies under the holes must not shine through
        mean = (a[..., :3] * w).sum((0, 1)) / max(w.sum(), 1)
        k = big // side
        cover = a[..., 3:].reshape(side, k, side, k, 1).mean((1, 3))
        a = np.concatenate([(a[..., :3] * w).reshape(side, k, side, k, 3).sum((1, 3)) / np.maximum(w.reshape(side, k, side, k, 1).sum((1, 3)), 1e-3), np.clip(cover * 1.15, 0, 1)], -1)
        for _ in range(6):                          # and grows into the holes
            hole = a[..., 3:] < .12
            if not hole.any():
                break
            v = np.where(hole, 0, 1).astype(np.float32)
            n = sum(np.roll(a[..., :3] * v, s, x) for s in (1, -1) for x in (0, 1))
            m = sum(np.roll(v, s, x) for s in (1, -1) for x in (0, 1))
            fill = np.where(m > 0, n / np.maximum(m, 1), mean)
            a[..., :3] = np.where(hole, fill, a[..., :3])
            a[..., 3:] = np.where(hole & (m > 0), np.maximum(a[..., 3:], .121), a[..., 3:])
        a[..., 3] = np.where(a[..., 3] <= .1211, 0, a[..., 3])
    else:
        a = a[..., :3]
        if big > side:                              # small and sharp
            k = big // side
            b = a.reshape(side, k, side, k, 3).mean((1, 3))
            soft = sum(np.roll(b, s, x) for s in (1, -1) for x in (0, 1)) / 4
            a = np.clip(b + (b - soft) * .45, 0, 1)
        mean = a.mean((0, 1))
    if lift > 0:                                    # one's own weapon fills a quarter of the screen, black it would be a hole
        g = a[..., :3].mean(-1, keepdims=True)
        a[..., :3] = np.clip((a[..., :3] * .7 + g * .3) ** .72 * lift, 0, 1)
        mean = a[..., :3].mean((0, 1))
    elif lift == 0 and mean[:3].max() < .2:          # metal lives from what it mirrors, and here is nothing to mirror
        a[..., :3] = a[..., :3] * min(.24 / max(mean[:3].max(), .02), 2.5)
    return small.vq(a, leaves, soft=lift == -2), side, int(leaves), [int(v * 255) for v in np.clip(mean[:3], 0, 1)]


def grass(im):
    """some grass is grey in its picture, for it takes the colour of the land it grows on"""
    a = np.asarray(im.resize((32, 32), Image.BOX)).astype(np.float32) / 255
    m = (a[..., :3] * a[..., 3:]).sum((0, 1)) / max(a[..., 3].sum(), 1e-3)
    return np.array([.60, .62, .36]) if m.max() - m.min() < .10 and m.max() > .42 else np.ones(3)


def budget(radius, triangles):
    return min(triangles, 24 if radius < .2 else 56 if radius < .5 else 140 if radius < 1.2 else 230 if radius < 3 else 340 if radius < 8 else 560)


def body_only(p, tri, gap=.03):
    """a weapon as it lies in its file has its magazine beside it, only the movements put it in: what does not touch the largest part goes"""
    at = np.arange(len(p))
    while True:
        low = at.copy()
        for k in range(3):
            np.minimum.at(low, tri[:, k], at[tri].min(1))
        if (low == at).all():
            break
        at = low
    names = np.unique(at[tri[:, 0]])
    box = {k: (p[tri[at[tri[:, 0]] == k].ravel()].min(0), p[tri[at[tri[:, 0]] == k].ravel()].max(0)) for k in names}
    have = {max(names, key=lambda k: np.prod(box[k][1] - box[k][0]))}
    while True:
        more = {k for k in names if k not in have and any((box[k][0] < box[h][1] + gap).all() and (box[k][1] > box[h][0] - gap).all() for h in have)}
        if not more:
            return np.isin(at[tri[:, 0]], list(have))
        have |= more


def thin(m, most, rng):
    """leaves are cards on their own: some go, the others grow"""
    at = np.arange(len(m.p))
    while True:                                    # what hangs together
        low = np.minimum.reduceat(at[m.tri].min(1)[np.argsort(m.tri.ravel()) // 3], np.r_[0, np.flatnonzero(np.diff(np.sort(m.tri.ravel()))) + 1])
        new = at.copy()
        new[np.unique(m.tri)] = low
        new = new[new]
        if (new == at).all():
            break
        at = new
    part = at[m.tri[:, 0]]
    names, count = np.unique(part, return_counts=True)
    if count.mean() > 40 or len(names) < 4 or len(m.tri) <= most:
        return m
    keep = names[rng.permutation(len(names))[:max(int(len(names) * most / len(m.tri)), 3)]]
    p = m.p.copy()
    grow = min((len(names) / len(keep)) ** .5, 2.2)
    for k in keep:
        i = np.flatnonzero(at == k)
        mid = p[i].mean(0)
        p[i] = mid + (p[i] - mid) * grow
    t = np.isin(part, keep)
    return cgf.Model(p, m.n, m.tri[t], m.mat[t], m.material, tex=m.tex)


def shrink(job):
    """(places, normals, uv, triangles, groups, (most near, most far), seed) -> bytes; groups: for each material (picture, how, colour)"""
    p, n, uv, tri, mat, groups, most, seed, relief = job
    rng = np.random.default_rng(seed)
    lo, hi = p[np.unique(tri)].min(0), p[np.unique(tri)].max(0)
    mid, half = (lo + hi) / 2, (hi - lo) / 2
    radius = float(np.linalg.norm(p[np.unique(tri)] - mid, axis=1).max())
    leaves = np.array([bool(groups[k][1] & LEAVES) for k in mat])
    verts, table, strips, corners = [], [], [], 0
    many, p0, uv0, n0 = [], p, uv, n
    for want in most[:3]:
        tt, mm, extra = [], [], []
        whole = len(tri)
        for part in (False, True):
            t = leaves == part
            if not t.any():
                continue
            share = max(int(want * (t.sum() / whole if want < whole else 1)), 8 if leaves.all() or not leaves.any() or part else 12 if want < 40 else 24 if want < 150 else 70)      # a trunk stays round
            if t.sum() <= share and want >= whole:
                tt.append((tri[t], p, uv, n)), mm.append(mat[t])
                continue
            m = cgf.Model(p, n, tri[t], mat[t], "", tex=uv)
            if part:
                m = thin(m, share, rng)
            if part or most[3]:      # what the player holds is seen from too near for boxes, a car of boxes is no car
                a, b = small.reduce(m.p, m.tex, m.tri, m.mat, share, .5 if most[3] and most[1] == 200 else .02)
                tt.append((a, m.p, uv, n)), mm.append(b)
            else:
                q, nn, u, a, b = small.simple(m.p, m.n, m.tex, m.tri, m.mat, share)
                tt.append((a, q, u, nn)), mm.append(b)
        k = 0
        for (t, q, u, nn), ma in zip(tt, mm):
            for g in np.unique(ma):
                pic, how, colour = groups[g]
                used, local = np.unique(t[ma == g], return_inverse=True)
                shift = np.floor(u[used].min(0)) if len(used) else 0
                span = np.ptp(u[used], axis=0).max() if len(used) else 0
                v = np.zeros(len(used), VERTEX)
                v["p"] = np.rint((q[used] - mid) / max(half.max(), 1e-3) * 32000 / 1.6)
                v["uv"] = np.clip(np.rint((u[used] - shift) * (256 if span < 126 else 126 / span * 256)), -32768, 32767)
                v["n"] = np.rint(np.clip(nn[used], -1, 1) * 127)
                if relief:                          # which way the picture runs over it: that is what bumps are told in
                    e = q[t[ma == g]]
                    d = u[t[ma == g]]
                    e1, e2, d1, d2 = e[:, 1] - e[:, 0], e[:, 2] - e[:, 0], d[:, 1] - d[:, 0], d[:, 2] - d[:, 0]
                    det = d1[:, 0] * d2[:, 1] - d2[:, 0] * d1[:, 1]
                    along = (e1 * d2[:, 1:] - e2 * d1[:, 1:]) * np.sign(det)[:, None]
                    sum_, hand = np.zeros((len(used), 3)), np.zeros(len(used))
                    for c in range(3):
                        np.add.at(sum_, local.reshape(-1, 3)[:, c], along)
                        np.add.at(hand, local.reshape(-1, 3)[:, c], np.sign(det))
                    w = nn[used]
                    sum_ -= w * (sum_ * w).sum(1, keepdims=True)
                    sum_ = np.rint(sum_ / np.maximum(np.linalg.norm(sum_, axis=1, keepdims=True), 1e-9) * 126).astype(int)
                    sum_[:, 0] = (sum_[:, 0] & ~1) | (hand < 0)      # mirrored or not
                    v["a"], v["x"] = sum_[:, 0] & 255, ((sum_[:, 1] & 255) | (sum_[:, 2] & 255) << 8).astype("u2").astype("i2")
                first = len(strips)
                for s in small.strips(local.reshape(-1, 3) + corners):
                    strips += s[:-1] + [s[-1] | 0x8000]
                table.append((pic, how, colour, first, len(strips) - first))
                verts.append(v)
                corners += len(used)
                k += 1
        many.append(k)
    v = np.concatenate(verts)
    if len(v) > 16384 or len(strips) > 65535:
        raise FormatError("too much in one shape")
    b = HEAD.pack(max(half.max(), 1e-3) * 1.6 / 32000, *mid, *half, radius, len(v), many[0], many[1], len(strips), many[2], 0) + v.tobytes()
    b += b"".join(GROUP.pack(65535 if pic is None else pic, how, c, f, m) for pic, how, c, f, m in table) + np.array(strips, "<u2").tobytes()
    return b + bytes(-len(b) % 4)


class Shapes:
    def __init__(self, files, pictures):
        self.files, self.pictures, self.number, self.jobs, self.problems, self.radius, self.used, self.relief, self.feel, self.parts = files, pictures, {}, [], {}, [], [], [], [], []

    def add(self, path, material="", most=None, far=None, lift=0):
        """-> number, None if there is nothing to be seen"""
        key = path, material
        if key in self.number:
            return self.number[key]
        self.number[key] = None
        try:
            raw = self.files.read(path)
            if raw is None:
                raise FormatError("missing")
            if path.endswith(".chr"):
                from . import figure
                s = figure.skin(raw)
                swap = np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]], float)
                keep = body_only(s.p, s.tri)
                m = cgf.Model(s.p @ swap, s.n @ swap, s.tri[keep], s.mat[keep], s.material, tex=s.uv)
            else:
                m = cgf.read(raw)
        except FormatError as e:
            self.problems[path] = str(e)
            return None
        self.number[key] = self.put(m, path, material, most, far, lift)
        return self.number[key]

    def put(self, m, path, material="", most=None, far=None, lift=0, grown=False):
        mats = materials(self.files, material or m.material, path) or materials(self.files, m.material, path)
        tri, mat = m.tri, m.mat
        hidden = np.array([k < len(mats) and mats[k][3] for k in mat], bool)
        wall = "collision_proxy" in (material or m.material or "").lower()      # nobody sees it, but one bumps into it
        if wall:
            hidden[:] = False
        if hidden.all():
            self.problems[path] = "nothing to see"
            return None
        tri, mat = tri[~hidden], mat[~hidden]
        if "objects/vehicles/" in path and most and most <= 1000 and len(tri) > 4000:
            out = small.outer(m.p.astype(float), tri)
            tri, mat = tri[out], mat[out]
        used = np.unique(tri)
        radius = float(np.linalg.norm(m.p[used] - (m.p[used].min(0) + m.p[used].max(0)) / 2, axis=1).max())
        groups = {}
        for k in np.unique(mat):
            pic, colour, leaves = (mats[k][:3] if k < len(mats) else (None, np.array([.6, .6, .6]), False))
            bump, gloss = mats[k][4:6] if k < len(mats) else (None, None)
            n = self.pictures.add(pic, leaves, 256 if lift else 32, bump, gloss) if pic else None
            if pic and lift:
                self.pictures.lift(pic, lift)
            c = np.clip(np.clip(colour, 0, 1) ** (1 / 2.2) * (1.15 if n is not None else 1), 0, 1)
            if grown and leaves and n is not None:
                c = c * grass(self.pictures.todo[n][0])
            if wall:
                n, leaves = None, False
            groups[int(k)] = n, UNSEEN if wall else (LEAVES | SOFT if leaves else 0), int(c[0] * 255) << 16 | int(c[1] * 255) << 8 | int(c[2] * 255)
        near = most or budget(radius, len(tri))
        self.jobs.append((m.p.astype(float), m.n.astype(float), m.tex.astype(float), tri, mat, groups, (near, far or max(near * 2 // 5, 8), max((far or near * 2 // 5) * 2 // 9, 6), (far or 99) <= 8 < near or "objects/vehicles/" in path), len(self.jobs), bool(lift)))
        self.radius.append(radius)
        most_ = max(np.unique(mat), key=lambda k: int((mat == k).sum()))
        self.feel.append(next((v for v in (bank.feel(mats[most_][6]), bank.feel((mats[most_][0] or "").rsplit("/", 1)[-1]), bank.feel(path)) if v is not None), 3) if most_ < len(mats) else 3)
        self.relief.append([(k, self.pictures.relief(k)) for k in sorted({g[0] for g in groups.values() if g[0] is not None})] if lift else [])
        self.used.append({g[0] for g in groups.values() if g[0] is not None})
        return len(self.jobs) - 1

    def weigh(self, model, many):
        """so often it stands there: its pictures deserve room"""
        for k in self.used[model]:
            self.pictures.todo[k][6] += min(self.radius[model], 14) * many ** .5

    def pack(self, run=map):
        parts = self.parts = list(run(shrink, self.jobs))
        at, places = 8 + 4 * len(parts), []
        for b in parts:
            places.append(at)
            at += len(b)
        return struct.pack(f"<4sI{len(parts)}I", b"DMD1", len(parts), *places) + b"".join(parts)


def workers():
    return ProcessPoolExecutor()


# ------------------------------------------------- how a plant looks from far
def portrait(m, mats, pics, side, tints=None):
    """drawn from the side -> picture with alpha, half the width, height"""
    r = float(np.hypot(m.p[:, 0], m.p[:, 2])[np.unique(m.tri)].max())
    top = max(float(m.p[m.tri].reshape(-1, 3)[:, 1].max()), .05)
    big = side * 2
    out, depth = np.zeros((big, big, 4), np.float32), np.full((big, big), -1e9, np.float32)
    sun = np.array([.45, .72, .53])
    q = m.p[m.tri]
    x, y, z = (q[..., 0] / r * .5 + .5) * big, (1 - q[..., 1] / top) * big, q[..., 2]
    for t in range(len(q)):
        k = m.mat[t]
        if k >= len(mats) or mats[k][3]:
            continue
        x0, x1 = max(int(x[t].min()), 0), min(int(x[t].max()) + 2, big)
        y0, y1 = max(int(y[t].min()), 0), min(int(y[t].max()) + 2, big)
        area = (x[t, 1] - x[t, 0]) * (y[t, 2] - y[t, 0]) - (x[t, 2] - x[t, 0]) * (y[t, 1] - y[t, 0])
        if x1 <= x0 or y1 <= y0 or abs(area) < 1e-6:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1) + .5, np.arange(y0, y1) + .5)
        b = ((gx - x[t, 0]) * (y[t, 2] - y[t, 0]) - (gy - y[t, 0]) * (x[t, 2] - x[t, 0])) / area
        c = ((gy - y[t, 0]) * (x[t, 1] - x[t, 0]) - (gx - x[t, 0]) * (y[t, 1] - y[t, 0])) / area
        a = 1 - b - c
        inside = (a >= -.01) & (b >= -.01) & (c >= -.01)
        if not inside.any():
            continue
        d = a * z[t, 0] + b * z[t, 1] + c * z[t, 2]
        colour = np.clip(mats[k][1], 0, 1) ** (1 / 2.2) * 1.1
        pic = pics.get(mats[k][0])
        if pic is not None:
            u = [a * m.tex[m.tri[t, 0], i] + b * m.tex[m.tri[t, 1], i] + c * m.tex[m.tri[t, 2], i] for i in (0, 1)]
            n = len(pic)
            s = pic[(u[1] % 1 * n).astype(int).clip(0, n - 1), (u[0] % 1 * n).astype(int).clip(0, n - 1)]
            if mats[k][2]:
                inside &= s[..., 3] > .35
            colour = s[..., :3] * colour * (tints.get(mats[k][0], 1) if tints else 1)
        w = out[y0:y1, x0:x1]
        near = inside & (d > depth[y0:y1, x0:x1])
        light = .72 + .38 * abs(float(m.n[m.tri[t]].mean(0) @ sun))
        w[near, :3] = np.broadcast_to(colour * light, w.shape[:2] + (3,))[near]
        w[near, 3] = 1
        depth[y0:y1, x0:x1][near] = d[near]
    a = out.reshape(side, 2, side, 2, 4)
    w = a[..., 3:].sum((1, 3))
    c = (a[..., :3] * a[..., 3:]).sum((1, 3)) / np.maximum(w, 1)
    return Image.fromarray((np.clip(np.concatenate([c, w / 4], -1), 0, 1) * 255).astype("u1"), "RGBA"), r, top
