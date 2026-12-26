"""Films and still pictures for the screen: 2 x 2 dots share one of 256 patterns, as the graphics chip reads it.

(c) 2026 Pascal Papara. GPL v3.

The films of the games are unpacked by FFmpeg, if it is on this computer.
"""
from __future__ import annotations

import os
import shutil
import struct
import subprocess

import numpy as np
from PIL import Image

SIDE, FPS, RATE, MOST = 256, 15, 22080, 180             # RATE: a whole number of bytes for each picture
FRAME = 20480                                           # bytes of a picture in the file: ten sectors
KINDS = (".tgq", ".tgv", ".tqi", ".uv", ".uv2", ".mad", ".wve", ".dct", ".cmv")
_ORDER = {}


def _order(n):
    if n not in _ORDER:
        a, r = np.arange(n), np.zeros(n, int)
        for b in range(11):
            r |= (a >> b & 1) << 2 * b
        _ORDER[n] = (r[:, None] | r[None, :] << 1).reshape(-1)
    return _ORDER[n]


def _near(x, book):
    out = np.empty(len(x), np.uint8)
    b2 = (book ** 2).sum(1)
    for i in range(0, len(x), 16384):
        out[i:i + 16384] = np.argmin(b2 - 2 * (x[i:i + 16384] @ book.T), 1)
    return out


def _blocks(px):
    h, w, c = px.shape
    return px.reshape(h // 2, 2, w // 2, 2, c).transpose(0, 2, 3, 1, 4).reshape(-1, 4 * c).astype(np.float32)


def _learn(x, book, turns):
    for _ in range(turns):
        near = _near(x, book)
        count = np.bincount(near, minlength=256)
        for k in range(x.shape[1]):
            book[:, k] = np.where(count, np.bincount(near, x[:, k], 256) / np.maximum(count, 1), book[:, k])
        empty = np.flatnonzero(count == 0)
        if len(empty):
            err = ((x - book[near]) ** 2).sum(1)
            book[empty] = x[np.argsort(-err, kind="stable")[:len(empty)]]
    return book


def _start(x):
    s = x[np.linspace(0, len(x) - 1, 4096).astype(int)]
    return s[np.argsort(s.sum(1), kind="stable")][np.linspace(0, 4095, 256).astype(int)].copy()


def _words(c, holes):
    c = np.rint(c).clip(0, 255).astype(np.uint16)
    if holes:
        return ((c[..., 3] > 127) * np.uint16(0x8000) | (c[..., 0] >> 3) << 10 | (c[..., 1] >> 3) << 5 | c[..., 2] >> 3).astype("<u2")
    return ((c[..., 0] >> 3) << 11 | (c[..., 1] >> 2) << 5 | c[..., 2] >> 3).astype("<u2")


def picture(rgba, side, kind) -> bytes:
    """kind 0: patterns, 1: patterns with holes, 2: plain; 4 more: the console adds it to what is there; square, the picture fills it"""
    kind &= 3
    holes = kind == 1
    if holes and (rgba[..., 3] > 127).any():
        rgba = rgba.copy()
        rgba[rgba[..., 3] < 128, :3] = 12               # what shows at the edges
    px = np.asarray(Image.fromarray(rgba).resize((side, side), Image.LANCZOS))
    if kind == 2:
        out = np.empty(side * side, "<u2")
        out[_order(side)] = _words(px, False).reshape(-1)
        return out.tobytes()
    x = _blocks(px if holes else px[..., :3])
    some = x[::max(1, len(x) // 20000)]
    book = _learn(some, _start(some), 8)
    out = np.empty(len(x), np.uint8)
    out[_order(side // 2)] = _near(x, book)
    return _words(book.reshape(256, 4, -1), holes).tobytes() + out.tobytes()


def frames(pictures, sound: np.ndarray | None, shape) -> bytes:
    """RLF1: pictures, pictures a second, rate, bytes of sound, width and height on the screen; the sound; then the pictures. PICTURES: (256, 256, 3) each"""
    from .sound import adpcm
    book, body = None, []
    for px in pictures:
        x = _blocks(px)
        some = x[::4]
        if book is not None:                            # another scene?
            near = _near(some[::4], book)
            if ((some[::4] - book[near]) ** 2).mean() > 60:
                book = None
        book = _learn(some, _start(some), 5) if book is None else _learn(some, book, 1)
        index = np.empty(len(x), np.uint8)
        index[_order(SIDE // 2)] = _near(x, book)
        body.append((_words(book.reshape(256, 4, 3), False).tobytes() + index.tobytes()).ljust(FRAME, b"\0"))
    if not body:
        raise ValueError("this film is empty")
    n = len(body) * RATE // FPS
    x = np.zeros(n + RATE * 2, np.float32)
    if sound is not None:
        x[:min(n, len(sound))] = sound[:n]
    data = adpcm(x[:len(x) // 64 * 64])
    head = b"RLF1" + struct.pack("<6I", len(body), FPS, RATE, len(data), *shape)
    first = 32 + len(data)
    return (head.ljust(32, b"\0") + data).ljust(first + -first % 2048, b"\0") + b"".join(body)


def tool() -> str | None:
    return shutil.which("ffmpeg")


def _start_tool(args):
    # only films, only from this computer
    return subprocess.Popen([tool(), "-v", "quiet", "-nostdin", "-protocol_whitelist", "file,pipe", "-format_whitelist", "ea,ea_cdata,avi", *args],
                            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))


def _run(args, most):
    p = _start_tool(args)
    try:
        return p.stdout.read(most)
    finally:
        p.kill()
        p.wait()


def _pictures(source):
    size, p = SIDE * SIDE * 3, _start_tool(["-t", str(MOST), *source, "-map", "0:v:0", "-vf", f"fps={FPS},scale={SIDE}:{SIDE}:flags=area", "-pix_fmt", "rgb24", "-f", "rawvideo", "-"])
    try:
        for _ in range(FPS * MOST):
            px = p.stdout.read(size)
            if len(px) < size:
                return
            yield np.frombuffer(px, np.uint8).reshape(SIDE, SIDE, 3)
    finally:
        p.kill()
        p.wait()


def convert(path: str) -> bytes:
    """a film of a game"""
    source = ["-i", "file:" + os.path.abspath(path)]
    one = _run([*source, "-map", "0:v:0", "-frames:v", "1", "-f", "image2pipe", "-c:v", "ppm", "-"], 1 << 26)
    try:
        w, h = (int(v) for v in one.split(None, 3)[1:3])
    except (ValueError, IndexError):
        raise ValueError("FFmpeg cannot read this film") from None
    if w > 2.2 * h:                                     # every second line was left out
        h *= 2
    k = min(640 / w, 480 / h)
    wave = _run(["-t", str(MOST), *source, "-map", "0:a:0", "-ac", "1", "-ar", str(RATE), "-f", "s16le", "-"], 2 * RATE * MOST)
    return frames(_pictures(source), np.frombuffer(wave[:len(wave) // 2 * 2], "<i2") / 32768 if wave else None, (round(w * k), round(h * k)))


def find(folder: str) -> list[tuple[str, str]]:
    out = []
    for root, dirs, files in os.walk(folder):
        dirs.sort()
        out += [(os.path.splitext(n)[0].upper(), os.path.join(root, n)) for n in sorted(files) if n.lower().endswith(KINDS)]
    return out
