"""Figures: skeleton and skin (.chr), what they are put together from (.cdf), and how they move (.dba, .caf).

(c) 2026 Pascal Papara. GPL v3.

Chunks of a .chr beyond those in cgf.py:
  0xacdc0000  32 of nothing, bones * 584: u32 id, 208 for physics, f32 mass, 3x4 world to bone, 3x4 bone to world, char name[256], limb, parent (relative), children, child
  0xacdc0005  32 of nothing, corners * 64: 3 f32, 3 f32 place, 3 f32, 4 u16 bones, 4 f32 weights, u32
  0xacdc0006  u16 for each corner of the picture: which of those
A .dba holds many movements, chunk 0xcccc000d version 0x903:
  u32 places, turns, times, movements; then for times, places and turns: u16 lengths, u32 how many of each format (7, 9, 9);
  the tracks one after the other without a gap; the movements:
  u16 n, name, 76 bytes (from 4: f32 seconds for a tick, i32 first, last), u16 n, n bytes for the feet, u16 n, n * (id, times and track of the places, times and track of the turns)
A turn is a quaternion of 48 bits: its largest part is left out (two bits say which), the others have 15 bits each.
"""
from __future__ import annotations

import struct
import xml.etree.ElementTree as ET
import zlib
from dataclasses import dataclass

import numpy as np

from . import cgf
from .cgf import FormatError

BONES, SKIN, WHICH, TRACKS = 0xACDC0000, 0xACDC0005, 0xACDC0006, 0xCCCC000D
NONE = 0xFFFFFFFF


@dataclass
class Skeleton:
    ids: list
    names: list
    parent: np.ndarray
    rest: np.ndarray                               # bone to world, 4x4, columns are axes


@dataclass
class Skin:
    p: np.ndarray
    n: np.ndarray
    uv: np.ndarray                                 # for each corner
    tri: np.ndarray
    mat: np.ndarray
    bones: np.ndarray                              # numbers in the skeleton of the file
    weights: np.ndarray
    material: str
    skeleton: Skeleton


def _table(b):
    magic, _, _, table = struct.unpack_from("<8s3I", b)
    if magic[:6] != b"CryTek":
        raise FormatError("not a file of this engine")
    n, = struct.unpack_from("<I", b, table)
    if n > 65536:
        raise FormatError("damaged")
    return [struct.unpack_from("<4I", b, table + 4 + 16 * i) for i in range(n)]


def _guard(f):
    def g(*a):
        try:
            return f(*a)
        except (struct.error, IndexError, ValueError, ET.ParseError):
            raise FormatError("damaged") from None
    return g


@_guard
def skeleton(b) -> Skeleton:
    table = _table(b)
    ends = sorted([t[2] for t in table] + [len(b), struct.unpack_from("<I", b, 16)[0]])
    at = next((t[2] for t in table if t[0] == BONES), None)
    if at is None:
        raise FormatError("no bones in it")
    n = (ends[ends.index(at) + 1] - at - 48) // 584
    ids, names, parent, rest = [], [], [], []
    for i in range(n):
        q = at + 48 + 584 * i
        ids.append(struct.unpack_from("<I", b, q)[0])
        rest.append(np.vstack([np.frombuffer(b, "<f4", 12, q + 264).reshape(3, 4), (0, 0, 0, 1)]))
        names.append(cgf._name(b, q + 312, 256))
        up, = struct.unpack_from("<i", b, q + 572)
        parent.append(i + up if up else -1)
        if up > 0 or i + up < 0:
            raise FormatError("bones in a circle")
    return Skeleton(ids, names, np.array(parent), np.array(rest, float))


