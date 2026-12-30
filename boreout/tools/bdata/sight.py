"""What can be seen from where: for each place on the road the pieces of the land that nothing hides. GPL v3

A round picture of one number per direction is made around the eye: how near the nearest solid thing is. A piece counts as seen
when a sample of it is not clearly behind that, nor behind what is there one direction further. In doubt a piece is seen."""
import os
from concurrent.futures import ThreadPoolExecutor

import numpy as np

STEP = 360 / 360                              # degrees between two directions
WIDE, LOW, HIGH = 360, -28, 73                # directions around, and rows below and above the horizon
FAR = 700.0                                   # metres that are looked at
EYES = (.12, 1.5), (.88, 1.5), (.5, 4.0)      # across the road, metres above it
APART = 16.0                                  # metres between two places


def _samples(n):
    i, j = np.meshgrid(np.arange(n), np.arange(n), indexing="ij")
    a, b = (i.ravel() + 1 / 3) / n, (j.ravel() + 1 / 3) / n
    return np.stack([a, b], 1)[a + b < 1]


GRID = {n: _samples(n) for n in (1, 2, 4, 8, 16, 32)}


def _split(tri, owner, solid, most=12.0):
    """Large triangles in halves until no side is longer: else samples of one that starts close by would be far apart at its end"""
    done = []
    while len(tri):
        side = np.linalg.norm(tri - np.roll(tri, -1, 1), axis=2)              # from corner k to the next
        long = side.max(1) > most
        done.append((tri[~long], owner[~long], solid[~long]))
        tri, owner, solid, k = tri[long], owner[long], solid[long], side[long].argmax(1)
        i = np.arange(len(tri))
        a, b, c = tri[i, k], tri[i, (k + 1) % 3], tri[i, (k + 2) % 3]
        m = (a + b) / 2
        tri, owner, solid = np.concatenate([np.stack([a, m, c], 1), np.stack([m, b, c], 1)]), np.tile(owner, 2), np.tile(solid, 2)
    return [np.concatenate(x) for x in zip(*done)]


def _look(eye, tri, mid, size, owner, solid, count):
    """-> which owners are seen from here"""
    seen = np.zeros(count, bool)
    d = np.hypot(mid[:, 0] - eye[0], mid[:, 2] - eye[2])
    near = np.maximum(d - size, 1)
    use = np.flatnonzero(near < FAR)
    want = size[use] / near[use] / np.radians(STEP) * 1.5                   # samples closer than two directions, so that no hole is left in what is solid
    level = np.clip(np.ceil(np.log2(np.maximum(want, 1))), 0, 5).astype(int)
    seen[owner[use[near[use] < 12]]] = True
    cells, dist, own, hard = [], [], [], []
    for k in np.unique(level):
        t = use[level == k]
        g = GRID[1 << k].astype(np.float32)
        a = tri[t, 0] - eye
        p = a[:, None] + g[None, :, :1] * tri[t, 3][:, None] + g[None, :, 1:] * tri[t, 4][:, None]
        p = p.reshape(-1, 3)
        q = np.sqrt(p[:, 0] ** 2 + p[:, 2] ** 2)
        around = (np.arctan2(p[:, 0], p[:, 2]) * np.float32(WIDE / (2 * np.pi)) + WIDE).astype(np.int32) % WIDE
        up = np.floor(np.arctan2(p[:, 1], q) * np.float32(1 / np.radians(STEP))).astype(np.int32)
        o, h = np.repeat(owner[t], len(g)), np.repeat(solid[t], len(g))
        out = (up < LOW + 1) | (up >= HIGH - 1)
        seen[o[out]] = True                                             # steeper than the picture
        keep = ~out
        cells.append(((up - LOW) * WIDE + around)[keep]), dist.append(q[keep]), own.append(o[keep]), hard.append(h[keep])
    if not cells:
        return seen
    cells, dist, own, hard = map(np.concatenate, (cells, dist, own, hard))
    z = np.full((HIGH - LOW) * WIDE, np.inf, np.float32)
    np.minimum.at(z, cells[hard], dist[hard])
    z = z.reshape(HIGH - LOW, WIDE)
    z = np.maximum(np.maximum(z, np.roll(z, 1, 1)), np.roll(z, -1, 1))
    z[1:-1] = np.maximum(np.maximum(z[1:-1], z[:-2]), z[2:])
    seen[own[dist <= z.ravel()[cells] * 1.03 + 2]] = True
    return seen


def measure(tri, owner, solid, count, pos, way, edge, dist, threads=None):
    """tri: corners of all triangles; owner: their pieces; -> which pieces each place of the road sees (places, pieces)"""
    tri, owner, solid = _split(tri.astype(np.float32), owner, solid)
    tri = np.concatenate([tri, tri[:, 1:2] - tri[:, :1], tri[:, 2:] - tri[:, :1]], 1)
    mid = tri[:, :3].mean(1)
    size = np.linalg.norm(tri[:, :3] - mid[:, None], axis=2).max(1)
    stop = np.floor(np.asarray(dist) / APART)
    of = np.cumsum(np.r_[0, stop[1:] != stop[:-1]])                    # each node belongs to a place, seen from the node in its middle
    at = [int(np.median(np.flatnonzero(of == k))) for k in range(of[-1] + 1)]

    def place(i):
        side = np.array([way[i][1], 0, -way[i][0]])
        got = np.zeros(count, bool)
        for part, up in EYES:
            s = edge[i][0] + (edge[i][1] - edge[i][0]) * part
            got |= _look((np.asarray(pos[i]) + side * s + [0, up, 0]).astype(np.float32), tri, mid, size, owner, solid, count)
        return got

    with ThreadPoolExecutor(threads or os.cpu_count()) as pool:
        rows = np.array(list(pool.map(place, at)))
    return of, rows | np.roll(rows, 1, 0) | np.roll(rows, -1, 0)           # and what the places next to it see
