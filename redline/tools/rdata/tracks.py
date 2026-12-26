"""Readers for the tracks: TRK/COL (second game) and FRD (third and fourth).

(c) 2026 Pascal Papara. GPL v3. Formats as in LibOpenNFS (MIT licence).
"""
from __future__ import annotations

import os
import re
import struct

import numpy as np

from . import menus, audio, sky
from .archive import FormatError, read_fsh
from .scene import Block, Mover, Quads, Track

FIX = 1 / 65536
CORNERS = np.array(((0, 0), (1, 0), (1, 1), (0, 1)), np.float32)


class Reader:
    def __init__(self, data: bytes, at: int = 0):
        self.data, self.at = data, at

    def arr(self, dtype, n=1):
        dtype = np.dtype(dtype)
        if n < 0 or self.at + dtype.itemsize * n > len(self.data):
            raise FormatError("the track ends too early")
        a = np.frombuffer(self.data, dtype, n, self.at)
        self.at += dtype.itemsize * n
        return a

    def u32(self):
        return int(self.arr("<u4")[0])

    def skip(self, n):
        self.at += n


def _light(v):
    """0xAARRGGBB"""
    return np.stack((v >> 16 & 255, v >> 8 & 255, v & 255), -1).astype(np.uint8)


def _check(q: Quads, nv: int, ntex: int) -> Quads:
    """without quads that point nowhere"""
    if not len(q.v):
        return q
    ok = (q.v.max(1) < nv) & (q.tex >= 0) & (q.tex < ntex)
    return q if ok.all() else Quads(q.v[ok], q.tex[ok], q.uv[ok])


class Builder:
    """collects the vertices and quads of one block"""
    def __init__(self):
        self.v, self.c, self.high, self.low, self.road, self.n = [], [], [], [], [], 0

    def verts(self, v, c=None):
        first, v = self.n, np.asarray(v, np.float32).reshape(-1, 3)
        self.v.append(v)
        self.c.append(np.full((len(v), 3), 255, np.uint8) if c is None else c)
        self.n += len(v)
        return first

    def block(self, ntex):
        v, lists = np.concatenate(self.v).astype(np.float64), [_check(Quads.join(q), self.n, ntex) for q in (self.high, self.low, self.road)]
        good = (np.abs(v) < 1e5).all(1)
        if not good.any():
            raise FormatError("a part of the track without a position")
        if not good.all():              # corners that were never written: what hangs on them goes
            v[~good] = v[good][0]
            for k, q in enumerate(lists):
                ok = good[q.v].all(1)
                lists[k] = Quads(q.v[ok], q.tex[ok], q.uv[ok])
        return Block(v.astype(np.float32), np.concatenate(self.c), *lists)


# ------------------------------------------------------------ third game
MOVERS, MOVE = 60, np.dtype([("at", "<i4", 3), ("q", "<i2", 4)])
POLY3 = np.dtype([("v", "<u2", 4), ("tex", "<u2"), ("hs", "<u2"), ("flags", "u1"), ("anim", "u1")])
TEX3 = np.dtype([("w", "<u2"), ("h", "<u2"), ("u1", "<u4"), ("uv", "<f4", (4, 2)), ("u2", "<u4"), ("lane", "u1"), ("qfs", "<u2")])


def _keys(r: Reader, n: int, wait: int):
    """where something that moves is, and the seconds between"""
    k = r.arr(MOVE, n)
    at, q = k["at"] * FIX, k["q"] / 16384
    size = np.linalg.norm(q, axis=1, keepdims=True)
    q = np.where(size > .1, q / np.maximum(size, .1), (0, 0, 0, 1.0))
    if not np.isfinite(at).all():
        raise FormatError("damaged moving object")
    return np.concatenate((at, q), 1), min(max(wait, 1), 640) / 64


