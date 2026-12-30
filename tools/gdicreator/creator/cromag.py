"""Cro-Mag Rally by Pangea Software for the Dreamcast.

(c) 2026 Pascal Papara. Licensed under the GPL v3. The game and its data are
not part of this: they come from their author's repository, version 3.0.2,
under CC BY-NC-SA 4.0 (https://creativecommons.org/licenses/by-nc-sa/4.0/).
The converted data on the disc stays under that licence.

Everything ends up in one file, CMR.PAK (little endian):
    'CMRP', count, then for each file: 48 bytes name, offset, size
    the files, each from a sector of its own
Most are as in the game. Pictures and textures are what the PowerVR reads
behind a header of 32 bytes (_blob), the models hold such textures,
triangles in the order of strips and simpler versions for the distance
(_simpler), the sounds are ADPCM (_effect, _song).
"""

from __future__ import annotations

import hashlib
import http.client
import io
import multiprocessing
import os
import re
import shutil
import struct
import subprocess
import tarfile
import tempfile
import urllib.error
import urllib.request
import zlib
from concurrent.futures import FIRST_COMPLETED, ProcessPoolExecutor, wait

import numpy as np
from PIL import Image, ImageFilter

from . import demo, image, simpler
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

NAME = "Cro-Mag Rally"
FOLDER = os.path.join(RESOURCES, "cromag")
COMMIT = "370fc175466d6ced3612afb7b171c958cb6b76e1"
SOURCE = "https://codeload.github.com/jorio/CroMagRally/tar.gz/" + COMMIT
SECTOR = 2048
RGB565, ARGB1555, ARGB4444 = "RGB565", "ARGB1555", "ARGB4444"
GL_RGB5_A1 = 0x8057


# ------------------------------------------------------------------ textures

def _pvrtex(img: Image.Image, fmt: str, mipmaps: bool, vq: bool) -> tuple[int, bytes]:
    """format for the chip and the texture"""
    with tempfile.TemporaryDirectory(prefix="cmr-") as tmp:
        img.convert("RGB" if fmt == RGB565 else "RGBA").save(os.path.join(tmp, "a.png"), compress_level=1)
        options = ["-f", fmt] + (["-m"] if mipmaps else []) + (["-c"] if vq else [])
        if fmt != ARGB1555:
            options += ["-d", "0.4"]
        wasm, out = os.environ.get("PVRTEX_WASM"), os.path.join(tmp, "a.dt")
        if wasm:
            from d3dc import wasmtool
            code, log = wasmtool.run(wasm, ["pvrtex", "-i", "/t/a.png", "-o", "/t/a.dt"] + options, {"/t": tmp})
        else:
            from d3dc.pvr import find_pvrtex
            r = subprocess.run([find_pvrtex(), "-i", os.path.join(tmp, "a.png"), "-o", out] + options,
                               capture_output=True, text=True)
            code, log = r.returncode, r.stderr or r.stdout
        if code or not os.path.exists(out):
            raise RuntimeError("pvrtex: " + log.strip()[-300:])
        with open(out, "rb") as f:
            data = f.read()
    size, _, extra = struct.unpack_from("<IBB", data, 4)
    kind = struct.unpack_from("<I", data, 16)[0]
    return kind & 0xfc000000, data[32 * (1 + extra):size]


def _kind(a: np.ndarray) -> int:
    """0 opaque, 1 with holes, 2 translucent"""
    if a.min() >= 250:
        return 0
    return 2 if np.count_nonzero((a > 24) & (a < 231)) > a.size * .04 else 1


def _pow2(v: int, limit: int) -> int:
    p = 8
    while p < v and p < limit:
        p *= 2
    return p


GAMMA = np.round(255 * (np.arange(256) / 255) ** (1 / 1.5)).astype(np.uint8)


def _blob(img: Image.Image, gamma=True, mipmaps=False, vq=True, limit=1024, size=None, logical=None, pad=False,
          soft=None) -> bytes:
    """size: of the texture; logical: what the game takes for its size; pad: fill up instead of scaling"""
    img = img.convert("RGBA")
    kind = _kind(np.array(img)[:, :, 3])
    w, h = logical or img.size
    tw, th = size or (_pow2(img.width, limit), _pow2(img.height, limit))
    if mipmaps:
        tw = th = max(tw, th)
    if pad:
        full = Image.new("RGBA", (tw, th))
        full.paste(img, (0, 0))
        img = full
    elif img.size != (tw, th):
        img = img.resize((tw, th), Image.LANCZOS)
    px = np.array(img)
    if gamma:
        px[:, :, :3] = GAMMA[px[:, :, :3]]
    if soft is not None and kind:
        kind = 2 if soft else 1
    if kind == 1:
        px[:, :, 3] = np.where(px[:, :, 3] >= 128, 255, 0)
    if max(tw, th) <= 32:
        vq = False
    fmt, data = _pvrtex(Image.fromarray(px, "RGBA"), (RGB565, ARGB1555, ARGB4444)[kind], mipmaps, vq)
    return struct.pack("<4s4HIIBB10x", b"CMTX", w, h, tw, th, fmt, len(data), kind, not pad) + data


