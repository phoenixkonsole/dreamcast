#!/usr/bin/env python3
"""Three short tunes for Alltag, composed and played by this file: Tag, Nacht, Kampf. music.py FOLDER writes TAG.PRM, NACHT.PRM, KAMPF.PRM,
with --wav to listen on a PC. Plucked strings after Karplus and Strong, a flute, drums out of noise. (c) 2026 Pascal Papara. The tunes: CC0."""

import os
import sys
import wave

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "convert"))
from scene import music  # noqa: E402

RATE = 22050
rng = np.random.default_rng(4)


def hz(note):
    return 440 * 2 ** ((note - 69) / 12)


def pluck(note, long, soft=.5):
    n, p = int(long * RATE), int(round(RATE / hz(note)))
    b = rng.uniform(-1, 1, p)
    for _ in range(int(1 + soft * 6)):
        b = (b + np.roll(b, 1)) / 2
    b /= np.abs(b).max()
    rows = [b]
    for _ in range(n // p + 1):                 # every round a little duller
        b = .996 * (.5 * b + .5 * np.roll(b, 1))
        rows.append(b)
    return np.concatenate(rows)[:n] * np.minimum(1, np.linspace(long * 12, 0, n))


def flute(note, long):
    t = np.arange(int(long * RATE)) / RATE
    f = hz(note) * (1 + .004 * np.sin(2 * np.pi * 5 * t) * np.minimum(1, t * 2))
    a = 2 * np.pi * np.cumsum(f) / RATE
    breath = np.convolve(rng.normal(size=len(t)), np.ones(6) / 6, "same") * .06
    return (np.sin(a) + .25 * np.sin(2 * a) + .08 * np.sin(3 * a) + breath) * np.minimum(1, t * 12) * np.minimum(1, (long - t) * 7) * .45


def drum(low, long=.5, noise=.25):
    t = np.arange(int(long * RATE)) / RATE
    return np.sin(2 * np.pi * low * (t + .05 * (1 - np.exp(-t * 22)))) * np.exp(-t * 9) + noise * rng.normal(size=len(t)) * np.exp(-t * 50)


class Tape:
    def __init__(self, beats, bpm):
        self.beat = 60 / bpm
        self.v = np.zeros(int(beats * self.beat * RATE))

    def add(self, at, s, loud):
        i = int(at * self.beat * RATE)
        for k, part in ((i, s[:max(0, len(self.v) - i)]), (0, s[max(0, len(self.v) - i):])):      # what rings on is heard at the beginning
            self.v[k:k + len(part)] += part * loud

    def room(self, much=.22):
        for d, g in ((.031, .5), (.067, .4), (.113, .33), (.19, .25), (.29, .18)):
            self.v += np.roll(self.v, int(d * RATE)) * g * much
        return self.v / np.abs(self.v).max() * .85


def day():
    t, chords = Tape(64, 84), [(45, 57, 60, 64), (41, 57, 60, 65), (48, 55, 60, 64), (43, 55, 59, 62)] * 4
    for b, c in enumerate(chords):
        for i, k in enumerate((0, 1, 2, 3, 2, 1, 2, 3)):
            t.add(b * 4 + i / 2, pluck(c[k], 2.2), .5 if i else .75)
    tune = [(8, 76, 1.5), (9.5, 74, .5), (10, 72, 1), (11, 69, 1), (12, 72, 2), (14, 74, 2), (16, 76, 1.5), (17.5, 79, .5), (18, 76, 1), (19, 74, 1), (20, 72, 3), (24, 69, 1), (25, 72, 1), (26, 74, 1), (27, 76, 1), (28, 74, 3.5),
            (40, 81, 1.5), (41.5, 79, .5), (42, 76, 2), (44, 77, 1), (45, 76, 1), (46, 72, 2), (48, 74, 1.5), (49.5, 76, .5), (50, 79, 2), (52, 74, 3), (56, 72, 1), (57, 74, 1), (58, 76, 1), (59, 72, 1), (60, 69, 3.5)]
    for at, n, long in tune:
        t.add(at, flute(n, long * t.beat * 1.05), .42)
    return t.room()


def night():
    t = Tape(48, 58)
    for b, c in enumerate([(38, 57, 62, 65), (43, 58, 62, 67), (36, 55, 60, 64), (41, 57, 60, 65), (38, 57, 62, 65), (45, 57, 61, 64)] * 2):
        for i, k in enumerate((0, 1, 3, 2)):
            t.add(b * 4 + i, pluck(c[k], 3.5, .9), .6 if i else .8)
    for at, n, long in [(4, 69, 3), (8, 70, 2), (10, 67, 2), (12, 65, 3.5), (20, 64, 3), (26, 69, 2), (28, 74, 3), (32, 72, 2), (34, 70, 2), (36, 69, 3.5), (44, 64, 1.5), (45.5, 65, .5), (46, 62, 2)]:
        t.add(at, flute(n - 12, long * t.beat), .5)
    return t.room(.4)


def fight():
    t = Tape(64, 132)
    for b in range(16):
        for at, low, loud in ((0, 62, 1), (1.5, 62, .7), (2, 92, .75), (3, 62, .8), (3.5, 92, .55)):
            t.add(b * 4 + at, drum(low), loud)
        for i in range(8):
            t.add(b * 4 + i / 2, drum(900, .08, .9), .16 if i % 2 else .1)
        root = (40, 40, 43, 38)[b % 4]
        for i, k in enumerate((0, 0, 12, 0, 7, 0, 10, 12)):
            t.add(b * 4 + i / 2, pluck(root + k, .35, .2), .55)
    for start in (16, 48):
        for at, n, long in [(0, 76, 1), (1, 79, .5), (1.5, 76, .5), (2, 74, 2), (4, 71, 1), (5, 74, .5), (5.5, 76, .5), (6, 71, 2), (8, 79, 1), (9, 81, .5), (9.5, 79, .5), (10, 76, 2), (12, 74, 1), (13, 71, 1), (14, 69, 1), (15, 71, 1)]:
            t.add(start + at, flute(n, long * t.beat), .5)
    return t.room(.15)


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    for name, make in (("TAG", day), ("NACHT", night), ("KAMPF", fight)):
        v = (make() * 32000).astype(np.int16)
        with open(os.path.join(out, name + ".PRM"), "wb") as f:
            f.write(music(v, RATE))
        if "--wav" in sys.argv:
            with wave.open(os.path.join(out, name.lower() + ".wav"), "wb") as w:
                w.setparams((1, 2, RATE, 0, "NONE", ""))
                w.writeframes(v.tobytes())
        print(f"{name}: {len(v) / RATE:.1f} seconds")


if __name__ == "__main__":
    main()