def _frd3(r: Reader, nblocks: int):
    raw = []
    for _ in range(nblocks):
        r.skip(60)
        nv = r.u32()
        r.skip(20)
        verts, light = r.arr("<f4", nv * 3).reshape(-1, 3), r.arr("<u4", nv)
        r.skip(4 * 0x12C)
        first, npos, npoly, nroad, nx, npo, nsnd, nlight = (int(x) for x in r.arr("<u4", 8))
        r.skip(npos * 8 + npoly * 8 + nroad * 12 + nx * 20 + npo * 20 + nsnd * 16 + nlight * 16)
        raw.append((verts, light, first, npos))
    polys = []
    for _ in range(nblocks):
        lists = []
        for _ in range(7):
            n = r.u32()
            if n and r.u32() != n:
                raise FormatError("damaged list of polygons")
            lists.append(r.arr(POLY3, n))
        objects = []
        for _ in range(4):
            if r.u32():
                for _ in range(r.u32()):
                    if r.u32() == 1:
                        objects.append(r.arr(POLY3, r.u32()))
        polys.append((lists, objects))
    extra, moves = [], []
    for _ in range(4 * nblocks + 1):
        group = []
        for _ in range(r.u32()):
            kind = r.u32()
            r.skip(8)
            if kind == 4:
                at = r.arr("<f4", 3).copy()
                r.skip(4)
            elif kind == 3:
                r.skip(20)
                n, wait = (int(x) for x in r.arr("<u2", 2))
                if not n:
                    raise FormatError("moving object without a position")
                moves.append(_keys(r, n, wait))
                at = moves[-1]
            else:
                raise FormatError("unknown object on the track")
            nv = r.u32()
            verts, light = r.arr("<f4", nv * 3).reshape(-1, 3), r.arr("<u4", nv)
            group.append((verts, light, r.arr(POLY3, r.u32()), at) if kind == 3 else (verts + at, light, r.arr(POLY3, r.u32()), None))
        extra.append(group)
    tex = r.arr(TEX3, r.u32())
    return raw, polys, extra, tex


def _quads3(p, tex, ntex, mirror=False):
    p = p[p["tex"] < len(tex)]
    t = tex[p["tex"]]
    ok = (t["lane"] == 0) & (t["qfs"] < ntex)            # the pictures of the lanes are elsewhere
    uv = np.clip(np.nan_to_num(t["uv"][ok]), -8, 8).astype(np.float32)
    if mirror:
        uv[:, :, 0] = 1 - uv[:, :, 0]
    return Quads(p["v"][ok].astype(int), t["qfs"][ok].astype(int), uv)


def _lift(b, verts, light, q, up=.04):
    """lines on the road: with corners of their own a little above it"""
    if len(q.v):
        used, index = np.unique(q.v, return_inverse=True)
        at = b.verts(verts[used] + np.array((0, up, 0), np.float32), light[used])
        q = Quads(index.reshape(-1, 4) + at, q.tex, q.uv)
        b.high.append(q)
        b.low.append(q)


def _apart(v, light, p, by=.02):
    """the front and the back of a sign lie in one place: each a little to the side it is seen from"""
    places, twins = {}, set()
    for i, q in enumerate(p["v"]):
        if q.max() < len(v):
            places.setdefault(tuple(sorted(map(tuple, np.rint(np.nan_to_num(v[q]).clip(-1e6, 1e6) * 20).astype(int)))), []).append(i)
    for some in places.values():
        n = [np.cross(v[q[1]] - v[q[0]], v[q[2]] - v[q[0]]) for q in p["v"][some]]
        for a in range(len(some)):
            for b in range(a):
                if n[a] @ n[b] < 0:
                    twins |= {some[a], some[b]}
    if not twins:
        return v, light, p
    p, more, shine = p.copy(), [v], [light]
    for k, i in enumerate(sorted(twins)):
        c = v[p["v"][i]]
        n = np.cross(c[1] - c[0], c[2] - c[0])
        more.append(c - n / (np.linalg.norm(n) + 1e-9) * by)
        shine.append(light[p["v"][i]])
        p["v"][i] = len(v) + 4 * k + np.arange(4)
    return np.concatenate(more).astype(np.float32), np.concatenate(shine), p


