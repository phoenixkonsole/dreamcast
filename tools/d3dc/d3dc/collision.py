"""Collision models (.cm) of compiled Doom 3 maps.

Parses the text format the engine writes and writes the binary .dcm format
the Dreamcast engine loads instead (engine/neo/cm/CollisionModel_dc.cpp).
The binary file has the same content as the text; the engine builds the same
structures from it, but reads it in blocks instead of loading 7 MB of text.

.dcm layout, little endian:
  "DCM1" u32 version u32 geometryCRC
  u32 numStrings, per string: u16 length, bytes      (materials, contents, names)
  u32 numModels, per model:
    u16 name string
    u32 numVertices, per vertex: f32 x y z
    u32 numEdges, per edge: i32 v0 v1, u16 internal numUsers
    u32 numNodes, preorder, per node: i32 planeType, f32 dist
    i32 polygonMemory (-1: none given), u32 numPolygons, per polygon:
      u16 numEdges, u16 material, i32 edges[numEdges], f32 normal xyz dist, f32 bounds[6]
    i32 brushMemory, u32 numBrushes, per brush:
      u16 numPlanes, u8 contentsKind (0 string, 1 number), u8 0, u32 contents,
      f32 planes[numPlanes * 4], f32 bounds[6]
"""
from __future__ import annotations

import re
import struct
from dataclasses import dataclass, field

DCM_VERSION = 1

_COMMENT = re.compile(rb'"[^"]*"|/\*.*?\*/|//[^\n]*', re.S)
_TOKEN = re.compile(rb'"([^"]*)"|([{}()])|([^\s{}()"]+)')


@dataclass
class Polygon:
    edges: list[int]
    plane: tuple[float, float, float, float]
    bounds: tuple[float, ...]
    material: bytes


@dataclass
class Brush:
    planes: list[tuple[float, float, float, float]]
    bounds: tuple[float, ...]
    contents: bytes | int


@dataclass
class Model:
    name: bytes
    vertices: list[tuple[float, float, float]] = field(default_factory=list)
    edges: list[tuple[int, int, int, int]] = field(default_factory=list)
    nodes: list[tuple[int, float]] = field(default_factory=list)  # preorder
    polygon_memory: int = -1
    polygons: list[Polygon] = field(default_factory=list)
    brush_memory: int = -1
    brushes: list[Brush] = field(default_factory=list)


@dataclass
class CollisionFile:
    crc: int
    models: list[Model]


def _strip(data: bytes) -> bytes:
    return _COMMENT.sub(lambda m: m.group(0) if m.group(0).startswith(b'"') else b" ", data)


class _Tokens:
    def __init__(self, data: bytes):
        self.toks = [(m.group(1), m.group(2) or m.group(3)) for m in _TOKEN.finditer(_strip(data))]
        self.i = 0

    def next(self):
        t = self.toks[self.i]
        self.i += 1
        return t

    def word(self) -> bytes:
        s, w = self.next()
        if w is None:
            raise SyntaxError("expected a word, got string %r" % s)
        return w

    def string(self) -> bytes:
        s, w = self.next()
        if s is None:
            raise SyntaxError("expected a string, got %r" % w)
        return s

    def expect(self, w: bytes):
        got = self.word()
        if got != w:
            raise SyntaxError("expected %r, got %r near token %d" % (w, got, self.i))

    def peek(self):
        return self.toks[self.i] if self.i < len(self.toks) else (None, None)

    def num(self) -> float:
        return float(self.word())

    def int(self) -> int:
        return int(float(self.word()))

    def vec(self, n: int) -> tuple[float, ...]:
        self.expect(b"(")
        v = tuple(self.num() for _ in range(n))
        self.expect(b")")
        return v

    def done(self) -> bool:
        return self.i >= len(self.toks)


def parse_cm(data: bytes) -> CollisionFile:
    t = _Tokens(data)
    t.expect(b"CM")
    if t.string() != b"1.00":
        raise SyntaxError("unknown .cm version")
    crc = t.int()
    models = []
    while not t.done():
        t.expect(b"collisionModel")
        m = Model(t.string())
        t.expect(b"{")
        while True:
            s, w = t.next()
            if w == b"}":
                break
            if w == b"vertices":
                t.expect(b"{")
                for _ in range(t.int()):
                    m.vertices.append(t.vec(3))
                t.expect(b"}")
            elif w == b"edges":
                t.expect(b"{")
                for _ in range(t.int()):
                    t.expect(b"(")
                    v0, v1 = t.int(), t.int()
                    t.expect(b")")
                    m.edges.append((v0, v1, t.int(), t.int()))
                t.expect(b"}")
            elif w == b"nodes":
                t.expect(b"{")
                _parse_nodes(t, m.nodes)
                t.expect(b"}")
            elif w == b"polygons":
                if t.peek()[1] != b"{":
                    m.polygon_memory = t.int()
                t.expect(b"{")
                while t.peek()[1] != b"}":
                    n = t.int()
                    t.expect(b"(")
                    edges = [t.int() for _ in range(n)]
                    t.expect(b")")
                    normal = t.vec(3)
                    dist = t.num()
                    b0, b1 = t.vec(3), t.vec(3)
                    m.polygons.append(Polygon(edges, normal + (dist,), b0 + b1, t.string()))
                t.expect(b"}")
            elif w == b"brushes":
                if t.peek()[1] != b"{":
                    m.brush_memory = t.int()
                t.expect(b"{")
                while t.peek()[1] != b"}":
                    n = t.int()
                    t.expect(b"{")
                    planes = []
                    for _ in range(n):
                        normal = t.vec(3)
                        planes.append(normal + (t.num(),))
                    t.expect(b"}")
                    b0, b1 = t.vec(3), t.vec(3)
                    s2, w2 = t.next()
                    contents = s2 if s2 is not None else int(w2)
                    m.brushes.append(Brush(planes, b0 + b1, contents))
                t.expect(b"}")
            else:
                raise SyntaxError("unknown collision model section %r" % (w or s))
        models.append(m)
    return CollisionFile(crc, models)