@_guard
def skin(b) -> Skin:
    table = _table(b)
    ends = sorted([t[2] for t in table] + [len(b), struct.unpack_from("<I", b, 16)[0]])
    at = {t[0]: t[2] for t in table if t[0] in (SKIN, WHICH, cgf.SUBSETS)}
    if SKIN not in at or WHICH not in at:
        raise FormatError("no skin in it")
    n = (ends[ends.index(at[SKIN]) + 1] - at[SKIN] - 48) // 64
    inner = np.frombuffer(b, [("a", "<f4", 3), ("p", "<f4", 3), ("c", "<f4", 3), ("b", "<u2", 4), ("w", "<f4", 4), ("k", "<u4")], n, at[SKIN] + 48)
    s = {}
    for kind, v, q, _ in table:
        if kind == cgf.STREAM:
            what, count, size = struct.unpack_from("<3I", b, q + 20)
            s[what] = np.frombuffer(b, {12: "<f4", 8: "<f4", 2: "<u2"}.get(size, "u1"), count * size // {12: 4, 8: 4, 2: 2}.get(size, 1), q + 40)
    p = s[0].reshape(-1, 3)
    which = np.frombuffer(b, "<u2", len(p), at[WHICH] + 16)
    sk = skeleton(b)
    tri = s[5][:len(s[5]) // 3 * 3].reshape(-1, 3).astype(int)
    if tri.max() >= len(p) or which.max() >= n or inner["b"].max() >= len(sk.ids):
        raise FormatError("indices beyond the corners")
    mat = np.zeros(len(tri), int)
    q = at.get(cgf.SUBSETS)
    for i in range(struct.unpack_from("<I", b, q + 20)[0] if q else 0):
        first, many, _, _, m = struct.unpack_from("<5i", b, q + 32 + 36 * i)
        mat[max(first, 0) // 3:(first + many) // 3] = m
    names = [cgf._name(b, t[2] + 24, 128) for t in table if t[0] == cgf.MATERIAL]
    w = inner["w"][which].astype(float)
    return Skin(p.astype(float), s[1].reshape(-1, 3).astype(float), s[2].reshape(-1, 2), tri, mat, inner["b"][which].astype(int),
                w / np.maximum(w.sum(1), 1e-6)[:, None], names[0] if names else "", sk)


def _small(b, n, kind, at):
    """turns of which the largest part is left out"""
    if kind == 5:
        m = np.frombuffer(b, "<u2", 3 * n, at).reshape(-1, 3).astype(np.int64)
        v = m[:, 0] | m[:, 1] << 16 | m[:, 2] << 32
        big, sizes = v >> 46, (15, 15, 15)
    else:
        v = np.frombuffer(b, "<u8", n, at)
        big, v, sizes = (v >> np.uint64(62)).astype(int), (v & np.uint64((1 << 62) - 1)).astype(np.int64), (21, 21, 20)
    parts, shift = [], 0
    for s in sizes:
        parts.append((v >> shift & (1 << s) - 1) / {15: 23170., 20: 741454., 21: 1482910.}[s] - .5 ** .5)
        shift += s
    three = np.stack(parts, 1)
    q = np.zeros((n, 4))
    rest = np.array([[1, 2, 3], [0, 2, 3], [0, 1, 3], [0, 1, 2]])[big]
    np.put_along_axis(q, rest, three, 1)
    q[np.arange(n), big] = np.sqrt(np.maximum(0, 1 - (three ** 2).sum(1)))
    return q                                   # x y z w


class Movements:
    """all movements of a .dba"""
    @_guard
    def __init__(self, b):
        at, end = next(((t[2], t[1]) for t in _table(b) if t[0] == TRACKS and t[1] == 0x903), (None, 0))
        if at is None:
            raise FormatError("no movements in it")
        self.b = b
        places, turns, times, many = struct.unpack_from("<4I", b, at + 16)
        at += 32
        if max(places, turns, times, many) > len(b):
            raise FormatError("damaged")

        def lengths(n, kinds, sizes):
            nonlocal at
            a = np.frombuffer(b, "<u2", n, at).astype(np.int64)
            c = np.frombuffer(b, "<u4", kinds, at + 2 * n)
            at += 2 * n + 4 * kinds
            if c.sum() != n or any(c[i] and i not in sizes for i in range(kinds)):
                raise FormatError("tracks of an unknown format")
            kind = np.repeat(np.arange(kinds), c)
            return a, kind, a * np.array([sizes.get(i, 0) for i in range(kinds)])[kind]
        t, p, r = lengths(times, 7, {0: 4, 1: 2, 2: 1, 6: 2}), lengths(places, 9, {2: 12}), lengths(turns, 9, {5: 6, 8: 8})
        self.tracks = []
        for a, kind, size in (t, p, r):
            where = at + np.concatenate([[0], np.cumsum(size)])
            at = int(where[-1])
            self.tracks.append((a, kind, where))
        self.where = {}
        for _ in range(many):
            n, = struct.unpack_from("<H", b, at)
            name = b[at + 2:at + 2 + n].decode("latin1").lower()
            at += 2 + n
            self.where[name] = at
            feet, = struct.unpack_from("<H", b, at + 76)
            count, = struct.unpack_from("<H", b, at + 78 + feet)
            at += 80 + feet + 20 * count

    def _times(self, i):
        a, kind, where = (x[i] for x in self.tracks[0])
        n, at = int(a), int(where)
        if kind != 6:
            return np.frombuffer(self.b, {0: "<f4", 1: "<u2", 2: "u1"}[int(kind)], n, at).astype(float)
        first = struct.unpack_from("<H", self.b, at)[0]
        bits = np.unpackbits(np.frombuffer(self.b, "u1", 2 * (n - 3), at + 6), bitorder="little")
        return first + np.flatnonzero(bits).astype(float)

    def _places(self, i):
        n, at = int(self.tracks[1][0][i]), int(self.tracks[1][2][i])
        return np.frombuffer(self.b, "<f4", 3 * n, at).reshape(-1, 3).astype(float)

    def _turns(self, i):
        n, kind, at = (int(x[i]) for x in self.tracks[2])
        return _small(self.b, n, kind, at)

    @_guard
    def read(self, name):
        """-> ticks of the last picture, seconds for a tick, {bone: (times, places, times, turns)}"""
        at = self.where[name]
        tick, first, last = struct.unpack_from("<f2i", self.b, at + 4)
        feet, = struct.unpack_from("<H", self.b, at + 76)
        at += 78 + feet
        n, = struct.unpack_from("<H", self.b, at)
        out = {}
        for i in range(n):
            bone, tp, p, tr, r = struct.unpack_from("<5I", self.b, at + 2 + 20 * i)
            # ours: which of the two pairs is which is told by the lengths
            out[bone] = (self._times(tp), self._places(p)) if p != NONE and tp != NONE else (None, None)
            out[bone] += (self._times(tr), self._turns(r)) if r != NONE and tr != NONE else (None, None)
        return max(last - first, 0), tick, out


@_guard
def single(b):
    """one movement that has a file of its own (.caf), as Movements.read gives it"""
    end, out = 0, {}
    for kind, version, at, _ in _table(b):
        if kind == 0xCCCC000E and version == 0x918:
            end = max(struct.unpack_from("<2i", b, at + 16 + 8 + 32)[1], end)
        if kind != TRACKS or version != 0x829:
            continue
        bone, nq, np_, fq, tq, fp, own, tp = struct.unpack_from("<I2H5B", b, at + 16)
        at += 32

        def times(form, n):
            nonlocal at
            if form not in (0, 1, 2):
                raise FormatError("times of an unknown format")
            size = {0: 4, 1: 2, 2: 1}[form]
            a = np.frombuffer(b, {0: "<f4", 1: "<u2", 2: "u1"}[form], n, at).astype(float)
            at += n * size
            return a
        t = q = u = p = None
        if nq:
            if fq not in (5, 8):
                raise FormatError("turns of an unknown format")
            q = _small(b, nq, fq, at)
            at += nq * (6 if fq == 5 else 8)
            t = times(tq, nq)
        if np_:
            if fp != 2:
                raise FormatError("places of an unknown format")
            p = np.frombuffer(b, "<f4", 3 * np_, at).reshape(-1, 3).astype(float)
            at += 12 * np_
            u = times(tp, np_) if own else t
        out[bone] = u, p, t, q
    if not out:
        raise FormatError("no movement in it")
    return max(end, max((x[k][-1] for x in out.values() for k in (0, 2) if x[k] is not None and len(x[k])), default=0) if not end else 0), 1 / 30, out


def matrices(q):
    x, y, z, w = np.moveaxis(q, -1, 0)
    return np.stack([np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], -1),
                     np.stack([2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], -1),
                     np.stack([2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)], -1)], -2)


