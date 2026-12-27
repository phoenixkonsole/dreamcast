"""What every racing game has on its disc: catalogue, sounds, letters, songs, pictures of the menu.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import os
import struct
import sys

import numpy as np
from PIL import Image

from . import tex

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../redline/tools"))
from rdata import menus, sound  # noqa: E402

RATE = 22050
SKID, ROLL, WIND, WATER, HIT, CHECK, WRONG, LAP, BEST, BEEP, GO, MENU, BOOST, BACK, THING = range(15)


def text(s, n):
    s = s.encode("utf-8")
    while len(s) > n - 1:
        s = s[:-1]
    return s.decode("utf-8", "ignore").encode("utf-8").ljust(n, b"\0")


def track_entry(name, en, de, length, par=(0, 0), flags=0):
    return text(name, 32) + text(en, 96) + text(de, 96) + struct.pack("<3fI", length, *par, flags) + bytes(36)


def car_entry(name, en, de, mass, power, top, accel, base=3500.0, flags=0):
    return text(name, 32) + text(en, 64) + text(de, 64) + struct.pack("<4fI", mass, power, top, accel, flags) + struct.pack("<f", base) + bytes(40)


def cup_entry(en, de, tracks):
    return text(en, 32) + text(de, 32) + struct.pack("<I", len(tracks)) + bytes(tracks).ljust(12, b"\0")


def catalog(tracks, cars, cups, songs):
    return b"RKG1" + struct.pack("<4I", len(tracks), len(cars), len(cups), len(songs)) + bytes(12) + b"".join((*tracks, *cars, *cups, *(text(s, 60) + bytes(4) for s in songs)))


def wav(path, seconds=2.9, loop=False, gain=1.0, rate=RATE) -> np.ndarray:
    """a sound as numbers from -1 to 1, 22050 a second, one channel"""
    d = open(path, "rb").read()
    at, fmt, raw = 12, None, b""
    while at + 8 <= len(d):
        kind, n = d[at:at + 4], struct.unpack_from("<I", d, at + 4)[0]
        if kind == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", d, at + 8)
        elif kind == b"data":
            raw = d[at + 8:at + 8 + n]
        at += 8 + n + (n & 1)
    _, ch, r, _, _, bits = fmt
    x = np.frombuffer(raw[:len(raw) // (bits // 8) * (bits // 8)], {8: np.uint8, 16: "<i2"}[bits]).astype(np.float64)
    x = (x - 128) / 128 if bits == 8 else x / 32768
    x = x[:len(x) // ch * ch].reshape(-1, ch).mean(1)
    n = int(len(x) * rate / r)
    if r > rate:
        k = max(1, round(r / rate))
        x = np.convolve(np.concatenate((x[-k:], x, x[:k])) if loop else x, np.ones(k) / k, "same")[k:-k] if loop else np.convolve(x, np.ones(k) / k, "same")
    x = np.interp(np.arange(n) * r / rate, np.arange(len(x)), x)[:int(seconds * rate)]
    peak = np.abs(x).max() + 1e-9
    return x * gain * min(1 / peak, 3)


def sounds(some: dict, rate=RATE) -> bytes:
    """RKS1; the chip takes at most 65534 samples a sound"""
    head, body, base = b"", b"", 8 + 16 * len(some)
    base += -base % 32
    for k, x in some.items():
        x = np.asarray(x)[:65504]
        x = x[:len(x) // 16 * 16]
        head += struct.pack("<4I", k, base + len(body), len(x) * 2, rate)
        body += (x.clip(-1, 1) * 30000).astype("<i2").tobytes()
        body += bytes(-len(body) % 32)
    return (b"RKS1" + struct.pack("<I", len(some)) + head).ljust(base, b"\0") + body


def own_sounds() -> dict:
    """those computed here, for what a game has none"""
    e = sound.effects()
    return {SKID: e["SKID"], WIND: e["WIND"], HIT: e["CRASH"], BEEP: e["BEEP"], GO: e["GO"], MENU: e["MENU"], LAP: e["LAP"], BEST: e["COIN"], CHECK: e["MENU"], WRONG: e["RADIO"], BACK: e["THUD"], THING: e["THUD"]}


def picture(rgb, w=512, h=256) -> bytes:
    data, w, h, flags = tex.encode(np.asarray(Image.fromarray(np.asarray(rgb)[..., :3]).resize((w, h), Image.LANCZOS)), mip=False, holes=False)
    return struct.pack("<2H3H", 0, 0, w, h, flags).ljust(32, b"\0") + data + bytes(-len(data) % 32)


def font(path, size=28) -> bytes:
    from PIL import ImageDraw, ImageFont
    f, glyphs = ImageFont.truetype(path, size), {}
    for code in menus.letters():
        im = Image.new("L", (32, 40), 0)
        ImageDraw.Draw(im).text((2, 2), chr(code), font=f, fill=255)
        glyphs[code] = np.asarray(im)[:, 1:], min(32, int(f.getlength(chr(code))) + 1), 0, 0
    return menus.sheet(glyphs)


def song(seed, tempo, roots, minor, scale) -> bytes:
    return sound.song(sound.music(seed, tempo, roots, minor, scale))
