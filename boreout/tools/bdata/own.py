"""Cape Ledger, the coast road that comes with Boreout DC: course, scenery and pictures are made here, from nothing but numbers."""
import numpy as np

from .tracks import UNIT, Part, Segment

STEP, HALF, PER = 12.0, 7.5, 10           # metres between nodes, half the road, nodes a segment
BENDS = ((0, 0, 4), (260, -40, 5), (520, 60, 14), (640, 300, 26), (520, 520, 30), (300, 470, 18), (180, 640, 9),
         (-80, 720, 6), (-330, 600, 12), (-420, 340, 24), (-260, 180, 15), (-240, 20, 6))


def _curve():
    p = np.array(BENDS, float)
    n = len(p)
    t = np.linspace(0, n, 4000, endpoint=False)
    i, u = t.astype(int), (t % 1)[:, None]
    a, b, c, d = (p[(i + k) % n] for k in (-1, 0, 1, 2))
    q = .5 * (2 * b + (c - a) * u + (2 * a - 5 * b + 4 * c - d) * u ** 2 + (3 * b - a - 3 * c + d) * u ** 3)
    s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(np.r_[q, q[:1]], axis=0)[:, :2], axis=1))])
    m = int(s[-1] / STEP) // PER * PER
    at = np.arange(m) * s[-1] / m
    w = np.stack([np.interp(at, s, np.r_[q[:, k], q[0, k]]) for k in range(3)], 1)
    return np.stack([w[:, 0], w[:, 2], w[:, 1]], 1)


def _noise(rng, n, cells):
    g = rng.random((cells, cells))
    x = np.arange(n) * cells / n
    i, f = x.astype(int), x % 1
    f = f * f * (3 - 2 * f)
    r = lambda a, b: g[a % cells][:, b % cells]
    fy, fx = f[:, None], f[None]
    return (r(i, i) * (1 - fx) + r(i, i + 1) * fx) * (1 - fy) + (r(i + 1, i) * (1 - fx) + r(i + 1, i + 1) * fx) * fy


def pictures():
    rng, n = np.random.default_rng(19), 128
    y, x = np.mgrid[:n, :n]

    def of(rgb, amount, cells=(8, 32)):
        k = sum(_noise(rng, n, c) - .5 for c in cells)[..., None]
        p = np.clip(np.array(rgb) + k * amount, 0, 255)
        return np.dstack([p, np.full((n, n), 255)]).astype(np.uint8)
    road = of((84, 86, 92), 34)
    road[(np.abs(x - 64) < 2) & (y % 64 < 34)] = (232, 226, 206, 255)
    road[(np.abs(x - 7) < 2) | (np.abs(x - 120) < 2)] = (236, 190, 70, 255)
    wall = of((190, 186, 176), 26)
    wall[y < 10] = (206, 72, 48, 255)
    rock, grass, sea = of((150, 112, 84), 90), of((112, 130, 66), 60), of((40, 112, 138), 34)
    house = of((226, 210, 186), 18)
    house[(x % 32 > 9) & (x % 32 < 23) & (y % 43 > 11) & (y % 43 < 32)] = (54, 74, 92, 255)
    pine = np.zeros((n, n, 4), np.uint8)
    for k in range(4):
        top, low, wide = 6 + 24 * k, 44 + 24 * k, 14 + 11 * k
        pine[(y >= top) & (y < low) & (np.abs(x - 64) < (y - top) / (low - top) * wide)] = (34 + 9 * k, 82 + 7 * k, 58, 255)
    pine[(y >= 116) & (np.abs(x - 64) < 5)] = (92, 66, 48, 255)
    return {"road": road, "wall": wall, "rock": rock, "grass": grass, "sea": sea, "house": house, "pine": pine}


class _Maker:
    def __init__(self, at):
        self.at, self.v, self.uv, self.c, self.t, self.pts, self.faces = at, [], [], [], {}, [], []

    def quad(self, tex, a, b, c, d, uv, light=128, solid=0):
        """a b above c d"""
        i = len(self.v)
        self.v += [np.asarray(p, float) - self.at for p in (a, b, c, d)]
        self.uv += [(u * 1024, v * 1024) for u, v in uv]
        self.c += [(light, light, int(light * .96))] * 4
        self.t.setdefault(tex, []).extend([(i, i + 2, i + 1), (i + 1, i + 2, i + 3)])
        if solid:
            j = len(self.pts)
            self.pts += [np.asarray(p, float) for p in (a, b, c, d)]
            self.faces += [(j, j + 2, j + 1, solid), (j + 1, j + 2, j + 3, solid)]

    def segment(self):
        m = np.eye(4, 3, dtype=np.float32)
        m[3] = self.at
        parts = [Part(k, np.repeat(np.array(t)[:, :, None], 3, 2)) for k, t in self.t.items()]
        return Segment(np.rint(np.array(self.v) * UNIT).astype(np.float32), np.array(self.c, np.uint8), np.array(self.uv, np.float32), m, parts,
                       np.array(self.pts, np.float32), np.array(self.faces, np.int64))


