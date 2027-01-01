"""What the city's maps do not have: the towers and cables of the suspension bridges, and the Statue of Liberty as a statue instead of slices.

The bridges stand where the maps have their piers; spans and heights are those of the real ones. The statue comes from a scan as .glb, for
example "Statue of liberty" by Dystopia on Sketchfab (CC-BY 4.0), Bartholdi's own bronze in the Jardin du Luxembourg. (c) 2026 Pascal Papara. Licensed under the GPL v3."""
from __future__ import annotations

import io
import json
import os
import struct
import sys

import numpy as np
import shapely
from PIL import Image

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "convert"))
from scene import strips  # noqa: E402
from shrink import simpler  # noqa: E402
from sources import flat  # noqa: E402

STONE, STEEL = 0, 1
# name, middle of the main span, way along it (x east, y south), main span, side spans, height of the towers, half the width, a leg along and across, kind, colour; metres
BRIDGES = (
    ("Brooklyn", (40.70571, -73.99630), (.722, .692), 486, (284, 284), 84.3, 13, (7.5, 4.2), STONE, 0xA89A86),
    ("Manhattan", (40.7069, -73.9906), (.395, .919), 448, (221, 221), 98, 18, (3.2, 2.2), STEEL, 0x6A8298),
    ("Williamsburg", (40.7136, -73.9722), (.928, .373), 488, (182, 182), 94, 18, (4.5, 2.2), STEEL, 0x8C9094),
    ("George Washington", (40.8517, -73.9527), (.960, .279), 1067, (186, 198), 184, 18, (8, 5), STEEL, 0x9CA2A8),
    ("Verrazzano-Narrows", (40.6064, -74.0453), (.925, -.380), 1298, (370, 370), 211, 15.5, (7, 5), STEEL, 0x8E979E),
    ("Bronx-Whitestone", (40.8014, -73.8294), (.45, .893), 701, (224, 224), 115, 11.5, (4, 3), STEEL, 0x97A2A4),
    ("Throgs Neck", (40.8000, -73.7933), (.01, 1.0), 549, (169, 169), 110, 14, (4, 3), STEEL, 0x97A2A4),
    ("Robert F. Kennedy", (40.7800, -73.9268), (.505, .863), 421, (204, 204), 96, 15, (4, 3), STEEL, 0x7E8C94),
)
LIBERTY, PEDESTAL, TORCH = (-4816.7, 7577.3), 47.6, 94.2         # where it stands and from what height to what height, as the city's model has it
COPPER = np.array((136, 176, 158.0))


def slices(centre, z):
    """Which roofs of the city's model are the statue"""
    return (np.hypot(*(centre - LIBERTY).T) < 14) & (z > PEDESTAL + .05)


def snapped(at, along, width, piers):
    """The middle of the bridge as the map has it: at, moved across to the middle of its own streets"""
    u = np.array(along) / np.hypot(*along)
    d = piers - at
    near = (np.abs(d @ u) < 260) & (np.abs(d @ (-u[1], u[0])) < width * 1.6)
    off = d[near] @ (-u[1], u[0])
    return at + np.array((-u[1], u[0])) * ((off.min() + off.max()) / 2 if near.any() else 0), u


def bridges(roads):
    """roads: as town.py has them"""
    on = np.concatenate([r[0] for r in roads if r[7]] or [np.zeros((0, 3))])
    out = []
    for name, (lat, lon), along, span, side, top, half, leg, kind, colour in BRIDGES:
        at, u = snapped(flat(np.array([lon]), np.array([lat]))[0], along, half, on[:, :2])
        d = on[:, :2] - at
        s, off = d @ u, d @ (-u[1], u[0])
        mine = np.abs(off) < half * 1.5

        def deck(x):
            k = mine & (np.abs(s - x) < 30)
            return float(on[k, 2].max()) if k.any() else None
        z = [deck(-span / 2), deck(0), deck(span / 2)]
        known = [v for v in z if v is not None]
        if not known:
            continue
        z = [max(known) if v is None else v for v in z]
        gap = 0.0, 0.0
        if deck(-span / 2) is None:             # the other half is another state: its own deck
            gap = -span / 2 - side[0], float(s[mine & (np.abs(s) < span)].min()) + 1
        a, b = at - u * span / 2, at + u * span / 2
        out.append(struct.pack("<15f2I", *(v * 100 for v in (*a, *b, z[0], z[2], z[1], top, half, *side, *leg, *gap)), kind, colour))
    return out


