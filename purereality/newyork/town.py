#!/usr/bin/env python3
"""The whole city of New York in squares of 256 m for dc/city.c, which reads those around the player from the disc.

town.py DATA OUT [--only X0,Y0,X1,Y1 in metres]: writes OUT/CITY.DAT (the squares) and OUT/CITY.IDX (where each one is, and the towers seen from afar).
DATA is the directory of sources.py.

Lengths are in units of 2 cm from the north-west corner of a square. (c) 2026 Pascal Papara. Licensed under the GPL v3."""
from __future__ import annotations

import argparse
import os
import struct
import sys
import time
from concurrent.futures import ProcessPoolExecutor
from multiprocessing import get_context

import mapbox_earcut
import numpy as np
import shapely
from PIL import Image, ImageDraw
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import dijkstra

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../convert"))
import marks  # noqa: E402
from features import CELL, HIGH, LOW, TILE, houses, land, number, shapes, wet  # noqa: E402
from scene import strips  # noqa: E402
from sources import FOOT, NUMBERS, fetch, flat, rings, table  # noqa: E402

UNIT = .02
ROAD, PAVEMENT, LOT, GRASS, WATER, SAND = range(6)
STYLES = ("tenement red tan brown white brownstone limestone loft wood garage office slab pier deco tower black grey grid glass green bands").split()
S = {n: i for i, n in enumerate(STYLES)}
HIDDEN, BLANK, FRONT = 1, 2, 0                  # of a wall: nobody sees it; no windows, it is where the next house ends
MAP = 128
G = {}                                          # what all processes share


def style_of(cls, year, tall, area, rnd):
    """What a house looks like from what it is for, when it was built and how high it is. rnd: 0 to 1, always the same for one house"""
    c, r = cls.decode()[:1], rnd
    pick = lambda *a: S[a[int(r * 997) % len(a)]]   # noqa: E731
    if tall > 90 or tall > 60 and c in "OHR":
        if year and year < 1945:
            return pick("deco", "limestone", "limestone", "deco", "tower")
        if year and year < 1985:
            return pick("black", "grid", "bands", "grey", "slab", "green", "tower")
        return pick("glass", "green", "black", "glass", "bands", "grid")
    if c in "ABZ" and tall < 14:
        if c == "A" and r < .62 or c == "B" and r < .35:
            return S["wood"]
        return pick("brownstone", "red", "tan", "brown") if year < 1935 else pick("red", "brown", "tan")
    if c == "C" or c == "S" or c == "A" or c == "B":
        if year < 1935:
            return pick("tenement", "red", "brown", "tenement", "tan", "brownstone") if tall > 11 else pick("red", "brown", "tan", "brownstone")
        return pick("red", "tan", "white", "office")
    if c in "DR":
        if year < 1945:
            return pick("tan", "limestone", "brown", "red", "tan", "limestone")
        if year < 1985:
            return pick("white", "office", "red", "slab", "tan", "white")
        return pick("office", "glass", "grid", "pier", "tower")
    if c in "EFLGU":
        return S["loft"] if c == "L" or r < .5 and tall > 7 else pick("garage", "loft", "red")
    if c in "OHIWY":
        if year < 1945:
            return pick("limestone", "limestone", "deco", "tan", "loft")
        return pick("slab", "grid", "bands", "pier", "glass", "grey") if tall > 18 else pick("office", "slab", "pier", "bands")
    if c == "K":
        return pick("limestone", "tan", "red", "bands")
    if c in "MN":
        return S["limestone"]
    return pick("red", "tan", "brown") if tall < 25 else pick("office", "slab", "pier")


def street_floor(cls, style, tall):
    """0 none, 1 shops, 2 better shops, 3 an entrance, 4 glass"""
    c = cls.decode()
    if c[:1] in "KS" or c in ("RM", "C7", "D6", "D7", "D9", "RC"):
        return 2 if tall > 40 else 1
    if tall > 60 or STYLES[style] in ("glass", "green", "black", "bands", "grid"):
        return 4
    return 3 if c[:1] in "DOHR" and tall > 18 else 0


def ground_at(p):
    """The land as the console has it: two triangles in each cell"""
    q = (p - LOW) / CELL
    h = G["land"]
    i = np.floor(q).astype(int)
    i[:, 0] = i[:, 0].clip(0, h.shape[1] - 2)
    i[:, 1] = i[:, 1].clip(0, h.shape[0] - 2)
    u, v = (q - i).T
    a, b, c, d = h[i[:, 1], i[:, 0]], h[i[:, 1], i[:, 0] + 1], h[i[:, 1] + 1, i[:, 0]], h[i[:, 1] + 1, i[:, 0] + 1]
    return np.where(u + v <= 1, a + (b - a) * u + (c - a) * v, d + (c - d) * (1 - u) + (b - d) * (1 - v))


