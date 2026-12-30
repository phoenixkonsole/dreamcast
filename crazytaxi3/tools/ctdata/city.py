"""What moves in the city: figures' movements, lanes of the traffic, customers and where they want to go. (c) 2026 Pascal Papara, GPL v3.

MOVES.CTV: CTV1, u32 movements; each: u32 first frame, u16 frames, u16 frames in a second; then the frames: for each of the 15 parts of
  figure.PARTS s16 turn (x y z w, 32767 is 1) and s16 place (256: one unit). Their order is that of MOVES.
LANES.CTL: CTL1, u32 lanes, points; each lane: u32 first point, u16 points, u16 lanes that go on from its end, u16 which (4); then s16 x y z of the points.
FARES.CTF: CTF1, u32 customers, u32 zones of people, 0; each customer: f32 x y z, u8 look (+ 64, 128, 192: a group of 2, 3, 4), 11 u8 where to:
  3 near, 4 middle, 4 far (255: none), for a group 3 one after the other;
  GOALS places: f32 x y z (y -1e6: unknown); zones: f32 x y z radius; then the pictures of GOALS, 565 with VQ, 128 x 128."""
import struct

import numpy as np

from . import figure, motion, screen

# file, number: the dance in the selection and its end; at the wheel; sitting; into the taxi from its right and left, driver's jump; out to its right and left; on foot
MOVES = [("fcvsel.bin", 9), ("fcvsel.bin", 8)] + [("fcvdata.bin", n) for n in (
    0, 9, 178, 212, 199, 196, 146, 145, 99, 101, 105, 113, 153, 160, 129, 133)] + [("fcvdatalv.bin", n) for n in (0, 1, 2, 5)]
STEP = 20                                               # pictures in a second that are kept

GOALS = 40
# where the pictures of landmark_*.bin were taken; found by the signs and buildings on them, as no file of the demo tells it
PLACES = {1: (3565, 0, -9811), 3: (-376, 0, -13183), 4: (1554, 0, -8827), 5: (200, 0, -7780), 6: (1128, 0, -5324), 7: (-950, 0, -5400), 8: (3490, 0, -4900),
          9: (-700, 0, -3000), 10: (1541, 0, -500), 11: (-1035, 0, 600), 14: (11320, 60, -68), 15: (14056, 60, -1972), 16: (13550, 20, 2485),
          19: (15451, 10, 582), 21: (8555, 5, 2456), 22: (-5453, 60, -9000), 23: (-8770, 40, -8679), 25: (-12285, 50, -3909), 26: (-12282, 40, -3903),
          28: (-16872, -340, 3573), 29: (-15703, -900, 2464), 31: (6804, -900, 10180), 32: (2421, 450, 10954), 34: (-3148, -900, 12866),
          35: (-2969, 500, 11185), 36: (-6153, 420, 9539), 37: (-11533, -20, -6273), 38: (-10582, 450, 6291), 39: (800, 0, -2200)}


def quaternion(m):
    x, y, z = m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1]
    d = np.diag(m)
    q = np.array([x, y, z, 1 + d.sum()])
    if q[3] < .5:                                       # close to half a turn: from the longest column instead
        k = int(np.argmax(d))
        a, b = (k + 1) % 3, (k + 2) % 3
        q = np.zeros(4)
        q[k], q[a], q[b], q[3] = 1 + d[k] - d[a] - d[b], m[a, k] + m[k, a], m[b, k] + m[k, b], m[b, a] - m[a, b]
    return q / np.linalg.norm(q)


def moves(files):
    have = {n: motion.read(files[n]) for n in {f for f, _ in MOVES}}
    head, body, at = [], [], 0
    for name, n in MOVES:
        m = have[name][n]
        rate = 30 if m.frames < 45 else STEP
        times = np.arange(int(m.frames / m.rate * rate) + 1) * m.rate / rate
        out = np.zeros((len(times), len(figure.PARTS), 7), "<i2")
        old = None
        for i, t in enumerate(times):
            bones = figure.pose(m.sample(t))
            q = np.array([quaternion(b) for b, _ in bones])
            if old is not None:
                q[(q * old).sum(1) < 0] *= -1
            old = q
            out[i, :, :4] = np.rint(q * 32767)
            out[i, :, 4:] = np.rint(np.clip(np.array([p for _, p in bones]) * 256, -32767, 32767))
        head.append(struct.pack("<I2H", at, len(times), rate))
        body.append(out.tobytes())
        at += len(times)
    return b"CTV1" + struct.pack("<I", len(head)) + b"".join(head + body)


def splines(data):
    """rows of places, each followed by how many it had"""
    u = np.frombuffer(data, "<u4")
    f, i, out = u.view("<f4"), 0, []
    while i < len(u):
        while i < len(u) and u[i] == 0xeeeeeeee:
            i += 1
        k = i + 3
        while k < len(u) and u[k] != (k - i) // 3:
            k += 3
        if k >= len(u):
            break
        out.append(f[i:k].reshape(-1, 3))
        i = k + 1
    return out