def read(path):
    """Points, places on the picture, triangles and the picture of the only model in a .glb"""
    with open(path, "rb") as f:
        b = f.read()
    n = struct.unpack_from("<I", b, 12)[0]
    j, data = json.loads(b[20:20 + n]), b[28 + n:]
    if len(j["meshes"]) != 1 or len(j["meshes"][0]["primitives"]) != 1:
        raise SystemExit(f"{path}: not one single model")

    def numbers(i):
        a = j["accessors"][i]
        v, w = j["bufferViews"][a["bufferView"]], {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[a["type"]]
        t = np.dtype({5126: "<f4", 5125: "<u4", 5123: "<u2"}[a["componentType"]])
        step = v.get("byteStride", t.itemsize * w)
        raw = np.frombuffer(data, np.uint8, count=step * (a["count"] - 1) + t.itemsize * w, offset=v.get("byteOffset", 0) + a.get("byteOffset", 0))
        raw = np.lib.stride_tricks.sliding_window_view(raw, t.itemsize * w)[::step]
        return np.frombuffer(raw.tobytes(), t).reshape(-1, w)
    q = j["meshes"][0]["primitives"][0]

    def found(i, m):
        k = j["nodes"][i]
        m = m @ (np.array(k["matrix"], float).reshape(4, 4).T if "matrix" in k else np.eye(4))
        if "matrix" not in k and any(x in k for x in ("rotation", "translation", "scale")):
            raise SystemExit(f"{path}: turned in a way that is not read here")
        if "mesh" in k:
            return m
        return next((x for c in k.get("children", ()) if (x := found(c, m)) is not None), None)
    m = next(x for i in j["scenes"][j.get("scene", 0)]["nodes"] if (x := found(i, np.eye(4))) is not None)
    look = j["bufferViews"][j["images"][j["textures"][j["materials"][q["material"]]["pbrMetallicRoughness"]["baseColorTexture"]["index"]]["source"]]["bufferView"]]
    o = look.get("byteOffset", 0)
    return numbers(q["attributes"]["POSITION"]) @ m[:3, :3].T + m[:3, 3], numbers(q["attributes"]["TEXCOORD_0"]), numbers(q["indices"]).reshape(-1, 3).astype(int), Image.open(io.BytesIO(data[o:o + look["byteLength"]])).convert("RGB")


def boxed(p, t, most):
    """For a closed model seen from far away: what lies in the same small box becomes one point, in the smallest boxes that leave so few triangles"""
    low, high = .05, float(np.ptp(p, axis=0).max())
    best = np.arange(len(p)), t
    for _ in range(14):
        cell = (low * high) ** .5
        _, first, same = np.unique(np.floor(p / cell).astype(int), axis=0, return_index=True, return_inverse=True)
        new = first[same.reshape(-1)]
        q = new[t]
        q = q[(q[:, 0] != q[:, 1]) & (q[:, 1] != q[:, 2]) & (q[:, 0] != q[:, 2])]
        q = q[np.unique(np.sort(q, axis=1), axis=0, return_index=True)[1]]
        if len(q) > most:
            low = cell
        else:
            high, best = cell, (new, q)
    return best


def statue(path, turn, sizes=(5200, 1700, 420)):
    """The scan (y up, looking along z) as tall as the real one, looking to where turn (radians from south over west) says, each version simpler than the last"""
    p, uv, t, picture = read(path)
    _, first, same = np.unique(np.round(p * 500).astype(int), axis=0, return_index=True, return_inverse=True)
    t = same.reshape(-1)[t]
    t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
    look = np.asarray(picture.convert("L").resize((512, 512), Image.BOX), float)
    k = np.clip(uv % 1 * 512, 0, 511).astype(int)
    shine = np.bincount(same.reshape(-1), look[k[:, 1], k[:, 0]]) / np.bincount(same.reshape(-1))
    shine = np.clip(shine / shine.mean(), .35, 1.5)[:, None] ** .6             # the folds are darker, the colour itself is that of old copper
    p = p[first]
    low = np.quantile(p[:, 1], .002)
    size = (TORCH - PEDESTAL) / (p[:, 1].max() - low)
    foot = p[p[:, 1] < low + 6 / size]
    p = (p - ((foot[:, 0].min() + foot[:, 0].max()) / 2, low, (foot[:, 2].min() + foot[:, 2].max()) / 2)) * size
    p = np.c_[p[:, 0], p[:, 2], p[:, 1]]        # x to the east, y to the south, z up: seen from the south it looks as it does in the scan
    t = t[p[t].max(1)[:, 2] > .05]
    colour = COPPER * shine
    hand = p[:, :2][p[:, 2] > 42].mean(0)
    fire = (p[:, 2] > 42.6) & (np.hypot(*(p[:, :2] - hand).T) < 3)
    colour[fire] = np.array((236, 190, 84)) * np.clip(shine[fire], .85, 1.1)
    c, s = np.cos(turn), np.sin(turn)
    p[:, :2] = p[:, :2] @ np.array(((c, s), (-s, c)))
    out, left = [], t
    whole = np.zeros((len(p), 3))
    for i in range(3):
        np.add.at(whole, t[:, i], np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]))
    whole /= np.linalg.norm(whole, axis=1)[:, None] + 1e-9
    for most in sizes:                          # one after the other, so that the careful way always does it and the crown stays
        less = simpler(p, left, np.zeros(len(left), int), most, look=whole)[1]
        left = less if len(less) < most * 1.3 else boxed(p, left, most)[1]
        on, new = np.unique(left, return_inverse=True)
        v, mine = p[on], new.reshape(-1, 3)
        n = np.zeros_like(v)
        cross = np.cross(v[mine[:, 1]] - v[mine[:, 0]], v[mine[:, 2]] - v[mine[:, 0]])
        for i in range(3):
            np.add.at(n, mine[:, i], cross)
        n /= np.linalg.norm(n, axis=1)[:, None] + 1e-9
        if (n * (v - v.mean(0))).sum() < 0:
            n = -n
        band = np.array([i for b in strips(mine) for i in (*b, 0xffff)], "<u2")
        out.append((v, n, np.clip(colour[on], 0, 255), band))
    return out