def _add_lines(pics, marks):
    """behind the pictures of the track: number of the first, None if there are none"""
    if not any(m is not None for m in marks):
        return None
    first = len(pics)
    pics += [m if m is not None else np.zeros((8, 8, 4), np.uint8) for m in marks]
    return first


def col_blocks(data: bytes) -> dict:
    """number -> (records, position of the first)"""
    if data[:4] != b"COLL" or struct.unpack_from("<I", data, 4)[0] != 11:
        raise FormatError("not a COL file")
    out = {}
    for off in struct.unpack_from(f"<{struct.unpack_from('<I', data, 12)[0]}I", data, 16):
        _, kind, n = struct.unpack_from("<IHH", data, 16 + off)
        out[kind] = n, 24 + off
    return out


VROAD3 = np.dtype([("at", "<i4", 3), ("u", "<u4"), ("normal", "i1", 4), ("ahead", "i1", 4), ("right", "i1", 4), ("lw", "<u4"), ("rw", "<u4")])
VROAD2 = np.dtype([("at", "<i4", 3), ("normal", "i1", 3), ("ahead", "i1", 3), ("right", "i1", 3), ("z", "u1"), ("block", "<u2"),
                   ("u", "<u2"), ("lw", "<u2"), ("rw", "<u2"), ("crash", "<u2"), ("u2", "<u4")])


def load3(frd: bytes, col: bytes, qfs: bytes, name: str, marks=()) -> Track:
    pics = [p.rgba for p in read_fsh(qfs)]
    ntex, line = len(pics), _add_lines(pics, marks)
    r = Reader(frd, 28)
    n = r.u32() + 1
    if not 1 <= n <= 500:
        raise FormatError("not a FRD track")
    raw, polys, extra, tex = _frd3(r, n)
    where = col_blocks(col)
    if 15 not in where:
        raise FormatError("the COL file does not describe the road")
    road = np.frombuffer(col, VROAD3, *where[15])
    blocks, movers, node_block = [], [], np.zeros(len(road), int)
    for i, (verts, light, first, npos) in enumerate(raw):
        node_block[first:first + npos] = i
        b = Builder()
        b.verts(verts, _light(light))
        lists, objects = polys[i]
        for k in (4, 5):
            b.high.append(_quads3(lists[k], tex, ntex))
        b.road.append(b.high[0])
        for k in (0, 1):
            b.low.append(_quads3(lists[k], tex, ntex))
        if line is not None:
            p = lists[6][(lists[6]["tex"] < len(tex)) & (lists[6]["v"].max(1, initial=0) < len(verts))]
            t = tex[p["tex"]]
            on = (t["lane"] != 0) & (t["qfs"] < len(marks))
            p, t = p[on], t[on]
            _lift(b, verts, _light(light), Quads(p["v"].astype(int), line + t["qfs"].astype(int), np.clip(np.nan_to_num(t["uv"]), -8, 8).astype(np.float32)))
        for o in objects:
            b.high.append(_quads3(o, tex, ntex))
            b.low.append(b.high[-1])
        # four groups for each block; the one after the last belongs to all
        for group in extra[4 * i:4 * i + 4] + (extra[-1:] if i == n - 1 else []):
            for v, l, p, moving in group:
                v, l, p = _apart(v, l, p)
                if moving is not None and len(p):
                    m = Builder()
                    m.high.append(_quads3(p, tex, ntex, True).moved(m.verts(v, _light(l))))
                    movers.append(Mover(m.block(len(pics)), *moving))
                    continue
                b.high.append(_quads3(p, tex, ntex, True).moved(b.verts(v, _light(l))))
                b.low.append(b.high[-1])
        blocks.append(b.block(len(pics)))
    return Track(name, pics, blocks, road["at"] * FIX, road["right"][:, :3] / 128, road["lw"] * FIX, road["rw"] * FIX, node_block,
                 flat=set() if line is None else set(range(line, len(pics))), movers=movers[:MOVERS])


