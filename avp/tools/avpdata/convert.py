#!/usr/bin/env python3
"""Aliens versus Predator for the Dreamcast: turns the data of the free demos for the PC into data for the disc.

(c) 2026 Pascal Papara. MIT licence, see ../../LICENSE.

convert.py DEMO TARGET      DEMO: folder of the Marine, the Alien or the Predator demo, unpacked

Pictures become textures of the PowerVR2 (vector quantised, with smaller sizes for the distance), sounds become
ADPCM of the AICA. The program needs nothing else to be changed. Nothing here runs a program of the demo.
"""
from __future__ import annotations

import os
import re
import struct
import sys

os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")       # several processes share the work already
import numpy as np

MAGIC = b"AVPT"
C1555, C565 = 0, 1
CODES = 256
# read letter by letter; partclfx has many small pictures in one: smaller sizes and VQ would mix the neighbours
PLAIN = ("aa_font", "hudfonts", "dbfont", "fontlite", "fontdark", "smallfont", "partclfx")


class DataError(Exception):
    pass


# ---- the archives (FastFile)
def read_ffl(d: bytes) -> dict[str, bytes]:
    if d[:4] != b"RFFL":
        raise DataError("not a FastFile")
    _, n, head, _ = struct.unpack_from("<4I", d, 4)
    p, base, out = 20, 20 + head, {}
    for _ in range(n):
        at, size = struct.unpack_from("<II", d, p)
        end = d.index(b"\0", p + 8)
        out[d[p + 8:end].decode("latin-1")] = d[base + at:base + at + size]
        p = end + 4 & ~3
    return out


def write_ffl(files: dict[str, bytes]) -> bytes:
    head, body = b"", bytearray()
    for name, data in files.items():
        entry = struct.pack("<II", len(body), len(data)) + name.encode("latin-1") + b"\0"
        head += entry + b"\0" * (-len(entry) & 3)
        body += data + b"\0" * (-len(data) & 31)
    # the data starts at a multiple of 32 so that it can go to the chip as it is
    head += b"\0" * (-(len(head) + 20) & 31)
    return struct.pack("<4s4I", b"RFFL", 0, len(files), len(head), len(body)) + head + bytes(body)


def unhuff(d: bytes) -> bytes:
    """REBCRIF1: Huffman codes of at most 11 bits, the lowest bit first"""
    if d[:8] != b"REBCRIF1":
        return d
    size = struct.unpack_from("<I", d, 12)[0]
    counts, given = struct.unpack_from("<11I", d, 16), d[60:316]
    lengths, values, code, nth = [0] * 2048, [0] * 2048, 0, 255
    for depth, many in enumerate(counts, 1):
        for _ in range(many):
            if nth < 0:
                break
            first = int(format(code, "011b")[::-1], 2)
            for i in range(first, 2048, 1 << depth):
                lengths[i], values[i] = depth, given[nth]
            nth -= 1
            code += 1 << 11 - depth
    out, bits, have, p = bytearray(size), 0, 0, 316
    for i in range(size):
        if have < 11:
            bits |= int.from_bytes(d[p:p + 32], "little") << have
            p += 32
            have += 256
        c = bits & 2047
        out[i] = values[c]
        bits >>= lengths[c]
        have -= lengths[c]
    return bytes(out)


# ---- the pictures (RIM: IFF ILBM with several depths)
def _chunks(d: bytes, p: int, end: int, out: list):
    while p + 8 <= end:
        kind, size = d[p:p + 4], struct.unpack_from(">I", d, p + 4)[0]
        if kind in (b"LIST", b"FORM", b"PROP", b"CAT "):
            _chunks(d, p + 12, min(end, p + 8 + size), out)
        else:
            out.append((kind, d[p + 8:p + 8 + size]))
        p += 8 + size + (size & 1)
    return out


def _unpack_bits(d: bytes, need: int) -> bytes:
    o, i = bytearray(), 0
    while len(o) < need and i < len(d):
        n = d[i]
        i += 1
        if n < 128:
            o += d[i:i + n + 1]
            i += n + 1
        elif n > 128:
            o += d[i:i + 1] * (257 - n)
            i += 1
    return bytes(o) + bytes(need - len(o))


