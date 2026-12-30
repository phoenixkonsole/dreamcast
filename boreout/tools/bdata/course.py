"""The driving line in the .sgd files of the player's disc: the last table, 80 bytes a record."""
import struct

import numpy as np

SIZE = 80


def nodes(data):
    """-> place n x 3, direction n x 2 (x, z), left and right edge in metres, distance from the start"""
    if data[:6] != b"SGDVER":
        raise ValueError("not a course file")
    n = struct.unpack_from(">27I", data, 8)[25]
    at = len(data) - n * SIZE
    if n < 8 or at < 0:
        raise ValueError("no driving line")
    f = np.frombuffer(data, ">f4", n * 20, at).reshape(n, 20).astype(np.float32)
    turn = np.array([-1, 1, 1], np.float32)                              # x the other way round, as in tracks.py
    return f[:, :3] * turn, f[:, [4, 6]] * turn[[0, 2]], f[:, 7], f[:, 11], f[:, 3]


def _floor(points, faces, x, y, z):
    """how far the nearest floor of a segment is above or below a place, None: there is none"""
    a, b, c = (points[faces[:, k]] for k in range(3))
    d = (b[:, 2] - c[:, 2]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 2] - c[:, 2])
    ok = np.abs(d) > 1e-4
    d = np.where(ok, d, 1)
    u = ((b[:, 2] - c[:, 2]) * (x - c[:, 0]) + (c[:, 0] - b[:, 0]) * (z - c[:, 2])) / d
    v = ((c[:, 2] - a[:, 2]) * (x - c[:, 0]) + (a[:, 0] - c[:, 0]) * (z - c[:, 2])) / d
    ok &= (u > -1e-3) & (v > -1e-3) & (u + v < 1.001)
    if not ok.any():
        return None
    return float(np.abs(u * a[:, 1] + v * b[:, 1] + (1 - u - v) * c[:, 1] - y)[ok].min())


def segments_under(place, segments):
    """index of the segment whose floor is nearest below each node; without a floor the one of the node before"""
    box = [(s.points.min(0) - 1, s.points.max(0) + 1) for s in segments]
    out, found = [], 0
    for x, y, z in place.tolist():
        best = None
        for i, s in enumerate(segments):
            lo, hi = box[i]
            if lo[0] <= x <= hi[0] and lo[2] <= z <= hi[2]:
                f = s.faces[(s.faces[:, :3] < len(s.points)).all(1)]
                h = _floor(s.points, f, x, y, z)
                if h is not None and (best is None or h < best[0]):
                    best = h, i
        found += best is not None
        out.append(best[1] if best else None)
    known = [i for i in out if i is not None]
    if not known:
        raise ValueError("the driving line is not on this track")
    last = known[-1]
    for i, v in enumerate(out):
        last = out[i] = last if v is None else v
    return out, found
