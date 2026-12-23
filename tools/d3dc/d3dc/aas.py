"""AI navigation files (.aas48, ...) of compiled Doom 3 maps.

Parses the text format and writes the binary form the Dreamcast engine
loads instead (<file>.dcb, see AASFile_dc.cpp). For map segments only what
lies inside the segment is kept: all areas stay in the list (their numbers
are used everywhere), but outside they have no faces, reachabilities and
places in the tree. AI cannot route into segments that are not loaded.

<file>.dcb layout, little endian, counts as u32:
  "DAS1" u32 version u32 crc, u32 length + settings block text ("{ ... }")
  planes: n, f32 x4 | vertices: n, f32 x3 | edges: n, i32 x2
  edgeIndex: n, i32 | faces: n, i32 x6 | faceIndex: n, i32
  areas: n, per area i32 x6 (flags contents firstFace numFaces cluster
    clusterAreaNum), u32 numReach, per reach: i32 travelType toArea,
    f32 start[3] end[3], i32 edgeNum travelTime; for TFL_SPECIAL also u32
    numPairs and u16-length strings key, value
  nodes: n, i32 x3 | portals: n, i32 x5 | portalIndex: n, i32
  clusters: n, i32 x4
"""
from __future__ import annotations

import re
import struct
from dataclasses import dataclass, field

DAS_VERSION = 2
TFL_SPECIAL = 1 << 12

_TOKEN = re.compile(rb'"([^"]*)"|([{}()])|([^\s{}()"]+)')


@dataclass
class Reach:
    travel_type: int
    to_area: int
    start: tuple
    end: tuple
    edge: int
    time: int
    special: list = field(default_factory=list)   # [(key, value)]


@dataclass
class AASFile:
    crc: int
    settings: bytes
    planes: list
    vertices: list
    edges: list
    edge_index: list
    faces: list
    face_index: list
    areas: list           # (flags, contents, firstFace, numFaces, cluster, clusterAreaNum)
    reach: list           # per area: list[Reach]
    nodes: list
    portals: list
    portal_index: list
    clusters: list


class _T:
    def __init__(self, data: bytes, pos: int):
        self.toks = [(m.group(1), m.group(2) or m.group(3)) for m in _TOKEN.finditer(data, pos)]
        self.i = 0

    def w(self) -> bytes:
        s, w = self.toks[self.i]
        self.i += 1
        if w is None:
            raise SyntaxError("unexpected string %r" % s)
        return w

    def s(self) -> bytes:
        s, w = self.toks[self.i]
        self.i += 1
        if s is None:
            raise SyntaxError("expected string, got %r" % w)
        return s

    def peek(self):
        return self.toks[self.i][1] if self.i < len(self.toks) else None

    def expect(self, x: bytes):
        got = self.w()
        if got != x:
            raise SyntaxError("expected %r, got %r" % (x, got))

    def i_(self) -> int:
        return int(self.w())

    def f(self) -> float:
        return float(self.w())

    def tup(self, n, conv):
        self.expect(b"(")
        v = tuple(conv() for _ in range(n))
        self.expect(b")")
        return v

    def done(self):
        return self.i >= len(self.toks)


