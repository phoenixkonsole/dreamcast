"""What the menus of a game are made of: letters, words, pictures, dials, the dashboard and the flights of the camera.

(c) 2026 Pascal Papara. GPL v3. Formats as in LibOpenNFS (MIT licence).
"""
from __future__ import annotations

import os
import struct

import numpy as np
from PIL import Image

from . import film
from .archive import FormatError, read_fsh, read_viv
from .cars import _carp

# the English words of the game -> what they are here; the German ones come along
WORDS = {"Single Race": "SINGLE RACE", "Knockout": "KNOCKOUT", "Backward": "REVERSE", "Forward": "FORWARD", "Laps": "LAPS", "Top Speed": "TOP SPEED",
         "Acceleration": "ACCELERATION", "Race Results": "RACE RESULTS", "Best Lap": "BEST LAP", "None": "NONE", "On": "ON", "Off": "OFF",
         "WRONG WAY": "WRONG WAY", "Loading": "LOADING", "Traffic": "TRAFFIC", "Music": "MUSIC", "Speech": "SPEECH", "Continue": "CONTINUE",
         "Restart": "RESTART", "Options": "OPTIONS", "Night": "NIGHT", "Track": "TRACK", "Transmission": "TRANSMISSION"}
SHEET = ((10, "ENGINE"), (11, "DISPLACEMENT"), (12, "POWER"), (13, "TORQUE"), (14, "MAX REVS"), (5, "WEIGHT"), (7, "LENGTH"), (8, "WIDTH"), (9, "HEIGHT"),
         (15, "BRAKES"), (16, "TYRES"), (17, "TOP SPEED"), (18, "ACCELERATION"), (21, "GEARBOX"))
CELL = 32, 40                           # a letter in the sheet of 16 x 12: 32..126, a dot, then 160..255


def _read(path):
    with open(path, "rb") as f:
        return f.read()


