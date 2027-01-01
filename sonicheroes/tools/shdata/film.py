"""Films. (c) 2026 Pascal Papara, GPL v3.

Exxxx.SHF, OPENING.SHF: SHF1, u32 pictures, pictures a second, samples a second, width, height on the screen, channels, 0, zeros up to 2048 bytes; then for each picture 20480 bytes, ten sectors:
  2048  256 patterns of 2 x 2 dots, RGB565
  16384 which pattern, 128 x 128 twiddled: 256 x 256 dots
  then  the sound that goes with it, as in the songs; zeros
The films of the game (.sfd) are unpacked by FFmpeg, if it is on this computer. Without it there are no films."""
import io
import itertools
import os
import re
import shutil
import struct
import subprocess

import numpy as np
from PIL import Image

from . import sound

SIDE, FPS, RATE, FRAME = 256, 15, 22080, 20480          # RATE: whole bytes for each picture
EACH = RATE // FPS


def tool():
    return shutil.which("ffmpeg")


def _twiddled(n):
    a, r = np.arange(n), np.zeros(n, int)
    for b in range(11):
        r |= (a >> b & 1) << 2 * b
    return (r[:, None] | r[None, :] << 1).reshape(-1)


ORDER = _twiddled(SIDE // 2)


def _near(x, book):
    return np.concatenate([np.argmin((book ** 2).sum(1) - 2 * (x[i:i + 4096] @ book.T), 1) for i in range(0, len(x), 4096)])


def _learn(x, book, turns):
    for _ in range(turns):
        near = _near(x, book)
        count = np.bincount(near, minlength=256)
        mean = np.stack([np.bincount(near, x[:, k], 256) for k in range(x.shape[1])], 1) / np.maximum(count, 1)[:, None]
        book = np.where(count[:, None] > 0, mean, book).astype(np.float32)
        empty = np.flatnonzero(count == 0)
        if len(empty):                                  # they help where it is worst
            far = ((x - book[near]) ** 2).sum(1)
            book[empty] = x[np.argsort(-far, kind="stable")[:len(empty)]]
    return book


def picture(px, book=None):
    """256 x 256 x 3 -> 18432 bytes, the patterns for the next one"""
    x = px.reshape(SIDE // 2, 2, SIDE // 2, 2, 3).transpose(0, 2, 3, 1, 4).reshape(-1, 12).astype(np.float32)     # down first, as the chip wants it
    some = x[::4]
    if book is None or ((some[::4] - book[_near(some[::4], book)]) ** 2).mean() > 60:     # another scene
        s = some[np.argsort(some.sum(1), kind="stable")]
        book = _learn(some, s[np.linspace(0, len(s) - 1, 256).astype(int)].copy(), 4)
    else:
        book = _learn(some, book, 1)
    index = np.empty(len(x), "u1")
    index[ORDER] = _near(x, book)
    c = np.rint(book.reshape(256, 4, 3)).clip(0, 255).astype("<u2")
    return ((c[..., 0] >> 3) << 11 | (c[..., 1] >> 2) << 5 | c[..., 2] >> 3).astype("<u2").tobytes() + index.tobytes(), book


def _some(args):
    px, book, out = args[0], None, []
    for one in px:
        data, book = picture(one, book)
        out.append(data)
    return out


def write(pictures, wave, shape, out, run=map):
    """out: a file to write to. pictures: 256 x 256 x 3 each, one after the other; wave: samples x channels, 16 bits. Returns how many pictures it has"""
    channels = wave.shape[1]
    out.write(bytes(2048))

    def parts():
        part = []
        for p in pictures:
            part.append(p)
            if len(part) == 45:
                yield (part,)
                part = []
        if part:
            yield (part,)
    shown, rest = [], parts()
    while few := list(itertools.islice(rest, 8)):       # not all of them at once in the memory
        shown += [b for some in run(_some, few) for b in some]
    n = len(shown)
    wave = np.concatenate((wave[:n * EACH], np.zeros((max(0, n * EACH - len(wave)), channels), wave.dtype)))
    c = [np.frombuffer(sound.codes(wave[:, k].astype(np.int64)), "u1") for k in range(channels)]
    body = (c[0] << 4 | c[1] if channels == 2 else c[0][::2] | c[0][1::2] << 4).astype("u1").tobytes()
    each = EACH * channels // 2
    for i, b in enumerate(shown):
        out.write((b + body[i * each:(i + 1) * each]).ljust(FRAME, b"\0"))
    out.seek(0)
    out.write(b"SHF1" + struct.pack("<7I", n, FPS, RATE, *shape, channels, 0))
    return n


def _ffmpeg(path, *more):
    # only a file of this computer, and only what such a film is made of
    return subprocess.Popen([tool(), "-v", "quiet", "-nostdin", "-protocol_whitelist", "file,pipe", "-format_whitelist", "mpeg,mpegvideo,avi,mov", "-i", "file:" + os.path.abspath(path), *more],
                            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))


def convert(path, run=map, most=600):
    """a film of the game, at most so many seconds; None: it cannot be read"""
    size, out = SIDE * SIDE * 3, io.BytesIO()
    p = _ffmpeg(path, "-t", str(most), "-map", "0:v:0", "-vf", f"fps={FPS},scale={SIDE}:{SIDE}:flags=area", "-pix_fmt", "rgb24", "-f", "rawvideo", "-")
    q = _ffmpeg(path, "-t", str(most), "-map", "0:a:0", "-ac", "2", "-ar", str(RATE), "-f", "s16le", "-")
    try:
        wave = np.frombuffer(q.stdout.read(most * RATE * 4) or b"\0" * 4, "<i2")

        def pictures():
            while len(b := p.stdout.read(size)) == size:
                yield np.frombuffer(b, "u1").reshape(SIDE, SIDE, 3)
        n = write(pictures(), wave[:len(wave) // 2 * 2].reshape(-1, 2), (640, 480), out, run)
    finally:
        for x in (p, q):
            x.kill()
            x.stdout.close()
            x.wait()
    return out.getvalue() if n else None


def found(names, language="e"):
    """name on the disc -> name in the game. movie/e0104_gc.sfd; s1_eng_gc.sfd, s1_jp_gc.sfd: what comes before the title"""
    out = {}
    for n in sorted(names):
        m = re.fullmatch(r"movie/(?:(e\d{4})|s1_(eng|jp))\w*\.sfd", n)
        if m and m[1]:
            out[m[1].upper()] = n
        elif m and ((m[2] == "jp") == (language == "j") or "OPENING" not in out):
            out["OPENING"] = n
    return out
