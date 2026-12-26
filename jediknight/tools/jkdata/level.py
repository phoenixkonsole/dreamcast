"""Levels (.bsp, RBSP 1) in parts that the Dreamcast loads one by one. GPL-3.0-or-later. Needs numpy.

The header and every lump become files of their own; the formats are in engine/openjk/code/qcommon/qfiles.h
(BSP_SPLIT). Of up to four light styles of a surface only the first one stays."""
import re
import struct
import zlib

import numpy as np

from .strips import in_strips
from .textures import RGB565, vq_texture

(ENTS, SHADERS, PLANES, NODES, LEAFS, LEAFSURFS, LEAFBRUSHES, MODELS, BRUSHES, SIDES, VERTS, INDEXES, FOGS, SURFS,
 LMAPS, GRID, VIS, GRIDARRAY) = range(18)
BSP_SPLIT = 0x201
VERTS_PACKED, GRID_PACKED, VIS_PACKED = 0x31564b4a, 0x31474b4a, 0x31534b4a
SURF_NODRAW = 0x200000
PLANAR, PATCH, SOUP, FLARE = 1, 2, 3, 4
VERT = np.dtype([("xyz", "<f4", 3), ("st", "<f4", 2), ("light", "<f4", (4, 2)), ("normal", "<f4", 3), ("color", "u1", (4, 4))])
SURF = np.dtype([("shader", "<i4"), ("fog", "<i4"), ("type", "<i4"), ("vert", "<i4"), ("verts", "<i4"), ("index", "<i4"),
                 ("indexes", "<i4"), ("lstyle", "u1", 4), ("vstyle", "u1", 4), ("lightmap", "<i4", 4), ("x", "<i4", 4),
                 ("y", "<i4", 4), ("w", "<i4"), ("h", "<i4"), ("origin", "<f4", 3), ("vecs", "<f4", (3, 3)),
                 ("pw", "<i4"), ("ph", "<i4")])
SURF_OUT = np.dtype([("head", "<i4", 7), ("lstyle", "u1"), ("vstyle", "u1"), ("off", "u1"), ("pad", "u1"), ("lightmap", "<i4"),
                     ("st", "<f4", 4), ("origin", "<f4", 3), ("vecs", "<f4", (3, 3)), ("pw", "<i4"), ("ph", "<i4")])
PACKED = np.dtype([("xyz", "<i2", 3), ("normal", "u1", 2), ("st", "<u2", 2), ("light", "<u2", 2), ("color", "u1", 4)])
SHADER = np.dtype([("name", "S64"), ("flags", "<i4"), ("contents", "<i4")])