def read_ffn(data: bytes) -> dict[int, tuple]:
    """code -> (picture, advance, left, top)"""
    if data[:4] != b"FNTF" or len(data) < 48:
        raise FormatError("not a FFN font")
    n, at = struct.unpack_from("<H", data, 10)[0], struct.unpack_from("<I", data, 28)[0]
    if 32 + 11 * n > at or at + 16 > len(data):
        raise FormatError("damaged font")
    w, h = struct.unpack_from("<HH", data, at + 4)
    if not 0 < w * h <= 1 << 22 or at + 16 + (w * h + 1) // 2 > len(data):
        raise FormatError("damaged font")
    b = np.frombuffer(data, np.uint8, (w * h + 1) // 2, at + 16)
    px, out = np.stack((b >> 4, b & 15), 1).reshape(-1)[:w * h].reshape(h, w) * np.uint8(17), {}
    for code, gw, gh, x, y, adv, left, top in struct.iter_unpack("<HBBHHBbb", data[32:32 + 11 * n]):
        if x + gw > w or y + gh > h:
            raise FormatError("damaged font")
        out[code] = px[y:y + gh, x:x + gw], adv, left, top
    return out


def letters() -> list[int]:
    return [*range(32, 127), 183, *range(160, 256)]


def sheet(glyphs) -> bytes:
    """RLG1: widths (0: not there), then 512 x 512, 4 bits each of alpha and colour. glyphs: code -> (picture, advance, left, top)"""
    im, widths = np.zeros((512, 512), np.uint8), bytearray(192)
    for i, code in enumerate(letters()):
        if code not in glyphs:
            continue
        px, adv, left, top = glyphs[code]
        x, y = i % 16 * 32 + max(0, left) + 1, i // 16 * 40 + max(0, top)
        h, w = min(px.shape[0], 39 - max(0, top)), min(px.shape[1], 30 - max(0, left))
        if h > 0 and w > 0:
            im[y:y + h, x:x + w] = px[:h, :w]
        widths[i] = max(1, min(32, adv))
    return b"RLG1" + bytes(widths) + bytes(28) + ((im.astype(np.uint16) >> 4) << 12 | 0xFFF).astype("<u2").tobytes()


def font(data: bytes) -> bytes:
    """the letters of a game at the size of ours; what is only a box in it stays out"""
    g = read_ffn(data)
    if ord("H") not in g or not g[ord("H")][0].size:
        raise FormatError("a font without letters")
    cap, top = g[ord("H")][0].shape[0], g[ord("H")][3]
    k, seen = 20 / cap, {}
    for code, (px, *_) in g.items():
        seen.setdefault((px.shape, px.tobytes()), []).append(code)
    box = {c for same in seen.values() if len(same) > 3 for c in same if c != 32}
    out = {}
    for code, (px, adv, left, t) in g.items():
        if code in box:
            continue
        size = max(1, round(px.shape[1] * k)), max(1, round(px.shape[0] * k))
        big = np.asarray(Image.fromarray(px).resize(size, Image.LANCZOS)) if px.size else np.zeros((0, 0), np.uint8)
        out[code] = big, round(adv * k) + 1, round(left * k), 8 + round((t - top) * k)
    return sheet(out)


def read_text(data: bytes) -> list[str]:
    n = struct.unpack_from("<I", data)[0] // 4 if len(data) > 4 else 0
    if not 0 < n < 20000 or 4 * n > len(data):
        raise FormatError("not a file of texts")
    return [data[a:data.find(b"\0", a) if data.find(b"\0", a) >= 0 else len(data)].decode("latin-1") if a < len(data) else ""
            for a in struct.unpack_from(f"<{n}I", data)]


def words(english: bytes, german: bytes) -> bytes:
    """pairs of ours and the German word of the game"""
    en, de, out = read_text(english), read_text(german), {}
    for a, b in zip(en, de):
        key, b = WORDS.get(a.strip()), b.strip().replace("...", "").strip()
        if key and key not in out and 0 < len(b) < 24 and "%" not in b and b.isprintable():
            out[key] = b.upper().replace("ß", "SS") if key.isupper() else b
    return b"".join(k.encode() + b"\0" + v.encode() + b"\0" for k, v in out.items()) + b"\0"


def fedata(data: bytes) -> list[str]:
    """the lines of the data sheet of a car"""
    if len(data) < 47 + 160:
        raise FormatError("not a data sheet")
    out = []
    for at in struct.unpack_from("<40I", data, 47):
        end = data.find(b"\0", at)
        out.append(data[at:end].decode("latin-1").strip() if 207 <= at < len(data) and end >= 0 else "")
    return out


def _sheet_text(lines):
    out = [f"{lines[2]}\t"]
    out += [f"{name}\t{lines[k]}" for k, name in SHEET if k < len(lines) and lines[k] and lines[k].lower() not in ("n/a", "nv", "nd", "-")]
    return "\n".join(s[:70] for s in out).encode()


def pictures(pics, revs=0, texts=()) -> bytes:
    """RLP1: how many, the highest revs, where the texts are; for each picture its place, side and kind; pics: (rgba, side, kind) or None"""
    base = 32 + 8 * len(pics)
    base += -base % 32
    table, body = b"", b""
    for p in pics:
        data, side, kind = (film.picture(*p), p[1], p[2]) if p else (b"", 0, 0)
        table += struct.pack("<IHH", base + len(body), side, kind)
        body += data + bytes(-len(data) % 32)
    text = b"".join(t + b"\0" for t in texts) + b"\0"
    return (b"RLP1" + struct.pack("<4I", len(pics), int(revs), base + len(body), len(text)) + bytes(12) + table).ljust(base, b"\0") + body + text


def _first(data):
    pics = read_fsh(data)
    if not pics:
        raise FormatError("no picture")
    return pics[0].rgba


def show(viv: bytes, photo: bytes | None, dials: dict) -> bytes | None:
    """what the menus and the cockpit show of a car: photo, dashboard, wheel, rev counter by day and by night, the data sheet"""
    files, pics, texts = read_viv(viv), [None] * 5, []

    def attempt(what):
        try:
            return what()
        except (FormatError, KeyError, IndexError, struct.error):
            return None
    if photo:
        im = attempt(lambda: _first(photo))
        pics[0] = (im, 512, 0) if im is not None else None
    dash = attempt(lambda: read_fsh(files["dash.qfs"])) or []
    if len(dash) >= 2 and dash[0].rgba.shape[1] >= 512:
        pics[1], pics[2] = (dash[0].rgba, 512, 1), (dash[1].rgba, 256, 1)
    red = (_carp(files.get("carp.txt", b"").decode("latin-1")).get(13) or [0])[0]
    if 3000 < red < 12000 and dials:
        near = min((k for k in dials if k[:-1].isdigit() and k.endswith("H")), key=lambda k: abs(int(k[:-1]) * 10 - red), default=None)
        if near:
            pics[3], pics[4] = ((dials[near][:, x:x + 64], 64, 2) for x in (0, 64))
    en, de = (attempt(lambda e=e: fedata(files["fedata." + e])) for e in ("eng", "ger"))
    en = en or attempt(lambda: fedata(files["fedata.bri"]))
    if en or de:
        texts = [_sheet_text(en or de), _sheet_text(de or en)]
    return pictures(pics, red if pics[3] else 0, texts) if any(pics) or texts else None


# ------------------------------------------------------------- the camera
FLIGHT = np.dtype([("at", "<i4", 3), ("q", "<i2", 4)])


def turned(q, v):
    u = q[..., :3]
    return v + 2 * np.cross(u, np.cross(u, v) + q[..., 3:4] * v)


def read_can(data: bytes):
    """(seconds, [(where, towards)]) as seen from the car; None: not a flight"""
    n, ticks = struct.unpack_from("<HH", data, 4) if len(data) >= 8 else (0, 0)
    if not n or 8 + 20 * n > len(data):
        raise FormatError("not a flight of the camera")
    k = np.frombuffer(data, FLIGHT, n, 8)
    at, q = k["at"] / 65536, k["q"] / 16384
    if n < 20 or np.ptp(at, 0).max() < 1 or np.abs(np.linalg.norm(q, axis=1) - 1).max() > .1 or np.abs(at).max() > 1000:
        return None
    return n * (ticks if 0 < ticks < 64 else 6) / 64, np.concatenate((at, turned(q, np.tile((0, -1.0, 0), (n, 1)))), 1)


def own_flights():
    out, t = [], np.linspace(0, 1, 40)[:, None]
    e = t * t * (3 - 2 * t)
    for start, end in (((14, 16, 26), (-3.4, 1.5, -5.6)), ((-7, .7, 9), (4.6, 1.1, 2.4)), ((3, 26, -30), (0, 2.2, -6.5))):
        at = np.array(start) * (1 - e) + np.array(end) * e
        out.append((4.4, np.concatenate((at, np.array((0, .6, 0)) - at), 1)))
    a = 2.4 * e - 2.6
    at = np.concatenate((np.sin(a) * (6.5 - e), 1.0 + e * 1.4, np.cos(a) * (6.5 - e)), 1)
    out.append((5.0, np.concatenate((at, np.array((0, .6, 0)) - at), 1)))
    return out


def flights(some) -> bytes:
    """RLK1: how many; for each: points, seconds; then the points, six numbers each"""
    head = b"RLK1" + struct.pack("<I", len(some)) + b"".join(struct.pack("<If", len(p), s) for s, p in some)
    return head + b"".join(p.astype("<f4").tobytes() for _, p in some)


def find_flights(folder: str) -> list:
    """beside a track"""
    out = []
    for n in sorted(os.listdir(folder), key=lambda n: (not n.lower().endswith("a.can"), n.lower())):
        if n.lower().endswith(".can"):
            try:
                f = read_can(_read(os.path.join(folder, n)))
            except (FormatError, OSError):
                continue
            if f:
                out.append(f)
    return out[:12]


def find(folder: str) -> dict:
    """lower-case name -> path, of what this module and the films read"""
    out = {}
    for root, dirs, files in os.walk(folder):
        dirs.sort()
        for n in sorted(files):
            low = n.lower()
            if low.endswith((".ffn", ".qfs", ".fsh", ".eng", ".ger")):
                out.setdefault(low, os.path.join(root, n))
    return out


def dials(path: str) -> dict:
    return {p.name.upper(): p.rgba for p in read_fsh(_read(path)) if p.rgba.shape[:2] in ((64, 128), (256, 256))}


def dial_file(d: dict) -> bytes | None:
    """speed up to 250 and 400 by day and by night, revs of a car nothing is known of"""
    s, r = d.get("4444"), d.get("700H")
    if s is None or r is None:
        return None
    return pictures([(s[y:y + 64, x:x + 64], 64, 2) for y in (0, 64) for x in (0, 64)] + [(r[:, x:x + 64], 64, 2) for x in (0, 64)], 7000)
