"""Writes the files the console loads: tracks (RLT1) and cars (RLC3). src/data.h describes both.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import struct

import numpy as np
from PIL import Image

from . import drive
from .scene import Car, Mesh, Quads, Track

PROFILE = 9                             # heights across the road
NODE_LIMIT, BLOCK_LIMIT, TEX_LIMIT = 6000, 1024, 1000


# ------------------------------------------------------------- textures
def _morton(n):
    """twiddled number of each texel of a square: y in the lower bit"""
    a, r = np.arange(n), np.zeros(n, int)
    for b in range(11):
        r |= (a >> b & 1) << 2 * b
    return r[:, None] | r[None, :] << 1


def _words(rgba, alpha):
    c = rgba.astype(np.uint16)
    if alpha:
        return (c[..., 3] > 127) * np.uint16(0x8000) | (c[..., 0] >> 3) << 10 | (c[..., 1] >> 3) << 5 | c[..., 2] >> 3
    return (c[..., 0] >> 3) << 11 | (c[..., 1] >> 2) << 5 | c[..., 2] >> 3


def _bleed(px):
    """holes take the colour around them, or it shows at the edges"""
    a = px[:, :, 3] > 127
    if a.any() and not a.all():
        px = px.copy()
        px[~a, :3] = px[a, :3].mean(0)
    return px


def encode(rgba: np.ndarray, limit=128) -> tuple[bytes, int, bool]:
    """VQ with mipmaps, square. Returns the data, the side and whether there are holes"""
    h, w = rgba.shape[:2]
    alpha = bool((rgba[:, :, 3] < 128).mean() > .002)
    side = 8
    while side < min(limit, max(w, h) * .75):
        side *= 2
    im = Image.fromarray(_bleed(rgba) if alpha else rgba)
    levels, s = [], side
    while s:
        px = np.asarray(im.resize((s, s), Image.BOX if s < min(w, h) else Image.BILINEAR)).astype(np.float32)
        levels.append(px)
        s //= 2
    levels[-1] = np.repeat(np.repeat(levels[-1], 2, 0), 2, 1)       # the last texel uses a block as well
    blocks = [p.reshape(p.shape[0] // 2, 2, p.shape[1] // 2, 2, 4).transpose(0, 2, 3, 1, 4).reshape(-1, 16) for p in levels]
    every = np.concatenate(blocks)
    weight = np.tile((1, 1.4, .8, 2.5 if alpha else 0), 4).astype(np.float32)
    x = every * weight
    book = x[np.linspace(0, len(x) - 1, 256).astype(int)][np.argsort(x[np.linspace(0, len(x) - 1, 256).astype(int)].sum(1))]
    for turn in range(5):
        near = _nearest(x, book)
        count = np.bincount(near, minlength=256)
        for k in range(16):
            total = np.bincount(near, x[:, k], 256)
            book[:, k] = np.where(count > 0, total / np.maximum(count, 1), book[:, k])
        empty = np.flatnonzero(count == 0)
        if len(empty):                          # unused ones go where the error is largest
            err = ((x - book[near]) ** 2).sum(1)
            book[empty] = x[np.argsort(-err, kind="stable")[:len(empty)]] if len(empty) <= len(x) else book[empty]
    near = _nearest(x, book)
    colours = (book / np.where(weight > 0, weight, 1)).clip(0, 255)
    if not alpha:
        colours[:, 3::4] = 255
    out, at = _words(np.rint(colours).astype(np.uint8).reshape(256, 4, 4), alpha).astype("<u2").tobytes(), 0
    maps = []
    for b, p in zip(blocks, levels):
        n = p.shape[0] // 2
        m = np.zeros(n * n, np.uint8)
        m[_morton(n)] = near[at:at + len(b)].reshape(n, n)
        maps.append(m.tobytes())
        at += len(b)
    return out + b"".join(reversed(maps)), side, alpha


def _nearest(x, book):
    out = np.empty(len(x), int)
    sq = (book ** 2).sum(1)
    for a in range(0, len(x), 8192):
        out[a:a + 8192] = (sq - 2 * x[a:a + 8192] @ book.T).argmin(1)
    return out


def _textures(pics, limit, budget):
    """smaller ones until all fit into the video memory"""
    while True:
        done = [encode(p, limit) for p in pics]
        if sum(len(d[0]) for d in done) <= budget or limit <= 16:
            return done
        limit //= 2


# --------------------------------------------------------------- tracks
def _ground(track: Track):
    """height of the ground and whether it is rough, nine times across the road at every node"""
    n = len(track.pos)
    lat = -track.left_w[:, None] + (track.left_w + track.right_w)[:, None] * np.linspace(0.01, .99, PROFILE)
    pts = track.pos[:, None] + track.right[:, None] * lat[..., None]
    height = pts[..., 1].copy()
    green = np.array([_is_rough(t) for t in track.textures] or [False])
    tris, under = {}, np.full((n, PROFILE), -1)
    for i in range(n):
        b, m = int(track.node_block[i]), len(track.blocks)
        for k in ((b - 1) % m, b, (b + 1) % m):
            if k not in tris:
                q = track.blocks[k].road if len(track.blocks[k].road.v) else track.blocks[k].high
                p = track.blocks[k].verts[q.v]
                tris[k] = np.concatenate((p[:, [0, 1, 2]], p[:, [0, 2, 3]])), np.tile(q.tex, 2)
        near = [tris[k] for k in {(b - 1) % m, b, (b + 1) % m}]
        t, tex = np.concatenate([x[0] for x in near]), np.concatenate([x[1] for x in near])
        a, e, f = t[:, 0], t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]
        det = e[:, 0] * f[:, 2] - e[:, 2] * f[:, 0]
        ok = np.abs(det) > 1e-6
        a, e, f, det, tex = a[ok], e[ok], f[ok], det[ok], tex[ok]
        for j in range(PROFILE):
            d = pts[i, j] - a
            u, v = (d[:, 0] * f[:, 2] - d[:, 2] * f[:, 0]) / det, (e[:, 0] * d[:, 2] - e[:, 2] * d[:, 0]) / det
            hit = np.flatnonzero((u >= -.001) & (v >= -.001) & (u + v <= 1.001))
            y = a[hit, 1] + u[hit] * e[hit, 1] + v[hit] * f[hit, 1]
            fine = np.abs(y - pts[i, j, 1]) < 4
            if fine.any():
                y, hit = y[fine], hit[fine]
                best = int(np.argmin(np.abs(y - pts[i, j, 1])))
                height[i, j], under[i, j] = y[best], tex[best]
    # what often lies under the middle of the road is road, whatever its colour
    middle = under[np.arange(n), np.rint(track.left_w / (track.left_w + track.right_w) * (PROFILE - 1)).astype(int).clip(0, PROFILE - 1)]
    for t, c in zip(*np.unique(middle[middle >= 0], return_counts=True)):
        green[t] &= c < max(3, n * .01)
    rough = (under >= 0) & green[under]
    return height, rough if track.rough is None else track.rough


def _is_rough(rgba):
    """grass and sand are not grey"""
    r, g, b = (float(x) for x in rgba[:, :, :3].reshape(-1, 3).mean(0))
    return (g > b * 1.18 and g > r * 1.02) or (r > b * 1.35 and g > b * 1.15)


def _index_quads(q: Quads, first_batch, first_quad):
    order = np.argsort(q.tex, kind="stable")
    tex, count = np.unique(q.tex, return_counts=True)
    rec = np.zeros(len(order), [("v", "<u2", 4), ("uv", "u1", 8)])
    uv = q.uv[order].copy()
    uv -= np.floor(uv.min(1, keepdims=True) + 1e-4)                      # the picture repeats
    rec["v"], rec["uv"] = q.v[order], np.rint(uv * 64).clip(0, 255).reshape(-1, 8)
    batches, at = b"", first_quad
    for t, c in zip(tex, count):
        batches += struct.pack("<HHI", t, c, at)
        at += int(c)
    return batches, rec.tobytes(), first_batch + len(tex), at


def _rgb(c):
    return 0xFF000000 | int(c[0]) << 16 | int(c[1]) << 8 | int(c[2])


def _along(track: Track):
    """the nodes in the direction the cars drive, x of the right vector to the right"""
    ahead = np.roll(track.pos, -1, 0) - track.pos
    if (ahead[:, 0] * -track.right[:, 2] + ahead[:, 2] * track.right[:, 0] > 0).mean() < .5:
        track.right, track.left_w, track.right_w = -track.right, track.right_w, track.left_w


def pack_track(track: Track, closed=True) -> bytes:
    _along(track)
    track.left_w, track.right_w = (np.clip(np.nan_to_num(w), 1, 200) for w in (track.left_w, track.right_w))
    n, nb = len(track.pos), len(track.blocks)
    used = sorted({int(t) for b in track.blocks + [m.block for m in track.movers] for q in (b.high, b.low) for t in np.unique(q.tex)})
    if not 8 <= n <= NODE_LIMIT or not 1 <= nb <= BLOCK_LIMIT or len(used) > TEX_LIMIT - 20:
        raise ValueError("this track is too large or empty")
    height, rough = _ground(track)
    renumber = np.zeros(max(used, default=0) + 1, int)
    renumber[used] = np.arange(len(used))
    around = track.around
    more = (around.panels + ([around.clouds] if around.clouds is not None else [])) if around else []
    pics = _textures([track.textures[t] for t in used] + more, 128, 3_400_000)
    heads, verts, batches, quads, nv, nbatch, nq, biggest = b"", [], [], [], 0, 0, 0, 0
    for i, b in enumerate(track.blocks + [m.block for m in track.movers]):
        centre = (b.verts.max(0) + b.verts.min(0)) / 2 if i < nb else np.zeros(3)        # what moves turns round its own middle
        rel = b.verts - centre
        scale = max(float(np.abs(rel).max()) / 32000, 1 / 256)
        rec = np.zeros(len(rel), [("p", "<i2", 3), ("c", "<u2")])
        rec["p"] = np.rint(rel / scale)
        rec["c"] = _words(np.concatenate((b.cols, np.full((len(rel), 1), 255, np.uint8)), 1), False)
        verts.append(rec.tobytes())
        head, first = struct.pack("<5fI", *centre, float(np.linalg.norm(rel, axis=1).max()), scale, nv), []
        for q in (b.high, b.low if len(b.low.v) else b.high):
            first.append(nbatch)
            t, r, nbatch, nq = _index_quads(Quads(q.v, renumber[q.tex], q.uv), nbatch, nq)
            batches.append(t)
            quads.append(r)
        heads += head + struct.pack("<HHHHI", len(rel), first[1] - first[0], nbatch - first[1], 0, first[0])
        nv += len(rel)
        biggest = max(biggest, len(rel))
    if biggest > 65535:
        raise ValueError("a part of this track is too large")
    node = np.zeros(n, [("p", "<f4", 3), ("r", "<f4", 3), ("w", "<f4", 2), ("h", "<i2", PROFILE), ("rough", "<u2"), ("block", "<u2"), ("z", "<u2")])
    node["p"], node["r"], node["w"] = track.pos, track.right, np.stack((track.left_w, track.right_w), 1)
    node["h"] = np.rint((height - track.pos[:, 1:2]) * 100).clip(-32000, 32000)
    node["rough"] = (rough * (1 << np.arange(PROFILE))).sum(1)
    node["block"] = track.node_block
    parts = [heads, node.tobytes(), b"".join(verts), b"".join(batches), b"".join(quads), b""]
    table, at = b"", 0
    for k, (data, side, alpha) in enumerate(pics):
        table += struct.pack("<IHH", at, side, alpha | 2 * (k < len(used) and used[k] in track.flat))
        parts[5] += data + bytes(-len(data) % 32)
        at = len(parts[5])
    parts.insert(5, table)
    moves, keys = b"", b""
    for m in track.movers:
        moves += struct.pack("<IfII", len(m.keys), m.step, 16 * len(track.movers) + len(keys), 0)
        keys += np.asarray(m.keys, "<f4").tobytes()
    parts.append(moves + keys)
    at, offsets = 128, []
    for k, p in enumerate(parts):
        parts[k] = p + bytes(-len(p) % 32)
        offsets.append(at)
        at += len(parts[k])
    head = b"RLT3" + struct.pack("<7I", at, nb, n, len(pics), biggest, int(closed), len(parts[6])) + struct.pack("<7I", *offsets[:7]) \
        + struct.pack("<2I", *(_rgb(c) for c in track.sky)) + track.name.encode("ascii", "replace")[:31].ljust(32, b"\0")
    if not around:
        head += bytes(20)
    if around:                                  # pad: first and number of the panels, the clouds or 0, angle, lower and upper edge
        head += struct.pack("<2HI3f", len(used), len(around.panels), len(pics) - 1 if around.clouds is not None else 0, around.angle, around.low, around.high)
    head += struct.pack("<2I", len(track.movers), offsets[7])
    return head.ljust(128, b"\0") + b"".join(parts)


# ----------------------------------------------------------------- cars
END = 0x8000


def strips(tris) -> list[int]:
    """rows of triangles in which each shares two corners with the one before; the last corner of a row has END. Which way round does not matter"""
    tris = [tuple(map(int, t)) for t in tris if len(set(map(int, t))) == 3]
    edges, free, out = {}, [True] * len(tris), []
    for i, t in enumerate(tris):
        for a, b in ((0, 1), (1, 2), (2, 0)):
            edges.setdefault(frozenset((t[a], t[b])), []).append(i)

    def follow(i, order):
        row, used = [tris[i][k] for k in order], [i]
        while True:
            nxt = next((j for j in edges[frozenset(row[-2:])] if free[j] and j not in used), None)
            if nxt is None:
                return row, used
            used.append(nxt)
            row.append(next(v for v in tris[nxt] if v not in row[-2:]))

    def alone(i):
        return sum(free[j] for a, b in ((0, 1), (1, 2), (2, 0)) for j in edges[frozenset((tris[i][a], tris[i][b]))])
    for i in sorted(range(len(tris)), key=alone):           # those with few neighbours first, or they stay alone
        if free[i]:
            row, used = max((follow(i, o) for o in ((0, 1, 2), (1, 2, 0), (2, 0, 1))), key=lambda x: len(x[0]))
            for j in used:
                free[j] = False
            out += row[:-1] + [row[-1] | END]
    return out


def _mesh(m: Mesh | None):
    """corners with the same place, normal and picture are one"""
    if m is None or not len(m.tris):
        return 0, 0, b""
    rec = np.zeros((len(m.tris), 3), [("p", "<i2", 3), ("n", "i1", 3), ("z", "i1"), ("uv", "<i2", 2)])
    rec["p"] = np.rint(m.verts[m.tris] * 4096).clip(-32767, 32767)
    length = np.linalg.norm(m.norms, axis=1, keepdims=True)
    rec["n"] = np.rint(m.norms / np.where(length > 1e-6, length, 1) * 127)[m.tris]
    rec["uv"] = np.rint(m.uv * 4096).clip(-32767, 32767)
    v, index = np.unique(rec.reshape(-1), return_inverse=True)
    if len(v) > 8000:
        raise ValueError("this car has too many corners")
    t = np.array(strips(index.reshape(-1, 3)), "<u2").tobytes()
    return len(v), len(t) // 2, v.tobytes() + bytes(-len(v) * 14 % 4) + t + bytes(-len(t) % 4)


def _quiet(x, n):
    return np.convolve(x, np.ones(n) / n, "same")


def pack_sound(s, most=65000) -> tuple[int, bytes]:
    """rate and 16-bit samples; of a loop only what repeats. The sound chip takes 65535 samples at most"""
    x, rate = s.samples if s.loop is None else s.samples[s.loop[0]:s.loop[1]], s.rate
    while len(x) > most or rate > 32000:
        x, rate = _quiet(x, 2)[::2], rate // 2
        if rate < 5000:
            x = x[:most]
            break
    x = x[:len(x) // 16 * 16] if len(x) >= 16 else np.zeros(16)
    return rate, (np.clip(x, -1, 1) * 32000).astype("<i2").tobytes()


def pack_sounds(some: dict) -> bytes:
    """RLS1: number, then for each: which one, rate, place, bytes"""
    head, body, base = b"", b"", 8 + 16 * len(some)
    base += -base % 32
    for k, s in some.items():
        rate, data = pack_sound(s)
        head += struct.pack("<4I", k, rate, base + len(body), len(data))
        body += data
    return (b"RLS1" + struct.pack("<I", len(some)) + head).ljust(base, b"\0") + body


def pack_car(car: Car) -> bytes:
    side = max(car.skins[0].shape[:2])
    skins = [encode(s, 256 if side > 128 else 128) for s in car.skins]
    meshes = [car.body, car.body_low] + [w[1] for w in car.wheels[:4]] + [None] * (4 - len(car.wheels))
    centres = [w[0] for w in car.wheels[:4]] + [(0, 0, 0)] * (4 - len(car.wheels))
    span = np.ptp(car.body.verts, axis=0)
    head = b"RLC3" + struct.pack("<3I", len(skins), skins[0][1], len(skins[0][0])) + car.name.encode("ascii", "replace")[:31].ljust(32, b"\0")
    head += struct.pack("<7f", car.mass, car.top, car.accel, car.grip, *(float(x) / 2 for x in span))
    head += np.array(centres, "<f4").tobytes()
    how = (car.drive or drive.made(car.top, car.accel, car.grip)).pack()
    at, body = len(head) + 6 * 8 + len(how), b""
    table = b""
    for m in meshes:
        nv, nt, data = _mesh(m)
        table += struct.pack("<HHI", nv, nt, at + len(body))
        body += data
    out = head + table + how + body
    out += bytes(-len(out) % 32)
    return out + b"".join(s[0] + bytes(-len(s[0]) % 32) for s in skins)