# ---------------------------------------------------------------- all of the city at once
def roads(where):
    """Streets as they hang together: [(points n x 3, node, node, way, lanes, width, speed, up)]"""
    rows = [r for r in table(os.path.join(where, "roads.csv.gz")) if r["rw_type"] not in ("4", "7", "11", "14", "") and "," in r["the_geom"]]
    rows = [r for r in rows if r["rw_type"] in ("1", "2", "3", "9", "10", "13") and number(r["number_travel_lanes"]) > 0 and "PEDESTRIAN" not in r["full_street_name"] and "BIKE" not in r["full_street_name"]]
    lines, level = [], []
    for r in rows:
        v = np.array(NUMBERS.findall(r["the_geom"]), float).reshape(-1, 2)
        p = flat(v[:, 0], v[:, 1])
        lines.append(np.r_[p[:1], p[1:][np.linalg.norm(np.diff(p, axis=0), axis=1) > .05]])
        level.append((number(r["from_level_code"], 13), number(r["to_level_code"], 13)))
    level = np.array(level)
    level[level > 40] = 13
    ends = np.array([(*p[k], l[k]) for p, l in zip(lines, level) for k in (0, -1)])
    key = np.round(ends * (2, 2, 1)).astype(np.int64)
    _, node = np.unique(key, axis=0, return_inverse=True)
    node = node.reshape(-1, 2)
    n = node.max() + 1
    long_ = np.array([np.linalg.norm(np.diff(p, axis=0), axis=1).sum() for p in lines])
    at_level = np.full(n, 13.0)
    at_level[node[:, 0]], at_level[node[:, 1]] = level[:, 0], level[:, 1]
    g = coo_matrix((np.r_[long_, long_], (np.r_[node[:, 0], node[:, 1]], np.r_[node[:, 1], node[:, 0]])), shape=(n, n)).tocsr()
    far = dijkstra(g, indices=np.nonzero(at_level <= 13)[0], min_only=True, limit=6000)
    far[~np.isfinite(far)] = 6000
    sea = G["sea"]
    out = []
    for r, p, l, (a, b), d in zip(rows, lines, level, node, long_):
        up = max(l) > 13
        p = shapely.get_coordinates(shapely.simplify(shapely.linestrings(p), .25))
        over = shapely.intersects(sea, shapely.linestrings(p)) if len(p) > 1 else False
        lifted = up or r["rw_type"] == "3" and over
        if lifted or d > 200:
            p = shapely.get_coordinates(shapely.segmentize(shapely.linestrings(p), 24 if lifted else 120))
        if len(p) < 2:
            continue
        s = np.r_[0, np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))]
        z = ground_at(p)
        if up:
            way = np.minimum(far[a] + s, far[b] + s[-1] - s)
            off = np.maximum(np.interp(s, (0, s[-1]), l) - 13, 0) / 4 * 6.5
            wet_ = shapely.contains_xy(sea, p[:, 0], p[:, 1])
            high = np.where(wet_, 7 + .11 * np.clip(way - 60, 0, 320), 0)
            lift = np.minimum(np.maximum(off, high), .055 * way)
            z = z + lift
            if len(z) > 4:                      # no steps where the water begins
                for _ in range(6):
                    z[1:-1] = (z[:-2] + 2 * z[1:-1] + z[2:]) / 4
        lanes, wide = int(number(r["number_travel_lanes"], 1)), number(r["streetwidth"]) * FOOT
        wide = float(np.clip(wide if wide > 2.5 else 3.4 * lanes, 3.2, 40))
        way = {"TW": 0, "FT": 1, "TF": 2}.get(r["trafdir"], 3)
        below = min(l) < 13
        pieces = [(p, z)]
        if s[-1] > 420:                         # so that every piece is near its square
            cut = np.searchsorted(s, np.arange(300, s[-1] - 100, 300))
            pieces = [(p[i:j + 1], z[i:j + 1]) for i, j in zip(np.r_[0, cut], np.r_[cut, len(p) - 1]) if j > i]
        names = [a] + [n + len(out) * 4 + k for k in range(len(pieces) - 1)] + [b]
        for k, (q, h) in enumerate(pieces):
            out.append((np.c_[q, h], int(names[k]), int(names[k + 1]), way, lanes, wide, number(r["posted_speed"], 25), bool(lifted), below))
    many = np.bincount(np.array([v for r in out for v in r[1:3]]))
    out = [(*r, int(many[r[1]] > 2) | int(many[r[2]] > 2) << 1) for r in out]
    print(f"{len(out)} pieces of street, {sum(x[7] for x in out)} of them on bridges")
    return out


SEA = .8                                        # how high it lies in the city's own heights


def ashore(where):
    """The boroughs, as far as they are land"""
    out = []
    for r in table(fetch(where, "boroughs")):
        for q, _ in rings(r["the_geom"]):
            if len(q) > 3:
                out.append(shapely.make_valid(shapely.simplify(shapely.polygons(q), .5)))
    return np.array(out)


