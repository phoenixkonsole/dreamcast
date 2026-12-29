"""Decoder for speech in the MicroTalk format, as it is in sound banks (kind 9).

(c) 2026 Pascal Papara. GPL v3. The format, a linear predictor that is fed with pulses, was described by Andrew D'Addesio
in utkencode (public domain).
"""
from __future__ import annotations

import numpy as np

from .archive import FormatError

FRAME, PART = 432, 108
_UP = [.996776, .990327, .983879, .977431, .970982, .964534, .958085, .951637, .930754, .90496, .879167, .853373, .827579, .801786, .775992, .750198,
       .724405, .698611, .670635, .619048, .56746, .515873, .464286, .412698, .361111, .309524, .257937, .206349, .154762, .103175, .051587]
REFLECT = [0.0] + [-x for x in _UP] + [0.0] + _UP[::-1]
# what a code stands for: (next book, bits, pulse); 0 and 1 are large pulses, 2 and 3 are runs of zeros
CODES = [(1, 8, 0), (1, 7, 0), (0, 8, 0), (0, 7, 0), (0, 2, 0), (0, 2, -1), (0, 2, 1), (0, 3, -1), (0, 3, 1)] \
    + [(1, bits + more, sign * size) for size, bits in ((2, 3), (3, 4), (4, 5), (5, 6), (6, 7)) for more in (1, 0) for sign in (-1, 1)]
FIRST = ({4: 0, 6: 1, 5: 2, 9: 3, 13: 7, 10: 11, 17: 15, 14: 23, 21: 31, 18: 47, 25: 63, 22: 95, 0: 127, 26: 191, 2: 255},
         {4: 0, 11: 1, 7: 2, 15: 3, 12: 5, 8: 6, 19: 7, 16: 11, 23: 15, 20: 23, 27: 31, 24: 47, 1: 63, 28: 95, 3: 127})


def _book(first):
    out = [0] * 256
    for code, at in first.items():
        for i in range(at, 256, 1 << CODES[code][1]):
            out[i] = code
    return out


BOOKS = [_book(f) for f in FIRST]


class _Bits:
    """the lowest bit of a byte first"""
    def __init__(self, data):
        self.value, self.left = int.from_bytes(data, "little"), 8 * len(data)
        self.data, self.at = data, 0

    def peek(self):
        a = self.at >> 3
        return int.from_bytes(self.data[a:a + 3], "little") >> (self.at & 7)

    def take(self, n):
        v = self.peek() & (1 << n) - 1
        self.at += n
        if self.at > self.left + 64:
            raise FormatError("the speech ends too early")
        return v


def _pulses(bits, many, step):
    out = [0.0] * PART
    i = 0
    if not many:
        while i < PART:
            if bits.take(1):
                out[i] = 2.0 if bits.take(1) else -2.0
            i += step
        return out
    book = 0
    while i < PART:
        code = BOOKS[book][bits.peek() & 255]
        book, n, pulse = CODES[code]
        bits.take(n)
        if code > 3:
            out[i] = float(pulse)
            i += step
        elif code > 1:
            i += step * (7 + bits.take(6))
        else:
            x = 7
            while bits.take(1):
                x += 1
            out[i] = float(x if bits.take(1) else -x)
            i += step
    return out


def _between(x, first):
    """every second sample is there, the others lie between"""
    p = [0.0] * 5 + x + [0.0] * 5
    for j in range(5 + first, 5 + PART, 2):
        p[j] = .018032679 * (p[j - 5] + p[j + 5]) - .11459156 * (p[j - 3] + p[j + 3]) + .59738594 * (p[j - 1] + p[j + 1])
    return p[5:5 + PART]


def _predictor(rc):
    t, out, seen = [1.0] + list(rc[:11]), [], []
    for i in range(12):
        x = -t[11] * rc[11]
        for j in range(10, -1, -1):
            x -= t[j] * rc[j]
            t[j + 1] = x * rc[j] + t[j]
        t[0] = x
        seen.append(x)
        for j in range(i):
            x -= seen[i - 1 - j] * out[j]
        out.append(x)
    return out


def decode(data: bytes, frames: int) -> np.ndarray:
    """mono samples, -1..1"""
    bits = _Bits(data)
    narrow, limit = bits.take(1), 32 - bits.take(4)
    gains = [8.0 * (1 + bits.take(4))]
    up = 1.04 + bits.take(6) * .001
    for _ in range(63):
        gains.append(gains[-1] * up)
    rc, y = [0.0] * 12, [0.0] * 12
    past = np.zeros(FRAME, np.float64)                      # what fed the predictor so far
    while len(y) < frames + 12:
        index = [bits.take(6) for _ in range(4)] + [16 + bits.take(5) for _ in range(8)]
        step = [(REFLECT[k] - r) / 4 for k, r in zip(index, rc)]
        line = np.concatenate((past, np.zeros(FRAME)))
        for i in range(4):
            lag, pitch, gain = bits.take(8), bits.take(4) / 15, gains[bits.take(6)]
            if narrow:
                shift, plain = bits.take(1), bits.take(1)
                x = _pulses(bits, index[0] < limit, 2)
                x = [0.0] * shift + x[:PART - shift]
                if not plain:
                    x, gain = _between(x, 1 - shift), gain * .5
            else:
                x = _pulses(bits, index[0] < limit, 1)
            at = FRAME + PART * i
            line[at:at + PART] = np.array(x) * gain + pitch * line[at - PART - lag:at - lag]
        past = line[FRAME:]
        feed, at = past.tolist(), 0
        for n in (12, 12, 12, FRAME - 36):
            rc = [r + s for r, s in zip(rc, step)]
            a, b, c, d, e, f, g, h, i, j, k, l = _predictor(rc)
            for x in feed[at:at + n]:
                y.append(x + a * y[-1] + b * y[-2] + c * y[-3] + d * y[-4] + e * y[-5] + f * y[-6] + g * y[-7] + h * y[-8] + i * y[-9]
                         + j * y[-10] + k * y[-11] + l * y[-12])
            at += n
            if not abs(y[-1]) < 1e7:
                raise FormatError("damaged speech")
    return np.clip(np.array(y[12:12 + frames]) / 32768, -1, 1).astype(np.float32)
