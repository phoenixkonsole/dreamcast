"""Where one can walk: places one metre apart, and for every goal the way from everywhere.

NODE  x, y, z (s16, metres * 64), links u8 (bit = direction), 0
CELL  first node of the column, sorted; the columns lie in a grid, see WAYS
GOAL  a byte for every node and goal: direction 0..7, 255 without a way
WAYS  x0, y0, columns, rows, nodes, goals (s16)

The same four tables with an R in front (RWAY, RNOD, RCEL, RGOA) are for vehicles.

Directions: 0 = +x, then to the left in steps of 45 degrees.
"""
import struct

import numpy as np

from . import w3d

FINE = 0.25         # the grid that walls are drawn into
HALF = 0.5
STEP, HEAD, WIDE = 0.65, 1.75, 0.38
WAY = [(1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1), (0, -1), (1, -1)]


def _spread(a, b, c, distance):
    """points on triangles, not further apart than this"""
    size = np.maximum.reduce([np.linalg.norm(b - a, axis=1), np.linalg.norm(c - a, axis=1), np.linalg.norm(c - b, axis=1)])
    n = np.maximum(np.ceil(size / distance).astype(int), 1)
    for k in np.unique(n):
        chosen = np.nonzero(n == k)[0]
        u, v = np.meshgrid(np.arange(k + 1), np.arange(k + 1))
        keep = u + v <= k
        u, v = u[keep] / k, v[keep] / k
        for part in np.array_split(chosen, max(1, len(chosen) * len(u) // 2000000)):
            p = a[part, None] + u[None, :, None] * (b - a)[part, None] + v[None, :, None] * (c - a)[part, None]
            yield np.repeat(part, len(u)), p.reshape(-1, 3)


class Ground:
    def __init__(self, corners, faces, low, high):
        self.low, self.size = np.array(low, float), np.ceil((np.array(high) - low) / FINE).astype(int) + 1
        a, b, c = (corners[faces[:, i]] for i in range(3))
        n = np.cross(b - a, c - a)
        self.up = n[:, 2] / np.maximum(np.linalg.norm(n, axis=1), 1e-9)
        self.full = np.zeros(self.size, bool)       # something solid is here
        for _, p in _spread(a, b, c, FINE * .9):
            q = np.floor((p - self.low) / FINE).astype(int)
            q = q[((q >= 0) & (q < self.size)).all(1)]
            self.full[q[:, 0], q[:, 1], q[:, 2]] = True
        self.floors(a, b, c)

    def floors(self, a, b, c):
        """heights of the ground above the points of the half metre grid"""
        found = []
        shape = (self.size[:2] * FINE / HALF).astype(int)
        for i in np.nonzero(self.up > .7)[0]:
            p, q, r = a[i], b[i], c[i]
            lo = np.maximum(np.ceil((np.minimum.reduce([p, q, r])[:2] - self.low[:2]) / HALF - .5), 0).astype(int)
            hi = np.minimum(np.floor((np.maximum.reduce([p, q, r])[:2] - self.low[:2]) / HALF - .5), shape - 1).astype(int)
            if (hi < lo).any():
                continue
            x, y = np.meshgrid(np.arange(lo[0], hi[0] + 1), np.arange(lo[1], hi[1] + 1), indexing="ij")
            px, py = self.low[0] + (x + .5) * HALF, self.low[1] + (y + .5) * HALF
            d = (q[0] - p[0]) * (r[1] - p[1]) - (r[0] - p[0]) * (q[1] - p[1])
            if abs(d) < 1e-9:
                continue
            u = ((px - p[0]) * (r[1] - p[1]) - (r[0] - p[0]) * (py - p[1])) / d
            v = ((q[0] - p[0]) * (py - p[1]) - (px - p[0]) * (q[1] - p[1])) / d
            inside = (u >= -1e-4) & (v >= -1e-4) & (u + v <= 1.0001)
            z = p[2] + u * (q[2] - p[2]) + v * (r[2] - p[2])
            found.append(np.stack([x[inside], y[inside], z[inside]], 1))
        f = np.concatenate(found)
        f = f[np.lexsort((-f[:, 2], f[:, 1], f[:, 0]))]
        same = (f[1:, 0] == f[:-1, 0]) & (f[1:, 1] == f[:-1, 1]) & (f[:-1, 2] - f[1:, 2] < .3)
        self.half = f[np.concatenate([[True], ~same])]

    def clear(self, x, y, z, wide=WIDE, head=HEAD):
        """room for somebody with the feet here?"""
        ok = np.ones(len(x), bool)
        for dx, dy in [(0, 0)] + [(wide * np.cos(t), wide * np.sin(t)) for t in np.arange(8) * np.pi / 4]:
            i = np.floor((x + dx - self.low[0]) / FINE).astype(int).clip(0, self.size[0] - 1)
            j = np.floor((y + dy - self.low[1]) / FINE).astype(int).clip(0, self.size[1] - 1)
            for h in np.arange(STEP + .1, head, FINE):
                k = np.floor((z + h - self.low[2]) / FINE).astype(int).clip(0, self.size[2] - 1)
                ok &= ~self.full[i, j, k]
        return ok


    def even(self, h, among, wide):
        """is there free ground at about the same height within this distance?"""
        i, j, z = h[:, 0].astype(int), h[:, 1].astype(int), h[:, 2]
        n = int(np.ceil(wide / HALF))
        shape = (i.max() + 2 * n + 2, j.max() + 2 * n + 2)
        a, b, c = i[among] + n, j[among] + n, z[among]
        order = np.lexsort((c, b, a))
        a, b, c = a[order], b[order], c[order]
        level = np.arange(len(a)) - np.maximum.accumulate(np.where(np.r_[True, (a[1:] != a[:-1]) | (b[1:] != b[:-1])], np.arange(len(a)), 0))
        grid = np.full((*shape, level.max() + 1), np.inf)
        grid[a, b, level] = c
        ok = among.copy()
        for dx in range(-n, n + 1):
            for dy in range(-n, n + 1):
                far = np.hypot(dx, dy) * HALF
                if far <= wide:
                    ok &= (np.abs(grid[i + n + dx, j + n + dy] - z[:, None]) < .35 + .5 * far).any(1)
        return ok


def ground(corners, faces):
    low = np.array([*np.floor(np.minimum(corners[faces].reshape(-1, 3).min(0), 0))[:2].clip(-320), -40.0])
    high = np.array([*corners[faces].reshape(-1, 3).max(0)[:2].clip(None, 320), 45.0])
    return Ground(corners, faces, low, high)


def build(ground, starts, goals, tables, tags=("WAYS", "NODE", "CELL", "GOAL"), ride=False):
    low, h = ground.low.copy(), ground.half
    x, y, z = low[0] + (h[:, 0] + .5) * HALF, low[1] + (h[:, 1] + .5) * HALF, h[:, 2]
    if ride:
        ok = ground.even(h, ground.clear(x, y, z, .25, 2.5), 2.1)
        room = sum(ground.even(h, ok, w).astype(int) for w in (.8, 1.5, 2.5))[ok]
        x, y, z = x[ok], y[ok], z[ok]
    else:
        ok = ground.clear(x, y, z)
        x, y, z = x[ok], y[ok], z[ok]
        room = sum(ground.clear(x, y, z, w).astype(int) for w in (.6, .9, 1.3))
    # the best place of every square metre and floor
    cx, cy = np.floor(x - low[0]).astype(int), np.floor(y - low[1]).astype(int)
    order = np.lexsort((-room, np.round(z / 1.2), cy, cx))
    k = np.stack([cx, cy, np.round(z / 1.2)], 1)[order]
    first = np.concatenate([[True], (k[1:] != k[:-1]).any(1)])
    pick = order[first]
    x, y, z, cx, cy = x[pick], y[pick], z[pick], cx[pick], cy[pick]
    room = room[pick]
    wide, deep = cx.max() + 1, cy.max() + 1
    column = {}
    for i, c in enumerate(zip(cx.tolist(), cy.tolist())):
        column.setdefault(c, []).append(i)
    # links
    source, target, way = [], [], []
    for w, (dx, dy) in enumerate(WAY):
        for (i, j), here in column.items():
            for b in column.get((i + dx, j + dy), ()):
                for a in here:
                    d = z[b] - z[a]
                    if (-1 if ride else -2.5) < d < (.9 if ride else 1.1):
                        source.append(a); target.append(b); way.append(w)
    source, target, way = map(np.array, (source, target, way))
    good = np.ones(len(source), bool)
    before = z[source]
    where = {}
    hz = {}
    for i, j, q in ground.half:
        hz.setdefault((int(i), int(j)), []).append(q)
    top = max(len(v) for v in hz.values())
    grid = np.full((int(h[:, 0].max()) + 1, int(h[:, 1].max()) + 1, top), np.nan)
    for (i, j), v in hz.items():
        grid[i, j, :len(v)] = v
    for t in (.25, .5, .75, 1):
        px, py = x[source] * (1 - t) + x[target] * t, y[source] * (1 - t) + y[target] * t
        i = np.floor((px - low[0]) / HALF).astype(int).clip(0, grid.shape[0] - 1)
        j = np.floor((py - low[1]) / HALF).astype(int).clip(0, grid.shape[1] - 1)
        level = np.where(np.isnan(grid[i, j]), -1e9, grid[i, j])
        level = np.where(level <= before[:, None] + STEP, level, -1e9).max(1)     # the highest ground that a step reaches
        good &= level > before - 2.5
        level = np.where(good, level, before)
        good &= ground.clear(px, py, level, .3)
        before = level
    good &= np.abs(before - z[target]) < .5
    source, target, way = source[good], target[good], way[good]
    # what can be reached from the starting places
    n = len(x)
    out_, in_ = [[] for _ in range(n)], [[] for _ in range(n)]
    for a, b, w in zip(source.tolist(), target.tolist(), way.tolist()):
        out_[a].append((b, w))
        in_[b].append((a, w))

    def nearest(p, among=None):
        d = (x - p[0]) ** 2 + (y - p[1]) ** 2 + 4 * (z - p[2]) ** 2
        if among is not None:
            d = np.where(among, d, 1e9)
        return int(d.argmin())
    seen = np.zeros(n, bool)
    todo = [nearest(s) for s in starts]
    while todo:
        a = todo.pop()
        if not seen[a]:
            seen[a] = True
            todo += [b for b, _ in out_[a] if not seen[b]]
    fields, lost = [], []
    import heapq
    cost = 1 + (np.array([3, 1.2, .4, 0])[room] if ride else .6 * (room == 0) + .25 * (room == 1))
    for goal in goals:
        far = np.full(n, 1e9)
        best = np.full(n, 255, np.uint8)
        at = nearest(goal, seen)
        far[at] = 0
        heap = [(0.0, at)]
        while heap:
            d, b = heapq.heappop(heap)
            if d > far[b]:
                continue
            for a, w in in_[b]:
                e = d + (1.414 if w & 1 else 1) * cost[a] + max(0, z[a] - z[b] - .7) * 2
                if e < far[a]:
                    far[a], best[a] = e, w
                    heapq.heappush(heap, (e, a))
        fields.append(best)
        lost.append((round(float(np.linalg.norm([x[at] - goal[0], y[at] - goal[1], z[at] - goal[2]])), 1), int((far[seen] > 1e8).sum())))
    keep = np.nonzero(seen)[0]
    keep = keep[np.lexsort((z[keep], cx[keep], cy[keep]))]
    number = np.full(n, -1)
    number[keep] = np.arange(len(keep))
    links = np.zeros(n, int)
    for a, w, b in zip(source, way, target):
        links[a] |= 1 << w
    left, front = cx[keep].min(), cy[keep].min()        # only the part of the grid that is used
    cx, cy = cx - left, cy - front
    wide, deep = cx[keep].max() + 1, cy[keep].max() + 1
    low[:2] += left, front
    row = np.zeros(len(keep), [("p", "<i2", 3), ("l", "u1"), ("r", "u1")])
    row["p"] = np.rint(np.stack([x, y, z], 1)[keep] * 64)
    row["l"], row["r"] = links[keep], room[keep]
    cells = np.searchsorted(cy[keep] * wide + cx[keep], np.arange(wide * deep + 1))
    if len(keep) > 65535:
        raise ValueError("too many places")
    tables.add(tags[0], struct.pack("<6h", int(low[0]), int(low[1]), wide, deep, 0, len(goals)) + struct.pack("<I", len(keep)))
    tables.add(tags[1], row)
    tables.add(tags[2], cells.astype("<u2"))
    tables.add(tags[3], np.stack([f[keep] for f in fields]))
    print(f"{tags[0]}: {len(keep)} places of {n}, {wide} x {deep} columns; goals (distance, places without a way): {lost}")
    return np.stack([x, y, z], 1)[keep]
