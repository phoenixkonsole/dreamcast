"""Image loading and image-program evaluation.

Loads the user's TGA / JPG / PNG / DDS images and evaluates the image programs
used by materials (heightmap, addnormals, ...). The maths follows
engine/neo/renderer/Image_program.cpp so normal maps match the PC version.
All images are handled as float32 RGBA arrays of shape (h, w, 4), range 0..255.
"""

from __future__ import annotations

import io
import struct

import numpy as np
from PIL import Image

from .materials import ImageExpr
from .vfs import GameVFS

SOURCE_EXTS = (".tga", ".png", ".jpg", ".dds")


# ----------------------------------------------------------------------------
# DDS (DXT1 / DXT3 / DXT5 / RXGB and uncompressed 32-bit)
# ----------------------------------------------------------------------------

def _rgb565(c: np.ndarray) -> np.ndarray:
    r = ((c >> 11) & 31).astype(np.float32) * (255.0 / 31)
    g = ((c >> 5) & 63).astype(np.float32) * (255.0 / 63)
    b = (c & 31).astype(np.float32) * (255.0 / 31)
    return np.stack([r, g, b], -1)


def _decode_color_blocks(blk: np.ndarray, dxt1: bool):
    """blk: (n, 8) uint8 colour blocks -> (n, 16, 4) float32 RGBA."""
    c0 = blk[:, 0].astype(np.uint16) | (blk[:, 1].astype(np.uint16) << 8)
    c1 = blk[:, 2].astype(np.uint16) | (blk[:, 3].astype(np.uint16) << 8)
    p0, p1 = _rgb565(c0), _rgb565(c1)
    four = (c0 > c1) | (not dxt1)
    pal = np.empty((len(blk), 4, 4), np.float32)
    pal[:, 0, :3], pal[:, 1, :3] = p0, p1
    pal[:, :, 3] = 255
    pal[:, 2, :3] = np.where(four[:, None], (2 * p0 + p1) / 3, (p0 + p1) / 2)
    pal[:, 3, :3] = np.where(four[:, None], (p0 + 2 * p1) / 3, 0)
    pal[:, 3, 3] = np.where(four, 255, 0)
    bits = (blk[:, 4].astype(np.uint32) | (blk[:, 5].astype(np.uint32) << 8)
            | (blk[:, 6].astype(np.uint32) << 16) | (blk[:, 7].astype(np.uint32) << 24))
    idx = (bits[:, None] >> (2 * np.arange(16, dtype=np.uint32))) & 3
    return np.take_along_axis(pal, idx[:, :, None].astype(np.int64).repeat(4, 2), 1)


def _decode_dxt5_alpha(blk: np.ndarray) -> np.ndarray:
    a0 = blk[:, 0].astype(np.float32)
    a1 = blk[:, 1].astype(np.float32)
    pal = np.empty((len(blk), 8), np.float32)
    pal[:, 0], pal[:, 1] = a0, a1
    big = a0 > a1
    for i in range(1, 7):
        pal[:, i + 1] = np.where(big, ((7 - i) * a0 + i * a1) / 7, 0)
    for i in range(1, 5):
        pal[:, i + 1] = np.where(big, pal[:, i + 1], ((5 - i) * a0 + i * a1) / 5)
    pal[:, 6] = np.where(big, pal[:, 6], 0)
    pal[:, 7] = np.where(big, pal[:, 7], 255)
    bits = np.zeros(len(blk), np.uint64)
    for k in range(6):
        bits |= blk[:, 2 + k].astype(np.uint64) << np.uint64(8 * k)
    idx = (bits[:, None] >> (np.uint64(3) * np.arange(16, dtype=np.uint64))) & np.uint64(7)
    return np.take_along_axis(pal, idx.astype(np.int64), 1)


