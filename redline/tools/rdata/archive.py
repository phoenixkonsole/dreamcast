"""Containers: VIV archives, FSH/QFS picture archives and their compression.

(c) 2026 Pascal Papara. GPL v3. Formats as in LibOpenNFS (MIT licence).
"""
from __future__ import annotations

import struct

import numpy as np


class FormatError(ValueError):
    """The file is damaged or of another kind."""


def unpack_qfs(data: bytes) -> bytes:
    """RefPack; other data comes back as it is"""
    if len(data) < 6 or data[0] & 0xFE != 0x10 or data[1] != 0xFB:
        return data
    size = data[2] << 16 | data[3] << 8 | data[4]
    pos, out = 8 if data[0] & 1 else 5, bytearray()
    try:
        while True:
            c = data[pos]
            if c >= 0xFC:
                out += data[pos + 1:pos + 1 + (c & 3)]
                break
            if c >= 0xE0:
                n = (c & 31) * 4 + 4
                out += data[pos + 1:pos + 1 + n]
                pos += 1 + n
                continue
            if c < 0x80:
                lit, n, back = c & 3, ((c & 0x1C) >> 2) + 3, (c >> 5) * 256 + data[pos + 1] + 1
                pos += 2
            elif c < 0xC0:
                lit, n, back = data[pos + 1] >> 6, (c & 63) + 4, (data[pos + 1] & 63) * 256 + data[pos + 2] + 1
                pos += 3
            else:
                lit, n = c & 3, (c >> 2 & 3) * 256 + data[pos + 3] + 5
                back = ((c & 16) << 12) + data[pos + 1] * 256 + data[pos + 2] + 1
                pos += 4
            out += data[pos:pos + lit]
            pos += lit
            if back > len(out) or len(out) + n > size:
                raise FormatError("damaged QFS data")
            if back >= n:
                out += out[-back:len(out) - back + n]
            else:                       # overlapping: the pattern repeats
                out += (bytes(out[-back:]) * (n // back + 1))[:n]
    except IndexError:
        raise FormatError("QFS data ends too early") from None
    if len(out) != size:
        raise FormatError("QFS data has the wrong size")
    return bytes(out)


def read_viv(data: bytes) -> dict[str, bytes]:
    """file name in lower case -> contents"""
    if data[:4] != b"BIGF" or len(data) < 16:
        raise FormatError("not a VIV archive")
    count, pos, files = struct.unpack_from(">I", data, 8)[0], 16, {}
    for _ in range(count):
        if pos + 9 > len(data):
            raise FormatError("damaged VIV archive")
        start, size = struct.unpack_from(">II", data, pos)
        end = data.find(b"\0", pos + 8)
        if end < 0 or start + size > len(data):
            raise FormatError("damaged VIV archive")
        files[data[pos + 8:end].decode("latin-1").lower()] = data[start:start + size]
        pos = end + 1
    return files


# --------------------------------------------------------------- pictures
def _c1555(v, swap=False):
    v = v.astype(np.uint32)
    a, b = (v >> 10 & 31) * 255 // 31, (v & 31) * 255 // 31
    r, b = (b, a) if swap else (a, b)
    return np.stack((r, (v >> 5 & 31) * 255 // 31, b, (v >> 15) * 255), -1).astype(np.uint8)


def _c565(v):
    v = v.astype(np.uint32)
    return np.stack(((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31, v * 0 + 255), -1).astype(np.uint8)


def _palette(data: bytes, at: int):
    code, n = data[at], struct.unpack_from("<h", data, at + 4)[0]
    at += 16
    if code in (0x22, 0x24):
        c = np.frombuffer(data, np.uint8, n * 3, at).reshape(-1, 3)
        c = c << 2 if code == 0x22 else c
        return np.concatenate((c, np.full((n, 1), 255, np.uint8)), 1)
    if code == 0x2A:
        return np.frombuffer(data, np.uint8, n * 4, at).reshape(-1, 4)[:, [2, 1, 0, 3]]
    v = np.frombuffer(data, "<u2", n, at)
    return _c565(v) if code == 0x29 else _c1555(v, code == 0x23)


PALETTES = (0x22, 0x23, 0x24, 0x29, 0x2A, 0x2D)
SIZES = {0x7B: 1, 0x7D: 4, 0x7F: 3, 0x7E: 2, 0x78: 2, 0x6D: 2}


class Picture:
    def __init__(self, name, rgba, texts):
        self.name, self.rgba, self.texts = name, rgba, texts


def read_fsh(data: bytes) -> list[Picture]:
    """all pictures of a FSH or QFS file as RGBA, first line on top"""
    data = unpack_qfs(data)
    if data[:4] != b"SHPI":
        raise FormatError("not a FSH archive")
    try:
        count = struct.unpack_from("<i", data, 8)[0]
        entries = [(data[16 + 8 * i:20 + 8 * i].decode("latin-1"), struct.unpack_from("<i", data, 20 + 8 * i)[0]) for i in range(count)]
        common = None
        for name, at in sorted(entries, key=lambda e: e[0] != "!pal"):
            if data[at] in PALETTES:
                common = _palette(data, at)
                break
        out = []
        for name, at in entries:
            code, packed = data[at] & 0x7F, data[at] & 0x80
            if code not in SIZES:
                continue
            step, w, h = int.from_bytes(data[at + 1:at + 4], "little"), *struct.unpack_from("<hh", data, at + 4)
            if w <= 0 or h <= 0:
                raise FormatError("picture without a size")
            raw = data[at + 16:]
            raw = unpack_qfs(raw) if packed else raw
            pal, texts, pos = common, [], at
            while step:                         # what is attached to this picture
                pos += step
                if pos + 8 > len(data):
                    break
                if data[pos] in PALETTES:
                    pal = _palette(data, pos)
                elif data[pos] == 0x6F:
                    texts.append(data[pos + 8:pos + 8 + struct.unpack_from("<I", data, pos + 4)[0]].split(b"\0")[0].decode("latin-1"))
                step = int.from_bytes(data[pos + 1:pos + 4], "little")
            n = w * h
            if code == 0x7B:
                table = np.zeros((256, 4), np.uint8)
                if pal is not None:
                    table[:len(pal[:256])] = pal[:256]
                px = table[np.frombuffer(raw, np.uint8, n)]
            elif code == 0x7D:
                px = np.frombuffer(raw, np.uint8, n * 4).reshape(-1, 4)[:, [2, 1, 0, 3]]
            elif code == 0x7F:
                px = np.concatenate((np.frombuffer(raw, np.uint8, n * 3).reshape(-1, 3)[:, ::-1], np.full((n, 1), 255, np.uint8)), 1)
            else:
                v = np.frombuffer(raw, "<u2", n)
                if code == 0x6D:
                    px = np.stack([(v >> s & 15) * 17 for s in (8, 4, 0, 12)], -1).astype(np.uint8)
                else:
                    px = _c565(v) if code == 0x78 else _c1555(v)
            out.append(Picture(name, px.reshape(h, w, 4).copy(), texts))
        return out
    except (struct.error, IndexError, ValueError) as e:
        raise e if isinstance(e, FormatError) else FormatError("damaged FSH archive") from None


def read_tga(data: bytes) -> np.ndarray:
    """RGBA, first line on top; not packed or run length, 24 or 32 bits"""
    try:
        skip, _, kind, w, h, bits, flags = data[0], data[1], data[2], *struct.unpack_from("<HH", data, 12), data[16], data[17]
        n, pos = bits // 8, 18 + skip
        if kind not in (2, 10) or n not in (3, 4) or data[1]:
            raise FormatError("unknown kind of TGA picture")
        if kind == 10:
            out = bytearray()
            while len(out) < w * h * n:
                c = data[pos]
                k = (c & 127) + 1
                if c & 128:
                    out += data[pos + 1:pos + 1 + n] * k
                    pos += 1 + n
                else:
                    out += data[pos + 1:pos + 1 + n * k]
                    pos += 1 + n * k
            px = np.frombuffer(bytes(out[:w * h * n]), np.uint8)
        else:
            px = np.frombuffer(data, np.uint8, w * h * n, pos)
    except (IndexError, ValueError) as e:
        raise e if isinstance(e, FormatError) else FormatError("damaged TGA picture") from None
    px = px.reshape(h, w, n)[:, :, [2, 1, 0, 3] if n == 4 else [2, 1, 0]]
    if n == 3:
        px = np.concatenate((px, np.full((h, w, 1), 255, np.uint8)), 2)
    return (px if flags & 0x20 else px[::-1]).copy()
