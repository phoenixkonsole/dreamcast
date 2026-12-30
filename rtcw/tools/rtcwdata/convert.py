#!/usr/bin/env python3
"""Turn the data of Return to Castle Wolfenstein into data for the Dreamcast.

    convert.py /path/to/demomain/pak0.pk3 OUT/demomain/pak0.pk3 [-j N] [--report]

Textures become twiddled PowerVR2 textures with a VQ code book, shader files
lose comments and get their missing braces, the navigation data (AAS) loses
the geometry only its compiler needs, sounds become ADPCM for the sound chip. Everything
else is copied. The result contains data of id Software: keep it to yourself.
GPL-3.0-or-later. Needs numpy and Pillow.
"""
import argparse
import binascii
import collections
import functools
import io
import os
import re
import struct
import sys
import wave
import zipfile
from concurrent.futures import ProcessPoolExecutor

import numpy as np

from PIL import Image

from . import split
from .order import ORDER

RGB565, ARGB1555, ARGB4444 = 1, 0, 2


# ------------------------------------------------------------------ textures
def twiddle(w, h):
    """Position in memory of every texel [y, x]."""
    m = min(w, h)
    x, y = np.arange(w, dtype=np.uint32), np.arange(h, dtype=np.uint32)

    def spread(v):
        r = np.zeros_like(v)
        for i in range(11):
            r |= (v >> i & 1) << (2 * i)
        return r
    r = spread(x & (m - 1))[None, :] << 1 | spread(y & (m - 1))[:, None]
    return r + (x // m * m * m)[None, :] + (y // m * m * m)[:, None]


def pack(p, fmt):
    r, g, b, a = (np.clip(np.rint(p[..., i]), 0, 255).astype(np.uint32) for i in range(4))
    if fmt == RGB565:
        return ((r * 31 + 127) // 255 << 11 | (g * 63 + 127) // 255 << 5 | (b * 31 + 127) // 255).astype("<u2")
    if fmt == ARGB1555:
        return ((a >= 128).astype(np.uint32) << 15 | (r * 31 + 127) // 255 << 10 | (g * 31 + 127) // 255 << 5
                | (b * 31 + 127) // 255).astype("<u2")
    return ((a * 15 + 127) // 255 << 12 | (r * 15 + 127) // 255 << 8 | (g * 15 + 127) // 255 << 4
            | (b * 15 + 127) // 255).astype("<u2")


def codebook(v, n=256, rounds=8):
    """k-means; v: [count, 16] floats. Returns (book, index)."""
    uniq, inverse, count = np.unique(v.astype(np.uint8), axis=0, return_inverse=True, return_counts=True)
    inverse = inverse.reshape(-1)
    u = uniq.astype(np.float32)
    if len(u) <= n:
        return np.concatenate([u, np.zeros((n - len(u), v.shape[1]), np.float32)]), inverse
    order = np.argsort(u @ np.array(([3, 6, 1, 4] * 4), np.float32), kind="stable")
    book = u[order[np.linspace(0, len(u) - 1, n).astype(int)]].copy()
    w = count.astype(np.float32)
    sq = (u * u).sum(1)
    for step in range(rounds):
        d = sq[:, None] - 2 * (u @ book.T) + (book * book).sum(1)[None, :]
        near = d.argmin(1)
        if step == rounds - 1:
            break
        total = np.bincount(near, w, n)
        for c in range(book.shape[1]):
            book[:, c] = np.where(total > 0, np.bincount(near, w * u[:, c], n) / np.maximum(total, 1), book[:, c])
        empty = np.flatnonzero(total == 0)
        if len(empty):      # move unused entries to the worst blocks
            worst = np.argsort(-(d[np.arange(len(u)), near] * w))[:len(empty)]
            book[empty] = u[worst]
    return book, near[inverse]


def texture(data, limit):
    im = Image.open(io.BytesIO(data))
    alpha = im.mode in ("RGBA", "LA", "PA")
    im = im.convert("RGBA")
    ow, oh = im.size

    def side(n):
        p = 8
        while p * 2 <= min(limit, n * 1.34):
            p *= 2
        return p
    w, h = side(ow), side(oh)
    if (w, h) != im.size:
        im = im.resize((w, h), Image.Resampling.LANCZOS if min(ow, oh) > 8 else Image.Resampling.NEAREST)
    p = np.asarray(im, np.float32).copy()
    fmt = RGB565
    if alpha and p[..., 3].min() < 250:
        soft = np.mean((p[..., 3] > 24) & (p[..., 3] < 232))
        fmt = ARGB4444 if soft > 0.04 else ARGB1555
    else:
        p[..., 3] = 255
        alpha = False
    if w * h > 2048:
        return vq_texture(p, w, h, ow, oh, fmt, alpha)
    t = np.empty(w * h, "<u2")
    t[twiddle(w, h).reshape(-1)] = pack(p, fmt).reshape(-1)
    return texture_head(w, h, ow, oh, fmt, 0, alpha) + t.tobytes()


def texture_head(w, h, ow, oh, fmt, vq, alpha):
    return struct.pack("<4sHHHHBBBB", b"RTX1", w, h, min(ow, 65535), min(oh, 65535), fmt, vq, alpha, 0)


def vq_texture(p, w, h, ow, oh, fmt, alpha):
    b = p.reshape(h // 2, 2, w // 2, 2, 4).transpose(0, 2, 3, 1, 4).reshape(-1, 16)     # column by column
    book, index = codebook(b)
    order = np.empty(len(index), np.uint8)
    order[twiddle(w // 2, h // 2).reshape(-1)] = index
    return texture_head(w, h, ow, oh, fmt, 1, alpha) + pack(book.reshape(256, 4, 4), fmt).tobytes() + order.tobytes()


def texture_limit(name):
    if name.startswith(("ui/", "menu/", "gfx/2d/", "fonts/", "levelshots/")):
        return 256
    return 64 if name.startswith(("models/players/", "icons/")) and "head" not in name else 128


# ------------------------------------------------------------------- shaders
def walls(read, names):
    """The names of all shaders for walls that something mentions."""
    used = set()
    for n in names:
        if n.endswith((".bsp", ".mdc", ".mds", ".skin", ".menu", ".ai", ".script")):
            used |= {re.sub(rb"\.(tga|jpg)$", b"", x.lower()).decode("latin-1") for x in re.findall(rb'textures/[^\0"\s]+', read(n), re.I)}
    return used


def shaders(data, pictures, walls):
    """No comments, no indentation; entries whose braces do not match are closed. The demo has the
    shaders of the full game: those of which no picture exists or that no level uses are left out."""
    text = re.sub(r"//[^\n]*|/\*.*?\*/", "", data.decode("latin-1").replace("\r", ""), flags=re.S)
    out, depth = [], 0
    for line in text.split("\n"):
        line = " ".join(line.split())
        if not line or line.lower().startswith(("qer_", "q3map_")) and depth:
            continue
        # the name of a new shader in the first column of a file still inside the last one
        if depth == 1 and re.match(r"^(textures|models|gfx|ui|icons|sprites)[/\\]\S+$", line):
            out.append("}")
            depth = 0
        depth += line.count("{") - line.count("}")
        if depth < 0:
            depth = 0
            continue
        out.append(line)
    out += ["}"] * depth
    keep, entry, depth = [], [], 0
    for line in out:
        entry.append(line)
        depth += line.count("{") - line.count("}")
        if depth == 0 and "}" in line:
            body = "\n".join(entry).lower()
            used = re.findall(r"^(?:map|clampmap)\s+([^\s$*]\S*)", body, re.M)
            for a in re.findall(r"^animmap\s+\S+\s+(.*)$", body, re.M):
                used += a.split()
            used += [f"{a}_{s}" for a in re.findall(r"^skyparms\s+([^\s-]\S*)", body, re.M) for s in ("rt", "up")]
            name = entry[0].lower().split()[0]
            if name.startswith("textures/") and name not in walls:
                pass
            elif not used or any(re.sub(r"\.\w+$", "", u.replace("\\", "/")) in pictures for u in used):
                keep += entry
            entry = []
    return ("\n".join(keep + entry) + "\n").encode("latin-1")


# ---------------------------------------------------------------- navigation
AAS_LUMPS = "bboxes vertexes planes edges edgeindex faces faceindex areas settings reach nodes portals portalindex clusters".split()
FACE_LADDER, TRAVEL_ELEVATOR, TRAVEL_JUMPPAD, TRAVEL_FUNCBOB = 2, 11, 18, 19


def aas(data):
    """What AAS_Optimize() of the engine does: only faces of ladders stay."""
    head = bytearray(data[:12 + 14 * 8])
    for i in range(8, len(head)):
        head[i] ^= (i - 8) * 119 & 255
    if head[:4] != b"EAAS" or struct.unpack_from("<i", head, 4)[0] != 8:
        raise ValueError("unknown AAS version")
    lump = {n: data[o:o + l] for n, (o, l) in zip(AAS_LUMPS, struct.iter_unpack("<ii", head[12:]))}
    vert = np.frombuffer(lump["vertexes"], "<f4").reshape(-1, 3)
    edge = np.frombuffer(lump["edges"], "<i4").reshape(-1, 2)
    eidx = np.frombuffer(lump["edgeindex"], "<i4")
    face = np.frombuffer(lump["faces"], "<i4").reshape(-1, 6)        # plane flags numedges firstedge front back
    fidx = np.frombuffer(lump["faceindex"], "<i4")
    area = np.frombuffer(lump["areas"], "<i4").reshape(-1, 12).copy()      # areanum numfaces firstface mins maxs center
    reach = np.frombuffer(lump["reach"], "<i4").reshape(-1, REACH // 4).copy()
    vmap, emap, fmap = {}, {}, {}
    v2, e2, ei2, f2, fi2 = [vert[0]], [edge[0] * 0], [], [face[0] * 0], []

    def new_edge(n):
        a = abs(int(n))
        if a not in emap:
            pair = []
            for v in edge[a]:
                if int(v) not in vmap:
                    vmap[int(v)] = len(v2)
                    v2.append(vert[v])
                pair.append(vmap[int(v)])
            emap[a] = len(e2)
            e2.append(pair)
        return emap[a] if n > 0 else -emap[a]

    def new_face(n):
        a = abs(int(n))
        if not face[a][1] & FACE_LADDER:
            return 0
        if a not in fmap:
            f = face[a].copy()
            first = len(ei2)
            ei2.extend(new_edge(x) for x in eidx[f[3]:f[3] + f[2]])
            f[3] = first
            fmap[a] = len(f2)
            f2.append(f)
        return fmap[a] if n > 0 else -fmap[a]
    for a in area[1:]:
        first = len(fi2)
        fi2.extend(x for x in (new_face(n) for n in fidx[a[2]:a[2] + a[1]]) if x)
        a[1], a[2] = len(fi2) - first, first
    for r in reach:
        if r[TRAVELTYPE] & 0xffffff in (TRAVEL_ELEVATOR, TRAVEL_JUMPPAD, TRAVEL_FUNCBOB):
            continue
        r[1] = (1 if r[1] > 0 else -1) * fmap.get(abs(int(r[1])), 0)
        r[2] = (1 if r[2] > 0 else -1) * emap.get(abs(int(r[2])), 0)
    i4 = lambda x: np.asarray(x, "<i4").tobytes()
    lump |= {"vertexes": np.asarray(v2, "<f4").tobytes(), "edges": i4(e2), "edgeindex": i4(ei2 or [0]), "faces": i4(f2),
             "faceindex": i4(fi2 or [0]), "areas": area.tobytes(), "reach": reach.tobytes()}
    out, table, pos = [], b"", len(head)
    for n in AAS_LUMPS:
        table += struct.pack("<ii", pos, len(lump[n]))
        out.append(lump[n] + b"\0" * (-len(lump[n]) % 4))
        pos += len(out[-1])
    head[12:] = table
    for i in range(8, len(head)):
        head[i] ^= (i - 8) * 119 & 255
    return bytes(head) + b"".join(out)


def crc16(data):
    return binascii.crc_hqx(bytes(data), 0xffff)


def rcd(data, nav):
    """The route cache, for the navigation data as aas() writes it: what each area sees stays, the
    routes go. The engine finds them again when somebody walks there, and has a limit for them."""
    head = list(struct.unpack_from("<9i", data))
    if head[:2] != [int.from_bytes(b"MERC", "little"), 15]:
        raise ValueError("unknown route cache")
    pos = 36
    for _ in range(head[7] + head[8]):
        pos += struct.unpack_from("<i", data, pos)[0]
    end = pos
    for _ in range(head[2]):
        end += 4 + struct.unpack_from("<i", data, end)[0]
    if end + 12 * head[2] != len(data):
        raise ValueError("route cache has an unexpected length")
    table = bytearray(nav[:12 + 14 * 8])
    for i in range(8, len(table)):
        table[i] ^= (i - 8) * 119 & 255
    lump = {n: nav[o:o + l] for n, (o, l) in zip(AAS_LUMPS, struct.iter_unpack("<ii", table[12:]))}
    head[4:] = crc16(lump["areas"]), crc16(lump["clusters"]), crc16(lump["reach"]), 0, 0
    return struct.pack("<9i", *head) + data[pos:]


REACH = 44          # bytes of aas_reachability_t
TRAVELTYPE = 9


# -------------------------------------------------------------------- levels
LUMP_LIGHTMAPS = 14
LUMP_VERTS, LUMP_INDEXES, LUMP_SURFACES, LUMP_GRID, LUMP_VIS = 10, 11, 13, 15, 16
BSP_SPLIT = 47 | 0x200
VERTS_PACKED, GRID_PACKED, VIS_PACKED = 0x31565254, 0x31475254, 0x31535254
LARGE = rb'"classname" "(ai_(loper|supersoldier|protosoldier|stimsoldier\w*|boss\w*|heinrich)|boss\w*)"'


def lightmap(raw):
    """One light map: as bright as R_ColorShiftLightingBytes() makes it, then a VQ texture."""
    c = brighter(np.frombuffer(raw, "u1").reshape(128, 128, 3))
    return vq_texture(np.concatenate([c, np.full((128, 128, 1), 255)], 2).astype(np.float32), 128, 128, 128, 128, RGB565, 0)


def brighter(c):
    """R_ColorShiftLightingBytes() for r_mapOverBrightBits 2; c: [..., 3]"""
    c = c.astype(np.int64) << 2
    top = c.max(-1, keepdims=True)
    return np.where(top > 255, c * 255 // np.maximum(top, 1), c).astype("u1")


def light_grid(raw):
    """8 bytes for every place: a table of the different ones and 16 bit for every place."""
    g = np.frombuffer(raw, "u1").reshape(-1, 8).copy()
    g[:, :3], g[:, 3:6] = brighter(g[:, :3]), brighter(g[:, 3:6])
    dark = ~g[:, :3].any(1)
    g[dark] = 0                 # in a wall, not looked at
    for color, way in ((1, 1), (4, 4), (4, 8), (8, 8), (8, 16), (16, 16), (16, 32)):
        q = g.astype(np.int64)
        q[:, :6] = np.minimum(q[:, :6] // color * color + color // 2, 255)
        q[:, 6:] = (q[:, 6:] + way // 2) // way * way & 255
        q[dark] = 0
        table, index = np.unique(q.astype("u1").copy().view("<u8").reshape(-1), return_inverse=True)
        if len(table) <= 12000:
            break
    return struct.pack("<ii", GRID_PACKED, len(table)) + table.astype("<u8").tobytes() + index.astype("<u2").tobytes()


def vertices(verts, surfaces):
    """44 -> 20 bytes. The texture coordinates are 16 bit over the range they have in their surface,
    which takes the place of lightmapX ... lightmapHeight in the surface."""
    v = np.frombuffer(verts, "<f4").reshape(-1, 11)
    color = np.frombuffer(verts, "u1").reshape(-1, 44)[:, 40:].copy()
    color[:, :3] = brighter(color[:, :3])
    s = np.frombuffer(surfaces, "<i4").reshape(-1, 26).copy()
    scale = 8.0
    while np.abs(v[:, :3]).max() * scale > 32760:
        scale /= 2
    out = np.zeros(len(v), [("xyz", "<i2", 3), ("normal", "u1", 2), ("st", "<u2", 2), ("light", "<u2", 2), ("color", "u1", 4)])
    out["xyz"] = np.rint(v[:, :3] * scale)
    n = v[:, 7:10].astype(np.float64)
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    out["normal"][:, 0] = np.rint(np.arccos(np.clip(n[:, 2], -1, 1)) * 256 / (2 * np.pi)).astype(int) & 255
    out["normal"][:, 1] = np.rint(np.arctan2(n[:, 1], n[:, 0]) * 256 / (2 * np.pi)).astype(int) & 255
    out["light"] = np.rint(np.clip(v[:, 5:7], 0, 1) * 65535)
    out["color"] = color
    for k in range(len(s)):
        a, c = s[k, 3:5]
        if c and s[k, 2] != 4:
            st = v[a:a + c, 3:5].astype(np.float64)
            low = st.min(0)
            step = np.maximum((st.max(0) - low) / 65535, 1e-9)
            out["st"][a:a + c] = np.rint((st - low) / step)
            s[k, 8:12] = np.array([*low, *step], "<f4").view("<i4")
    return struct.pack("<if", VERTS_PACKED, 1 / scale) + out.tobytes(), s.tobytes()


def visibility(raw):
    """One row of bits for every place. 0 is followed by the number of zero bytes; a table of the rows
    comes first."""
    count, size = struct.unpack_from("<ii", raw)
    table, rows, known = [], bytearray(), {}
    for k in range(count):
        row = raw[8 + k * size:8 + (k + 1) * size]
        if row not in known:
            known[row] = len(rows)
            rows += re.sub(rb"\0{1,255}", lambda m: bytes((0, len(m.group()))), row)
        table.append(known[row])
    return struct.pack(f"<iii{count}i", count, size, VIS_PACKED, *table) + bytes(rows) + b"\0" * (-len(rows) % 4)


def bsp(name, data, checksum):
    """The engine loads a level part by part: the header and every lump become files of their own."""
    if struct.unpack_from("<4si", data) != (b"IBSP", 47):
        raise ValueError("unknown level")
    out, table = [], []
    parts = [data[o:o + n] for o, n in struct.iter_unpack("<ii", data[8:8 + 17 * 8])]
    parts[LUMP_VERTS], parts[LUMP_SURFACES] = vertices(parts[LUMP_VERTS], parts[LUMP_SURFACES])
    parts[LUMP_INDEXES] = np.frombuffer(parts[LUMP_INDEXES], "<i4").astype("<u2").tobytes()     # they count from firstVert
    if parts[LUMP_GRID]:
        parts[LUMP_GRID] = light_grid(parts[LUMP_GRID])
    if parts[LUMP_VIS]:
        parts[LUMP_VIS] = visibility(parts[LUMP_VIS])
    for i, part in enumerate(parts):
        n = len(part)
        if i == LUMP_LIGHTMAPS:
            part = b"".join(lightmap(part[k:k + 49152]) for k in range(0, n, 49152))
        table += [0, len(part)]
        if part:
            out.append((f"{name[:-4].lower()}/{i:02}", part))
    return [(name, struct.pack("<4si34iI", b"IBSP", BSP_SPLIT, *table, checksum))] + out


# ------------------------------------------------------------------- figures
MDS_PACKED = 0x204
STEPS = 16, 8, 4, 2, 1


def mds(name, data):
    """Skeletal models: the movement of every bone is packed on its own, in blocks of 16 pictures.
    A channel (one angle) keeps every 16th, 8th ... or every value, whatever stays within the
    tolerance when the engine interpolates, as 8 bit over the range it has in the block.
    The blocks are a file of their own (.mdp), from which the engine reads those it needs."""
    head = list(struct.unpack_from("<ii64s2f9i", data))
    if head[:2] != [int.from_bytes(b"MDSW", "little"), 4]:
        raise ValueError("unknown skeletal model")
    frames, bones, at, bone_at = head[5:9]
    size = 52 + 12 * bones
    raw = np.frombuffer(data, "u1", frames * size, at).reshape(frames, size)
    place = np.concatenate([raw[:, :24], raw[:, 40:52]], 1).copy().view("<f4").astype(np.float64)    # bounds, parentOffset
    place = np.clip(np.rint(place * 64), -32767, 32767).astype(np.int64)
    angle = raw[:, 52:].copy().view("<i2").reshape(frames, bones, 6)[:, :, [0, 1, 2, 4, 5]].reshape(frames, -1).astype(np.int64)
    limit = [64.0] * 6 + [12.0] * 3
    for b in range(bones):
        bone = data[bone_at + 80 * b:bone_at + 80 * b + 64].split(b"\0")[0].lower()
        limit += [(6 if b"finger" in bone else 2.5 if re.search(b"hand|foot|toe|tag|forearm", bone) else 1.2) * 65536 / 360] * 5
    limit = np.array(limit)
    v = np.concatenate([place, angle], 1)
    wrap = lambda x: (x + 32768) % 65536 - 32768
    v = np.concatenate([v, np.repeat(v[-1:], -(frames - 1) % 16 or 16 * (frames == 1), 0)])
    blocks, table = [], []
    pos = 0
    for f in range(0, len(v) - 1, 16):
        c = v[f:f + 17]
        c = c[0] + np.concatenate([np.zeros_like(c[:1]), np.cumsum(wrap(np.diff(c, axis=0)), 0)])     # no jumps at 180 degrees
        low = c.min(0)
        shift = np.maximum(0, np.ceil(np.log2(np.maximum(c.max(0) - low, 1) / 255))).astype(np.int64)
        q = (c - low + (1 << shift >> 1)) >> shift
        q = np.minimum(q, 255)
        code = np.full(c.shape[1], -1)
        code[(np.abs(c - low) <= limit).all(0)] = 0
        for i, step in enumerate(STEPS):
            t = np.arange(17)
            a, w = np.minimum(t // step, 16 // step - 1) * step, None
            w = (t - a)[:, None]
            value = low + (((q[a] * (step - w) + q[a + step] * w) << shift) // step)
            good = (np.abs(value - c) <= limit).all(0) | (step == 1)
            code[(code < 0) & good] = i + 1
        base = np.where(code == 0, (c.min(0) + c.max(0)) // 2, low)
        body = [q[::STEPS[k - 1], n].astype("u1").tobytes() for n, k in enumerate(code) if k]
        block = (code | shift << 3).astype("u1").tobytes()
        block += b"\0" * (len(block) & 1) + (base & 65535).astype("<u2").tobytes() + b"".join(body)
        block += b"\0" * (-len(block) % 4)
        table.append(pos)
        pos += len(block)
        blocks.append(block)
    packed = struct.pack(f"<{len(table) + 1}i", *table, pos)
    # their table moves to the end, so everything behind them moves forward
    cut = frames * size
    out = bytearray(data[:at] + data[at + cut:] + packed)
    move = lambda o: o - cut if o > at else o
    struct.pack_into("<i", out, 4, MDS_PACKED)
    ofs = [struct.unpack_from("<i", data, o)[0] for o in (88, 92, 104, 112)]
    struct.pack_into("<i", out, 88, len(data) - cut)
    for o, x in zip((92, 104, 112), ofs[1:]):
        struct.pack_into("<i", out, o, move(x))
    struct.pack_into("<i", out, 116, len(out))
    surface = move(ofs[2])
    for _ in range(struct.unpack_from("<i", data, 100)[0]):
        struct.pack_into("<i", out, surface + 140, -surface)        # ofsHeader
        surface += struct.unpack_from("<i", out, surface + 172)[0]
    return [(name, bytes(out)), (name.lower()[:-4] + ".mdp", b"".join(blocks))]


def mdc(name, data):
    """Models with movements: the pictures of large surfaces go to a file .mdp, see R_Piece()."""
    surfaces, at = struct.unpack_from("<i", data, 84)[0], struct.unpack_from("<i", data, 104)[0]
    out, pieces, end = bytearray(data[:at]), bytearray(), at
    for _ in range(surfaces):
        v = list(struct.unpack_from("<14i", data, at + 68))
        flags, comp, base, shaders, verts, tris, o_tris, o_shaders, o_st, o_xyz, o_comp, o_bases, o_comps, size = v
        s = data[at:at + size]
        a, b, c = verts * 8 * base, verts * 4 * comp, 0
        if a + b > 24576 and o_comp == o_xyz + a and o_xyz < o_bases and o_xyz + a + b <= size:
            s = s[:o_xyz] + s[o_xyz + a + b:]
            c = a + b
            v[9], v[10] = -len(pieces) - 1, -len(pieces) - a - 1
            pieces += data[at + o_xyz:at + o_xyz + c]
            for k in (11, 12, 13):
                v[k] -= c
            for k in (6, 7, 8):
                v[k] -= c if v[k] > o_xyz else 0
            s = s[:68] + struct.pack("<14i", *v) + s[68 + 56:]
        out += s
        at += size
    if not pieces:
        return [(name, data)]
    struct.pack_into("<i", out, 108, len(out))
    return [(name, bytes(out)), (name.lower()[:-4] + ".mdp", bytes(pieces))]


# -------------------------------------------------------------------- sounds
ADPCM_STEPS = 230, 230, 230, 230, 307, 409, 512, 614
SIMPLE = 65504          # samples: a channel of the sound chip plays no more without help
BLOCK = 4096            # music: so many bytes for the left side, then as many for the right side
# only read when they are played: they belong to weapons that are rare or not in the demo
LATE = re.compile(r"flamethrower|flame|tesla|/colt/|/rocket/|loogie|sniper|venom|panzer|fg42|snooper|garand|thompson")


@functools.lru_cache(None)
def to_zero(value):
    """An even number of codes that bring the decoder from value (small) and the smallest step to 0
    and the smallest step."""
    ways = {(value, 127): b""}
    for n in range(40):
        if n % 2 == 0 and (0, 127) in ways:
            return ways[0, 127]
        new = {}
        for (v, step), codes in ways.items():
            for c in (0, 1, 2, 3, 4, 8, 9, 10, 11, 12):
                change = step * (2 * (c & 7) + 1) >> 3
                to = v - change if c & 8 else v + change
                if abs(to) < 300:
                    new.setdefault((to, max(127, step * ADPCM_STEPS[c & 7] >> 8)), codes + bytes([c]))
        ways = new
    return b""


def adpcm(samples, again=False):
    """Yamaha ADPCM as the sound chip decodes it, low half of a byte first. again: afterwards the decoder
    goes on with the start and is not reset, so it has to be at 0 then, or the error adds up."""
    value, step, code = 0, 127, bytearray()
    put = code.append
    for x in samples:
        d = x - value
        sign = 0
        if d < 0:
            sign, d = 8, -d
        size = (d << 2) // step
        if size > 7:
            size = 7
        change = step * (2 * size + 1) >> 3
        while change > 32767:       # the chip limits it, the error would stay
            size -= 1
            change = step * (2 * size + 1) >> 3
        if sign:
            value -= change
            if value < -32768:
                value = -32768
        else:
            value += change
            if value > 32767:
                value = 32767
        step = step * ADPCM_STEPS[size] >> 8
        if step < 127:
            step = 127
        elif step > 24576:
            step = 24576
        put(size | sign)
    if len(code) & 1:
        put(0)
        value += step >> 3
    if again:
        code += to_zero(value)
    return (np.frombuffer(bytes(code[0::2]), "u1") | np.frombuffer(bytes(code[1::2]), "u1") << 4).tobytes()


def treble(s, rate, start=5400.0):
    """How much of what is heard is above start (in Hz), 0 to 1 (with the A curve of the ear)."""
    if len(s) < 64:
        return 0
    f2 = np.fft.rfftfreq(len(s), 1 / rate) ** 2
    a = 12194.0 ** 2 * f2 * f2 / ((f2 + 20.6 ** 2) * np.sqrt((f2 + 107.7 ** 2) * (f2 + 737.9 ** 2)) * (f2 + 12194.0 ** 2))
    power = (np.abs(np.fft.rfft(s - s.mean())) * a) ** 2
    return power[f2 > start ** 2].sum() / (power.sum() + 1e-9)


def talk(s, rate):
    """How far the mouth is open, 30 times a second. The engine used to add up samples for that."""
    n = rate // 110
    at = (np.arange(int(len(s) * 30 / rate) + 1) * rate / 30).astype(int) + n
    loud = np.append(np.where(np.abs(s) > 5000, s, 0), np.zeros(4 * n))
    total = np.append(0, np.cumsum(loud))
    v = np.abs(total[at + n] - total[at]) / (2 * n)
    return np.where(v < 25, 0, np.minimum(v, 255)).astype(np.uint8).tobytes()


def resampled(s, r, rate):
    if r > rate * 1.1 and len(s) > 8:       # low pass, then fewer samples
        k = np.sinc(np.arange(-24, 25) * rate / r) * np.hamming(49)
        s = np.convolve(s, k / k.sum(), "same") if len(s) > 49 else s
    n = max(1, int(len(s) * rate / r))
    return np.interp(np.arange(n) * r / rate, np.arange(len(s)), s) if len(s) else np.zeros(1)


def chip_sound(name, data):
    """Header of 32 bytes: RTSD, rate, channels, 1 = only when played, samples, bytes about the mouth.
    Then these bytes and the samples, both filled up to whole 32 bytes. The name stays .wav."""
    w = wave.open(io.BytesIO(data))
    ch, width, r = w.getnchannels(), w.getsampwidth(), w.getframerate()
    raw = w.readframes(w.getnframes())
    s = np.frombuffer(raw, "<i2").astype(np.float64) if width == 2 else (np.frombuffer(raw, "u1").astype(np.float64) - 128) * 256
    s = s[:len(s) // ch * ch].reshape(-1, ch)
    low = name.lower()
    jingle = re.search("/l_(failed|complete)", low) is not None        # played like a sound
    music = low.startswith("sound/music/") and not jingle
    sides = [s[:, i] for i in range(min(ch, 2))] if music else [s.mean(1)]
    # The sound memory is too small for 22 kHz everywhere, and most sounds have nothing up there.
    seconds = len(s) / r
    speech = "/scenaric/" in low
    rate = 11025
    if r > 20000 and (music or jingle or (speech or seconds < SIMPLE / 22050) and treble(sides[0], r) > .03):
        rate = 22050
    elif not speech and treble(sides[0], r, 3800.0) < .01:
        rate = 8000
    sides = [resampled(x, r, rate) for x in sides]
    n = len(sides[0])
    again = music or n > SIMPLE
    if again:                   # played round and round: the end has to fit to the start
        fade = min(64, n)
        for x in sides:
            x[n - fade:] *= np.linspace(1, 0, fade)
        sides = [np.append(x, np.zeros(32)) for x in sides]     # until the steps are small
    mouth = b"" if music else talk(sides[0], rate)
    codes = [adpcm(np.clip(np.rint(x), -32768, 32767).astype(int).tolist(), again) for x in sides]
    if again:
        n = max(map(len, codes)) * 2
        codes = [c + b"\x80" * (n // 2 - len(c)) for c in codes]
    late = jingle or LATE.search(low) is not None
    out = struct.pack("<4sHBBII16x", b"RTSD", rate, len(codes), late, n, len(mouth))
    out += mouth + bytes(-len(mouth) % 32)
    if len(codes) == 2:
        codes = [c + b"\x80" * (-len(c) % BLOCK) for c in codes]
        return out + b"".join(c[i:i + BLOCK] for i in range(0, len(codes[0]), BLOCK) for c in codes)
    return out + codes[0] + b"\x80" * (-len(codes[0]) % 32)


def sound(data, rate=11025):
    """A plain .wav, mono. Not for this port any more: et/tools uses it."""
    try:
        w = wave.open(io.BytesIO(data))
        ch, width, r, n = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
        raw = w.readframes(n)
    except (wave.Error, EOFError):
        return data
    s = np.frombuffer(raw, "<i2").astype(np.float32) if width == 2 else (np.frombuffer(raw, "u1").astype(np.float32) - 128) * 256
    s = s[:len(s) // ch * ch].reshape(-1, ch).mean(1)
    if r >= rate * 2 and len(s) > 8:        # low pass, then every second sample
        k = np.sinc(np.arange(-12, 13) / 2) * np.hamming(25)
        s = np.convolve(s, k / k.sum(), "same")
    n = max(1, int(len(s) * rate / r))
    s = np.interp(np.arange(n) * r / rate, np.arange(len(s)), s) if len(s) else np.zeros(1)
    out = io.BytesIO()
    with wave.open(out, "wb") as o:
        o.setnchannels(1)
        o.setsampwidth(2)
        o.setframerate(rate)
        o.writeframes(np.clip(np.rint(s), -32768, 32767).astype("<i2").tobytes())
    return out.getvalue()


# --------------------------------------------------------------------- menus
def sound_menu(name, head):
    """"System" is about video cards. What is left for a console is how loud it is."""
    def item(what, y, text, cvar, normal):
        return f"""
	itemDef {{ name {what} type ITEM_TYPE_SLIDER text "{text}" cvarfloat "{cvar}" {normal} 0 1
		rect 72 {y} 300 16 textalign ITEM_ALIGN_RIGHT textalignx 142 textaligny 13 textscale .25
		style WINDOW_STYLE_FILLED backcolor 1 1 1 .07 forecolor 1 1 1 1 visible 1 }}"""
    return (f"""#include "ui/menudef.h"
{{
menuDef {{ name "{name}" visible 0 fullscreen 0 rect 100 125 443 340 focusColor 1 .75 0 1 style 1 border 1
	{head}
	itemDef {{ name window rect 0 2 443 130 style WINDOW_STYLE_FILLED border 1 bordercolor .5 .5 .5 .5
		forecolor 1 1 1 1 backcolor 0 0 0 .5 visible 1 decoration }}""" +
            item("effects", 40, "Effects Volume:", "s_volume", .8) + item("music", 75, "Music Volume:", "s_musicvolume", .25) +
            "\n}\n}\n").encode()


def pad_menu(name, head):
    """"Controls" is about the keys of a keyboard. A controller has few: the page shows them, the
    program (rtcw/sys/rt_pad.c) fills in what they do."""
    row = ("textscale .22 style WINDOW_STYLE_FILLED backcolor 1 1 1 .07 forecolor 1 1 1 1 visible 1 "
           "textalign ITEM_ALIGN_RIGHT textalignx 142 textaligny 10")
    out = [f"""#include "ui/menudef.h"
{{
menuDef {{ name "{name}" visible 0 fullscreen 0 rect 100 125 443 340 focusColor 1 .75 0 1 style 1 border 1
	{head}
	itemDef {{ name window rect 0 2 443 296 style WINDOW_STYLE_FILLED border 1 bordercolor .5 .5 .5 .5
		forecolor 1 1 1 1 backcolor 0 0 0 .6 visible 1 decoration }}
	itemDef {{ name layout type ITEM_TYPE_MULTI text "Layout:" cvar "rt_layout"
		cvarFloatList {{ "Standard" 0 "Buttons A B X Y move" 1 "Stick moves" 2 }} rect 62 8 320 12 {row} }}
	itemDef {{ name speed type ITEM_TYPE_SLIDER text "Look Speed:" cvarfloat "sensitivity" 5 1 11 rect 62 22 320 12 {row} }}
	itemDef {{ name invert type ITEM_TYPE_YESNO text "Invert Up and Down:" cvar "rt_invert" rect 62 36 320 12 {row} }}
	itemDef {{ name aim type ITEM_TYPE_YESNO text "Aim Help:" cvar "rt_aimhelp" rect 62 50 320 12 {row} }}
	itemDef {{ name run type ITEM_TYPE_YESNO text "Always Run:" cvar "cl_run" rect 62 64 320 12 {row} }}
	itemDef {{ name change type ITEM_TYPE_MULTI text "Take New Weapon:" cvar "cg_autoswitch"
		cvarFloatList {{ "Never" 0 "Always" 1 "If New" 2 "If Better" 3 "New or Better" 4 "New and Better" 5 }} rect 62 78 320 12 {row} }}"""]

    def text(x, y, what, color="1 1 1 1"):
        out.append(f"""	itemDef {{ name keys rect {x} {y} 150 12 {what} style 0 textscale .2 textalign 0 textalignx 0 textaligny 10
		forecolor {color} visible 1 decoration }}""")

    head_color = "1 .75 0 1"
    for x, what in ((40, "Button"), (150, "Alone"), (285, "With L held down")):
        text(x, 94, f'text "{what}"', head_color)
    rows = (("Stick", "stick"), ("Cross up", 4), ("Cross down", 5), ("Cross left", 6), ("Cross right", 7),
            ("A", 0), ("B", 1), ("X", 2), ("Y", 3), ("R", 8))
    y = 109
    for button, n in rows:
        text(40, y, f'text "{button}"')
        text(150, y, f'cvar "rt_key{n}"' if n == "stick" else f'cvar "rt_key{n}a"')
        if n != "stick":
            text(285, y, f'cvar "rt_key{n}b"')
        y += 14
    text(40, y, 'text "L"')
    text(150, y, 'text "Next weapon (short press)"')
    text(40, y + 14, 'text "Start"')
    text(150, y + 14, 'text "Menu"')
    text(40, y + 30, 'text "Hold Use and step left or right to lean around a corner."', head_color)
    return ("\n".join(out) + "\n}\n}\n").encode()


MENUS = {
    "ui/ingame_controls.menu": pad_menu("ingame_controls", "outOfBoundsClick"),
    "ui/controls.menu": pad_menu("control_menu", "onEsc { close control_menu ; close setup_menu ; open main }"),
    "ui/ingame_system.menu": sound_menu("ingame_system", "outOfBoundsClick"),
    "ui/system.menu": sound_menu("system_menu", "onEsc { close system_menu ; close setup_menu ; open main }"),
}


# --------------------------------------------------------------------- files
def convert(job):
    """Returns the new files [(name, data)] and an error or None."""
    name, data = job
    low = name.lower()
    ext = low.rsplit(".", 1)[-1]
    try:
        if ext in ("tga", "jpg"):
            return [(low.rsplit(".", 1)[0] + ".rtx", texture(data, texture_limit(low)))], None
        if ext == "bsp":
            return bsp(name, *data), None
        if ext == "mdc":
            return mdc(name, data), None
        if ext == "mds":
            return mds(name, data), None
        if low in MENUS:
            return [(name, MENUS[low])], None
        if ext == "wav":
            return [(name, chip_sound(name, data))], None
        todo = {"shader": shaders, "aas": aas, "rcd": rcd}.get(ext)
        if todo:
            return [(name, todo(*data) if isinstance(data, tuple) else todo(data))], None
    except Exception as e:      # keep the original and say so
        return [(name, data[0] if isinstance(data, tuple) else data)], f"{name}: {type(e).__name__}: {e}"
    return [(name, data)], None


DROP = ("bak", "menubak", "map", "srf")


def split_level(job):
    source, level, part = job
    with zipfile.ZipFile(source) as z:
        names = {n.lower(): n for n in z.namelist()}
        return split.split(level, lambda n: z.read(names[n.lower()]), part)


def convert_pack(source, target, jobs=None, progress=lambda done, total: None, line=print):
    """Converts a whole archive. progress may raise to stop. Returns sizes before and after, files, warnings."""
    with ProcessPoolExecutor(jobs) as pool:
        try:
            return _convert_pack(source, target, pool, progress, line)
        except BaseException:
            pool.shutdown(wait=False, cancel_futures=True)
            raise


def in_order(path, order=ORDER):
    """Puts the files of an archive into the order in which the game reads them."""
    place = {n: i for i, n in enumerate(order)}
    with zipfile.ZipFile(path) as src, open(path, "rb") as data, zipfile.ZipFile(path + ".new", "w") as dst:
        files = sorted(src.infolist(), key=lambda f: f.header_offset)
        ends = [f.header_offset for f in files[1:]] + [src.start_dir]
        for f, end in sorted(zip(files, ends), key=lambda x: place.get(x[0].filename.lower(), len(place))):
            data.seek(f.header_offset)
            f.header_offset = dst.fp.tell()
            dst.fp.write(data.read(end - data.tell()))      # as it is, not packed again
            dst.filelist.append(f)
            dst.NameToInfo[f.filename] = f
        dst.start_dir = dst.fp.tell()
        dst._didModify = True
    os.replace(path + ".new", path)


def _convert_pack(source, target, pool, progress, line):
    before, after, seen, bad = collections.Counter(), collections.Counter(), set(), 0
    with zipfile.ZipFile(source) as src, zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as dst:
        have = {n.lower() for n in src.namelist()}
        pictures = {n.rsplit(".", 1)[0] for n in have if n.endswith((".tga", ".jpg"))}
        large, parts = {}, {}
        where = {n.lower(): n for n in src.namelist()}
        levels = [l for l in split.LEVELS if f"maps/{l}.bsp" in have]
        for files in pool.map(split_level, [(source, l, i) for l in levels for i in range(len(split.LEVELS[l]))]):
            parts |= files
        have |= set(parts)

        def original(n):
            return parts[n.lower()] if n.lower() in parts else src.read(where[n.lower()])

        used = walls(original, have)

        def read(n):
            low, data = n.lower(), original(n)
            if low.endswith(".rcd"):        # belongs to the converted .aas
                return data, aas(original(n[:-4] + ".aas"))
            if low.endswith(".shader"):
                return data, pictures, used
            if low.endswith(".bsp"):        # the navigation data knows the check sum of its level
                nav = low[:-4] + "_b0.aas"
                return data, struct.unpack("<I", bytes(b ^ i * 119 & 255 for i, b in enumerate(original(nav)[8:12])))[0] \
                    if nav in have else binascii.crc32(data)
            return data

        def wanted(n):
            low = n.lower()
            if low.endswith("/") or low.rsplit(".", 1)[-1] in DROP:
                return False
            if low.endswith(("_b1.aas", "_b1.rcd")):        # ways for large figures, if the level has any
                level = low[:-7] + ".bsp"
                if level not in large:
                    large[level] = level not in have or re.search(LARGE, original(level)) is not None
                return large[level]
            return True
        names = [n for n in list(where.values()) + sorted(set(parts) - set(where)) if wanted(n)]
        names.sort(key=lambda n: (n.lower().endswith(".jpg"), n))      # a TGA wins over a JPEG of the same name
        for done, (n, (files, error)) in enumerate(zip(names, pool.map(convert, ((n, read(n)) for n in names), chunksize=4))):
            progress(done, len(names))
            ext = n.lower().rsplit(".", 1)[-1]
            before[ext] += src.getinfo(n).file_size if n in src.NameToInfo else 0
            if error:
                line(error)
                bad += 1
            for name, data in files:
                after[ext] += len(data)
                if name in seen:
                    continue
                seen.add(name)
                # textures and sounds do not get smaller and would only cost time to unpack
                dst.writestr(name, data, zipfile.ZIP_STORED if name.endswith((".rtx", ".wav", ".mdp")) else None)
    in_order(target)
    with zipfile.ZipFile(target, "a") as dst:         # whole sectors: see the archive reader in rt_dc.c
        dst.comment = b" " * (-os.path.getsize(target) % 2048)
    return before, after, len(seen), bad


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("source")
    p.add_argument("target")
    p.add_argument("-j", type=int, default=None)
    a = p.parse_args()
    before, after, files, bad = convert_pack(a.source, a.target, a.j, line=lambda text: print("warning:", text, file=sys.stderr))
    for e, s in before.most_common(12):
        print(f"{e:8} {s / 1024:10.0f} KB -> {after[e] / 1024:8.0f} KB")
    print(f"{files} files, {bad} warnings")


if __name__ == "__main__":
    main()