def level(high, water):
    """Rivers and bays lie as high as the sea they hang together with. The heights know them only from the ground on both sides. Gives the land and what belongs to the sea"""
    water = shapely.make_valid(water)
    tree, new = shapely.STRtree(water), np.flatnonzero(shapely.area(water) > 1e6)
    sea = np.zeros(len(water), bool)
    while len(new):
        sea[new] = True
        new = np.unique(tree.query(water[new], "dwithin", 1.0)[1])
        new = new[~sea[new]]
    y, x = np.indices(high.shape)
    node = shapely.STRtree(shapely.points(np.c_[x.ravel(), y.ravel()] * CELL + LOW)).query(water[sea], "intersects")[1]
    node = node[high.ravel()[node] < 6]                 # brooks run down to it from higher up
    high = high.copy()
    high.ravel()[node] = SEA
    return high, shapely.STRtree(water[sea])


def coarse(high):
    """The land for what is far away, known every 256 m: where there is much water around it is water, or the land of both sides would hide a river"""
    wet_ = np.pad(np.abs(high - SEA) < .01, 2, mode="edge")
    share = sum(wet_[i:i + high.shape[0], j:j + high.shape[1]] for i in range(5) for j in range(5)) / 25
    return np.where(share >= .4, np.minimum(high, SEA), high)[::4, ::4]


def prepare(where, scan=False):
    """Everything in memory, sorted by squares"""
    t = time.time()
    G["land"], G["tide"] = level(land(where), shapes(where, "water")[1])
    kind, water = shapes(where, "water")
    G["sea"] = shapely.union_all(water[wet(kind)], grid_size=.1)
    shapely.prepare(G["sea"])
    k = np.array([x[:4] for x in kind])
    G["areas"] = {}
    _, parks = shapes(where, "parks")
    for name, v in (("water", water[wet(kind)]), ("marsh", water[k == "2640"]), ("sand", water[k == "2650"]), ("parks", parks), ("roadbed", shapes(where, "roadbed")[1]), ("boroughs", ashore(where)), ("beyond", shapely.polygons([shapely.linearrings(flat(*np.array(p).T)) for p in BEYOND]))):
        v = shapely.get_parts(v)
        v = v[shapely.get_type_id(v) == 3]
        G["areas"][name] = (v, shapely.STRtree(v))
    h = houses(where)
    n, of = h["n"], h["of"]
    rings = shapely.linearrings(h["points"].astype(float), indices=np.repeat(np.arange(len(n)), n)) if (n > 2).all() else None
    if rings is None:
        ok = np.repeat(n > 2, n)
        rings = shapely.linearrings(h["points"][ok].astype(float), indices=np.repeat(np.arange((n > 2).sum()), n[n > 2]))
        h = {**h, "z": h["z"][n > 2]}
        of = of[n > 2]
    p = shapely.simplify(shapely.polygons(rings), .35)
    size, c = shapely.area(p), shapely.get_coordinates(shapely.centroid(p))
    for tol in (.8, 1.6, 3.2):                  # round towers
        many = shapely.get_num_coordinates(p) > 33
        p[many] = shapely.simplify(p[many], tol)
    largest = np.zeros(len(h["ground"]))
    np.maximum.at(largest, of, size)
    keep = (shapely.get_num_coordinates(p) > 3) & (shapely.get_num_coordinates(p) <= 64) & ((size > 7) | (size >= largest[of] * .99)) & (size > 2) & (h["z"] - h["ground"][of] > 1.2)
    G["all"] = p, h["z"]
    if scan:
        keep &= ~marks.slices(c, h["z"])
    p, c, of, z = p[keep], c[keep], of[keep], h["z"][keep]
    G.update(roof=p, centre=c, of=of, z=z, size=size[keep], house={k: h[k] for k in ("ground", "year", "cls", "tall")})
    G["wide"] = ((HIGH - LOW) / TILE).astype(int)
    G["roof_in"] = buckets(c)
    G["roads"] = roads(where)
    G["road_in"] = buckets(np.array([(r[0][0, :2] + r[0][-1, :2]) / 2 for r in G["roads"]]))
    tr = [(number(r["latitude"]), number(r["longitude"]), number(r["tree_dbh"]), r["spc_common"]) for r in table(os.path.join(where, "trees.csv.gz"))]
    v = np.array([x[:3] for x in tr])
    G["tree"] = np.c_[flat(v[:, 1], v[:, 0]), v[:, 2]]
    G["tree_in"] = buckets(G["tree"][:, :2])
    print(f"{len(p)} roofs, {len(tr)} trees; ready after {time.time() - t:.0f} s", flush=True)