def read_rim(d: bytes) -> np.ndarray:
    """RGBA of the version with the most colours"""
    best, now = None, {}
    for kind, data in _chunks(d, 0, len(d), []):
        if kind == b"BMHD":
            now = {}
        now[kind] = data
        if kind == b"BODY" and b"CMAP" in now and b"BMHD" in now:
            if best is None or len(now[b"CMAP"]) > len(best[b"CMAP"]):
                best = now
    if best is None:
        raise DataError("a picture without colours")
    w, h, _, _, planes, mask, packed, _, clear = struct.unpack(">HHhhBBBBH", best[b"BMHD"][:14])
    row = (w + 15) // 16 * 2
    stored = planes + (mask == 1)
    need = row * stored * h
    body = _unpack_bits(best[b"BODY"], need) if packed else best[b"BODY"][:need].ljust(need, b"\0")
    bits = np.unpackbits(np.frombuffer(body, np.uint8)).reshape(h, stored, row * 8)[:, :planes, :w]
    index = np.zeros((h, w), np.int32)
    for i in range(planes):
        index |= bits[:, i].astype(np.int32) << i
    palette = np.frombuffer(best[b"CMAP"], np.uint8)
    palette = palette[:len(palette) // 3 * 3].reshape(-1, 3)
    out = np.full((h, w, 4), 255, np.uint8)
    out[:, :, :3] = palette[np.minimum(index, len(palette) - 1)]
    if mask == 2:
        out[:, :, 3] = np.where(index == clear, 0, 255)
    return out


# ---- textures
def colours(px: np.ndarray, kind: int) -> np.ndarray:
    p = px.astype(np.uint16)
    r, g, b, a = p[..., 0], p[..., 1], p[..., 2], p[..., 3]
    if kind == C565:
        return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3
    return (a >> 7) << 15 | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3


def _spread(n: np.ndarray) -> np.ndarray:
    out = np.zeros_like(n)
    for i in range(11):
        out |= (n >> i & 1) << 2 * i
    return out


def order(w: int, h: int) -> np.ndarray:
    """where the chip keeps the texel (y, x): a Z that goes down first, squares one after the other"""
    y, x = np.mgrid[0:h, 0:w]
    side = min(w, h)
    return _spread(y % side) | _spread(x % side) << 1 | (x // side + y // side) * side * side


def twiddle(a: np.ndarray) -> np.ndarray:
    out = np.empty(a.shape[0] * a.shape[1], a.dtype)
    out[order(a.shape[1], a.shape[0])] = a
    return out


def _halve(px: np.ndarray) -> np.ndarray:
    f = px.astype(np.float32)
    a = f[..., 3:]
    f = np.concatenate((f[..., :3] * a, a), 2)
    h, w = f.shape[0] // 2, f.shape[1] // 2
    f = f.reshape(h, 2, w, 2, 4).mean((1, 3))
    plain = px[..., :3].astype(np.float32).reshape(h, 2, w, 2, 3).mean((1, 3))
    rgb = np.where(f[..., 3:] > 0, f[..., :3] / np.maximum(f[..., 3:], 1e-3), plain)
    return np.concatenate((rgb, np.where(f[..., 3:] >= 100, 255, 0)), 2).clip(0, 255).astype(np.uint8)


def _nearest(blocks: np.ndarray, book: np.ndarray) -> np.ndarray:
    out = np.empty(len(blocks), np.int64)
    norm = (book * book).sum(1)
    for i in range(0, len(blocks), 4096):
        out[i:i + 4096] = (norm - 2 * blocks[i:i + 4096] @ book.T).argmin(1)
    return out


def codebook(blocks: np.ndarray, weight: np.ndarray, rounds: int = 10) -> np.ndarray:
    """256 blocks that stand for all: split the worst group again and again, then move the centres"""
    unique, back = np.unique(blocks, axis=0, return_inverse=True)
    w = np.bincount(back.ravel(), weight, len(unique)).astype(np.float32)
    if len(unique) <= CODES:
        return np.concatenate((unique, np.zeros((CODES - len(unique), blocks.shape[1]), np.float32)))
    groups = [np.arange(len(unique))]

    def judge(g):
        x, ww = unique[g], w[g][:, None]
        mean = (x * ww).sum(0) / ww.sum()
        spread = ((x - mean) ** 2 * ww).sum(0)
        return spread.sum(), int(spread.argmax()), mean

    notes = [judge(groups[0])]
    while len(groups) < CODES:
        i = max(range(len(groups)), key=lambda k: notes[k][0] if len(groups[k]) > 1 else -1.0)
        g, (_, axis, mean) = groups[i], notes[i]
        low = unique[g, axis] <= mean[axis]
        if low.all() or not low.any():
            low = np.arange(len(g)) < len(g) // 2
        groups[i], new = g[low], g[~low]
        groups.append(new)
        notes[i] = judge(groups[i])
        notes.append(judge(new))
    book = np.stack([n[2] for n in notes])
    for _ in range(rounds):
        near = _nearest(unique, book)
        total = np.bincount(near, w, CODES)
        for k in range(book.shape[1]):
            s = np.bincount(near, w * unique[:, k], CODES)
            book[:, k] = np.where(total > 0, s / np.maximum(total, 1e-6), book[:, k])
    return book.astype(np.float32)


SCALE = np.array([0.55, 0.77, 0.4, 0.8], np.float32)      # how much the eye sees of red, green, blue; holes


def _blocks(px: np.ndarray) -> np.ndarray:
    """2x2 texels as the chip counts them: down first"""
    h, w = px.shape[0] // 2, px.shape[1] // 2
    return px.reshape(h, 2, w, 2, 4).transpose(0, 2, 3, 1, 4).reshape(h, w, 16)


def texture(px: np.ndarray, small: bool = True, vq: bool = True) -> bytes:
    """AVPT: see engine/../sys/a_render.h"""
    h, w = px.shape[:2]
    tw, th = (max(8, 1 << (n - 1).bit_length()) for n in (w, h))
    if (tw, th) != (w, h):
        full = np.zeros((th, tw, 4), np.uint8)
        full[:h, :w] = px
        full[:h, w:] = px[:, -1:]
        full[h:] = full[h - 1:h]
        px = full
    holes = bool((px[..., 3] < 128).any())
    kind = C1555 if holes else C565
    small = small and tw == th
    vq = vq and tw * th > 1024
    levels = [px]
    while small and levels[-1].shape[0] > 1:
        levels.append(_halve(levels[-1]))
    if vq:
        parts = [_blocks(l).astype(np.float32) * np.tile(SCALE, 4) for l in levels if l.shape[0] > 1]
        flat = np.concatenate([p.reshape(-1, 16) for p in parts])
        weight = np.concatenate([np.full(p.shape[0] * p.shape[1], 1 if i < 2 else 0.5) for i, p in enumerate(parts)])
        book = codebook(flat, weight)
        texels = (book.reshape(CODES, 4, 4) / SCALE).round().clip(0, 255).astype(np.uint8)
        data = colours(texels, kind).astype("<u2").tobytes()
        maps = [twiddle(_nearest(p.reshape(-1, 16), book).reshape(p.shape[:2]).astype(np.uint8)).tobytes() for p in parts]
        data += b"".join(reversed(maps + ([maps[-1]] if small else [])))
    else:
        maps = [twiddle(colours(l, kind)).astype("<u2").tobytes() for l in levels]
        data = (bytes(6) if small else b"") + b"".join(reversed(maps))
    return struct.pack("<4s4H4BI", MAGIC, w, h, tw, th, kind, vq, small, holes, len(data)) + bytes(12) + data


def picture(px: np.ndarray) -> bytes:
    """for the menu, which draws by itself: rows of RGB565"""
    h, w = px.shape[:2]
    px = np.where(px[..., 3:] < 128, 0, px).astype(np.uint8)
    data = colours(px, C565).astype("<u2").tobytes()
    return struct.pack("<4s4H4BI", MAGIC, w, h, 0, 0, C565, 0, 0, 0, len(data)) + bytes(12) + data


# ---- sounds
_STEP = np.array([230, 230, 230, 230, 307, 409, 512, 614])


def adpcm(x: np.ndarray) -> bytes:
    out, last, step = bytearray(len(x) + 1 >> 1), 0, 127
    table = _STEP.tolist()
    for i, v in enumerate(x.tolist()):
        d = v - last
        c = 0
        if d < 0:
            c, d = 8, -d
        n = d * 4 // step
        if n > 7:
            n = 7
        d = (n * 2 + 1) * step >> 3
        last = last - d if c else last + d
        last = 32767 if last > 32767 else -32768 if last < -32768 else last
        step = step * table[n] >> 8
        step = 127 if step < 127 else 24576 if step > 24576 else step
        out[i >> 1] |= (c | n) << (i & 1) * 4
    return bytes(out)


MOST, FASTEST = 65504, 22050


def sound(d: bytes) -> bytes:
    """a WAV with the ADPCM of the chip, tag 0x20"""
    if d[:4] != b"RIFF" or d[8:12] != b"WAVE":
        raise DataError("not a WAV")
    p, fmt, data = 12, None, None
    while p + 8 <= len(d):
        kind, size = d[p:p + 4], struct.unpack_from("<I", d, p + 4)[0]
        if kind == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", d, p + 8)
        elif kind == b"data":
            data = d[p + 8:p + 8 + size]
        p += 8 + size + (size & 1)
    if not fmt or data is None or fmt[0] != 1:
        raise DataError("a WAV of an unknown kind")
    _, channels, rate, _, _, bits = fmt
    if bits == 8:
        x = (np.frombuffer(data, np.uint8).astype(np.float32) - 128) * 256
    else:
        x = np.frombuffer(data[:len(data) & ~1], "<i2").astype(np.float32)
    x = x[:len(x) // channels * channels].reshape(-1, channels).mean(1)
    # the counter of the chip has 16 bits, and what is above 11 kHz is not worth the memory
    new = min(rate, FASTEST, int(rate * MOST / max(len(x), 1)))
    if new < rate and len(x) > 1:
        n = min(MOST, int(len(x) * new / rate))
        width = rate / new
        total = np.concatenate(([0], np.cumsum(x, dtype=np.float64)))
        middle = (np.arange(n) + 0.5) * len(x) / n
        a, b = np.clip(middle - width / 2, 0, len(x)), np.clip(middle + width / 2, 0, len(x))
        at = np.arange(len(total))
        x = (np.interp(b, at, total) - np.interp(a, at, total)) / np.maximum(b - a, 1e-6)
        rate = new
    body = adpcm(x.round().clip(-32768, 32767).astype(np.int32))
    head = struct.pack("<4sIHHIIHH", b"fmt ", 16, 0x20, 1, rate, rate // 2, 1, 4)
    body += b"\0" * (len(body) & 1)
    return b"RIFF" + struct.pack("<I", 12 + len(head) + len(body)) + b"WAVE" + head + b"data" + struct.pack("<I", len(body)) + body


# The demos count the common sounds differently from the released source: number there -> numbers in psndproj.h
NUMBERS = {13: (12, 13), 15: (182,), 16: (14,), 51: (46, 49), 74: (62,), 68: (56,), 96: (78,)}
for _first, _last, _new in ((1, 12, 0), (17, 47, 15), (61, 66, 50), (69, 73, 57), (76, 79, 63), (81, 83, 67), (87, 91, 70),
                            (92, 94, 75), (98, 101, 79), (104, 124, 83)):
    NUMBERS.update({n: (n - _first + _new,) for n in range(_first, _last + 1)})


def split_bank(d: bytes) -> list[tuple[bytes, bytes]]:
    """Common.FfL: number, pitch, name, WAV and so on, until 255 255"""
    out, p = [], 0
    while d[p:p + 2] != b"\xff\xff":
        end = d.find(b"\0", p + 2)
        if end < 0 or d[end + 1:end + 5] != b"RIFF":
            raise DataError("the file with the common sounds is damaged")
        size = struct.unpack_from("<I", d, end + 5)[0] + 8
        for number in NUMBERS.get(d[p], ()):
            out.append((bytes((number,)) + d[p + 1:end + 1], d[end + 1:end + 1 + size]))
        p = end + 1 + size
    return out


# ---- the texts: the demos have them in another order than the released source (langenum.h)
# (how many, number of the first in the source or 0 for texts nobody asks for)
TEXTS = {'alien': [(452, 1), (1, 457), (1, 461), (4, 0), (1, 508), (3, 510), (1, 0), (1, 514), (1, 0), (2, 519), (1, 523),
           (1, 525), (1, 529), (3, 531), (1, 542), (2, 544), (1, 547), (1, 549), (1, 559), (1, 561), (1, 563),
           (6, 565), (12, 697), (1, 0), (1, 504), (5, 730), (1, 736), (1, 738), (1, 740), (1, 742), (5, 744),
           (1, 751), (1, 753), (1, 755), (1, 757), (1, 759), (3, 761), (1, 765), (1, 767), (1, 769), (1, 771),
           (1, 773), (1, 775), (1, 777), (32, 780), (3, 972), (18, 0), (3, 1010), (2, 0), (1, 1013), (18, 0),
           (2, 1016), (2, 0), (2, 1018), (1, 0), (2, 1020), (1, 0), (3, 1022), (3, 0), (2, 1028), (1, 0),
           (10, 1030), (1, 0), (24, 1042), (22, 1072), (17, 1099), (1, 0), (16, 1121), (3, 1197), (4, 1139),
           (2, 1137), (16, 1143), (10, 1187), (5, 1203), (1, 0), (4, 1208), (3, 1214), (3, 0), (4, 1217), (4, 0),
           (3, 1221), (2, 0)],
 'marine': [(452, 1), (1, 457), (1, 461), (1, 0), (1, 508), (2, 519), (1, 523), (1, 525), (1, 529), (3, 531),
            (1, 542), (2, 544), (1, 547), (1, 549), (1, 559), (1, 561), (1, 563), (4, 565), (6, 703), (1, 0),
            (1, 504), (3, 730), (1, 734), (1, 736), (1, 738), (1, 740), (1, 742), (5, 744), (1, 751), (1, 753),
            (1, 755), (1, 773), (1, 775), (1, 777), (32, 780), (3, 972), (18, 0), (2, 1011), (2, 0), (1, 1013),
            (21, 0), (2, 1016), (2, 0), (2, 1018), (1, 0), (2, 1020), (1, 0), (3, 1022), (3, 0), (2, 1028), (1, 0),
            (10, 1030), (1, 0), (14, 1042), (3, 1058), (2, 1056), (5, 1061), (14, 1072), (3, 1088), (2, 1086),
            (3, 1091), (14, 1099), (3, 0), (3, 1113), (1, 0), (16, 1121), (3, 1197), (4, 1139), (2, 1137),
            (16, 1143), (5, 1203), (1, 0), (4, 1208), (3, 1214), (3, 0), (4, 1217), (4, 0), (3, 1221), (2, 0)],
 'predator': [(452, 1), (1, 457), (1, 461), (1, 0), (1, 508), (2, 519), (1, 523), (1, 525), (1, 529), (3, 531),
              (1, 542), (2, 544), (1, 547), (1, 549), (1, 559), (1, 561), (1, 563), (4, 565), (6, 703), (1, 0),
              (1, 504), (2, 730), (1, 734), (1, 736), (1, 738), (1, 740), (1, 742), (5, 744), (1, 751), (1, 753),
              (1, 773), (6, 780), (7, 791), (5, 802), (1, 0), (3, 972), (18, 0), (2, 1011), (2, 0), (1, 1013),
              (21, 0), (2, 1016), (2, 0), (2, 1018), (1, 0), (2, 1020), (1, 0), (3, 1022), (3, 0), (2, 1028), (1, 0),
              (10, 1030), (1, 0), (14, 1042), (1, 1061), (2, 1058), (2, 1056), (2, 1063), (1, 1062), (16, 1121),
              (3, 1197), (4, 1139), (2, 1137), (16, 1143), (5, 1203), (1, 0), (4, 1208), (3, 1214), (3, 0),
              (4, 1217), (4, 0), (3, 1221), (2, 0)]}


def texts(d: bytes, game: str) -> bytes:
    """number"text" in every line"""
    found = [part.decode("latin-1") for part in re.findall(rb'"([^"]*)"', unhuff(d))]
    numbers = [first + i if first else 0 for many, first in TEXTS[game] for i in range(many)]
    if len(found) != len(numbers):
        raise DataError("the file with the texts is not that of the demo")
    return "".join('%d"%s"\n' % x for x in zip(numbers, found) if x[0]).encode("latin-1") + b"@"


# ---- the models (RIF: a tree of blocks, 8 letters and the size with both)
FOLDERS = {"REBSHAPE", "SUBSHAPE", "SHPMORPH", "SHPFRAGS", "OBJCHIER", "OBANSEQS", "OBANSEQC", "REBENVDT", "SPECLOBJ", "GAMEMODE"}
EDITOR = {"SHPPCINF", "MATCHIMG", "BMPMD5ID", "OBJNOTES", "SHPZSPDT"}        # only for the tools of 1998
SHAPE_OF_OBJECT, NUMBER_OF_SHAPE = 56, 20                # where in OBJHEAD1, SHPHEAD1
SMALL = {"SHPHEAD1", "SHPEXTFL", "SHPCENTR"}                     # of a shape, needed before it is loaded


def _branches(d: bytes, a: int, b: int) -> list[tuple[str, bytes]]:
    out = []
    while a + 12 <= b:
        size = struct.unpack_from("<I", d, a + 8)[0]
        if size < 12 or a + size > b:
            raise DataError("a damaged model")
        out.append((d[a:a + 8].rstrip(b"\0").decode("latin-1"), d[a + 12:a + size]))
        a += size
    return out


def _block(name: str, data: bytes) -> bytes:
    data += b"\0" * (-len(data) & 3)
    return name.encode("latin-1").ljust(8, b"\0") + struct.pack("<I", len(data) + 12) + data


def _fewer(frames: list[bytes]) -> list[int]:
    """which frames are needed: the others lie between their neighbours, less than 0.6 degrees and 2 mm beside"""
    turn = np.array([struct.unpack_from("<4f", f, 0) for f in frames])
    move = np.array([struct.unpack_from("<3i", f, 16) for f in frames], float)
    at = np.array([struct.unpack_from("<i", f, 28)[0] for f in frames], float)
    marked = [struct.unpack_from("<i", f, 32)[0] != 0 for f in frames]
    keep, i = [0], 0
    while i < len(frames) - 1:
        j = i + 1
        while j + 1 < len(frames) and not marked[j]:
            m, end = slice(i + 1, j + 1), turn[j + 1] if turn[i] @ turn[j + 1] >= 0 else -turn[j + 1]
            w = ((at[m] - at[i]) / max(at[j + 1] - at[i], 1))[:, None]
            q = turn[i] * (1 - w) + end * w
            q /= np.maximum(np.linalg.norm(q, axis=1), 1e-9)[:, None]
            if abs((q * turn[m]).sum(1)).min() < 1 - 0.0052 ** 2 / 2 or abs(move[i] * (1 - w) + move[j + 1] * w - move[m]).max() > 2:
                break
            j += 1
        keep.append(j)
        i = j
    return keep


def _sequences(d: bytes, times: dict) -> bytes:
    """OBANSEQS, a block for every frame, as OBANALLS of the later program"""
    out, many = b"", 0
    for name, seq in _branches(d, 0, len(d)):
        if name != "OBANSEQC":
            continue
        frames, head = {}, None
        for kind, data in _branches(seq, 0, len(seq)):
            if kind == "OBASEQHD":
                head = struct.unpack_from("<3i", data, 0)
            elif kind == "OBASEQFR":
                at, ref, flags = struct.unpack_from("<3i", data, 28)
                frames[ref] = data[:28] + struct.pack("<2i", at, flags)
        if head is None or sorted(frames) != list(range(len(frames))):
            raise DataError("a damaged animation")
        frames = [frames[i] for i in range(len(frames))]
        frames = [frames[i] for i in _fewer(frames)]
        out += struct.pack("<I3i", len(frames), head[1], head[2], times.get(head[1:], 0)) + b"".join(frames)
        many += 1
    return struct.pack("<I", many) + out


def _times(d: bytes) -> dict:
    """the length of the sequences is only written in the uppermost part of a figure"""
    out = {}
    for name, seq in _branches(d, 0, len(d)):
        head = time = None
        for kind, data in _branches(seq, 0, len(seq)) if name == "OBANSEQC" else []:
            if kind == "OBASEQHD":
                head = struct.unpack_from("<3i", data, 0)
            elif kind == "OBASEQTM":
                time = struct.unpack_from("<i", data, 0)[0]
        if head and time:
            out.setdefault(head[1:], time)
    return out


def model(d: bytes) -> bytes:
    """the tree without what is large; that is behind it, and in the tree BULKDATA says where"""
    d = unhuff(d)
    if d[:8] != b"REBINFF2":
        raise DataError("not a model")
    bulk = bytearray()
    places: list[int] = []

    def away(data: bytes) -> bytes:
        places.append(len(bulk))
        bulk.extend(data)
        bulk.extend(b"\0" * (-len(bulk) & 31))
        return _block("BULKDATA", b"BULK" + struct.pack("<I", len(data)))       # the first word is replaced below

    def inside(name: str, data: bytes) -> bytes:
        if name not in FOLDERS:
            return _block(name, data)
        return _block(name, b"".join(inside(n, x) for n, x in _branches(data, 0, len(data)) if n not in EDITOR))

    def figure(data: bytes, times: dict | None) -> bytes:
        parts = _branches(data, 0, len(data))
        if times is None:       # above the uppermost part
            return b"".join(_block(n, figure(x, dict(next((_times(y) for m, y in _branches(x, 0, len(x)) if m == "OBANSEQS"), {}))))
                            if n == "OBJCHIER" else _block(n, x) for n, x in parts)
        out = b""
        for n, x in parts:
            if n == "OBANSEQS":
                n, x = "OBANALLS", away(_sequences(x, times))
            elif n == "OBJCHIER":
                x = figure(x, times)
            out += _block(n, x)
        return out

    parts = _branches(d, 12, len(d))
    # the shapes of a figure are read in the order of its objects
    order = {}
    for name, data in parts:
        if name == "RBOBJECT":
            for n, x in _branches(data, 0, len(data)):
                if n == "OBJHEAD1":
                    order.setdefault(struct.unpack_from("<i", x, SHAPE_OF_OBJECT)[0], len(order))
    if any(name == "OBJCHIER" for name, _ in parts):
        def rank(part):
            if part[0] != "REBSHAPE":
                return 0
            head = next(x for n, x in _branches(part[1], 0, len(part[1])) if n == "SHPHEAD1")
            return 1 + order.get(struct.unpack_from("<i", head, NUMBER_OF_SHAPE)[0], len(order))
        parts.sort(key=rank)
    tree = b""
    for name, data in parts:
        if name == "REBSHAPE":
            inner = [(n, x) for n, x in _branches(data, 0, len(data)) if n not in EDITOR]
            tree += _block(name, b"".join(inside(n, x) for n, x in inner if n in SMALL) +
                           away(b"".join(inside(n, x) for n, x in inner if n not in SMALL)))
        elif name == "OBJCHIER":
            tree += _block(name, figure(data, None))
        elif name not in EDITOR:
            tree += inside(name, data)
    start = len(tree) + 12 + 31 & ~31
    pieces, at = tree.split(b"BULKDATA\x14\0\0\0BULK"), 0
    if len(pieces) != len(places) + 1:
        raise DataError("a damaged model")
    tree = pieces[0] + b"".join(b"BULKDATA\x14\0\0\0" + struct.pack("<I", start + p) + x for p, x in zip(places, pieces[1:]))
    return (b"REBINFF2" + struct.pack("<I", len(tree) + 12) + tree).ljust(start, b"\0") + bytes(bulk)


# ---- what the older demos do not have, but the menus of the later program ask for
def _letters(tall: np.ndarray) -> np.ndarray:
    """a small font in the cells of aa_font from the large capitals of IntroFont (30x21 each)"""
    out = np.zeros((256, 256, 4), np.uint8)
    out[..., 3] = 255
    grey = tall[..., :3].max(2).astype(np.float32)
    high, scale = 21, 0.5
    for c in range(33, 32 + len(grey) // high):
        cell = grey[1 + (c - 32) * high:1 + (c - 32) * high + high - 1]
        n = 10
        small = np.zeros((n, 15), np.float32)
        for y in range(n):
            for x in range(15):
                y0, x0 = y / scale, x / scale
                part = cell[int(y0):max(int(y0) + 1, int(np.ceil(y0 + 1 / scale))), int(x0):int(np.ceil(x0 + 1 / scale))]
                small[y, x] = part.mean() if part.size else 0
        small = (small * 1.4).clip(0, 255)
        for code in (c, c + 32) if 65 <= c <= 90 else (c,):
            y, x = 1 + (code - 32 >> 4) * 16, 1 + (code - 32 & 15) * 16
            out[y + 1:y + 1 + n, x:x + 15, :3] = small[..., None]
    return out


def _glow(w: int, h: int, side: int) -> np.ndarray:
    y, x = np.mgrid[0:h, 0:w]
    dy = abs((y + 0.5) / h * 2 - 1)
    dx = (1 - (x + 0.5) / w if side < 0 else (x + 0.5) / w) if side else 0 * dy
    light = np.clip(1 - np.hypot(dx, dy), 0, 1) ** 1.5
    out = np.full((h, w, 4), 255, np.uint8)
    out[..., :3] = (light[..., None] * np.array([40, 110, 60])).astype(np.uint8)
    return out


def _add_missing(folders: dict[str, dict[str, bytes]]):
    everything = {k.lower(): v for files in folders.values() for k, v in files.items() if k.lower().endswith(".rim")}
    menus = next((f for f in folders.values() if any(k.lower() == "graphics\\menus\\introfont.rim" for k in f)), None)
    common = next((f for f in folders.values() if any(k.lower() == "graphics\\common\\cloudy.rim" for k in f)), None)
    if menus is None or common is None:
        raise DataError("the pictures of the menu are not there")
    if "graphics\\common\\aa_font.rim" not in everything:
        # the Marine and the Predator demo; their font has ^ in the place of the apostrophe: a comma at the top instead
        tall = read_rim(everything["graphics\\menus\\introfont.rim"]).copy()
        if len(tall) > 13 * 21:
            comma = tall[1 + 12 * 21:12 * 21 + 21].copy()
            rows = np.flatnonzero(comma[..., :3].max((1, 2)))
            tall[1 + 7 * 21:7 * 21 + 21] = np.roll(comma, -int(rows[0]) if len(rows) else 0, 0)
            menus[next(k for k in menus if k.lower() == "graphics\\menus\\introfont.rim")] = tall
        common["graphics\\Common\\aa_font.RIM"] = _letters(tall)
    if "graphics\\menus\\fractal.rim" not in everything:
        menus["graphics\\Menus\\fractal.RIM"] = everything["graphics\\common\\cloudy.rim"]
    for name, side, w in (("left", -1, 18), ("middle", 0, 640), ("right", 1, 18)):
        if f"graphics\\menus\\glowy_{name}.rim" not in everything:
            menus[f"graphics\\Menus\\glowy_{name}.RIM"] = _glow(w, 37, side)


# ---- all of it
def _convert(job):
    name, data = job
    low = name.lower()
    if low.endswith(".wav"):
        return name, sound(data)
    px = data if isinstance(data, np.ndarray) else read_rim(data)
    if "\\menus\\" in low or "splash\\" in low:
        if "loading" not in low:
            return name, picture(px)
        return name, texture(px, False)
    plain = any(p in low for p in PLAIN)
    return name, texture(px, not plain, not plain)


TEXT = {"marine": "menglish.txt", "alien": "aenglish.txt", "predator": "english.txt"}
UNUSED = tuple(f"splash0{i}.rim" for i in range(1, 6))      # advertising for the full game


def which(names) -> str:
    low = {n.lower().replace("\\", "/") for n in names}
    if low & {"avp_rifs/temple.rif", "avp_rifs/derelict.rif"}:
        raise DataError("This is the full version of Aliens versus Predator. Only the free demos work.")
    if "avp_rifs/invasion.rif" in low:
        return "marine"
    if "avp_rifs/invasion_a.rif" in low:
        return "alien"
    if "avp_rifs/invasion_p.rif" in low:
        return "predator"
    raise DataError("This is not the Marine, the Alien or the Predator demo of Aliens versus Predator.")


def convert(names: list[str], read, progress=lambda part, text: None, pool=None) -> dict[str, bytes]:
    """names: files of the demo with /, read( name ): bytes. Returns the files for the disc."""
    game = which(names)
    out, archives, banks = {}, {}, {}
    for name in sorted(names):
        low = name.lower()
        folder = low.split("/")[0] if "/" in low else ""
        if low.endswith(".ffl"):
            data = read(name)
            if data[:4] == b"RFFL":
                archives[low] = {k: v for k, v in read_ffl(data).items() if not k.lower().endswith(UNUSED)}
            else:
                banks[low] = split_bank(data)
        elif folder in ("avp_rifs", "avp_huds", "alienavp_huds") and low.endswith(".rif") or \
                folder in ("fastfile", "alienfastfile") and not low.endswith(".ffl"):
            out[low] = model(read(name)) if low.endswith(".rif") else read(name)
        elif low == TEXT[game]:
            out[low] = texts(read(name), game)
    _add_missing(archives)
    jobs = [((archive, name), data) for archive, files in archives.items() for name, data in files.items()]
    jobs += [((archive, head), data) for archive, parts in banks.items() for head, data in parts]
    plain = [(key[1] if isinstance(key[1], str) else ".wav", data) for key, data in jobs]
    done = {}
    results = pool.imap(_convert, plain, 4) if pool else map(_convert, plain)
    for i, (key, (name, data)) in enumerate(zip((j[0] for j in jobs), results)):
        done[key] = data
        progress((i + 1) / (len(jobs) + 1), name.split("\\")[-1])
    for archive, files in archives.items():
        out[archive] = write_ffl({name: done[archive, name] for name in files})
    for archive, parts in banks.items():
        out[archive] = b"".join(head + done[archive, head] for head, _ in parts) + b"\xff\xff"
    progress(1.0, "")
    return out


def main() -> int:
    import multiprocessing
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    source, target = sys.argv[1:]
    names = [os.path.relpath(os.path.join(d, f), source).replace(os.sep, "/") for d, _, fs in os.walk(source) for f in fs]
    with multiprocessing.Pool() as pool:
        files = convert(names, lambda n: open(os.path.join(source, n), "rb").read(), pool=pool)
    for name, data in files.items():
        path = os.path.join(target, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        print("%9d %s" % (len(data), name))
    print("%9d all" % sum(map(len, files.values())))
    return 0


if __name__ == "__main__":
    sys.exit(main())
