"""What moves in the city: figures' movements, lanes of the traffic, customers and where they want to go. (c) 2026 Pascal Papara, GPL v3.

MOVES.CTV: CTV1, u32 movements; each: u32 first frame, u16 frames, u16 frames in a second; then the frames: for each of the 15 parts of
  figure.PARTS s16 turn (x y z w, 32767 is 1) and s16 place (256: one unit). Their order is that of MOVES.
LANES.CTL: CTL2, u32 lanes, points, places; places where cars may be parked: f32 x y z direction; each lane: u32 first point, u16 points, u16 lanes that go on from its end, u16 which (4); then s16 x y z of the points.
FARES.CTF: CTF2, u32 customers, u32 zones of people, u32 corners; each customer: f32 x y z, u32 cents for each of 3 choices (2.5 for each unit of way), u8 look, u8 1: a group that
  makes a tour, 3 x 4 u8 where to (255: none; a tour goes to all of its choice, one after the other), u16 0;
  GOALS places: f32 x y z reach; GOALS u8 corners of the ground of each; corners: f32 x y z; zones: f32 x y z radius; then the pictures of GOALS, 565 with VQ, 128 x 128."""
import heapq
import struct

import numpy as np

from . import figure, motion, screen

# file, number: the dance in the selection and its end; at the wheel; sitting; into the taxi from its right and left, driver's jump; out to its right and left; on foot
MOVES = [("fcvsel.bin", 9), ("fcvsel.bin", 8)] + [("fcvdata.bin", n) for n in (
    0, 9, 178, 212, 199, 196, 146, 145, 99, 101, 105, 113, 153, 160, 129, 133)] + [("fcvdatalv.bin", n) for n in (0, 1, 2, 5)]
STEP = 20                                               # pictures in a second that are kept

GOALS = 40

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


def parked(data):
    """x y z and direction of each place; the file has 48 heads of groups, then what follows them, 0xffff at the end"""
    rows = [struct.unpack_from("<3f2H", data, i) for i in range(0, len(data) - 15, 16)]
    out, seen = [], set()
    for i in range(min(48, len(rows))):
        while any(rows[i]) and i not in seen:
            seen.add(i)
            out.append((*rows[i][:3], rows[i][3] / 65536 * 2 * np.pi))
            if rows[i][4] >= len(rows):
                break
            i = rows[i][4]
    return np.array(out, "<f4")


class Ways:
    """how far it is along the roads, by the wide lines of the file for the lanes (places 300 apart), each joined to what lies near its ends"""
    JOIN = 850

    def __init__(self, data):
        lines = [p.astype(float) for p in splines(data) if len(p) > 2 and 150 < np.median(np.linalg.norm(np.diff(p, axis=0), axis=1))]
        lines = lines[max((i + 1 for i, p in enumerate(lines) if np.median(np.linalg.norm(np.diff(p, axis=0), axis=1)) > 340), default=0):]     # the first are ways of planes and the like
        self.p = np.concatenate(lines)
        self.next = [[] for _ in self.p]
        self.pieces, at = [], 0
        for p in lines:
            for i in range(len(p) - 1):
                self._join(at + i, at + i + 1)
                self.pieces.append(at + i)
            own = np.zeros(len(self.p), bool)
            own[at:at + len(p)] = True
            for end in (at, at + len(p) - 1):
                for j in np.flatnonzero((np.linalg.norm(self.p - self.p[end], axis=1) < self.JOIN) & ~own):
                    self._join(end, int(j))
            at += len(p)
        self.pieces = np.array(self.pieces)

    def _join(self, i, j):
        far = float(np.linalg.norm(self.p[i] - self.p[j]))
        self.next[i].append((far, j))
        self.next[j].append((far, i))

    def on(self, place):
        """the two places of a line beside it and how far along the line to each"""
        a, b = self.p[self.pieces], self.p[self.pieces + 1]
        way = b - a
        part = np.clip(((place - a) * way).sum(1) / (way ** 2).sum(1), 0, 1)
        k = int(np.linalg.norm(a + way * part[:, None] - place, axis=1).argmin())
        far = float(np.linalg.norm(way[k]))
        return (int(self.pieces[k]), part[k] * far), (int(self.pieces[k]) + 1, (1 - part[k]) * far)

    def field(self, place):
        """how far from there to each place of the lines"""
        out, heap = np.full(len(self.p), np.inf), []
        for i, far in self.on(place):
            out[i] = far
            heapq.heappush(heap, (far, i))
        while heap:
            far, i = heapq.heappop(heap)
            if far > out[i]:
                continue
            for more, j in self.next[i]:
                if far + more < out[j]:
                    out[j] = far + more
                    heapq.heappush(heap, (far + more, j))
        return out

    def far(self, place, field, to):
        """never less than straight on"""
        return max(float(np.linalg.norm(np.subtract(place, to))), min(field[i] + far for i, far in self.on(place)))


def lanes(data, cars):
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
    cars = parked(cars)
    return b"CTL2" + struct.pack("<3I", len(head), at, len(cars)) + cars.tobytes() + b"".join(head + body)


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


def fares(customers, zones, pictures, ways, grounds):
    """ways: Ways; grounds: the corners of each goal. The demo works out the ways by itself, those here are off by a tenth as a rule"""
    middle = [g.mean(0) for g in grounds]
    reach = [1.2 * np.linalg.norm(g - m, axis=1).max() for g, m in zip(grounds, middle)]
    fields = [ways.field(m) for m in middle]
    r = np.frombuffer(customers, "u1").reshape(-1, 28)
    out = []
    for p, b in zip(r[:, :12].copy().view("<f4"), r[:, 12:].astype(int)):
        if b[0] == 255 or not np.isfinite(p).all() or np.abs(p).max() > 3e4 or not p.any():
            continue
        tour = int(b[4] != 255)                         # else one guest with three places to choose from
        to = [[int(k) if (b[14] | b[15] << 8) >> 4 * n + i & 1 and k < GOALS else 255 for i, k in enumerate(b[4 * n + 1:4 * n + 5])] for n in range(3)]
        to = [[k for k in x if k != 255] for x in to] if tour else [[k][:k != 255] for k in to[0][:3]]
        cents = []
        for x in to:
            stops = [p, *(middle[k] for k in x)]
            cents.append(int(2.5 * sum(ways.far(a, fields[k], middle[k]) for a, k in zip(stops, x))))
        if any(to):
            out.append(struct.pack("<3f3I2B", *p, *cents, b[0], tour) + b"".join(bytes(x + [255] * (4 - len(x))) for x in to) + bytes(2))
    u = np.frombuffer(zones, "<u4")
    first = int(u[:384][u[:384] > 0].min()) // 4
    count = (int(u[:384].max()) // 4 - first) // 6 + 1
    z = np.frombuffer(zones, "<f4", count * 6, first * 4).reshape(-1, 6)[:, :4]
    z = z[np.isfinite(z).all(1) & (z[:, 3] > 1) & (z[:, 3] < 500)]
    size = len(pictures) // GOALS
    art = [screen.tex.encode(picture(pictures[k * size:(k + 1) * size]), mip=False, holes=False)[0] for k in range(GOALS)]
    return b"CTF2" + struct.pack("<3I", len(out), len(z), sum(map(len, grounds))) + b"".join(out) + np.array([(*m, r) for m, r in zip(middle, reach)], "<f4").tobytes() \
        + bytes(map(len, grounds)) + np.concatenate(grounds).astype("<f4").tobytes() + z.astype("<f4").tobytes() + b"".join(art)