def buckets(c):
    w = ((HIGH - LOW) / TILE).astype(int)
    i = np.floor((c - LOW) / TILE).astype(int)
    k = np.where((i >= 0).all(1) & (i < w).all(1), i[:, 1] * w[0] + i[:, 0], -1)
    o = np.argsort(k, kind="stable")
    u, a = np.unique(k[o], return_index=True)
    return {int(x): v for x, v in zip(u, np.split(o, a[1:])) if x >= 0}


# ---------------------------------------------------------------- one square
def units(x):
    return np.clip(np.round(np.asarray(x) / UNIT), -32767, 32767).astype(np.int16)


def solids(x, y, low):
    """The houses of a square: what extrudes each roof down to the ground"""
    w = G["wide"][0]
    mine = G["roof_in"].get(y * w + x, np.zeros(0, int))
    if not len(mine):
        return b"", b"", b"", 0, []
    around = np.concatenate([G["roof_in"].get((y + j) * w + x + i, np.zeros(0, int)) for j in (-1, 0, 1) for i in (-1, 0, 1)])
    tree = shapely.STRtree(G["roof"][around])
    p = shapely.orient_polygons(G["roof"][mine])
    ring = [shapely.get_coordinates(shapely.get_exterior_ring(q))[:-1] for q in p]
    n = np.array([len(r) for r in ring])
    a = np.concatenate(ring)
    b = np.concatenate([np.roll(r, -1, axis=0) for r in ring])
    who = np.repeat(np.arange(len(mine)), n)
    d = b - a
    l = np.linalg.norm(d, axis=1, keepdims=True)
    out = np.c_[d[:, 1], -d[:, 0]] / np.maximum(l, 1e-6)        # these rings go round with the land on the left
    hide, touch = np.ones(len(a), bool), np.zeros(len(a), int)
    for f in (.15, .5, .85):
        q = a + d * f + out * .45
        i, j = tree.query(shapely.points(q), predicate="within")
        best = np.full(len(a), -1e9)
        other = around[j] != mine[who[i]]
        np.maximum.at(best, i[other], G["z"][around[j[other]]])
        hide &= best > G["z"][mine[who]] - .8
        own = G["of"][around[j]] == G["of"][mine[who[i]]]
        t = np.zeros(len(a), bool)
        t[i[other & ~own]] = True
        touch += t
    flag = np.where(hide | (l[:, 0] < .05), HIDDEN, np.where(touch >= 2, BLANK, FRONT))
    order = np.argsort(-(G["size"][mine] * np.maximum(G["z"][mine] - G["house"]["ground"][G["of"][mine]], 1)))
    starts = np.r_[0, np.cumsum(n)]
    heads, points, tris, far, at, nt = b"", [], [], [], 0, 0
    for k in order:
        i = mine[k]
        h = G["of"][i]
        v = units(ring[k] - low)
        f = flag[starts[k]:starts[k + 1]]
        t = mapbox_earcut.triangulate_float64(ring[k], np.array([len(v)], np.uint32)).reshape(-1, 3)
        t = np.array([b[j:j + 3] for b in strips(t) for j in range(len(b) - 2)], np.uint8).reshape(-1, 3)        # the console sees that they hang together
        rnd = (h * 2654435761 % 4294967296) / 4294967296
        cls, year, tall = G["house"]["cls"][h], int(G["house"]["year"][h]), float(G["z"][i] - G["house"]["ground"][h])
        st = style_of(cls, year, max(tall, float(G["house"]["tall"][h])), G["size"][i], rnd)
        base = min(float(G["house"]["ground"][h]), float(ground_at(ring[k]).min())) - .3
        fl = street_floor(cls, st, tall) if year and tall > 4 else 0
        if np.hypot(*(G["centre"][i] - marks.LIBERTY)) < 60:        # granite, no windows
            st, fl, f = STYLES.index("limestone"), 0, np.where(f == FRONT, BLANK, f)
        mid, r = (v.min(0).astype(int) + v.max(0)) // 2, int(np.linalg.norm(np.ptp(v.astype(float), axis=0)) / 2) + 1
        heads += struct.pack("<hhhhHHBBBBHH", units(base), units(G["z"][i]), *mid, min(r, 65535), at, len(v), st, int(rnd * 255), fl, nt, len(t))
        points.append(np.c_[v & ~1 | np.c_[f & 1, f >> 1 & 1]].astype("<i2"))
        tris.append(t)
        at += len(v)
        nt += len(t)
        if tall > 52 and G["size"][i] > 120 or tall > 100:
            far.append((ring[k], float(base), float(G["z"][i]), st, int(rnd * 255)))
    return heads, np.concatenate(points).tobytes(), np.concatenate(tris).tobytes(), len(mine), far


def areal(g):
    """Cuts leave lines and points behind: without them"""
    if shapely.get_type_id(g) in (3, 6):
        return g
    p = shapely.get_parts(g)
    p = np.concatenate([shapely.get_parts(q) for q in p]) if len(p) else p
    return shapely.multipolygons(p[shapely.get_type_id(p) == 3])


