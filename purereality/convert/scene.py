"""Brings what assets.py reads into the form of the Dreamcast: one file with textures, models, a figure and a level.

(c) 2026 Pascal Papara. GPL v3."""

from __future__ import annotations

import heapq
import re
import os
import struct
import subprocess
import zlib
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, replace

import numpy as np
from assets import PakError, Loader, bent, extent, level, material, matrices, movement, poses, skeletal_mesh, skeleton, sound, static_mesh, texture, whole
from meadow import MOST as MOST_PLACES, meadow, portrait  # noqa: E402
from colours import cut, by_name, look, screen
import baked
from photo import FAR, Rebuilt, Thing, corners_of, size_of
from relief import worked_in
from share import ROOM, loss, shared
from shrink import islands, shrunk, visible

P = struct.pack
LONGEST = 65534 & ~63
UNLIT, MASKED, ALPHA, ADD, GUESSED, BOTH = 1, 2, 4, 8, 16, 32


def spread(v):
    out = np.zeros_like(v)
    for i in range(10):
        out |= (v >> i & 1) << 2 * i
    return out


def twiddled(px: np.ndarray, form: int) -> bytes:
    """A square picture in the order of the PVR. form: 0 = 565, 1 and 2 = 4444. What is cut out (2) has soft edges too, the chip cuts where they are half"""
    r, g, b, a = (px[..., i].astype(np.uint32) for i in range(4))
    near = lambda x, most: (x * most + 127) // 255      # noqa: E731
    v = near(a, 15) << 12 | near(r, 15) << 8 | near(g, 15) << 4 | near(b, 15) if form else near(r, 31) << 11 | near(g, 63) << 5 | near(b, 31)
    n = np.arange(len(px))
    out = np.zeros(px.shape[0] * px.shape[1], "<u2")
    out[(spread(n)[:, None] + 2 * spread(n)[None])] = v
    return out.tobytes()


def _parts(v, form):
    """The numbers in a point, evenly weighed"""
    bits = [((11, 5, 0), (31, 63, 31)), ((12, 8, 4, 0), (15,) * 4)][form > 0]
    return np.stack([(v >> s & m) / m for s, m in zip(*bits)], -1).astype(np.float32)


