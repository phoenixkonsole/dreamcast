"""Music for the background. The demos came without any (it was on the CD of the full games), so these
pieces are computed here, note by note; they are new and have nothing to do with the music of the original
games. A folder music/ next to the game's files with track01.wav, track02.wav ... takes their place.
(c) 2026 Pascal Papara. GPL-3.0-or-later."""
import struct

import numpy as np

from .textures import rtcw
from . import sounds

RATE = 22050
BLOCK = 4096            # bytes for one side; both sides take turns


# ---- instruments: arrays of floats, one side
def seconds(t):
    return np.arange(int(t * RATE)) / RATE


def equal(s, points):
    """a filter that also fits at the ends of a loop; points: (Hz, dB)"""
    f = np.fft.rfft(s, axis=-1)
    hz = np.fft.rfftfreq(s.shape[-1], 1 / RATE)
    x, y = np.log2([p[0] for p in points]), [p[1] for p in points]
    return np.fft.irfft(f * 10 ** (np.interp(np.log2(np.maximum(hz, 1)), x, y) / 20), s.shape[-1])


def string(hz, length, rng, soft=.5, last=.996):
    """a plucked string"""
    n = max(2, int(RATE / hz + .5))
    total = int(length * RATE)
    y = np.zeros(total + n + 1)
    pluck = rng.uniform(-1, 1, n)
    for _ in range(int(soft * 6)):
        pluck = (pluck + np.roll(pluck, 1)) / 2
    y[1:n + 1] = pluck - pluck.mean()
    for at in range(n + 1, total + n + 1, n):
        end = min(at + n, len(y))
        y[at:end] = last * .5 * (y[at - n:end - n] + y[at - n - 1:end - n - 1])
    return y[1:total + 1]


def power(hz, length, rng, mute=False):
    """two strings and the octave into an amplifier that is too loud"""
    last = .93 if mute else .9985
    s = sum(string(hz * k * d, length, rng, .3, last) * a for k, a in ((1, 1), (1.498, .8), (2, .6)) for d in (.9985, 1.0015))
    s = np.tanh(s * (7 if not mute else 5))
    t = seconds(length)[:len(s)]
    return s * np.minimum(1, (length - t) * 60) * np.minimum(1, t * 900)


def kick(rng, deep=48, long=.32):
    t = seconds(long)
    return np.sin(2 * np.pi * (deep * t + 5.2 * (1 - np.exp(-t * 34)))) * np.exp(-t * 9 / long * .3) + rng.normal(0, .25, len(t)) * np.exp(-t * 400)


def snare(rng, tone=185, long=.24):
    t = seconds(long)
    n = rng.normal(0, 1, len(t))
    n -= np.convolve(n, np.ones(9) / 9, "same")
    return .55 * np.sin(2 * np.pi * (tone * t + 1.4 * (1 - np.exp(-t * 60)))) * np.exp(-t * 26) + .6 * n * np.exp(-t * 17)


def clap(rng):
    t = seconds(.22)
    n = rng.normal(0, 1, len(t))
    n = n - np.convolve(n, np.ones(24) / 24, "same")
    e = sum(np.where(t >= d, np.exp(-(t - d) * 180), 0) for d in (0, .011, .023)) + np.where(t >= .03, np.exp(-(t - .03) * 24), 0)
    return n * e * .5


def hat(rng, long=.05):
    t = seconds(long * 3)
    n = rng.normal(0, 1, len(t))
    return np.diff(np.diff(n, prepend=0), prepend=0) * np.exp(-t / long * 2.4) * .3


def bass(hz, length, drive=1.5):
    t = seconds(length)
    s = sum(np.sin(2 * np.pi * hz * k * t) / k * np.exp(-t * k * 1.2) for k in range(1, 7))
    return np.tanh(s * drive) * np.minimum(1, (length - t) * 50) * np.minimum(1, t * 300)


def sub(hz, length):
    t = seconds(length)
    return np.tanh(1.4 * np.sin(2 * np.pi * (hz * t + .5 * (1 - np.exp(-t * 30))))) * np.minimum(1, (length - t) * 30) * np.minimum(1, t * 200)