def decode_dds(data: bytes) -> np.ndarray:
    if data[:4] != b"DDS ":
        raise ValueError("not a DDS file")
    h, w = struct.unpack_from("<II", data, 12)
    pf_flags, fourcc, bitcount = struct.unpack_from("<I4sI", data, 80)
    off = 128
    if pf_flags & 0x4:  # FOURCC
        if fourcc == b"DX10":                   # BC7 and the like, from newer missions
            img = Image.open(io.BytesIO(data)).convert("RGBA")
            return np.asarray(img).astype(np.float32)
        bw, bh = max(1, (w + 3) // 4), max(1, (h + 3) // 4)
        n = bw * bh
        if fourcc == b"DXT1":
            blk = np.frombuffer(data, np.uint8, n * 8, off).reshape(n, 8)
            px = _decode_color_blocks(blk, True)
        elif fourcc in (b"DXT3", b"DXT5", b"RXGB"):
            blk = np.frombuffer(data, np.uint8, n * 16, off).reshape(n, 16)
            px = _decode_color_blocks(blk[:, 8:], False)
            if fourcc == b"DXT3":
                ab = blk[:, :8]
                nib = np.stack([ab & 15, ab >> 4], -1).reshape(n, 16)
                px[:, :, 3] = nib.astype(np.float32) * 17
            else:
                px[:, :, 3] = _decode_dxt5_alpha(blk[:, :8])
            if fourcc == b"RXGB":
                # Doom 3 compressed normal maps keep X in alpha
                px[:, :, 0] = px[:, :, 3]
                px[:, :, 3] = 255
        elif fourcc in (b"ATI2", b"BC5U"):      # normal maps with X and Y only
            blk = np.frombuffer(data, np.uint8, n * 16, off).reshape(n, 16)
            x, y = _decode_dxt5_alpha(blk[:, :8]), _decode_dxt5_alpha(blk[:, 8:])
            z = np.sqrt(np.maximum(0, 1 - (x / 127.5 - 1) ** 2 - (y / 127.5 - 1) ** 2))
            px = np.stack([x, y, (z + 1) * 127.5, np.full_like(x, 255)], -1)
        else:
            raise ValueError(f"unsupported DDS fourcc {fourcc!r}")
        img = px.reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)
        return np.ascontiguousarray(img[:h, :w])
    if bitcount == 32:
        raw = np.frombuffer(data, np.uint8, w * h * 4, off).reshape(h, w, 4)
        return raw[:, :, [2, 1, 0, 3]].astype(np.float32)   # BGRA -> RGBA
    if bitcount == 24:
        raw = np.frombuffer(data, np.uint8, w * h * 3, off).reshape(h, w, 3)
        out = np.full((h, w, 4), 255, np.float32)
        out[:, :, :3] = raw[:, :, ::-1]
        return out
    raise ValueError("unsupported DDS pixel format")


def compressed_name(prog: str) -> str:
    """Port of idImage::ImageProgramStringToCompressedFileName."""
    out, depth = ["dds/"], 0
    for ch in prog:
        if ch in "/\\(":
            if depth < 4:
                out.append("/")
                depth += 1
            else:
                out.append(" ")
        elif ch in '<>:|".':
            out.append("_")
        elif ch == " " and out[-1].endswith("/"):
            pass
        elif ch in "),":
            pass
        else:
            out.append(ch)
    return "".join(out) + ".dds"


# ----------------------------------------------------------------------------
# loading
# ----------------------------------------------------------------------------

def load_file(vfs: GameVFS, name: str) -> np.ndarray | None:
    for ext in SOURCE_EXTS[:-1]:
        if vfs.exists(name + ext):
            im = Image.open(io.BytesIO(vfs.read(name + ext))).convert("RGBA")
            return np.asarray(im, np.float32).copy()
    for cand in (name + ".dds", compressed_name(name)):
        if vfs.exists(cand):
            return decode_dds(vfs.read(cand))
    return None