def parse_aas(data: bytes) -> AASFile:
    m = re.match(rb'\s*DewmAAS\s+"1\.07"\s+(\d+)\s+', data)
    if not m:
        raise SyntaxError("not a DewmAAS 1.07 file")
    crc = int(m.group(1))
    # settings block, kept as text
    s0 = data.index(b"settings", m.end())
    b0 = data.index(b"{", s0)
    depth, j = 0, b0
    while True:
        c = data[j:j + 1]
        if c == b"{":
            depth += 1
        elif c == b"}":
            depth -= 1
            if depth == 0:
                break
        j += 1
    settings = data[b0:j + 1]
    t = _T(data, j + 1)
    out = AASFile(crc, settings, [], [], [], [], [], [], [], [], [], [], [], [])

    def section(n_fields, conv, target):
        n = t.i_()
        t.expect(b"{")
        for _ in range(n):
            t.i_()
            v = t.tup(n_fields, conv)
            target.append(v[0] if n_fields == 1 else v)
        t.expect(b"}")

    while not t.done():
        name = t.w()
        if name == b"planes":
            section(4, t.f, out.planes)
        elif name == b"vertices":
            section(3, t.f, out.vertices)
        elif name == b"edges":
            section(2, t.i_, out.edges)
        elif name == b"edgeIndex":
            section(1, t.i_, out.edge_index)
        elif name == b"faces":
            section(6, t.i_, out.faces)
        elif name == b"faceIndex":
            section(1, t.i_, out.face_index)
        elif name == b"nodes":
            section(3, t.i_, out.nodes)
        elif name == b"portals":
            section(5, t.i_, out.portals)
        elif name == b"portalIndex":
            section(1, t.i_, out.portal_index)
        elif name == b"clusters":
            section(4, t.i_, out.clusters)
        elif name == b"areas":
            n = t.i_()
            t.expect(b"{")
            for _ in range(n):
                t.i_()
                out.areas.append(t.tup(6, t.i_))
                nr = t.i_()
                t.expect(b"{")
                rl = []
                for _ in range(nr):
                    tt, to = t.i_(), t.i_()
                    st, en = t.tup(3, t.f), t.tup(3, t.f)
                    r = Reach(tt, to, st, en, t.i_(), t.i_())
                    if tt == TFL_SPECIAL:
                        t.expect(b"{")
                        while t.peek() != b"}":
                            # keys are plain words or strings
                            s, w = t.toks[t.i]
                            t.i += 1
                            r.special.append((s if s is not None else w, t.s()))
                        t.expect(b"}")
                    rl.append(r)
                t.expect(b"}")
                out.reach.append(rl)
            t.expect(b"}")
        else:
            raise SyntaxError("unknown AAS section %r" % name)
    return out


def area_centres(a: AASFile):
    """Mean of the vertices of each area's faces (area 0 stays at 0)."""
    import numpy as np
    verts = np.array(a.vertices, np.float32).reshape(-1, 3)
    out = np.zeros((len(a.areas), 3), np.float32)
    for n, (_, _, first_face, num_faces, _, _) in enumerate(a.areas):
        idx = []
        for k in range(first_face, first_face + num_faces):
            f = a.faces[abs(a.face_index[k])]
            for e in range(f[4], f[4] + f[5]):
                idx.extend(a.edges[abs(a.edge_index[e])])
        if idx:
            out[n] = verts[idx].mean(0)
    return out


def assign(a: AASFile, place) -> list[int]:
    """The render area of each AAS area. place[i] is the one its centre lies
    in, -1 for none: those get the one of the nearest connected area that has
    one. -2: not connected to any place, such as the areas around the outside
    of a map."""
    from collections import deque
    out = [int(p) if p >= 0 else -2 for p in place]
    links: list[list[int]] = [[] for _ in out]
    for i, rl in enumerate(a.reach):
        for r in rl:
            links[i].append(r.to_area)
            links[r.to_area].append(i)
    todo = deque(i for i, p in enumerate(out) if p >= 0)
    while todo:
        i = todo.popleft()
        for k in links[i]:
            if out[k] == -2:
                out[k] = out[i]
                todo.append(k)
    return out