# -------------------------------------------------------------------- models

def _strips(tris: np.ndarray) -> np.ndarray:
    """the same triangles, in an order and with corners turned so that many continue the one before"""
    tris = [tuple(int(v) for v in t) for t in tris]
    edges: dict[tuple[int, int], list[int]] = {}
    for i, (a, b, c) in enumerate(tris):
        for e in ((a, b), (b, c), (c, a)):
            edges.setdefault(e, []).append(i)
    used, out = [False] * len(tris), []

    def run(i, turn):
        t = tris[i]
        strip, mine = [t[turn], t[(turn + 1) % 3], t[(turn + 2) % 3]], [i]
        while True:
            a, b = strip[-2], strip[-1]
            want = (b, a) if len(mine) & 1 else (a, b)      # the winding changes with every triangle
            for j in edges.get(want, ()):
                if not used[j] and j not in mine:
                    t = tris[j]
                    strip.append(t[(t.index(want[1]) + 1) % 3])
                    mine.append(j)
                    break
            else:
                return strip, mine
    # begin where few neighbours are left: this avoids lonely triangles
    order = sorted(range(len(tris)), key=lambda i: sum(len(edges.get((b, a), ())) for a, b in
                                                       zip(tris[i], tris[i][1:] + tris[i][:1])))
    for i in order:
        if used[i]:
            continue
        if len(set(tris[i])) < 3:
            used[i] = True
            out.append(tris[i])
            continue
        strip, mine = max((run(i, k) for k in range(3)), key=lambda r: len(r[1]))
        for n, j in enumerate(mine):
            used[j] = True
            a, b, c = strip[n:n + 3]
            out.append((b, a, c) if n & 1 else (a, b, c))
    return np.array(out, ">u2").reshape(-1, 3)


def _simpler(head: bytes, arrays: dict[int, np.ndarray], skeleton: bool) -> bytes:
    """One mesh with its simpler versions for the distance. Their points are the first ones of the mesh, so each needs
    only its triangles. That is tag 12, unknown to the game's own files: count of versions, the reach from the middle,
    how many numbers follow, for each version its error, points and triangles; for skeletons where each point of the
    file went (their bones count on the order there); the triangles of all versions."""
    points, tris = arrays[6], arrays[10]
    out, extra = [struct.pack(">I", 5) + head], b""
    found = []
    if len(tris) >= 20 and 8 in arrays and np.isfinite(points).all() and np.isfinite(arrays[8]).all():
        found = [v for v in simpler.levels([tuple(map(float, p)) for p in points], [tuple(map(float, p)) for p in arrays[8]],
                                           tris.tolist()) if len(v[2]) >= 4]
    if found:
        order = dict.fromkeys(i for _, keep, _ in reversed(found) for i in keep)
        order.update(dict.fromkeys(i for i in tris.ravel().tolist()))
        order.update(dict.fromkeys(range(len(points))))
        order = np.array(list(order))
        went = np.empty(len(order), int)
        went[order] = np.arange(len(order))
        reach = float(np.sqrt((points.astype(float) ** 2).sum(1).max()))
        lists = [_strips(went[np.array(keep)[np.array(t)]]) for _, keep, t in found]
        extra = struct.pack(">IIfI", 12, len(found), reach, len(points) if skeleton else 0)
        extra += b"".join(struct.pack(">fII", e, len(keep), len(t)) for e, keep, t in found)
        extra += went.astype(">u2").tobytes() * skeleton + b"".join(t.tobytes() for t in lists)
        arrays = {k: a if k == 10 else a[order] for k, a in arrays.items()}
        tris = went[tris]
    for k, a in arrays.items():
        out.append(struct.pack(">I", k) + (_strips(tris) if k == 10 else a).tobytes())
    return b"".join(out) + extra