def exact(what, *a):
    """Set operations on a grid of 2 cm; where the plans contradict themselves, on mended and coarser shapes"""
    try:
        return areal(what(*a, grid_size=.02))
    except shapely.GEOSException:
        mended = [areal(shapely.make_valid(shapely.set_precision(shapely.make_valid(x), .1, mode="pointwise"))) for x in a]
        try:
            return areal(what(*mended, grid_size=.1))
        except shapely.GEOSException:
            return areal(what(*(areal(shapely.buffer(x, .05)) for x in mended)))


def together(all_):
    try:
        return areal(shapely.union_all(all_, grid_size=.02))
    except shapely.GEOSException:
        return areal(shapely.union_all([areal(shapely.make_valid(shapely.buffer(x, .02))) for x in all_]))


def area(name, box):
    v, tree = G["areas"][name]
    i = tree.query(box, predicate="intersects")
    if not len(i):
        return shapely.Polygon()
    return together([exact(shapely.intersection, q, box) for q in v[i]])


def grounds(x, y, low, built):
    """What one walks on, cut so that it lies on the land exactly: [(kind, polygon)]"""
    box = shapely.box(*low, *(low + TILE))
    bed = area("roadbed", box)
    sea = area("water", box)
    cut = lambda a, b: exact(shapely.difference, a, b) if not (a.is_empty or b.is_empty) else a      # noqa: E731
    bed = areal(shapely.simplify(bed, .3))
    bed = cut(bed, sea)
    left = cut(cut(box, sea), bed)
    park = together([area("parks", box), area("marsh", box)])
    green = exact(shapely.intersection, left, park) if not park.is_empty else shapely.Polygon()
    left = cut(left, green)
    sand = area("sand", box)
    beach = exact(shapely.intersection, left, sand) if not sand.is_empty else shapely.Polygon()
    left = cut(left, beach)
    if not built and bed.is_empty and not left.is_empty:            # where the maps of the city end its rivers go on
        out_ = cut(cut(left, area("boroughs", box)), area("beyond", box))
        if not out_.is_empty:
            left, sea = cut(left, out_), together([sea, out_])
    if not sea.is_empty:                        # it goes on a little below the land, whose edge lies higher
        sea = exact(shapely.intersection, shapely.buffer(sea, 9, quad_segs=1), box)
    out = [(ROAD, bed), (GRASS, green), (WATER, sea), (SAND, beach)]
    if built and bed.is_empty and not left.is_empty:                # an island or a yard: paved around its houses only
        i = G["roof_in"].get(y * G["wide"][0] + x, ())
        yard = exact(shapely.intersection, left, shapely.buffer(shapely.union_all(G["roof"][i]), 9, quad_segs=2))
        return out + [(PAVEMENT, yard), (GRASS, cut(left, yard))]
    if built == "houses" and not bed.is_empty:  # lawns behind the pavement
        walk = exact(shapely.intersection, left, shapely.buffer(shapely.simplify(bed, .8), 4.2, quad_segs=1))
        out += [(PAVEMENT, walk), (GRASS, cut(left, walk))]
    else:
        out.append((PAVEMENT if built else LOT if not bed.is_empty else GRASS, left))
    return out


CELLS = [np.array(c, float) * CELL for j in range(4) for i in range(4) for c in (((i, j), (i + 1, j), (i, j + 1)), ((i + 1, j), (i + 1, j + 1), (i, j + 1)))]


def floor(parts, low):
    """Triangles of the ground as bands for each kind"""
    cells = shapely.polygons(np.array(CELLS) + low)
    data, count, at, points = b"", [], 0, []
    for kind in range(6):
        pts, tris, n = [], [], 0
        for k, shape in parts:
            if k != kind or shape.is_empty:
                continue
            try:
                got = shapely.get_parts(shapely.intersection(cells, shape, grid_size=.02))
            except shapely.GEOSException:
                got = np.concatenate([shapely.get_parts(exact(shapely.intersection, c, shape)) for c in cells])
            for q in got:
                if q.geom_type == "GeometryCollection":
                    q = [z for z in shapely.get_parts(q) if z.geom_type == "Polygon"]
                else:
                    q = [q]
                for z in q:
                    if z.geom_type != "Polygon" or z.area < .05:
                        continue
                    rings = [shapely.get_coordinates(r)[:-1] for r in (z.exterior, *z.interiors)]
                    v = np.concatenate(rings)
                    t = mapbox_earcut.triangulate_float64(v, np.cumsum([len(r) for r in rings]).astype(np.uint32)).reshape(-1, 3)
                    pts.append(v)
                    tris.append(t.astype(int) + n)
                    n += len(v)
        if not n:
            count.append(0)
            continue
        v, t = np.concatenate(pts), np.concatenate(tris)
        g = units(v - low)
        u, back = np.unique(g, axis=0, return_inverse=True)
        t = back.reshape(-1)[t]
        a, b, c = (u[t[:, i]].astype(float) for i in range(3))
        way = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
        t = np.where((way < 0)[:, None], t[:, ::-1], t)[way != 0]
        z = ground_at(u * UNIT + low)
        if kind == WATER and len(G["tide"].query(shapely.box(*(u.min(0) * UNIT + low), *(u.max(0) * UNIT + low)), "intersects")):
            z = np.where(z < 6, SEA, z)         # flat up to its shore
        z = units(z)
        bands = []
        for s in strips(t):
            bands += [i + at for i in s] + [0xffff]
        points.append(np.c_[u, z].astype("<i2"))
        at += len(u)
        count.append(len(bands))
        data += np.array(bands, "<u2").tobytes()
    return (np.concatenate(points) if points else np.zeros((0, 3), "<i2")), count, data


