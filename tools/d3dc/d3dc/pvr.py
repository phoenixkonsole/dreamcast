"""PowerVR2 (CLX2) texture encoding.

Uses KallistiOS' `pvrtex` for the actual VQ compression / twiddling, which is
well tested on real hardware, either the native program or, with PVRTEX_WASM
set to its WebAssembly build, on any system (see wasmtool.py). This module decides the target size and pixel
format, and writes the intermediate PNG.
"""

from __future__ import annotations

import os
import shutil
import struct
import subprocess
import tempfile
from dataclasses import dataclass

import numpy as np
from PIL import Image


@dataclass
class TexturePolicy:
    """Quality settings. 'kind' is diffuse / bump / specular / gui / light."""
    max_diffuse: int = 256
    max_bump: int = 128
    max_specular: int = 64
    max_gui: int = 256
    max_light: int = 64
    vq: bool = True

    def max_size(self, kind: str) -> int:
        return {
            "diffuse": self.max_diffuse,
            "bump": self.max_bump,
            "specular": self.max_specular,
            "gui": self.max_gui,
            "light": self.max_light,
        }.get(kind, self.max_diffuse)


def find_pvrtex() -> str:
    exe = os.environ.get("PVRTEX") or shutil.which("pvrtex")
    if exe:
        return exe
    kos = os.environ.get("KOS_BASE")
    if kos:
        cand = os.path.join(kos, "utils", "pvrtex", "pvrtex")
        if os.path.exists(cand):
            return cand
    raise FileNotFoundError("pvrtex not found: set PVRTEX or KOS_BASE")


def _pow2_floor(v: int) -> int:
    p = 8
    while p * 2 <= v:
        p *= 2
    return p


def target_size(w: int, h: int, limit: int) -> tuple[int, int]:
    """Power-of-two size, at most 'limit', keeping the aspect ratio roughly.

    The PVR needs power-of-two sides from 8 to 1024; mipmapped VQ textures
    must be square, so callers that want mipmaps square the result."""
    tw = min(_pow2_floor(w), limit)
    th = min(_pow2_floor(h), limit)
    return tw, th


def alpha_class(img: np.ndarray) -> str:
    a = img[:, :, 3]
    if a.min() >= 250:
        return "none"
    if np.all((a < 8) | (a > 247)):
        return "mask"
    return "blend"


def choose_format(kind: str, img: np.ndarray) -> str:
    if kind == "bump":
        return "NORMAL"
    ac = alpha_class(img)
    if ac == "none":
        return "RGB565"
    if ac == "mask":
        return "ARGB1555"
    return "ARGB4444"


def encode_font(img: np.ndarray, out_path: str) -> dict:
    """White glyphs, only the alpha counts: 4 bits per pixel, twiddled. All
    fonts share one palette, entry i is white with alpha i."""
    h, w = img.shape[:2]
    if w != h or w & (w - 1) or not 8 <= w <= 1024:
        raise ValueError(f"font page of {w}x{h}")
    a = np.clip(img[:, :, 3] * (15 / 255) + 0.5, 0, 15).astype(np.uint32)
    y, x = np.mgrid[0:h, 0:w]
    pos = np.zeros((h, w), np.uint32)
    for b in range(10):
        pos |= ((y >> b) & 1).astype(np.uint32) << (2 * b) | ((x >> b) & 1).astype(np.uint32) << (2 * b + 1)
    flat = np.zeros(w * h, np.uint8)
    flat[pos.ravel()] = a.ravel()
    data = (flat[0::2] | flat[1::2] << 4).tobytes()
    os.makedirs(os.path.dirname(out_path) or ".", exist_ok=True)
    with open(out_path, "wb") as f:
        # version, extra blocks, last code book entry, palette, size, PAL4BPP
        f.write(struct.pack("<4sI4BHHI12x", b"DcTx", 32 + len(data), 0, 0, 255, 0, w, h, 5 << 27) + data)
    return {"w": w, "h": h, "format": "PAL4", "bytes": 32 + len(data), "vq": False, "mip": False}


def encode(img: np.ndarray, out_path: str, kind: str, policy: TexturePolicy,
           mipmaps: bool = True) -> dict:
    """Encode one RGBA float image to a .dt texture. Returns info dict."""
    h, w = img.shape[:2]
    tw, th = target_size(w, h, policy.max_size(kind))
    if mipmaps:
        tw = th = max(tw, th)
    fmt = choose_format(kind, img)
    pil = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8), "RGBA")
    if (tw, th) != (w, h):
        pil = pil.resize((tw, th), Image.LANCZOS)
    if fmt == "RGB565":
        pil = pil.convert("RGB")

    os.makedirs(os.path.dirname(out_path) or ".", exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "src.png")
        pil.save(src)
        wasm = os.environ.get("PVRTEX_WASM")
        cmd = ["pvrtex", "-i", "/t/src.png", "-o", "/t/out.dt"] if wasm else [find_pvrtex(), "-i", src, "-o", out_path]
        cmd += ["-f", "NORMAL" if fmt == "NORMAL" else fmt]
        if mipmaps:
            cmd += ["-m"]
        if policy.vq:
            cmd += ["-c"] + (["small"] if tw <= 128 else [])
        if fmt in ("RGB565", "ARGB4444"):
            cmd += ["-d", "0.4"]
        if wasm:
            from . import wasmtool
            code, log = wasmtool.run(wasm, cmd, {"/t": tmp})
            result = os.path.join(tmp, "out.dt")
            if code != 0 or not os.path.exists(result):
                raise RuntimeError(f"pvrtex failed for {out_path}: {log.strip()[-500:]}")
            shutil.copyfile(result, out_path)
            return {"w": tw, "h": th, "format": fmt, "bytes": os.path.getsize(out_path),
                    "vq": policy.vq, "mip": mipmaps}
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError(f"pvrtex failed for {out_path}: {r.stderr.strip() or r.stdout.strip()}")
    return {"w": tw, "h": th, "format": fmt, "bytes": os.path.getsize(out_path),
            "vq": policy.vq, "mip": mipmaps}
