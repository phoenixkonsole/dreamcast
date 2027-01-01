"""Where the camera stands and where a level leads the figures by itself. (c) 2026 Pascal Papara, GPL v3.

sNN_cam.bin: records of 39 numbers of 4 bytes, high end first: mode, blend, for whom, slot, shape of the space; f32 x 3 place, i32 x 3 turn (65536: once around), f32 x 3 size;
f32 x 3 A, i32 x 3 its turn, f32 x 3 B; A and B once more; u32 through walls, 0, f32 distance, height, distance, height. For whom: bits 0-2 who leads (fast, strong, flying), 8-12 which team, 0: all.
Loops: in the program: i16 1, u16 points, f32 length, u32 place of the points, u32 what goes on it; a point: i16 x 2 turn about x and z, f32 way to the next, f32 x 3 place.
Lists of their places, one for each level, end with 0. Rails are kept in the same way, but something else goes on them.

Snn.SHW, little end first: SHW1, u32 cameras, ways, points; then
  cameras  u8 mode, slot, who leads (bits: fast, flying, strong), shape (1 ball, 3 box, 4 cylinder), u8 blend, through walls, 2 x 0; f32 x 3 place, x 9 the axes of the space, x 3 size,
           x 3 A, B, A2, B2, x 4 distance, height, distance2, height2
  ways     u32 first point, points, f32 length, f32 1: a rail, 0: a loop
  points   f32 x 3 place, x 3 up, way from the first one"""
import math
import struct

import numpy as np

from . import objects

SIZE = 156
POINT = np.dtype([("turn", "<i2", 2), ("next", "<f4"), ("p", "<f4", 3)])
LIMIT = 0x1000000


def cameras(data):
    """for the first team, those that count more come first"""
    if len(data) % SIZE:
        raise ValueError("not a file of cameras")
    out = []
    for at in range(0, len(data), SIZE):
        w, f = struct.unpack_from(">39I", data, at), struct.unpack_from(">39f", data, at)
        i = struct.unpack_from(">39i", data, at)
        mode, blend, whom, slot, shape = w[:5]
        if not mode or not whom & 7 or (whom >> 8 & 31 and not whom >> 8 & 1) or shape not in (1, 3, 4):
            continue
        if not all(math.isfinite(f[k]) for k in (5, 6, 7, 11, 12, 13, *range(14, 17), *range(20, 26), *range(26, 29), *range(31, 35))):
            continue
        m = objects.rz(i[10]) @ objects.rx(i[8]) @ objects.ry(i[9])
        who = whom & 1 | (whom >> 2 & 1) << 1 | (whom >> 1 & 1) << 2
        out.append((slot, struct.pack("<6B2x", mode, min(slot, 255), who, shape, min(blend, 255), bool(w[29])) + struct.pack("<31f", *f[5:8], *m[:3, :3].ravel(), *f[11:14], *f[14:17], *f[20:23], *f[23:26], *f[26:29], *f[31:35])))
    return [r for _, r in sorted(out, key=lambda x: -x[0])]


def _sections(program):
    """[(address, size, place in the file)] of a program for Windows"""
    if program[:2] != b"MZ" or len(program) < 64:
        return []
    at = struct.unpack_from("<I", program, 60)[0]
    if program[at:at + 4] != b"PE\0\0":
        return []
    count, extra = struct.unpack_from("<H", program, at + 6)[0], struct.unpack_from("<H", program, at + 20)[0]
    base, = struct.unpack_from("<I", program, at + 52)
    out = []
    for i in range(min(count, 64)):
        size, address, stored, place = struct.unpack_from("<4I", program, at + 24 + extra + 40 * i + 8)
        out.append((base + address, min(size, stored) if size else stored, place))
    return out