# ----------------------------------------------------------- fourth game
POLY4 = np.dtype([("v", "<u2", 4), ("tex", "<u2"), ("flags", "<u2"), ("anim", "u1")])
HEAD4 = np.dtype([("sz", "<u4", 11), ("u1", "<u4", 11), ("nv", "<u4"), ("u2", "<u4", 7), ("centre", "<f4", 3), ("box", "<f4", 12), ("near", "<u4", 300),
                  ("nobj", "<u4", (4, 2)), ("npoly", "<u4"), ("lo", "<f4", 3), ("hi", "<f4", 3), ("u3", "<u4"), ("npos", "<u4"),
                  ("nx", "<u4", 2), ("npo", "<u4", 2), ("nsnd", "<u4", 2), ("nlight", "<u4", 2), ("near2", "<u4", 8)])
XHEAD4 = np.dtype([("type", "<u4"), ("index", "<u4"), ("u1", "<u4"), ("at", "<f4", 3), ("size", "<u4"), ("u2", "<u4"), ("nv", "<u4"),
                   ("u3", "<u4", 2), ("npoly", "<u4"), ("u4", "<u4")])
VROAD4 = np.dtype([("at", "<f4", 3), ("normal", "<f4", 3), ("ahead", "<f4", 3), ("right", "<f4", 3), ("lw", "<f4"), ("rw", "<f4"), ("u", "<u4", 7)])


def _quads4(p):
    f = p["flags"].astype(int)
    uv = CORNERS[((np.arange(4)[None] ^ 1) + (f[:, None] >> 2 & 3)) % 4].copy()
    uv[f & 0x10 != 0, :, 0] = 1 - uv[f & 0x10 != 0, :, 0]
    uv[f & 0x20 != 0, :, 1] = 1 - uv[f & 0x20 != 0, :, 1]
    return Quads(p["v"].astype(int), (p["tex"] & 0x7FF).astype(int), uv)


def _objects4(r: Reader, n: int):
    out = []
    for h in r.arr(XHEAD4, n):
        at, moving = h["at"], None
        if h["type"] == 3:
            r.skip(4)
            keys, wait = (int(x) for x in r.arr("<u2", 2))
            moving = _keys(r, keys, wait) if keys else None
        elif h["type"] == 6:
            at = r.arr("<f4", 3)
            r.skip(60)
        nv = int(h["nv"])
        verts, light = r.arr("<f4", nv * 3).reshape(-1, 3), r.arr("<u4", nv)
        out.append((verts if moving else verts + at, light, r.arr(POLY4, int(h["npoly"])), moving[0][0, :3] if moving else at, moving))
    return out