def _parse_nodes(t: _Tokens, out: list):
    # iterative preorder: a node with planeType -1 is a leaf, others have two children
    pending = 1
    while pending:
        t.expect(b"(")
        ptype = t.int()
        dist = t.num()
        t.expect(b")")
        out.append((ptype, dist))
        pending += 1 if ptype != -1 else -1


def write_dcm(cf: CollisionFile) -> bytes:
    strings: dict[bytes, int] = {}

    def sid(s: bytes) -> int:
        if s not in strings:
            strings[s] = len(strings)
            if len(strings) > 0xFFFF:
                raise ValueError("too many strings")
        return strings[s]

    body = [struct.pack("<I", len(cf.models))]
    f32 = struct.Struct("<f")
    for m in cf.models:
        body.append(struct.pack("<H", sid(m.name)))
        body.append(struct.pack("<I", len(m.vertices)))
        body.append(b"".join(struct.pack("<3f", *v) for v in m.vertices))
        body.append(struct.pack("<I", len(m.edges)))
        body.append(b"".join(struct.pack("<iiHH", *e) for e in m.edges))
        body.append(struct.pack("<I", len(m.nodes)))
        body.append(b"".join(struct.pack("<if", *n) for n in m.nodes))
        body.append(struct.pack("<iI", m.polygon_memory, len(m.polygons)))
        for p in m.polygons:
            body.append(struct.pack("<HH%di4f6f" % len(p.edges), len(p.edges), sid(p.material),
                                    *p.edges, *p.plane, *p.bounds))
        body.append(struct.pack("<iI", m.brush_memory, len(m.brushes)))
        for b in m.brushes:
            if isinstance(b.contents, bytes):
                head = struct.pack("<HBBI", len(b.planes), 0, 0, sid(b.contents))
            else:
                head = struct.pack("<HBBi", len(b.planes), 1, 0, b.contents)
            body.append(head + b"".join(struct.pack("<4f", *pl) for pl in b.planes)
                        + struct.pack("<6f", *b.bounds))
    del f32
    table = [struct.pack("<I", len(strings))]
    for s in strings:  # insertion order == index order
        table.append(struct.pack("<H", len(s)) + s)
    head = b"DCM1" + struct.pack("<II", DCM_VERSION, cf.crc & 0xFFFFFFFF)
    return head + b"".join(table) + b"".join(body)


def runtime_bytes(cf: CollisionFile) -> int:
    """Heap the original engine structures take on the SH-4 (without node refs)."""
    total = 0
    for m in cf.models:
        total += len(m.vertices) * 24 + len(m.edges) * 36 + len(m.nodes) * 28
        total += sum(60 + 4 * (len(p.edges) - 1) for p in m.polygons)
        total += sum(60 + 16 * (len(b.planes) - 1) for b in m.brushes)
    return total


# ---------------------------------------------------------------------------
# Segments: the world model (the first model) split along portal areas

POLYGON_BYTES, BRUSH_BYTES = 60, 60   # sizeof(cm_polygon_t), sizeof(cm_brush_t) on 32 bit
_START = re.compile(rb'\{[^{}]*"classname"\s+"info_player_start"[^{}]*\}')
_ORIGIN = re.compile(rb'"origin"\s+"([^"]*)"')


def player_start(map_data: bytes):
    """Origin of the first info_player_start, or None."""
    m = _START.search(map_data)
    if not m:
        return None
    o = _ORIGIN.search(m.group(0))
    return tuple(float(x) for x in o.group(1).split()) if o else None


def item_bounds(m: Model):
    """Bounds of every polygon, then every brush."""
    return [p.bounds for p in m.polygons] + [b.bounds for b in m.brushes]


