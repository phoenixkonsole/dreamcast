"""Textures of the Serious Engine (.tex) to PowerVR data.

The chunk FRMS (pixels) is replaced by DCTX: the size of one frame, then for
every frame a SamPacked (sam/sys/sam_render.h) and its data, twiddled 16-bit
pixels or VQ. The engine loads that straight into video memory."""
from __future__ import annotations

import os
import struct
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "d3dc"))
from d3dc import pvr  # noqa: E402

ALPHACHANNEL, TRANSPARENT, GRAY = 1 << 0, 1 << 7, 1 << 9
FORMATS = {"RGB565": 0, "ARGB1555": 1, "ARGB4444": 2}

# the numbers of the water effects in the engine
WATER = tuple(struct.pack("<I", i) for i in range(4))


@dataclass
class Tex:
    version: int = 4
    flags: int = 0
    width: int = 0          # in texels of the finest level times 2^first
    height: int = 0
    fine: int = 0
    first: int = 0
    frames: list = field(default_factory=list)   # RGBA arrays
    count: int = 0
    base: str = ""
    effect: bool = False
    water: bool = False
    rest: bytes = b""       # the chunks behind the pixels

    @property
    def size(self) -> tuple[int, int]:
        return self.width >> self.first, self.height >> self.first


def _levels(w: int, h: int) -> int:
    n = 0
    while w > 0 and h > 0:
        n += w * h
        w //= 2
        h //= 2
    return n


def read(data: bytes) -> Tex:
    if data[:4] != b"TVER":
        raise ValueError("not a texture")
    t = Tex(version=struct.unpack_from("<i", data, 4)[0])
    pos = 8
    while pos < len(data):
        chunk = data[pos:pos + 4]
        pos += 4
        if chunk == b"TDAT":
            if t.version == 4:
                t.flags, t.width, t.height, t.fine, t.first, t.count = struct.unpack_from("<I5i", data, pos)
                pos += 24
            else:
                t.flags, t.width, t.height, t.fine, _, t.first, _, t.count = struct.unpack_from("<I7i", data, pos)
                pos += 32
        elif chunk == b"FRMS":
            w, h = t.size
            for _ in range(t.count):
                img = np.full((h, w, 4), 255, np.uint8)
                if t.version == 4:
                    n = 4 if t.flags & ALPHACHANNEL else 3
                    img[:, :, :n] = np.frombuffer(data, np.uint8, w * h * n, pos).reshape(h, w, n)
                    pos += w * h * n
                else:
                    p = np.frombuffer(data, "<u2", w * h, pos).reshape(h, w).astype(np.uint32)
                    if t.flags & ALPHACHANNEL:
                        for c, s in enumerate((12, 8, 4, 0)):
                            img[:, :, c] = (p >> s & 15) * 17
                    else:
                        for c, s in enumerate((11, 6, 1)):
                            v = p >> s & 31
                            img[:, :, c] = v << 3 | v >> 2
                    pos += _levels(w, h) * 2
                t.frames.append(img)
            t.rest = data[pos:]
        elif chunk == b"BAST":
            if data[pos:pos + 4] == b"DFNM":  # file names have this before their length
                pos += 4
            n = struct.unpack_from("<i", data, pos)[0]
            t.base = data[pos + 4:pos + 4 + n].decode("latin-1")
            break
        elif chunk in (b"FXDT", b"FXBF", b"FXB2"):
            t.effect = True
            t.water |= chunk == b"FXDT" and data[pos:pos + 4] in WATER
            # the name of the base comes last
            at = data.rfind(b"BAST")
            if at < 0:
                break
            pos = at
        elif chunk == b"ANIM":
            at = data.find(b"BAST", pos)
            if at < 0:
                break
            pos = at
        elif chunk == b"    " or not chunk.strip(b"\0"):
            break
        else:
            raise ValueError(f"unknown chunk {chunk!r}")
    return t


