#!/usr/bin/env python3
"""Speaks the short calls of a race and packs them: VOICE_E.BIN and VOICE_D.BIN in sodium/voice.
usage: voice.py    needs pico2wave (SVOX Pico, Apache licence 2.0; Debian: libttspico-utils)

(c) 2026 Pascal Papara. GPL v3.
"""
import os
import subprocess
import sys
import tempfile
import wave

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "../../redline/tools")]
from sdata import sound  # noqa: E402

# in the order of the calls in src/main.c
CALLS = (("Three!", "Drei!"), ("Two!", "Zwei!"), ("One!", "Eins!"), ("Go!", "Los!"), ("Last lap!", "Letzte Runde!"), ("Best lap!", "Beste Runde!"), ("First place! You win!", "Erster Platz! Gewonnen!"), ("Second place.", "Zweiter Platz."),
         ("Third place.", "Dritter Platz."), ("Fourth place.", "Vierter Platz."), ("You are out!", "Du bist raus!"), ("One car less!", "Einer weniger!"), ("Wrong way!", "Falsche Richtung!"), ("Perfect start!", "Perfekter Start!"), ("Endless slide!", "Endloser Drift!"), ("That was close!", "Das war knapp!"), ("Finish!", "Ziel!"))


def radio(x, rate):
    """as from the radio in the car: no low, no very high, pressed together"""
    f = np.fft.rfft(np.pad(x, 800))
    hz = np.arange(len(f)) * rate / (len(x) + 1600)
    y = np.fft.irfft(f * np.clip((hz - 180) / 160, 0, 1) * np.clip((6200 - hz) / 1600, 0, 1) * (1 + .7 * np.exp(-((hz - 2600) / 900) ** 2)))
    slow = np.sqrt(np.convolve(y ** 2, np.ones(400) / 400, "same")) + .02
    y = np.tanh(y / slow ** .6 * .9 / np.abs(y / slow ** .6).max() * 2.2)
    loud = np.flatnonzero(np.convolve(np.abs(y), np.ones(80) / 80, "same") > .02)
    y = y[max(loud[0] - 100, 0):loud[-1] + 400]
    y[-300:] *= np.linspace(1, 0, 300)
    return y / np.abs(y).max() * .92


def main():
    for k, (lang, letter) in enumerate((("en-US", "E"), ("de-DE", "D"))):
        out = []
        for i, call in enumerate(CALLS):
            with tempfile.TemporaryDirectory() as d:
                f = os.path.join(d, "a.wav")
                subprocess.run(["pico2wave", "-l", lang, "-w", f, f'<speed level="112"><pitch level="82">{call[k]}</pitch></speed>'], check=True)
                with wave.open(f) as w:
                    rate, x = w.getframerate(), np.frombuffer(w.readframes(w.getnframes()), "<i2") / 32768
            out.append((i, rate, radio(x, rate), -1))
        b = sound.record(out)
        with open(os.path.join(HERE, "../voice", f"VOICE_{letter}.BIN"), "wb") as f:
            f.write(b)
        print(letter, len(b), "bytes,", *(f"{len(x) / r:.2f}" for _, r, x, _ in out), "s")


if __name__ == "__main__":
    main()
