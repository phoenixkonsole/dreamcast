"""Readers for sound banks (BNK) and streamed music (MUS with MAP or LIN, ASF, STR).

(c) 2026 Pascal Papara. GPL v3. Formats as in LibOpenNFS (MIT licence); the packing of the samples was
described first by Valery V. Anisimovsky and Dmitry Kirnocenskij.
"""
from __future__ import annotations

import struct

import numpy as np

from . import speech
from .archive import FormatError

COEF = np.array((0, 240, 460, 392, 0, 0, -208, -220, 0, 1, 3, 4, 7, 8, 10, 11, 0, -1, -3, -4) + (0,) * 4)
GROUP = 28                              # samples that share a predictor
LIMIT = 60 * 60 * 48000                 # samples of one sound; more is damage


class Sound:
    def __init__(self, rate, loop, samples):
        self.rate, self.loop, self.samples = rate, loop, samples        # loop: (first, end) or None; samples: mono, -1..1


def _headers(data: bytes, at: int) -> list[dict]:
    """what a PT header says: {code: number}, one for each variant"""
    if data[at:at + 4] != b"PT\0\0":
        raise FormatError("no header of a sound")
    out, at = [{}], at + 4
    try:
        while True:
            code = data[at]
            at += 1
            if code == 0xFF:
                break
            if code == 0xFE:
                out.append({})
            elif code < 0xFC:
                n = data[at]
                at += 1
                if n == 0xFF:
                    n = int.from_bytes(data[at:at + 4], "big")
                    at += 4
                if at + n > len(data):
                    raise IndexError
                if n <= 4:
                    out[-1][code] = int.from_bytes(data[at:at + n], "big")
                at += n
    except IndexError:
        raise FormatError("damaged header of a sound") from None
    return out


def _format(h):
    rate, channels, codec, bits, frames = h.get(0x84, 22050), h.get(0x82, 1), h.get(0x83, 0), h.get(0x81, 16), h.get(0x85, 0)
    if not 2000 <= rate <= 48000 or channels not in (1, 2) or not 0 < frames <= LIMIT:
        raise FormatError("unknown kind of sound")
    return rate, channels, codec, bits, frames


def _pcm(data, at, n, bits):
    if bits not in (8, 16):
        raise FormatError("unknown kind of sound")
    if at + n * bits // 8 > len(data):
        raise FormatError("the sound ends too early")
    return np.frombuffer(data, "i1" if bits == 8 else "<i2", n, at).astype(np.float32) / (128 if bits == 8 else 32768)


def _expand(nibbles, predictor, shift, now, before):
    """nibbles: (rows, samples), the others: a number for each row and group, (rows, groups). Rows are independent"""
    out = np.empty(nibbles.shape, np.float32)
    signed = np.where(nibbles < 8, nibbles, nibbles.astype(int) - 16).astype(np.int64)
    a, b, up = COEF[predictor], COEF[predictor + 4], np.left_shift(1, 20 - shift)
    for i in range(nibbles.shape[1]):
        g = i // GROUP
        v = np.clip((signed[:, i] * up[:, g] + now * a[:, g] + before * b[:, g] + 128) >> 8, -32768, 32767)
        before, now = now, v
        out[:, i] = v
    return out / 32768


def read_bank(data: bytes, only=None) -> dict[int, Sound]:
    """number -> sound (of those in ONLY, if given). Of a sound with variants the first; what is packed in another way is left out"""
    if data[:4] != b"BNKl" or len(data) < 20 or data[4] not in (2, 4, 5):
        raise FormatError("not a BNK bank")
    count, table, out = struct.unpack_from("<H", data, 6)[0], 12 if data[4] == 2 else 20, {}
    if table + 4 * count > len(data):
        raise FormatError("damaged BNK bank")
    for i, rel in enumerate(struct.unpack_from(f"<{count}I", data, table)):
        if not rel or (only is not None and i not in only):
            continue
        try:
            h = _headers(data, table + 4 * i + rel)[0]
            rate, channels, codec, bits, frames = _format(h)
            at = h.get(0x88, 0)
            if codec == 0:
                x = _pcm(data, at, frames * channels, bits).reshape(-1, channels).mean(1)
            elif codec == 7:
                size, groups = 15 * channels, (frames + GROUP - 1) // GROUP
                if at + size * groups > len(data):
                    raise FormatError("the sound ends too early")
                g = np.frombuffer(data, np.uint8, size * groups, at).reshape(groups, size).astype(int)
                if channels == 1:
                    p, s, n = g[None, :, 0] >> 4, g[None, :, 0] & 15, np.stack((g[:, 1:] >> 4, g[:, 1:] & 15), -1).reshape(1, -1)
                else:
                    p, s = np.stack((g[:, 0] >> 4, g[:, 0] & 15)), np.stack((g[:, 1] >> 4, g[:, 1] & 15))
                    n = np.stack(((g[:, 2:] >> 4).reshape(-1), (g[:, 2:] & 15).reshape(-1)))
                x = _expand(n[:, :frames], p, s, np.zeros(channels, np.int64), np.zeros(channels, np.int64)).mean(0)
            elif codec == 9 and channels == 1:
                x = speech.decode(data[at:at + frames], frames)        # never more than a byte for a sample
            else:
                continue
        except FormatError:
            continue
        loop = (h.get(0x86, 0), min(h[0x87] + 1, frames)) if 0x87 in h else None
        out[i] = Sound(rate, loop if loop and 0 <= loop[0] < loop[1] else None, x)
    return out


