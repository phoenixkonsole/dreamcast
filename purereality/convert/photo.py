"""Rebuilds what is far too fine for the console out of pictures of itself. A house of 150000 triangles is looked at from each side with the light of
the level on it, its shadows and its dark corners; these pictures then go onto a simple body that follows its steps and recesses. Trees become a trunk and
pictures that cross each other. The ground gets the shadow of everything that stands on it. (c) 2026 Pascal Papara, GPL v3"""
from __future__ import annotations

import os
import struct
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from types import SimpleNamespace

import numpy as np

from flat import flattened
from lean import Lean, Shapes, far

SKY, SUN = np.array((.28, .32, .38), np.float32), np.array((1.58, 1.36, 1.06), np.float32)      # light from everywhere and from the sun, for a surface that faces it


def tone(v):
    """Light as it comes to the screen, 0 to 1: as it is, only the brightest places fade softly instead of being cut off"""
    v = np.maximum(v, 0)
    return np.clip(np.where(v < .6, v, 1 - .4 * np.exp(-(v - .6) / .4)), 0, 1) ** (1 / 2.2)


HOURS = np.arange(9) * 1.5 + 6.5                # for these the shadows are worked out; the console goes from one to the next


def sun_at(noon, hour):
    """Where the sun shines to at an hour, if that is its direction at 12. stage.c has the same"""
    flat = float(np.hypot(noon[0], noon[1]))
    high, way = np.arctan2(-noon[2], flat), np.arctan2(noon[1], noon[0]) + (hour - 12) * .24
    high = max(high * np.sin(np.pi * (hour - 5) / 14), .07)
    return np.array((np.cos(way) * np.cos(high), np.sin(way) * np.cos(high), -np.sin(high)))