def keys(hz, length):
    """an old electric piano"""
    t = seconds(length)
    m = np.sin(2 * np.pi * hz * 14 * t) * np.exp(-t * 9) * .35 + np.sin(2 * np.pi * hz * t) * np.exp(-t * 2) * .9
    return np.sin(2 * np.pi * hz * t + m) * np.exp(-t * 1.7) * np.minimum(1, (length - t) * 25) * (1 + .15 * np.sin(2 * np.pi * 5.1 * t))


def bell(hz, length):
    t = seconds(length)
    return sum(np.sin(2 * np.pi * hz * k * t) * a * np.exp(-t * d) for k, a, d in ((1, 1, 2.4), (2.76, .5, 4), (5.4, .25, 7), (.5, .3, 1.6)))


def pad(hz, length, rng):
    t = seconds(length)
    s = np.zeros(len(t))
    for d in (.994, .998, 1.003, 1.007):
        p = hz * d * t + rng.uniform()
        s += (p % 1) * 2 - 1
    e = np.minimum(1, t / min(1.5, length / 3)) * np.minimum(1, (length - t) / min(1.5, length / 3))
    return s * .25 * e


class Song:
    """lanes that are filled by beats and mixed at the end; what rings over the end starts at the beginning"""
    def __init__(self, bpm, bars, seed):
        self.beat, self.bars = 60 / bpm, bars
        n = int(bars * 4 * self.beat * RATE)
        self.n = (n + BLOCK) // (BLOCK * 2) * BLOCK * 2
        self.beat = self.n / RATE / bars / 4        # the loop is a whole number of blocks
        self.lanes, self.rng = {}, np.random.default_rng(seed)

    def put(self, lane, beat, sound, gain=1., side=0.):
        l = self.lanes.setdefault(lane, np.zeros((2, self.n)))
        at = int(beat * self.beat * RATE) % self.n
        left, right = gain * min(1, 1 - side), gain * min(1, 1 + side)
        while len(sound):
            k = min(len(sound), self.n - at)
            l[0, at:at + k] += sound[:k] * left
            l[1, at:at + k] += sound[:k] * right
            sound, at = sound[k:], 0

    def filter(self, lane, points):
        self.lanes[lane] = equal(self.lanes[lane], points)

    def echo(self, lane, beats, gain, times=3):
        s = self.lanes[lane]
        d = int(beats * self.beat * RATE)
        self.lanes[lane] = s + sum(np.roll(s[::-1] if i % 2 else s, d * i, 1) * gain ** i for i in range(1, times + 1))

    def room(self, lane, gain, long=1.4):
        n = int(long * RATE)
        r = self.rng.normal(0, 1, (2, n)) * np.exp(-np.arange(n) / RATE * 5 / long)
        r = np.concatenate([r, np.zeros((2, self.n - n))], 1) / np.sqrt(n) * 2.4
        s = self.lanes[lane]
        wet = np.fft.irfft(np.fft.rfft(s) * np.fft.rfft(r), self.n)
        self.lanes[lane] = s + gain * wet

    def mix(self, gains, loud=.17):
        s = sum(self.lanes[k] * g for k, g in gains.items())
        s = equal(s, ((20, -30), (32, 0), (9000, 0), (10800, -14)))
        s = np.tanh(s * loud * 1.35 / np.sqrt((s ** 2).mean()))
        return s / np.abs(s).max() * .8


def note(n):        # half tones from the low E of a guitar
    return 82.41 * 2 ** (n / 12)


# ---- pieces: war machines
AMP = ((40, -40), (90, -3), (180, 1), (500, -3), (1600, 2), (3000, 4), (4600, -2), (7000, -26), (11000, -50))


def drums(s, bar, kicks, snares, hats=8, fill=False):
    for k in kicks:
        s.put("kick", bar * 4 + k, kick(s.rng))
    for k in snares:
        s.put("snare", bar * 4 + k, snare(s.rng))
    for i in range(hats):
        s.put("hat", bar * 4 + i * 4 / hats, hat(s.rng, .09 if i == hats - 1 else .035), .5 + .4 * (i % 2 == 0), .3)
    if fill:
        for i in range(8):
            s.put("snare", bar * 4 + 3 + i / 8, snare(s.rng, 150 + i * 12, .16), .45 + i * .06, (i - 4) * .1)