def _model(data: bytes, limit=256, skeleton=False) -> bytes:
    out, pos, head, arrays = [data[:20]], 20, b"", {}
    while True:
        tag, = struct.unpack_from(">I", data, pos)
        pos += 4
        if head and not 6 <= tag <= 10:                     # the mesh is complete
            out.append(_simpler(head, arrays, skeleton) if {6, 10} <= arrays.keys() else
                       struct.pack(">I", 5) + head + b"".join(struct.pack(">I", k) + a.tobytes() for k, a in arrays.items()))
            head, arrays = b"", {}
        if tag == 5:
            head = data[pos:pos + 52]
            points, triangles = struct.unpack_from(">2I", data, pos + 28)
            pos += 52
            continue
        if 6 <= tag <= 10 and head:
            kind, wide = {6: (">f4", 3), 7: (">f4", 3), 8: (">f4", 2), 9: (">u4", 1), 10: (">u4", 3)}[tag]
            count = triangles if tag == 10 else points
            arrays[tag] = a = np.frombuffer(data, kind, count * wide, pos).reshape(-1, wide)
            if tag == 10 and count and a.max() >= min(points, 65536):
                raise ValueError("bg3d")
            pos += a.nbytes
            continue
        out.append(struct.pack(">I", tag))
        if tag == 2:
            w, h, src, dst, size = struct.unpack_from(">5I", data, pos)
            raw = data[pos + 36:pos + 36 + size]
            mode = {0x1907: "RGB", 0x1908: "RGBA"}.get(src)
            if not mode or len(raw) != w * h * len(mode):
                raise ValueError("bg3d")
            img = Image.frombytes(mode, (w, h), raw)
            blob = _blob(img, mipmaps=True, limit=limit, soft=False if dst == GL_RGB5_A1 else None)
            out.append(struct.pack(">5I", w, h, src, dst, len(blob)) + data[pos + 20:pos + 36] + blob)
            pos += 36 + size
            continue
        if tag == 11:
            return b"".join(out)
        n = {0: 4, 1: 16, 3: 0, 4: 0}.get(tag)
        if n is None or pos + n > len(data):
            raise ValueError("bg3d")
        out.append(data[pos:pos + n])
        pos += n


# -------------------------------------------------------------------- ground

def _lzss(src: bytes, size: int) -> bytes:
    ring, r, out, i, n = bytearray(b" " * 4096), 4096 - 18, bytearray(), 0, len(src)
    while i < n:
        flags = src[i]
        i += 1
        for _ in range(8):
            if i >= n:
                break
            if flags & 1:
                c = src[i]
                i += 1
                out.append(c)
                ring[r] = c
                r = r + 1 & 4095
            else:
                if i + 1 >= n:
                    i = n
                    break
                at, count = src[i] | (src[i + 1] & 0xf0) << 4, (src[i + 1] & 15) + 3
                i += 2
                for k in range(count):
                    c = ring[at + k & 4095]
                    out.append(c)
                    ring[r] = c
                    r = r + 1 & 4095
            flags >>= 1
    if len(out) != size:
        raise ValueError("ter")
    return bytes(out)


def _resources(data: bytes) -> dict[tuple[bytes, int], bytes]:
    """the resource fork in an AppleDouble file"""
    entries = {}
    for i in range(struct.unpack_from(">H", data, 24)[0]):
        ident, at, size = struct.unpack_from(">3I", data, 26 + 12 * i)
        entries[ident] = data[at:at + size]
    fork = entries[2]
    base, table = struct.unpack_from(">2I", fork)
    types = table + struct.unpack_from(">H", fork, table + 24)[0]
    out = {}
    for i in range(struct.unpack_from(">h", fork, types)[0] + 1):
        kind, count, refs = struct.unpack_from(">4sHH", fork, types + 2 + 8 * i)
        for k in range(count + 1):
            ident, _, at = struct.unpack_from(">hHI", fork, types + refs + 12 * k)
            at = base + (at & 0xffffff)
            out[kind, ident] = fork[at + 4:at + 4 + struct.unpack_from(">I", fork, at)[0]]
    return out


def _ground(data: bytes, rsrc: bytes) -> list[Image.Image]:
    """The textures of the parts of the ground. They are drawn from the middle of the first to the
    middle of the last texel, so both sides of a border get the same colours there."""
    res = _resources(rsrc)
    head = struct.unpack_from(">4b5i3f5i", res[b"Hedr", 1000])
    wide, deep, unique = head[5] // 8, head[6] // 8, head[14]
    grid = [struct.unpack_from(">H", res[b"STgd", 1000], 4 * i + 2)[0] for i in range(wide * deep)]
    parts, pos = [], 0
    for _ in range(unique):
        n, = struct.unpack_from(">I", data, pos)
        c = np.frombuffer(_lzss(data[pos + 4:pos + 4 + n], 32768), ">u2").reshape(128, 128).astype(np.int32)
        pos += 4 + n
        parts.append(np.stack([(c >> s & 31) * 255 / 31 for s in (10, 5, 0)], -1).astype(np.float32))
    place = {}
    for i, u in enumerate(grid):
        place.setdefault(u, divmod(i, wide))
    out = []
    at = np.arange(128) * 128 / 127             # in texels from the border, the first texel's middle is at .5
    i0 = np.floor(at + .5).astype(int)          # index into the 130 texels with a neighbour on both sides
    f = (at + .5 - i0).astype(np.float32)
    i1 = np.minimum(i0 + 1, 129)
    for u, mine in enumerate(parts):
        full = np.pad(mine, ((1, 1), (1, 1), (0, 0)), mode="edge")
        if u in place and u:
            row, col = place[u]

            def near(r, c):
                n = grid[r * wide + c] if 0 <= r < deep and 0 <= c < wide else 0
                return parts[n] if 0 < n < unique else None
            for dr in (-1, 0, 1):
                for dc in (-1, 0, 1):
                    other = near(row + dr, col + dc) if dr or dc else None
                    if other is not None:
                        ys, yo = {-1: (slice(0, 1), slice(127, 128)), 0: (slice(1, 129), slice(0, 128)),
                                  1: (slice(129, 130), slice(0, 1))}[dr]
                        xs, xo = {-1: (slice(0, 1), slice(127, 128)), 0: (slice(1, 129), slice(0, 128)),
                                  1: (slice(129, 130), slice(0, 1))}[dc]
                        full[ys, xs] = other[yo, xo]
        full = full[i0] * (1 - f)[:, None, None] + full[i1] * f[:, None, None]
        full = full[:, i0] * (1 - f)[None, :, None] + full[:, i1] * f[None, :, None]
        out.append(Image.fromarray(np.clip(full + .5, 0, 255).astype(np.uint8), "RGB"))
    return out


