"""fcv*.bin: movements of figures. (c) 2026 Pascal Papara, GPL v3.

One after another: u32 last frame, u32 curves, u32 frames, f32 frames in a second; each curve: u32 pieces, u32 kind (1 place, 2 angle in degrees),
f32 frame of each end (pieces + 1), then a b c d of each piece: a t^3 + b t^2 + c t + d, t frames since its start."""
import struct
from dataclasses import dataclass

import numpy as np


@dataclass
class Motion:
    at: int                     # words from the start of the file
    frames: int
    rate: float
    kinds: list
    curves: list                # (ends, pieces x 4)

    def sample(self, t):
        """all curves at frame t"""
        out = np.empty(len(self.curves))
        for i, (ends, c) in enumerate(self.curves):
            k = min(max(int(np.searchsorted(ends, t, "right")) - 1, 0), len(c) - 1)
            x = min(t, ends[-1]) - ends[k]
            out[i] = ((c[k][0] * x + c[k][1]) * x + c[k][2]) * x + c[k][3]
        return out


def one(data, p):
    last, n, frames, rate = struct.unpack_from("<3If", data, p)
    if not (0 < last < 5000 and 0 < n < 200 and rate in (30, 60)):
        raise ValueError("no movement here")
    start, kinds, curves = p, [], []
    p += 16
    for _ in range(n):
        pieces, kind = struct.unpack_from("<2I", data, p)
        if not 0 < pieces < 2000 or kind not in (1, 2):
            raise ValueError("unknown curve")
        ends = np.frombuffer(data, "<f4", pieces + 1, p + 8)
        c = np.frombuffer(data, "<f4", pieces * 4, p + 12 + 4 * pieces).reshape(-1, 4)
        if ends[0] != 0 or (np.diff(ends) <= 0).any():
            raise ValueError("frames out of order")
        kinds.append(kind)
        curves.append((ends, c))
        p += 12 + 20 * pieces
    return Motion(start // 4, last, rate, kinds, curves), p


def read(data):
    """all movements of a file"""
    out, p = [], 0
    while p + 16 <= len(data):
        try:
            m, p = one(data, p)
            out.append(m)
        except (ValueError, struct.error):
            p += 4
    return out