# ---------------------------------------------------------------- music
def read_stream(data: bytes, at=0, most=LIMIT) -> Sound:
    """one piece of streamed music, from its SCHl to its SCEl"""
    def chunk(at):
        if at + 8 > len(data):
            raise FormatError("the music ends too early")
        size = struct.unpack_from("<I", data, at + 4)[0]
        if size < 8 or at + size > len(data):
            raise FormatError("damaged music")
        return data[at:at + 4], at + 8, at + size
    tag, a, at = chunk(at)
    if tag != b"SCHl":
        raise FormatError("not a piece of music")
    rate, channels, codec, bits, frames = _format(_headers(data, a)[0])
    if codec not in (0, 7) or (codec == 7 and channels != 2):
        raise FormatError("this music is packed in an unknown way")
    parts, total = [], 0                        # (frames, first byte)
    while total < most:
        tag, a, e = chunk(at)
        at = e
        if tag == b"SCEl":
            break
        if tag != b"SCDl":
            continue
        n = struct.unpack_from("<I", data, a)[0]
        need = 12 + (n + GROUP - 1) // GROUP * 2 + n if codec == 7 else 4 + n * channels * bits // 8
        if a + need > e or n > LIMIT:
            raise FormatError("damaged music")
        if n:
            parts.append((n, a))
            total += n
    if not parts:
        raise FormatError("this music is empty")
    if codec == 0:
        return Sound(rate, None, np.concatenate([_pcm(data, a + 4, n * channels, bits).reshape(-1, channels).mean(1) for n, a in parts]))
    out, starts = [None] * len(parts), {}
    for i, (n, a) in enumerate(parts):          # those of the same length together: each has its own beginning
        starts.setdefault(n, []).append((i, a))
    for n, some in starts.items():
        groups = (n + GROUP - 1) // GROUP
        raw = np.stack([np.frombuffer(data, np.uint8, 12 + groups * 2 + n, a) for _, a in some])
        first = raw[:, 4:12].copy().view("<i2").astype(np.int64)
        heads = 12 + np.arange(groups) * (GROUP + 2)
        body = np.ones(raw.shape[1], bool)
        body[:12] = body[heads] = body[heads + 1] = False
        p, s, x = raw[:, heads].astype(int), raw[:, heads + 1].astype(int), raw[:, body].astype(int)
        both = sum(_expand(x >> k & 15, p >> k & 15, s >> k & 15, first[:, c], first[:, c + 1]) for k, c in ((4, 0), (0, 2))) / 2
        for (i, _), y in zip(some, both):
            out[i] = y
    return Sound(rate, None, np.concatenate(out))


def _sections(table: bytes) -> list[int]:
    """where the pieces of a MUS file begin, in the order they follow each other at medium tension"""
    if table[:4] != b"PFDx" or len(table) < 12:
        raise FormatError("not a MAP file")
    count, base = table[6], 12
    offs = base + 28 * count + table[7] * table[11]
    if not count or table[5] >= count or offs + 4 * count > len(table):
        raise FormatError("damaged MAP file")
    where, out, seen, i = struct.unpack_from(f">{count}I", table, offs), [], set(), table[5]
    while i not in seen:
        seen.add(i)
        out.append(where[i])
        rec, ways = base + 28 * i, []
        for k in range(min(table[rec + 1], 8)):
            lo, hi, to = table[rec + 4 + 3 * k:rec + 7 + 3 * k]
            if to < count:
                ways.append((not lo <= 64 <= hi, to in seen, to))
        if not ways:
            break
        i = min(ways)[2]
    return out


def read_music(data: bytes, table: bytes | None = None, seconds=110) -> Sound:
    """a whole song, cut after SECONDS"""
    if table is None:
        starts, at = [], 0
        while at + 8 <= len(data) and data[at:at + 4] == b"SCHl":
            starts.append(at)
            while at + 8 <= len(data):
                tag, size = data[at:at + 4], struct.unpack_from("<I", data, at + 4)[0]
                if size < 8:
                    raise FormatError("damaged music")
                at += size
                if tag == b"SCEl":
                    break
    else:
        starts = _sections(table)
    pieces, rate, total = [], None, 0
    for at in starts:
        s = read_stream(data, at, seconds * 48000)
        if rate not in (None, s.rate):
            continue
        rate = s.rate
        pieces.append(s.samples)
        total += len(s.samples)
        if total >= seconds * rate:
            break
    if not pieces:
        raise FormatError("not a piece of music")
    return Sound(rate, None, np.concatenate(pieces)[:seconds * rate])