def _shrink(img: np.ndarray, w: int, h: int) -> np.ndarray:
    """Halves until it fits; the colour of transparent pixels does not bleed."""
    a = img.astype(np.float32)
    while a.shape[1] > w or a.shape[0] > h:
        f = (2 if a.shape[0] > h else 1), (2 if a.shape[1] > w else 1)
        s = a.reshape(a.shape[0] // f[0], f[0], a.shape[1] // f[1], f[1], 4)
        a = s.mean((1, 3))
    return np.clip(a + 0.5, 0, 255).astype(np.uint8)


def _twiddle(p: np.ndarray) -> bytes:
    h, w = p.shape
    small = min(w, h)
    y, x = np.mgrid[0:h, 0:w]
    pos = np.zeros((h, w), np.uint32)
    bits = small.bit_length() - 1
    for b in range(bits):
        pos |= ((y >> b) & 1).astype(np.uint32) << (2 * b) | ((x >> b) & 1).astype(np.uint32) << (2 * b + 1)
    pos |= ((x if w > h else y) >> bits).astype(np.uint32) << (2 * bits)
    out = np.zeros(w * h, "<u2")
    out[pos.ravel()] = p.ravel()
    return out.tobytes()


def _pack16(img: np.ndarray, fmt: str) -> np.ndarray:
    v = img.astype(np.uint32)
    r, g, b, a = (v[:, :, i] for i in range(4))
    q = lambda c, top: (c * top + 127) // 255
    if fmt == "RGB565":
        return q(r, 31) << 11 | q(g, 63) << 5 | q(b, 31)
    if fmt == "ARGB1555":
        return (a >> 7) << 15 | q(r, 31) << 10 | q(g, 31) << 5 | q(b, 31)
    return q(a, 15) << 12 | q(r, 15) << 8 | q(g, 15) << 4 | q(b, 15)


def pack(img: np.ndarray, fmt: str) -> bytes:
    """One picture as SamPacked plus data."""
    h, w = img.shape[:2]
    if w * h <= 32 * 32 or min(w, h) < 16:
        data, vq = _twiddle(_pack16(img, fmt)), 0
    else:
        with tempfile.TemporaryDirectory() as tmp:
            data, vq = _vq(img, fmt, tmp), 1
    data += bytes(-len(data) % 32)
    return struct.pack("<HHBBHI", w, h, FORMATS[fmt], vq, 0, len(data)) + data


def _pvrtex(tmp: str, options: list[str]) -> None:
    """The native program or, with PVRTEX_WASM, its WebAssembly build."""
    wasm = os.environ.get("PVRTEX_WASM")
    if wasm:
        from d3dc import wasmtool
        code, log = wasmtool.run(wasm, ["pvrtex", "-i", "/t/src.png", "-o", "/t/out.dt", *options], {"/t": tmp})
    else:
        r = subprocess.run([pvr.find_pvrtex(), "-i", os.path.join(tmp, "src.png"), "-o", os.path.join(tmp, "out.dt"), *options],
                           capture_output=True, text=True)
        code, log = r.returncode, r.stderr or r.stdout
    if code or not os.path.exists(os.path.join(tmp, "out.dt")):
        raise RuntimeError(f"pvrtex failed: {log.strip()[-500:]}")


def _vq(img: np.ndarray, fmt: str, tmp: str) -> bytes:
    pil = Image.fromarray(img, "RGBA")
    (pil.convert("RGB") if fmt == "RGB565" else pil).save(os.path.join(tmp, "src.png"))
    _pvrtex(tmp, ["-f", fmt, "-c", "256"] + (["-d", "0.4"] if fmt != "ARGB1555" else []))
    with open(os.path.join(tmp, "out.dt"), "rb") as f:
        d = f.read()
    extra, entries = d[9], d[10] + 1
    book = 2048 - entries * 8
    body = d[32 * (1 + extra):]
    return bytes(book) + body[:entries * 8 + img.shape[0] * img.shape[1] // 4]


def convert(data: bytes, limit: int, keep_pixels: bool, keep_limit: int = 64) -> bytes:
    """keep_pixels: the engine reads the pixels itself, only make it smaller."""
    t = read(data)
    if t.water and max(t.size) > 128:
        # drawn by the engine from a base of 64 pixels: 128 are enough
        first = t.first + max(t.size).bit_length() - 8
        at = data.find(b"TDAT") + 4 + (16 if t.version == 4 else 20)
        return data[:at] + struct.pack("<i", first) + data[at + 4:]
    if t.effect or not t.frames:
        return data
    w, h = t.size
    top = keep_limit if keep_pixels else limit
    # the height map of the particles and the gradients are lines: never shrink those
    nw, nh = w, h
    while (nw > top or nh > top) and min(nw, nh) > 8:
        nw //= 2
        nh //= 2
    frames = [_shrink(f, nw, nh) for f in t.frames]
    flags = t.flags & ~(TRANSPARENT | GRAY)
    fmt = "RGB565"
    if t.flags & ALPHACHANNEL:
        alpha = np.stack([f[:, :, 3] for f in t.frames])
        if ((alpha <= 7) | (alpha >= 248)).all():
            flags |= TRANSPARENT
            fmt = "ARGB1555"
        else:
            fmt = "ARGB4444"
    if all((abs(f[:, :, 0].astype(int) - f[:, :, 1]) < 2).all() and (abs(f[:, :, 1].astype(int) - f[:, :, 2]) < 2).all() for f in frames):
        flags |= GRAY
    if keep_pixels:
        first = t.first + (w // nw).bit_length() - 1
        out = b"TVER" + struct.pack("<i", 4) + b"TDAT" + struct.pack("<I5i", t.flags, t.width, t.height, t.fine, first, t.count)
        n = 4 if t.flags & ALPHACHANNEL else 3
        return out + b"FRMS" + b"".join(f[:, :, :n].tobytes() for f in frames) + t.rest
    big = [np.asarray(Image.fromarray(f, "RGBA").resize((max(8, nw), max(8, nh)), Image.NEAREST)) if nw < 8 or nh < 8 else f for f in frames]
    packed = [pack(f, fmt) for f in big]
    # the size in the header stays the one of the original: texts and HUD count in its pixels
    out = b"TVER" + struct.pack("<i", 4) + b"TDAT" + struct.pack("<I5i", flags, t.width, t.height, t.fine, t.first, t.count)
    return out + b"DCTX" + struct.pack("<i", len(packed[0])) + b"".join(packed) + t.rest