PALETTE = np.array([(74, 74, 78), (150, 146, 138), (128, 124, 114), (78, 98, 46), (46, 71, 91), (190, 176, 140), (112, 108, 102), (146, 140, 130), (96, 60, 48), (128, 104, 78), (86, 84, 84), (58, 76, 36), (176, 174, 168), (64, 66, 70), (104, 120, 74), (50, 50, 54)], np.uint8)


def twiddled_order(n):
    """Where the points of a square picture come from, as the chip stores them"""
    i = np.arange(n * n)
    x = sum((i >> 2 * b + 1 & 1) << b for b in range(10))
    return sum((i >> 2 * b & 1) << b for b in range(10)) * n + x


def chart(parts, roofs, low):
    """How the square looks from far above: 16 colours, with its smaller versions"""
    k = 2 * MAP / TILE
    im = Image.new("RGB", (2 * MAP, 2 * MAP), tuple(PALETTE[2].tolist()))
    d = ImageDraw.Draw(im)
    for kind, shape in parts:
        for q in shapely.get_parts(shape):
            if q.geom_type == "Polygon" and not q.is_empty:
                d.polygon([tuple(v) for v in ((shapely.get_coordinates(q.exterior) - low) * k).tolist()], fill=tuple(PALETTE[kind].tolist()))
                for r in q.interiors:
                    d.polygon([tuple(v) for v in ((shapely.get_coordinates(r) - low) * k).tolist()], fill=tuple(PALETTE[PAVEMENT].tolist()))
    for kind, shape in parts[:1]:               # holes in the streets hid nothing else, but streets lie in the holes of others
        for q in shapely.get_parts(shape):
            if q.geom_type == "Polygon" and not q.is_empty and not len(q.interiors):
                d.polygon([tuple(v) for v in ((shapely.get_coordinates(q.exterior) - low) * k).tolist()], fill=tuple(PALETTE[kind].tolist()))
    for ring, c in roofs:
        d.polygon([tuple(v) for v in ((ring - low) * k).tolist()], fill=tuple(PALETTE[c].tolist()))
    out, n = [], MAP
    while n:
        a = np.asarray(im.resize((n, n), Image.BOX), float).reshape(-1, 1, 3)
        c = ((a - PALETTE[None].astype(float)) ** 2 * (2, 4, 3)).sum(2).argmin(1)
        o = twiddled_order(n)
        c = c[o] if n > 1 else c
        out.append(c)
        n //= 2
    small = out[::-1]                           # the smallest first, with the gap the chip wants: 3 half bytes before the 1 x 1 picture, as in PVR files
    c = np.concatenate([[0, 0, 0], *small])
    c = np.r_[c, np.zeros(-len(c) % 2, int)]
    return (c[0::2] | c[1::2] << 4).astype(np.uint8).tobytes()


def kerbs(p, bed, low, other):
    """How wide a street really is between its kerbs, twice the nearer one. other: what the list of streets says"""
    d = np.diff(p[:, :2], axis=0)
    l = np.linalg.norm(d, axis=1)
    s = np.r_[0, np.cumsum(l)]
    if s[-1] < 12 or bed.is_empty:
        return other
    at = np.linspace(.2, .8, 5) * s[-1]
    i = np.clip(np.searchsorted(s, at, "right") - 1, 0, len(l) - 1)
    u = d[i] / l[i][:, None]
    q = p[i, :2] + u * (at - s[i])[:, None]
    inside = ((q > low + .5) & (q < low + TILE - .5)).all(1)
    got = []
    for c, n in zip(q[inside], np.c_[-u[:, 1], u[:, 0]][inside]):
        here = shapely.Point(c)
        for z in shapely.get_parts(shapely.intersection(shapely.LineString([c - n * 20, c + n * 20]), bed)):
            if z.length and z.distance(here) < .05:
                e = shapely.get_coordinates(z)[[0, -1]]
                got.append(2 * np.linalg.norm(e - c, axis=1).min())
    return float(np.clip(np.median(got), 4, 40)) if len(got) > 1 else other