def loops(program, ground):
    """the ways of the level with this ground: [(places, up, is it a rail)]. ground: corners, triangles, directions"""
    try:
        parts = _sections(program)
    except struct.error:
        return []

    def there(a):
        return next((a - v + p for v, n, p in parts if v <= a < v + n), None)

    def address(o):
        return next((o - p + v for v, n, p in parts if p <= o < p + n), None)
    u = np.frombuffer(program, "<u4", len(program) // 4)
    f = u.view("<f4")
    heads = {}
    with np.errstate(all="ignore"):
        good = (u[:-3] & 0xffff == 1) & (u[:-3] >> 16 >= 2) & (u[:-3] >> 16 < 2000) & (f[1:-2] > 20) & (f[1:-2] < 1e5)
        for i in np.flatnonzero(good).tolist():
            count, at = int(u[i] >> 16), there(int(u[i + 2]))
            if at is None or at + 20 * count > len(program):
                continue
            p = np.frombuffer(program, POINT, count, at)
            length = float(f[i + 1])
            if np.isfinite(p["p"]).all() and abs(np.linalg.norm(np.diff(p["p"], axis=0), axis=1).sum() / length - 1) < .05:
                heads[address(4 * i)] = int(u[i + 3]), p
    if not heads:
        return []
    best, run, loop, rail = [], [], *_sorts(heads.values())
    known = np.isin(u, np.array([a for a in heads if a], "u4"))
    for i in np.flatnonzero(known).tolist() + [None]:
        if run and i != run[-1] + 1:
            if run[-1] + 1 < len(u) and not u[run[-1] + 1]:
                got = [heads[int(u[k])] for k in run]
                got = [g for g in got if g[0] in (loop, rail)]
                on = [_lies(g[1]["p"][0], *ground) for g in got if g[0] == loop]
                near = [_over(g[1]["p"], *ground) for g in [g for g in got if g[0] == rail][:12]] if sum(on) >= .8 * len(on) and len(got) > len(best) else []
                if sum(on) >= .8 * len(on) and len(got) > len(best) and sum(near) >= .6 * len(near):
                    best = got
            run = []
        run.append(i)
    return [(g["p"].astype(float), _up(g), k == rail) for k, g in best]


def _sorts(heads):
    """what goes on loops: most of them turn over; and on rails: the most of the others"""
    over = {}
    for k, g in heads:
        over.setdefault(k, []).append(bool((_up(g)[:, 1] < 0).any()))
    loop = [k for k, v in over.items() if k and sum(v) > .7 * len(v)]
    loop = max(loop, key=lambda k: len(over[k]), default=None)
    rest = [k for k in over if k and k != loop]
    return loop, max(rest, key=lambda k: len(over[k]), default=None)


def _over(points, *ground):
    """a rail hangs over the ground or lies on it"""
    return any(_lies(points[i], *ground, 400) for i in {0, len(points) // 2, len(points) - 1})


def _lies(q, p, t, n, deep=20):
    """is there ground right under it"""
    a, b, c = (p[t[:, i]] for i in range(3))

    def side(a, b):
        return (b[:, 0] - a[:, 0]) * (q[2] - a[:, 2]) - (b[:, 2] - a[:, 2]) * (q[0] - a[:, 0])
    s = np.stack([side(a, b), side(b, c), side(c, a)])
    ok = ((s >= 0).all(0) | (s <= 0).all(0)) & (np.abs(n[:, 1]) > .3)
    if not ok.any():
        return False
    high = a[ok, 1] - ((q[0] - a[ok, 0]) * n[ok, 0] + (q[2] - a[ok, 2]) * n[ok, 2]) / n[ok, 1]
    return bool(((q[1] - high > -20) & (q[1] - high < deep)).any())


def _up(g):
    x, z = (g["turn"].astype(float) * math.pi / 32768).T
    up = np.stack([-np.sin(z) * np.cos(x), np.cos(z) * np.cos(x), np.sin(x)], 1)
    along = np.gradient(g["p"].astype(float), axis=0)
    along /= np.maximum(np.linalg.norm(along, axis=1), 1e-9)[:, None]
    up -= along * (up * along).sum(1)[:, None]
    return up / np.maximum(np.linalg.norm(up, axis=1), 1e-9)[:, None]


def write(cams, ways):
    head, body, first = b"", b"", 0
    for p, up, rail in ways:
        far = np.concatenate(([0], np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))))
        head += struct.pack("<2I2f", first, len(p), far[-1], float(rail))
        body += np.concatenate((p, up, far[:, None]), 1).astype("<f4").tobytes()
        first += len(p)
    return b"SHW1" + struct.pack("<3I", len(cams), len(ways), first) + b"".join(cams) + head + body