def load4(frd: bytes, qfs: bytes, name: str, marks=()) -> Track:
    pics = [p.rgba for p in read_fsh(qfs) if not any("<mirrored>" in t for t in p.texts)]
    line = _add_lines(pics, marks)
    r = Reader(frd, 28)
    n, nroad = r.u32() + 1, r.u32()
    if not 1 < n <= 500 or (nroad + 7) // 8 != n:
        raise FormatError("not a FRD track")
    road, heads, builders, movers = r.arr(VROAD4, nroad), r.arr(HEAD4, n), [], []
    for h in heads:
        nv, b = int(h["nv"]), Builder()
        verts, light = r.arr("<f4", nv * 3).reshape(-1, 3), r.arr("<u4", nv)
        b.verts(verts, _light(light))
        r.skip(int(h["npoly"]) * 24 + sum(int(h[k][0]) * s for k, s in (("nx", 20), ("npo", 20), ("nsnd", 16), ("nlight", 16))))
        lists = [_quads4(r.arr(POLY4, int(k))) for k in h["sz"]]
        b.high += [lists[k] for k in (4, 5, 7, 8, 9, 10)]
        b.road.append(lists[4])
        b.low += [lists[k] for k in (0, 1, 7, 8, 9, 10)]
        if line is not None:
            q = _check(lists[6], nv, len(marks))
            _lift(b, verts, _light(light), Quads(q.v, q.tex + line, q.uv))
        for k in h["nobj"][:, 0]:
            _add4(b, _objects4(r, int(k)), movers, len(pics))
        builders.append(b)
    for _ in range(2):
        for o in _objects4(r, r.u32()):         # belong to the nearest block
            _add4(builders[int(np.argmin(((heads["centre"] - o[3]) ** 2).sum(1)))], [o], movers, len(pics))
    return Track(name, pics, [b.block(len(pics)) for b in builders], road["at"].astype(float), road["right"].astype(float),
                 road["lw"].astype(float), road["rw"].astype(float), np.arange(nroad) // 8, flat=set() if line is None else set(range(line, len(pics))),
                 movers=movers[:MOVERS])


def _add4(b, objects, movers, ntex):
    for v, l, p, _, moving in objects:
        v, l, p = _apart(v, l, p)
        if moving and len(p):
            m = Builder()
            m.high.append(_quads4(p).moved(m.verts(v, _light(l))))
            movers.append(Mover(m.block(ntex), *moving))
            continue
        b.high.append(_quads4(p).moved(b.verts(v, _light(l))))
        b.low.append(b.high[-1])


# ----------------------------------------------------------- second game
POLY2 = np.dtype([("tex", "<i2"), ("back", "<i2"), ("v", "u1", 4)])
TEX2 = np.dtype([("qfs", "<u2"), ("turn", "<u2"), ("light", "u1", 3), ("dark", "u1", 3)])


def _turn2(flags: int):
    """which corner of the picture each vertex gets"""
    f, order = flags >> 8, [0, 1, 2, 3]
    if f & 0x10:
        order = [1, 0, 3, 2]
    elif f & 0x40:
        order = [3, 2, 1, 0]
    turn = 0
    if f & 2:
        turn = 1 if order[1] >= order[0] else 3
    elif f & 4:
        turn = 2
    elif f & 8:
        turn = 3 if order[0] <= order[1] else 1
    order = order[turn:] + order[:turn]
    return [order.index(v ^ 1) for v in range(4)]


def _quads2(p, tex):
    p = p[(p["tex"] >= 0) & (p["tex"] < len(tex))]
    t = tex[p["tex"]]
    uv = CORNERS[np.array([_turn2(int(f)) for f in t["turn"]], int).reshape(-1, 4)]
    return Quads(p["v"].astype(int), t["qfs"].astype(int), uv)


def _structures(data, n, at):
    out = []
    for _ in range(n):
        size, nv, npoly = struct.unpack_from("<IHH", data, at)
        out.append((np.frombuffer(data, "<i2", nv * 3, at + 8).reshape(-1, 3) / 256, np.frombuffer(data, POLY2, npoly, at + 8 + nv * 6)))
        if size < 8:
            raise FormatError("damaged object on the track")
        at += size
    return out


def _places(data, n, at):
    out = []
    for _ in range(n):
        size, kind, ref = struct.unpack_from("<HBB", data, at)
        if kind in (1, 4):
            out.append((ref, np.frombuffer(data, "<i4", 3, at + 4) * FIX))
        elif kind == 3 and struct.unpack_from("<H", data, at + 4)[0]:
            out.append((ref, np.frombuffer(data, "<i4", 3, at + 8) * FIX))
        if size < 4:
            raise FormatError("damaged object on the track")
        at += size
    return out


