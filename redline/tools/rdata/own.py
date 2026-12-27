"""The tracks and cars that belong to Redline Atlas itself. Everything is computed here.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from . import drive
from .scene import Block, Car, Mesh, Mover, Quads, Sky, Track

STEP, HALF = 6.0, 7.0                   # metres between two nodes; half the width of the road
LAT = np.array((-110, -62, -32, -17, -10.5, -HALF, 0, HALF, 10.5, 17, 32, 62, 110.0))


# ------------------------------------------------------------- pictures
def _noise(rng, n, cells):
    """soft noise that repeats, 0..1"""
    g = rng.random((cells, cells))
    x = np.arange(n) * cells / n
    i, f = x.astype(int), x % 1
    f = f * f * (3 - 2 * f)
    a = g[i][:, i] * (1 - f) + g[i][:, (i + 1) % cells] * f
    b = g[(i + 1) % cells][:, i] * (1 - f) + g[(i + 1) % cells][:, (i + 1) % cells] * f
    return a * (1 - f[:, None]) + b * f[:, None]


def _ground(rng, a, b, n=128, fine=.5):
    k = _noise(rng, n, 4) * .4 + _noise(rng, n, 16) * .35 + rng.random((n, n)) * .25 * fine * 2
    k = ((k - k.min()) / np.ptp(k))[..., None]
    c = np.array(a) * (1 - k) + np.array(b) * k
    return np.dstack((c, np.full((n, n), 255))).astype(np.uint8)


def _road(rng, line, edge):
    t = _ground(rng, (66, 68, 74), (92, 94, 98), 128, .8)
    y = np.arange(128)
    for x in (6, 119):
        t[:, x:x + 3, :3] = edge
    t[(y // 32) % 2 == 0, 63:66, :3] = line
    for x in (30, 95):                          # where the wheels roll
        t[:, x - 8:x + 8, :3] = (t[:, x - 8:x + 8, :3] * .88).astype(np.uint8)
    return t


def _tree(rng, dark, light, kind):
    n = 128
    im = Image.new("RGBA", (n, n), (*dark, 0))
    d = ImageDraw.Draw(im)
    d.rectangle((60, 78, 67, 127), fill=(78, 58, 44, 255))
    if kind == "pine":
        for k in range(5):
            w, y = 12 + k * 9, 6 + k * 20
            c = tuple(int(a + (b - a) * (4 - k) / 5) for a, b in zip(dark, light))
            d.polygon([(64, y - 6), (64 - w, y + 26), (64 + w, y + 26)], fill=(*c, 255))
    else:
        for _ in range(70):
            a, r = rng.random() * 6.28, rng.random() ** .5
            x, y, s = 64 + np.cos(a) * r * 44, 48 + np.sin(a) * r * 36, rng.integers(7, 15)
            k = np.clip(.9 - (y - 12) / 90 + rng.random() * .3 - .1, 0, 1)
            d.ellipse((x - s, y - s, x + s, y + s), fill=(*(int(p + (q - p) * k) for p, q in zip(dark, light)), 255))
    return np.asarray(im).copy()


def _wall(rng, wall, glass, lit, share):
    im = Image.new("RGBA", (128, 128), (*wall, 255))
    d = ImageDraw.Draw(im)
    for i in range(4):
        for j in range(4):
            x, y = i * 32 + 7, j * 32 + 7
            d.rectangle((x, y, x + 18, y + 19), fill=(*(lit if rng.random() < share else glass), 255))
            d.line((x, y + 20, x + 18, y + 20), fill=tuple(int(c * .6) for c in wall) + (255,), width=2)
    return np.asarray(im).copy()


def _panel(paint):
    im = Image.new("RGBA", (128, 128), (0, 0, 0, 255))
    paint(ImageDraw.Draw(im))
    return np.asarray(im).copy()


def _rail(d):
    d.rectangle((0, 0, 128, 128), fill=(150, 156, 164))
    for y, c in ((20, 200), (52, 110), (76, 210), (108, 96)):
        d.rectangle((0, y, 128, y + 16), fill=(c, c, c + 6))
    d.rectangle((0, 0, 9, 128), fill=(90, 94, 100))


def _bend(d):
    d.rectangle((0, 0, 128, 128), fill=(196, 40, 44))
    for x in (10, 66):
        d.polygon([(x, 14), (x + 22, 14), (x + 48, 64), (x + 22, 114), (x, 114), (x + 26, 64)], fill=(244, 244, 238))


def _gantry(d):
    for i in range(16):
        for j in range(16):
            d.rectangle((i * 8, j * 8, i * 8 + 7, j * 8 + 7), fill=(240, 240, 240) if (i + j) % 2 else (24, 24, 30))


def _ridge(rng, n, height, rough):
    """a line of hills that closes round the track, 0..1"""
    a, y = np.arange(n) * 2 * np.pi / n, np.zeros(n)
    for k in (1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 144):
        y += np.cos(k * a + rng.uniform(0, 6.28)) * rng.uniform(.5, 1) / k ** (1.35 - rough)
    return height * (.62 + .38 * y / np.abs(y).max())


def around(th) -> Sky:
    """eight pictures of what is far away, and the clouds"""
    rng, n, h = np.random.default_rng(th["seed"] + 100), 1024, 128
    im, row = np.zeros((h, n, 4), np.float32), np.arange(h)[:, None]
    low = np.array(th["sky"][1], float)
    for i, (height, rough, colour, mist) in enumerate(th["ridges"]):
        top = h - 1 - _ridge(rng, n, height, rough) * (h - 6)
        if th["sea"] and i == len(th["ridges"]) - 1:             # the open sea to the west
            a = np.arange(n) / n
            k = np.clip(np.minimum(a - .48, 1 - a) / .06, 0, 1)
            top = top + (np.maximum(top, h - 9) - top) * k * k * (3 - 2 * k)
        inside = row >= top[None]
        grain = _noise(rng, n, 64)[:h] * .5 + _noise(rng, n, 128)[:h] * .5
        side = np.clip(np.gradient(np.convolve(np.tile(top, 3), np.ones(9) / 9, "same")[n:2 * n]) * .8, -.35, .35)
        c = np.array(colour, float) * (.78 + .34 * grain + side[None])[..., None]
        k = np.clip(mist + (row - top[None]) / h * .5, 0, .92)[..., None]
        im[inside] = np.dstack((c * (1 - k) + low * k, np.full((h, n), 255)))[inside]
    if th["seed"] == 37:                        # a town with lit windows
        d = Image.fromarray(im.clip(0, 255).astype(np.uint8))
        draw = ImageDraw.Draw(d)
        for x in range(0, n, 12):
            if rng.random() < .8:
                w, t = int(rng.integers(9, 22)), int(rng.integers(14, 84) * (.45 + .55 * abs(np.sin(x / n * 9))))
                shade = int(rng.integers(16, 34))
                draw.rectangle((x, h - t, min(x + w, n - 1), h), fill=(shade, shade, shade + 16, 255))
                for wx in range(x + 2, min(x + w - 1, n - 1), 3):
                    for wy in range(h - t + 3, h - 8, 4):
                        if rng.random() < .3:
                            draw.point((wx, wy), fill=(255, 214, 130, 255) if rng.random() < .8 else (190, 220, 255, 255))
        im = np.asarray(d).astype(np.float32)
    im = im.clip(0, 255).astype(np.uint8)
    k = np.zeros((64, 64))
    for cells, a in ((3, .5), (6, .28), (12, .15), (24, .07)):
        k += a * _noise(rng, 64, cells)
    k = np.clip((k - .46) * 3.2, 0, 1)
    clouds = np.dstack([k * 200 * c for c in (.98, .98, 1)] + [np.full((64, 64), 255)]).astype(np.uint8)
    return Sky([im[:, 128 * i:128 * i + 128] for i in range(8)], clouds, -.05, .30 if th["seed"] == 23 else .22, 0.0, th["sky"])


# --------------------------------------------------------------- tracks
THEMES = [
    dict(name="CAPE MERIDIAN", seed=11, ridges=((.55, .25, (112, 138, 168), .45), (.34, .3, (84, 118, 92), .2)),
         radius=560, sky=((52, 116, 200), (206, 222, 232)), light=(1.0, .98, .92), shade=(.50, .56, .68),
         ground=((86, 124, 58), (134, 158, 80)), far=((180, 160, 120), (150, 128, 96)), tree=((40, 84, 44), (122, 168, 76), "round"),
         hill=16, sea=True, density=.55, houses=.10, line=(236, 236, 230), edge=(236, 236, 230), rail=.55),
    dict(name="COPPER PASS", seed=23, ridges=((.95, .35, (142, 104, 112), .42), (.62, .4, (128, 82, 62), .2), (.34, .3, (92, 74, 48), .1)),
         radius=500, sky=((70, 72, 130), (246, 176, 120)), light=(1.0, .84, .66), shade=(.46, .42, .56),
         ground=((120, 100, 58), (168, 132, 72)), far=((126, 112, 104), (92, 82, 84)), tree=((110, 48, 28), (232, 142, 52), "round"),
         hill=44, sea=False, density=.75, houses=.04, line=(240, 196, 60), edge=(230, 226, 214), rail=.7),
    dict(name="NIGHT HARBOUR", seed=37, ridges=((.4, .2, (30, 30, 52), .3),),
         radius=430, sky=((8, 10, 26), (44, 38, 70)), light=(.52, .54, .74), shade=(.24, .26, .42),
         ground=((70, 72, 80), (96, 98, 106)), far=((58, 60, 70), (74, 76, 86)), tree=((18, 40, 38), (44, 88, 70), "pine"),
         hill=6, sea=True, density=.12, houses=.62, line=(236, 236, 230), edge=(240, 200, 70), rail=.35),
]
ROAD, SIDE, FAR, TREE, WALL, ROOF, RAIL, BEND, GANTRY, SEA, LAMP = range(11)


def _centre(th, rng):
    a = np.linspace(0, 2 * np.pi, 6000, endpoint=False)
    r = 1 + sum(rng.uniform(.035, .075) * (3.2 / k) * np.cos(k * a + rng.uniform(0, 6.28)) for k in (2, 3, 4, 5, 7))
    p = np.stack((np.sin(a) * r, np.cos(a) * r), -1) * th["radius"]
    s = np.concatenate(([0], np.cumsum(np.linalg.norm(np.roll(p, -1, 0) - p, axis=1))))
    n = int(s[-1] / STEP) // 8 * 8
    at = np.linspace(0, s[-1], n, endpoint=False)
    p = np.stack([np.interp(at, s, np.append(p[:, k], p[0, k])) for k in (0, 1)], -1)
    b = np.linspace(0, 2 * np.pi, n, endpoint=False)
    y = sum(rng.uniform(.4, 1) / k * np.cos(k * b + rng.uniform(0, 6.28)) for k in (1, 2, 3, 5, 8, 11)) * th["hill"] * .45
    return np.stack((p[:, 0], y - y.min() + 6, p[:, 1]), -1)


class _Part:
    def __init__(self):
        self.v, self.c, self.q, self.n = [], [], {}, 0

    def add(self, v, c, quads, tex, uv, to):
        self.v.append(np.asarray(v, np.float32))
        self.c.append(np.asarray(c, np.float32))
        q = np.asarray(quads, int).reshape(-1, 4) + self.n
        self.n += len(v)
        for t in to:
            self.q.setdefault(t, []).append(Quads(q, np.full(len(q), tex), np.asarray(uv, np.float32).reshape(-1, 4, 2)))

    def box(self, at, right, ahead, w, h, d, tex, top, light, shade, tile):
        c = [np.array(at) + right * x * w + ahead * z * d for x, z in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
        for k in range(4):
            a, b = c[k], c[(k + 1) % 4]
            up = np.array((0, h, 0))
            wide = max(1, round(np.linalg.norm(b - a) / tile))
            tall = max(1, round(h / tile))
            glow = light if k % 2 else shade
            self.add([a, a + up, b + up, b], [glow] * 4, [0, 1, 2, 3], tex, [(0, tall), (0, 0), (wide, 0), (wide, tall)], ("high", "low"))
        self.add([p + (0, h, 0) for p in c], [light] * 4, [0, 1, 2, 3], top, [(0, 0), (1, 0), (1, 1), (0, 1)], ("high", "low"))

    def block(self):
        return Block(np.concatenate(self.v), (np.concatenate(self.c) * 255).clip(0, 255).astype(np.uint8),
                     *(Quads.join(self.q.get(k, [])) for k in ("high", "low", "road")))


def _still(at, yaw=0.0):
    return np.array([(*at, 0, np.sin(yaw / 2), 0, np.cos(yaw / 2))])


def _round_trip(middle, a, b, n, y=None, ahead=True):
    """an oval; the bow goes first"""
    t = np.arange(n) * 2 * np.pi / n
    at = np.stack((middle[0] + a * np.sin(t), np.full(n, middle[1]) if y is None else middle[1] + y * np.sin(2 * t), middle[2] + b * np.cos(t)), -1)
    yaw = np.arctan2(a * np.cos(t), -b * np.sin(t)) if ahead else np.zeros(n)
    return np.column_stack((at, np.zeros(n), np.sin(yaw / 2), np.zeros(n), np.cos(yaw / 2)))


def _movers(th, grid, pos, right, light, shade):
    """wind turbines that turn, a balloon, a ship that goes to and fro"""
    x, y, z = np.eye(3)
    out, mid, tone = [], pos.mean(0), (light + shade) / 2

    def slab(p, a, b, c, tex, glow):
        p.add([a, b, b + c, a + c], [glow] * 4, [0, 1, 2, 3], tex, [(0, 1), (0, 0), (1, 0), (1, 1)], ("high", "low"))
    if th["seed"] != 37:
        tower, rotor = _Part(), _Part()
        for k in range(6):
            a, b = (np.array((np.sin(t), 0, np.cos(t))) for t in (k * np.pi / 3, (k + 1) * np.pi / 3))
            tower.add([a * 1.5 - y * 4, a * .8 + y * 34, b * .8 + y * 34, b * 1.5 - y * 4], [light if k < 3 else shade * 1.2] * 4, [0, 1, 2, 3], LAMP, [(0, 0)] * 4, ("high", "low"))
        tower.box(y * 33.4 + z * .6, x, z, 1, 2, 2.2, LAMP, LAMP, light, shade, 9)
        for k in range(3):
            t = k * 2 * np.pi / 3
            up, side = np.array((np.sin(t), np.cos(t), 0)), np.array((np.cos(t), -np.sin(t), 0))
            rotor.add([-side * .9 + up, up * 17 - side * .25, up * 17 + side * .25, side * .9 + up], [light, light, tone, tone], [0, 1, 2, 3], LAMP, [(0, 0)] * 4, ("high", "low"))
        n = len(pos)
        for i in (n // 14, n // 14 + 14, n // 14 + 28, n * 5 // 8):
            foot = grid[i % n, -2]                      # inside, up the hill
            d = pos[i % n] - foot
            yaw = float(np.arctan2(d[0], d[2]))
            out.append(Mover(tower.block(), _still(foot, yaw), 1.0))
            t = np.arange(24) * np.pi / 12
            c, s = np.cos(yaw / 2), np.sin(yaw / 2)
            hub = foot + (np.sin(yaw) * 3.1, 34.4, np.cos(yaw) * 3.1)
            out.append(Mover(rotor.block(), np.column_stack((np.tile(hub, (24, 1)), s * np.sin(-t / 2), s * np.cos(t / 2), c * np.sin(-t / 2), c * np.cos(t / 2))), .16 + i % 3 * .02))
        ball, ring = _Part(), ((-6.5, 1.2), (-3.5, 4.6), (0, 6.2), (3.6, 5.2), (6, 2.6), (6.8, 0))
        for (h0, r0), (h1, r1) in zip(ring, ring[1:]):
            for k in range(10):
                a, b = (np.array((np.sin(t), 0, np.cos(t))) for t in (k * np.pi / 5, (k + 1) * np.pi / 5))
                glow = np.array(((.95, .25, .16), (1, .92, .8), (.98, .7, .16))[(k + (h0 > 0)) % 3]) * (.72 + .28 * h1 / 7)
                ball.add([a * r0 + y * h0, a * r1 + y * h1, b * r1 + y * h1, b * r0 + y * h0], [glow] * 4, [0, 1, 2, 3], LAMP, [(0, 0)] * 4, ("high", "low"))
        ball.box(-y * 11, x, z, .9, 1.4, .9, ROOF, ROOF, light, shade, 3)
        out.append(Mover(ball.block(), _round_trip(mid + y * (52 + th["hill"]), th["radius"] * .72, th["radius"] * .6, 24, 9, False), 14.0))
    if th["sea"]:
        ship = _Part()
        low, high = np.array((.55, .14, .13)) * tone * 1.6, light
        hull = [(-20, 5), (14, 5), (25, 0)]
        for s in (-1, 1):
            for (z0, w0), (z1, w1) in zip(hull, hull[1:]):
                a, b = np.array((s * w0, -1, z0)), np.array((s * w1, -1, z1))
                ship.add([a, a + (0, 4.4, 0), b + (0, 4.4, 0), b], [low] * 4, [0, 1, 2, 3], LAMP, [(0, 0)] * 4, ("high", "low"))
        ship.add([(-5, 3.3, -20), (-5, 3.3, 14), (5, 3.3, 14), (5, 3.3, -20)], [tone] * 4, [0, 1, 2, 3], ROOF, [(0, 0), (0, 4), (1, 4), (1, 0)], ("high", "low"))
        ship.add([(-5, 3.3, 14), (0, 3.4, 25), (5, 3.3, 14), (5, 3.3, 14)], [tone] * 4, [0, 1, 2, 3], ROOF, [(0, 0), (0, 1), (1, 1), (1, 0)], ("high", "low"))
        slab(ship, np.array((-5, -1, -20.0)), np.array((-5, 3.4, -20.0)), np.array((10.0, 0, 0)), LAMP, low)
        ship.box(y * 3.3 - z * 12, x, z, 4, 7, 5, WALL, ROOF, high, shade, 6)
        ship.box(y * 10 - z * 12, x, z, 1.2, 4, 1.6, BEND, ROOF, high, shade, 4)
        sea = grid[:, 0][np.argmin(np.where(grid[:, 0, 1] < 0, np.abs(np.arange(len(pos)) - len(pos) * .06), 1e9))]
        far = sea - mid
        far = far / np.hypot(far[0], far[2])
        out.append(Mover(ship.block(), _round_trip((sea[0] + far[0] * 150, -1.2, sea[2] + far[2] * 150), 90, 90, 24), 9.0))
    return out


def track(th) -> Track:
    rng = np.random.default_rng(th["seed"])
    pos = _centre(th, rng)
    n = len(pos)
    ahead = np.roll(pos, -1, 0) - np.roll(pos, 1, 0)
    ahead[:, 1] = 0
    ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
    right = np.stack((ahead[:, 2], np.zeros(n), -ahead[:, 0]), -1)
    turn = np.cross(np.roll(ahead, 3, 0), np.roll(ahead, -3, 0))[:, 1] / (6 * STEP)        # curvature, right is positive
    bank = np.convolve(np.tile(np.clip(-turn * 14, -.09, .09), 3), np.ones(9) / 9, "same")[n:2 * n]
    # heights across: the road leans, the land rises to the left of it or falls to the sea on the right
    wave = np.array([_noise(rng, 256, c) for c in (5, 9)]).mean(0)
    grid = np.empty((n, len(LAT), 3))
    for j, lat in enumerate(LAT):
        grid[:, j] = pos + right * lat
        far = max(0, abs(lat) - 10.5)
        w = wave[(np.arange(n) * 256 // n) % 256, (j * 37) % 256] - .35
        rise = (.42 if lat > 0 else -.30 if th["sea"] else .5) * far * th["hill"] / 20       # inside is to the right: clockwise
        grid[:, j, 1] += lat * bank if abs(lat) <= 10.5 else np.sign(lat) * 10.5 * bank + rise + w * far * .35 * min(1, th["hill"] / 12)
        if th["sea"]:
            grid[:, j, 1] = np.maximum(grid[:, j, 1], -1.5 if lat < -20 else .5)
    normal = np.cross(np.roll(grid, -1, 0) - np.roll(grid, 1, 0), np.gradient(grid, axis=1))
    normal /= np.linalg.norm(normal, axis=2, keepdims=True) + 1e-9
    normal *= np.sign(normal[..., 1:2])
    sun = np.array((-.45, .75, .48))
    k = (normal @ sun).clip(0, 1)[..., None] ** .8
    light, shade = np.array(th["light"]), np.array(th["shade"])
    lit = shade + (light - shade) * k
    textures = [_road(rng, th["line"], th["edge"]), _ground(rng, *th["ground"]), _ground(rng, *th["far"]), _tree(rng, *th["tree"]),
                _wall(rng, (188, 176, 160) if th["seed"] != 37 else (74, 72, 92), (58, 76, 100), (255, 226, 140), .12 if th["seed"] != 37 else .55),
                _ground(rng, (120, 62, 50), (150, 84, 64)), _panel(_rail), _panel(_bend), _panel(_gantry),
                _ground(rng, (24, 74, 112), (52, 118, 150)) if th["seed"] != 37 else _ground(rng, (10, 16, 34), (24, 32, 58)),
                np.dstack((np.full((16, 16, 3), (255, 240, 190), np.uint8), np.full((16, 16), 255, np.uint8)))]
    blocks = []
    for b in range(n // 8):
        p, rows = _Part(), np.arange(b * 8, b * 8 + 9) % n
        v, m = grid[rows].reshape(-1, 3), len(LAT)
        q, tex, uv = [], [], []
        for step, kinds in ((1, ("high",)), (2, ("low",))):
            q, tex, uv = [], [], []
            for i in range(0, 8, step):
                for j in range(m - 1):
                    q.append((i * m + j, (i + step) * m + j, (i + step) * m + j + 1, i * m + j + 1))
                    on = 5 <= j <= 6
                    t = ROAD if on else FAR if abs(LAT[j] + LAT[j + 1]) > 90 else SIDE
                    t = SEA if th["sea"] and j < 2 and (grid[rows[[i, i + step]]][:, [j, j + 1], 1] < 0).all() else t
                    tex.append(t)
                    y0, y1 = i / 2, (i + step) / 2
                    u0, u1 = ((j - 5) / 2, (j - 4) / 2) if on else (LAT[j] / 12, LAT[j + 1] / 12)
                    if u1 - u0 > 2:                     # one picture for very wide strips
                        u0, u1 = 0, 2
                    uv.append(((u0, -y0), (u0, -y1), (u1, -y1), (u1, -y0)))
            quads = Quads(np.array(q) + (p.n if step == 1 else 0), np.array(tex), np.array(uv, np.float32))
            if step == 1:
                p.add(v, lit[rows].reshape(-1, 3), np.zeros((0, 4)), 0, [], ())
                quads = Quads(np.array(q), quads.tex, quads.uv)
                p.q["road"] = [Quads(quads.v, np.where(quads.tex == ROAD, ROAD, SIDE), quads.uv)]
            for kind in kinds:
                p.q.setdefault(kind, []).append(quads)
        for side in (-1, 1):                    # crash barrier on the outside of bends and at the sea
            j = 4 if side < 0 else 8
            need = (side < 0 and th["sea"]) or abs(turn[rows]).max() > .006 or rng.random() < th["rail"]
            if need:
                a = grid[rows, j] + right[rows] * side * 1.2
                w = np.concatenate((a + (0, .1, 0), a + (0, .95, 0)))
                p.add(w, np.tile(light * .95, (18, 1)), [(i, i + 9, i + 10, i + 1) for i in range(8)], RAIL,
                      [((i, 1), (i, 0), (i + 1, 0), (i + 1, 1)) for i in range(8)], ("high", "low"))
        i0 = b * 8 + 4
        if abs(turn[(i0 + 6) % n]) > .0075:     # arrows on the outside
            side = -np.sign(turn[(i0 + 6) % n])
            a, r, f = grid[i0, 4 if side < 0 else 8] + right[i0] * side * 2.2, right[i0], ahead[i0]
            for s in (0, 1):
                c = a + f * s * 7
                pts = [c - r * 1.4 + (0, .9, 0), c - r * 1.4 + (0, 2.5, 0), c + r * 1.4 + (0, 2.5, 0), c + r * 1.4 + (0, .9, 0)]
                x = (0, 1) if side < 0 else (1, 0)
                p.add(pts, [light] * 4, [0, 1, 2, 3], BEND, [(x[0], 1), (x[0], 0), (x[1], 0), (x[1], 1)], ("high", "low"))
        for i in range(8):
            for side in (-1, 1):
                node = rows[i]
                at = rng.uniform(14, 48)
                y = np.interp(side * at, LAT, grid[node, :, 1])
                foot = pos[node] + right[node] * side * at
                foot[1] = y
                if y < .6:
                    continue
                if rng.random() < th["density"]:
                    h = rng.uniform(5, 9)
                    glow = (shade + light) / 2 * rng.uniform(.85, 1.1)
                    for a in (right[node], ahead[node]) if at < 26 else (right[node],):
                        s = a * h * .42
                        p.add([foot - s - (0, .3, 0), foot - s + (0, h, 0), foot + s + (0, h, 0), foot + s - (0, .3, 0)], [glow] * 4, [0, 1, 2, 3],
                              TREE, [(0, 1), (0, 0), (1, 0), (1, 1)], ("high", "low") if at < 26 or i % 2 == 0 else ("high",))
                elif i % 3 == 1 and at > 24 and rng.random() < th["houses"]:
                    big = th["seed"] == 37
                    p.box(foot - (0, 1.5, 0), right[node], ahead[node], 6, rng.uniform(14, 44) if big else rng.uniform(6, 10), rng.uniform(5, 8),
                          WALL, ROOF, light, shade, 12)
        if b % 2 == 0 and th["seed"] == 37:     # street lamps
            for side in (-1, 1):
                a, r = grid[i0, 4 if side < 0 else 8] + right[i0] * side * .6, right[i0] * side
                p.add([a - r * .1, a - r * .1 + (0, 7, 0), a + r * .1 + (0, 7, 0), a + r * .1], [(.35, .35, .4)] * 4, [0, 1, 2, 3], ROOF, [(0, 0)] * 4, ("high", "low"))
                c, f = a - r * 1.6 + (0, 7, 0), ahead[i0] * .5
                p.add([c - r - f, c - r + f, c + r + f, c + r - f], [(1, 1, 1)] * 4, [0, 1, 2, 3], LAMP, [(0, 0), (1, 0), (1, 1), (0, 1)], ("high", "low"))
        if b == 0:                              # start and finish
            a, r, f = pos[4], right[4], ahead[4]
            for side in (-1, 1):
                p.box(a + r * side * 9.4 - (0, .5, 0), r, f, .4, 7.4, .4, RAIL, RAIL, light, shade, 4)
            c = [a - r * 9.8 + (0, 5.4, 0), a - r * 9.8 + (0, 7.2, 0), a + r * 9.8 + (0, 7.2, 0), a + r * 9.8 + (0, 5.4, 0)]
            p.add(c, [light] * 4, [0, 1, 2, 3], GANTRY, [(0, .33), (0, 0), (3.6, 0), (3.6, .33)], ("high", "low"))
            c = [a + r * x + f * z + (0, .04 + x * bank[4], 0) for x, z in ((-HALF, -1), (-HALF, 1), (HALF, 1), (HALF, -1))]
            p.add(c, [light] * 4, [0, 1, 2, 3], GANTRY, [(0, .25), (0, 0), (3, 0), (3, .25)], ("high", "low"))
        blocks.append(p.block())
    wide = np.linspace(-11, 11, 9)
    return Track(th["name"], textures, blocks, pos, right, np.full(n, 11.0), np.full(n, 11.0), np.arange(n) // 8, th["sky"], "REDLINE ATLAS",
                 np.tile(np.abs(wide) > HALF + .5, (n, 1)), around(th), movers=_movers(th, grid, pos, right, light, shade))


# ----------------------------------------------------------------- cars
# along the car: place, half width, belt line, half width of the roof, roof
CARS = [
    dict(name="HALCYON S", paints=((214, 48, 40), (40, 110, 200), (238, 236, 228), (250, 190, 40)), mass=1180, top=62, accel=6.6, grip=1.06, wheel=.31,
         how=dict(gears=5, peak=.78, wide=.6, front_drive=1.0, front_grip=.53, front_brake=.64, circle=4.6),      # light, pulls with the front
         shape=((-2.0, .74, .72, .60, .80), (-1.75, .82, .82, .62, .94), (-1.1, .84, .86, .58, 1.22), (-.1, .84, .86, .60, 1.28), (.55, .84, .84, .64, .92),
                (1.5, .82, .72, .66, .76), (2.0, .72, .56, .58, .60))),
    dict(name="BROCKEN V8", paints=((52, 60, 74), (180, 84, 30), (28, 110, 76), (226, 226, 230)), mass=1720, top=74, accel=8.0, grip=.94, wheel=.35,
         how=dict(gears=5, peak=.5, wide=.8, front_grip=.5, transfer=.55, coast=.4, circle=5.4, brake=10.5),          # strong from below, its tail comes round
         shape=((-2.4, .84, .84, .74, .92), (-2.1, .93, .92, .76, 1.00), (-1.2, .94, .94, .66, 1.30), (-.2, .94, .94, .68, 1.36), (.5, .94, .92, .78, 1.02),
                (1.9, .92, .86, .78, .92), (2.35, .86, .66, .74, .70))),
    dict(name="MISTRAL R", paints=((246, 206, 30), (120, 44, 160), (236, 90, 32), (24, 160, 170)), mass=1290, top=86, accel=9.4, grip=1.16, wheel=.34,
         how=dict(peak=.82, wide=.55, front_drive=.35, front_grip=.48, down=.0022, shift=.09, brake=13, transfer=.3), # all four wheels, likes high revs
         shape=((-2.15, .86, .80, .72, .92), (-1.8, .97, .86, .70, .98), (-.7, .98, .80, .52, 1.10), (.1, .95, .74, .52, 1.12), (.95, .94, .68, .62, .78),
                (1.7, .94, .60, .66, .64), (2.2, .82, .40, .62, .43))),
]
# in the way: other people. blind: no windows behind this place
TRAFFIC = [
    dict(name="PEBBLE", paints=((86, 148, 170), (190, 190, 184), (150, 40, 44), (226, 202, 110)), mass=960, top=44, accel=4, grip=.95, wheel=.28,
         shape=((-1.7, .70, .80, .56, 1.30), (-1.45, .76, .86, .60, 1.42), (-.3, .78, .88, .62, 1.46), (.5, .78, .86, .62, 1.0), (1.4, .76, .78, .62, .86),
                (1.75, .70, .60, .56, .66))),
    dict(name="PARCEL 9", paints=((232, 232, 226), (58, 96, 148), (206, 150, 40), (92, 112, 84)), mass=2100, top=40, accel=3.4, grip=.85, wheel=.34, blind=.7,
         shape=((-2.5, .90, 1.0, .84, 2.02), (-2.35, .94, 1.1, .86, 2.10), (.6, .94, 1.1, .86, 2.12), (1.3, .94, 1.1, .82, 2.0), (2.0, .92, 1.0, .74, 1.12),
                (2.5, .86, .74, .70, .82))),
    dict(name="LONG HAUL", paints=((176, 60, 44), (70, 74, 84), (40, 110, 92), (214, 210, 200)), mass=8200, top=33, accel=2.4, grip=.8, wheel=.48, blind=1.9,
         shape=((-4.3, 1.18, 1.3, 1.16, 3.0), (-4.2, 1.2, 1.3, 1.18, 3.1), (1.7, 1.2, 1.3, 1.18, 3.1), (1.9, 1.12, 1.3, 1.02, 2.6), (3.3, 1.12, 1.3, .98, 2.5),
                (3.7, 1.08, 1.1, .94, 1.4))),
]
POLICE = [
    dict(name="WARDEN GT", paints=((236, 238, 242), (30, 34, 44)), mass=1640, top=80, accel=9.2, grip=1.1, wheel=.35, bar=True,
         shape=((-2.35, .84, .84, .72, .90), (-2.0, .93, .92, .72, .98), (-1.1, .94, .94, .64, 1.32), (-.1, .94, .94, .66, 1.38), (.6, .94, .92, .76, 1.02),
                (1.9, .92, .84, .76, .90), (2.35, .86, .64, .72, .68))),
]
SKIN = dict(paint=(0, 0, 64, 64), glass=(64, 0, 64, 32), dark=(64, 32, 32, 32), lamp=(96, 32, 16, 32), tail=(112, 32, 16, 32), rim=(0, 64, 64, 64),
            grille=(64, 64, 64, 32), plate=(64, 96, 64, 16), stripe=(64, 112, 64, 8), bar=(64, 120, 64, 8))


def _skin(paint):
    im = Image.new("RGB", (512, 512), paint)
    d = ImageDraw.Draw(im)

    def area(k):
        x, y, w, h = (4 * c for c in SKIN[k])
        return x, y, x + w - 1, y + h - 1
    x, y, _, _ = area("paint")
    for i in range(256):                        # the light comes from above
        k = 1.12 - .3 * i / 255
        d.line((x, y + i, x + 255, y + i), fill=tuple(min(255, int(c * k)) for c in paint))
    d.rectangle(area("glass"), fill=(34, 44, 60))
    x, y, w, h = area("glass")
    d.polygon([(x + 60, h), (x + 130, y), (x + 176, y), (x + 106, h)], fill=(92, 116, 140))
    d.rectangle(area("dark"), fill=(24, 24, 28))
    d.rectangle(area("lamp"), fill=(246, 248, 236))
    d.rectangle(area("tail"), fill=(206, 24, 26))
    d.rectangle(area("rim"), fill=(26, 26, 28))
    x, y, _, _ = area("rim")
    d.ellipse((x + 44, y + 44, x + 212, y + 212), fill=(178, 182, 190))
    for k in range(5):
        a = k * 2 * np.pi / 5
        d.pieslice((x + 52, y + 52, x + 204, y + 204), np.degrees(a), np.degrees(a) + 36, fill=(44, 44, 48))
    d.ellipse((x + 112, y + 112, x + 144, y + 144), fill=(120, 122, 130))
    d.rectangle(area("grille"), fill=(30, 30, 34))
    x, y, w, h = area("grille")
    for i in range(y + 8, h, 18):
        d.line((x + 10, i, w - 10, i), fill=(96, 98, 104), width=5)
    d.rectangle(area("plate"), fill=tuple(int(c * .8) for c in paint))
    x, y, w, h = area("plate")
    d.rectangle((x + 80, y + 18, w - 80, h - 16), fill=(232, 232, 226))
    x, y, w, h = area("stripe")                 # blue and yellow fields
    for i in range(8):
        d.rectangle((x + i * 32, y, x + i * 32 + 31, h), fill=(24, 84, 190) if i % 2 else (244, 214, 40))
    x, y, w, h = area("bar")
    d.rectangle((x, y, x + 120, h), fill=(226, 30, 36))
    d.rectangle((x + 136, y, w, h), fill=(40, 90, 250))
    im = im.filter(ImageFilter.GaussianBlur(1)).resize((128, 128), Image.BOX)
    return np.dstack((np.asarray(im), np.full((128, 128), 255, np.uint8)))


class _Model:
    def __init__(self):
        self.p, self.n, self.uv = [], [], []

    def face(self, pts, part, out):
        """three or four corners; out: a direction the outside looks to"""
        pts = [np.array(p, float) for p in pts]
        n = np.cross(pts[1] - pts[0], pts[2] - pts[0]) + (np.cross(pts[2] - pts[0], pts[3] - pts[0]) if len(pts) == 4 else 0)
        if (size := np.linalg.norm(n)) < 1e-7:
            return
        n = n / size * (1 if n @ np.array(out) >= 0 else -1)
        x, y, w, h = SKIN[part]
        uv = [((x + 1 + a * (w - 2)) / 128, (y + 1 + b * (h - 2)) / 128) for a, b in ((0, 1), (0, 0), (1, 0), (1, 1))]
        for t in ((0, 1, 2), (0, 2, 3))[:len(pts) - 2]:
            for k in t:
                self.p.append(pts[k])
                self.n.append(n)
                self.uv.append(uv[k])

    def mesh(self, smooth=.7):
        p, n = np.array(self.p, np.float32), np.array(self.n, np.float32)
        if smooth:                              # faces that meet at a flat angle share their light
            _, same = np.unique(np.rint(p * 200).astype(int), axis=0, return_inverse=True)
            same, out = same.reshape(-1), n.copy()
            for g in range(same.max() + 1):
                k = np.flatnonzero(same == g)
                near = n[k] @ n[k].T > smooth
                out[k] = near @ n[k]
            n = out / np.linalg.norm(out, axis=1, keepdims=True)
        return Mesh(p, n, np.arange(len(p)).reshape(-1, 3), np.array(self.uv, np.float32).reshape(-1, 3, 2))


def _afar(c) -> Mesh:
    """the same car with a sixth of the corners; its wheels are pictures on the sides"""
    m, shape = _Model(), c["shape"]
    rings = [[(w * .97, .24, z), (w * .97, belt, z), (rw, roof + .01, z)] for z, w, belt, rw, roof in shape]
    keep = [0] + [i for i in range(1, len(shape) - 1) if abs((shape[i + 1][4] - shape[i][4]) / (shape[i + 1][0] - shape[i][0]) - (shape[i][4] - shape[i - 1][4]) / (shape[i][0] - shape[i - 1][0])) > .12] + [len(shape) - 1]
    for i, j in zip(keep, keep[1:]):
        a, b, sa, sb = rings[i], rings[j], shape[i], shape[j]
        cabin, steep = sa[4] - sa[2] > .2 or sb[4] - sb[2] > .2, abs(sa[4] - sb[4]) > .16
        if sb[0] <= c.get("blind", -99):
            cabin = steep = False
        for side in (-1, 1):
            f = [[(x * side, y, z) for x, y, z in r] for r in (a, b)]
            m.face([f[0][0], f[0][1], f[1][1], f[1][0]], "stripe" if c.get("bar") else "paint", (side, 0, 0))
            m.face([f[0][1], f[0][2], f[1][2], f[1][1]], "glass" if cabin else "paint", (side, .5, 0))
        m.face([(-a[2][0], *a[2][1:]), a[2], b[2], (-b[2][0], *b[2][1:])], "glass" if steep else "paint", (0, 1, 0))
    for k, z in ((-1, 1), (0, -1)):
        (x0, y0, zz), (x1, y1, _), (x2, y2, _) = rings[k]
        lo, hi = y0 + (y1 - y0) * .55, y0 + (y1 - y0) * .9
        m.face([(-x0, y0, zz), (-x1, y1, zz), (x1, y1, zz), (x0, y0, zz)], "paint", (0, 0, z))
        m.face([(-x1, y1, zz), (-x2, y2, zz), (x2, y2, zz), (x1, y1, zz)], "paint", (0, 0, z))
        for side in (-1, 1):
            m.face([(side * x, y, zz + z * .02) for x, y in ((x0 * .5, lo), (x0 * .5, hi), (x0, hi), (x0, lo))], "lamp" if z > 0 else "tail", (0, 0, z))
        m.face([(x, y, zz + z * .02) for x, y in ((-x0 * .5, y0), (-x0 * .5, lo), (x0 * .5, lo), (x0 * .5, y0))], "grille" if z > 0 else "plate", (0, 0, z))
    r, x = c["wheel"], max(s[1] for s in shape) + .03
    for z in (shape[-1][0] - .78, shape[0][0] + .78):
        for side in (-1, 1):
            m.face([(side * x, y, zz) for y, zz in ((0, z - r), (2 * r, z - r), (2 * r, z + r), (0, z + r))], "rim", (side, 0, 0))
    if c.get("bar"):
        m.face([(-.55, 1.33, -.55), (-.55, 1.47, -.55), (.55, 1.47, -.55), (.55, 1.33, -.55)], "bar", (0, 0, -1))
    return m.mesh()


def _wheel(r, w, sides, out):
    m, a = _Model(), np.linspace(0, 2 * np.pi, sides, endpoint=False)
    ring = np.stack((np.zeros(sides), np.sin(a) * r, np.cos(a) * r), -1)
    for i in range(sides):
        p, q = ring[i], ring[(i + 1) % sides]
        m.face([p - (w, 0, 0), p + (w, 0, 0), q + (w, 0, 0), q - (w, 0, 0)], "dark", p + q)
        for side in (-1, 1):
            x = np.array((side * w, 0, 0))
            m.face([x, x + p, x + q], "rim" if side == out else "dark", x)
            if side == out:                     # the picture of the rim, round
                for k, c in zip((-3, -2, -1), ((0, 0), p[1:] / r, q[1:] / r)):
                    m.uv[k] = ((32 + c[1] * 31) / 128, (96 - c[0] * 31) / 128)
    return m.mesh(0)


def car(c) -> Car:
    m, shape, floor = _Model(), c["shape"], .20
    rings = []
    for z, w, belt, rw, roof in shape:
        rings.append([(w * .9, floor, z), (w, floor + .16, z), (w, belt * .62 + .1, z), (w * .94, belt, z), (rw, roof, z), (0, roof + .02, z)])
    for a, b, sa, sb in zip(rings, rings[1:], shape, shape[1:]):
        cabin = sa[4] - sa[2] > .2 or sb[4] - sb[2] > .2
        steep = abs(sa[4] - sb[4]) > .16
        if sb[0] <= c.get("blind", -99):
            cabin = steep = False
        for side in (-1, 1):
            f = [[(x * side, y, z) for x, y, z in r] for r in (a, b)]
            for k in range(5):
                part = "dark" if k == 0 else "glass" if (k == 3 and cabin) or (k == 4 and steep) else "stripe" if k == 2 and c.get("bar") else "paint"
                m.face([f[0][k], f[0][k + 1], f[1][k + 1], f[1][k]], part, (side * (4 - k), k - 1, 0))
        m.face([(-a[0][0], floor, a[0][2]), (a[0][0], floor, a[0][2]), (b[0][0], floor, b[0][2]), (-b[0][0], floor, b[0][2])], "dark", (0, -1, 0))
    for r, z, lamp, middle in ((rings[-1], 1, "lamp", "grille"), (rings[0], -1, "tail", "plate")):
        for lo, hi in ((0, 1), (1, 2), (2, 3), (3, 4)):
            (x0, y0, zz), (x1, y1, _) = r[lo], r[hi]
            i0, i1 = x0 * .55, x1 * .55
            for side in (-1, 1):
                m.face([(side * i0, y0, zz), (side * i1, y1, zz), (side * x1, y1, zz), (side * x0, y0, zz)], lamp if lo == 2 else "paint", (0, 0, z))
            if lo == 1:
                continue
            m.face([(-i0, y0, zz), (-i1, y1, zz), (i1, y1, zz), (i0, y0, zz)], "dark" if lo == 0 else "paint", (0, 0, z))
        (x0, y0, zz), (x1, y1, _) = r[1], r[2]
        m.face([(-x0 * .55, y0, zz), (-x1 * .55, y1, zz), (x1 * .55, y1, zz), (x0 * .55, y0, zz)], middle, (0, 0, z))
    if c["name"] == "MISTRAL R":                # wing
        for y in (1.12, 1.16):
            m.face([(-.86, y, -2.2), (-.86, y, -1.9), (.86, y, -1.9), (.86, y, -2.2)], "dark", (0, y - 1.14, 0))
        for x in (-.6, .6):
            m.face([(x, .9, -2.1), (x, 1.12, -2.1), (x, 1.12, -1.95), (x, .9, -1.95)], "dark", (x, 0, 0))
    if c.get("bar"):                            # blue light on the roof
        z, y = -.55, 1.33
        a = [(x, yy, zz) for x in (-.55, .55) for yy in (y, y + .14) for zz in (z - .14, z + .14)]
        for q, o in (((0, 2, 6, 4), (0, 0, -1)), ((1, 3, 7, 5), (0, 0, 1)), ((2, 3, 7, 6), (0, 1, 0))):
            m.face([a[i] for i in q] if o != (0, 1, 0) else [a[2], a[3], a[7], a[6]], "bar", o)
        for i, x in ((0, -1), (4, 1)):
            m.face([a[i], a[i + 2], a[i + 3], a[i + 1]], "dark", (x, 0, 0))
    r, track_w, front, rear = c["wheel"], max(s[1] for s in shape) - .1, shape[-1][0] - .78, shape[0][0] + .78
    wheels = [(np.array((s * track_w, r, z), np.float32), _wheel(r, .12, 12, s)) for z in (front, rear) for s in (-1, 1)]
    return Car(c["name"], [_skin(p) for p in c["paints"]], m.mesh(), wheels, _afar(c), c["mass"], c["top"], c["accel"], c["grip"], "REDLINE ATLAS",
               lightbar=bool(c.get("bar")), drive=drive.made(c["top"], c["accel"], c["grip"], **c.get("how", {})))


def _tube(m, rings, part, sides=10):
    """rings: (z, half width, half height, height of the middle); glass where PART says so"""
    a = np.linspace(0, 2 * np.pi, sides, endpoint=False) + np.pi / sides
    pts = [np.stack((np.sin(a) * w, y + np.cos(a) * h, np.full(sides, z)), -1) for z, w, h, y in rings]
    for k, (p, q) in enumerate(zip(pts, pts[1:])):
        for i in range(sides):
            j, up = (i + 1) % sides, np.cos((a[i] + np.pi / sides))
            m.face([p[i], q[i], q[j], p[j]], part(k, up), p[i] + p[j] - (0, 2 * rings[k][3], 2 * rings[k][0]))
    for p, r, z in ((pts[0], rings[0], -1), (pts[-1], rings[-1], 1)):
        for i in range(sides):
            m.face([(0, r[3], r[0]), p[i], p[(i + 1) % sides]], part(0 if z < 0 else len(rings) - 2, 0), (0, 0, z))


def _bar(m, a, b, w, part):
    """a beam with four sides from A to B"""
    a, b = np.array(a, float), np.array(b, float)
    d = b - a
    s = np.cross(d, (0, 1, 0) if abs(d[1]) < .8 * np.linalg.norm(d) else (1, 0, 0))
    s *= w / np.linalg.norm(s)
    t = np.cross(d, s)
    t *= w / np.linalg.norm(t)
    for u, v in ((s, t), (t, -s), (-s, -t), (-t, s)):
        m.face([a + u + v, a + u - v, b + u - v, b + u + v], part, u)


def helicopter() -> Car:
    """of the police. Its first two wheels are the rotors, lying round their own middle, the third is a barrel"""
    m = _Model()
    _tube(m, ((-1.7, .32, .40, .55), (-1.1, .82, .86, .35), (-.1, .98, 1.02, .22), (.9, .96, .98, .16), (1.7, .72, .74, .02), (2.15, .30, .34, -.12)),
          lambda k, up: "glass" if (k == 2 and up > -.1) or (k == 3 and up > -.35) else "paint" if up > -.5 else "dark")
    _tube(m, ((-6.1, .10, .13, .86), (-3.6, .19, .22, .72), (-1.5, .32, .40, .56)), lambda k, up: "stripe" if k and abs(up) < .5 else "paint", 6)
    _tube(m, ((-1.2, .26, .16, 1.22), (-.5, .42, .30, 1.24), (.5, .34, .22, 1.22)), lambda k, up: "dark", 6)     # the turbine
    _bar(m, (0, 1.4, -.2), (0, 1.86, -.2), .07, "dark")
    for x in (-.03, .03):                       # the fin, and the small wings
        m.face([(x, .9, -5.5), (x, 2.0, -6.4), (x, 2.0, -6.9), (x, .8, -6.2)], "paint", (x, 0, 0))
        m.face([(x, .8, -5.7), (x, .1, -6.4), (x, .1, -6.7), (x, .7, -6.2)], "paint", (x, 0, 0))
    for y in (-.02, .02):
        m.face([(-1.1, .8 + y, -5.1), (-1.1, .8 + y, -4.6), (1.1, .8 + y, -4.6), (1.1, .8 + y, -5.1)], "paint", (0, y, 0))
    for s in (-1, 1):                           # what it stands on
        _bar(m, (s * 1.05, -1.35, -1.6), (s * 1.05, -1.35, 1.6), .05, "dark")
        _bar(m, (s * 1.05, -1.35, 1.6), (s * 1.05, -1.15, 1.95), .05, "dark")
        for z in (-.8, .8):
            _bar(m, (s * .5, -.6, z), (s * 1.05, -1.35, z), .045, "dark")
    _bar(m, (0, -.85, 1.0), (0, -.85, 1.45), .20, "dark")          # the lamp
    m.face([(-.17, -1.02, 1.46), (-.17, -.68, 1.46), (.17, -.68, 1.46), (.17, -1.02, 1.46)], "lamp", (0, 0, 1))
    big, small = _Model(), _Model()
    for k in range(3):
        a = k * 2 * np.pi / 3
        d, w = np.array((np.sin(a), 0, np.cos(a))), np.array((np.cos(a), 0, -np.sin(a)))
        for up in (-1, 1):
            big.face([d * .2 - w * .13 + (0, up * .02, 0), d * 5.0 - w * .11 + (0, .12 + up * .01, 0), d * 5.0 + w * .11 + (0, .12 + up * .01, 0), d * .2 + w * .13 + (0, up * .02, 0)], "dark", (0, up, 0))
    _bar(big, (0, -.1, 0), (0, .12, 0), .16, "dark")
    for k in range(4):
        a = k * np.pi / 2
        d, w = np.array((0, np.sin(a), np.cos(a))), np.array((0, np.cos(a), -np.sin(a)))
        for side in (-1, 1):
            small.face([(side * .01, 0, 0) - w * .06, (side * .01, 0, 0) + d * .85 - w * .06, (side * .01, 0, 0) + d * .85 + w * .06, (side * .01, 0, 0) + w * .06], "dark", (side, 0, 0))
    wheels = [(np.array((0, 1.86, -.2), np.float32), big.mesh(0)), (np.array((.16, .95, -6.25), np.float32), small.mesh(0))]
    drum = _Model()                             # what it may drop, lying across
    ring = [np.array((0, np.cos(a) * .42, np.sin(a) * .42)) for a in np.linspace(0, 2 * np.pi, 11)]
    for p, q in zip(ring, ring[1:]):
        for x0, x1, part in ((-.6, -.34, "tail"), (-.34, -.16, "lamp"), (-.16, .16, "tail"), (.16, .34, "lamp"), (.34, .6, "tail")):
            drum.face([p + (x0, 0, 0), p + (x1, 0, 0), q + (x1, 0, 0), q + (x0, 0, 0)], part, p + q)
        for x in (-.6, .6):
            drum.face([(x, 0, 0), p + (x, 0, 0), q + (x, 0, 0)], "dark", (x, 0, 0))
    wheels.append((np.zeros(3, np.float32), drum.mesh()))
    return Car("HELICOPTER", [_skin((226, 230, 238))], m.mesh(), wheels, None, 1500, 70, 5, 1, "REDLINE ATLAS", lightbar=True)