def roads(data):
    """the lanes for cars: places 30 units apart; the long closed ones are rails"""
    out = []
    for p in splines(data):
        if len(p) < 8:
            continue
        gap = np.median(np.linalg.norm(np.diff(p, axis=0), axis=1))
        if 29 < gap < 31 and not (len(p) > 500 and np.linalg.norm(p[0] - p[-1]) < 60):
            out.append(p)
    return out


def lanes(data):
    rows = roads(data)
    ends = [(p[0], p[3] - p[0], p[-1], p[-1] - p[-4]) for p in rows]
    head, body, at = [], [], 0
    for i, p in enumerate(rows):
        _, _, end, way = ends[i]
        way = way / np.linalg.norm(way)
        follow = []
        for j, (start, there, _, _) in enumerate(ends):
            gap, there = start - end, there / np.linalg.norm(there)
            far = np.linalg.norm(gap)
            if far < 5:
                follow.append((0, j))
            elif far < 1100 and abs(gap[1]) < 60 and gap @ way > .25 * far and there @ way > -.3 and there @ gap > .2 * far:
                follow.append((far * (2 - there @ way), j))     # rather straight on
        follow = [j for _, j in sorted(follow)[:4]]
        keep = np.unique(np.append(np.arange(0, len(p), 4), len(p) - 1))
        head.append(struct.pack("<I6H", at, len(keep), len(follow), *(follow + [0] * 4)[:4]))
        body.append(np.rint(p[keep]).astype("<i2").tobytes())
        at += len(keep)
    return b"CTL1" + struct.pack("<2I", len(head), at) + b"".join(head + body)


def picture(data):
    """DXT1, 128 x 128, bottom row first"""
    b = np.frombuffer(data, "u1", 8192).reshape(-1, 8)
    c = b[:, :4].copy().view("<u2").astype(int)
    ends = np.stack(((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31), 2)
    one, two, four = ends[:, 0], ends[:, 1], (c[:, 0] > c[:, 1])[:, None]
    all4 = np.stack((one, two, np.where(four, (2 * one + two) // 3, (one + two) // 2), np.where(four, (one + 2 * two) // 3, 0)), 1)
    bits = b[:, 4:].copy().view("<u4")
    which = (bits >> np.arange(0, 32, 2).astype("<u4") & 3).astype(int)
    p = all4[np.arange(len(b))[:, None], which].reshape(32, 32, 4, 4, 3)
    return p.transpose(0, 2, 1, 3, 4).reshape(128, 128, 3)[::-1].astype("u1")


def fares(customers, zones, pictures, spline, groups=b""):
    r = np.frombuffer(customers, "u1").reshape(-1, 28)
    where = r[:, :12].copy().view("<f4")
    road = np.concatenate(roads(spline))
    goals = np.full((GOALS, 3), -1e6, "<f4")
    for k, p in PLACES.items():
        goals[k] = road[np.argmin(((road - p) ** 2 * (1, 4, 1)).sum(1))]
    out = []
    for p, b in zip(where, r[:, 12:]):
        if b[0] == 255 or not np.isfinite(p).all() or np.abs(p).max() > 3e4 or not p.any():
            continue
        to = np.concatenate((b[1:4], b[5:9], b[9:13]))
        to = np.array([k if k in PLACES and np.linalg.norm(goals[k] - p) > 800 else 255 for k in to], "u1")
        if (to < 255).any():
            out.append(p.astype("<f4").tobytes() + bytes([b[0] & 63]) + to.tobytes())
    r = np.frombuffer(groups, "u1").reshape(-1, 28)
    for p, b in zip(r[:, :12].copy().view("<f4"), r[:, 12:]):
        if b[0] == 255 or not np.isfinite(p).all() or np.abs(p).max() > 3e4 or not p.any():
            continue
        to = list(dict.fromkeys(int(k) for k in b[1:4] if k in PLACES and np.linalg.norm(goals[k] - p) > 800))
        if len(to) > 1:                                 # 1 to 3 more than one: a guess that agrees with the two signs seen in the demo
            out.append(p.astype("<f4").tobytes() + bytes([(b[0] + 1) % 3 + 1 << 6 | b[0] & 63] + (to + [255] * 11)[:11]))
    u = np.frombuffer(zones, "<u4")
    first = int(u[:384][u[:384] > 0].min()) // 4
    count = (int(u[:384].max()) // 4 - first) // 6 + 1
    z = np.frombuffer(zones, "<f4", count * 6, first * 4).reshape(-1, 6)[:, :4]
    z = z[np.isfinite(z).all(1) & (z[:, 3] > 1) & (z[:, 3] < 500)]
    size = len(pictures) // GOALS
    art = [screen.tex.encode(picture(pictures[k * size:(k + 1) * size]), mip=False, holes=False)[0] for k in range(GOALS)]
    return b"CTF1" + struct.pack("<3I", len(out), len(z), 0) + b"".join(out) + goals.tobytes() + z.astype("<f4").tobytes() + b"".join(art)