def load2(trk: bytes, col: bytes, qfs: bytes, name: str) -> Track:
    pics = read_fsh(qfs)
    for p in pics:                              # green, or black in the first edition, is a hole
        c = p.rgba
        c[(c[:, :, 0] == 0) & (c[:, :, 2] == 0) & ((c[:, :, 1] == 0) | (c[:, :, 1] >= 248))] = 0
    try:
        if trk[:4] != b"TRAC":
            raise FormatError("not a TRK track")
        nsuper, nblocks = struct.unpack_from("<II", trk, 24)
        if not 1 <= nblocks <= 2000 or nsuper > 2000:
            raise FormatError("not a TRK track")
        supers = struct.unpack_from(f"<{nsuper}I", trk, 32)
        refs = np.frombuffer(trk, "<i4", nblocks * 3, 32 + 4 * nsuper).reshape(-1, 3) * FIX
        where = col_blocks(col)
        tex = np.frombuffer(col, TEX2, *where[2])
        road = np.frombuffer(col, VROAD2, *where[15])
        builders = {}
        for s in supers:
            for off in struct.unpack_from(f"<{struct.unpack_from('<I', trk, s + 4)[0]}I", trk, s + 12):
                at = s + off
                nextra, serial = struct.unpack_from("<H", trk, at + 8)[0], struct.unpack_from("<I", trk, at + 12)[0]
                table, stick, _, _, own, *groups = struct.unpack_from("<I10H", trk, at + 64)
                if serial >= nblocks:
                    raise FormatError("a part of the track without a place")
                v = np.frombuffer(trk, "<i2", (stick + own) * 3, at + 88).reshape(-1, 3) / 256
                b = builders[serial] = Builder()
                b.verts(np.concatenate((v[:stick] + refs[(serial + 1) % nblocks], v[stick:] + refs[serial])))
                polys = np.frombuffer(trk, POLY2, sum(groups), at + 88 + (stick + own) * 6)
                low, mid = sum(groups[:2]), sum(groups[:4])
                b.low.append(_quads2(polys[:low], tex))
                b.high.append(_quads2(polys[mid:], tex))
                b.road.append(b.high[0])
                shapes, places = [], []
                for e in struct.unpack_from(f"<{nextra}I", trk, at + 64 + table):
                    _, kind, n = struct.unpack_from("<IHH", trk, at + e)
                    if kind == 8:
                        shapes += _structures(trk, n, at + e + 8)
                    elif kind in (7, 18, 19):
                        places += _places(trk, n, at + e + 8)
                _place2(b, shapes, places, tex)
        if len(builders) != nblocks:
            raise FormatError("parts of the track are missing")
        if 8 in where:
            for kind in (7, 18):
                if kind in where:
                    shapes = _structures(col, *where[8])
                    for p in _places(col, *where[kind]):
                        _place2(builders[int(np.argmin(((refs - p[1]) ** 2).sum(1)))], shapes, [p], tex)
    except (struct.error, ValueError, KeyError) as e:
        raise e if isinstance(e, FormatError) else FormatError("damaged track") from None
    right = road["right"] / 128
    return Track(name, [p.rgba for p in pics], [builders[i].block(len(pics)) for i in range(nblocks)], road["at"] * FIX, right,
                 road["lw"].astype(float) / 256, road["rw"].astype(float) / 256, np.minimum(road["block"].astype(int), nblocks - 1))


def _place2(b, shapes, places, tex):
    for ref, at in places:
        if ref < len(shapes) and len(shapes[ref][0]):
            v, p = shapes[ref]
            b.high.append(_quads2(p, tex).moved(b.verts(v + at)))
            b.low.append(b.high[-1])


# ---------------------------------------------------------------- folders
def _read(path):
    with open(path, "rb") as f:
        return f.read()