def prune(a: AASFile, keep) -> AASFile:
    """A copy with only what belongs to the areas keep[i] is true for. The
    other areas stay in the list, empty; places in them count as solid."""
    import copy
    keep = [bool(k) and i > 0 for i, k in enumerate(keep)]
    b = copy.copy(a)

    # tree: children > 0 nodes, < 0 areas, 0 solid
    new_nodes = [a.nodes[0] if a.nodes else (0, 0, 0)]

    def child(c):
        if c <= 0:
            return c if c and keep[-c] else 0
        plane, x, y = a.nodes[c]
        at = len(new_nodes)
        new_nodes.append(None)
        kids = child(x), child(y)
        if kids == (0, 0) and at > 1:
            del new_nodes[at:]
            return 0
        new_nodes[at] = (plane, *kids)
        return at

    if len(a.nodes) > 1:
        child(1)
    b.nodes = new_nodes

    class Pick:                                     # number 0 is never used
        def __init__(self, src):
            self.src, self.new, self.out = src, {0: 0}, list(src[:1])

        def __call__(self, n):
            k = abs(n)
            if k not in self.new:
                self.new[k] = len(self.out)
                self.out.append(self.src[k])
            return self.new[k] if n >= 0 else -self.new[k]

    faces, edges, verts = Pick(a.faces), Pick(a.edges), Pick(a.vertices)
    b.face_index = list(a.face_index[:1])
    b.areas = []
    for i, (flags, contents, first, num, cluster, cnum) in enumerate(a.areas):
        if keep[i]:
            b.areas.append((flags, contents, len(b.face_index), num, cluster, cnum))
            b.face_index += [faces(n) for n in a.face_index[first:first + num]]
        else:
            b.areas.append((flags, contents, 0, 0, cluster, cnum))
    b.edge_index = list(a.edge_index[:1])
    out = []
    for n, (plane, flags, a0, a1, first, num) in enumerate(faces.out):
        out.append((plane, flags, a0, a1, len(b.edge_index), num))
        b.edge_index += [edges(e) for e in a.edge_index[first:first + num]]
    b.reach = [[Reach(r.travel_type, r.to_area, r.start, r.end, edges(r.edge), r.time, r.special)
                for r in rl if keep[r.to_area]] if keep[i] else [] for i, rl in enumerate(a.reach)]
    # edge 0 is unused, some files have garbage there
    b.edges = [(0, 0)] * min(1, len(edges.out)) + [(verts(x), verts(y)) for x, y in edges.out[1:]]
    b.vertices = verts.out

    # planes come in pairs, the second one is the first turned round
    pairs: dict[int, int] = {}

    def plane(n):
        return pairs.setdefault(n >> 1, len(pairs)) * 2 + (n & 1)

    # face 0 and node 0 are unused as well. A plane number that does not exist would move all others.
    plane(0)
    b.faces = [(0, 0, 0, 0, 0, 0)] * min(1, len(out)) + [(plane(f[0]), *f[1:]) for f in out[1:]]
    b.nodes = b.nodes[:1] + [(plane(n[0]), *n[1:]) for n in b.nodes[1:]]
    b.planes = [p for k in pairs for p in a.planes[2 * k:2 * k + 2]]
    return b


def empty(a: AASFile) -> AASFile:
    """No areas at all, for a type nobody uses in a map segment."""
    import copy
    b = copy.copy(prune(a, [False] * len(a.areas)))
    b.areas, b.reach = a.areas[:1], [[]]
    b.portals, b.portal_index, b.clusters = a.portals[:1], [], a.clusters[:1]
    return b


def num_reach(a: AASFile) -> int:
    return sum(len(r) for r in a.reach)


_REACH = struct.Struct("<2i6f2i")


def area_bytes(a: AASFile) -> list[int]:
    """What each area takes on the heap of the Dreamcast, about: itself, its
    part of the tree, faces with their edges and planes, reachabilities and
    the table of travel times from each way in to each way out"""
    ways_in = [0] * len(a.areas)
    for rl in a.reach:
        for r in rl:
            ways_in[r.to_area] += 1
    return [90 + 45 * ar[3] + 56 * len(rl) + 2 * n * len(rl)
            for ar, rl, n in ((ar, rl, max(1, w)) for ar, rl, w in zip(a.areas, a.reach, ways_in))]


def _reach_bytes(rl) -> bytes:
    out = [struct.pack("<I", len(rl))]
    for r in rl:
        out.append(_REACH.pack(r.travel_type, r.to_area, *r.start, *r.end, r.edge, r.time))
        if r.travel_type == TFL_SPECIAL:
            out.append(struct.pack("<I", len(r.special)))
            for k, v in r.special:
                out.append(struct.pack("<H", len(k)) + k + struct.pack("<H", len(v)) + v)
    return b"".join(out)


def write_dcb(a: AASFile) -> bytes:
    out = [b"DAS1", struct.pack("<III", DAS_VERSION, a.crc & 0xFFFFFFFF, len(a.settings)), a.settings]

    def sec(rows, fmt):
        out.append(struct.pack("<I", len(rows)))
        st = struct.Struct("<" + fmt)
        out.append(b"".join(st.pack(*r) if isinstance(r, tuple) else st.pack(r) for r in rows))

    sec(a.planes, "4f")
    sec(a.vertices, "3f")
    sec(a.edges, "2i")
    sec(a.edge_index, "i")
    sec(a.faces, "6i")
    sec(a.face_index, "i")
    out.append(struct.pack("<I", len(a.areas)))
    for area, rl in zip(a.areas, a.reach):
        out.append(struct.pack("<6i", *area))
        out.append(_reach_bytes(rl))
    sec(a.nodes, "3i")
    sec(a.portals, "5i")
    sec(a.portal_index, "i")
    sec(a.clusters, "4i")
    return b"".join(out)
