"""The road of a track: SplineBase, Road_Prepass and Road_Rebuild of Stunt Rally (GPL v3, CryHam), in Python and with fewer triangles.
y is up here, as in the original; track.py turns it.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import xml.etree.ElementTree as ET
from dataclasses import dataclass, field

import numpy as np

SECTION = np.array([(-.5, 0, 0), (-.5, 1.2, .5), (-.56, 1.2, .7), (-.56, -.9, 2.3), (.56, -.9, 5.3), (.56, 1.2, 6.9), (.5, 1.2, 7.1), (.5, 0, 7.6)])      # part of the width, metres, place in the picture


@dataclass
class Point:
    pos: np.ndarray
    width: float = 6.0
    yaw: float = 0.0
    roll: float = 0.0
    kind: int = 2
    ground: bool = True
    cols: int = 1
    pipe: float = 0.0
    mtr: int = 0
    wall: int = 0
    unreal: bool = False
    check: float = 0.0
    loop: int = 0
    onpipe: int = 0
    tan: np.ndarray = field(default_factory=lambda: np.zeros(3))
    wtan: float = 0.0


@dataclass
class Row:
    """one line across the road"""
    pts: np.ndarray                                     # [w, 3]
    nrm: np.ndarray
    u: np.ndarray
    v: float
    mid: np.ndarray
    side: np.ndarray                                    # as long as the road is wide
    up: np.ndarray
    along: float


def _unit(v):
    return v / (np.linalg.norm(v) + 1e-12)


def side_of(yaw, roll):
    a, r = np.radians(yaw), np.radians(roll)
    return np.array((np.cos(a) * np.cos(r), np.sin(r), -np.sin(a) * np.cos(r)))


class Road:
    def __init__(self, text):
        root = ET.fromstring(text)

        def get(tag):
            e = root.find(tag)
            return e.attrib if e is not None else {}
        mtr, dim, geom = get("mtr"), get("dim"), get("geom")
        self.kind = int(mtr.get("type", mtr.get("river", 0)) or 0)      # 0: a road; else a river, decoration
        self.roads = [mtr.get("road" + ("" if i == 0 else str(i + 1)), "roadJungle" if i == 0 else "") for i in range(4)]
        self.pipes = [mtr.get("pipe" + ("" if i == 0 else str(i + 1)), "pipeGlass" if i == 0 else "") for i in range(4)]
        self.wallmat, self.colmat, self.pipewall = mtr.get("wall", "road_wall"), mtr.get("col", "road_col"), mtr.get("pipeW", "pipe_wall")
        self.tc, self.tcw, self.tcp, self.tcc = (float(dim.get(k, d)) for k, d in (("tcMul", .1), ("tcW", .2), ("tcP", .1), ("tcC", .2)))
        self.lift, self.colr = float(dim.get("heightOfs", .1)), float(geom.get("colR", 2))
        self.closed = int(get("mrg").get("loop", 1)) > 0
        self.dir, self.first = int(geom.get("iDir", -1)), int(geom.get("iChk1", 0))
        self.box = [float(x) for x in geom.get("stBox", "1.5 5 12").split()]
        self.length = float(get("stats").get("length", 0))
        self.text = get("txt").get("desc", "")
        self.p = []
        for e in root.findall("P"):
            g = e.attrib.get
            self.p.append(Point(np.array([float(x) for x in g("pos").split()]), float(g("w", 6)), float(g("a", 0)), float(g("ay", g("ar", 0))), int(g("aT", 2)), g("onTer", "1")[0] != "0",
                                int(g("col", 1)), min(1.0, max(0.0, float(g("pipe", 0)))), min(3, max(-1, int(g("mtr", 0)))), int(g("wall", 0)), int(g("not", 0)) > 0, float(g("chkR", 0)), int(g("ckL", 0)), int(g("onP", 0))))

    def next(self, i):
        return (i + 1) % len(self.p) if self.closed else min(i + 1, len(self.p) - 1)

    def prev(self, i):
        return (i - 1) % len(self.p) if self.closed else max(i - 1, 0)

    def prepare(self, ground):
        """ground(x, z): height. Puts points on the ground, finds tangents and angles"""
        P = self.p
        for q in P:
            if q.ground:
                q.pos[1] = ground(q.pos[0], q.pos[2]) + self.lift
        for i, q in enumerate(P):
            a, b = P[self.next(i)], P[self.prev(i)]
            q.tan, q.wtan = .5 * (a.pos - b.pos), .5 * (a.width - b.width)
        for i, q in enumerate(P):
            my, mr = q.yaw, q.roll
            if q.kind == 0:
                continue
            d = self.at(i, .1) - self.at(i, 0) + self.at(self.prev(i), 1) - self.at(self.prev(i), .9)
            wx, wz = d[2], -d[0]
            q.yaw = np.degrees(0 if wx == 0 and wz == 0 else (np.arctan2(-wz, wx) if wz < 0 else 2 * np.pi - np.arctan2(wz, wx)))
            q.roll = 0
            if q.kind == 2:
                q.yaw, q.roll = q.yaw + my, mr
        self.nseg = len(P) if self.closed else len(P) - 1

    def at(self, i, t):
        a, b = self.p[i], self.p[self.next(i)]
        if t in (0, 1):
            return (b if t else a).pos.copy()
        t2, t3 = t * t, t * t * t
        return (2 * t3 - 3 * t2 + 1) * a.pos + (3 * t2 - 2 * t3) * b.pos + (t3 - 2 * t2 + t) * a.tan + (t3 - t2) * b.tan

    def width(self, i, t):
        a, b = self.p[i], self.p[self.next(i)]
        t2, t3 = t * t, t * t * t
        return (2 * t3 - 3 * t2 + 1) * a.width + (3 * t2 - 2 * t3) * b.width + (t3 - 2 * t2 + t) * a.wtan + (t3 - t2) * b.wtan

    def seglen(self, i):
        q = np.array([self.at(i, k / 5) for k in range(6)])
        return float(np.linalg.norm(np.diff(q, axis=0), axis=1).sum())

    def rows(self, i, step, ground, sides=16):
        """the lines across one part, from its begin to its end"""
        P = self.p
        a, b = P[i], P[self.next(i)]
        length = self.seglen(i)
        n = max(1, int(np.ceil(length / step)))
        flat, pipe = a.ground and b.ground, a.pipe > 0 or b.pipe > 0
        dy, dr = (b.yaw - a.yaw + 180) % 360 - 180, (b.roll - a.roll + 180) % 360 - 180
        out, run = [], 0.0
        base = sum(self.seglen(k) for k in range(i)) if not hasattr(self, "_sum") else self._sum[i]
        for k in range(n + 1):
            t = k / n
            mid = self.at(i, t)
            e = .02
            d = _unit(self.at(i, min(1, t + e)) - self.at(i, max(0, t - e)))
            if k and out:
                run += float(np.linalg.norm(mid - out[-1].mid))
            w = _unit(np.array((d[2], 0, -d[0]))) if flat else side_of(a.yaw + dy * t, a.roll + dr * t)
            wide = self.width(i, t)
            up = _unit(np.cross(d, w))
            if a.onpipe == 2:
                up = -up
            f = a.pipe + (b.pipe - a.pipe) * t
            if pipe:
                s = np.linspace(0, 1, sides + 1)
                trans = (1 - t if a.pipe == 0 else t) if (a.pipe == 0) != (b.pipe == 0) else 0
                o = (s - .5) * 2 * np.pi * f
                pts = mid + (w * .5)[None] * wide * (np.sin(o)[:, None] if f > 0 else (s[:, None] - .5) * 2) + up[None] * ((.5 - .5 * np.cos(o)) * wide)[:, None]
                if f > 0:
                    pts = pts + (w * wide)[None] * ((s - .5) * trans)[:, None]
                nrm = up[None] * np.cos(o)[:, None] + w[None] * np.sin(o)[:, None]
                nrm[:, 1] = np.abs(nrm[:, 1])
            else:
                s = np.array((0, .12, .5, .88, 1)) if flat else np.array((0, .5, 1))
                pts = mid + (w * wide)[None] * (s - .5)[:, None]
                nrm = np.repeat(up[None], len(s), 0)
                if flat or a.ground and k == 0 or b.ground and k == n:
                    h = ground(pts[:, 0], pts[:, 2])
                    pts[:, 1] = h + self.lift * np.where((s == 0) | (s == 1), .15, 1)
                    q = 1.0
                    nx, nz = ground(pts[:, 0] - q, pts[:, 2]) - ground(pts[:, 0] + q, pts[:, 2]), ground(pts[:, 0], pts[:, 2] - q) - ground(pts[:, 0], pts[:, 2] + q)
                    nrm = np.stack((nx, np.full(len(s), 2 * q), nz), 1)
                    nrm /= np.linalg.norm(nrm, axis=1, keepdims=True)
            out.append(Row(pts, nrm, s, (base + run) * (self.tcp if pipe else self.tc), mid, w * wide, up, base + run))
        return out, flat, pipe

    def measure(self):
        s = [0.0]
        for i in range(self.nseg):
            s.append(s[-1] + self.seglen(i))
        self._sum = s
        return s[-1]

    def wall(self, r, points=SECTION):
        return r.mid + r.side[None] * points[:, :1] + r.up[None] * points[:, 1:2]
