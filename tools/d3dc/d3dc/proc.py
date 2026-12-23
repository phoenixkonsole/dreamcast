""".proc parser (compiled map geometry), mirrors RenderWorld_load.cpp.

The .proc holds the render world: one model per portal area ("_area<N>")
plus inline brush models, shadow models, the inter-area portals and the BSP
nodes used to find the area of a point. The Dreamcast build uses the areas
as the unit for streaming, texture residency and map segmentation.
"""

from __future__ import annotations

import re
from dataclasses import dataclass, field

import numpy as np

_TOKEN = re.compile(rb'"([^"]*)"|([{}()])|([^\s{}()"]+)')


class _Tokens:
    def __init__(self, data: bytes):
        # the compiler writes /* field = */ hints and // comments; idLexer skips both
        data = re.sub(rb"/\*.*?\*/", b" ", data, flags=re.S)
        data = re.sub(rb"//[^\n]*", b"", data)
        self.toks = [m.group(1) if m.group(1) is not None else (m.group(2) or m.group(3))
                     for m in _TOKEN.finditer(data)]
        self.i = 0

    def next(self) -> bytes:
        t = self.toks[self.i]
        self.i += 1
        return t

    def expect(self, s: bytes):
        t = self.next()
        if t != s:
            raise SyntaxError(f"expected {s!r}, got {t!r} at token {self.i}")

    def int(self) -> int:
        return int(self.next())

    def floats(self, n: int) -> np.ndarray:
        """Read n floats, skipping '(' and ')' tokens."""
        out = []
        while len(out) < n:
            t = self.next()
            if t in (b"(", b")"):
                continue
            out.append(float(t))
        # consume the closing parenthesis of the last group
        while self.i < len(self.toks) and self.toks[self.i] == b")":
            self.i += 1
        return np.array(out, np.float32)


@dataclass
class Surface:
    material: str
    verts: np.ndarray      # (n, 8): xyz st normal
    indexes: np.ndarray    # (m,) int32


@dataclass
class Model:
    name: str
    surfaces: list[Surface] = field(default_factory=list)

    @property
    def num_verts(self) -> int:
        return sum(len(s.verts) for s in self.surfaces)

    @property
    def num_tris(self) -> int:
        return sum(len(s.indexes) for s in self.surfaces) // 3

    def materials(self) -> set[str]:
        return {s.material for s in self.surfaces}


@dataclass
class Portal:
    areas: tuple[int, int]
    points: np.ndarray     # (n, 3)


@dataclass
class ProcFile:
    models: list[Model]
    portals: list[Portal]
    num_areas: int
    num_nodes: int
    shadow_tris: int
    node_planes: np.ndarray = field(default_factory=lambda: np.zeros((0, 4), np.float32))
    node_children: np.ndarray = field(default_factory=lambda: np.zeros((0, 2), np.int32))

    def areas(self) -> list[Model]:
        return [m for m in self.models if m.name.startswith("_area")]

    def point_in_area(self, pts: np.ndarray) -> np.ndarray:
        """Vectorised idRenderWorldLocal::PointInArea: area index, -1 = solid."""
        pts = np.asarray(pts, np.float32).reshape(-1, 3)
        node = np.zeros(len(pts), np.int64)
        result = np.full(len(pts), -2, np.int64)
        active = np.ones(len(pts), bool)
        if len(self.node_planes) == 0:
            return np.full(len(pts), -1, np.int64)
        while active.any():
            idx = np.nonzero(active)[0]
            pl = self.node_planes[node[idx]]
            d = (pts[idx] * pl[:, :3]).sum(1) + pl[:, 3]
            child = np.where(d > 0, self.node_children[node[idx], 0], self.node_children[node[idx], 1])
            solid = child == 0
            leaf = child < 0
            result[idx[solid]] = -1
            result[idx[leaf]] = -1 - child[leaf]
            done = solid | leaf
            active[idx[done]] = False
            node[idx[~done]] = child[~done]
        return result


def parse_proc(data: bytes, keep_geometry: bool = True) -> ProcFile:
    ts = _Tokens(data)
    ident = ts.next()
    if not ident.startswith(b"mapProcFile"):
        raise ValueError(f"not a .proc file: {ident!r}")
    models: list[Model] = []
    portals: list[Portal] = []
    num_areas = num_nodes = shadow_tris = 0
    while ts.i < len(ts.toks):
        tok = ts.next()
        if tok == b"model":
            ts.expect(b"{")
            m = Model(ts.next().decode("latin-1"))
            for _ in range(ts.int()):
                ts.expect(b"{")
                mat = ts.next().decode("latin-1")
                nv, ni = ts.int(), ts.int()
                v = ts.floats(nv * 8).reshape(nv, 8)
                idx = np.array([int(ts.next()) for _ in range(ni)], np.int32)
                ts.expect(b"}")
                if not keep_geometry:
                    v, idx = v[:0].reshape(0, 8), idx  # keep counts via idx only
                m.surfaces.append(Surface(mat, v if keep_geometry else np.empty((nv, 0)), idx))
            ts.expect(b"}")
            models.append(m)
        elif tok == b"shadowModel":
            ts.expect(b"{")
            ts.next()                                   # name
            nv, _caps, _front, ni, _bits = (ts.int() for _ in range(5))
            ts.floats(nv * 3)
            for _ in range(ni):
                ts.next()
            shadow_tris += ni // 3
            ts.expect(b"}")
        elif tok == b"interAreaPortals":
            ts.expect(b"{")
            num_areas, np_ = ts.int(), ts.int()
            for _ in range(np_):
                n, a, b = ts.int(), ts.int(), ts.int()
                portals.append(Portal((a, b), ts.floats(n * 3).reshape(n, 3)))
            ts.expect(b"}")
        elif tok == b"nodes":
            ts.expect(b"{")
            num_nodes = ts.int()
            planes = np.empty((num_nodes, 4), np.float32)
            children = np.empty((num_nodes, 2), np.int32)
            for k in range(num_nodes):
                planes[k] = ts.floats(4)
                children[k] = (ts.int(), ts.int())
            ts.expect(b"}")
        else:
            raise SyntaxError(f"unknown .proc section {tok!r}")
    # dmap leaves out the section for the portals when there are none
    num_areas = max(num_areas, sum(m.name.startswith("_area") for m in models))
    pf = ProcFile(models, portals, num_areas, num_nodes, shadow_tris)
    if num_nodes:
        pf.node_planes, pf.node_children = planes, children
    return pf


# Dreamcast vertex: xyz float (12) + uv 2x16 bit (4) + ARGB colour (4)
# + lightmap uv 2x16 bit (4)
DC_VERTEX_BYTES = 24


def area_stats(proc: ProcFile) -> list[dict]:
    out = []
    neighbours: dict[int, set[int]] = {}
    for p in proc.portals:
        a, b = p.areas
        neighbours.setdefault(a, set()).add(b)
        neighbours.setdefault(b, set()).add(a)
    for m in proc.areas():
        n = int(m.name[5:])
        out.append({
            "area": n,
            "surfaces": len(m.surfaces),
            "verts": m.num_verts,
            "tris": m.num_tris,
            "materials": len(m.materials()),
            "portals": len(neighbours.get(n, ())),
            # strips get ~1.3 vertices per triangle on the PVR; vertex data is
            # what really counts in RAM
            "dc_bytes": m.num_verts * DC_VERTEX_BYTES + m.num_tris * 2,
        })
    return out
