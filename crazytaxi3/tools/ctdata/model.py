"""bankNN.mdl: corners and rows of triangles. (c) 2026 Pascal Papara, GPL v3.

GXMD, u16 buffers, u16 meshes; each buffer: u16 corners, 0xdd00, u8 words per corner, u8 flags, u16.
Each mesh: u32 number << 12 | 1, u16 parts, u16 shadow bodies, 7 floats of its box, then the parts."""
import struct
from dataclasses import dataclass, replace

import numpy as np

NORMAL, COLOUR, WEIGHT, UV1, UV2 = 2, 4, 8, 16, 32


@dataclass
class Part:
    box: tuple                  # middle x y z, radius, half size x y z
    state: tuple                # nine words; 3 and 4 are colours, red in the highest byte
    textures: list              # numbers in bankNN.art
    buffer: int
    tris: np.ndarray
    lit: bool                   # else each corner has its colour
    how: list                   # for each texture: how it meets the light: +, times and its strength, or over: it covers the one before where its alpha says so
    ways: list                  # for each texture: bits 0, 1 repeated in u, v; 2, 3 mirrored; 4, 5 only its edge goes on; 6: it is a mirrored ball
    second: bool = False        # its picture goes by the second place, no light changes it


@dataclass
class Mesh:
    box: tuple
    parts: list


def layers(part):
    """one that covers another as a part of its own: solid or with holes"""
    if len(part.how) != 2 or part.how[1][0] != "over":
        return [part]
    one, two = (replace(part, textures=part.textures[k:k + 1], how=[("*", 1)], ways=part.ways[k:k + 1]) for k in (0, 1))
    two.second, two.lit, two.state = True, False, (0x47f0504, *part.state[1:])
    return [one, two]


def triangles(kind, row):
    """kind 2: single ones, 3: a row"""
    row = np.asarray(row, int)
    if kind == 2:
        t = row[:len(row) // 3 * 3].reshape(-1, 3)
    elif len(row) < 3:
        return np.zeros((0, 3), int)
    else:
        t = np.stack((row[:-2], row[1:-1], row[2:]), 1)
        t[1::2] = t[1::2][:, [1, 0, 2]]
    return t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]


class Bank:
    def __init__(self, data):
        self.data, self.buffers, self.meshes = data, [], []
        try:
            self._read()
        except (struct.error, IndexError) as e:
            raise ValueError(f"the model file is cut off: {e}") from None

    def _read(self):
        d = self.data
        if d[:4] != b"GXMD":
            raise ValueError("not a model file")
        buffers, meshes = struct.unpack_from("<HH", d, 4)
        p = 8
        for _ in range(buffers):
            n, mark, words, flags = struct.unpack_from("<HHBB", d, p)
            if mark != 0xdd00 or words < 3 or p + 8 + n * words * 4 > len(d):
                raise ValueError("unknown corners in the model file")
            self.buffers.append((p + 8, n, words, flags))
            p += 8 + n * words * 4
        for _ in range(meshes):
            _, parts, bodies = struct.unpack_from("<IHH", d, p)
            mesh = Mesh(struct.unpack_from("<7f", d, p + 8), [])
            p += 36
            for _ in range(parts):
                part, p = self._part(p)
                mesh.parts.extend(layers(part))
            for _ in range(bodies):             # for shadows, not used
                mark, = struct.unpack_from("<I", d, p)
                if mark >> 16 != 0xcd00:
                    raise ValueError("unknown shadow in the model file")
                p += 8 + 24 * (mark & 0xffff)
            self.meshes.append(mesh)

    def _part(self, p):
        d = self.data
        mark, *box = struct.unpack_from("<I7f", d, p)
        if mark >> 16 != 0xcc00:
            raise ValueError("unknown part in the model file")
        state, textures, ways = struct.unpack_from("<9I", d, p + 32), [], []
        how = []
        p += 68
        while True:                             # stages of textures, then the triangles
            word, = struct.unpack_from("<I", d, p)
            if word >> 28 in (2, 3):
                break
            if word >> 31:
                textures.append(word & 0xfff)
                ways.append(word >> 21 & 63 | word >> 24 & 64)
                meets, = struct.unpack_from("<I", d, p + 12)
                how.append(("over" if meets & 255 == 16 else "+" if meets & 15 == 3 else "*", {0: 1, 1: 1, 2: 2}.get(meets >> 12 & 15, 1)))
            p += 16 if word >> 31 else 12
        n, = struct.unpack_from("<I", d, p + 4)
        row = struct.unpack_from(f"<{n}H", d, p + 8)
        buffer = word & 0xfff
        if buffer >= len(self.buffers) or n and max(row) >= self.buffers[buffer][1]:
            raise ValueError("a triangle without corners in the model file")
        return Part(tuple(box), state, textures, buffer, triangles(word >> 28, row), bool(mark & 2), how, ways), p + 8 + (2 * n + 3) // 4 * 4

    def corners(self, i):
        """places, first and second place in the picture (or None), colours (or None)"""
        at, n, words, flags = self.buffers[i]
        f = np.frombuffer(self.data, "<f4", n * words, at).reshape(n, words)
        used = 3 + bool(flags & NORMAL) + bool(flags & COLOUR) + 2 * bool(flags & UV1) + 2 * bool(flags & UV2)
        o = 3 + max(0, words - used) + bool(flags & NORMAL)
        colour = None
        if flags & COLOUR:
            colour, o = f.view("<u4")[:, o], o + 1
        uv1 = f[:, o:o + 2] if flags & UV1 else None
        o += 2 * bool(flags & UV1)
        return f[:, :3], uv1, f[:, o:o + 2] if flags & UV2 else None, colour

    def normals(self, i):
        """x y z of 11, 11 and 10 bits from the lowest up; None: the buffer has none"""
        at, n, words, flags = self.buffers[i]
        if not flags & NORMAL:
            return None
        used = 4 + bool(flags & COLOUR) + 2 * bool(flags & UV1) + 2 * bool(flags & UV2)
        w = np.frombuffer(self.data, "<i4", n * words, at).reshape(n, words)[:, 3 + max(0, words - used)]
        return np.stack((w << 21 >> 21, w << 10 >> 21, w >> 22), 1) / (1023, 1023, 511)
