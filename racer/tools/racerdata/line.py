"""The way around a track: where the computer drives, how fast it can be there and where the race begins.

(c) 2026 Pascal Papara. MIT licence, see ../../LICENSE.
"""
from __future__ import annotations

import numpy as np

GRIP, BRAKE, PUSH, TOP, CREST = 9.0, 7.5, 4.0, 62.0, 5.0            # m/s^2 and m/s
EDGE = 1.7                                              # metres from the middle of the car to the side of the road


def closed(edges) -> bool:
    return len(edges) > 8 and np.abs(edges[0] - edges[-1]).max() < 1


def path(edges: np.ndarray) -> np.ndarray:
    """edges: count x 2 x 3, left and right. Returns rows of place, left, right, bend, speed, way so far"""
    if closed(edges):
        edges = edges[:-1]
    ring = len(edges) > 8 and np.linalg.norm((edges[0] - edges[-1]).mean(0)) < 60
    l, r = edges[:, 0].astype(float), edges[:, 1].astype(float)
    wide = np.maximum(np.linalg.norm(r - l, axis=1), .1)
    low = np.minimum(EDGE / wide, .5)
    a = np.full(len(l), .5)
    side = r - l
    for _ in range(4000):                               # a rubber band that wants to be straight
        p = l + side * a[:, None]
        if ring:
            pull = np.roll(p, 1, 0) + np.roll(p, -1, 0) - 2 * p
            pull = pull - (np.roll(pull, 1, 0) + np.roll(pull, -1, 0)) / 2
        else:
            pull = np.zeros_like(p)
            pull[1:-1] = p[:-2] + p[2:] - 2 * p[1:-1]
            pull[1:-1] -= (pull[:-2] + pull[2:]) / 2
        a = np.clip(a + .22 * (pull * side).sum(1) / wide ** 2, low, 1 - low)
    p = l + side * a[:, None]
    before, after = (np.roll(p, 1, 0), np.roll(p, -1, 0)) if ring else (np.vstack([p[:1], p[:-1]]), np.vstack([p[1:], p[-1:]]))
    u, v = (p - before)[:, [0, 2]], (after - p)[:, [0, 2]]
    lu, lv = np.linalg.norm(u, axis=1), np.linalg.norm(v, axis=1)
    cross = u[:, 0] * v[:, 1] - u[:, 1] * v[:, 0]
    bend = 2 * cross / np.maximum(lu * lv * np.linalg.norm(u + v, axis=1), 1e-6)
    bend = (np.roll(bend, 1) + 2 * bend + np.roll(bend, -1)) / 4 if ring else bend
    speed = np.minimum(np.sqrt(GRIP / np.maximum(np.abs(bend), 1e-5)), TOP)
    n = len(p)
    step = np.linalg.norm(after - p, axis=1)
    speed = np.minimum(speed, np.sqrt(CREST / np.maximum(crests(p[:, 1], step, ring), 1e-5)))
    for i in range(2 * n - 1, -1, -1):
        i, k = i % n, (i + 1) % n
        if ring or k:
            side = min(speed[k] ** 2 * abs(bend[k]) / GRIP, .95)        # tyres that hold a bend cannot brake as well
            speed[i] = min(speed[i], np.sqrt(speed[k] ** 2 + 2 * BRAKE * np.sqrt(1 - side * side) * step[i]))
    for i in range(2 * n):
        i, k = i % n, (i + 1) % n
        if ring or k:
            speed[k] = min(speed[k], np.sqrt(speed[i] ** 2 + 2 * PUSH * step[i]))
    at = np.concatenate([[0], np.cumsum(step)[:-1]])
    return np.column_stack([p, a * wide, (1 - a) * wide, bend, speed, at]).astype("<f4")


def crests(high, step, ring, reach=9.0):
    """how much the road falls away in front of the car: over a hilltop it would take off"""
    at = np.concatenate([[0], np.cumsum(step)])
    if ring:
        s, h, n = at[:-1], np.append(high, high[0]), at[-1]
        far = lambda d: np.interp((s + d) % n, at, h)
    else:
        s = at[:-1]
        far = lambda d: np.interp(s + d, s, high)
    return np.maximum(2 * high - far(-reach) - far(reach), 0) / reach ** 2


def crossing(way: np.ndarray, line: np.ndarray) -> float | None:
    """number of the piece of the way that a time line crosses, with the part of it"""
    a, b = line[0][[0, 2]], line[1][[0, 2]]
    for i in range(len(way)):
        p, q = way[i, [0, 2]], way[(i + 1) % len(way), [0, 2]]
        d, e = q - p, b - a
        det = d[0] * e[1] - d[1] * e[0]
        if abs(det) < 1e-9:
            continue
        s, t = ((a - p)[0] * e[1] - (a - p)[1] * e[0]) / det, ((a - p)[0] * d[1] - (a - p)[1] * d[0]) / det
        if 0 <= s < 1 and -.1 <= t <= 1.1:
            return i + s
    return None


def turned(way, lines) -> bool:
    """is the way written down against the driving direction?"""
    at = [x for x in (crossing(way, l) for l in lines) if x is not None]
    if len(at) < 3:
        return False
    n = len(way)
    steps = [(b - a) % n for a, b in zip(at, at[1:] + at[:1])]
    return sum(steps) > 1.5 * n


def places(edges: np.ndarray, start: float, count=8) -> np.ndarray:
    """nose and tail of the cars behind the start, two next to each other"""
    if closed(edges):
        edges = edges[:-1]
    n = len(edges)
    out, i, frac = [], int(start), start % 1

    def spot(back):
        k, f = i, frac
        middle = edges.mean(1)
        while True:
            size = np.linalg.norm(middle[(k + 1) % n] - middle[k % n])
            if back <= f * size or size < 1e-6:
                return edges[k % n] * (1 - (f - back / size)) + edges[(k + 1) % n] * (f - back / size)
            back -= f * size
            k, f = k - 1, 1.0
    for c in range(count):
        nose, tail = spot(6 + 7 * c), spot(10 + 7 * c)
        side = .3 if c & 1 else .7
        out.append([nose[0] * (1 - side) + nose[1] * side, tail[0] * (1 - side) + tail[1] * side])
    return np.array(out, "<f4")