def squeezed(sizes: list, form: int) -> bytes:
    """Vector quantisation as the PVR reads it: a table of 256 pieces of 2 x 2 points, then one byte for each piece, smallest size first.
    Takes an eighth of the room. sizes: largest first, each twiddled."""
    blocks = np.concatenate([np.frombuffer(s, "<u2").reshape(-1, 4) for s in sizes if len(s) > 2])
    v = _parts(blocks, form).reshape(len(blocks), -1)
    order = np.argsort(v.sum(1), kind="stable")
    table = v[order[np.linspace(0, len(v) - 1, 256).astype(int)]].copy()
    table += np.random.default_rng(1).normal(0, .004, table.shape).astype(np.float32)
    everything, square = v, (v ** 2).sum(1)[:, None]
    if len(v) > 8000:                          # the table is learned from a part, then all are looked up
        v = v[np.random.default_rng(2).permutation(len(v))[:8000]]
        square = (v ** 2).sum(1)[:, None]
    for turn in range(10):
        near = square - 2 * v @ table.T + (table ** 2).sum(1)
        which, off = near.argmin(1), near.min(1)
        n = np.bincount(which, minlength=256)
        for c in range(v.shape[1]):
            table[:, c] = np.where(n > 0, np.bincount(which, v[:, c], 256) / np.maximum(n, 1), table[:, c])
        empty = np.nonzero(n == 0)[0]
        if len(empty):                          # to where it fits worst
            table[empty] = v[np.argsort(-off, kind="stable")[:len(empty)]] if len(v) >= len(empty) else 0
    which = np.concatenate([((table ** 2).sum(1) - 2 * x @ table.T).argmin(1) for x in np.array_split(everything, len(everything) // 16384 + 1)])
    shifts, most = [((11, 5, 0), (31, 63, 31)), ((12, 8, 4, 0), (15,) * 4)][form > 0]
    whole_ = np.round(np.clip(table.reshape(256, 4, -1), 0, 1) * most).astype(np.uint32)
    codes = sum(whole_[..., i] << s for i, s in enumerate(shifts)).astype("<u2").tobytes()
    out, at, rows = codes, 0, []
    for s in sizes:
        if len(s) > 2:
            rows.append(which[at:at + len(s) // 8].astype(np.uint8).tobytes())
            at += len(s) // 8
    return out + rows[-1] + b"".join(reversed(rows))      # the size of one point uses the piece of the next


def grain(px) -> float:
    """How much neighbouring points differ, in the middle of all: fine grain counts, a few lines do not"""
    v = px[..., :3].astype(np.float32).mean(2)
    return float(np.median(np.abs(v[1:, 1:] - v[:-1, :-1]))) if min(v.shape) > 8 else 0.0


def crisp(q, want):
    """Made smaller, stones and grass become one grey. With more contrast between neighbours they stay what they were"""
    from PIL import Image, ImageFilter
    have = grain(q)
    if have < .5 or have >= want:
        return q
    v = q.astype(np.float32)
    soft = np.asarray(Image.fromarray(q[..., :3]).filter(ImageFilter.GaussianBlur(1.5))).astype(np.float32)
    v[..., :3] += (v[..., :3] - soft) * min(want / have - 1, 1.5)
    return (v + .5).clip(0, 255).astype(np.uint8)


def picture(px: np.ndarray, most: int, form: int, squeeze=False) -> tuple[int, bytes]:
    """All sizes from 1 up, as the PVR wants them: the first point sits at byte 6."""
    from PIL import Image
    if not form and px.shape[2] == 4:           # what is not see-through often has something else there, and resizing would weigh the colours with it
        px = np.ascontiguousarray(px[..., :3])
    size = 8
    while size < most and size < max(px.shape[:2]):
        size *= 2
    im, sizes = Image.fromarray(px, "RGBA") if px.shape[2] == 4 else Image.fromarray(px).convert("RGBA"), []
    s, cover, rough = size, None, 0 if form else .75 * grain(px)
    how = lambda i, s: np.asarray(i.resize((s, s), Image.BOX if s < min(px.shape[:2]) else Image.BICUBIC))
    if form:                                    # what cannot be seen must not colour the rest
        p = np.asarray(im).astype(np.float32)
        thick = Image.fromarray((p * (p[..., 3:] / 255) + .5).astype(np.uint8)[..., :3])
    while s:
        q = how(im, s)
        if rough and 16 <= s < max(px.shape[:2]):
            q = crisp(q, rough)
        if form:
            q, a = q.copy(), q[..., 3:].astype(np.float32)
            q[..., :3] = np.where(a > 8, np.minimum(how(thick, s).astype(np.float32) * 255 / np.maximum(a, 1), 255), q[..., :3]).astype(np.uint8)
        if form == 2:                           # leaves should not become thinner in the distance
            cover = (q[..., 3] >= 128).mean() if cover is None else cover
            many = round(cover * s * s)
            a = q[..., 3].ravel().astype(np.float32)
            in_ = np.zeros(len(a), bool)
            in_[np.argsort(-a, kind="stable")[:many]] = True
            edge = float(np.clip(a[in_].min(initial=250), 1, 250))
            q[..., 3] = np.where(in_, 128 + 127 * (a - edge) / max(255 - edge, 1), a * 127 / edge).clip(0, np.where(in_, 255, 127)).reshape(s, s)
        sizes.append(twiddled(q, form))
        s //= 2
    data = squeezed(sizes, form) if squeeze else b"\0" * 6 + b"".join(reversed(sizes))
    return size, data + b"\0" * (-len(data) % 32)


def strips(tris: np.ndarray) -> list[list[int]]:
    """Long bands of triangles; every triangle once, the way round is kept (every second one is turned by the hardware's rule)."""
    tris = [tuple(map(int, t)) for t in tris if len(set(map(int, t))) == 3]
    edges: dict = {}
    for i, t in enumerate(tris):
        for k in range(3):
            edges.setdefault((t[k], t[(k + 1) % 3]), []).append(i)
    used, out = [False] * len(tris), []

    def follow(t, k):
        s, mine = [t[k], t[(k + 1) % 3], t[(k + 2) % 3]], []
        seen = {first}
        while True:
            a, b = (s[-1], s[-2]) if len(s) % 2 else (s[-2], s[-1])
            # the next triangle holds this edge the other way round than the last one
            n = next((i for i in edges.get((a, b), ()) if not used[i] and i not in seen), None)
            if n is None:
                return s, mine
            mine.append(n)
            seen.add(n)
            s.append(next(v for v in tris[n] if v not in (a, b)))
    # those that hang on by the fewest sides begin, else they stay alone in the end
    beside = [[j for k in range(3) for j in edges.get((t[(k + 1) % 3], t[k]), ()) if j != i] for i, t in enumerate(tris)]
    free = [len(b) for b in beside]
    heap = [(n, i) for i, n in enumerate(free)]
    heapq.heapify(heap)
    while heap:
        n, first = heapq.heappop(heap)
        if used[first] or n != free[first]:
            continue
        t = tris[first]
        s, mine = max((follow(t, k) for k in range(3)), key=lambda x: len(x[0]))
        for i in (first, *mine):
            used[i] = True
        for i in (first, *mine):
            for j in beside[i]:
                if not used[j]:
                    free[j] -= 1
                    heapq.heappush(heap, (free[j], j))
        out.append(s)
    return out


def welded(m, bare=(), round_=False):
    """Points that differ in nothing one could see become one, so that the bands get longer. bare: parts without a picture, where
    the place on it means nothing. round_: directions become common ones too, for models that are seen from far away."""
    uv, new = m.uv.copy(), []
    for i, (_, t) in enumerate(m.parts):
        if i in bare and len(t):
            only = np.setdiff1d(t, np.concatenate([x for j, (_, x) in enumerate(m.parts) if j not in bare] or [np.zeros(0, np.int64)]))
            uv[only.astype(np.int64)] = 0
    key = [np.round(m.points * 20), np.round(uv * 2048)] + ([] if round_ else [np.round(m.normals * 12)]) + ([m.bones, np.round(m.weights * 64)] if m.bones is not None else [])
    _, first, spot = np.unique(np.concatenate([np.asarray(k, np.float64) for k in key], 1), axis=0, return_index=True, return_inverse=True)
    order = np.argsort(first)                   # as they came
    back = np.empty_like(order)
    back[order] = np.arange(len(order))
    first, spot = first[order], back[spot.ravel()]
    normals = np.zeros((len(first), 3))
    np.add.at(normals, spot, m.normals)
    normals /= np.maximum(np.linalg.norm(normals, axis=1), 1e-6)[:, None]
    for number, t in m.parts:
        t = spot[np.asarray(t, np.int64)]
        t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])] if len(t) else t
        new.append((number, t))
    pick = {k: getattr(m, k)[first] for k in ("points", "bones", "weights", "colours") if getattr(m, k) is not None}
    return replace(m, parts=new, uv=uv[first], normals=normals, **pick)


def split(m, wide: float, few=40):
    """One large model as several, so that only those in sight have to be drawn"""
    number = np.concatenate([np.full(len(t), i) for i, (_, t) in enumerate(m.parts)])
    tris = np.concatenate([np.asarray(t, np.int64).reshape(-1, 3) for _, t in m.parts])
    mid, todo, done = m.points[tris].mean(1), [np.arange(len(tris))], []
    while todo:
        x = todo.pop()
        size = np.ptp(mid[x], axis=0)
        k = int(size.argmax())
        if size[k] <= wide or len(x) <= few:
            done.append(x)
            continue
        side = mid[x, k] < (mid[x, k].min() + mid[x, k].max()) / 2
        todo += [x[side], x[~side]]
    out = []
    for x in done:
        used, new = np.unique(tris[x], return_inverse=True)
        new = new.reshape(-1, 3)
        pick = {k: getattr(m, k)[used] for k in ("points", "normals", "uv", "colours") if getattr(m, k) is not None}
        out.append(replace(m, parts=[(n, new[number[x] == i]) for i, (n, _) in enumerate(m.parts) if (number[x] == i).any()], **pick))
    return out


def unstrip(s: list[int]) -> list[tuple]:
    return [(s[i], s[i + 1], s[i + 2]) if i % 2 == 0 else (s[i + 1], s[i], s[i + 2]) for i in range(len(s) - 2)]


def adpcm(values) -> bytes:
    """Yamaha ADPCM as the sound chip plays it, the first of two samples in the low half of a byte"""
    now, step, out = 0, 127, []
    for v in values:
        d = int(v) - now
        n = min(7, abs(d) * 4 // step, (32767 * 8 // step - 1) // 2)        # the chip cuts off longer steps
        move = (2 * n + 1) * step >> 3
        now = max(-32768, min(32767, now + (-move if d < 0 else move)))
        step = max(127, min(24576, step * (230, 230, 230, 230, 307, 409, 512, 614)[n] >> 8))
        out.append(n | 8 * (d < 0))
    c = np.array(out + [0] * (len(out) % 2), np.uint8)
    return (c[::2] | c[1::2] << 4).tobytes()


def music(values, rate) -> bytes:
    """A .PRM file for dc/noise.c: 32 bytes of head, then sound that begins again at the end"""
    v = np.asarray(values, float)
    v = np.append(v, np.zeros(-len(v) % 64))
    fade = min(300, len(v) // 2)                # the end quiet, then the beginning fits
    v[len(v) - fade:] *= np.linspace(1, 0, fade)
    data = adpcm(v)
    return P("<4s7I", b"PRM1", rate, len(data), 0, 0, 0, 0, 0) + data


def tune(ogg: bytes, rate=22050) -> bytes:
    """A long sound as a .PRM file. The sound chip and ffmpeg know the same way of packing, and this one is fast"""
    try:
        r = subprocess.run(["ffmpeg", "-v", "error", "-i", "pipe:0", "-ac", "1", "-ar", str(rate), "-af", "volume=0.85", "-c:a", "adpcm_yamaha", "-f", "wav", "pipe:1"], input=ogg, capture_output=True)
    except FileNotFoundError:
        raise PakError("sounds need ffmpeg") from None
    at = r.stdout.find(b"data")
    if r.returncode or at < 0:
        raise PakError("sound not readable")
    data = r.stdout[at + 8:]
    data = data[:len(data) & ~31]
    return P("<4s7I", b"PRM1", rate, len(data), 0, 0, 0, 0, 0) + data


def samples(ogg: bytes, rate: int) -> np.ndarray:
    try:
        r = subprocess.run(["ffmpeg", "-v", "error", "-i", "pipe:0", "-ac", "1", "-ar", str(rate), "-f", "s16le", "pipe:1"], input=ogg, capture_output=True)
    except FileNotFoundError:
        raise PakError("sounds need the program ffmpeg") from None
    if r.returncode or not r.stdout:
        raise PakError("sound not readable: " + r.stderr.decode("utf-8", "replace")[-200:])
    return np.frombuffer(r.stdout, "<i2")


def cycle(turn, move, parents, least, most, fps):
    """The piece of a long recording that ends as it begins, on the spot."""
    n, a, b = len(turn), max(2, round(least * fps)), round(most * fps)
    if n > b:
        best = None
        for start in range(1, min(n - a - 1, round(12 * fps))):
            stop = np.arange(start + a, min(start + b, n - 1))
            if not len(stop):
                break
            def off(k):
                return (1 - np.abs((turn[start + k] * turn[stop + k]).sum(-1))).mean(1)
            d = off(0) + off(1) + off(-1)
            i = int(d.argmin())
            if best is None or d[i] < best[0]:
                best = d[i], start, int(stop[i])
        turn, move = turn[best[1]:best[2]].copy(), move[best[1]:best[2]].copy()
    move = move.copy()
    for i, up in enumerate(parents):
        if up < 0 or parents[up] < 0:           # what leads away from the place is up to the game
            t = np.linspace(0, 1, len(move))[:, None]
            move[:, i] -= (move[-1, i] - move[0, i]) * t
            if up < 0:
                move[:, i] = move[:, i] * [0, 0, 1]
    return turn, move


def clip(fps, turn, move):
    """A movement: turns and places of all bones. Most bones only turn, and some do not even do that: those have one value for all pictures"""
    turn, out, columns, still, moves = np.round(turn * 32767).astype("<i2"), b"", [], b"", b""
    for v, close in (turn, 6), (move.astype("<f4"), .01):
        alive = (np.abs(v - v[:1].astype(float)) > close).any((0, 2))
        no = np.empty(v.shape[1], "<i2")
        no[alive], no[~alive] = np.arange(alive.sum()), -1 - np.arange((~alive).sum())
        columns.append(int(alive.sum()))
        out, still, moves = out + no.tobytes(), still + v[0, ~alive].tobytes(), moves + v[:, alive].tobytes()
    return P("<IfHH", len(turn), fps, *columns) + out + still + moves


BLOCKED, LOW = -32768, -32767                   # nobody walks here; the second: one can look over it


def ground_plan(solid, centre, radius, cell, step=45.0, tall=180.0):
    """How high the ground is, for squares of one cell each, as far as somebody can walk from the centre. Everything else is blocked."""
    n = int(2 * radius / cell)
    low = np.array([centre[0] - radius, centre[1] - radius])
    hits = []
    for m, matrix in solid:
        p = np.asarray(m.points, float) @ matrix[:3, :3].T + matrix[:3, 3]
        t = np.concatenate([x for _, x in m.parts])
        a, b, c = p[t[:, 0]], p[t[:, 1]], p[t[:, 2]]
        lo, hi = np.minimum(np.minimum(a, b), c), np.maximum(np.maximum(a, b), c)
        keep = (hi[:, 0] > low[0]) & (hi[:, 1] > low[1]) & (lo[:, 0] < low[0] + n * cell) & (lo[:, 1] < low[1] + n * cell)
        a, b, c = a[keep], b[keep], c[keep]
        if not len(a):
            continue
        cuts = np.ceil(np.maximum.reduce([np.linalg.norm(b - a, axis=1), np.linalg.norm(c - a, axis=1), np.linalg.norm(c - b, axis=1)]) / (cell * .5)).astype(int).clip(1, 2000)
        rough = 2 ** np.ceil(np.log2(cuts)).astype(int)
        for k in np.unique(rough):              # points all over the triangles, closer than the squares
            i, j = np.meshgrid(np.arange(k + 1), np.arange(k + 1), indexing="ij")
            u, v = (i / k)[i + j <= k], (j / k)[i + j <= k]
            s = np.nonzero(rough == k)[0]
            for part in np.array_split(s, max(1, len(s) * len(u) // 2000000)):
                q = a[part][:, None] + (b[part] - a[part])[:, None] * u[None, :, None] + (c[part] - a[part])[:, None] * v[None, :, None]
                q = q.reshape(-1, 3)
                x = np.floor((q[:, :2] - low) / cell).astype(int)
                ok = ((x >= 0) & (x < n)).all(1)
                hits.append(np.unique((x[ok, 1] * n + x[ok, 0]) * 65536 + np.round(q[ok, 2] / 5).astype(np.int64).clip(-32000, 32000) + 32768))
    out = np.full((n, n), BLOCKED, np.int64)
    if not hits:
        return out.astype("<i2"), low, cell
    h = np.unique(np.concatenate(hits))
    h = np.c_[h >> 16, (h & 65535) - 32768]
    first, last = np.searchsorted(h[:, 0], np.arange(n * n)), np.searchsorted(h[:, 0], np.arange(n * n), "right")
    z = (h[:, 1] * 5).tolist()

    def floor(k, now):
        """The highest surface that can be stepped on, with room to stand above it"""
        best = None
        for i in range(first[k], last[k]):
            if z[i] <= now + step:
                best = z[i]
            elif best is None or z[i] < best + tall:
                return None                     # something at the height of a body
            else:
                break
        return best if best is not None and best > now - 120 else None
    at = [int((centre[0] - low[0]) / cell), int((centre[1] - low[1]) / cell)]
    todo = []
    for dy in range(-6, 7):
        for dx in range(-6, 7):
            k = (at[1] + dy) * n + at[0] + dx
            if 0 <= k < n * n and (f := floor(k, centre[2])) is not None:
                todo.append((abs(dx) + abs(dy), k, f))
    todo = [x[1:] for x in sorted(todo)[:1]]
    flat = out.ravel()
    for k, f in todo:
        flat[k] = f
    while todo:
        k, now = todo.pop()
        for d in (1, -1, n, -n):
            o = k + d
            if 0 <= o < n * n and flat[o] == BLOCKED and (abs(d) == n or o // n == k // n) and (f := floor(o, now)) is not None:
                flat[o] = f
                todo.append((o, f))
    # what stands in the way of a camera: something at its height above the ground beside it
    wide = np.where(out == BLOCKED, np.nan, out.astype(float))
    for _ in range(8):
        q = np.pad(wide, 1, constant_values=np.nan)
        around = np.stack([q[:-2, 1:-1], q[2:, 1:-1], q[1:-1, :-2], q[1:-1, 2:]])
        there = ~np.isnan(around)
        mean = np.where(there, around, 0).sum(0) / np.maximum(there.sum(0), 1)
        wide = np.where(np.isnan(wide) & there.any(0), mean, wide)
    base = np.where(np.isnan(wide), centre[2], wide).ravel()[h[:, 0]]
    tall_ = np.zeros(n * n, bool)
    tall_[h[(h[:, 1] * 5 > base + 80) & (h[:, 1] * 5 < base + 240), 0]] = True
    out[(out == BLOCKED) & ~tall_.reshape(n, n)] = LOW
    return out.clip(BLOCKED, 32767).astype("<i2"), low, cell


# arms and legs, left then right, and what follows on each: with this the runtime can point with them. At last the back and the head
LIMBS = [("upperarm", "forearm"), ("forearm", "hand"), ("thigh", "calf"), ("calf", "foot")] * 2 + [("spine", None), ("head", None)]


def role(name):
    """What a bone is, by its name, as many tools name them: (what, side)"""
    n = re.sub(r"(?<=[a-z])(?=[A-Z])", "_", name.split(":")[-1]).lower()
    words = [w for w in re.split(r"[^a-z]+", n) if w]
    side = next((s for s, all_ in (("l", ("l", "left", "lf", "lft")), ("r", ("r", "right", "rt", "rgt"))) if any(w in all_ for w in words)), "")
    n = "".join(w for w in words if w not in ("c", "m", "l", "r", "left", "right", "lf", "rt", "lft", "rgt"))
    if any(w in n for w in ("twist", "roll", "ik", "end", "tip", "nub", "helper", "target", "pole", "sleeve", "armor", "holder", "adj")):
        return None, side
    for what, ways in (("forearm", ("forearm", "lowerarm", "elbow", "lowarm")), ("upperarm", ("upperarm", "uparm", "shoulderarm")), ("thigh", ("thigh", "upleg", "upperleg", "hip")), ("calf", ("calf", "shin", "lowerleg", "lowleg", "knee")),
                       ("foot", ("foot", "ankle")), ("hand", ("hand", "wrist"))):
        if side and any(n.endswith(w) for w in ways):
            return what, side
    if side and n.endswith("arm"):
        return "upperarm", side
    if side and n.endswith("leg"):
        return "calf", side
    if not side and "spine" in n:
        return "spine", ""
    return ("head", "") if not side and n.endswith("head") else (None, side)


def limbs_of(names, parents, rest):
    """For each of LIMBS the bone (or -1) and where the next one begins, as the bone sees it. And the head."""
    found = {}
    for i, n in enumerate(names):
        what, side = role(n)
        if what:
            found.setdefault((what, side), i)   # the first is the one nearest to the root
    out = []
    for k, (what, then) in enumerate(LIMBS):
        side = "" if not then else "lr"[k // 4]
        b, c = found.get((what, side), -1), found.get((then, side), -1)
        up = c
        while then and up >= 0 and up != b:     # must really hang on it
            up = parents[up]
        if b < 0 or then and (c < 0 or up != b):
            out.append((-1, (0.0, 0.0, 0.0)))
        else:
            out.append((b, tuple((np.linalg.inv(rest[b]) @ rest[c])[:3, 3]) if then else (0.0, 0.0, 0.0)))
    return out, out[-1][0]


def hairy(m, i):
    """Hair lets the skin through, even if the holes are in another picture than the colours"""
    return i < len(m.materials) and bool(m.materials[i]) and any(w in m.materials[i][1].lower() for w in ("hair", "brow", "lash", "beard", "fur"))


def eyes_of(m, look):
    return [i for i, _ in m.parts if i < len(m.materials) and m.materials[i] and "eye" in m.materials[i][1].lower() and look[i] and look[i].blend == "opaque" and look[i].texture]


def eye_boxes(m, look):
    """Where the eyes are, with a little room around: lowest and highest corner of each"""
    named = eyes_of(m, look)
    if not named:
        return []
    p = m.points[np.concatenate([t for i, t in m.parts if i in named]).ravel()]
    axis = int(np.ptp(p[:, 1]) > np.ptp(p[:, 0]))           # one beside the other
    middle = (p[:, axis].min() + p[:, axis].max()) / 2
    return [(q.min(0) - .9, q.max(0) + .9) for q in (p[p[:, axis] < middle], p[p[:, axis] >= middle]) if len(q)]


def clear_eyes(m, look):         # look: number of the material -> how it looks, or None
    """Without the lashes, which are only dark spots in a small picture, and without the clear skin that lies over the eyes. Then one sees them."""
    named = eyes_of(m, look)
    parts = [(i, t) for i, t in m.parts if not (look[i] and look[i].blend in ("alpha", "add") and not (look[i].texture and look[i].texture[0]))]
    if named and parts:
        boxes = eye_boxes(m, look)
        for n, (i, t) in enumerate(parts):
            if look[i] and (look[i].blend == "masked" or hairy(m, i)) and i not in named and len(t):
                piece = islands(m.points, t)
                size = np.bincount(piece)
                mid = np.stack([np.bincount(piece, m.points[t].mean(1)[:, k]) / size for k in range(3)], 1)
                away = np.zeros(len(size), bool)
                for low, high in boxes:
                    away |= ((mid > low) & (mid < high - [0, 0, .8])).all(1)       # the brows are higher
                parts[n] = i, t[~away[piece] | (size[piece] > 400)]          # the skin itself can have holes too
    return replace(m, parts=[(i, t) for i, t in parts if len(t)])


def front(limbs, rest):
    """Where somebody looks, as an angle: most models to y, some to x. The arms tell."""
    pair = next(((limbs[k][0], limbs[k + 4][0]) for k in (0, 2) if limbs[k][0] >= 0 and limbs[k + 4][0] >= 0), None)
    if not pair:
        return np.pi / 2
    right = rest[pair[1]][:2, 3] - rest[pair[0]][:2, 3]
    return float(np.round(np.arctan2(-right[0], right[1]) / (np.pi / 2)) * np.pi / 2)


def ground_of(data: bytes):
    """From a finished file: the heights (rows of y), where they begin, how wide one is, and the start"""
    try:
        magic, ntex, nmat, nmesh, nplaced, nfig, nsound, _, wide, high, x0, y0, cell = struct.unpack_from("<4s9I3f", data)
        if magic != b"PRS9":
            raise PakError("not a file of convert.py, or of an older one")
        start = np.frombuffer(data, "<f4", 12, 52 + 24).reshape(3, 4)[:, 3]
        at = 52 + 24 + 48 + 12 + 20 * ntex + 4 * nsound + 8 * nmat

        def num():
            nonlocal at
            at += 4
            return struct.unpack_from("<I", data, at - 4)[0]

        def mesh():
            nonlocal at
            n = num()
            at += 24 * n
            parts = num()
            for _ in range(parts):
                k = num()
                at += 2 * k
            return n, parts
        for _ in range(nmesh):
            mesh()
        for _ in range(nplaced):
            at += 68
            a, b, c = num(), num(), num()
            at += 4 * (a + b + c)
            a, b = num(), num()
            at += a + b + 8
        for _ in range(nfig):
            for _ in range(3):
                n, parts = mesh()
                at += 4 * parts + 8 * n
            n = num()
            at += 2 * (n + n % 2) + 60 * n
            k = num()
            for _ in range(0 if k >> 16 else k):
                frames = num()
                if not frames >> 31:
                    nt, nm = struct.unpack_from("<HH", data, at + 4)
                    at += 8 + 4 * n + 8 * (n - nt + frames * nt) + 12 * (n - nm + frames * nm)
            at += 16 * len(LIMBS) + 4
        at += 8 * nsound
        return np.frombuffer(data, "<i2", wide * high, at).reshape(high, wide), (x0, y0), cell, start
    except (struct.error, ValueError) as e:
        raise PakError(f"damaged file: {e}") from e


FINEST = 512


@dataclass
class Picture:
    number: int
    form: int
    px: np.ndarray
    most: int                                   # how large the original is
    least: int
    size: int = 0
    data: bytes | None = None
    bumps: tuple | None = None                  # still to be worked in, once it is sure that the texture is needed
    dark: tuple | None = None
    day: list | None = None                     # the same at several hours, and whether this is the one for every second of them
    turn: int = 0
    fine: tuple | None = None                   # a larger version that stays on the disc: (size, data)


def slim(m):
    """A model that does not hold on to the file it came from"""
    return replace(m, **{k: np.array(v, np.float32) for k in ("points", "normals", "uv", "colours", "light") if (v := getattr(m, k)) is not None},
                   parts=[(n, np.array(t, np.uint16 if len(m.points) < 65536 else np.int32)) for n, t in m.parts])


def needed(levels):
    """The versions of a model that are of use when a whole town is made: the simplest ones that are still good from near and from afar, and the last"""
    take = {len(levels) - 1} | {next((i for i in range(len(levels) - 1, -1, -1) if size_of(levels[i]) >= n), 0) for n in (8000, 1500)}
    return [levels[i] for i in sorted(take)]


def spans(m):
    """Of each part of a model: how large it is and how far its texture goes over it once"""
    out = []
    for _, t in m.parts:
        p, u = m.points[t].astype(float), m.uv[t].astype(float)
        area = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1).sum() / 2
        a, b = u[:, 1] - u[:, 0], u[:, 2] - u[:, 0]
        flat = np.abs(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]).sum() / 2
        out.append((area, np.sqrt(area / flat) if flat > 1e-9 else 1.0))
    return out


class Scene:
    def __init__(self, loader: Loader, finest=FINEST, most=2000, instead=None, squeeze=True, room=ROOM):
        self.loader, self.finest, self.most, self.squeeze, self.room, self.worn, self.spread, self.around = loader, finest, most, squeeze, room, [], {}, {}
        self.instead = {k.lower(): v for k, v in (instead or {}).items()}       # material -> colour (r, g, b 0 to 255) or texture path
        self.textures, self.materials, self.meshes, self.placed, self.lights, self.sounds, self.meadows, self.cuts, self.chains, self.halfway = {}, {}, {}, [], {}, [], [], {}, {}, {}
        self.figures, self.light, self.start, self.notes = [], ((.4, .3, -.85), (1, 1, 1)), np.eye(4), []
        self.pieces, self.bones_of, self.clips = {}, [], {}
        self.music, self.tunes = {}, []         # long sounds as files; of each sound: seconds here, seconds in the original, its file or ""
        self.levels, self.suns, self.begins, self.fields = [], [], [0], [0]      # of each level: its file and place, its light, where its things and its meadows begin
        self.near, self.open, self.known, self.extents, self.photos, self.heard, self.triangles = {}, {}, {}, {}, False, None, 0       # near: the finest version of a thing if it stays on the disc; open: what light gets to its points; heard: told how much of the rebuilding is done, 0 to 1
        self.haze = 3500.0, 9000.0, 9000.0      # where it begins, where nothing else is left, and how far anything is drawn
        self.grid, self.whole, self.points, self.lamps = None, {}, [], []

    def note(self, s):
        if s not in self.notes:
            self.notes.append(s)

    # ------------------------------------------------------------ surfaces
    def solid(self, ref):
        """Many a masked material has its mask somewhere else, or none that is used. Then it has no holes here."""
        if ref not in self.whole:
            try:
                self.whole[ref] = bool((texture(self.loader, *ref).image(128)[..., 3:] < 128).mean() < .01)
            except PakError:
                self.whole[ref] = True
        return self.whole[ref]

    def stencil(self, ref):
        """A picture without a mask, cut out of its ground; None: there is none"""
        if ref not in self.cuts:
            try:
                px = np.array(texture(self.loader, *ref).image(256))
                thick = cut(px.astype(np.float32) / 255)
                edge = np.median(px[0, :, :3], 0)
                if thick is not None and edge.max() > 215 and edge.min() < 40:
                    c = np.array(by_name(ref[1]) or (.35,) * 3)
                    away = np.abs(px[..., :3].astype(float) - edge).mean(2, keepdims=True) / 255
                    px = screen(c * (.6 + .7 * away))
                    self.note(f"texture {ref[1]}: holds numbers and no colours, guessed by its name")
                self.cuts[ref] = None if thick is None else np.concatenate([px[..., :3], (thick[..., None] * 255 + .5).astype(np.uint8)], 2)
            except PakError:
                self.cuts[ref] = None
        return self.cuts[ref]

    def texture(self, ref, blend, size=0, bumps=None, dark=None):
        """size: the least it needs"""
        form = {"opaque": 0, "masked": 2}.get(blend, 1)
        key = (*ref, form, *((bumps, dark) if bumps or dark else ()))
        if key not in self.textures:
            try:
                t = texture(self.loader, *ref, most=2 * FINEST)
                px, most = t.image(2 * FINEST), max(max(m[:2]) for m in t.mips)
                self.textures[key] = Picture(self.count(), form, px, most, size, bumps=bumps, dark=dark)
            except PakError as e:
                self.note(f"texture {ref[1]}: {e}")
                self.textures[key] = None
        t = self.textures[key]
        if t:
            t.least = max(t.least, size)
        return t.number if t else -1

    def count(self):
        return sum(1 for t in self.textures.values() if t)

    def carved(self, px, bumps, dark):
        """Bumps and fine shadows worked into the colours"""
        def same(ref):
            v = texture(self.loader, *ref, most=2 * FINEST).image(2 * FINEST)
            return np.asarray(Image.fromarray(v[..., :3]).resize(px.shape[1::-1], Image.BILINEAR)).astype(np.float32) / 255
        from PIL import Image
        n = d = None
        try:
            n = same(bumps) if bumps else None
            d = same(dark)[..., 0] if dark else None
        except PakError as e:
            self.note(f"bumps of {(bumps or dark)[1]}: {e}")
        if d is not None and d.mean() < .35:    # all of it dark: then it holds something else
            d = None
        return worked_in(np.asarray(px), n, d)

    def finish(self):
        """All textures in the size the room allows. Afterwards nothing can be added"""
        there = sorted((t for t in self.textures.values() if t), key=lambda t: t.number)
        pool = ThreadPoolExecutor(min(4, os.cpu_count() or 1))
        work = [t for t in there if t.bumps or t.dark]
        for t, px in zip(work, pool.map(lambda t: self.carved(t.px, t.bumps, t.dark), work)):
            t.px, t.bumps, t.dark = px, None, None
        of = {}
        for ref, (n, data) in self.materials.items():
            of[n] = struct.unpack_from("<h", data)[0]
        uses, known = [[] for _ in there], {}
        for near, *_, matrix, use, _, _ in self.placed:
            if near not in known:
                known[near] = spans(next(v[3] for v in self.meshes.values() if v[0] == near))
            big = abs(np.linalg.det(matrix[:3, :3])) ** (1 / 3)
            for m, (area, wide) in zip(use, known[near]):
                if of.get(m, -1) >= 0:
                    uses[of[m]].append((area * big * big, wide * big))
        for m, area, wide in self.worn:         # figures, meadows and what is held in a hand
            if of.get(m, -1) >= 0:
                uses[of[m]].append((area, wide))
        def together(u):                        # the same surface in many places counts as one large one
            out = {}
            for area, wide in u:
                k = round(np.log2(max(wide, .01)))
                a, b = out.get(k, (0, 0))
                out[k] = a + area, b + area * wide
            return [(a, b / a) for a, b in out.values() if a > 0] or [(4e4, 60)]
        wants = [(lost, min(max(64, t.most), self.finest), max(t.least, 64 if t.form == 2 else 0), together(u)) for t, u, lost in zip(there, uses, pool.map(lambda t: loss(t.px), there))]

        def made(x):
            t, size = x
            if t.data is None or t.size != size:
                t.size, t.data = picture(t.px, size, t.form, self.squeeze)
            if t.day:
                return
            big = max(t.px.shape[:2])
            if not self.squeeze or big < max(256, t.size * 1.5):
                t.fine = None
            elif t.fine is None:
                t.fine = picture(t.px, min(2 * FINEST, big), t.form, True)
            if t.fine and t.fine[0] <= t.size:
                t.fine = None
        list(pool.map(made, zip(there, shared(wants, self.room, self.squeeze))))
        days = {id(t.day): t for t in there if t.day and not isinstance(t.day[0], bytes)}
        for t in days.values():                 # the two that take turns have the same list
            t.day[:] = pool.map(lambda px: picture(px, t.size, t.form, True)[1], list(t.day))
        pool.shutdown()
        return there

    def looks(self, ref):
        """The material with the blending it needs here, or None"""
        if ref not in self.known:
            self.known[ref] = self._looks(ref)
        return self.known[ref]

    def _looks(self, ref):
        try:
            m = material(self.loader, *ref) if ref and ref[0] else None
        except PakError:
            return None
        if m and m.blend == "masked" and m.texture and m.texture[0] and self.solid(m.texture) and self.stencil(m.texture) is None:
            m.blend = "opaque"
        return m

    def material(self, ref, size=0):
        """size: of its texture, if it is seen from closer than others"""
        if ref not in self.materials:
            m, tex, colour, flags = None, -1, 0xB4B4B4, GUESSED
            if ref and ref[0]:
                try:
                    m = material(self.loader, *ref)
                except PakError as e:
                    self.note(f"material {ref[1]}: {e}")
            other = self.instead.get(ref[1].lower()) if ref else None
            blend = m.blend if m else "opaque"
            if isinstance(other, tuple):
                colour, flags = other[0] << 16 | other[1] << 8 | other[2], 0
            elif other:
                tex, colour, flags = self.texture((other, other.rsplit("/", 1)[-1].split(".")[0]), blend, size), 0xFFFFFF, 0
            elif m:
                if m.white and m.iris and blend == "opaque":
                    tex, m.texture, m.colour = self.eye(ref, m), None, None
                if m.texture and m.texture[0]:
                    if blend == "masked" and self.solid(m.texture):
                        px = self.stencil(m.texture)
                        blend = "opaque" if px is None else blend
                        tex = -1 if px is None else self.painted(("cut", *m.texture), px, "masked", size)
                    tex, colour, flags = self.texture(m.texture, blend, size, m.bumps, m.dark) if tex < 0 else tex, 0xFFFFFF, 0
                if tex >= 0 and m.texture and self.covers(m):
                    tex = -1
                if m.colour:
                    c = [int(255 * min(1, max(0, v)) ** (1 / 2.2)) for v in m.colour]
                    colour, flags = c[0] << 16 | c[1] << 8 | c[2], 0
                if tex < 0:                     # worked out from how it is calculated, if that is still there
                    seen = look(self.loader, *ref)
                    if seen:
                        c, flags = screen(seen[0]), 0
                        if c.shape[0] > 1:
                            tex, colour = self.painted(ref, np.concatenate([c, np.full((*c.shape[:2], 1), 255, np.uint8)], 2), "opaque", size, m.bumps, m.dark), 0xFFFFFF
                        else:
                            colour = int(c[0, 0, 0]) << 16 | int(c[0, 0, 1]) << 8 | int(c[0, 0, 2])
                    elif not m.colour:
                        guess = by_name(ref[1])
                        colour, flags = (0x38424C if any(w in ref[1].lower() for w in ("glass", "window", "floorwin")) else 0xB4B4B4), GUESSED
                        if guess:
                            c = screen(np.array(guess))
                            colour = int(c[0]) << 16 | int(c[1]) << 8 | int(c[2])
                        self.note(f"material {ref[1]}: its colour is calculated and not in the data, {'guessed by its name' if guess else 'grey instead'}")
            if self.photos and tex < 0 and blend == "alpha" and ref and "glass" in ref[1].lower():         # from outside, by day, glass is a dark mirror
                blend, colour, flags = "opaque", 0x2A323A, 0
            flags |= (UNLIT if m and m.unlit else 0) | (BOTH if not m or m.both else 0) | {"masked": MASKED, "alpha": ALPHA, "add": ADD}.get(blend, 0)
            data = P("<hHI", tex, flags, colour)
            self.materials[ref] = next((v for v in self.materials.values() if v[1] == data), (len({v[0] for v in self.materials.values()}), data))
        return self.materials[ref][0]

    def eye(self, ref, m, size=128, wide=.33):
        """The ring in the middle of the ball. The material does this while it draws; wide: how much of the ball it is. Number of the texture, -1 if it cannot be read"""
        from PIL import Image
        try:
            ball, ring = (np.asarray(texture(self.loader, *t, most=512).image(512))[..., :3].astype(np.uint8) for t in (m.white, m.iris))
        except PakError:
            return -1
        ball = np.asarray(Image.fromarray(ball).resize((size, size), Image.BOX)).astype(np.float32)
        ball = ball * .6 + ball.mean(2, keepdims=True) * .4       # the edge is red inside the head, and light makes it paler
        k = round(size * wide)
        ring = np.asarray(Image.fromarray(ring).resize((k, k), Image.BOX)).astype(np.float32)
        y, x = np.mgrid[:k, :k]
        off = np.hypot(x - (k - 1) / 2, y - (k - 1) / 2) / (k / 2)
        ring = ring + 22 * (off > .35)[..., None] * np.array((1.1, .8, .5), np.float32)
        a = np.clip((.97 - off) * k / 4, 0, 1)[..., None]
        b = (size - k) // 2
        ball[b:b + k, b:b + k] = ball[b:b + k, b:b + k] * (1 - a) + ring * (.75 + .25 * np.clip((.9 - off) * 5, 0, 1))[..., None] * a
        i = b + int(k * .62), b + int(k * .30)
        ball[i[1]:i[1] + 3, i[0]:i[0] + 3] = 235                # the light that shows that it is wet
        return self.painted(("eye", *ref), np.concatenate([ball, np.full((size, size, 1), 255)], 2).clip(0, 255).astype(np.uint8), "opaque", size)

    def covers(self, m):
        """Sorts out what the colour of a material with a picture is for. True if it is all there is to see"""
        if m.colour and max(m.colour) < .004:   # black over a picture would leave nothing of it: this is something that is added
            m.colour = None
        return bool(m.colour) and max(m.colour) > .02 and self.darkness(m.texture) < .006         # paint, and the picture only says where there is none

    def darkness(self, ref):
        """How bright a texture is in the middle, as light"""
        try:
            return float(((np.asarray(texture(self.loader, *ref).image(64))[..., :3] / 255.0) ** 2.2).mean())
        except PakError:
            return 1.0

    def painted(self, ref, px, blend, size=0, bumps=None, dark=None):
        """A picture made here as a texture"""
        form = {"opaque": 0, "masked": 2}.get(blend, 1)
        key = ("made", *ref, form)
        if key not in self.textures:
            if bumps or dark:
                from PIL import Image
                px = np.asarray(Image.fromarray(px).resize((FINEST, FINEST), Image.BICUBIC)) if len(px) < FINEST else px
            self.textures[key] = Picture(self.count(), form, px, max(px.shape[:2]), size, bumps=bumps, dark=dark)
        return self.textures[key].number

    def sprite(self, ref, moment=0.0):
        """A material for particles or for what lies on a surface: see-through, its brightness comes from elsewhere. Its number, or -1"""
        if ("sprite", *ref) not in self.materials:
            m, size = material(self.loader, *ref), 128
            seen = look(self.loader, *ref, size, moment)
            c, thick = seen if seen else (np.ones((1, 1, 3), np.float32), np.ones((1, 1, 1), np.float32))
            if not seen or c.shape[0] == 1 and thick.shape[0] == 1 and (thick.mean() > .9 or thick.mean() < .02):
                try:
                    if any(w in ref[1].lower() for w in ("distort", "refract")):
                        return -1               # bends what is behind it: not possible here
                    if m.texture and m.texture[0]:
                        px = np.asarray(texture(self.loader, *m.texture).image(size * 2)).astype(np.float32) / 255
                        c, thick = px[..., :3] ** 2.2, px[..., 3:] if np.ptp(px[..., 3]) > .1 else px[..., :3].max(2, keepdims=True)
                    else:                       # nothing is known of it: a soft spot
                        y, x = np.mgrid[-1:1:32j, -1:1:32j]
                        thick = np.clip(1 - np.sqrt(x * x + y * y), 0, 1)[..., None] ** 1.5
                except PakError as e:
                    self.note(f"texture {m.texture[1]}: {e}")
                    return -1
            n = max(c.shape[0], thick.shape[0])
            c, thick = (np.broadcast_to(v, (n, n, v.shape[2])) for v in (c, thick))
            if n > 1 and np.ptp(thick) < .02 and np.ptp(c.max(2)) > .05:      # black is what is not there
                top = c.max(2, keepdims=True)
                thick = np.clip(top, 0, 1) ** (1 / 1.6)
                c = c / np.maximum(top, 1e-3)
            data = P("<hHI", self.painted(ref, np.concatenate([screen(c), (thick * 255 + .5).astype(np.uint8)], 2), "alpha", size), UNLIT | BOTH | (ADD if m.blend == "add" else ALPHA), 0xFFFFFF)
            self.materials["sprite", *ref] = next((v for v in self.materials.values() if v[1] == data), (len({v[0] for v in self.materials.values()}), data))
        return self.materials["sprite", *ref][0]

    def sign(self, ref):
        """A picture above everything: always see-through, never lit. Its number as a material, or -1"""
        t = self.texture(ref, "alpha")
        if t < 0:
            return -1
        data = P("<hHI", t, UNLIT | BOTH | ALPHA, 0xFFFFFF)
        self.materials["sign", *ref] = next((v for v in self.materials.values() if v[1] == data), (len({v[0] for v in self.materials.values()}), data))
        return self.materials["sign", *ref][0]

    # -------------------------------------------------------------- models
    @staticmethod
    def surface(m) -> tuple[bytes, list[int]]:
        """Points and bands. The material of each part stands with the place, as it can differ there."""
        if len(m.points) > 65000:
            raise PakError(f"{m.name}: {len(m.points)} points are too many")
        out = P("<I", len(m.points)) + np.asarray(m.points, "<f4").tobytes() + np.asarray(m.uv, "<f4").tobytes()
        n = np.zeros((len(m.points), 4), np.int8)
        n[:, :3] = np.clip(np.round(m.normals * 127), -127, 127)
        out += n.tobytes()
        parts, use = b"", []
        for number, tris in m.parts:
            bands = strips(tris)
            words = np.array([w for s in bands for w in (*s, 0xFFFF)], "<u2").tobytes()
            words += b"\xff" * (-len(words) % 4)     # an empty band
            parts += P("<I", len(words) // 2) + words
            use.append(number)
        return out + P("<I", len(use)) + parts, use

    def leaves(self, m):
        look = [self.looks(m.materials[i]) if i < len(m.materials) else None for i, _ in m.parts]
        return {i for i, x in enumerate(look) if x and x.blend == "masked"}

    def weld(self, m, round_=False):
        look = [self.looks(m.materials[i]) if i < len(m.materials) else None for i, _ in m.parts]
        return welded(m, {i for i, x in enumerate(look) if not x or not (x.texture and x.texture[0])} if not self.instead else (), round_)

    def mesh(self, ref, m, most):
        """One model with at most so many triangles, from the game's own simpler version if it has one near that."""
        key = ref, most
        if key not in self.meshes:
            count = lambda x: sum(len(t) for _, t in x.parts)
            levels = m if isinstance(m, list) else [m]
            i = next((i for i, x in enumerate(levels) if count(x) <= most), len(levels))
            fit = levels[i] if i < len(levels) else None
            if fit is None or i and count(fit) < most * .5:
                x = levels[i - 1]
                if count(x) > 8000 and most < 2000:     # the long way only once for all its sizes
                    if (ref, i) not in self.halfway:
                        self.halfway[ref, i] = shrunk(x, 4000, True, self.leaves(x))
                    x = self.halfway[ref, i]
                fit = shrunk(x, most, True, self.leaves(x))
            fit = self.weld(fit)
            same = next((v for k, v in self.meshes.items() if k[0] == ref and count(v[3]) == count(fit)), None)
            self.meshes[key] = same or (len({id(v) for v in self.meshes.values()}), *self.surface(fit), fit)
        return self.meshes[key]

    def stand(self, ref, levels, matrix, materials, across, whole_=False, lit=None, flat=False):
        """Puts a model somewhere and gives back the version for near. across: how large it is there. whole_: only the first piece says how far it is seen"""
        # far away a thing needs few triangles, and small things are not seen at all
        m, most = levels[0], int(min(self.most, 30 * 2 ** (np.ceil(2 * np.log2(max(across * .8 / 30, 1))) / 2)))      # in steps, so that many places share one version
        seen, far = across * 18 + 800, across * 1.5 + 300
        a = self.mesh(ref, levels, most if not flat else 10 ** 6)
        n = sum(len(x) for _, x in a[3].parts)
        lit = self.shone(ref, m, lit, matrix)
        if lit:
            a = self.often(ref, most, a, lit, matrix)

        def uses(x):
            refs = [materials[i] if i < len(materials) and materials[i] else (m.materials[i] if i < len(m.materials) else None) for i in x[2]]
            out = [self.material(r) for r in refs]
            if whole_ and x is a:               # may be held in a hand, or be picked up and turned about
                self.worn += [(n, area * 30, wide) for n, (area, wide) in zip(out, spans(x[3]))]
            return out
        scale = float(np.linalg.norm(matrix[:3, :3], axis=0).max())
        if flat:                                # has only what it needs, from everywhere
            self.glow(lit, a, a, a)
            use = uses(a)
            self.placed.append((a[0], a[0], a[0], 1e5, seen, matrix, use, use, use))
            return a[3]
        if across > 1800 and n > 120 and scale > 0:
            wide = 1100 / 2 ** (np.round(2 * np.log2(scale)) / 2)
            if (ref, most, wide) not in self.pieces:
                self.pieces[ref, most, wide] = split(a[3], wide)
            for i, x in enumerate(self.pieces[ref, most, wide]):
                size = float(np.linalg.norm(np.ptp(x.points, axis=0))) * scale
                k = sum(len(t) for _, t in x.parts)
                near = self.mesh((ref, wide, i), x, k)
                less = self.mesh((ref, wide, i), x, max(12, k // 3)) if k > 40 else near
                least = self.mesh((ref, wide, i), x, k // 9) if k > 300 else less
                self.glow(lit, near, less, least)
                self.placed.append((near[0], less[0], least[0], size * 1.5 + 500, -2 if whole_ and i else seen, matrix, uses(near), uses(less), uses(least)))
            return a[3]
        b = self.mesh(ref, levels, max(12, n // (3 if across > 800 else 5))) if n > 40 else a
        k = sum(len(x) for _, x in b[3].parts)
        c = self.mesh(ref, levels, k // 3) if k > 60 else b         # three times as far away, or sooner where there is a lot to be seen
        self.glow(lit, a, b, c)
        self.placed.append((a[0], b[0], c[0], far, seen, matrix, uses(a), uses(b), uses(c)))
        return a[3]

    def shone(self, ref, m, lit, matrix):
        """What is known of the light on a model at one place: (name, places on it, how bright each is)"""
        if not lit or m.light is None or len(m.light) != len(m.points):
            return None
        if ref not in self.spread:
            self.spread[ref] = baked.spread(m, m.light)
        at = self.spread[ref]
        try:
            if not at:
                return None
            light, sun = lit[0].at(lit[1], at[2])
            top = np.zeros(len(light))
            if lit[0].sun:
                n = at[1] @ np.linalg.inv(matrix[:3, :3])
                top = np.maximum(-(n @ lit[0].sun[1]) / np.maximum(np.linalg.norm(n, axis=1), 1e-9), 0) * lit[0].sun[2]
            return ref, at, light, sun * top, top
        except PakError as e:
            self.note(f"light on {m.name}: {e}")
            return None

    def often(self, ref, most, a, lit, matrix):
        """A model with more points, where a large side has light and shadow on it and nothing between its corners to show them"""
        scale, f, n = float(np.linalg.norm(matrix[:3, :3], axis=0).max()), (lit[2] + lit[3]) ** (1 / 2.2), sum(len(x) for _, x in a[3].parts)
        if n > 200 or not scale > 0 or f.std() < .12 * f.mean():
            return a
        key = (ref, "often", most), round(float(np.log2(scale)) * 2)
        if key not in self.meshes:
            x = baked.finer(a[3], 260 / 2 ** (key[1] / 2))
            k = sum(len(t) for _, t in x.parts)
            self.meshes[key] = a if k == n or k > n + 500 else (len({id(v) for v in self.meshes.values()}), *self.surface(x), x)
        return self.meshes[key]

    def glow(self, lit, *versions):
        if lit:
            out = []
            for x in versions:
                k = lit[0], x[0]
                if k not in self.around:
                    self.around[k] = baked.nearest(lit[1], x[3])
                out.append([v[self.around[k]].mean(1) for v in lit[2:]])
            self.lights[len(self.placed)] = lit[1][3], out

    def chain(self, ref, levels):
        """Simpler versions of a large model that is bent another way at each place: made once, before it is bent"""
        if ref not in self.chains:
            out, n = list(levels), sum(len(t) for _, t in levels[-1].parts)
            if n > 2000:
                x = self.weld(levels[-1])
                for k in (1400, 960, 678, 480, 320, 226, 135, 60):
                    x = shrunk(x, k, True, self.leaves(x))
                    out.append(x)
            self.chains[ref] = out
        return self.chains[ref]

    def paint(self, m, number):
        """The colour of a part of a model and how thick it is, as light; both as pictures"""
        ref = m.materials[number] if number < len(m.materials) else None
        seen = look(self.loader, *ref) if ref and ref[0] else None
        if seen:
            return seen
        flat, full = (lambda c: np.array(c, np.float32).reshape(1, 1, 3)), np.ones((1, 1, 1), np.float32)
        q = self.looks(ref)
        if q and q.blend == "alpha" and "glass" in ref[1].lower() and not (q.texture and q.texture[0]):
            return flat((.035, .045, .06)), full
        if q and q.texture and q.texture[0] and not self.covers(q):
            try:
                px = self.stencil(q.texture) if q.blend == "masked" and self.solid(q.texture) else None
                px = np.asarray(px if px is not None else texture(self.loader, *q.texture).image(256)).astype(np.float32) / 255
                c = px[..., :3] ** 2.2
                if q.colour and np.ptp(px[..., :3].mean((0, 1))) < .08:      # a grey picture gets its colour elsewhere
                    c = c * np.array(q.colour[:3], np.float32)
                return c, px[..., 3:] if q.blend == "masked" else full
            except PakError:
                pass
        return flat(q.colour if q and q.colour else (by_name(ref[1]) if ref and ref[0] else None) or (.45,) * 3), full

    def grow(self, things, many, copies):
        """Small things that stand there by the thousand become pictures. Gives back what is left"""
        fields, total = {}, 0
        for (actor, mesh, of), n in many.items():
            if n <= 2 * copies:
                continue
            try:
                m = static_mesh(self.loader, *mesh)
            except PakError:
                continue
            m = m[0] if isinstance(m, list) else m
            at = np.array([t.matrix for t in things if (t.actor, t.mesh, t.level) == (actor, mesh, of)])
            if len(m.points) and max(np.ptp(m.points, 0)) * np.median(np.linalg.norm(at[:, :3, 0], axis=1)) < 400:
                fields[actor, mesh, of] = m, at
                total += n
        for (actor, mesh, of), (m, at) in fields.items():
            while len(self.fields) <= of:
                self.fields.append(len(self.meadows))
            px, half, tall, sink = portrait(m, lambda i, m=m: self.paint(m, i))
            if not (px[..., 3] > .5).any():
                self.note(f"{mesh[1]}: nothing to be seen of it from the side")
                continue
            px = np.concatenate([screen(px[..., :3]), (px[..., 3:] * 255 + .5).astype(np.uint8)], 2)
            data = P("<hHI", self.painted(("meadow", *mesh), px, "masked", 128), MASKED | BOTH, 0xFFFFFF)
            self.materials["meadow", *mesh] = next((v for v in self.materials.values() if v[1] == data), (len({v[0] for v in self.materials.values()}), data))
            share = min(1.0, MOST_PLACES / total)
            self.meadows.append(meadow(self.materials["meadow", *mesh][0], half, tall, sink, at, share))
            self.note(f"{actor}: {len(at)} of {mesh[1]} as pictures" + (f", {share:.0%} of them" if share < 1 else ""))
        return [t for t in things if (t.actor, t.mesh, t.level) not in fields], Counter({k: n for k, n in many.items() if k not in fields})

    def reaches(self, t, centre, radius):
        """Whether a thing is in the part that is wanted, or large enough to be seen from there. Told without reading all of it"""
        if t.mesh not in self.extents:
            try:
                self.extents[t.mesh] = extent(self.loader, *t.mesh)
            except PakError:
                self.extents[t.mesh] = None
            self.loader.packages.pop(t.mesh[0], None)       # read again if it is wanted: all of them together are too much
        e = self.extents[t.mesh]
        if e is None:
            return True
        low, high = corners_of(e, t.matrix)
        away = np.linalg.norm(np.maximum(np.maximum(low[:2] - centre[:2], centre[:2] - high[:2]), 0)) - radius
        return away <= 0 or away < 12000 and (high - low)[2] > max(250, away * .03) or away < FAR and (high - low)[2] > max(300, away * .035) and max((high - low)[:2]) > 700

    def add_level(self, path, centre=None, radius=0.0, cell=50.0, leave=(), copies=0, photos=False, limit=0):
        """centre, radius: only what stands there. The middle for walking is the start of the game or the centre. leave: names of actors that are added in another way. copies: at most so many of each kind of grass and the like"""
        near = None if not radius else lambda m: np.linalg.norm(m[:2, 3] - centre[:2]) < radius + (FAR if photos else 8000)
        things, extra = level(self.loader, path, near)
        for s, n in Counter(re.sub(r"_?N?\d+(_\d+)*(?=:)", "", s) for s in extra["left out"]).items():
            self.note(f"left out: {s}" + (f" ({n} times)" if n > 1 else ""))
        self.levels, self.suns = extra["levels"], extra["suns"]
        light = next((x for x, (_, _, on) in zip(self.suns, self.levels) if x and on), None) or extra["light"]
        if light:
            self.light = light[:2]
        if extra["start"] is not None:
            self.start = extra["start"]
        self.points = extra["points"]
        self.lamps = [x for x in extra.get("lamps", []) if not radius or np.linalg.norm(x[0][:2] - centre[:2]) < radius + 3000]
        if centre is not None:
            self.lamps.sort(key=lambda x: np.linalg.norm(x[0][:2] - centre[:2]))
        self.lamps = self.lamps[:400]
        known, solid, found = {}, [], []
        if copies:
            many = Counter((t.actor, t.mesh, t.level) for t in things if t.mesh)
            taken = Counter()
            things, many = self.grow(things, many, copies)

            def stays(t):
                k = t.actor, t.mesh, t.level
                taken[k] += 1
                return many[k] <= copies or taken[k] * copies // many[k] > (taken[k] - 1) * copies // many[k]
            things = [t for t in things if stays(t)]
            for (a, m, _), n in many.items():
                if n > copies:
                    self.note(f"{a}: {copies} of {n} copies of {m[1]}")
        for t in things:
            if t.level >= len(self.begins):
                self.begins += [len(self.placed)] * (t.level + 1 - len(self.begins))
            if t.actor in leave or (t.level, t.actor) in leave:
                continue
            try:
                if photos and radius and t.mesh and not t.bend and not self.reaches(t, centre, radius):
                    continue
                if t.ground is not None:
                    levels, ref = [t.ground], ("ground", id(t))
                elif t.mesh not in known:
                    known[t.mesh] = levels = static_mesh(self.loader, *t.mesh)
                    ref = t.mesh
                    if photos or limit:         # only what is needed of it: all the files together are too much for the memory
                        self.loader.packages.pop(t.mesh[0], None)
                    if photos:
                        known[t.mesh] = levels = [slim(m) for m in needed(levels)]
                else:
                    levels, ref = known[t.mesh], t.mesh
                if t.bend:
                    levels, ref = [bent(x, *t.bend) for x in self.chain(t.mesh, levels)], ("bent", id(t))
            except PakError as e:
                self.note(f"left out: {t.actor}: {e}")
                continue
            if not len(levels[0].points):
                continue
            low, high = corners_of(levels[0], t.matrix)
            if radius and np.linalg.norm(np.maximum(np.maximum(low[:2] - centre[:2], centre[:2] - high[:2]), 0)) > radius + (FAR if photos else 0):
                continue
            found.append(Thing(t, levels, ref, low, high))
            self.triangles += size_of(levels[0])
            if limit and self.triangles > limit:            # known already: this way it will not do
                return
        if radius and photos:
            self.haze = 6000.0, 110000.0, FAR * 1.2
            self.photos = True
            self.room -= 570_000                # the console loads larger versions of what is near, and keeps room for them
            maker = Rebuilt(self, found, centre, radius)
            found = maker.run()
            solid += maker.solid
        for x in found:
            t, first = x.t, len(self.placed)
            try:
                solid.append((self.stand(x.ref, x.levels, t.matrix, t.materials, float(np.linalg.norm(x.high - x.low)), lit=t.lit, flat=x.kind == "ground"), t.matrix))
                for i in range(first, len(self.placed) if self.photos and x.kind != "ground" else 0):
                    maker.light_of(i)
            except PakError as e:
                self.note(f"left out: {t.actor}: {e}")
        if self.photos:
            maker.enlighten()
            del maker
            size = {v[0]: len(v[3].points) for v in self.meshes.values()}
            for i, (near, far, least, when, seen, matrix, *use) in enumerate(self.placed):
                if i in self.open and i not in self.near and near != far and size[near] > 200:     # the finest of these is read when somebody comes
                    light = self.open[i]
                    self.near[i] = near, use[0], light[0]
                    self.placed[i] = far, far, least, when, seen, matrix, use[1], use[1], use[2]
                    self.open[i] = [light[1], light[1], light[2]]
        if radius:
            self.grid = ground_plan(solid, centre, radius, cell)

    def add_figure(self, path, moves, most=1400, fps=15.0, whole_moves=False, like=-1):
        """like: number of a figure with the same bones whose movements it does. moves: packages of movements, the first for standing, the second for walking; or any, which then stay as long as they are"""
        m, s = skeletal_mesh(self.loader, path)
        if len(s.names) > 255:
            raise PakError(f"{m.name}: {len(s.names)} bones are too many")
        rest = whole(matrices(s.turn, s.move, s.size), s.parents)
        out, look = b"", [self.looks(m.materials[i]) if i < len(m.materials) else None for i, _ in m.parts]
        kinds = {i: x for (i, _), x in zip(m.parts, look)}
        m = clear_eyes(m, kinds)
        m = visible(m, {i for i, (k, _) in enumerate(m.parts) if kinds[k] and kinds[k].blend == "opaque" and not hairy(m, k)}, stays=eyes_of(m, kinds))
        limbs, head = limbs_of(s.names, s.parents, rest)
        shape = m.points
        if head >= 0:                           # faces: three times as large while choosing which triangles stay
            on = np.zeros(len(s.names), bool)
            for b in range(len(s.names)):
                on[b] = b == head or s.parents[b] >= 0 and on[s.parents[b]]
            shape = m.points + (m.points - rest[head][:3, 3]) * 2 * (m.weights * on[m.bones]).sum(1, keepdims=True)
        for low, high in eye_boxes(m, kinds):   # and what is around the eyes even more
            mid = (low + high) / 2
            shape = shape + (m.points - mid) * 9 * np.exp(-((m.points - mid) ** 2).sum(1, keepdims=True) / 2.4 ** 2)
        flat = False
        for k in (int(most * 3), most, most // 5):       # from very near, near and far
            x = shrunk(m, int(k * .7) if flat and k == most else k, True, shape=shape)
            x = self.weld(x, k < most or flat)
            flat = k > most and len(x.points) > 1.8 * sum(len(t) for _, t in x.parts)      # every side with an edge of its own: only from very near
            data, use = self.surface(x)
            w = np.floor(x.weights * 255 + .5).astype(np.int64)
            w[:, 0] += 255 - w.sum(1)
            out += data + P("<" + "I" * len(use), *(self.material(x.materials[i] if i < len(x.materials) else None, 128) for i in use))
            if k == most:
                self.worn += [(self.material(x.materials[i] if i < len(x.materials) else None), area * 60, wide) for i, (area, wide) in zip(use, spans(x))]      # looked at from nearby all the time
            out += np.asarray(x.bones, np.uint8).tobytes() + w.astype(np.uint8).tobytes()
        out += P("<I", len(s.names)) + s.parents.astype("<i2").tobytes() + b"\0" * (len(s.names) % 2 * 2) + np.linalg.inv(rest)[:, :3].astype("<f4").tobytes() + s.size.astype("<f4").tobytes()
        if like >= 0 and self.bones_of[like] == s.names:
            moves = None
            out += P("<I", 1 << 16 | like)
        else:
            out += P("<I", max(1, len(moves)))
        if moves == []:                           # stands as it was made
            out += clip(fps, s.turn[None], s.move[None])
        new = {}
        for i, path in enumerate(moves or []):
            a = movement(self.loader, path)
            names = self._names_for(path, s)
            turn, move = poses(a, s, names, fps)
            real = len(turn) / a.seconds if a.seconds else fps
            if not whole_moves:
                turn, move = cycle(turn, move, s.parents, *((.7, 2.2) if i else (2, 6)), real)
            flip = np.cumprod(np.where((turn[1:] * turn[:-1]).sum(-1, keepdims=True) < 0, -1, 1), 0)        # neighbours on the same side
            turn = np.concatenate([turn[:1], turn[1:] * flip]) if len(turn) > 1 else turn
            data = clip(real, turn, move)
            if data in self.clips:              # another figure with the same bones moves like that already
                out += P("<I", 1 << 31 | self.clips[data][0] << 16 | self.clips[data][1])
            else:
                new.setdefault(data, (len(self.figures), i))
                out += data
        self.bones_of.append(s.names)
        self.clips.update(new)
        self.figures.append(out + b"".join(P("<i3f", b, *v) for b, v in limbs) + P("<f", front(limbs, rest)))

    def _names_for(self, path, s):
        l = self.loader.load(path)
        for i, imp in enumerate(l.package.imports, 1):
            if imp.kind == "Skeleton":
                up = l.package.imports[-imp.outer - 1].name if imp.outer < 0 else ""
                if file := self.loader.find(up):
                    return skeleton(self.loader, file).names
        self.note(f"{path}: its skeleton is not in the files, bones taken in order")
        return s.names

    def add_sound(self, path):
        _, ogg, values = sound(self.loader, path)
        rate, seconds = min(22050, values.get("SampleRate", 22050) or 22050), values.get("Duration", 0) or 0
        if seconds * rate > LONGEST:            # the sound chip counts to 65535: rather a little duller than cut off
            rate = max(8000 if seconds * 8000 <= LONGEST else 11025, min(rate, int(LONGEST / seconds)))
        v = samples(ogg, rate)
        if len(v) > LONGEST:                    # the sound chip counts to 65535
            name = f"{zlib.crc32(path.encode()):08X}"
            if name not in self.music:
                self.music[name] = tune(ogg)
            self.tunes.append((LONGEST / rate, len(v) / rate, name))
        else:
            self.tunes.append((len(v) / rate, len(v) / rate, ""))
        v = v[:LONGEST].astype(float)
        fade = min(len(v), 200)
        v[len(v) - fade:] *= np.linspace(1, 0, fade)
        self.sounds.append((rate, adpcm(np.append(v, np.zeros(-len(v) % 64)))))

    # ---------------------------------------------------------------- file
    def lighter(self) -> None:
        """Takes the finest version away from everything that is always in memory, and what nobody needs then"""
        for i, (near, far, least, when, seen, matrix, *use) in enumerate(self.placed):
            if near != far:
                self.placed[i] = far, far, least, when, seen, matrix, use[1], use[1], use[2]
                if i in self.lights:
                    light, out = self.lights[i]
                    self.lights[i] = light, [out[1], out[1], out[2]]
                if i in self.open:
                    self.open[i] = [self.open[i][1], self.open[i][1], self.open[i][2]]
        new = {n: i for i, n in enumerate(sorted({n for x in self.placed for n in x[:3]} | {v[0] for v in self.near.values()}))}
        self.near = {i: (new[v[0]], *v[1:]) for i, v in self.near.items()}
        self.placed = [(*(new[n] for n in x[:3]), *x[3:]) for x in self.placed]
        self.meshes = {k: (new[v[0]], *v[1:]) for k, v in self.meshes.items() if v[0] in new}

    def write(self, most=0) -> bytes:
        """The whole file, or nothing if more than this would have to be in memory"""
        there = [t for t in self.textures.values() if t]
        meshes_ = {v[0]: v[1] for v in self.meshes.values()}
        only = {v[0] for v in self.near.values()} - {n for x in self.placed for n in x[:3]}       # these stay on the disc
        new = {n: i for i, n in enumerate(sorted(set(meshes_) - only))}
        meshes = [(i, meshes_[n]) for n, i in new.items()]
        looks = sorted({v for v in self.materials.values()})
        plan, low, cell = self.grid if self.grid else (np.zeros((0, 0), "<i2"), (0, 0), 1)
        head = P("<4s9I3f", b"PRS9", len(there), len(looks), len(meshes), len(self.placed), len(self.figures), len(self.sounds), len(self.lamps), plan.shape[1], plan.shape[0], low[0], low[1], cell)
        d = np.array(self.light[0], float)
        head += P("<fff", *(d / np.linalg.norm(d))) + P("<fff", *self.light[1]) + self.start[:3].astype("<f4").tobytes() + P("<3f", *self.haze)
        body = b"".join(m for _, m in looks) + b"".join(d for _, d in meshes)
        body = [body]
        norm = baked.usual([(area, *v[0][:2]) for area, v in self.lights.values()]) if self.lights else 1
        bits = lambda v: np.append(v, np.zeros(len(v) % 2, np.uint16)).astype("<u2").tobytes()       # noqa: E731
        more, holes = [], []                    # what stays on the disc until somebody is near, and where in the file it says so
        size = len(body[0])
        for i, (near, far, least, when, seen, matrix, *use) in enumerate(self.placed):
            one = P("<IIIff", new[near], new[far], new[least], when, seen) + matrix[:3].astype("<f4").tobytes() + P("<III", *map(len, use)) + b"".join(P(f"<{len(x)}I", *x) for x in use)
            light, sun = b"", b""
            if i in self.open:
                light, sun = b"".join(baked.packed(v) for v, _ in self.open[i]), b"".join(bits(v) for _, v in self.open[i])
            elif i in self.lights:
                light = b"".join(baked.packed(baked.steps(*v, norm)) for v in self.lights[i][1])
            one += P("<II", len(light), len(sun)) + light + sun + b"\0" * 8
            if i in self.near:
                n, used, *lights = self.near[i]
                more.append(meshes_[n] + P(f"<I{len(used)}I", len(used), *used) + (P("<I", 1) + baked.packed(lights[0][0]) + bits(lights[0][1]) if lights else P("<I", 0)))
                holes.append(size + len(one) - 8)
            body.append(one)
            size += len(one)
        body = b"".join(body) + b"".join(self.figures)
        for rate, data in self.sounds:
            body += P("<II", rate, len(data))
        body += plan.astype("<i2").tobytes()
        body += b"\0" * (-len(body) % 4)
        for place, colour, reach in self.lamps:
            body += P("<3fIf", *place, sum(int(255 * min(1, max(0, c))) << k for c, k in zip(colour, (16, 8, 0))), reach)
        body += P("<I", len(self.meadows)) + b"".join(self.meadows)
        at = len(head) + len(body) + 20 * len(there) + 4 * len(self.sounds)
        at += -at % 32
        self.core = at                          # textures and sounds behind it go straight to their chips
        if most and at > most:
            return b""
        table, blob, all_ = [], bytearray(), self.finish()
        for t in all_:
            table.append([t.form | self.squeeze << 2 | (1 + t.turn << 3 if t.day else 0), t.size, at + len(blob), 0, 0])
            blob += t.data
        sounds = b""
        for _, data in self.sounds:
            sounds += P("<I", at + len(blob))
            blob += data + b"\0" * (-len(data) % 32)
        for t, row in zip(all_, table):         # what is only read when somebody comes close, each from the beginning of a sector of the disc
            if t.fine:
                blob += b"\0" * (-(at + len(blob)) % 2048)
                row[3:] = t.fine[0], at + len(blob)
                blob += t.fine[1]
        days = {}
        for t, row in zip(all_, table):
            if t.day:
                if id(t.day) not in days:       # the two that take turns have the same pictures
                    blob += b"\0" * (-(at + len(blob)) % 2048)
                    days[id(t.day)] = at + len(blob)
                    for data in t.day:
                        blob += data + b"\0" * (-len(data) % 2048)
                row[3:] = len(t.day), days[id(t.day)]
        table, body = b"".join(P("<5I", *row) for row in table), bytearray(body)
        for where, data in zip(holes, more):
            blob += b"\0" * (-(at + len(blob)) % 2048)
            struct.pack_into("<II", body, where, at + len(blob), len(data))
            blob += data
        blob += b"\0" * (-(at + len(blob)) % 2048)
        out = head + table + sounds + body
        return out + b"\0" * (at - len(out)) + blob
