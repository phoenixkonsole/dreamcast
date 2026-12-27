"""The city: sections with places of things in them, the roads, the line of the race and what can be seen from where.

In the files x goes east, y north, z up; everything handed out has x east, y up, z north, in metres. (c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import struct

import numpy as np

from . import bundle
from .bundle import FormatError, body, chunks, find

PLACE = np.dtype([("low", "<i2", 3), ("high", "<i2", 3), ("kind", "<u2"), ("flags", "<u2"), ("at", "<f4", 3), ("turn", "<i2", 9), ("x", "<u2")])
FORWARD, BACKWARD = 4, 8                # what stands there only for a race in one of the directions
SWAP = [0, 2, 1]


class Thing:
    __slots__ = ("section", "flags", "name", "shapes", "at", "turn")


class City:
    def __init__(self, stream: bytes, info: bytes, more=()):
        """stream: tracks/STREAML1Rx.BUN, info: tracks/TRACKBnnnn.lzc, more: other files with pictures"""
        info = bundle.unpack(info)
        self.solids = {}
        for b in (stream, *more):
            for s in bundle.solids(b):
                self.solids.setdefault(s.key, s)
        self.pictures = {}
        for b in (stream, info, *more):
            for p in bundle.pictures(b):
                self.pictures.setdefault(p.key, p)
        self.things = []
        for p, n in find(stream, bundle.SECTION):
            self._section(stream, p, n)
        self._roads(info)
        self._line(info)
        self._sight(info)
        self._lamps(info)

    def _section(self, b, at, n):
        number, kinds, places = 0, None, ()
        for i, p, k in chunks(b, at, at + n):
            p, k = body(b, p, k)
            if i == bundle.SECTION_HEAD:
                number, = struct.unpack_from("<I", b, p + 12)
            elif i == bundle.SECTION_KINDS:
                kinds = np.frombuffer(b, "<u4", k // 72 * 18, p).reshape(-1, 18)
            elif i == bundle.SECTION_PLACES:
                places = np.frombuffer(b, PLACE, k // PLACE.itemsize, p)
        for e in places if kinds is not None else ():
            if e["kind"] >= len(kinds):
                continue
            keys = kinds[e["kind"]][:3]
            first = self.solids.get(int(keys[0]))
            if not first:
                continue
            t = Thing()
            t.section, t.flags, t.name = number, int(e["flags"]), first.name
            t.shapes = [self.solids.get(int(k)) for k in keys]
            t.at, t.turn = e["at"].astype(float), e["turn"].astype(float).reshape(3, 3) / 8192
            self.things.append(t)

    def _roads(self, b):
        """34 numbers for each place on a road: where, direction, direction before, length, length before, width right and left, .., metres since the start"""
        self.roads = {}
        for p, n in find(b, 0x34121):
            s, k, heads = b[p:p + n], 0, []
            while (k := s.find(b"\x0b\0\0\0" * 2, k)) >= 0:
                heads.append(k)
                k += 8
            for o, e in zip(heads, heads[1:] + [n]):
                _, number, _, _, m = struct.unpack_from("<5H", s, o + 8)
                if m and e - m * 136 > o:
                    r = np.frombuffer(s, "<f4", m * 34, e - m * 136).reshape(m, 34)[:, :15]
                    self.roads[number] = r[np.isfinite(r).all(1) & (r[:, 9] > 0) & (r[:, 10] > 0)].astype(float)
        if not self.roads:
            raise FormatError("this city has no roads")

    def _line(self, b):
        self.line = self.start = None
        for p, n in find(b, 0x34149):
            self.line = np.frombuffer(b, "<f4", n // 20 * 5, p).reshape(-1, 5)[:, [0, 1, 4]].astype(float)
        for p, n in find(b, 0x34148):
            self.length, = struct.unpack_from("<f", b, p + 12)
            self.closed = b[p] == 0 and b[p + 1] == 1
        self.grid = np.zeros((0, 3))
        for p, n in find(b, 0x34146):
            self.grid = np.array([struct.unpack_from("<3f", b, p + 8 + 48 * k + 16) for k in range((n - 8) // 48)])
        if self.line is None or len(self.line) < 4:
            raise FormatError("this city has no line to race on")

    def _sight(self, b):
        """from which part of the city which sections can be seen"""
        self.zones, self.sight = [], {}
        for p, n in find(b, 0x34151):
            for o in range(p, p + n // 140 * 140, 140):
                number, m = struct.unpack_from("<2H", b, o + 8)
                if m <= 16:
                    self.zones.append((number, np.frombuffer(b, "<f4", 2 * m, o + 12).reshape(m, 2)))
        for p, n in find(b, 0x34152):
            for o in range(p, p + n // 148 * 148, 148):
                number, _, m = struct.unpack_from("<3I", b, o + 8)
                self.sight[number] = {int(x) for x in np.frombuffer(b, "<u2", min(2 * m, 64), o + 20) if x}

    def _lamps(self, b):
        """place, colour and how far it reaches"""
        out = []
        for p, n in find(b, 0x135003):
            p, n = body(b, p, n)
            for o in range(p, p + n // 96 * 96, 96):
                c = b[o + 12:o + 16]
                x = struct.unpack_from("<4f", b, o + 16)
                name = b[o + 60:o + 96].split(b"\0")[0].decode("latin1")
                out.append((x[0], x[2], x[1], x[3], c[2], c[1], c[0], name))
        self.lamps = out
        self.flares = []                        # where a light shines into the eye: place, what it belongs to
        for p, n in find(b, 0x135102):
            p, n = body(b, p, n)
            for o in range(p + -p % 4, p + n - 79, 80):
                x = struct.unpack_from("<3f", b, o + 16)
                if all(abs(v) < 1e5 for v in x):
                    self.flares.append((x[0], x[2], x[1], b[o + 53:o + 80].split(b"\0")[0].decode("latin1")))

    # -------------------------------------------------------------- use
    def zone_at(self, x, y):
        """the number of the zone over this place, or None"""
        best = None
        for number, c in self.zones:
            a, b = c, np.roll(c, -1, 0)
            if ((a[:, 1] > y) != (b[:, 1] > y)).any():
                k = (a[:, 1] > y) != (b[:, 1] > y)
                if (x < a[k, 0] + (y - a[k, 1]) / (b[k, 1] - a[k, 1]) * (b[k, 0] - a[k, 0])).sum() % 2:
                    best = number if best is None or len(self.sight.get(number, ())) > len(self.sight.get(best, ())) else best
        return best

    def lap(self, step=7.0):
        """the line of the race as (place, right, width left, width right), a place every few metres"""
        n = np.concatenate([r for k, r in self.roads.items() if len(r)])
        p, q = self.line, np.roll(self.line, -1, 0)
        if not self.closed:
            p, q = p[:-1], q[:-1]
        d = q[:, :2] - p[:, :2]
        long = (d ** 2).sum(1) + 1e-9
        t = np.clip(((n[:, None, :2] - p[None, :, :2]) * d).sum(2) / long, 0, 1)
        far = np.hypot(*(n[:, None, :2] - p[None, :, :2] - t[..., None] * d).transpose(2, 0, 1))
        s = p[:, 2] + t * np.sqrt(long)
        gap = np.abs(s - n[:, 14:15])
        if self.closed:
            gap = np.minimum(gap, self.length - gap)
        far[gap > 60] = 1e9
        k = far.argmin(1)
        near = far[np.arange(len(n)), k] < 14
        road = np.concatenate([np.full(len(r), j) for j, r in enumerate(self.roads.values()) if len(r)])[near]
        n = n[near]
        runs = []                               # where roads lie side by side the longer one counts alone
        for j in np.unique(road):
            r = n[road == j]
            r = r[np.argsort(r[:, 14], kind="stable")]
            runs += np.split(r, np.flatnonzero(np.diff(r[:, 14]) > 60) + 1)
        keep, taken = [], []
        for r in sorted(runs, key=lambda r: r[0, 14] - r[-1, 14]):
            free = np.ones(len(r), bool)
            for a, b in taken:
                free &= (r[:, 14] < a - 4) | (r[:, 14] > b + 4)
            if free.any():
                keep.append(r[free])
                taken.append((r[free][0, 14], r[free][-1, 14]))
        n = np.concatenate(keep) if keep else n[:0]
        n = n[np.argsort(n[:, 14], kind="stable")]
        n = n[np.concatenate(([True], np.diff(n[:, 14]) > 1))] if len(n) else n
        s = n[:, 14]
        if len(n) < 8:
            raise FormatError("the line of the race does not lie on the roads")
        total = self.length if self.closed else s[-1]
        at = np.linspace(0, total, max(8, int(round(total / step))), endpoint=not self.closed)
        wrap = lambda v: (np.concatenate((v[-3:], v, v[:3])) if self.closed else v)
        ss = np.concatenate((s[-3:] - total, s, s[:3] + total)) if self.closed else s
        ahead = np.gradient(wrap(n[:, 0])), np.gradient(wrap(n[:, 1]))
        same = wrap(n[:, 3]) * ahead[0] + wrap(n[:, 4]) * ahead[1] > 0
        r, l = (np.where(same, wrap(n[:, a]), wrap(n[:, b])) for a, b in ((9, 10), (10, 9)))
        out = np.stack([np.interp(at, ss, v) for v in (wrap(n[:, 0]), wrap(n[:, 2]), wrap(n[:, 1]), l, r)], 1)
        for _ in range(3):                      # corners of the row of places become round
            m = out.copy()
            m[1:-1] = (out[:-2] + 2 * out[1:-1] + out[2:]) / 4
            if self.closed:
                m[0], m[-1] = (out[-1] + 2 * out[0] + out[1]) / 4, (out[-2] + 2 * out[-1] + out[0]) / 4
            out = m
        pos = out[:, :3]
        d = np.roll(pos, -1, 0) - np.roll(pos, 1, 0) if self.closed else np.gradient(pos, axis=0)
        right = np.stack((d[:, 2], 0 * d[:, 0], -d[:, 0]), 1)
        right /= np.linalg.norm(right, axis=1, keepdims=True) + 1e-9
        return pos, right, out[:, 3], out[:, 4]


def placed(t, shape):
    """corners and normals of a thing in the world"""
    v = (shape.v @ t.turn + t.at)[:, SWAP]
    return v, None if shape.n is None else (shape.n @ t.turn)[:, SWAP]
