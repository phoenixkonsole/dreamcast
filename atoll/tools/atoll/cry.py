"""Reads the shape of the land from the level.pak of a PC game made with CryEngine 2. Only heights and the level of the sea.

(c) 2026 Pascal Papara. GPL v3.

level.pak is a ZIP; terrain/heightmap.dat in it, version 22:
  head      i32 version, size; i32 units, metres per unit, metres per sector, sectors per side; f32 scale, sea
  plants    u32 n, n * 332 bytes         names of shapes and how they grow; skipped
  shapes    u32 n, n * 260 bytes         skipped
  materials u32 n, n * 260 bytes         skipped
  tree      node, then its four children, down to the sectors:
            u32 version (5), 6 f32 box, u8 holes, f32 base, f32 step, u32 side, u32 surfaces,
            side * side u16 (the low four bits: surface), one f32 of error for every way to halve a sector, a byte for every surface
A sector holds side * side heights, columns first; flat ones hold fewer than there are units.
"""
from __future__ import annotations

import os
import struct
import zipfile
import zlib

import numpy as np

HEAD = struct.Struct("<6i2f")
NODE = struct.Struct("<I6fB2f2I")
BIGGEST = 256 << 20         # more than any level has


class FormatError(Exception):
    pass


def read_terrain(b: bytes):
    """-> heights in metres as [y, x] with one more than the units on a side, metres per unit, level of the sea"""
    try:
        return _read(b)[:3]
    except struct.error:
        raise FormatError("the terrain is cut off") from None


def _read(b, kinds=None):
    version, size, units, unit, sector, table, _, sea = HEAD.unpack_from(b)
    if version != 22:
        raise FormatError(f"terrain version {version} is unknown, 22 was expected")
    if not (0 < unit <= 64 and 64 <= units <= 8192 and units & (units - 1) == 0 and table > 0 and table & (table - 1) == 0
            and sector == units * unit // table and sector % unit == 0 and np.isfinite(sea)):
        raise FormatError("the measures of the terrain make no sense")
    at = HEAD.size
    for each in (332, 260, 260):
        at += 4 + each * struct.unpack_from("<I", b, at)[0]
        if at > len(b):
            raise FormatError("a table of the terrain is longer than the file")
    per, depth = units // table, table.bit_length() - 1
    errors = 4 * (per.bit_length() - 1)
    land = np.zeros((units + 1, units + 1), np.float32)

    def node(at, level):
        version, x0, y0, _, x1, y1, _, _, base, step, side, surfaces = NODE.unpack_from(b, at)
        if version != 5:
            raise FormatError(f"node version {version} at {at} is unknown, 5 was expected")
        at += NODE.size
        if side:
            if level != depth or side < 2 or side > per + 1 or per % (side - 1):
                raise FormatError(f"a sector with {side} heights a side at {at}")
            if at + 2 * side * side > len(b):
                raise FormatError("the terrain is cut off")
            if not all(np.isfinite((x0, y0, base, step))):
                raise FormatError("a sector without a place")
            h = np.frombuffer(b, "<u2", side * side, at).reshape(side, side).T * np.float32(step) + np.float32(base)
            x, y = int(x0) // unit, int(y0) // unit
            if not (0 <= x <= units - per and 0 <= y <= units - per):
                raise FormatError("a sector outside of the land")
            land[y:y + per + 1, x:x + per + 1] = _finer(h, per // (side - 1))
            if kinds is not None:                  # [units + 1, units + 1] u1: the number of what lies there
                own = np.frombuffer(b, "u1", surfaces, at + 2 * side * side + errors)
                k = np.frombuffer(b, "<u2", side * side, at).reshape(side, side).T & 15
                k = np.concatenate([own, np.full(16, 255, "u1")])[np.where(k < len(own), k, len(own))]
                f = per // (side - 1)
                kinds[y:y + per + 1, x:x + per + 1] = k[(np.arange(per + 1) + f // 2) // f][:, (np.arange(per + 1) + f // 2) // f]
            at += 2 * side * side
        at += errors + surfaces
        if level < depth:
            for _ in range(4):
                at = node(at, level + 1)
        return at
    at = node(at, 0)
    if not np.isfinite(land).all():
        raise FormatError("heights that are no numbers")
    return land, unit, float(sea), at


def _finer(h, k):
    if k == 1:
        return h
    n = (len(h) - 1) * k + 1
    at = np.arange(n) / k
    i = np.minimum(at.astype(int), len(h) - 2)
    f = (at - i).astype(np.float32)
    h = h[:, i] * (1 - f) + h[:, i + 1] * f
    return h[i] * (1 - f)[:, None] + h[i + 1] * f[:, None]


def find(place: str) -> list[tuple[str, str]]:
    """(name of the level, path) of all levels in a folder, or of the level.pak itself"""
    if os.path.isfile(place):
        return [(os.path.basename(os.path.dirname(os.path.abspath(place))), place)] if place.lower().endswith(".pak") else []
    out = []
    for folder, _, names in os.walk(place):
        out += [(os.path.basename(os.path.abspath(folder)), os.path.join(folder, n)) for n in names if n.lower() == "level.pak"]
    return sorted(out, key=lambda e: (e[0].lower(), e[1]))


def read_level(path: str):
    try:
        with zipfile.ZipFile(path) as z:
            for i in z.infolist():
                if i.filename.lower().replace("\\", "/") == "terrain/heightmap.dat":
                    if i.flag_bits & 1:
                        raise FormatError("the level is encrypted")
                    if i.file_size > BIGGEST:
                        raise FormatError("the terrain is too large")
                    return read_terrain(z.read(i))
    except (zipfile.BadZipFile, zlib.error, NotImplementedError, EOFError):
        raise FormatError("not a readable ZIP; levels of newer games are encrypted") from None
    raise FormatError("no terrain in it")