def poses(sk: Skeleton, tracks, times, still=True):
    """bone to world at many times, [times, bones, 4, 4]; still: without the way that the figure walks"""
    t = np.asarray(times, float)
    world = np.zeros((len(t), len(sk.ids), 4, 4))
    for i, (key, up) in enumerate(zip(sk.ids, sk.parent)):
        local = np.repeat((sk.rest[i] if up < 0 else np.linalg.inv(sk.rest[up]) @ sk.rest[i])[None], len(t), 0)
        tp, p, tr, q = tracks.get(key, (None,) * 4)
        if q is not None and len(q):
            k = np.clip(np.searchsorted(tr, t, "right") - 1, 0, len(q) - 1)
            m = np.minimum(k + 1, len(q) - 1)
            gap = tr[m] - tr[k]
            f = np.where(gap > 0, np.clip((t - tr[k]) / np.maximum(gap, 1e-6), 0, 1), 0)[:, None]
            b = np.where((q[k] * q[m]).sum(1, keepdims=True) < 0, -q[m], q[m])
            c = q[k] * (1 - f) + b * f
            local[:, :3, :3] = matrices(c / np.maximum(np.linalg.norm(c, axis=1, keepdims=True), 1e-9))
        if p is not None and len(p):
            for c in range(3):
                local[:, c, 3] = np.interp(t, tp[:len(p)], p[:len(tp), c])
        if up < 0:
            if still:
                local[:] = np.eye(4)
            world[:, i] = local
        else:
            world[:, i] = world[:, up] @ local
    return world


def pose(sk: Skeleton, tracks, t, still=True):
    return poses(sk, tracks, [t], still)[0]


def bend(s: Skin, sk: Skeleton, world):
    """the corners of a skin on another skeleton with the same names of bones"""
    to = {k: i for i, k in enumerate(sk.ids)}
    move = np.array([world[to[k]] @ np.linalg.inv(s.skeleton.rest[i]) if k in to else np.eye(4) for i, k in enumerate(s.skeleton.ids)])
    m = (move[s.bones] * s.weights[:, :, None, None]).sum(1)
    n = np.einsum("nij,nj->ni", m[:, :3, :3], s.n)
    return np.einsum("nij,nj->ni", m[:, :3, :3], s.p) + m[:, :3, 3], n / np.maximum(np.linalg.norm(n, axis=1), 1e-6)[:, None]


def crc(name):
    return zlib.crc32(name.encode())