def riff(s, bar, line, gain=1.):
    """line: (beat, length, half tones, muted)"""
    for at, long, n, mute in line:
        for side in (-.9, .9):          # played twice, left and right
            s.put("guitar", bar * 4 + at + s.rng.uniform(0, .008), power(note(n), long * s.beat, s.rng, mute), gain, side)
        s.put("bass", bar * 4 + at, bass(note(n - 12), long * s.beat), gain)


def assault():
    s = Song(132, 32, 11)
    m = [(i * .5, .45, 0, True) for i in range(8)]
    a = m[:3] + [(1.5, .5, 1, False), (2, .25, 0, True), (2.25, .25, 0, True), (2.5, .45, 0, True), (3, .5, 3, False), (3.5, .5, 1, False)]
    b = m[:3] + [(1.5, .5, 6, False), (2, .25, 0, True), (2.25, .25, 0, True), (2.5, .5, 5, False), (3, 1, 3, False)]
    c = [(0, 1.5, 0, False), (1.5, 1.5, 3, False), (3, 1, 1, False)]
    d = [(0, 1.5, -4, False), (1.5, 1.5, -2, False), (3, .5, 1, False), (3.5, .5, 3, False)]
    for bar in range(32):
        part = bar // 8
        fill = bar % 8 == 7
        if part == 2:
            riff(s, bar, c if bar % 2 == 0 else d)
            drums(s, bar, (0, 1.5, 2.5), (1, 3), 4, fill)
        elif part == 3 and bar < 28:
            riff(s, bar, [x for x in m if x[0] < 2 or bar % 2], .7)
            drums(s, bar, (0, 1, 2, 3), (), 8, fill)
        else:
            riff(s, bar, b if bar % 4 == 3 else a)
            drums(s, bar, (0, .75, 1.5, 2, 2.75), (1, 3), 8, fill)
        if part in (0, 2) or bar >= 24:
            for i in range(16):         # a machine in the distance
                s.put("pulse", bar * 4 + i / 4, bass(note(12 + (0, 0, 7, 0, 1, 0, 12, 0)[i % 8]), .1), .5, .7 if i % 2 else -.7)
        if bar % 4 == 0:
            s.put("pad", bar * 4, pad(note(12 + (0, 1, -4, 3)[bar // 4 % 4]), 16 * s.beat, s.rng))
    s.filter("guitar", AMP)
    s.filter("bass", ((30, -10), (60, 0), (400, 0), (1500, -14), (6000, -40)))
    s.filter("pulse", ((100, -30), (600, -6), (1800, 3), (3500, -8), (8000, -30)))
    s.filter("pad", ((60, -20), (200, 0), (900, -6), (4000, -30)))
    s.echo("pulse", .75, .4)
    s.room("snare", .35)
    s.room("pad", .8, 2.5)
    return s.mix(dict(guitar=.34, bass=.5, kick=1.25, snare=.8, hat=.3, pulse=.12, pad=.5))


def descent():
    s = Song(92, 24, 12)
    a = [(0, .9, 0, False), (1, .22, 0, True), (1.25, .22, 0, True), (1.5, .45, 1, False), (2, .9, 0, False), (3, .22, 0, True), (3.5, .5, -2, False)]
    b = [(0, .9, 0, False), (1, .22, 0, True), (1.25, .22, 0, True), (1.5, .45, 3, False), (2, 1, 5, False), (3, 1, 6, False)]
    for bar in range(24):
        if 4 <= bar < 20:
            riff(s, bar, b if bar % 4 == 3 else a)
            drums(s, bar, (0, 1.25, 2, 2.25), (1, 3), 8, bar % 8 == 7)
        else:
            for i in range(8):
                s.put("kick", bar * 4 + i / 2, kick(s.rng, 42), .7 if i % 2 == 0 else .3)
        for i in range(8):
            n = (0, 3, 1, 6, 0, 8, 7, 1)[(i + bar) % 8]
            s.put("bell", bar * 4 + i / 2, bell(note(24 + n), .8), .5 if i % 3 else .9, -.6 if i % 2 else .6)
        if bar % 2 == 0:
            s.put("pad", bar * 4, pad(note((0, 1, -2, 0)[bar // 2 % 4]), 8 * s.beat, s.rng))
    s.filter("guitar", AMP)
    s.filter("bass", ((30, -10), (60, 0), (400, 0), (1500, -14), (6000, -40)))
    s.filter("bell", ((200, -20), (700, 0), (2500, -6), (6000, -30)))
    s.filter("pad", ((40, -10), (120, 0), (700, -8), (3000, -30)))
    s.echo("bell", .75, .5)
    s.room("bell", .7, 2.)
    s.room("snare", .5, 1.8)
    return s.mix(dict(guitar=.36, bass=.5, kick=1.2, snare=.85, hat=.25, bell=.14, pad=.6))


def reactor():
    s = Song(108, 28, 13)
    for bar in range(28):
        n = (0, 0, 3, 1)[bar // 2 % 4]
        for i in range(16):
            if (i * 5 + bar) % 16 not in (3, 7, 14):
                s.put("pulse", bar * 4 + i / 4, bass(note(n + (0, 0, 12, 0, 7, 0, 0, 10)[i % 8]), .13, 3), .6 if i % 4 else 1, .5 if i % 2 else -.5)
        s.put("bass", bar * 4, bass(note(n - 12), 1.8 * s.beat))
        s.put("bass", bar * 4 + 2.5, bass(note(n - 12), 1.2 * s.beat), .8)
        if bar >= 4:
            drums(s, bar, (0, 2, 2.75) if bar % 2 else (0, 1.75, 2), (1, 3) if bar >= 8 else (), 16 if 12 <= bar < 20 else 8, bar % 8 == 7)
        if 12 <= bar < 24:
            riff(s, bar, [(0, 1.9, n, False), (2, .4, n, True), (2.5, .4, n, True), (3, .9, n + (1 if bar % 2 else 5), False)], .8)
        if bar % 2 == 0:
            s.put("pad", bar * 4, pad(note(12 + n), 8 * s.beat, s.rng))
            s.put("pad", bar * 4, pad(note(19 + n), 8 * s.beat, s.rng), .6)
        if bar % 4 == 2:
            s.put("bell", bar * 4 + 1.5, bell(note(31), 2.5), .8, .6)
    s.lanes.setdefault("guitar", np.zeros((2, s.n)))
    s.filter("guitar", AMP)
    s.filter("bass", ((30, -10), (60, 0), (500, 0), (2000, -14), (6000, -40)))
    s.filter("pulse", ((60, -20), (200, 0), (1500, 0), (3500, -10), (8000, -34)))
    s.filter("pad", ((60, -20), (200, 0), (1200, -6), (4000, -26)))
    s.echo("pulse", .75, .35)
    s.echo("bell", 1.5, .55, 4)
    s.room("pad", .8, 2.5)
    s.room("snare", .4)
    return s.mix(dict(guitar=.26, bass=.5, kick=1.2, snare=.75, hat=.25, pulse=.3, bell=.12, pad=.5))


# ---- pieces: back streets
def crackle(s, gain):
    n = np.zeros((2, s.n))
    at = s.rng.integers(0, s.n - 3, int(s.n / RATE * 14))
    n[s.rng.integers(0, 2, len(at)), at] = s.rng.uniform(-1, 1, len(at))
    s.lanes["dust"] = equal(n * 6 + s.rng.normal(0, .06, (2, s.n)), ((200, -30), (1500, 0), (6000, 0), (9000, -20))) * gain


def beat(s, bar, kicks, swing=.08, open_at=None, claps=(1, 3)):
    for k in kicks:
        s.put("kick", bar * 4 + k + (swing if k * 4 % 2 == 1 else 0), kick(s.rng, 44, .4))
    for k in claps:
        s.put("snare", bar * 4 + k + .015, snare(s.rng, 175, .22), .9)
        s.put("snare", bar * 4 + k + .02, clap(s.rng), .8)
    for i in range(8):
        s.put("hat", bar * 4 + i / 2 + (swing * 1.4 if i % 2 else 0), hat(s.rng, .12 if i == open_at else .03), (.9, .55)[i % 2] * s.rng.uniform(.8, 1), .25)


def alley():
    s = Song(88, 24, 21)
    chords = ((8, 11, 15), (8, 12, 15), (4, 8, 11), (3, 6, 10))
    roots = (-4, -4, -8, -9)
    hook = ((0, 20), (.75, 23), (1.5, 22), (2.25, 20), (3, 15), (3.5, 18))
    for bar in range(24):
        k = bar % 4
        if bar % 12 != 11:
            beat(s, bar, (0, .75, 2.25, 2.5) if bar % 2 else (0, 1.75, 2.5), .07, 7 if k == 3 else None)
        for at, long in ((0, .7), (.75, .5), (1.75, .6), (2.5, 1.2)):
            s.put("sub", bar * 4 + at, sub(note(roots[k]) / 2, long * s.beat))
        for n in chords[k]:
            s.put("keys", bar * 4 + .02, keys(note(n + 12), 1.6 * s.beat), .6, (n % 3 - 1) * .4)
            s.put("keys", bar * 4 + 2.55, keys(note(n + 12), .9 * s.beat), .45, (n % 3 - 1) * .4)
        if bar >= 8 and bar % 12 < 8 or bar >= 20:
            for at, n in hook:
                s.put("bell", bar * 4 + at, bell(note(n + 12), 1.2), .6 if bar % 2 else .8, .3)
        if bar % 4 == 0:
            s.put("pad", bar * 4, pad(note(20), 16 * s.beat, s.rng))
    s.filter("bell", ((200, -20), (800, 0), (2200, -4), (5000, -24)))
    s.filter("keys", ((80, -20), (250, 0), (1800, -2), (5000, -20)))
    s.filter("pad", ((200, -20), (500, 0), (1500, -8), (4000, -30)))
    s.echo("bell", .75, .4)
    s.room("keys", .3)
    s.room("snare", .2, .7)
    crackle(s, 1)
    return s.mix(dict(kick=1.2, snare=.9, hat=.28, sub=.42, keys=.42, bell=.2, pad=.3, dust=.07))


def underground():
    s = Song(74, 20, 22)
    line = (0, 1, 0, -2, 0, 1, 3, 1)
    for bar in range(20):
        if bar >= 2:
            beat(s, bar, (0, 1.5, 2.75) if bar % 2 else (0, .5, 2.5), .09, None, (1, 3) if bar >= 4 else ())
        root = line[bar % 8]
        s.put("sub", bar * 4, sub(note(root) / 2, 1.8 * s.beat))
        s.put("sub", bar * 4 + 2.5, sub(note(root) / 2, 1.1 * s.beat))
        for i in range(8):
            n = root + (12, 19, 24, 27, 24, 19, 15, 13)[i]
            s.put("pluck", bar * 4 + i / 2 + (.09 if i % 2 else 0), string(note(n), .9, s.rng, .8, .992), .8, -.5 if i % 2 else .5)
        s.put("pad", bar * 4, pad(note(12 + root), 4.4 * s.beat, s.rng))
        if bar % 4 == 3:
            s.put("bell", bar * 4 + 2, bell(note(37), 2.4), .8, -.4)
    s.filter("pluck", ((80, -20), (200, 0), (1500, 0), (4000, -20)))
    s.filter("pad", ((60, -20), (150, 0), (700, -4), (2500, -26)))
    s.echo("pluck", .75, .45)
    s.echo("bell", 1, .6, 4)
    s.room("pluck", .6, 2.2)
    s.room("snare", .5, 1.6)
    crackle(s, .8)
    return s.mix(dict(kick=1.2, snare=.9, hat=.26, sub=.42, pluck=.55, bell=.16, pad=.5, dust=.06))


def lounge():
    s = Song(96, 24, 23)
    chords = ((5, 8, 12, 15), (10, 14, 17, 20), (3, 7, 10, 14), (8, 12, 15, 19))
    roots = (-7, -2, -9, -4)
    for bar in range(24):
        k = bar % 4
        beat(s, bar, (0, 1.25, 2.5, 3.75) if bar % 2 else (0, .75, 2.5), .06, 5 if bar % 2 else None)
        for at, up in ((0, 0), (.75, 12), (1.5, 0), (2, 7), (2.75, 10), (3.5, 12)):
            s.put("bass", bar * 4 + at, bass(note(roots[k] + up - (12 if up > 7 else 0)), .42 * s.beat, 1.1))
        for at in ((.5, 1.75, 3.25) if bar % 2 else (0, 1.5, 2.75)):
            for n in chords[k]:
                s.put("keys", bar * 4 + at, keys(note(n + 12), .7 * s.beat), .5, (n % 5 - 2) * .25)
        for i in range(16):         # a guitar that is only scratched
            if (i * 7 + bar) % 5 < 2:
                s.put("scratch", bar * 4 + i / 4 + (.05 if i % 2 else 0), string(note(chords[k][i % 4] + 12), .07, s.rng, 0, .9), .9, -.6)
        if 8 <= bar < 16:
            for at, n in ((0, 27), (.5, 29), (1, 32), (2.5, 29), (3, 27), (3.5, 24)) if bar % 2 == 0 else ((.5, 24), (1, 22), (1.5, 20)):
                s.put("bell", bar * 4 + at, keys(note(n + 12), 1.2 * s.beat), .8, .4)
    s.filter("bass", ((30, -10), (60, 0), (700, 0), (2000, -10), (6000, -40)))
    s.filter("keys", ((80, -20), (250, 0), (2500, -2), (6000, -20)))
    s.filter("scratch", ((200, -30), (900, 0), (3500, 0), (7000, -20)))
    s.echo("bell", .75, .35)
    s.room("keys", .3)
    s.room("snare", .2, .6)
    crackle(s, .7)
    return s.mix(dict(kick=1.2, snare=.8, hat=.28, bass=.5, keys=.2, scratch=.14, bell=.16, dust=.05))


PIECES = {"quake2": (assault, descent, reactor), "kingpin": (alley, underground, lounge)}


# ---- files
def pack(s, rate):
    """s: [2, n] from -1 to 1. A head of 2 KB, then blocks: left, right, left ..."""
    n = s.shape[1] // (BLOCK * 2) * BLOCK * 2
    if not n:
        raise ValueError("too short")
    sides = [rtcw.adpcm(np.rint(np.clip(x[:n], -1, 1) * 32000).astype(int).tolist(), True)[:n // 2].ljust(n // 2, b"\x80") for x in s]
    out = bytearray(struct.pack("<4s2I", b"Q2MU", rate, n // 2 // BLOCK).ljust(2048, b"\0"))
    for at in range(0, n // 2, BLOCK):
        out += sides[0][at:at + BLOCK] + sides[1][at:at + BLOCK]
    return bytes(out)


def piece(game, number):
    return pack(PIECES[game][number](), RATE)


def own(data):
    """a WAV of the player, 16 or 8 bits"""
    at, form = 12, None
    if data[:4] != b"RIFF":
        raise ValueError("not a WAV")
    while at + 8 <= len(data):
        kind, size = data[at:at + 4], struct.unpack_from("<I", data, at + 4)[0]
        if kind == b"fmt ":
            form = struct.unpack_from("<2H2I2H", data, at + 8)
        elif kind == b"data" and form:
            kind, channels, rate, _, _, bits = form
            if kind not in (1, 0xfffe) or bits not in (8, 16) or not 1 <= channels <= 8:
                raise ValueError("only WAV with 8 or 16 bits")
            raw = data[at + 8:at + 8 + size]
            s = np.frombuffer(raw[:len(raw) // 2 * 2], "<i2") / 32768. if bits == 16 else (np.frombuffer(raw, "u1") - 128.) / 128
            s = s[:len(s) // channels * channels].reshape(-1, channels).T
            s = np.stack([s[0], s[min(1, channels - 1)]])
            if rate > RATE:
                s = np.stack([rtcw.resampled(x, rate, RATE) for x in s])
                rate = RATE
            return pack(s, rate)
        at += 8 + size + (size & 1)
    raise ValueError("a WAV without sound")
