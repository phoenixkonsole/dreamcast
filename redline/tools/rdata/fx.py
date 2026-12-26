"""What shines, falls and is mirrored: stars of light, rings on the water, the moon, what a car reflects, the rain.

Everything here is added to the picture, so black is nothing. (c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import os

import numpy as np
from PIL import Image

from . import audio, menus
from .archive import FormatError, read_fsh

LIGHT, PLAIN, HOLES = 4, 2, 1                     # kinds of a picture, see film.picture: added to what is there; plain
SPIKES = "spkb"                         # the picture of a spike in a game
SIDE = 128                              # of the sheet: star, lamp, ring, four rings on the water


def _read(path):
    with open(path, "rb") as f:
        return f.read()


def _added(rgba, most=0):
    """on black, as bright as MOST if given; float (h, w, 3)"""
    x = rgba[..., :3].astype(np.float32) * (rgba[..., 3:].astype(np.float32) / 255)
    top = float(np.percentile(x.max(2), 99.5))
    return x * (most / top) if most and top > 8 else x


def _rgba(x):
    x = np.repeat(x[..., None], 3, 2) if x.ndim == 2 else x
    return np.dstack((x.clip(0, 255), np.full(x.shape[:2], 255.0))).astype(np.uint8)


def _fit(x, side):
    return np.asarray(Image.fromarray(_rgba(x)).resize((side, side), Image.LANCZOS))[..., :3].astype(np.float32)


def _edge(x):
    """nothing at the edge, or its square shows"""
    n = len(x)
    d = np.abs((np.arange(n) + .5) / n * 2 - 1)
    d = np.clip((1 - 1 / n - np.hypot(d[:, None], d[None])) * 6, 0, 1)
    return x * (d if x.ndim == 2 else d[..., None])


def _round(n):
    c = (np.arange(n) + .5) / n * 2 - 1
    return np.hypot(c[:, None], c[None]), np.arctan2(c[:, None], c[None])


def _own_star(n, rays, sharp):
    r, a = _round(n)
    ray = np.abs(np.cos(a * rays / 2)) ** sharp
    x = np.exp(-(r / .10) ** 2) + .55 * np.exp(-r / .13) + .8 * ray * np.exp(-r / .30)
    return np.dstack((x, x * .97, x * .90)) * 235


def _own_ring(n):
    r, _ = _round(n)
    return np.dstack([np.exp(-((r - w) / .07) ** 2) * k + .30 * (r < w) * r for w, k in ((.80, .9), (.74, .8), (.68, .9))]) * 180


def _own_splash(n, t):
    r, a = _round(n)
    return np.repeat(((np.exp(-((r - .25 - .6 * t) / .09) ** 2) * (1 - t * .75) + (t < .3) * np.exp(-(r / .2) ** 2)) * 150)[..., None], 3, 2)


def sheet(game: dict) -> np.ndarray:
    """the light and the water; GAME: name -> RGBA of a game"""
    out, half = np.zeros((SIDE, SIDE, 3), np.float32), SIDE // 2
    for (x, y), name, own in (((0, 0), "glw0", _own_star(half, 8, 90)), ((half, 0), "glw3", _own_star(half, 6, 50)), ((0, half), None, _own_ring(half))):
        out[y:y + half, x:x + half] = _edge(_fit(_added(game[name], 250), half) if name in game else own)
    for k in range(4):
        y, x = half + k // 2 * 32, half + k % 2 * 32
        out[y:y + 32, x:x + 32] = _edge(_own_splash(32, k / 3))
    return _rgba(out)


def spike(rgba=None):
    """one spike on its chain; the next one follows at the side"""
    if rgba is not None:
        im = np.asarray(Image.fromarray(rgba).resize((32, 32), Image.NEAREST)).copy()
        im[..., 3] = np.where(im[..., 3] > 127, 255, 0)
        return im
    out = np.zeros((32, 32, 4), np.uint8)
    for y in range(32):
        for x in range(32):
            if y >= 20:                         # a link and a joint
                c = 70 + 90 * np.sin((y - 19) / 13 * np.pi) - (60 if x % 16 in (0, 1) else 0)
            elif abs(x - 15.5) < (y + 1) * .36 and y > 0:
                c = 235 - 130 * (x - 15.5 + (y + 1) * .36) / ((y + 1) * .72)
            else:
                continue
            out[y, x] = (*(int(max(0, min(255, c * k))) for k in (.96, .98, 1.0)), 255)
    return out


def moon(rgba=None):
    if rgba is not None:
        return _rgba(_fit(_added(rgba, 240), 64))
    r, _ = _round(64)
    rng, x = np.random.default_rng(9), np.full((64, 64), 205.0)
    c = (np.arange(64) + .5) / 32 - 1
    for _ in range(26):                             # seas and craters
        a, b, s = rng.uniform(-.8, .8), rng.uniform(-.8, .8), rng.uniform(.06, .34)
        d = np.hypot(c[:, None] - a, c[None] - b) / s
        x -= np.exp(-d ** 2 * 2) * rng.uniform(15, 55)
    x *= np.sqrt(np.clip(1 - r ** 2, 0, 1)) * .35 + .65
    x = np.where(r < .97, x, 0)
    return _rgba(np.dstack((x * .95, x * .98, x)))


# what a car reflects: u goes along the road and repeats, v from straight above (0) to straight below (1)
def strip(ball: np.ndarray, side=128) -> np.ndarray:
    """from the picture of a mirroring ball, where the sky lies at its lower rim"""
    x = np.asarray(Image.fromarray(ball).convert("RGBA")).astype(np.float32)
    h, w = x.shape[:2]
    x = _added(x, 235)
    a = np.linspace(-1.05, 1.05, side // 2)[None]
    r = np.linspace(.97, .10, side)[:, None]
    px, py = (.5 + .5 * r * np.sin(a)) * (w - 1), (.5 + .5 * r * np.cos(a)) * (h - 1)
    i, j = px.astype(int).clip(0, w - 2), py.astype(int).clip(0, h - 2)
    f, g = (px - i)[..., None], (py - j)[..., None]
    out = (x[j, i] * (1 - f) + x[j, i + 1] * f) * (1 - g) + (x[j + 1, i] * (1 - f) + x[j + 1, i + 1] * f) * g
    return _rgba(np.concatenate((out, out[:, ::-1]), 1))        # and back, so that it repeats


TINT = {"day": ((1, 1, 1), 1), "night": ((.20, .25, .42), .55), "wet": ((.72, .76, .82), .8), "wet night": ((.16, .19, .28), .5)}


def surroundings(track, when: str, side=128) -> np.ndarray:
    """the same from the horizon of a track that brings no such ball"""
    tint, gain = TINT[when]
    zenith, low = (np.array(c, np.float32) for c in track.sky)
    if "wet" in when:
        zenith = low = (zenith + low * 2) / 3 * .5 + 60
    t = np.linspace(0, 1, side)[:, None, None]
    k = np.clip(t / .46, 0, 1) ** 1.6
    out = np.repeat(np.where(t < .46, zenith * (1 - k) + low * k, low * .20 * (1.3 - t)), side, 1)
    if track.around and track.around.panels:
        row = np.concatenate([np.asarray(Image.fromarray(p).resize((side // 2, side // 4), Image.BOX)) for p in track.around.panels[:2]], 1).astype(np.float32)
        a, y = row[..., 3:] / 255, int(side * .46) - side // 4 + 6
        out[y:y + side // 4] = out[y:y + side // 4] * (1 - a) + row[..., :3] * a * .8
        rng = np.random.default_rng(3)          # and what stands beside the road
        for _ in range(22):
            x, wide, tall = int(rng.integers(side)), int(rng.integers(2, 9)), int(rng.integers(6, 26))
            for i in range(-wide, wide + 1):
                top = int(side * .46) + 6 - int(tall * (1 - (i / (wide + 1)) ** 2))
                out[top:int(side * .46) + 6, (x + i) % side] *= .22
        fade = np.linspace(0, 1, 16)[None, :, None]             # the end meets the beginning
        out[:, -16:] = out[:, -16:] * (1 - fade) + out[:, 15::-1] * fade
    return _rgba(out * np.array(tint, np.float32) * gain)


def _pics(path):
    try:
        return {p.name: p.rgba for p in read_fsh(_read(path))}
    except (FormatError, OSError):
        return {}


def find(folder: str) -> dict:
    """pictures of light below a folder"""
    out = {}
    for root, dirs, files in os.walk(folder):
        dirs.sort()
        for n in sorted(files):
            if n.lower() in ("sfx.fsh", "sfx.qfs"):
                out = {k: v for k, v in _pics(os.path.join(root, n)).items() if k in ("glw0", "glw3", SPIKES)} | out
    return out


def light(game: dict) -> bytes:
    """FX.BIN: the sheet, a piece of the spikes"""
    return menus.pictures([(sheet(game), SIDE, PLAIN | LIGHT), (spike(game.get(SPIKES)), 32, HOLES)])


def sky(track) -> bytes:
    """SKYnn.BIN: what a car reflects by day, at night, in the rain, in the rain at night; the moon"""
    some = _pics(track.balls) if track.balls else {}
    pics = []
    for name, when in (("CHRD", "day"), ("CHRN", "night"), ("CHRW", "wet"), ("CHNW", "wet night")):
        pics.append((strip(some[name]) if name in some else surroundings(track, when), 128, LIGHT))
    return menus.pictures(pics + [(moon(some.get("SUNN")), 64, PLAIN | LIGHT)])


# ---------------------------------------------------------------- rain
def rain_of(folder: str):
    """a loop that only the bank for bad weather has"""
    for root, dirs, files in os.walk(folder):
        dirs.sort()
        low = {n.lower(): os.path.join(root, n) for n in files}
        for n in sorted(low):
            if not (n.startswith("tram") and n.endswith("w.bnk") and n[:-5] + ".bnk" in low):
                continue
            try:
                wet, dry = (audio.read_bank(_read(low[x])) for x in (n, n[:-5] + ".bnk"))
            except (FormatError, OSError):
                continue
            for k, s in sorted(wet.items()):
                if s.loop and not any(len(d.samples) == len(s.samples) and np.array_equal(d.samples, s.samples) for d in dry.values()):
                    return s
    return None


def rain() -> audio.Sound:
    """ours: noise, and drops that hit something"""
    rng, n, rate = np.random.default_rng(4), 32768, 22050
    f = np.fft.rfftfreq(n, 1 / rate)
    spec = np.fft.rfft(rng.normal(0, 1, n)) * np.exp(-((np.log2(np.maximum(f, 30) / 2400)) / 1.7) ** 2)
    x = np.fft.irfft(spec, n)
    x *= .16 / x.std()
    t = np.arange(500) / rate
    for _ in range(170):
        at, hz = int(rng.integers(n)), rng.uniform(1100, 4200)
        x[(at + np.arange(500)) % n] += np.sin(2 * np.pi * hz * t) * np.exp(-t * 420) * rng.uniform(.03, .16)
    return audio.Sound(rate, (0, n), np.clip(x, -1, 1))


def rotor() -> audio.Sound:
    """the helicopter: blades that beat the air, over a turbine; everything fits into the loop a whole number of times"""
    rng, n, rate, beats = np.random.default_rng(6), 16384, 22050, 10
    t = np.arange(n) / n
    f = np.fft.rfftfreq(n, 1 / rate)
    air = np.fft.irfft(np.fft.rfft(rng.normal(0, 1, n)) * np.exp(-((np.log2(np.maximum(f, 20) / 320)) / 1.3) ** 2), n)
    beat = (.5 + .5 * np.cos(2 * np.pi * beats * t)) ** 5
    x = air / air.std() * (.05 + .34 * beat)
    x += .45 * beat * np.sin(2 * np.pi * beats * 5 * t) + .035 * np.sin(2 * np.pi * 1180 * t) + .02 * np.sin(2 * np.pi * 1770 * t)
    return audio.Sound(rate, (0, n), np.tanh(x * 1.3) * .8)


def burst() -> audio.Sound:
    """tyres that lose their air"""
    rng, rate = np.random.default_rng(8), 22050
    t = np.arange(rate * 9 // 10) / rate
    noise = rng.normal(0, 1, len(t))
    hiss = noise - np.convolve(noise, np.ones(4) / 4, "same")
    x = .30 * hiss * np.exp(-3.2 * t) * np.minimum(1, t * 30)
    for at, k in ((0, 1), (.07, .7)):
        s = t - at
        x += k * (s > 0) * np.exp(-26 * np.maximum(s, 0)) * (np.sin(2 * np.pi * 95 * s) + .5 * noise)
    return audio.Sound(rate, None, np.tanh(x * 1.5) * .85)


def boom() -> audio.Sound:
    """a barrel blows up: a crack, a deep push and what rolls after it"""
    rng, rate = np.random.default_rng(9), 22050
    t = np.arange(rate * 17 // 10) / rate
    noise, f = rng.normal(0, 1, len(t)), np.fft.rfftfreq(len(t), 1 / rate)

    def low(hz):
        x = np.fft.irfft(np.fft.rfft(noise) / (1 + (f / hz) ** 2), len(t))
        return x / x.std()
    x = noise * .7 * np.exp(-45 * t) + low(900) * .55 * np.exp(-9 * t) + low(160) * .55 * np.exp(-2.6 * t) * np.minimum(1, t * 25)
    x += 1.1 * np.sin(2 * np.pi * (38 * t + 3.2 * (1 - np.exp(-14 * t)))) * np.exp(-5 * t)
    return audio.Sound(rate, None, np.tanh(x * 1.4) * np.minimum(1, (t[-1] - t) * 8) * .9)
