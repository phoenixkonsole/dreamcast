"""Sounds, all computed here. Writes *.WAV, 16 bit, one channel. (c) 2026 Pascal Papara. GPL v3."""
from __future__ import annotations

import io
import wave

import numpy as np


def _wav(a, rate, loud=.8):
    a = a / max(abs(a).max(), 1e-6) * loud
    n = len(a) // 32 * 32
    f = io.BytesIO()
    with wave.open(f, "wb") as w:
        w.setparams((1, 2, rate, 0, "NONE", ""))
        w.writeframes((a[:n] * 32767).astype("<i2").tobytes())
    return f.getvalue()


def _low(a, k):
    """takes the high tones away, k: 0 all .. 1 none"""
    out, y = np.empty_like(a), 0.
    for i, x in enumerate(a):
        y += (x - y) * k
        out[i] = y
    return out


def make() -> dict[str, bytes]:
    rng, r = np.random.default_rng(3), 22050

    def t(s):
        return np.arange(int(s * r)) / r

    def noise(s):
        return rng.uniform(-1, 1, int(s * r))

    def sweep(s, a, b):
        x = t(s)
        return np.sin(2 * np.pi * np.cumsum(a + (b - a) * x / s) / r)
    x = t(.16)
    shot = noise(.16) * np.exp(-x * 45) + sweep(.16, 320, 60) * np.exp(-x * 28)
    x = t(.3)
    bolt = (sweep(.3, 1500, 300) + .5 * sweep(.3, 2210, 460)) * np.exp(-x * 13)
    x = t(.14)
    hit = (np.sin(2 * np.pi * 1870 * x) + np.sin(2 * np.pi * 2930 * x) + .5 * noise(.14)) * np.exp(-x * 38)
    x = t(1.1)
    boom = _low(noise(1.1), .12) * np.exp(-x * 4.5) * 3 + sweep(1.1, 90, 28) * np.exp(-x * 5)
    x = t(.1)
    step = _low(noise(.1), .25) * np.exp(-x * 42)
    x = t(.25)
    hurt = np.sign(sweep(.25, 210, 90)) * np.exp(-x * 12) + _low(noise(.25), .3) * np.exp(-x * 20)
    x = t(.55)
    load = sum(np.where(x > a, noise(.55) * np.exp(-np.maximum(x - a, 0) * 90), 0) for a in (0, .2, .44))
    x = t(.45)
    alert = np.where(x % .15 < .1, np.sin(2 * np.pi * (700 + 260 * (x // .15)) * x), 0) * np.exp(-x * 2)
    x = t(.9)
    pulse = (sweep(.9, 60, 900) * .6 + _low(noise(.9), .5) * .5) * np.exp(-x * 4) + sweep(.9, 70, 40) * np.exp(-x * 3)
    x = t(1.3)
    done = sum(np.where(x > .16 * i, np.sin(2 * np.pi * f * x) * np.exp(-np.maximum(x - .16 * i, 0) * 5), 0)
               for i, f in enumerate((392, 523.25, 659.25, 784)))
    # sea and wind, without a seam: 5.9 s at 11 kHz are the most one sound may have
    n, low = 65024, 11025
    f = np.fft.rfftfreq(n, 1 / low)
    line = np.fft.rfft(rng.normal(size=n)) / np.maximum(f, 40) ** .8
    sea = np.fft.irfft(line, n)
    sea /= abs(sea).max()
    a = np.arange(n) / n * 2 * np.pi
    sea *= .45 + .35 * np.sin(a) ** 2 + .2 * np.sin(2 * a + 1)
    for _ in range(5):                                       # a bird now and then
        at, m, up = int(rng.integers(n - 3000)), 1500, rng.uniform(1900, 2900)
        q = np.arange(m) / low
        sea[at:at + m] += .10 * np.sin(2 * np.pi * (up * q + 25 * np.sin(q * 60))) * np.sin(np.pi * np.arange(m) / m) ** 2
    out = {"SHOT": shot, "BOLT": bolt, "HIT": hit, "BOOM": boom, "STEP": step, "HURT": hurt, "LOAD": load, "ALERT": alert,
           "PULSE": pulse, "DONE": done}
    return {**{k + ".WAV": _wav(v, r) for k, v in out.items()}, "SEA.WAV": _wav(sea, low, .7)}
