"""Font, sounds and music of Redline Atlas, all computed. The letters are DejaVu Sans (Bitstream Vera licence).

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import struct

import numpy as np
from PIL import Image, ImageDraw, ImageFont

RATE = 22050
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"


def adpcm(x: np.ndarray) -> bytes:
    """4 bits a sample as the sound chip of the console takes them (Yamaha), low half first"""
    scale, out, low = (230, 230, 230, 230, 307, 409, 512, 614), bytearray(), 0
    s, step = 0, 127
    for i, v in enumerate((np.clip(x, -1, 1) * 30000).astype(int).tolist()):
        d = v - s
        n = min(7, abs(d) * 4 // step)
        move = (n * 2 + 1) * step >> 3
        s = max(-32768, min(32767, s - move if d < 0 else s + move))
        step = max(127, min(24576, step * scale[n] >> 8))
        n |= 8 if d < 0 else 0
        if i & 1:
            out.append(low | n << 4)
        else:
            low = n
    return bytes(out)


def _t(s):
    return np.arange(int(RATE * s)) / RATE


def _low(x, n):
    return np.convolve(x, np.ones(n) / n, "same")


def _loop(rng, s, n):
    """noise whose end fits to its start"""
    x = _low(rng.normal(0, 1, int(RATE * s) // 16 * 16 + 2048), n)
    k = np.linspace(0, 1, 2048)
    x[:2048] = x[:2048] * k ** .5 + x[-2048:] * (1 - k) ** .5
    return x[:-2048]


def effects() -> dict[str, np.ndarray]:
    rng, out = np.random.default_rng(5), {}
    n = 220 * 16                                # sixteen periods of 100 Hz
    t = np.arange(n) / RATE
    f = RATE / 220
    wave = sum(a * np.sin(2 * np.pi * f * k / 4 * t + k * 1.7) for k, a in ((2, .8), (3, .35), (4, 1), (5, .2), (6, .55), (8, .5), (10, .3), (12, .25), (16, .2)))
    out["ENGINE"] = np.tanh(wave * .8) * .7
    x = _loop(rng, .7, 3)
    tt = np.arange(len(x)) / RATE
    out["SKID"] = x * .5 + .22 * np.sign(np.sin(2 * np.pi * 740 * tt + 3 * np.sin(2 * np.pi * 10 * tt)))
    out["WIND"] = _loop(rng, 1.2, 9) * 1.8
    t = _t(.6)
    out["CRASH"] = np.tanh((_low(rng.normal(0, 1, len(t)), 6) * 4 + .3 * np.sin(2 * np.pi * 1700 * t)) * np.exp(-8 * t) * 2)
    for name, freq, s in (("BEEP", 440, .25), ("GO", 880, .6), ("MENU", 990, .07)):
        t = _t(s)
        out[name] = np.sin(2 * np.pi * freq * t + .8 * np.sin(4 * np.pi * freq * t)) * np.minimum(1, (s - t) * 30) * .6
    t = _t(.5)
    out["LAP"] = sum(np.sin(2 * np.pi * h * (t - d)) * np.exp(-7 * (t - d)) * (t > d) for h, d in ((660, 0), (880, .1), (1320, .2))) * .4
    n = RATE * 24 // 10 // 16 * 16              # up and down, twice in the loop
    t = np.arange(n) / RATE
    pitch = 760 + 330 * -np.cos(2 * np.pi * t * 2 / (n / RATE))
    phase = 2 * np.pi * np.cumsum(pitch) / RATE
    phase *= np.round(phase[-1] / (2 * np.pi)) * 2 * np.pi / phase[-1]
    out["SIREN"] = np.tanh(1.6 * np.sin(phase) + .5 * np.sin(2 * phase)) * .5
    t = _t(.42)
    out["RADIO"] = (np.sign(np.sin(2 * np.pi * 1240 * t)) * ((t < .09) | ((t > .13) & (t < .2))) * .22
                    + _low(rng.normal(0, 1, len(t)), 2) * .16 * (t > .2) * np.minimum(1, (.42 - t) * 20))
    t = _t(.7)
    out["COIN"] = sum(np.sin(2 * np.pi * h * (t - d)) * np.exp(-9 * (t - d)) * (t > d) for h, d in ((1319, 0), (1661, .07), (1976, .14), (2637, .21))) * .33
    t = _t(.35)
    out["THUD"] = np.tanh((np.sin(2 * np.pi * (70 * t + 2 * (1 - np.exp(-t * 40)))) + _low(rng.normal(0, 1, len(t)), 14) * 2) * np.exp(-13 * t) * 1.4)
    return out


SONGS = {"MUSIC.BIN": ("OPEN ROAD", 132, 132, [45, 41, 48, 43, 45, 41, 38, 40], {45, 38, 40}, [69, 72, 74, 76, 79, 81]),       # A F C G A F D E
         "CHASE.BIN": ("NO WAY BACK", 77, 156, [40, 40, 43, 38, 40, 40, 36, 35], {40, 38}, [64, 67, 69, 70, 71, 74])}           # E E G D E E C B


def music(seed=132, tempo=132, roots=(), minor=(), scale=()) -> np.ndarray:
    """thirty-two bars: drums, bass, chords and a lead made up here"""
    rng, beat, fast = np.random.default_rng(seed), 60 / tempo, tempo > 145
    total = int(RATE * beat * 128)
    mix = np.zeros(total + RATE)

    def put(at, x, vol):
        a = int(at * beat * RATE)
        mix[a:a + len(x)] += x[:len(mix) - a] * vol

    def saw(note, s, cut):
        t = _t(s)
        f = 440 * 2 ** ((note - 69) / 12)
        x = sum(np.sin(2 * np.pi * f * k * t) / k * np.exp(-t * k * cut) for k in range(1, 9))
        return x * np.minimum(1, np.minimum(t * 200, (s - t) * 40))
    t = _t(.28)
    kick = np.sin(2 * np.pi * (45 * t + 6 * (1 - np.exp(-t * 30)))) * np.exp(-t * 11)
    t = _t(.2)
    snare = (rng.normal(0, .5, len(t)) + .6 * np.sin(2 * np.pi * 190 * t)) * np.exp(-t * 20)
    t = _t(.05)
    hat = np.diff(rng.normal(0, .5, len(t) + 1)) * np.exp(-t * 90)
    line, k = [], 2
    for _ in range(64):                         # a walk over the scale, repeated so that it is a tune
        k = int(np.clip(k + rng.choice((-2, -1, 0, 1, 1, 2)), 0, 5))
        line.append(scale[k] if rng.random() < .62 else 0)
    for bar in range(32):
        r, b = roots[bar % 8], bar * 4
        for q in range(4):
            if bar >= 4:
                put(b + q, kick, .8)
            if q % 2 and bar >= 4:
                put(b + q, snare, .45)
            put(b + q + .5, hat, .4)
            put(b + q + .25, hat, .16)
            if fast:
                put(b + q + .75, hat, .22)
                put(b + q + (.5 if q == 2 else .75), kick, .5 * (bar >= 4 and q > 1))
        for e in range(8):
            put(b + e * .5, saw(r - (0 if e % 4 != 3 else -12), beat * .42, 5), .34)
            if fast:                            # the bass never rests
                put(b + e * .5 + .25, saw(r + (12 if e % 2 else 0), beat * .2, 7), .24)
        third = 3 if r in minor else 4
        for note in (12, 12 + third, 19):
            put(b, saw(r + note, beat * 3.8, 1.2), .085)
        if bar >= 8:
            for e in range(8):
                if note := line[(bar % 4) * 8 + e + (32 if bar % 8 > 3 else 0)]:
                    put(b + e * .5, saw(note, beat * .6, 3), .15)
                    put(b + e * .5 + .75, saw(note, beat * .5, 3), .05)
    mix[:RATE] += mix[total:]                   # what still sounds at the end goes to the start
    x = mix[:total // 64 * 64]
    return np.tanh(x * .9) * .85


def ui() -> bytes:
    """font: 512 x 256, 4 bits for each of alpha and colour, 96 letters of 32 x 40; then their widths; then the sounds"""
    sheet, d = Image.new("L", (512, 256), 0), None
    d, font, widths = ImageDraw.Draw(sheet), ImageFont.truetype(FONT, 28), bytearray()
    for i in range(96):
        ch = chr(32 + i) if i < 95 else "\u00b7"
        d.text((i % 16 * 32 + 2, i // 16 * 40 + 2), ch, font=font, fill=255)
        widths.append(min(32, int(font.getlength(ch)) + 1))
    a = np.asarray(sheet).astype(np.uint16) >> 4
    px = (a << 12 | 0xFFF).astype("<u2").tobytes()
    table, body = b"", b""
    fx = effects()
    for x in fx.values():
        n = len(x) // 16 * 16
        table += struct.pack("<II", len(body), n * 2)
        body += (np.clip(x[:n], -1, 1) * 30000).astype("<i2").tobytes()
    return b"RLU1" + struct.pack("<I", len(fx)) + bytes(widths) + table.ljust(16 * 8, b"\0") + bytes(24) + px + body


def song(x=None, rate=RATE) -> bytes:
    data = adpcm(x)
    return b"RLM1" + struct.pack("<II", rate, len(data)) + bytes(20) + data