def generation(path: str) -> int:
    """2, 3 or 4 for a track file, 0 for something else"""
    low = path.lower()
    try:
        with open(path, "rb") as f:
            head = f.read(36)
    except OSError:
        return 0
    if low.endswith(".trk") and head[:4] == b"TRAC":
        return 2
    if low.endswith(".frd") and len(head) == 36:
        n, magic = struct.unpack_from("<Ii", head, 28)
        if n < 500:
            return 4 if 0 <= magic <= 5000 and (magic + 7) // 8 == n + 1 else 3 if magic < 0 or magic > 5000 else 0
    return 0


def _picture_file(path: str):
    """by day and in the dry: name of the track, or that and a 0"""
    folder, stem = os.path.dirname(path), os.path.splitext(os.path.basename(path))[0].lower()
    files = {n.lower(): n for n in os.listdir(folder)}
    for end in ("0.qfs", ".qfs", "0.fsh", ".fsh", "00.qfs"):
        if stem + end in files:
            return os.path.join(folder, files[stem + end])
    raise FormatError(f"the textures of {os.path.basename(path)} are missing")


def _beside(path, ending):
    base = os.path.splitext(path)[0]
    for e in (ending, ending.upper()):
        if os.path.isfile(base + e):
            return base + e
    raise FormatError(f"{os.path.basename(base)}{ending} is missing")


def _brighten(t: Track):
    """the pictures are made for a brighter way of drawing: up to twice the light, until the road is of a middle grey"""
    used = np.concatenate([b.high.tex for b in t.blocks])
    grey = np.array([p[:, :, :3][p[:, :, 3] > 127].mean() if (p[:, :, 3] > 127).any() else 128 for p in t.textures])
    light = np.concatenate([b.cols[b.high.v].mean((1, 2)) for b in t.blocks if len(b.high.v)]) / 255
    if len(used):
        gain = float(np.clip(96 / max((grey[used] * light).mean(), 1), 1, 2.2))
        t.textures = [np.dstack((255 * (p[:, :, :3] / 255) ** (1 / gain ** .75), p[:, :, 3])).astype(np.uint8) for p in t.textures]


def _ambience(path: str):
    """what is heard beside the track: the longest loop of its bank"""
    m = re.search(r"\d+", os.path.basename(os.path.dirname(path)))
    folder = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(path))))
    if not m:
        return None
    for way in (("audio", "sfx"), ("Audio", "SFX")):
        for name in (f"TRAM{int(m[0]):02d}.bnk", f"tram{int(m[0]):02d}.bnk", f"TRAM{int(m[0]):02d}.BNK"):
            p = os.path.join(folder, *way, name)
            if os.path.isfile(p):
                loops = [s for s in audio.read_bank(_read(p)).values() if s.loop]
                return max(loops, key=lambda s: s.loop[1] - s.loop[0], default=None)
    return None


def load(path: str, name: str) -> Track:
    kind = generation(path)
    marks = sky.lines(path) if kind in (3, 4) else []
    if kind == 2:
        t = load2(_read(path), _read(_beside(path, ".col")), _read(_picture_file(path)), name)
    elif kind == 3:
        t = load3(_read(path), _read(_beside(path, ".col")), _read(_picture_file(path)), name, marks)
    elif kind == 4:
        t = load4(_read(path), _read(_picture_file(path)), name, marks)
    else:
        raise FormatError(f"{os.path.basename(path)} is not a known track")
    t.origin = f"FORMAT {kind}"
    _brighten(t)
    try:                                        # a track without them is a track as well
        t.around = sky.sky4(path) if kind == 4 else (sky.sky2 if kind == 2 else sky.sky3)(path, read_fsh(_read(_picture_file(path))))
        t.sky = t.around.colours
    except (FormatError, ValueError, OSError):
        pass
    t.balls = sky.balls(path)
    t.flights = menus.find_flights(os.path.dirname(path) or ".")
    try:
        t.sound = _ambience(path)
    except (FormatError, OSError):
        pass
    return t