# -------------------------------------------------------------------- sounds

IMA_STEP = np.array([7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80,
                     88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544,
                     598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749,
                     3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635,
                     13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767])
IMA_NEXT = np.array([-1, -1, -1, -1, 2, 4, 6, 8] * 2)


def _ima4(data: bytes, channels: int) -> np.ndarray:
    """packets of 34 bytes with 64 samples, one channel after the other -> [channel, sample]"""
    p = np.frombuffer(data, np.uint8, len(data) // (34 * channels) * 34 * channels).reshape(-1, 34)
    head = p[:, 0].astype(np.int32) << 8 | p[:, 1]
    index = np.minimum(head & 127, 88)
    start = (head & 0xff80).astype(np.uint16).astype(np.int16).astype(np.int32)
    now, out = start.copy(), np.empty((len(p), 64), np.int32)
    for i in range(64):
        n = p[:, 2 + i // 2] >> 4 * (i & 1) & 15
        step = IMA_STEP[index]
        d = (step >> 3) + (step >> 2) * (n & 1) + (step >> 1) * (n >> 1 & 1) + step * (n >> 2 & 1)
        now = np.clip(np.where(n & 8, now - d, now + d), -32768, 32767)
        index = np.clip(index + IMA_NEXT[n], 0, 88)
        out[:, i] = now
    # the header has only the upper 9 bits of the value: go on from the packet before if that is what it means
    begin, end = start.tolist(), out[:, 63].tolist()
    shift = [0] * len(begin)
    for i in range(channels, len(begin)):
        d = end[i - channels] + shift[i - channels] - begin[i]
        if -128 < d < 128:
            shift[i] = d
    out = np.clip(out + np.array(shift)[:, None], -32768, 32767).astype(np.int16)
    return np.stack([out[c::channels].ravel() for c in range(channels)])


def _aiff(data: bytes) -> tuple[np.ndarray, int, int, int]:
    """[channel, sample], rate, first and last sample of the loop (0, 0: none)"""
    if data[:4] != b"FORM" or data[8:12] not in (b"AIFF", b"AIFC"):
        raise ValueError("aiff")
    chunks, pos = {}, 12
    while pos + 8 <= len(data):
        name, n = struct.unpack_from(">4sI", data, pos)
        chunks[name] = data[pos + 8:pos + 8 + n]
        pos += 8 + n + (n & 1)
    comm, sound = chunks[b"COMM"], chunks[b"SSND"][8:]
    channels, _, bits, exponent, mantissa = struct.unpack_from(">hIhHQ", comm)
    rate = round(mantissa * 2.0 ** (exponent - 16383 - 63))
    kind = comm[18:22] or b"NONE"
    if kind == b"ima4":
        pcm = _ima4(sound, channels)
    elif bits == 16 and kind in (b"twos", b"NONE"):
        pcm = np.frombuffer(sound, ">i2", len(sound) // 2 // channels * channels).reshape(-1, channels).T
    elif bits == 8:
        v = np.frombuffer(sound, np.uint8, len(sound) // channels * channels).reshape(-1, channels).T.astype(np.int16)
        pcm = (v - 128 if kind == b"raw " else v.astype(np.int8).astype(np.int16)) * 256
    else:
        raise ValueError("aiff")
    first = last = 0
    if len(chunks.get(b"INST", b"")) >= 14:
        mode, a, b = struct.unpack_from(">3h", chunks[b"INST"], 8)
        marks, m, pos = {}, chunks.get(b"MARK", b"\0\0"), 2
        for _ in range(struct.unpack_from(">H", m)[0]):
            ident, at, n = struct.unpack_from(">HIB", m, pos)
            marks[ident] = at
            pos += 6 + (n + 2) // 2 * 2
        if mode and a in marks and b in marks:
            first, last = marks[a], min(marks[b], pcm.shape[1])
    return pcm.astype("<i2"), rate, first, last


def _wave(pcm: np.ndarray, rate: int) -> bytes:
    raw = pcm.tobytes()
    return struct.pack("<4sI8sIHHIIHH4sI", b"RIFF", 36 + len(raw), b"WAVEfmt ", 16, 1, 1, rate, rate * 2, 2, 16,
                       b"data", len(raw)) + raw


def _effect(data: bytes) -> bytes:
    from d3dc.sounds import encode
    pcm, rate, first, last = _aiff(data)
    if last:
        pcm = pcm[:, :last]
    mono, declared = pcm.mean(0), rate
    limit = 65000                       # a channel of the sound chip plays 65534 samples
    if len(mono) > 2 * limit:           # only one is that long
        n = -(-len(mono) // limit)
        mono = np.interp(np.arange(limit) * len(mono) / limit, np.arange(len(mono)), np.convolve(mono, np.ones(n) / n, "same"))
        declared = rate * limit // pcm.shape[1]
    out, samples, _, adpcm = encode([_wave(mono.astype("<i2"), declared)], jobs=1)[0]
    if not out or samples > 65532:
        raise ValueError("aiff")
    return struct.pack("<4s5I12x", b"CMSN", out, samples, first * out // rate, last * out // rate, 0)[:32] + adpcm


def _song(data: bytes) -> bytes:
    from d3dc.sounds import encode
    pcm, rate, _, _ = _aiff(data)
    # a rate that the encoder leaves as it is; the disc and the sound chip can do the full one
    left, right = (np.frombuffer(encode([_wave(c, 22050)], jobs=1)[0][3], np.uint8) for c in (pcm[0], pcm[-1]))
    out = np.empty(len(left) * 2, np.uint8)         # both channels in every byte, the right one below
    out[0::2] = (right & 15) | (left & 15) << 4
    out[1::2] = right >> 4 | (left & 0xf0)
    out = out[:len(out) // SECTOR * SECTOR]
    return struct.pack("<4sII", b"CMMU", rate, len(out)).ljust(SECTOR, b"\0") + out.tobytes()


# ------------------------------------------------------------------ pictures

def _tracks(img: Image.Image, text: str) -> tuple[bytes, bytes]:
    """nine pictures of 512x384 below each other: three beside each other, two thirds the size"""
    lines = text.splitlines()
    full = Image.new("RGB", (1024, 1024))
    out = [lines[0]]
    for n, line in enumerate(v for v in lines[1:] if v.strip()):
        v = line.split("\t")
        x, y, w, h = map(int, v[1:5])
        col, row = n % 3, n // 3
        x0, x1, y0 = round(col * 1024 / 3), round((col + 1) * 1024 / 3), row * 256
        full.paste(img.crop((x, y, x + w, y + h)).resize((x1 - x0, 256), Image.LANCZOS), (x0, y0))
        out.append("\t".join([v[0], str(col * 512), str(row * 384)] + v[3:]))
    return _blob(full, logical=(1536, 1536)), ("\n".join(out) + "\n").encode()


def _back_button(img: Image.Image) -> Image.Image:
    """The main menu has the key that goes back painted on: ESC. The controller has B there."""
    soft = Image.new("L", (30, 18), 0)
    soft.paste(255, (2, 2, 28, 16))
    img.paste(img.crop((474, 441, 504, 459)), (504, 441), soft.filter(ImageFilter.BoxBlur(1)))
    for dx, dy, color in ((1, 1, (231, 205, 174)), (0, 0, (70, 48, 30))):
        for y, row in enumerate(("####.", "##.##", "##.##", "####.", "##.##", "##.##", "##.##", "####.")):
            for x, c in enumerate(row):
                if c == "#":
                    img.putpixel((516 + x + dx, 445 + y + dy), color)
    return img


def _picture(name: str, data: bytes) -> bytes:
    img = Image.open(io.BytesIO(data))
    img.load()
    low = name.lower()
    flip = img.transpose(Image.FLIP_TOP_BOTTOM)     # what the game turns over after loading
    if low.startswith("sprites/fences/"):
        return _blob(flip, mipmaps=True)
    if low.startswith("sprites/skins/"):
        return _blob(flip, mipmaps=True)
    if low.startswith("sprites/maps/"):
        return _blob(img, vq=False, soft=True)
    if low.startswith("sprites/"):
        return _blob(img, vq=low.endswith("scoreboard.png"), soft=True)
    if low.endswith("bonecollage.png"):
        return _blob(flip, mipmaps=True)
    if low.endswith("pillarbox.jpg"):
        return _blob(flip, size=(512, 512))
    if low.endswith("vignette.png"):
        return _blob(img, gamma=False, vq=False, size=(256, 256), soft=True)
    if low.endswith("credits.jpg"):
        return _blob(img, gamma=False, size=(1024, 1024))
    if low.endswith("mainmenubackground.jpg") and img.size == (640, 480):
        img = _back_button(img.convert("RGB"))
    # one picture of 640x480 fills the screen and is alone in the video memory
    return _blob(img, gamma=False, vq=False, size=(1024, 512), soft=True)


# ------------------------------------------------------------------- archive

def _write_pack(path: str, files: dict[str, bytes]):
    names = sorted(files, key=str.lower)
    pos = (8 + 56 * len(names) + SECTOR - 1) // SECTOR * SECTOR
    head = [struct.pack("<4sI", b"CMRP", len(names))]
    for name in names:
        head.append(struct.pack("<48sII", name.encode("ascii"), pos, len(files[name])))
        pos += (len(files[name]) + SECTOR - 1) // SECTOR * SECTOR
    with open(path, "wb") as f:
        f.write(b"".join(head))
        for name in names:
            f.write(b"\0" * (-f.tell() % SECTOR))
            f.write(files[name])
        f.write(b"\0" * (-f.tell() % SECTOR))


def _file(game: str, name: str) -> dict[str, bytes] | list[Image.Image]:
    """what becomes of one file; of the ground only the pictures of its parts"""
    def read(name):
        with open(os.path.join(game, *name.split("/")), "rb") as f:
            return f.read()
    try:
        low, data = name.lower(), read(name)
        if low.endswith((".aiff", ".aif")):
            return {name: _song(data) if name.count("/") == 1 else _effect(data)}
        if low.endswith(".bg3d"):
            return {name: _model(data, skeleton=low.startswith("skeletons/"))}
        if low.endswith(".ter"):
            return _ground(data, read(name + ".rsrc"))
        if low.startswith("sprites/trackselect"):
            if low.endswith(".txt"):
                return {}
            txt = name[:-3] + "txt"
            blob, text = _tracks(Image.open(io.BytesIO(data)).convert("RGB"), read(txt).decode("ascii"))
            return {name: blob, txt: text}
        if low.endswith((".png", ".jpg")):
            return {name: _picture(name, data)}
        if low == "system/strings.csv":                 # the button that goes back, in all languages
            data = re.sub("((?:PRESS|APPUIE SUR|PULSA|PREMI)) (?:ESC|ÉCHAP) ", r"\1 B ", data.decode("utf-8")).encode("utf-8")
        return {name: data}
    except (ValueError, KeyError, IndexError, struct.error, OSError) as e:
        raise DataError(tr("The game data is damaged: {}", f"{name}: {e}")) from e


def _parts(images: list[Image.Image]) -> list[bytes]:
    return [_blob(i, mipmaps=True) for i in images]


def convert(game: str, target: str, progress=lambda done, total: None, only=None):
    """game: the folder with the data; target: CMR.PAK. only( name ): for tests"""
    names = []
    for folder, _, inside in os.walk(game):
        for n in inside:
            name = os.path.relpath(os.path.join(folder, n), game).replace(os.sep, "/")
            if name.split("/")[0] in ("Audio", "Images", "Models", "Skeletons", "Sprites", "System", "Terrain") and \
                    not n.startswith(".") and n != "gamecontrollerdb.txt" and len(name) < 48:
                names.append(name)
    names = [n for n in names if not only or only(n)]
    # the long ones first, so that no process is left with one of them at the end
    names.sort(key=lambda n: (not n.endswith(".ter"), n.count("/") != 1 or not n.endswith(".aiff"), n))
    files: dict[str, bytes] = {}
    grounds: dict[str, list] = {}
    done, total = 0, len(names)
    # started anew, not forked: a copy of a process that has used wasmtime before can wait for ever
    with ProcessPoolExecutor(min(61, os.cpu_count() or 2), multiprocessing.get_context("spawn")) as pool:
        waiting = {pool.submit(_file, game, name): (name, -1) for name in names}
        try:
            while waiting:
                progress(done, total)
                ready, _ = wait(waiting, timeout=.5, return_when=FIRST_COMPLETED)
                for job in ready:
                    (name, part), result = waiting.pop(job), job.result()
                    done += 1
                    if part >= 0:
                        grounds[name][part] = result
                    elif isinstance(result, list):
                        pieces = [result[i:i + 24] for i in range(0, len(result), 24)]
                        grounds[name] = [None] * len(pieces)
                        total += len(pieces)
                        for i, piece in enumerate(pieces):
                            waiting[pool.submit(_parts, piece)] = name, i
                    else:
                        files.update(result)
        except BaseException:
            pool.shutdown(wait=True, cancel_futures=True)
            raise
    for name, pieces in grounds.items():
        files[name] = b"".join(struct.pack(">I", len(d)) + d for piece in pieces for d in piece)
    _write_pack(target, files)


# ---------------------------------------------------------------- for others

NEEDED = ("Audio/ThemeSong.aiff", "Models/global.bg3d", "Skeletons/Brog.bg3d", "Terrain/StoneAge_Desert.ter",
          "Terrain/StoneAge_Desert.ter.rsrc", "Sprites/wallfont.png", "System/strings.csv")
# over the names and contents of all files in Data
DIGEST = "d8e254a447623d5b22637ce50b10788d5e8781212112af34161d4ae5d0303361"
SIZE = 145_000_000          # about; GitHub packs it for every download
NOTE = (b"Cro-Mag Rally for Dreamcast\r\n\r\n(c) 2000 Pangea Software, Inc. Version 3.0.2: (c) 2025 Iliyas Jorio,\r\n"
        b"https://github.com/jorio/CroMagRally\r\nAdapted for the Dreamcast and converted by the Dreamcast Image Creator.\r\n"
        b"Game, data and this disc: CC BY-NC-SA 4.0, not for sale. See LICENSE.TXT and\r\n"
        b"https://creativecommons.org/licenses/by-nc-sa/4.0/\r\n")


def find(path: str) -> str | None:
    """the folder Data of the game at or below the given one"""
    for start in (path, os.path.join(path, "Data"), os.path.join(path, "CroMagRally", "Data"),
                  os.path.join(path, "Contents", "Resources")):
        if all(os.path.isfile(os.path.join(start, *n.split("/"))) for n in NEEDED):
            return start
    return None


def _digest(folder: str) -> str:
    h = hashlib.sha256()
    names = sorted(os.path.relpath(os.path.join(d, n), folder).replace(os.sep, "/")
                   for d, _, inside in os.walk(folder) for n in inside)
    for name in names:
        with open(os.path.join(folder, name), "rb") as f:
            h.update(name.encode() + b"\0" + hashlib.sha256(f.read()).digest())
    return h.hexdigest()


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with the data of the free game, downloaded when it isn't there yet. accept( licence ) asks the player."""
    target = os.path.join(folder, "CroMagRally")
    if find(target):
        return find(target)
    os.makedirs(folder, exist_ok=True)
    text = tr("Downloading {}", NAME)
    line(tr("Downloading the game from {}", "https://github.com/jorio/CroMagRally"))
    progress(0, text)
    work = tempfile.mkdtemp(prefix="cromag-", dir=folder)
    try:
        packed = os.path.join(work, "a.tar.gz")
        try:
            request = urllib.request.Request(SOURCE, headers={"User-Agent": "Doom3DC-Creator"})
            with urllib.request.urlopen(request, timeout=30, context=demo._context()) as answer, open(packed, "wb") as f:
                while block := answer.read(1 << 18):
                    if cancelled():
                        raise Cancelled()
                    f.write(block)
                    progress(min(.9 * f.tell() / SIZE, .9), text)
        except (urllib.error.URLError, http.client.HTTPException, TimeoutError, ConnectionError) as e:
            raise DataError(tr("The game could not be downloaded: {}", getattr(e, "reason", "") or e)) from None
        inside, licence = os.path.join(work, "game"), None
        progress(.9, tr("Unpacking the game"))
        try:
            with tarfile.open(packed) as tar:
                for member in tar:
                    parts = member.name.split("/")[1:]
                    if cancelled():
                        raise Cancelled()
                    if not member.isfile() or ".." in parts or not (parts[0] == "Data" or parts == ["LICENSE.md"]):
                        continue
                    path = os.path.join(inside, *parts)
                    os.makedirs(os.path.dirname(path), exist_ok=True)
                    with tar.extractfile(member) as source, open(path, "wb") as f:
                        shutil.copyfileobj(source, f)
        except (tarfile.TarError, EOFError, zlib.error) as e:
            raise DataError(tr("The game could not be downloaded: {}", e)) from None
        if not find(inside) or _digest(os.path.join(inside, "Data")) != DIGEST:
            raise DataError(tr("The game could not be downloaded: {}", tr("the checksum is wrong")))
        with open(os.path.join(inside, "LICENSE.md"), encoding="utf-8") as f:
            licence = f.read()
        if accept and not accept(licence):
            raise Cancelled()
        os.rename(inside, target)               # complete or not there at all
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return find(target)


def example() -> dict:
    """a game with one file of each kind, for tests"""
    comm = struct.pack(">hIhHQ", 1, 640, 16, 16383 + 15, 44100 << 48)
    packets = b"".join(struct.pack(">H", 20) + bytes((i * 7 + k) & 255 for k in range(32)) for i in range(10))

    def aiff(kind, sound, more=b""):
        c = comm + kind + b"\0\0"
        body = b"AIFC" + struct.pack(">4sI", b"COMM", len(c)) + c + more + struct.pack(">4sI", b"SSND", len(sound) + 8) + bytes(8) + sound
        return struct.pack(">4sI", b"FORM", len(body)) + body
    loop = struct.pack(">4sIHHI2sHI2s", b"MARK", 18, 2, 1, 0, b"\1a", 2, 640, b"\1b") + \
        struct.pack(">4sI8s6h", b"INST", 20, bytes(8), 1, 1, 2, 0, 0, 0)
    texture = bytes(range(192)) * 4 * 16
    points = [(0, 0, 0), (1, 0, 0), (0, 1, 0), (1, 1, 0)]
    model = b"BG3D".ljust(20, b"\0") + struct.pack(">3I4f", 0, 1, 1, 1, 1, 1, 1) + \
        struct.pack(">10I", 2, 64, 64, 0x1907, GL_RGB5_A1, len(texture), 0, 0, 0, 0) + texture + \
        struct.pack(">14I", 5, 0, 1, 0, 0, 0, 0, 0, 4, 2, 0, 0, 0, 0) + struct.pack(">I", 6) + \
        b"".join(struct.pack(">3f", *v) for v in points) + struct.pack(">I", 8) + bytes(32) + \
        struct.pack(">7I", 10, 0, 1, 2, 2, 1, 3) + struct.pack(">I", 11)
    # two parts of ground, the second one is used; every byte literal
    parts = [b"".join(b"\xff" + struct.pack(">H", c) * 4 for _ in range(4096)) for c in (0, 0x7c1f)]
    head = struct.pack(">4b5i3f5i", *[0] * 4, 0, 8, 8, 0, 0, 1, 0, 0, 0, 0, 2, 0, 0)
    blocks = [(b"Hedr", head), (b"STgd", struct.pack(">HH", 0, 1))]
    fork, refs, types, at = b"", b"", struct.pack(">h", 1), 0
    for i, (kind, content) in enumerate(blocks):
        types += struct.pack(">4sHH", kind, 0, 18 + 12 * i)
        refs += struct.pack(">hHII", 1000, 0xffff, at, 0)
        fork += struct.pack(">I", len(content)) + content
        at = len(fork)
    table = bytes(24) + struct.pack(">HH", 28, 0) + types + refs
    fork = struct.pack(">4I", 16, 16 + len(fork), len(fork), len(table)) + fork + table
    double = struct.pack(">II16sH3I", 0x51607, 0x20000, b"", 1, 2, 38, len(fork)) + fork
    return {"Audio/ThemeSong.aiff": aiff(b"ima4", packets * 8), "Audio/Main/Engine.aiff": aiff(b"twos", bytes(1280), loop),
            "Models/global.bg3d": model, "Skeletons/Brog.bg3d": model,
            "Terrain/StoneAge_Desert.ter": b"".join(struct.pack(">I", len(p)) + p for p in parts),
            "Terrain/StoneAge_Desert.ter.rsrc": double, "Sprites/wallfont.png": Image.new("RGBA", (64, 64), (9, 200, 3, 128)),
            "System/strings.csv": b"a,b\n"}


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: folder of the game, "" downloads it and asks accept( licence )"""
    start = 0.0
    if source:
        game = find(source)
        if not game:
            raise DataError(tr("This is not the folder of {}: {}", NAME, source))
        if os.path.abspath(target).startswith(os.path.abspath(game) + os.sep) or os.path.abspath(target) == os.path.abspath(game):
            raise DataError(tr("Please choose an output folder outside the game data."))
    else:
        start = .3
        game = fetch(target, accept, lambda part, text: progress(start * part, text), line, cancelled)
    os.makedirs(target, exist_ok=True)
    os.environ["PVRTEX_WASM"] = os.path.join(RESOURCES, "pvrtex.wasm")
    os.environ["ADPCM_WASM"] = os.path.join(RESOURCES, "adpcm.wasm")
    boot, ip_bin = _read("1ST_READ.BIN"), _read("IP.BIN")

    def step(a, b, text):
        def report(done, total=1, name=""):
            if cancelled():
                raise Cancelled()
            progress(min(a + (b - a) * done / max(total, 1), b), text)
        report(0, 1)
        return report
    work = tempfile.mkdtemp(prefix="cromag-", dir=target)
    try:
        pack = os.path.join(work, "CMR.PAK")
        convert(game, pack, step(start, .9, tr("Converting textures, models and sounds")))
        files = {"CMR.PAK": pack, "LICENSE.TXT": _read("LICENSE.TXT")}
        base = os.path.join(target, "CroMagRally")
        formats = [f for f in FORMATS if f in formats]
        made = []
        for n, fmt in enumerate(formats):
            part = .1 / len(formats)
            report = step(.9 + n * part, .9 + (n + 1) * part, tr("Writing {}", fmt.upper()))
            if fmt == "gdi":
                made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "CROMAG_DC", NOTE))
            elif fmt == "cdi":
                made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "CROMAG_DC"))
            else:
                made += image.write_cd_tracks(base, files, boot, ip_bin, report, "CROMAG_DC")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