def square(k):
    w = int(G["wide"][0])
    x, y = k % w, k // w
    low = LOW + np.array((x, y)) * TILE
    heads, points, tris, n, far = solids(x, y, low)
    mine = G["roof_in"].get(k, np.zeros(0, int))
    cls = G["house"]["cls"][G["of"][mine]]
    small = np.isin(np.array([c[:1] for c in cls.tolist()], "S1"), [b"A", b"B"]).mean() if len(mine) else 0
    built = "" if len(mine) < 3 else "houses" if small > .55 and len(mine) < 190 else "city"
    parts = grounds(x, y, low, built)
    wet_ = shapely.area(parts[2][1]) / TILE ** 2
    if (wet_ > .9999 or all(q.is_empty for _, q in parts[:4])) and not n and k not in G["road_in"]:
        return k, None, far, WATER if wet_ > .5 else GRASS          # nothing but water, or no longer the city
    v, count, bands = floor(parts, low)
    roofs = [(shapely.get_coordinates(shapely.get_exterior_ring(G["roof"][i])), (6, 7, 10, 12, 8, 13)[int(G["of"][i]) * 7919 % 6]) for i in mine[np.argsort(G["z"][mine])]]
    pic = chart(parts, roofs, low)
    roads_, pts, np_ = b"", [], 0
    bed = parts[0][1] if shapely.is_valid(parts[0][1]) else areal(shapely.make_valid(parts[0][1]))
    for i in G["road_in"].get(k, ()):
        p, a, b, way, lanes, wide, speed, up, below, meet = G["roads"][i]
        q = units(np.c_[p[:, :2] - low, p[:, 2]])
        if not up and not below:
            wide = kerbs(p, bed, low, wide)
        roads_ += struct.pack("<IIHHBBBB", a, b, np_, int(wide * 100), len(q), way | up << 2 | below << 3 | meet << 4, min(lanes, 8), int(np.clip(speed, 15, 55)))
        pts.append(q)
        np_ += len(q)
    t = G["tree"][G["tree_in"].get(k, np.zeros(0, int))]
    gx, gy = np.mgrid[0:5, 0:5][::-1]
    h = units(ground_at(np.c_[gx.ravel() * CELL + low[0] - .001 * (gx.ravel() == 4), gy.ravel() * CELL + low[1] - .001 * (gy.ravel() == 4)]))
    trees = b""
    if len(t):
        z = ground_at(t[:, :2])
        trees = np.c_[units(t[:, :2] - low), units(z), np.clip(t[:, 2], 2, 40).astype(np.int16)].astype("<i2").tobytes()
    body = [pic, h.astype("<i2").tobytes() + b"\0\0", heads, points, tris + b"\0" * (-len(tris) % 4), v.tobytes() + b"\0" * (-len(v) * 6 % 4), bands + b"\0" * (-len(bands) % 4), roads_, (np.concatenate(pts).astype("<i2").tobytes() if pts else b""), trees]
    body[8] += b"\0" * (-len(body[8]) % 4)
    # how many of each, then everything one after the other; the picture comes last, it does not stay in memory
    nk = len(points) // 4
    head = struct.pack("<4s12H", b"NYC1", n, nk, len(tris) // 3, len(v), *count, len(roads_) // 16, np_) + struct.pack("<HH", len(t), {"": 0, "houses": 1, "city": 2}[built])
    data = head + b"".join(body[1:])
    data += b"\0" * (-len(data) % 32)
    return k, struct.pack("<II", len(data) + 8, len(pic)) + data + b"\0" * (-(len(data) + 8) % 32) + pic, far, np.stack([np.frombuffer(pic, np.uint8)[12:44] & 15, np.frombuffer(pic, np.uint8)[12:44] >> 4], 1).ravel()      # and 8 x 8 points for the map of everything


# The land around the city, as far as one sees it from afar: New Jersey, Westchester, Nassau. Sketched, in degrees
BEYOND = (((-74.6, 41.1), (-73.90, 41.1), (-73.93, 40.92), (-73.965, 40.84), (-74.015, 40.77), (-74.032, 40.72), (-74.05, 40.69), (-74.10, 40.655), (-74.145, 40.647), (-74.20, 40.635), (-74.215, 40.60), (-74.25, 40.55), (-74.27, 40.49), (-74.18, 40.45), (-74.0, 40.41), (-73.98, 40.3), (-74.6, 40.3)),
          ((-73.915, 40.9), (-73.9, 41.1), (-73.6, 41.1), (-73.72, 40.93), (-73.78, 40.88), (-73.84, 40.89)), ((-73.79, 40.79), (-73.70, 40.86), (-73.5, 40.9), (-73.3, 40.9), (-73.3, 40.64), (-73.58, 40.585), (-73.76, 40.593), (-73.74, 40.65), (-73.72, 40.72)))


def beyond(whole, place, w):
    """whole: 8 x 8 points for each square. Where the city's maps end, the coast goes on"""
    land = shapely.union_all([shapely.polygons(flat(*np.array(p).T)) for p in BEYOND])
    y, x = np.nonzero((whole == PALETTE[GRASS]).all(2) & (np.repeat(np.repeat(place.reshape(-1, w, 2)[..., 1], 8, 0), 8, 1) == 0))
    at = np.c_[x + .5, y + .5] * TILE / 8 + LOW
    on = shapely.contains_xy(land, at[:, 0], at[:, 1])
    rng = np.random.default_rng(5)
    town_ = np.array([(112, 110, 102), (96, 100, 82), (124, 120, 112), (84, 96, 66)])[rng.integers(0, 4, len(x))]
    whole[y, x] = np.where(on[:, None], town_, PALETTE[WATER])


def curve(x, y):
    """Squares near each other come near each other on the disc"""
    return sum((x >> i & 1) << 2 * i | (y >> i & 1) << 2 * i + 1 for i in range(9))


def main():
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument("data")
    a.add_argument("out")
    a.add_argument("--only")
    a.add_argument("--liberty", help="a scan of the statue as .glb, see marks.py")
    o = a.parse_args()
    t = time.time()
    prepare(o.data, bool(o.liberty))
    os.makedirs(o.out, exist_ok=True)
    print(marks.write(os.path.join(o.out, "MARKS.DAT"), G["roads"], *G["all"], o.liberty), flush=True)
    w, h = (int(v) for v in G["wide"])
    all_ = sorted((y * w + x for y in range(h) for x in range(w)), key=lambda k: curve(k % w, k // w))
    if o.only:
        b = np.array([float(v) for v in o.only.split(",")]).reshape(2, 2)
        i, j = np.floor((b - LOW) / TILE).astype(int)
        all_ = [k for k in all_ if i[0] <= k % w <= j[0] and i[1] <= k // w <= j[1]]
    place, towers, at, largest, whole = np.zeros((h * w, 2), "<u4"), {}, 0, 0, np.zeros((h * 8, w * 8, 3), np.uint8)
    with ProcessPoolExecutor(mp_context=get_context('fork')) as pool, open(os.path.join(o.out, "CITY.DAT"), "wb") as f:
        for n, (k, data, far, small) in enumerate(pool.map(square, all_, chunksize=8)):
            cell = np.zeros(64, int)
            cell[twiddled_order(8)] = small
            whole[k // w * 8:k // w * 8 + 8, k % w * 8:k % w * 8 + 8] = PALETTE[cell].reshape(8, 8, 3)
            if data is not None:
                place[k] = at // 2048, len(data)
                f.write(data + b"\0" * (-len(data) % 2048))
                at = f.tell()
                largest = max(largest, len(data))
            if far:
                towers[k] = far
            if n % 1000 == 0:
                print(f"{n} of {len(all_)}, {at / 1e6:.0f} MB, {time.time() - t:.0f} s", flush=True)
    beyond(whole, place, w)
    Image.fromarray(whole).resize((1024, 1024), Image.BOX).save(os.path.join(o.out, "chart.png"))
    # the towers: for each square that has some, from far away
    heads, pts, rows = [], [], []
    for k in sorted(towers):
        low = LOW + np.array((k % w, k // w)) * TILE
        rows.append((k, len(heads), len(towers[k]), len(pts)))
        first = len(pts)
        for ring, base, top, st, rnd in sorted(towers[k], key=lambda x: -x[2]):
            q = shapely.simplify(shapely.polygons(ring), 4)
            r = shapely.get_coordinates(shapely.get_exterior_ring(q))[:-1] if not q.is_empty else ring
            if len(r) > 8:
                r = shapely.get_coordinates(shapely.minimum_rotated_rectangle(q).exterior)[:-1]
            v = units(r - low)
            heads.append(struct.pack("<hhHBBBBH", units(base), units(top), len(pts) - first, len(v), st, rnd, 0, 0))
            pts += v.tolist()
    with open(os.path.join(o.out, "CITY.IDX"), "wb") as f:
        f.write(struct.pack("<4s6i2f", b"NYI1", w, h, len(rows), len(heads), len(pts), largest, *LOW.tolist()))
        f.write(place.tobytes() + units(coarse(G["land"])[:h + 1, :w + 1]).astype("<i2").tobytes() + np.array(rows, "<u4").tobytes() + b"".join(heads) + np.array(pts, "<i2").tobytes())
    print(f"{(place[:, 1] > 0).sum()} squares, {at / 1e6:.0f} MB, the largest {largest / 1e3:.0f} kB; {len(heads)} towers from afar; {time.time() - t:.0f} s")


if __name__ == "__main__":
    main()