def coarse(px, wide, step):
    """A picture (h x w x n) that goes over `wide` once, no finer than it is looked at"""
    n = max(1, int(2 ** np.round(np.log2(max(wide / step, 1)))))
    h, w = px.shape[:2]
    a, b = max(1, h // n if h > n else 1), max(1, w // n if w > n else 1)
    if a == b == 1 or h % a or w % b:
        return px
    return px.reshape(h // a, a, w // b, b, -1).mean((1, 3))


class Veil:
    """What a first rough look found to be in front: triangles far behind it are not worth a closer one"""

    def __init__(self, axes, low, cell, deep):
        self.axes, self.low, self.cell = axes, low, cell
        q = np.pad(np.where(deep < 1e29, deep, 1e30), 1, mode="edge")
        self.deep = np.max([q[1 + a:q.shape[0] - 1 + a, 1 + b:q.shape[1] - 1 + b] for a in (-1, 0, 1) for b in (-1, 0, 1)], 0)

    def open(self, a, b, c):
        q = np.stack([(p @ self.axes.T - self.low) for p in (a, b, c)])
        lo, hi = q.min(0), q.max(0)
        h, w = self.deep.shape
        k = np.floor((lo + hi)[:, :2] / 2 / self.cell).astype(np.int64)
        k = k[:, 0].clip(0, w - 1), k[:, 1].clip(0, h - 1)
        return ((hi - lo)[:, :2].max(1) > 2 * self.cell) | (lo[:, 2] < self.deep[k[1], k[0]] + 20)


def scatter(m, matrix, step, paint, side=None, most=1_500_000, veil=None):
    """Points all over a model, no further apart than step. side: only triangles that can be seen from there.
    Yields (places, which way they look, colour as light), what is transparent left out. Bits of it, so that the memory holds"""
    p = (np.asarray(m.points, float) @ matrix[:3, :3].T + matrix[:3, 3]).astype(np.float32)
    turn = np.linalg.inv(matrix[:3, :3]).T
    q = np.asarray(m.normals, float) @ turn.T
    q = (q / np.maximum(np.linalg.norm(q, axis=1, keepdims=True), 1e-9)).astype(np.float32)
    for number, tris in m.parts:
        t = np.asarray(tris, np.int64).reshape(-1, 3)
        if side is not None:
            t = t[(q[t] @ np.asarray(side, np.float32)).max(1) > .05]
        if not len(t):
            continue
        e = np.stack([np.linalg.norm(p[t[:, (i + 1) % 3]] - p[t[:, i]], axis=1) for i in range(3)], 1)
        k = e.argmax(1)                         # the longest edge first
        t = t[np.arange(len(t))[:, None], (k[:, None] + np.arange(3)) % 3]
        a, b, c = p[t[:, 0]], p[t[:, 1]], p[t[:, 2]]
        size, long_ = np.linalg.norm(np.cross(b - a, c - a), axis=1), e.max(1)
        ok = long_ > 1e-4
        if veil is not None:
            ok &= veil.open(a, b, c)
        t, a, b, c, size, long_ = t[ok], a[ok], b[ok], c[ok], size[ok], long_[ok]
        if not len(t):
            continue
        nu, nv = np.ceil(long_ / step).astype(np.int64) + 1, np.ceil(size / np.maximum(long_, 1e-6) / step).astype(np.int64) + 1
        uv = np.nan_to_num(m.uv[t])
        f, g = uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
        flat = np.abs(f[:, 0] * g[:, 1] - f[:, 1] * g[:, 0]).sum()
        colour, thick = paint(number)
        wide = float(np.sqrt(size.sum() / flat)) if flat > 1e-9 else 1e9
        colour, hard = coarse(colour, wide, step), thick.shape[0] * thick.shape[1] == 1
        each = nu * nv
        cut = np.searchsorted(np.cumsum(each), np.arange(most, each.sum() + most, most))
        for i, j in zip([0, *cut[:-1]], cut):
            j = max(j, i) + 1
            s = np.arange(i, min(j, len(t)))
            if not len(s):
                continue
            of = np.repeat(s, each[s])
            n = np.arange(len(of)) - np.repeat(np.cumsum(each[s]) - each[s], each[s])
            u, v = (n % nu[of] + .5) / nu[of], (n // nu[of] + .5) / nv[of]
            w = np.stack([(1 - v) * (1 - u), (1 - v) * u, v], 1).astype(np.float32)
            at = (w[:, 0:1] * uv[of, 0] + w[:, 1:2] * uv[of, 1] + w[:, 2:] * uv[of, 2])
            look = lambda px: px[np.floor(at[:, 1] * px.shape[0]).astype(np.int64) % px.shape[0], np.floor(at[:, 0] * px.shape[1]).astype(np.int64) % px.shape[1]]      # noqa: E731
            if not hard:
                on = look(thick)[:, 0] > .4
                of, w, at = of[on], w[on], at[on]
            d = w[:, 0:1] * q[t[of, 0]] + w[:, 1:2] * q[t[of, 1]] + w[:, 2:] * q[t[of, 2]]
            yield w[:, 0:1] * a[of] + w[:, 1:2] * b[of] + w[:, 2:] * c[of], d, (look(colour)[:, :3] if colour.shape[0] * colour.shape[1] > 1 else np.broadcast_to(colour[0, 0, :3], (len(of), 3)))


class Shade:
    """Where the sun gets to. dark(places) after everything was put in with add()"""

    def __init__(self, sun, low, high, step=10.0, most=2048):
        z = np.asarray(sun, float) / np.linalg.norm(sun)
        x = np.cross(z, (0, 1, 0) if abs(z[1]) < .9 else (1, 0, 0))
        x /= np.linalg.norm(x)
        self.axes = np.stack([x, np.cross(z, x), z]).astype(np.float32)
        c = np.array([[a, b, d] for a in (low[0], high[0]) for b in (low[1], high[1]) for d in (low[2], high[2])]) @ self.axes.T
        self.low = c.min(0).astype(np.float32)
        self.step = max(step, float((c.max(0) - self.low)[:2].max()) / most)
        self.size = tuple(np.ceil((c.max(0) - self.low)[:2] / self.step).astype(int) + 1)
        self.near = np.full(self.size[0] * self.size[1], 1e30, np.float32)

    def add(self, p):
        x, y, z = self.axes.tolist()
        for part in np.array_split(p, len(p) // 60_000 + 1):         # so few that they stay close to the processor
            a, b, c = part.T
            i = ((a * x[0] + b * x[1] + c * x[2] - self.low[0]) / self.step).astype(np.int32)
            j = ((a * y[0] + b * y[1] + c * y[2] - self.low[1]) / self.step).astype(np.int32)
            d = (a * z[0] + b * z[1] + c * z[2] - self.low[2]).astype(np.float32)
            k = i * self.size[1] + j
            ok = (i >= 0) & (i < self.size[0]) & (j >= 0) & (j < self.size[1]) & (d < self.near.take(k, mode="clip"))
            np.minimum.at(self.near, k[ok], d[ok])

    def light(self, p, off=14.0, soft=1):
        """How much of the sun gets to these places, 0 to 1, with soft edges"""
        q = (np.asarray(p, np.float32) @ self.axes.T - self.low).astype(np.float32)
        out = np.zeros(len(q), np.float32)
        near = self.near.reshape(self.size)
        f = q[:, :2] / self.step - .5
        k = np.floor(f).astype(np.int64)
        r = f - k
        for dx in range(-soft, soft + 2):
            for dy in range(-soft, soft + 2):
                wx = np.clip(soft + 1 - np.abs(dx - r[:, 0]), 0, 1)
                wy = np.clip(soft + 1 - np.abs(dy - r[:, 1]), 0, 1)
                i, j = (k[:, 0] + dx).clip(0, self.size[0] - 1), (k[:, 1] + dy).clip(0, self.size[1] - 1)
                out += wx * wy * (near[i, j] > q[:, 2] - off)
        return out / (2 * soft + 1) ** 2


@dataclass
class View:
    """A model as it looks from one side, from far away: n x m points of `step`"""
    origin: np.ndarray                          # the first point, on the plane in front of everything
    across: np.ndarray
    down: np.ndarray
    into: np.ndarray
    step: float
    deep: np.ndarray                            # how far behind that plane, 1e30: nothing there
    look: np.ndarray
    colour: np.ndarray


def view(points, into, low, high, step, down=(0, 0, -1), finer=2, rough=0.0):
    """points: a function that gives what scatter() gives, for (how close together, which side, what hides what). low, high: corners in the directions (across, down, into)"""
    into, down = np.asarray(into, np.float32), np.asarray(down, np.float32)
    across = np.cross(into, -down)
    e = step / finer
    axes = np.stack([across, down, into])
    w, h = (max(1, int(np.ceil((high[i] - low[i]) / step))) * finer for i in (0, 1))
    deep, veil = np.full(w * h, 1e30, np.float32), None
    look, colour = np.zeros((w * h, 3), np.float32), np.zeros((w * h, 3), np.float32)
    if rough and min(high[0] - low[0], high[1] - low[1]) > rough * 4:
        veil = Veil(axes, np.asarray(low, np.float32), rough, view(points, into, low, high, rough, down, 1).deep)
    for p, d, c in points(e * .8, -into, veil):
        q = p @ axes.T - np.asarray(low, np.float32)
        x, y = np.floor(q[:, 0] / e).astype(np.int64), np.floor(q[:, 1] / e).astype(np.int64)
        ok = np.nonzero((x >= 0) & (x < w) & (y >= 0) & (y < h))[0]
        k, z = y[ok] * w + x[ok], q[ok, 2]
        ok, k, z = (v[z < deep[k]] for v in (ok, k, z))
        order = np.argsort(-z, kind="stable")   # the nearest last, it stays
        ok, k, z = ok[order], k[order], z[order]
        deep[k], look[k], colour[k] = z, d[ok], c[ok]
    deep, look, colour = deep.reshape(h, w), look.reshape(h, w, 3), colour.reshape(h, w, 3)
    if min(h, w) > 2:                           # a point that none of them met, though those on both sides of it were
        for a, b in (((slice(1, -1), slice(None, -2)), (slice(1, -1), slice(2, None))), ((slice(None, -2), slice(1, -1)), (slice(2, None), slice(1, -1)))):
            inner = (slice(1, -1), slice(1, -1))
            gap = (np.maximum(deep[a], deep[b]) + 3 * e < deep[inner])
            for q in (deep, look, colour):
                q[inner][gap] = q[a][gap]
    return View(axes.T @ np.asarray(low, np.float32), across, down, into, e, deep, look, colour)


def blurred(v, wide):
    """A soft mean over `wide` points in both directions"""
    n = max(1, int(wide))
    for axis in (0, 1):
        for _ in range(2):
            a, b = (n, n) if axis == 0 else (0, 0), (n, n) if axis == 1 else (0, 0)
            c = np.cumsum(np.pad(v, (a, b) + ((0, 0),) * (v.ndim - 2), mode="edge"), axis=axis, dtype=np.float64)
            c = np.concatenate([np.zeros_like(np.take(c, [0], axis)), c], axis)
            m = v.shape[axis]
            v = ((np.take(c, np.arange(m) + 2 * n + 1, axis) - np.take(c, np.arange(m), axis)) / (2 * n + 1)).astype(np.float32)
    return v


def corners(v: View):
    """How much of the sky gets to each point, guessed from how deep it lies between what is around it"""
    on = v.deep < 1e29
    base = float(v.deep[on].max()) if on.any() else 0
    d, out = np.where(on, v.deep, base), np.ones(v.deep.shape, np.float32)
    for wide, much in ((20, .28), (70, .34), (220, .28)):
        r = wide / v.step / 2
        if r < 1:
            continue
        low = blurred(np.minimum(np.maximum(d - blurred(d, r), -wide * .2), wide), 1)
        out -= much * np.clip(low / wide * 1.9, -.12, 1)
    return np.clip(out, .25, 1.06)


def developed(v: View, sun, shade: Shade | None, ground=None, leaves=False):
    """The picture of a view with the light of the level: red green blue and how much is covered, 0 to 1, in half as many points"""
    on = v.deep < 1e29
    h, w = on.shape
    lit = np.zeros((h, w, 3), np.float32)
    if on.any():
        y, x = np.nonzero(on)
        p = v.origin + (x[:, None] + .5) * v.step * v.across + (y[:, None] + .5) * v.step * v.down + v.deep[on][:, None] * v.into
    if on.any() and sun is None:                # the console lights it, only what lies deeper or turned away is darker
        lit[on] = np.minimum(v.colour[on], .8) * (SKY + SUN) * ((.4 + .6 * corners(v)[on]) * (.7 + .3 * np.abs(v.look[on] @ v.into)))[:, None] + .012
    elif on.any():
        n, s = v.look[on], -np.asarray(sun, np.float32) / np.linalg.norm(sun)
        n = np.where((n @ v.into)[:, None] > .2, -n, n)           # seen from behind
        face = np.maximum(n @ s, 0) if not leaves else .18 + .5 * np.maximum(n @ s, 0)
        if shade is not None:
            face = face * shade.light(p + n * 6)
        open_ = corners(v)[on]
        if leaves:                              # the crown lies in its own shadow: less light from its top to its foot
            h_ = np.clip((p[:, 2] - p[:, 2].min()) / max(np.ptp(p[:, 2]), 1e-3), 0, 1)
            open_, face = .8 * np.clip(open_, .2, 1) ** 2 * (.45 + .55 * h_), 1.25 * face * (.25 + .75 * h_)
        sky = (.62 + .38 * n[:, 2]) * open_
        if ground is not None:                  # light that comes back from the ground, and the dark line where it stands on it
            high = p[:, 2] - ground
            sky = sky * (1 - .35 * np.exp(-np.maximum(high, 0) / 60))
        own = v.colour[on]
        if leaves:                              # light that went through leaves before is less yellow
            own = (own * .8 + own.mean(1, keepdims=True) * .2) * np.array((.84, .95, 1.0), np.float32)
        lit[on] = own * (SKY * sky[:, None] + (SUN * face[:, None]) * (.6 + .4 * open_[:, None]) + np.array((.10, .09, .075), np.float32) * (.5 - .5 * n[:, 2:3]) * open_[:, None])
    q, a = lit.reshape(h // 2, 2, w // 2, 2, 3), on.reshape(h // 2, 2, w // 2, 2)
    a = a.sum((1, 3)).astype(np.float32)
    return np.concatenate([q.sum((1, 3)) / np.maximum(a, 1)[..., None], (a / 4)[..., None]], 2)


def filled(px):
    """What is not covered gets the colour of what is around it, so that no dark edges show"""
    c, a = px[..., :3] * px[..., 3:], px[..., 3:]
    levels = [(c, a)]
    while min(c.shape[:2]) > 1:
        h, w = c.shape[0] // 2 * 2, c.shape[1] // 2 * 2
        c, a = (q[:h, :w].reshape(h // 2, 2, w // 2, 2, -1).sum((1, 3)) for q in (c, a))
        levels.append((c, a))
    up = levels[-1][0].sum((0, 1), keepdims=True) / max(float(levels[-1][1].sum()), 1e-6)
    for c, a in reversed(levels):
        h, w = c.shape[:2]
        up = up[np.minimum(np.arange(h) * up.shape[0] // max(h // 2 * 2 if up.shape[0] > 1 else h, 1), up.shape[0] - 1)][:, np.minimum(np.arange(w) * up.shape[1] // max(w // 2 * 2 if up.shape[1] > 1 else w, 1), up.shape[1] - 1)] if up.shape[:2] != (h, w) else up
        k = np.minimum(a, 1)
        up = np.where(a > 0, c / np.maximum(a, 1e-6), 0) * k + up * (1 - k)
    return np.concatenate([up, px[..., 3:]], 2)


# ------------------------------------------------------------------ bodies
def levels_of(deep, most, apart):
    """Into at most so many depths, none closer together than `apart`, and which one each square has (-1: nothing there)"""
    on = deep < 1e29
    if not on.any():
        return [], np.full(deep.shape, -1)
    v = np.sort(deep[on])
    found = []
    h, e = np.histogram(v, max(1, int((v[-1] - v[0]) / (apart / 2)) + 1))
    h = h.astype(float)
    while len(found) < most and h.max() > max(2, .01 * len(v)):
        k = int(h.argmax())
        a = v[(v >= e[k]) & (v <= e[k + 1])]
        found.append(float(np.median(a)))
        h[np.abs((e[:-1] + e[1:]) / 2 - found[-1]) < apart] = 0
    found = sorted(found) or [float(np.median(v))]
    which = np.abs(np.where(on, deep, 0)[..., None] - np.array(found)).argmin(-1)
    return found, np.where(on, which, -1)


def calmer(k, turns=2):
    """Each square as most of those around it are"""
    for _ in range(turns):
        q = np.pad(k, 1, mode="edge")
        around = np.stack([q[1 + a:q.shape[0] - 1 + a, 1 + b:q.shape[1] - 1 + b] for a in (-1, 0, 1) for b in (-1, 0, 1)])
        n = np.stack([(around == i).sum(0) + (k == i) * 1.5 for i in range(-1, int(k.max()) + 1)])
        k = n.argmax(0) - 1
    return k


def rectangles(k):
    """Squares of the same number as few rectangles: (number, x0, y0, x1, y1)"""
    todo, out = k.copy(), []
    h, w = k.shape
    for y in range(h):
        x = 0
        while x < w:
            v = todo[y, x]
            if v < 0:
                x += 1
                continue
            x1 = x + 1
            while x1 < w and todo[y, x1] == v:
                x1 += 1
            y1 = y + 1
            while y1 < h and (todo[y1, x:x1] == v).all():
                y1 += 1
            todo[y:y1, x:x1] = -1
            out.append((int(v), x, y, x1, y1))
            x = x1
    return out


def relief(v: View, cell, most, apart=35.0, wall=170.0, finer=1):
    """The body behind a view: corners (n x 3), places on its picture (n x 2) and triangles. Flat pieces at a few depths and the walls between them"""
    h, w = v.deep.shape
    c = max(2, int(round(cell / v.step)))
    ny, nx = int(np.ceil(h / c)), int(np.ceil(w / c))
    q = np.full((ny * c, nx * c), np.nan, np.float32)
    q[:h, :w] = np.where(v.deep < 1e29, v.deep, np.nan)
    q = np.moveaxis(q.reshape(ny, c, nx, c), 1, 2).reshape(ny, nx, c * c)
    there = np.isfinite(q).sum(2)
    full = np.ones((ny * c, nx * c), bool)
    full[h:], full[:, w:] = False, False
    full = np.moveaxis(full.reshape(ny, c, nx, c), 1, 2).reshape(ny, nx, -1).sum(2)
    some = there >= full * .5
    deep = np.full((ny, nx), 1e30, np.float32)
    if some.any():
        order = np.sort(q[some], axis=1)        # what is missing comes last
        deep[some] = order[np.arange(len(order)), (there[some] * .35).astype(int)]
    flat, k = levels_of(deep, most, apart)
    if not flat:
        return None
    k = calmer(k)
    pts, uv, tris = [], [], []

    def quad(p, t):
        n = len(pts)
        pts.extend(p)
        uv.extend(t)
        tris.extend([(n, n + 1, n + 2), (n, n + 2, n + 3)])

    def at(x, y, z):
        return v.origin + min(x * c, w) * v.step * v.across + min(y * c, h) * v.step * v.down + z * v.into
    on = lambda x, y: (min(x * c, w) / w, min(y * c, h) / h)     # noqa: E731
    for i, x0, y0, x1, y1 in rectangles(k):
        quad([at(x0, y0, flat[i]), at(x1, y0, flat[i]), at(x1, y1, flat[i]), at(x0, y1, flat[i])], [on(x0, y0), on(x1, y0), on(x1, y1), on(x0, y1)])
    for turn in (0, 1):                         # where two depths meet, a wall, as long as both stay the same
        a = k if not turn else k.T
        for j in range(1, a.shape[1]):
            i = 0
            while i < a.shape[0]:
                one, two = a[i, j - 1], a[i, j]
                n = i + 1
                while n < a.shape[0] and a[n, j - 1] == one and a[n, j] == two:
                    n += 1
                if one >= 0 and two >= 0 and one != two and abs(flat[one] - flat[two]) <= wall:
                    f, g = flat[one], flat[two]
                    if turn:
                        p = [at(i, j, f), at(n, j, f), at(n, j, g), at(i, j, g)]
                        s = .35 if f < g else -.35
                        t = [on(i, j - s), on(n, j - s), on(n, j), on(i, j)]
                    else:
                        p = [at(j, i, f), at(j, n, f), at(j, n, g), at(j, i, g)]
                        s = .35 if f < g else -.35
                        t = [on(j - s, i), on(j - s, n), on(j, n), on(j, i)]
                    if (f < g) != bool(turn):
                        p, t = p[::-1], t[::-1]
                    quad(p, t)
                i = n
    if not pts:
        return None
    return np.array(pts, np.float32), np.clip(np.array(uv, np.float32), .002, .998), np.array(tris, np.int64)


def bounded(v, cell, points, *more):
    """The same with at most so many corners: a skyscraper is rougher than a shop"""
    while (out := relief(v, cell, *more)) is not None and len(out[0]) > points and cell < 3000:
        cell *= 1.4
    return out


# ------------------------------------------------------------------ what becomes of a level
NEAR, BEHIND = 2200.0, 50.0                     # from here on the pieces of a house itself are shown, and how far behind them its picture stands then, so that there are no holes
FAR = 60000.0                                   # how far away houses are still shown


def size_of(x):
    return sum(len(t) for _, t in x.parts)


def corners_of(m, matrix):
    """The lowest and the highest corner of a model, or of a box, where it stands"""
    lo, hi = m if isinstance(m, tuple) else (m.points.min(0), m.points.max(0))
    c = np.array([[x, y, z] for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])], float) @ matrix[:3, :3].T + matrix[:3, 3]
    return c.min(0), c.max(0)


@dataclass
class Thing:
    t: object                                   # what level() gave
    levels: list
    ref: tuple
    low: np.ndarray
    high: np.ndarray
    kind: str = ""
    away: float = 0.0                           # how far from where one can walk


def stacked(a, b):
    """Floors of one house, set on each other"""
    w = np.minimum(a.high[:2], b.high[:2]) - np.maximum(a.low[:2], b.low[:2])
    if (w <= 0).any() or max(a.low[2], b.low[2]) > min(a.high[2], b.high[2]) + 60:
        return False
    return w.prod() > .7 * min((x.high - x.low)[:2].prod() for x in (a, b)) and w.prod() > .3 * max((x.high - x.low)[:2].prod() for x in (a, b))


class Rebuilt:
    """Takes what it can make better out of the things of a level and puts it into the scene"""

    def __init__(self, scene, things, centre, radius):
        self.scene, self.centre, self.radius, self.seen, self.paints, self.flats, self.patches, self.pieces, self.around, self.shapes, self.dark, self.solid = scene, np.asarray(centre, float), radius, {}, {}, {}, {}, {}, {}, Shapes(), [], []
        light = np.asarray(scene.light[0], float)
        self.sun = light / np.linalg.norm(light)
        if self.sun[2] > -.25:                  # no sun, or one that only grazes the ground
            self.sun = np.array((.55, .25, -.8)) / np.linalg.norm((.55, .25, -.8))
        scene.light = (self.sun, *scene.light[1:])
        self.things = [t for t in things if max(t.high - t.low) < 2 * FAR]       # a ball with the sky on it: the console draws its own
        for t in self.things:
            t.away = float(np.linalg.norm(np.maximum(np.maximum(t.low[:2] - self.centre[:2], self.centre[:2] - t.high[:2]), 0))) - radius
            t.kind = self.kind(t)

    def kind(self, t):
        m, size = t.levels[0], t.high - t.low
        if t.ref not in self.seen:
            area = {True: 0.0, False: 0.0}
            leaves = self.scene.leaves(m)
            for i, tris in m.parts:
                p = m.points[tris]
                area[i in leaves] += float(np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1).sum())
            p = m.points
            up = sum(float(np.abs(np.cross(p[x[:, 1]] - p[x[:, 0]], p[x[:, 2]] - p[x[:, 0]])[:, 2]).sum()) for _, x in m.parts)
            self.seen[t.ref] = area[True] / max(sum(area.values()), 1e-9), up / max(sum(area.values()), 1e-9), size_of(t.levels[-1]), size_of(m)
        leafy, flat, least, most = self.seen[t.ref]
        if t.t.bend:
            return ""
        if flat > .93 and size[2] < 150 and max(size[:2]) > 300:
            return "ground"
        if leafy > .4 and size[2] > 90 and most > 500:
            return "tree"
        if most > 6000 and 280 < max(size[:2]) < 1300 and min(size[:2]) > 130 and 100 < size[2] < 400 and leafy < .2 and t.away <= 0:
            return "car"                        # or a machine: closed, and with far too much inside
        if max(size[:2]) > 700 and min(size[:2]) > 250 and size[2] > 300 and (least > 250 or t.away > 0):
            return "house"
        return ""

    def paint(self, m, ref):
        def of(number):
            if (ref, number) not in self.paints:
                c, thick = self.scene.paint(m, number)
                if thick.shape[:2] == c.shape[:2] and min(thick.shape[:2]) > 1:       # what is cut away must not colour the leaves
                    c = filled(np.concatenate([c[..., :3], (thick[..., :1] > .4).astype(np.float32)], 2))[..., :3].astype(np.float32)
                self.paints[ref, number] = c, thick
            return self.paints[ref, number]
        return of

    def dressed(self, t):
        """The model with the materials of this place"""
        from dataclasses import replace
        m, use = t.levels[0], t.t.materials
        if not any(use):
            return m, t.ref
        refs = [use[i] if i < len(use) and use[i] else (m.materials[i] if i < len(m.materials) else None) for i in range(max([i for i, _ in m.parts], default=-1) + 1)]
        return replace(m, materials=refs), (t.ref, *refs)

    def run(self):
        """Gives back what is left for the usual way"""
        near = [t for t in self.things if t.away < 2500]
        self.hours, self.dome = [], []
        if near:
            low, high = np.min([t.low for t in near], 0), np.max([t.high for t in near], 0)
            edge = self.radius + 2500
            low[:2], high[:2] = np.maximum(low[:2], self.centre[:2] - edge), np.minimum(high[:2], self.centre[:2] + edge)
            self.hours = [Shade(sun_at(self.sun, h), low, high, 9.0) for h in HOURS]
            around = [(np.cos(a) * np.cos(h), np.sin(a) * np.cos(h), np.sin(h)) for h, n, b in ((.3, 5, 0), (.85, 4, .6), (np.pi / 2, 1, 0)) for a in np.arange(n) * 2 * np.pi / n + b]
            self.dome = [(np.float32(d), Shade(-np.array(d), low, high, 22.0, 1024)) for d in around]
            whole, plain, bits = {}, lambda i: (np.zeros((1, 1, 3), np.float32), np.ones((1, 1, 1), np.float32)), []
            pool = ThreadPoolExecutor(min(4, os.cpu_count() or 1))

            def shadows(most):                  # a few at a time, so that the memory holds
                if sum(map(len, bits)) > most:
                    list(pool.map(lambda x: [x.add(p) for p in bits], self.hours + [x for _, x in self.dome]))
                    bits.clear()
            for t in near:
                shadows(1_500_000)
                if t.kind == "ground" or np.linalg.norm(t.high - t.low) < 90:
                    continue
                m, ref = self.dressed(t) if t.kind == "tree" else (next((x for x in t.levels if size_of(x) < 30000), t.levels[-1]), t.ref)
                if t.kind == "house":
                    bits += [p for p, _, _ in scatter(m, t.t.matrix, 18.0, plain)]
                    continue
                size = round(2 * np.log2(max(np.linalg.norm(t.t.matrix[:3, 0]), 1e-3)))          # the same one many times
                if (ref, size) not in whole:
                    whole[ref, size] = np.concatenate([p for p, _, _ in scatter(m, np.eye(4), 9 / 2 ** (size / 2), self.paint(m, ref) if t.kind == "tree" else plain)] or [np.zeros((0, 3), np.float32)])
                bits.append(whole[ref, size] @ t.t.matrix[:3, :3].T.astype(np.float32) + t.t.matrix[:3, 3].astype(np.float32))
            shadows(0)
            pool.shutdown()
            del whole, bits
        left, houses, self.far = [], [], []
        for t in self.things:
            if t.kind == "ground" and t.away < 9000:
                if t.ref not in self.flats:
                    self.flats[t.ref] = [flattened(t.levels[0])]
                t.levels, t.ref = self.flats[t.ref], ("flat", t.ref)
                m, own = t.levels[0], t.t.materials or []
                t.t.materials = [self.sunny(own[i] if i < len(own) and own[i] else r) for i, r in enumerate(m.materials)]
                t.t.lit = None
        for t in self.things:
            if t.kind == "house":
                houses.append(t)
                if t.away <= 0:
                    self.solid.append((t.levels[-1], t.t.matrix))
            elif t.kind == "tree" and t.away < 12000:
                self.tree(t)
            elif t.kind == "car":
                self.car(t)
            elif t.away <= 0:
                left.append(t)
            elif t.kind == "ground" and t.away < 9000:          # the streets go on
                self.far.append(t)
        groups = self.grouped(houses)
        for g in groups:                        # all pictures first: the rest can then be done side by side
            for t in g:
                m, ref = self.dressed(t)
                for i, _ in m.parts:
                    self.paint(m, ref)(i)
        with ThreadPoolExecutor(min(4, os.cpu_count() or 1)) as pool:
            made = []
            for n, x in enumerate(pool.map(self.house, groups)):
                made += [x] if x else []
                if self.scene.heard:
                    self.scene.heard(.5 * (n + 1) / len(groups))
        made = self.in_sight(made)
        small = {}
        for i, (_, sides, _) in enumerate(made):
            for j, x in enumerate(sides):
                if len(x[1]) <= 64:
                    small.setdefault(len(x[1]), []).append((i, j))
        for size, all_ in small.items():        # many little pictures on one: each alone would need a table of its own
            n = 256 // size
            for k in range(0, len(all_), n * n):
                sheet = np.zeros((256, 256, 4), np.float32)
                sheet[..., 3] = 1
                for q, (i, j) in enumerate(all_[k:k + n * n]):
                    x, y = q % n * size, q // n * size
                    side, im, *bodies = made[i][1][j]
                    sheet[y:y + size, x:x + size] = im
                    made[i][1][j] = (("sheet", size, k), sheet, *((p, (uv * (size - 2) + 1 + (x, y)) / 256, t) for p, uv, t in bodies))
        for key, sides, step in made:
            self.stand(key, sides, step)
        self.built([t for t in houses if t.away < NEAR])
        for t in left:
            if t.kind != "ground":
                own, m = t.t.materials or [], t.levels[0]
                t.t.materials = [self.sunny(own[i] if i < len(own) and own[i] else r, (1, 1), street=False) for i, r in enumerate(m.materials)]
                t.t.lit = None
        self.ground([t for t in left if t.kind == "ground"])
        return left + self.far

    def look(self, key, px, kind, size=0, bumps=None, dark=None, both=True, gloss=False):
        """A picture as a material that is shown just as it is, only with the light of the hour"""
        s = self.scene
        px = np.concatenate([tone(px[..., :3]) * 255 + .5, px[..., 3:] * 255 + .5], 2).clip(0, 255).astype(np.uint8)
        data = struct.pack("<hHI", s.painted(("photo", *key), px, kind, size, bumps, dark), {"opaque": 0, "masked": 2, "alpha": 4}[kind] | 32 * both | 64 * gloss, 0xFFFFFF)
        s.materials["photo", *key] = next((v for v in s.materials.values() if v[1] == data), (len({v[0] for v in s.materials.values()}), data))
        return s.materials["photo", *key][0]

    def put(self, key, parts, far, seen, matrix=None, solid=False):
        """parts: for each version [(points, uv, triangles, material)]. solid: the light falls on it from where it comes"""
        from assets import Mesh
        s, made = self.scene, []
        for k, version in enumerate(parts):
            if k and version is parts[k - 1]:
                made.append(made[-1])
                continue
            n, pts, uv, tris = 0, [], [], []
            for i, (p, u, t, _) in enumerate(version):
                pts.append(p)
                uv.append(u)
                tris.append((i, t + n))
                n += len(p)
            pts = np.concatenate(pts).astype(np.float32)
            m = Mesh(str(key), pts, np.broadcast_to(np.array((0, 0, 1), np.float32), pts.shape).copy(), np.concatenate(uv).astype(np.float32), tris, [None] * len(version))
            if solid:
                for _, t in tris:
                    way = np.cross(pts[t[:, 1]] - pts[t[:, 0]], pts[t[:, 2]] - pts[t[:, 0]])
                    m.normals[t] = (way / np.maximum(np.linalg.norm(way, axis=1, keepdims=True), 1e-9))[:, None]
            if ("photo", key, k) not in s.meshes:
                s.meshes["photo", key, k] = (len({id(v) for v in s.meshes.values()}), *s.surface(m), m)
            made.append((s.meshes["photo", key, k][0], [x[3] for x in version]))
        if solid:
            self.light_of(len(s.placed), 14 + 1.5 * BEHIND)
        s.placed.append((made[0][0], made[1][0], made[2][0], far, seen, np.eye(4) if matrix is None else matrix, made[0][1], made[1][1], made[2][1]))

    def watched(self, at, of, many, eyes, wide=720, tall=288, give=150.0):
        """Which of many pieces can be seen, and from how near. at, of: places on them and the number of each; eyes: from where"""
        near, hits = np.full(many, 1e9), np.zeros(many, np.int32)        # half a degree each

        def one(e):
            d = at - np.float32(e)
            away = np.hypot(d[:, 0], d[:, 1])
            u = ((np.arctan2(d[:, 1], d[:, 0]) / (2 * np.pi) + .5) * wide).astype(np.int32) % wide
            v = ((np.arctan2(d[:, 2], away) / np.pi * 2 + .6) / 1.6 * tall).astype(np.int32)
            ok = np.nonzero((v >= 0) & (v < tall))[0]
            k, z = v[ok] * wide + u[ok], away[ok]
            first = np.full(wide * tall, 1e9, np.float32)
            np.minimum.at(first, k, z)
            first = first.reshape(tall, wide)
            q = np.stack([np.roll(first, s, 1) for s in (-2, -1, 1, 2)])      # a single gap between points is none
            first = np.minimum(first, np.maximum(q[:2].min(0), q[2:].min(0))).ravel()
            seen = z < first[k] * 1.03 + give
            return of[ok[seen]], np.sqrt(z[seen] ** 2 + d[ok[seen], 2] ** 2)
        with ThreadPoolExecutor(min(4, os.cpu_count() or 1)) as pool:
            for o, z in pool.map(one, eyes):
                np.minimum.at(near, o, z)
                hits += np.bincount(o, minlength=many).astype(np.int32)
        return near, hits

    def eyes(self, apart):
        """Places where one can stand, as high as the eyes of the camera"""
        flat = [t for t in self.things if t.kind == "ground" and t.away <= 0]
        walls = [t for t in self.things if t.kind == "house" and t.away <= 0]
        out, r = [], self.radius
        for x in np.arange(-r + 300, r, apart):
            for y in np.arange(-r + 300, r, apart):
                e = self.centre[:2] + (x, y)
                under = [t.high[2] for t in flat if (t.low[:2] <= e).all() and (t.high[:2] >= e).all()]
                if np.hypot(x, y) > r or not under or any((t.low[:2] < e).all() and (t.high[:2] > e).all() for t in walls):
                    continue
                out.append((*e, max(under) + 170))
        return out

    def leaned(self, t):
        """The pieces of a model"""
        least = 8000
        i = next((i for i in range(len(t.levels) - 1, -1, -1) if size_of(t.levels[i]) >= least), 0)
        if (t.ref, i) not in self.pieces:
            looks = [(k, r, self.scene.looks(r)) for k, r in enumerate(t.levels[i].materials)] if t.kind == "car" else []
            self.pieces[t.ref, i] = Lean(t.levels[i], self.shapes, {k for k, r, x in looks if x and (x.gloss or x.blend == "alpha" and "glass" in r[1].lower())})
        return self.pieces[t.ref, i]

    def built(self, houses, most=1100):
        """Houses out of their own pieces: only those that can be seen from the streets, and each as simple as it may be from there"""
        from assets import Mesh
        all_, at, of, n = [], [], [], 0
        for k, t in enumerate(houses):
            l = self.leaned(t)
            p = l.m.points @ t.t.matrix[:3, :3].T + t.t.matrix[:3, 3]
            q, w = l.spots(p, 40.0)
            at.append(q.astype(np.float32))
            of.append(w + n)
            all_.append((t, l, p, n))
            n += len(l.pieces)
        if not n:
            return
        near, hits = self.watched(np.concatenate(at), np.concatenate(of), n, self.eyes(800))
        parts_, tris_ = 0, 0
        for j, (t, l, p, first) in enumerate(all_):
            if self.scene.heard:
                self.scene.heard(.5 + .5 * (j + 1) / len(all_))
            z, on = near[first:first + len(l.pieces)], hits[first:first + len(l.pieces)] > 0
            lo, hi = np.array([p[w].min(0) for _, w, _ in l.pieces]), np.array([p[w].max(0) for _, w, _ in l.pieces])
            box, scale = {}, float(np.linalg.norm(t.t.matrix[:3, :3], axis=0).max())
            for i in np.nonzero(on & (z < NEAR + 1200))[0].tolist():
                box.setdefault(tuple(np.floor((lo[i] + hi[i]) / 2 / 900).astype(int)), []).append(i)
            m, _ = self.dressed(t)
            nrm = l.m.normals @ np.linalg.inv(t.t.matrix[:3, :3])
            nrm = nrm / np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
            flip = np.linalg.det(t.t.matrix[:3, :3]) < 0
            for c, v in box.items():
                seen = far(np.maximum(z[v], 500) / scale)
                for worth in (12, 16, 22, 30, 40, 55, 75, 100, 140, 200):        # points of the screen each triangle has to be good for
                    if self.shapes.count(l.kinds[v], seen, worth) <= most:
                        break
                parts = l.chosen(v, seen, worth)
                if not parts:
                    continue
                low, high = lo[v].min(0), hi[v].max(0)
                empty = Mesh(m.name, np.array([[x, y, z] for x in (low[0], high[0]) for y in (low[1], high[1]) for z in (low[2], high[2])], np.float32), np.float32([(0, 0, 1)] * 8), np.zeros((8, 2), np.float32), [(0, np.zeros((0, 3), np.int64))], [None])
                parts_, tris_ = parts_ + 1, tris_ + sum(len(x) for _, x in parts)
                self.place(("house", id(t), c), [Mesh(m.name, p, nrm, l.m.uv, [(k, x[:, ::-1] if flip else x) for k, x in parts], m.materials), empty], NEAR, NEAR * 1.3, stream=True)
        self.scene.note(f"houses: {parts_} parts for near by with {tris_} triangles")

    def grouped(self, houses):
        of = list(range(len(houses)))

        def root(i):
            while of[i] != i:
                i = of[i]
            return i
        for i, a in enumerate(houses):
            for j in range(i):
                if root(i) != root(j) and stacked(a, houses[j]):
                    of[root(i)] = root(j)
        out = {}
        for i, t in enumerate(houses):
            out.setdefault(root(i), []).append(t)
        return list(out.values())

    def in_sight(self, made):
        """What of the houses can be seen from where one walks, and how large. The others hide the rest, which needs no memory"""
        from assets import Mesh
        plain = lambda i: (np.zeros((1, 1, 3), np.float32), np.ones((1, 1, 1), np.float32))      # noqa: E731
        at, of, names = [], [], []
        for i, (_, sides, step) in enumerate(made):
            for n, _, body, _ in sides:
                m = Mesh("", body[0], np.broadcast_to(np.float32((0, 0, 1)), body[0].shape), body[1], [(0, body[2])], [])
                p = np.concatenate([q for q, _, _ in scatter(m, np.eye(4), float(np.clip(step * 5, 40, 250)), plain)])
                at.append(p)
                of.append(np.full(len(p), len(names)))
                names.append((i, n))
        if not at:
            return made
        at, of = np.concatenate(at), np.concatenate(of)
        near, best = self.watched(at, of, len(names), self.eyes(1100))
        keep = {names[i]: float(near[i]) for i in range(len(names)) if best[i] >= 10}
        self.scene.note(f"houses: {len(made)}, {len(keep)} of their {len(names)} sides can be seen")
        out = []
        for i, (key, sides, step) in enumerate(made):
            left = []
            for n, im, body, plain_ in sides:
                if (i, n) in keep:
                    point = max(keep[i, n], NEAR) * (1.1 + 1.3 * min(keep[i, n] / 4000, 1)) / 417      # one point of the screen, two in the distance: that leaves room for what is near
                    size = 2 ** int(np.clip(np.round(np.log2(max(np.ptp(body[0], 0)) / point)), 5, 9))
                    left.append((n, self.fit(im, size) if size < len(im) else im, body, plain_))
            if left:
                out.append((key, left, step))
        return out

    def stand(self, key, sides, step):
        versions = [[], []]
        for n, im, body, plain in sides:
            look = self.look(n if isinstance(n, tuple) else (*key, n), im, "opaque", 256 if isinstance(n, tuple) else 64)
            versions[0].append((*body, look))
            versions[1].append((*plain, look))
        if sides:
            if all(body[0] is plain[0] for _, _, body, plain in sides):
                versions[0] = versions[1]
            self.put(key, [versions[0], versions[1], versions[1]], 5000.0 + 2 * step * 100, FAR * 1.2, solid=True)

    def house(self, group):
        """How a house looks from each side it can be seen from, and the body for it"""
        from PIL import Image
        a = max(group, key=lambda t: np.prod(t.high - t.low))
        x = a.t.matrix[:3, 0] * (1, 1, 0)
        if np.linalg.norm(x) < 1e-6:
            x = np.array((1.0, 0, 0))
        x = x / np.linalg.norm(x)
        y = np.array((-x[1], x[0], 0))
        pts = [(self.dressed(t), t) for t in group]
        world = np.concatenate([m.points[np.unique(np.concatenate([q.ravel() for _, q in m.parts]))] @ t.t.matrix[:3, :3].T + t.t.matrix[:3, 3] for (m, _), t in pts])
        away = max(0.0, min(t.away for t in group))
        tall = float(np.ptp(world[:, 2]))
        if tall < (away + self.radius * .5) * .035:
            return
        step = max(10.0, (away + 2200) / 300)
        sides, key = [], (group[0].t.level, group[0].t.actor, id(group[0]))
        for n, into in enumerate((x, -x, y, -y, np.array((0, 0, -1.0)))):
            down = np.array((0, 0, -1.0)) if n < 4 else -y
            across = np.cross(into, -down)
            q = world @ np.stack([across, down, into]).T
            low, high = q.min(0), q.max(0)
            front = float(self.centre @ into)   # can anybody stand before this side?
            if n < 4 and front - self.radius - 300 > high[2] or n == 4 and (tall > 500 or away > 0):
                continue
            wide = high - low
            if min(wide[:2]) < 30:
                continue
            fine = max(step, max(wide[:2]) / 512)

            def points(e, side, veil):
                for (m, ref), t in pts:
                    i = 0 if away < 1500 else next((i for i, z in enumerate(t.levels) if size_of(z) < 30000), len(t.levels) - 1)
                    from dataclasses import replace
                    z = m if not i else replace(t.levels[i], materials=m.materials)
                    yield from scatter(z, t.t.matrix, e, self.paint(m, ref), side, veil=veil)
            v = view(points, into, low, high, fine, down, rough=0.0)
            if not (v.deep < 1e29).any():
                continue
            px = filled(developed(v, None, None))
            body = bounded(v, max(50.0, 2 * fine, away / 70), 5000, 5 if away < 6000 else 3)
            plain = bounded(v, max(150.0, 4 * fine, away / 40), 1200, 3, 90, 400)
            if body is None:
                continue
            size = [2 ** int(np.clip(np.ceil(np.log2(w / fine * .75)), 4, 9)) for w in wide[:2]]
            side = max(size)
            im = np.stack([np.asarray(Image.fromarray(px[..., c]).resize((side, side), Image.BICUBIC if side > max(px.shape[:2]) else Image.BOX)) for c in range(4)], 2)
            im[..., 3] = 1
            plain = plain or body
            turned = []
            for q, uv, t in (body, plain):
                way = np.cross(q[t[:, 1]] - q[t[:, 0]], q[t[:, 2]] - q[t[:, 0]]) @ into
                t = t[:, ::-1] if way[np.abs(way).argmax()] > 0 else t                # all look outwards
                turned.append((q + np.float32(into) * (BEHIND if away < NEAR else 0), uv, t))
            body, plain = turned if plain is not body else (turned[0], turned[0])
            sides.append((n, im, body if away < 2500 else plain, plain))
        return key, sides, step

    def light_of(self, number, off=14.0):
        """Later: what light gets to all versions of something that stands in the scene"""
        if self.hours:
            self.dark.append((number, off))

    def enlighten(self):
        """For every point how open it is to the sky, as steps of the console, and for each of HOURS a bit that says whether the sun shines on it. All at once, that is much quicker"""
        s, known, at, ways, where = self.scene, {v[0]: v[3] for v in self.scene.meshes.values()}, [], [], []
        for i, off in self.dark:
            matrix = s.placed[i][5]
            turn = np.linalg.inv(matrix[:3, :3])
            versions = [*s.placed[i][:3], *([s.near[i][0]] if i in s.near else [])]
            for n in dict.fromkeys(versions):
                way = known[n].normals @ turn
                ways.append((way / np.maximum(np.linalg.norm(way, axis=1, keepdims=True), 1e-9)).astype(np.float32))
                at.append((known[n].points @ matrix[:3, :3].T + matrix[:3, 3] + ways[-1] * off).astype(np.float32))
                where.append((i, n, versions))
        self.dark = []
        if not at:
            return
        cut = np.cumsum([len(x) for x in at])[:-1]
        q, n = np.concatenate(at), np.concatenate(ways)
        with ThreadPoolExecutor(min(4, os.cpu_count() or 1)) as pool:
            sun = list(pool.map(lambda shade: shade.light(q, 16) > .5, self.hours))
            ways = [np.maximum(n @ d, 0) for d, _ in self.dome]
            got = sum(w * x for w, x in zip(ways, pool.map(lambda x: x[1].light(q, 16), self.dome)))
        all_ = sum(ways)
        sky = .35 + .65 * np.where(all_ > .1, got / np.maximum(all_, .1), 1)
        sky, bits = np.clip(np.round((sky ** (1 / 2.2) - .3) * 10), 0, 7).astype(np.uint8), sum(x.astype(np.uint16) << k for k, x in enumerate(sun))
        for (i, n, versions), a, b in zip(where, np.split(sky, cut), np.split(bits, cut)):
            out = s.open.setdefault(i, [None] * 3)
            for k, v in enumerate(versions[:3]):
                if v == n:
                    out[k] = a, b
            if len(versions) > 3 and versions[3] == n:
                s.near[i] = *s.near[i][:2], (a, b)

    def place(self, key, versions, far, seen, matrix=None, stream=False):
        """Puts a model in up to three versions of its own points into the scene"""
        s, made = self.scene, []
        for k, m in enumerate(versions):
            if k and sum(len(x) for _, x in m.parts) == sum(len(x) for _, x in versions[k - 1].parts):
                made.append(made[-1])
                continue
            if ("own", key, k) not in s.meshes:
                from dataclasses import replace
                if not sum(len(x) for _, x in m.parts):
                    s.meshes["own", key, k] = (len({id(v) for v in s.meshes.values()}), *s.surface(m), m)
                    made.append((s.meshes["own", key, k][0], [self.lit(m.materials[0])]))
                    continue
                on, new = np.unique(np.concatenate([x.ravel() for _, x in m.parts]), return_inverse=True)
                cut = np.cumsum([x.size for _, x in m.parts])[:-1]
                m = s.weld(replace(m, points=m.points[on].astype(np.float32), normals=m.normals[on], uv=m.uv[on], parts=[(k, x.reshape(-1, 3)) for (k, _), x in zip(m.parts, np.split(new.ravel(), cut))], light=None, colours=None))
                s.meshes["own", key, k] = (len({id(v) for v in s.meshes.values()}), *s.surface(m), m)
            n, _, use, _ = s.meshes["own", key, k]
            made.append((n, [self.lit(m.materials[i] if i < len(m.materials) else None) for i in use]))
        made += [made[-1]] * (3 - len(made))
        matrix = np.eye(4) if matrix is None else matrix
        number = len(s.placed)
        self.light_of(number)
        if stream and made[0][0] != made[1][0]:  # the finest one is only read when somebody is near
            s.near[number] = made[0]
            made[0] = made[1]
        s.placed.append((made[0][0], made[1][0], made[2][0], far, seen, matrix, made[0][1], made[1][1], made[2][1]))

    def car(self, t):
        """Something closed with a lot inside: only what shows from around it"""
        m, _ = self.dressed(t)
        l = self.leaned(t)
        if t.ref not in self.around:
            p = l.m.points
            at, of = l.spots(p, 4.0)
            mid, r = (p.min(0) + p.max(0)) / 2, float(np.linalg.norm(np.ptp(p, axis=0))) / 2
            eyes = [(*(mid[:2] + np.array((np.cos(a), np.sin(a))) * (r + e)), p[:, 2].min() + h) for a in np.arange(0, 6.28, .4) for e, h in ((150, 180), (500, 260))]
            _, hits = self.watched(at.astype(np.float32), of, len(l.pieces), eyes, give=6.0)
            self.around[t.ref] = np.nonzero(hits > 1)[0].tolist()
        v, size = self.around[t.ref], float(np.linalg.norm(t.high - t.low))
        from dataclasses import replace
        made = []
        for least, most in ((.4, 9500), (2.2, 2600), (6, 800)):               # as good as it can be with so many triangles
            for off in least * 1.15 ** np.arange(28):
                parts = l.within(v, off)
                if sum(len(x) for _, x in parts) <= most:
                    break
            made.append(replace(l.m, parts=parts, materials=m.materials))
        if ("own", ("car", t.ref), 0) not in self.scene.meshes:
            self.scene.note(f"car {t.ref[1]}: " + ", ".join(str(sum(len(x) for _, x in m.parts)) for m in made) + " triangles")
        self.place(("car", t.ref), made, 1100.0, size * 30 + 3000, t.t.matrix)
        self.solid.append((t.levels[-1], t.t.matrix))

    def tree(self, t):
        s, (m, ref) = self.scene, self.dressed(t)
        key = ("tree", ref)
        if key not in self.seen:
            self.seen[key] = self.cards(m, ref)
        made = self.seen[key]
        if made:
            if t.away <= 0 and len(made[0][-1][0]) > 8 and len(made[0]) > 1:
                from assets import Mesh
                q = made[0][-1]
                self.solid.append((Mesh("trunk", q[0], q[0], q[1], [(0, q[2])], []), t.t.matrix))
            across = float(np.linalg.norm(t.high - t.low))
            self.put(key, made, 2500 + across, across * 22 + 1500, t.t.matrix)

    def cards(self, m, ref):
        leaves, p = self.scene.leaves(m), m.points
        on = np.unique(np.concatenate([q.ravel() for _, q in m.parts]))
        used = p[on]
        low, high = used.min(0), used.max(0)
        tall, mid = high[2] - low[2], (used[:, :2].max(0) + used[:, :2].min(0)) / 2
        wood = [q for i, q in m.parts if i not in leaves]
        foot = p[np.unique(np.concatenate([q.ravel() for q in wood]))] if wood else used[:0]
        foot = foot[foot[:, 2] < low[2] + .1 * tall]
        if len(foot) > 3:
            mid = foot[:, :2].mean(0)           # the pictures cross at the trunk
        big = tall > 350
        out, paint, sun = [], self.paint(m, ref), np.array((.35, .2, -.9))
        for n, angle in enumerate((0, np.pi / 3, 2 * np.pi / 3) if big else (np.pi / 4, 3 * np.pi / 4)):
            into = np.array((np.cos(angle), np.sin(angle), 0))
            down = np.array((0, 0, -1.0))
            across = np.cross(into, -down)
            q = used @ np.stack([across, down, into]).T
            lo, hi = q.min(0), q.max(0)
            step = max(hi[:2] - lo[:2]) / (256 if big else 128)
            v = view(lambda e, side, _: scatter(m, np.eye(4), e, paint), into, lo, hi, step, down)
            px = filled(developed(v, sun, None, leaves=True))
            a = self.look((*map(str, (ref,)), "card", n), self.fit(px, 256 if big else 128), "masked", 64)
            z = float(np.array((*mid, 0)) @ into)
            o = [lo[0] * across + y * down + z * into for y in (lo[1], hi[1])]
            w = (hi[0] - lo[0]) * across
            out.append((np.array([o[0], o[0] + w, o[1] + w, o[1]]), np.array([[0, 0], [1, 0], [1, 1], [0, 1]], float), np.array([[0, 1, 2], [0, 2, 3]]), a))
        few = out[:2]
        if big and leaves and (near := self.clumps(m, ref, leaves, sun)):
            trunk = self.trunk(m, leaves, low[2], tall)
            return [near + ([trunk] if trunk else []), out + ([trunk] if trunk else []), few]
        if big:
            into, down = np.array((0, 0, -1.0)), np.array((0, -1.0, 0))
            across = np.cross(into, -down)
            q = used @ np.stack([across, down, into]).T
            lo, hi = q.min(0), q.max(0)
            v = view(lambda e, side, _: scatter(m, np.eye(4), e, paint), into, lo, hi, max(hi[:2] - lo[:2]) / 256, down)
            px = filled(developed(v, sun, None, leaves=True))
            px[..., :3] *= .7
            a = self.look((*map(str, (ref,)), "card", 9), self.fit(px, 256), "masked", 128)
            for h in (.5, .72):
                o = [lo[0] * across + y * down + np.array((0, 0, low[2] + h * tall)) for y in (lo[1], hi[1])]
                w = (hi[0] - lo[0]) * across
                out.append((np.array([o[0], o[0] + w, o[1] + w, o[1]]), np.array([[0, 0], [1, 0], [1, 1], [0, 1]], float), np.array([[0, 1, 2], [0, 2, 3]]), a))
            trunk = self.trunk(m, leaves, low[2], tall)
            if trunk:
                out.append(trunk)
        return [out, few, few]

    def clumps(self, m, ref, leaves, sun, most=38):
        """A crown out of many small pictures of its own twigs, each somewhere where leaves are. None if there are too few"""
        from dataclasses import replace
        tris = [(i, q) for i, q in m.parts if i in leaves]
        at = np.concatenate([m.points[q].mean(1) for _, q in tris])
        if len(at) < 800:
            return None
        rng = np.random.default_rng(7)
        few = at[rng.choice(len(at), min(len(at), 4000), replace=False)]
        mids = [few[0]]                         # each as far as can be from those there are
        away = np.linalg.norm(few - mids[0], axis=1)
        for _ in range(most - 1):
            mids.append(few[away.argmax()])
            away = np.minimum(away, np.linalg.norm(few - mids[-1], axis=1))
        for _ in range(4):                      # then into the middle of what is around it
            of = ((few[:, None] - np.array(mids)[None]) ** 2).sum(2).argmin(1)
            mids = [few[of == k].mean(0) for k in range(len(mids)) if (of == k).any()]
        mids = np.array(mids)
        gap = np.linalg.norm(mids[:, None] - mids[None], axis=2) + np.eye(len(mids)) * 1e9
        r = float(np.median(gap.min(1))) * .95
        many = (np.linalg.norm(few[:, None] - mids[None], axis=2) < r * .8).sum(0)
        sheet, paint = np.zeros((512, 512, 4), np.float32), self.paint(m, ref)
        for n, k in enumerate(np.argsort(-many)[[0, min(3, len(mids) - 1)]]):      # two of the thickest ones are looked at
            c = mids[k]
            part = replace(m, parts=[(i, x) for i, q in m.parts if len(x := q[np.linalg.norm(m.points[q].mean(1) - c, axis=1) < r * .8])])
            into, down = np.array((.8, .6, 0)) if n else np.array((0, 1.0, 0)), np.array((0, 0, -1.0))
            q = np.array((c @ np.cross(into, -down), c @ down, c @ into))
            v = view(lambda e, side, _: scatter(part, np.eye(4), e, paint), into, q - r, q + r, 2 * r / 256, down)
            px = self.fit(filled(developed(v, sun, None, leaves=True)), 256)
            px[..., 3] = np.clip(px[..., 3] * 1.5, 0, 1)
            px[0, :, 3] = px[-1, :, 3] = px[:, 0, 3] = px[:, -1, 3] = 0
            for j, light in enumerate((1.5, .62)):
                sheet[n * 256:n * 256 + 256, j * 256:j * 256 + 256] = px * (light, light, light, 1)
        look = self.look((*map(str, (ref,)), "twigs"), sheet, "masked", 256)
        mid, half = (mids.min(0) + mids.max(0)) / 2, np.maximum(np.ptp(mids, axis=0) / 2, 1)
        pts, uv, out = [], [], []
        for k, c in enumerate(mids):
            d = (c - mid) / half
            lit = d[2] * .8 - float(d[:2] @ sun[:2]) * .4 + .5 * (np.linalg.norm(d) - .6) > .1          # above, outside and towards the sun
            a = np.arctan2(d[1], d[0]) + rng.uniform(-.5, .5)
            for turn in (0, 1.57):
                right = np.array((-np.sin(a + turn), np.cos(a + turn), rng.uniform(-.25, .25)))
                up = np.array((-np.cos(a + turn) * .45, -np.sin(a + turn) * .45, 1.0))
                s = r * rng.uniform(1.0, 1.3)
                flip, x, y = rng.integers(2), 0 if lit else .5, .5 * rng.integers(2)
                u0, u1 = (x + .5, x) if flip else (x, x + .5)
                n = len(pts)
                pts += [c - right * s + up * s, c + right * s + up * s, c + right * s - up * s, c - right * s - up * s]
                uv += [(u0, y), (u1, y), (u1, y + .5), (u0, y + .5)]
                out += [(n, n + 1, n + 2), (n, n + 2, n + 3)]
        return [(np.array(pts, np.float32), np.array(uv, np.float32), np.array(out), look)]

    @staticmethod
    def fit(px, side):
        from PIL import Image
        return np.stack([np.asarray(Image.fromarray(px[..., c]).resize((side, side), Image.BOX if side < min(px.shape[:2]) else Image.BILINEAR)) for c in range(4)], 2)

    def trunk(self, m, leaves, ground, tall):
        """Rings around the wood, as high as it is one piece"""
        wood = [(i, q) for i, q in m.parts if i not in leaves] or [(i, q) for i, q in m.parts if "trunk" in str(m.materials[i] if i < len(m.materials) else "").lower()]
        if not wood:
            return None
        from dataclasses import replace
        p = np.concatenate([a for a, _, _ in scatter(replace(m, parts=wood), np.eye(4), tall / 150, lambda i: (np.zeros((1, 1, 3), np.float32), np.ones((1, 1, 1), np.float32)))])
        rings = []
        for h in np.linspace(0, .6, 9):
            q = p[np.abs(p[:, 2] - ground - h * tall) < tall * .02]
            if len(q) < 8:
                break
            c = np.median(q[:, :2], 0)
            r = float(np.percentile(np.linalg.norm(q[:, :2] - c, axis=1), 70))
            if r > tall * .06 or rings and r > rings[-1][2] * 1.6:
                break
            rings.append((c, ground + h * tall, r))
        if len(rings) < 2:
            return None
        pts, uv, tris, n = [], [], [], 6
        for k, (c, z, r) in enumerate(rings):
            for j in range(n + 1):
                a = j * 2 * np.pi / n
                pts.append((c[0] + r * np.cos(a), c[1] + r * np.sin(a), z))
                uv.append((j / n * max(1, round(rings[0][2] * 6.28 / 100)), -z / 150))
                if k and j < n:
                    o = (k - 1) * (n + 1) + j
                    tris += [(o, o + 1, o + n + 2), (o, o + n + 2, o + n + 1)]
        ref = m.materials[wood[0][0]] if wood[0][0] < len(m.materials) else None
        return np.array(pts, np.float32), np.array(uv, np.float32), np.array(tris), self.scene.materials[key][0] if (key := self.sunny(ref, .34)) != ref else self.scene.material(ref)

    def lit(self, ref):
        """The material of a thing that stands in the sun, as bright as it is where all of its light gets to"""
        key = self.sunny(ref, (1, 1), street=False)
        return self.scene.materials[key][0] if key != ref else self.scene.material(ref)

    def sunny(self, ref, part=1.0, street=True):
        """What lies on the ground with the light of the sun worked in, as a material of its own"""
        from assets import PakError, texture
        s, m = self.scene, self.scene.looks(ref)
        key = ("photo", "sunny", part, *ref) if ref else None
        glass = not street and m and m.blend == "alpha" and "glass" in ref[1].lower() and not (m.texture and m.texture[0])
        if not m or m.unlit or m.blend not in ("opaque", "masked") and not glass:
            return ref
        if key not in s.materials:
            px, size = None, 512 if street else 1024
            if m.texture and m.texture[0] and not s.covers(m):
                try:
                    px = np.asarray(texture(s.loader, *m.texture, most=size).image(size)).astype(np.float32) / 255
                except PakError:
                    return ref
                px = np.concatenate([px[..., :3] ** 2.2, px[..., 3:] if px.shape[2] > 3 and m.blend == "masked" else np.ones_like(px[..., :1])], 2)
                if m.colour and np.ptp(px[..., :3].mean((0, 1))) < .08:
                    px[..., :3] *= np.array(m.colour[:3], np.float32)
            elif m.colour and street:
                px = np.ones((8, 8, 4), np.float32) * np.float32((*m.colour[:3], 1))
            elif not street:
                c, thick = s.paint(SimpleNamespace(materials=[ref]), 0)
                px = np.concatenate([np.broadcast_to(c, (max(len(c), len(thick)), max(c.shape[1], thick.shape[1]), 3)), np.broadcast_to(thick, (max(len(c), len(thick)), max(c.shape[1], thick.shape[1]), 1))], 2).astype(np.float32) if c.shape[:2] == thick.shape[:2] or 1 in (len(c), len(thick)) else None
            if px is None:
                return ref
            if not street:
                px[..., :3] = np.minimum(px[..., :3], .8) * (SKY + SUN) + .012
                if np.ptp(px, axis=(0, 1)).max() < .01:          # the same everywhere: no picture needed
                    c = (tone(px[0, 0, :3]) * 255 + .5).clip(0, 255).astype(int)
                    data = struct.pack("<hHI", -1, (32 if m.both else 0) | (64 if m.gloss or glass else 0), int(c[0]) << 16 | int(c[1]) << 8 | int(c[2]))
                    s.materials[key] = next((v for v in s.materials.values() if v[1] == data), (len({v[0] for v in s.materials.values()}), data))
                    return key
                self.look(key[1:], px, m.blend, 0, m.bumps, m.dark, both=m.both, gloss=m.gloss)
                return key
            px[..., :3] = np.minimum(px[..., :3], .62) * (SKY + SUN * max(float(-self.sun[2]), 0)) + .035 * SUN      # nothing on a street is whiter than worn paint, and all of it shines a little
            px[..., :3] *= part                 # of the light that comes there
            self.look(key[1:], px, m.blend, 0, m.bumps if min(px.shape[:2]) > 8 else None, m.dark if min(px.shape[:2]) > 8 else None)
        return key

    def stuck(self, v, p, on, stuck):
        """What is stuck onto the ground: patches, oil, lids. A picture of colour and cover, like the view"""
        out = np.zeros((*on.shape, 4), np.float32)
        where = np.zeros((*on.shape, 3), np.float32)
        where[on] = p
        where[~on] = 1e9
        light = SKY + SUN * max(float(-self.sun[2]) / float(np.linalg.norm(self.sun)), 0)
        h, w = on.shape
        for m, ref in stuck:
            if abs(m[2, 0]) < .7 * np.linalg.norm(m[:3, 0]) or abs(np.linalg.det(m[:3, :3])) < 1e-3:       # on a wall
                continue
            half = np.abs(m[:3, :3]).sum(1)
            k = np.array([[a * half[0], b * half[1], 0] for a in (-1, 1) for b in (-1, 1)]) + m[:3, 3] - v.origin
            x, y = k @ v.across / v.step, k @ v.down / v.step
            x0, x1, y0, y1 = max(int(x.min()), 0), min(int(x.max()) + 2, w), max(int(y.min()), 0), min(int(y.max()) + 2, h)
            if x0 >= x1 or y0 >= y1:
                continue
            if ref not in self.patches:
                self.patches[ref] = self.patch(ref)
            px = self.patches[ref]
            if px is None:
                continue
            px = coarse(px, 2 * min(np.linalg.norm(m[:3, 1]), np.linalg.norm(m[:3, 2])), v.step)
            q = (where[y0:y1, x0:x1] - m[:3, 3]) @ np.linalg.inv(m[:3, :3]).T
            ok = (np.abs(q[..., 1:]) < 1).all(2) & (np.abs(q[..., 0]) < 1 + 30 / np.linalg.norm(m[:3, 0]))     # a little deeper than it says: the ground is not quite where it was
            a, b = ((q[..., 2] * .5 + .5) * px.shape[1]).astype(int).clip(0, px.shape[1] - 1), ((q[..., 1] * .5 + .5) * px.shape[0]).astype(int).clip(0, px.shape[0] - 1)
            new = px[b, a]
            top, old = np.where(ok, new[..., 3], 0)[..., None], out[y0:y1, x0:x1]
            both = top + old[..., 3:] * (1 - top)
            out[y0:y1, x0:x1] = np.concatenate([((new[..., :3] * light + .03 * SUN) * top + old[..., :3] * old[..., 3:] * (1 - top)) / np.maximum(both, 1e-4), both], 2)
        return out

    def patch(self, ref):
        from assets import PakError, sticker, texture
        try:
            s = sticker(self.scene.loader, *ref)
            px = texture(self.scene.loader, *s["texture"]).image(128).astype(np.float32) / 255 if s.get("texture") else np.ones((1, 1, 4), np.float32) * .2
            over = texture(self.scene.loader, *s["cover"]).image(128).astype(np.float32) / 255 if s.get("cover") else px
        except PakError:
            return None
        over = over[..., 3] if over.shape[2] > 3 and np.ptp(over[..., 3]) > .02 else over[..., 0]
        c = px[..., :3] ** 2.2 * np.array(s.get("colour", (1, 1, 1)), np.float32)
        h, w = max(c.shape[0], over.shape[0]), max(c.shape[1], over.shape[1])
        bigger = lambda q: q[np.arange(h) * q.shape[0] // h][:, np.arange(w) * q.shape[1] // w]        # noqa: E731
        return np.concatenate([bigger(c), bigger(over)[..., None]], 2).astype(np.float32)

    def ground(self, flat):
        """The shadows that lie on the ground, as a dark picture over it"""
        if not flat or not self.hours:
            return
        from assets import Mesh, stickers
        r, c = self.radius, self.centre
        low, high = min(t.low[2] for t in flat) - 10, max(t.high[2] for t in flat) + 10
        plain = lambda i: (np.zeros((1, 1, 3), np.float32), np.ones((1, 1, 1), np.float32))      # noqa: E731
        stuck = stickers(self.scene.loader, self.scene.levels, lambda m: np.hypot(*(m[:2, 3] - c[:2])) < r + 600)
        side, n = 1024, max(1, int(np.ceil(2 * r / 9000)))
        for i in range(n):
            for j in range(n):
                x0, y0, e = c[0] - r + i * 2 * r / n, c[1] - r + j * 2 * r / n, 2 * r / n
                step = e / (side / 2)
                here = [(t, got) for t in flat if t.low[0] < x0 + e and t.high[0] > x0 and t.low[1] < y0 + e and t.high[1] > y0 and (got := self.covered(t, x0, y0, e))]
                v = view(lambda q, s, _: (x for _, (p, uv, tri) in here for x in scatter(Mesh("", p, np.broadcast_to(np.float32((0, 0, 1)), p.shape), uv, [(0, tri)], []), np.eye(4), q, plain)),
                         (0, 0, -1), (x0, -y0 - e, -high), (x0 + e, -y0, -low), step, (0, -1, 0), 1)
                on = v.deep < 1e29
                if not on.any():
                    continue
                yy, xx = np.nonzero(on)
                p = v.origin + (xx[:, None] + .5) * v.step * v.across + (yy[:, None] + .5) * v.step * v.down + v.deep[on][:, None] * v.into
                dirt, day, seen = self.stuck(v, p, on, stuck), [], np.zeros(on.shape, bool)      # below the shadow
                free = sum(float(d[2]) * shade.light(p + (0, 0, 5), 12) for d, shade in self.dome) / sum(float(d[2]) for d, _ in self.dome)       # how much of the sky gets there
                for shade in self.hours:
                    a = np.zeros(on.shape, np.float32)
                    a[on] = 1 - .6 * shade.light(p + (0, 0, 4), 10) - .4 * np.minimum(free * 1.15, 1)
                    a = np.clip(a, 0, .9)[..., None]
                    both = 1 - (1 - a) * (1 - dirt[..., 3:])
                    px = np.concatenate([(np.where(dirt[..., :3].max(2, keepdims=True) < .03, 0, dirt[..., :3]) * dirt[..., 3:] * (1 - a)) / np.maximum(both, 1e-4), both], 2).astype(np.float32)
                    seen |= px[..., 3] > .03
                    day.append(np.concatenate([tone(px[..., :3]) * 255 + .5, px[..., 3:] * 255 + .5], 2).clip(0, 255).astype(np.uint8))
                looks = []
                for k in (0, 1):                # two pictures at once, one fades into the other: this one for every second hour
                    looks.append(self.look(("shadow", i, j, k), px, "alpha", 512))
                    t = self.scene.textures["made", "photo", "shadow", i, j, k, 1]
                    t.day, t.turn, t.px, t.least = day, k, day[4 - k], 512
                for t, (pts, uv, tri) in here:
                    a, b = np.floor(uv[tri].min(1) * seen.shape[::-1]).astype(int), np.ceil(uv[tri].max(1) * seen.shape[::-1]).astype(int) + 1
                    tri = tri[[seen[y0_:y1_, x0_:x1_].any() for (x0_, y0_), (x1_, y1_) in zip(np.maximum(a - 1, 0), b)]]      # where nothing lies nothing is drawn
                    if not len(tri):
                        continue
                    on, tri = np.unique(tri, return_inverse=True)
                    got = pts[on], uv[on], tri.reshape(-1, 3)
                    for look in looks:
                        self.put(("shadow", i, j, id(t)), [[(*got, look)]] * 3, 1e5, 9000 + float(np.linalg.norm(t.high - t.low)))

    def covered(self, t, x0, y0, e):
        """The triangles of a piece of ground cut at a square, with their places on its picture"""
        m = t.levels[0]
        p = m.points @ t.t.matrix[:3, :3].T + t.t.matrix[:3, 3]
        tris = np.concatenate([q for _, q in m.parts])
        a = p[tris]
        up = np.cross(a[:, 1] - a[:, 0], a[:, 2] - a[:, 0])
        lo, hi = a.min(1), a.max(1)
        a = a[(np.abs(up[:, 2]) > .5 * np.linalg.norm(up, axis=1)) & (lo[:, 0] < x0 + e) & (hi[:, 0] > x0) & (lo[:, 1] < y0 + e) & (hi[:, 1] > y0)]
        out = []
        for poly in a:
            poly = list(poly)
            for axis, edge, sign in ((0, x0, 1), (0, x0 + e, -1), (1, y0, 1), (1, y0 + e, -1)):
                new = []
                for k, q in enumerate(poly):
                    b = poly[k - 1]
                    d, f = sign * (q[axis] - edge), sign * (b[axis] - edge)
                    if (d >= 0) != (f >= 0):
                        new.append(b + (q - b) * (f / (f - d)))
                    if d >= 0:
                        new.append(q)
                poly = new
                if len(poly) < 3:
                    break
            if len(poly) >= 3:
                out += [(poly[0], poly[k], poly[k + 1]) for k in range(1, len(poly) - 1)]
        if not out:
            return None
        q = np.array(out).reshape(-1, 3)
        k, at = np.unique(np.round(q, 1), axis=0, return_inverse=True)
        tri = at.reshape(-1, 3)
        tri = tri[(tri[:, 0] != tri[:, 1]) & (tri[:, 1] != tri[:, 2]) & (tri[:, 0] != tri[:, 2])]
        if not len(tri):
            return None
        uv = np.stack([(k[:, 0] - x0) / e, (y0 + e - k[:, 1]) / e], 1) * .996 + .002        # not over its edge, where it begins again
        k = k + (0, 0, .6)
        return k.astype(np.float32), uv.astype(np.float32), tri
