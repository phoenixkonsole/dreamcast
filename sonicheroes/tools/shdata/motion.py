"""Motions as the Dreamcast takes them. (c) 2026 Pascal Papara, GPL v3.

name.SHN, little end first: SHN1, u32 motions, tracks, keys; then
  motions  char name[24], f32 seconds, u32 bones (or shapes), u32 first track, f32 size of the places, u32 kind (0: bones, 1: shapes), u32 0
  tracks   for each bone or shape: u32 first key, u32 keys; the first key of a track is at 0, the last at the end
  keys     u16 time (65535: the end), s16 turn x y z w (32767: 1), s16 place x y z (32767: the size of the places);
           shapes: the first s16 says how much (32767: the size)
A turn and a place are those of a bone in the one above it. Between two keys: turns along the shortest way, places in a line."""
import struct

import numpy as np

KEY = [("t", "<u2"), ("q", "<i2", 4), ("p", "<i2", 3)]


def _whole(x):
    return np.rint(np.clip(x, -1, 1) * 32767)


def bones(m):
    """(kind, seconds, size, keys of each bone) of a rw.Motion"""
    length = max(m.length, 1e-3)
    size, out = max(max(float(np.abs(p).max()) for _, _, p in m.keys), 1e-3), []
    for t, q, p in m.keys:
        k = np.zeros(len(t), KEY)
        k["t"] = np.rint(np.clip(t / length, 0, 1) * 65535)
        k["q"] = _whole(q / np.maximum(np.linalg.norm(q, axis=1), 1e-9)[:, None])
        k["p"] = _whole(p / size)
        out.append(k)
    return 0, length, size, out


def shapes(tracks):
    """the same of what rw.change() gives"""
    length = max(sum(s for _, _, s in t) for t in tracks)
    size, out = max(max(abs(v) for a, b, _ in t for v in (a, b)) for t in tracks) or 1, []
    for t in tracks:
        k, at = [], 0
        for a, b, s in t:
            k += [(at, a), (at + s, b)]
            at += s
        k = [x for i, x in enumerate(k) if not i or x != k[i - 1]]
        r = np.zeros(len(k), KEY)
        r["t"] = [round(min(x / length, 1) * 65535) for x, _ in k]
        r["q"][:, 0] = _whole(np.array([v for _, v in k]) / size)
        out.append(r)
    return 1, length, size, out


def write(motions):
    """motions: [(name, what bones() or shapes() gives)]"""
    heads, tracks, keys, nt, nk = [], [], [], 0, 0
    for name, (kind, length, size, own) in motions:
        heads.append(struct.pack("<24sf2If2I", name.encode("ascii", "replace")[:23], length, len(own), nt, size, kind, 0))
        for k in own:
            tracks.append(struct.pack("<2I", nk, len(k)))
            keys.append(k.tobytes())
            nk += len(k)
        nt += len(own)
    return b"SHN1" + struct.pack("<3I", len(heads), nt, nk) + b"".join(heads + tracks + keys)