def item_cost(m: Model) -> list[int]:
    """Heap of each polygon and brush on the Dreamcast, its edges and vertices
    spread over the polygons."""
    shared = len(m.vertices) * 24 + len(m.edges) * 36
    total_edges = max(1, sum(len(p.edges) for p in m.polygons))
    cost = [POLYGON_BYTES + 4 * (len(p.edges) - 1) + shared * len(p.edges) // total_edges
            for p in m.polygons]
    cost += [BRUSH_BYTES + 16 * (len(b.planes) - 1) for b in m.brushes]
    return cost


def subset_model(m: Model, polys: list[int], brushes: list[int]) -> Model:
    """The model with only the given polygons and brushes, its edges and
    vertices renumbered. Edge 0 stays the unused edge the engine expects."""
    edge_map = {0: 0}
    vert_map: dict[int, int] = {}
    out = Model(m.name, nodes=m.nodes)
    out.edges.append(m.edges[0] if m.edges else (0, 0, 0, 0))
    for i in polys:
        p = m.polygons[i]
        for e in p.edges:
            a = abs(e)
            if a not in edge_map:
                edge_map[a] = len(out.edges)
                v0, v1, internal, users = m.edges[a]
                for v in (v0, v1):
                    if v not in vert_map:
                        vert_map[v] = len(out.vertices)
                        out.vertices.append(m.vertices[v])
                out.edges.append((vert_map[v0], vert_map[v1], internal, users))
        out.polygons.append(Polygon([edge_map[abs(e)] * (1 if e >= 0 else -1) for e in p.edges],
                                    p.plane, p.bounds, p.material))
    if not out.vertices and m.vertices:
        out.vertices.append(m.vertices[0])
    out.brushes = [m.brushes[i] for i in brushes]
    out.polygon_memory = sum(POLYGON_BYTES + 4 * (len(p.edges) - 1) for p in out.polygons)
    out.brush_memory = sum(BRUSH_BYTES + 16 * (len(b.planes) - 1) for b in out.brushes)
    return out


def split_world(cf: CollisionFile, proc, budget: int, start=None):
    """Split the world model into segments of at most `budget` bytes.

    Returns (files, start_index, info): one CollisionFile per segment with the
    world subset and all other models, and the segment holding `start`.
    Items in solid space (no area) go into every segment."""
    import numpy as np
    from d3dc import segment as segmod
    world = cf.models[0]
    bounds = np.array(item_bounds(world), np.float32).reshape(-1, 6)
    cost = item_cost(world)
    area = segmod.assign_to_areas(proc, bounds) if len(bounds) else np.zeros(0, int)
    area_cost: dict[int, int] = {}
    for a, c in zip(area, cost):
        if a >= 0:
            area_cost[int(a)] = area_cost.get(int(a), 0) + c
    segs = segmod.plan(proc, area_cost, budget)
    start_seg = 0
    if start is not None:
        sa = int(proc.point_in_area(np.array([start], np.float32))[0])
        for i, s in enumerate(segs):
            if sa in s.areas:
                start_seg = i
    npoly = len(world.polygons)
    files = []
    for s in segs:
        areas = set(s.areas)
        sel = [i for i, a in enumerate(area) if a < 0 or int(a) in areas]
        sub = subset_model(world, [i for i in sel if i < npoly], [i - npoly for i in sel if i >= npoly])
        files.append(CollisionFile(cf.crc, [sub] + cf.models[1:]))
    info = {"segments": len(segs), "unassigned": int((area < 0).sum()), "items": len(area),
            "cost": [s.cost for s in segs]}
    return files, start_seg, info


def prune_nodes(nodes: list[tuple[int, float]], bounds) -> list[tuple[int, float]]:
    """The node tree (preorder) without subtrees that no item reaches.

    A child whose region no item bounds touch is dropped and its parent
    replaced by the other child. The engine filters the items into whatever
    tree it gets, so the result stays correct; only empty space is merged."""
    import numpy as np
    b = np.asarray(bounds, np.float32).reshape(-1, 6)
    # tree from preorder
    children = {}
    stack = []
    for i, (ptype, _) in enumerate(nodes):
        if stack:
            parent = stack[-1]
            children.setdefault(parent, []).append(i)
            if len(children[parent]) == 2:
                stack.pop()
        if ptype != -1:
            stack.append(i)
    out: list[tuple[int, float]] = []

    def walk(i, idx):
        # returns the subtree for items idx as a preorder list
        ptype, dist = nodes[i]
        if ptype == -1 or not len(idx):
            return [(-1, 0.0)]
        c0, c1 = children[i]
        front = idx[b[idx, 3 + ptype] >= dist]     # touches children[0] (>= dist side)
        back = idx[b[idx, ptype] <= dist]          # touches children[1]
        if not len(front):
            return walk(c1, back)
        if not len(back):
            return walk(c0, front)
        return [(ptype, dist)] + walk(c0, front) + walk(c1, back)

    import sys
    sys.setrecursionlimit(max(10000, sys.getrecursionlimit()))
    out = walk(0, np.arange(len(b))) if nodes else []
    return out
