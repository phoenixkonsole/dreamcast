#!/usr/bin/env python3
"""Turn the data of Return to Castle Wolfenstein into data for the Dreamcast.

    convert.py /path/to/demomain/pak0.pk3 OUT/demomain/pak0.pk3 [-j N] [--report]

Textures become twiddled PowerVR2 textures with a VQ code book, shader files
lose comments and get their missing braces, the navigation data (AAS) loses
the geometry only its compiler needs, sounds become 11 kHz mono. Everything
else is copied. The result contains data of id Software: keep it to yourself.
GPL-3.0-or-later. Needs numpy and Pillow.
"""
import argparse
import collections
import io
import re
import struct
import sys
import wave
import zipfile
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image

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
    vq = w * h > 2048
    if vq:
        b = p.reshape(h // 2, 2, w // 2, 2, 4).transpose(0, 2, 3, 1, 4).reshape(-1, 16)     # column by column
        book, index = codebook(b)
        order = np.empty(len(index), np.uint8)
        order[twiddle(w // 2, h // 2).reshape(-1)] = index
        body = pack(book.reshape(256, 4, 4), fmt).tobytes() + order.tobytes()
    else:
        t = np.empty(w * h, "<u2")
        t[twiddle(w, h).reshape(-1)] = pack(p, fmt).reshape(-1)
        body = t.tobytes()
    return struct.pack("<4sHHHHBBBB", b"RTX1", w, h, min(ow, 65535), min(oh, 65535), fmt, vq, alpha, 0) + body


def texture_limit(name):
    if name.startswith(("ui/", "menu/", "gfx/2d/", "fonts/", "levelshots/")):
        return 256
    return 64 if name.startswith(("models/players/", "icons/")) and "head" not in name else 128


# ------------------------------------------------------------------- shaders
def shaders(data):
    """No comments, no indentation; entries whose braces do not match are closed."""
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
    return ("\n".join(out) + "\n").encode("latin-1")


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


REACH = 44          # bytes of aas_reachability_t
TRAVELTYPE = 9


# -------------------------------------------------------------------- sounds
def sound(data, rate=11025):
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


# --------------------------------------------------------------------- files
def convert(job):
    name, data = job
    low = name.lower()
    ext = low.rsplit(".", 1)[-1]
    try:
        if ext in ("tga", "jpg"):
            return low.rsplit(".", 1)[0] + ".rtx", texture(data, texture_limit(low)), None
        if ext == "shader":
            return name, shaders(data), None
        if ext == "aas":
            return name, aas(data), None
        if ext == "wav":
            return name, sound(data), None
    except Exception as e:      # keep the original and say so
        return name, data, f"{name}: {type(e).__name__}: {e}"
    return name, data, None


DROP = ("bak", "menubak", "rcd", "map", "srf")


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("source")
    p.add_argument("target")
    p.add_argument("-j", type=int, default=None)
    a = p.parse_args()
    before, after, seen, bad = collections.Counter(), collections.Counter(), set(), 0
    with zipfile.ZipFile(a.source) as src, zipfile.ZipFile(a.target, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as dst, \
            ProcessPoolExecutor(a.j) as pool:
        names = [n for n in src.namelist() if not n.endswith("/") and n.lower().rsplit(".", 1)[-1] not in DROP]
        names.sort(key=lambda n: (n.lower().endswith(".jpg"), n))      # a TGA wins over a JPEG of the same name
        for n, (name, data, error) in zip(names, pool.map(convert, ((n, src.read(n)) for n in names), chunksize=4)):
            ext = n.lower().rsplit(".", 1)[-1]
            before[ext] += src.getinfo(n).file_size
            after[ext] += len(data)
            if error:
                print("warning:", error, file=sys.stderr)
                bad += 1
            if name in seen:
                continue
            seen.add(name)
            # textures and sounds do not get smaller and would only cost time to unpack
            dst.writestr(name, data, zipfile.ZIP_STORED if name.endswith((".rtx", ".wav")) else None)
    for e, s in before.most_common(12):
        print(f"{e:8} {s / 1024:10.0f} KB -> {after[e] / 1024:8.0f} KB")
    print(f"{len(seen)} files, {bad} warnings")


if __name__ == "__main__":
    main()