def track():
    """-> segments, pictures, driving line: what pack.track takes"""
    p, rng = _curve(), np.random.default_rng(4)
    n = len(p)
    d = np.roll(p, -1, 0) - np.roll(p, 1, 0)
    d = d[:, [0, 2]] / np.linalg.norm(d[:, [0, 2]], axis=1)[:, None]
    side = np.stack([d[:, 1], np.zeros(n), -d[:, 0]], 1)            # to the right
    dist = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(p, axis=0)[:, [0, 2]], axis=1))])
    up, out = np.array([0, 1.0, 0]), []
    sq = ((0, 0), (1, 0), (0, 1), (1, 1))
    for s in range(0, n, PER):
        m = _Maker(p[s + PER // 2])
        for i in range(s, s + PER):
            j = (i + 1) % n
            at = lambda k, off, h=0.0: p[k] + side[k] * off + up * h
            m.quad("road", at(i, -HALF), at(i, HALF), at(j, -HALF), at(j, HALF), sq, 128, 1)
            for e in (-1, 1):                                       # kerb wall, then the land: rock up on the left, down to the sea on the right
                q = lambda a, b, c, f, tex, uv, l, solid=0: m.quad(tex, *((a, b, c, f) if e > 0 else (b, a, f, c)), uv, l, solid)
                q(at(i, e * HALF), at(i, e * (HALF + .4), .9), at(j, e * HALF), at(j, e * (HALF + .4), .9), "wall", ((0, 1), (0, 0), (2, 1), (2, 0)), 124, 1)
                if e < 0:
                    h = lambda k: 9 + 5 * np.sin(k * .7) + 3 * np.sin(k * 1.9)
                    q(at(i, -8, .9), at(i, -15, h(i)), at(j, -8, .9), at(j, -15, h(j)), "rock", ((0, 1), (0, 0), (1, 1), (1, 0)), 112)
                    q(at(i, -15, h(i)), at(i, -46, h(i) + 5), at(j, -15, h(j)), at(j, -46, h(j) + 5), "grass", ((0, 2), (0, 0), (1, 2), (1, 0)), 122)
                else:
                    sea = lambda k, off: np.array([*(p[k] + side[k] * off)])[[0, 1, 2]] * (1, 0, 1) - (0, 3, 0)
                    q(at(i, 8, .9), at(i, 19, -1), at(j, 8, .9), at(j, 19, -1), "grass", ((0, 1), (0, 0), (1, 1), (1, 0)), 126)
                    q(at(i, 19, -1), sea(i, 30), at(j, 19, -1), sea(j, 30), "rock", ((0, 1), (0, 0), (1, 1), (1, 0)), 104)
                    q(sea(i, 30), sea(i, 120), sea(j, 30), sea(j, 120), "sea", ((0, 4), (0, 0), (1, 4), (1, 0)), 128)
            if rng.random() < .55:
                c = at(i, 10 + 5 * rng.random(), -.3)
                w, t = 1.9 + rng.random(), 5 + 3 * rng.random()
                for a in (side[i], np.array([d[i, 0], 0, d[i, 1]])):
                    m.quad("pine", c - a * w + up * t, c + a * w + up * t, c - a * w, c + a * w, sq, 124)
            if i % 9 == 4:
                f, c, t = np.array([d[i, 0], 0, d[i, 1]]), at(i, -20, 11), 7.0
                k = [c + side[i] * a * 4 + f * b * 5 for a, b in ((1, -1), (1, 1), (-1, 1), (-1, -1))]
                for a in range(4):
                    b = (a + 1) % 4
                    m.quad("house", k[a] + up * t, k[b] + up * t, k[a] - up * 3, k[b] - up * 3, sq, 128 - 12 * a)
                m.quad("wall", k[0] + up * t, k[1] + up * t, k[3] + up * t, k[2] + up * t, ((0, .3), (1, .3), (0, 1), (1, 1)), 110)
        out.append(m.segment())
    line = p.astype(np.float32), d.astype(np.float32), np.full(n, -HALF + .3, np.float32), np.full(n, HALF - .3, np.float32), dist.astype(np.float32)
    return out, pictures(), line
