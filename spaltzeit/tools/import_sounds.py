#!/usr/bin/env python3
"""Schneidet freie Aufnahmen (CC0, Quellen in CREDITS.md) für das Spiel zurecht.

    python3 tools/import_sounds.py DOWNLOADS art/sfx

Ergebnis: Mono, 16 Bit, 11025 Hz. tools/make_assets.py übernimmt sie anstelle
der errechneten Töne gleichen Namens. Braucht numpy und ffmpeg.
"""
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np

SRC, OUT = Path(sys.argv[1]), Path(sys.argv[2])
RATE = 11025


def read(name):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(SRC / name), "-ac", "1", "-ar", str(RATE), "-f", "s16le", "-"], capture_output=True, check=True).stdout
    return np.frombuffer(raw, "<i2").astype(float) / 32768


def level(a, w=220):
    return np.sqrt(np.convolve(a * a, np.ones(w) / w, "same"))


def cut(a, start, length, fade=.08):
    q = a[int(start * RATE):int((start + length) * RATE)].copy()
    n = min(int(fade * RATE), len(q) // 2)
    q[-n:] *= np.linspace(1, 0, n)
    q[:40] *= np.linspace(0, 1, 40)
    return q


def shot(a, length):
    """Der lauteste Schuss, vor dem es ruhig ist, ab seinem Anschlag."""
    best, at = 0, 0
    env = level(a, 60)
    for i in range(RATE // 3, len(a) - int(length * RATE), 40):
        gain = env[i:i + 200].max() / (env[i - RATE // 4:i - 60].max() + .01) * env[i:i + 200].max()
        if gain > best:
            best, at = gain, i
    on = at + int(np.argmax(np.abs(a[at:at + 400]) > .3 * np.abs(a[at:at + 400]).max()))
    return cut(a, max(0, on - 20) / RATE, length, length * .5)


def loop(a, length):
    """Gleichmäßigste Stelle suchen, Ende in den Anfang überblenden."""
    n, x = int(length * RATE), RATE // 5
    env = level(a, 2000)
    at = min(range(RATE, len(a) - n - x - RATE, RATE // 4), key=lambda i: env[i:i + n + x].std() / env[i:i + n + x].mean())
    # Übergang so legen, dass die Rotorschläge aufeinanderfallen
    head = a[at:at + x]
    n += max(range(-RATE // 6, RATE // 6, 3), key=lambda k: float(head @ a[at + n + k:at + n + k + x]))
    q, t = a[at:at + n].copy(), np.linspace(0, 1, x)
    q[:x] = q[:x] * np.sqrt(t) + a[at + n:at + n + x] * np.sqrt(1 - t)
    return q


def save(name, a, peak=.9, drive=1.0):
    a = np.tanh(a / np.abs(a).max() * drive)
    pcm = np.rint(a / np.abs(a).max() * peak * 32767).astype("<i2")
    body = pcm[:len(pcm) & ~15].tobytes()
    (OUT / f"{name}.wav").write_bytes(b"RIFF" + struct.pack("<I", 36 + len(body)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, RATE, RATE * 2, 2, 16) + b"data" + struct.pack("<I", len(body)) + body)
    print(f"{name}: {len(pcm) / RATE:.2f} s, {len(body) // 1024} KB")


OUT.mkdir(parents=True, exist_ok=True)
sks, mosin = read("guns/sounds/sks.wav"), read("guns/sounds/mosin.wav")
save("ak", shot(sks, .55), drive=2.2)
save("shot", shot(mosin, .65), drive=2.2)
r = np.random.default_rng(5)
q = shot(mosin, .30)                                      # MG: derselbe Schuss kürzer, unten kräftiger
t = np.arange(len(q)) / RATE
save("gun", q / np.abs(q).max() + .8 * np.sin(2 * np.pi * (95 - 90 * t) * t) * np.exp(-t * 16), drive=1.8)
Y = "yell/yelling sounds/"
save("scream", cut(read(Y + "3yell1.wav"), .36, 1.5), drive=1.3)
save("agony", cut(read(Y + "3yell16.wav"), .22, 2.9), drive=1.5)
save("agony2", cut(read(Y + "yell10.wav"), .28, 1.55), drive=1.3)
save("hurt", cut(read(Y + "3grunt5.wav"), .10, .38), drive=1.2)
save("rotor", loop(read("misc/helicopter.mp3"), 2.4), .8, 1.4)
near, bang = cut(read("misc/explosion_0.mp3"), 0, 2.4, .8), cut(read("bang/cannon_02.ogg"), 0, 1.7, .5)
near /= np.abs(near).max()
near[:len(bang)] += .7 * bang / np.abs(bang).max()
save("boom", near, drive=2.0)