def _resample(img: np.ndarray, w: int, h: int) -> np.ndarray:
    if img.shape[1] == w and img.shape[0] == h:
        return img
    ys = (np.arange(h) * img.shape[0] // h)
    xs = (np.arange(w) * img.shape[1] // w)
    return img[ys][:, xs]


def heightmap_to_normal(img: np.ndarray, scale: float) -> np.ndarray:
    scale = scale / 256.0
    d = img[:, :, :3].astype(np.int32).sum(-1) // 3
    d = d.astype(np.float32)
    d2 = np.roll(d, -1, 1)       # (i, j+1)
    d3 = np.roll(d, -1, 0)       # (i+1, j)
    d4 = np.roll(d3, -1, 1)      # (i+1, j+1)

    def norm(v):
        return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-8)

    one = np.ones_like(d)
    a = norm(np.stack([-(d2 - d) * scale, -(d3 - d) * scale, one], -1))
    b = norm(np.stack([-(d4 - d3) * scale, (d - d3) * scale, one], -1))
    n = norm(a + b)
    out = np.empty(img.shape, np.float32)
    out[:, :, :3] = np.floor(n * 127 + 128)
    out[:, :, 3] = 255
    return out


def add_normal_maps(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    b = _resample(b, a.shape[1], a.shape[0])
    n = (a[:, :, :3] - 128) / 127.0
    ln = np.linalg.norm(n, axis=-1)
    fix = ln < 1.0
    n[:, :, 2] = np.where(fix, np.sqrt(np.clip(1 - n[:, :, 0] ** 2 - n[:, :, 1] ** 2, 0, 1)), n[:, :, 2])
    n[:, :, 0] += (b[:, :, 0] - 128) / 127.0
    n[:, :, 1] += (b[:, :, 1] - 128) / 127.0
    n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-8)
    out = np.empty(a.shape, np.float32)
    out[:, :, :3] = np.floor(n * 127 + 128)
    out[:, :, 3] = 255
    return out


class MissingImage(Exception):
    pass


def evaluate(vfs: GameVFS, expr: ImageExpr) -> np.ndarray:
    """Evaluate an image program against the user's data."""
    if expr.func is None:
        # the engine prefers a precompressed copy of the whole program; for a
        # plain name that is dds/<name>.dds, handled inside load_file
        img = load_file(vfs, expr.name)
        if img is None:
            raise MissingImage(expr.name)
        return img
    f, args = expr.func, expr.args
    imgs = [evaluate(vfs, a) for a in args if isinstance(a, ImageExpr)]
    nums = [a for a in args if not isinstance(a, ImageExpr)]
    if f == "heightmap":
        return heightmap_to_normal(imgs[0], nums[0] if nums else 1.0)
    if f == "addnormals":
        return add_normal_maps(imgs[0], imgs[1])
    if f == "smoothnormals":
        k = np.ones((3, 3), np.float32) / 9
        img = imgs[0].copy()
        acc = sum(np.roll(np.roll(img[:, :, :3], dy, 0), dx, 1) * k[dy + 1, dx + 1]
                  for dy in (-1, 0, 1) for dx in (-1, 0, 1))
        img[:, :, :3] = acc
        return img
    if f == "add":
        b = _resample(imgs[1], imgs[0].shape[1], imgs[0].shape[0])
        return np.clip(imgs[0] + b, 0, 255)
    if f == "scale":
        s = (nums + [1, 1, 1, 1])[:4]
        return np.clip(imgs[0] * np.array(s, np.float32), 0, 255)
    if f == "invertalpha":
        img = imgs[0].copy()
        img[:, :, 3] = 255 - img[:, :, 3]
        return img
    if f == "invertcolor":
        img = imgs[0].copy()
        img[:, :, :3] = 255 - img[:, :, :3]
        return img
    if f == "makeintensity":
        img = imgs[0].copy()
        img[:, :, 1] = img[:, :, 2] = img[:, :, 3] = img[:, :, 0]
        return img
    if f == "makealpha":
        img = imgs[0].copy()
        img[:, :, 3] = img[:, :, :3].sum(-1) / 3
        img[:, :, :3] = 255
        return img
    raise ValueError(f"unknown image program function: {f}")


def evaluate_with_precompressed(vfs: GameVFS, expr: ImageExpr) -> np.ndarray:
    """Like the engine: try dds/<program>.dds first, then evaluate."""
    if expr.func is not None:
        cand = compressed_name(str(expr))
        if vfs.exists(cand):
            return decode_dds(vfs.read(cand))
    return evaluate(vfs, expr)