def side(roof, z):
    """How the pedestal is turned: the one of its sides that looks most to the southeast, as radians from south over west"""
    c = shapely.get_coordinates(shapely.centroid(roof))
    k = np.nonzero((np.hypot(*(c - LIBERTY).T) < 6) & (np.abs(z - 46) < 1.8) & (shapely.area(roof) > 60))[0]
    want = -np.radians(38)
    if not len(k):
        return want
    q = shapely.get_coordinates(shapely.minimum_rotated_rectangle(shapely.union_all(roof[k])))
    d = q[1] - q[0]
    a = np.arctan2(d[1], d[0])
    return min((a + i * np.pi / 2 - 4 * np.pi for i in range(16)), key=lambda x: abs(x - want))


def write(path, roads, roof, z, scan=None):
    """MARKS.DAT"""
    b = bridges(roads)
    s = statue(scan, side(roof, z)) if scan else []
    with open(path, "wb") as f:
        f.write(struct.pack("<4s2i3f", b"NYM1", len(b), len(s), LIBERTY[0] * 100, LIBERTY[1] * 100, PEDESTAL * 100) + b"".join(b))
        for v, n, c, band in s:
            d = np.zeros(len(v), [("p", "<i2", 3), ("n", "i1", 3), ("c", "u1", 3)])
            d["p"], d["n"], d["c"] = np.round(v * 50), np.round(n * 127), c
            f.write(struct.pack("<2i", len(v), len(band)) + d.tobytes() + band.tobytes() + b"\0\0" * (len(band) % 2))
    return f"{len(b)} bridges with towers and cables, " + (f"the statue in {len(s)} versions, {[int((x[3] != 0xffff).sum() - 2 * (x[3] == 0xffff).sum()) for x in s]} triangles" if s else "no statue")