def corner_light(s, v, index, maps):
    """The light maps at the corners, and for every surface how far the light between them is from that: 0..255.
    Where it is close the engine takes the corners and draws the surface once instead of twice."""
    off, colors = np.full(len(s), 255, "u1"), v["color"][:, 0].copy()
    if not len(maps):
        return off, colors
    maps = maps.astype(np.float32)
    uv = np.clip(np.nan_to_num(v["light"][:, 0]), 0, 1).astype(np.float32)

    def look(k, p):
        p = np.clip(p * 128 - 0.5, 0, 126.999)
        i = p.astype(int)
        f, g = (p - i)[..., :1], (p - i)[..., 1:]
        x, y = i[..., 0], i[..., 1]
        return (maps[k, y, x] * (1 - f) + maps[k, y, x + 1] * f) * (1 - g) + (maps[k, y + 1, x] * (1 - f) + maps[k, y + 1, x + 1] * f) * g

    places = np.array([(a, b, 12 - a - b) for a in range(1, 11) for b in range(1, 12 - a)], np.float32) / 12
    for k in np.nonzero(s["lightmap"][:, 0] >= 0)[0]:
        a, c, m = s["vert"][k], s["verts"][k], s["lightmap"][k, 0]
        if s["type"][k] == PATCH:
            w, h = s["pw"][k], s["ph"][k]
            n = np.arange(w * h).reshape(h, w)
            q = [n[:-1, :-1], n[:-1, 1:], n[1:, :-1], n[1:, 1:]]
            t = np.concatenate([np.stack([q[0], q[1], q[2]], -1).reshape(-1, 3), np.stack([q[1], q[3], q[2]], -1).reshape(-1, 3)])
        else:
            i = s["index"][k]
            t = index[i:i + s["indexes"][k] // 3 * 3].reshape(-1, 3)
        if not c or not len(t):
            continue
        p = uv[a:a + c]
        light = look(m, p)
        d = np.abs(np.einsum("pk,tkc->tpc", places, light[t]) - look(m, np.einsum("pk,tkc->tpc", places, p[t]))).max(-1)
        colors[a:a + c, :3] = np.rint(light)
        if s["lstyle"][k, 0] == s["vstyle"][k, 0]:
            off[k] = min(255, np.ceil(max(np.percentile(d, 90), d.max() / 2)))
    return off, colors


def surfaces(parts):
    """Surfaces, vertices, indexes and the light maps that are left."""
    s = np.frombuffer(parts[SURFS], SURF).copy()
    v = np.frombuffer(parts[VERTS], VERT)
    index = np.frombuffer(parts[INDEXES], "<i4")
    flags = np.frombuffer(parts[SHADERS], SHADER)["flags"]
    hidden = (flags[s["shader"]] & SURF_NODRAW != 0) & (s["type"] != PATCH)       # the brushes are what stops the player
    s["verts"][hidden] = s["indexes"][hidden] = 0
    scale = 8.0
    while np.abs(v["xyz"]).max() * scale > 32760:
        scale /= 2
    out = np.zeros(len(s), SURF_OUT)
    out["head"] = np.stack([s[n] for n in SURF.names[:7]], 1)
    for a, b in (("lstyle", "lstyle"), ("vstyle", "vstyle"), ("lightmap", "lightmap")):
        out[a] = s[b][:, 0]
    for n in ("origin", "vecs", "pw", "ph"):
        out[n] = s[n]
    raw = np.frombuffer(parts[LMAPS], "u1").reshape(-1, 128, 128, 3)
    out["off"], colors = corner_light(s, v, index, raw)
    verts, indexes, nv, ni = [], [], 0, 0
    for k in range(len(s)):
        a, c = s["vert"][k], s["verts"][k]
        i, n = s["index"][k], s["indexes"][k]
        out["head"][k, 3], out["head"][k, 5] = nv, ni
        if not c:
            out["head"][k, 4] = out["head"][k, 6] = 0
            continue
        x, p = v[a:a + c], np.zeros(c, PACKED)
        p["xyz"] = np.rint(x["xyz"] * scale)
        m = x["normal"].astype(np.float64)
        m /= np.maximum(np.linalg.norm(m, axis=1, keepdims=True), 1e-9)
        p["normal"][:, 0] = np.rint(np.arccos(np.clip(m[:, 2], -1, 1)) * 256 / (2 * np.pi)).astype(int) & 255
        p["normal"][:, 1] = np.rint(np.arctan2(m[:, 1], m[:, 0]) * 256 / (2 * np.pi)).astype(int) & 255
        p["light"] = np.rint(np.clip(np.nan_to_num(x["light"][:, 0]), 0, 1) * 65535)
        p["color"] = colors[a:a + c]
        st = x["st"].astype(np.float64)
        low = st.min(0)
        step = np.maximum((st.max(0) - low) / 65535, 1e-9)
        p["st"] = np.rint((st - low) / step)
        out["st"][k] = [*low, *step]
        verts.append(p)
        t = index[i:i + n]
        indexes.append((in_strips(t).reshape(-1) if n % 3 == 0 else t).astype("<u2"))
        nv, ni = nv + c, ni + n
    used = sorted({int(x) for x in out["lightmap"] if x >= 0})
    out["lightmap"] = [used.index(x) if x >= 0 else x for x in out["lightmap"]]
    # light in a corner of the big pictures is not possible: they are 128x128 as in the original
    maps = b"".join(vq_texture(np.concatenate([raw[i], np.full((128, 128, 1), 255, "u1")], 2).astype(np.float32),
                               128, 128, 128, 128, RGB565, 0) for i in used)
    pack = np.concatenate(verts).tobytes()
    index = np.concatenate(indexes).tobytes()
    return out.tobytes(), struct.pack("<if", VERTS_PACKED, 1 / scale) + pack, index + b"\0" * (-len(index) % 4), maps


def grid(parts):
    """A table of the different lights, blocks of 4x4x4 places, and the number of its block for each."""
    g = np.frombuffer(parts[GRID], "u1").reshape(-1, 30)
    array = np.frombuffer(parts[GRIDARRAY], "<u2")
    size = [64.0, 64.0, 128.0]
    m = re.search(r'"gridsize"\s+"([^"]*)"', parts[ENTS].split(b"}")[0].decode("latin-1"), re.I)
    if m:
        size = [float(x) for x in m[1].split()]
    box = np.frombuffer(parts[MODELS], "<f4", 6).astype(np.float64)
    low = [np.ceil(np.float32(box[i] / size[i])) for i in range(3)]
    n = [int(np.floor(np.float32(box[3 + i] / size[i])) - low[i]) + 1 for i in range(3)]
    if n[0] * n[1] * n[2] != len(array):
        raise ValueError("the light grid does not fit the level")
    light = np.concatenate([g[:, :3], g[:, 12:15], g[:, 28:30]], 1)
    dark = g[:, 24] == 255
    for color, way in ((4, 4), (4, 8), (8, 8), (8, 16), (16, 16), (16, 32), (32, 32)):
        q = light.astype(np.int64)
        q[:, :6] = np.minimum(q[:, :6] // color * color + color // 2, 255)
        q[:, 6:] = (q[:, 6:] + way // 2) // way * way & 255
        q[dark] = 0
        key = q.astype("u1").copy().view("<u8").reshape(-1)
        table, index = np.unique(np.concatenate([[np.uint64(0)], key]), return_inverse=True)
        place = index.reshape(-1)[1:][array].reshape(n[2], n[1], n[0]).astype("<u2")
        place = np.pad(place, [(0, -k % 4) for k in place.shape])
        z, y, x = (k // 4 for k in place.shape)
        b = place.reshape(z, 4, y, 4, x, 4).transpose(0, 2, 4, 1, 3, 5).reshape(-1, 64)
        blocks, number = np.unique(b, axis=0, return_inverse=True)
        total = len(table) * 8 + len(blocks) * 128 + number.size * 2
        if total <= 400000 and len(blocks) < 65536:
            break
    data = table.astype("<u8").tobytes() + blocks.astype("<u2").tobytes() + number.reshape(-1).astype("<u2").tobytes()
    return struct.pack("<6i", GRID_PACKED, len(table), len(blocks), *n) + data + b"\0" * (-len(data) % 4)


def visibility(raw):
    """One row of bits for every place; 0 is followed by the number of zero bytes."""
    count, size = struct.unpack_from("<ii", raw)
    table, rows, known = [], bytearray(), {}
    for k in range(count):
        row = raw[8 + k * size:8 + (k + 1) * size]
        if row not in known:
            known[row] = len(rows)
            rows += re.sub(rb"\0{1,255}", lambda m: bytes((0, len(m.group()))), row, flags=re.S)
        table.append(known[row])
    return struct.pack(f"<iii{count}i", count, size, VIS_PACKED, *table) + bytes(rows) + b"\0" * (-len(rows) % 4)


def level(name, data):
    if struct.unpack_from("<4si", data) != (b"RBSP", 1):
        raise ValueError("unknown level")
    parts = [data[o:o + n] for o, n in struct.iter_unpack("<ii", data[8:8 + 18 * 8])]
    grid_ = grid(parts) if parts[GRID] and parts[GRIDARRAY] else b""
    parts[SURFS], parts[VERTS], parts[INDEXES], parts[LMAPS] = surfaces(parts)
    parts[GRID], parts[GRIDARRAY] = grid_, b""
    if parts[VIS]:
        parts[VIS] = visibility(parts[VIS])
    table = [x for p in parts for x in (0, len(p))]
    head = struct.pack("<4si36iI", b"RBSP", BSP_SPLIT, *table, zlib.crc32(data) & 0x7fffffff)
    return [(name, head)] + [(f"{name[:-4]}/{i:02}", p) for i, p in enumerate(parts) if p]
