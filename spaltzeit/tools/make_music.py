#!/usr/bin/env python3
"""Die Musik von SPALTZEIT: Noten, gespielt von fluidsynth mit FluidR3_GM (MIT-Lizenz).

    python3 tools/make_music.py art/music [stück …]      # braucht fluidsynth, fluid-soundfont-gm, ffmpeg, g++

Ergebnis je Stück eine .snm, die Teil des Projekts ist: "SPM1", Zahl der Abtastwerte bei
22.050 Hz, dann Mitte (volle Rate) und Seite (halbe Rate) als IMA-ADPCM. Jedes Stück wird
zweimal hintereinander gespielt und der zweite Durchgang behalten: der Nachklang vom Ende
liegt damit unter dem Anfang, und die Schleife hat keine Naht.

Das Hauptmotiv D-A-B-A, F-E-D steht im Titel, kehrt bei Mabon verzerrt und bei Merlin in Dur wieder.
"""
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

FONT = "/usr/share/sounds/sf2/FluidR3_GM.sf2"
RATE = 22050
NAMES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
PIANO, CELESTA, BELLS, ORGAN, LUTE, OVERDRIVE, BASS, CELLO, CONTRA, TREMOLO, PIZZ, HARP, TIMPANI, STRINGS, SLOW, CHOIR, OOH = 0, 8, 14, 19, 24, 29, 33, 42, 43, 44, 45, 46, 47, 48, 49, 52, 53
TRUMPET, TROMBONE, TUBA, HORN, BRASS, OBOE, FLUTE, RECORDER, PAN, OCARINA, WARM, SWEEP, FIDDLE, TAIKO, TOM, MARIMBA, VIBES, ROCKORGAN, HALO = 56, 57, 58, 60, 61, 68, 73, 74, 75, 79, 89, 95, 110, 116, 117, 12, 11, 18, 94
EPIANO, SYNTHBASS, SYNTHBRASS, SAW, POLYSYNTH = 4, 38, 62, 81, 90
KICK, SNARE, HAT, OPEN, CRASH, LOW, MID, HIGH, RIDE, TAMB, SHAKE = 36, 38, 42, 46, 49, 41, 45, 48, 51, 54, 70


def pitch(n):
    m = re.fullmatch(r"([A-G])([#b]?)(-?\d)", n)
    return NAMES[m[1]] + {"#": 1, "b": -1, "": 0}[m[2]] + 12 * (int(m[3]) + 1)


CHORDS = {"": (0, 4, 7), "m": (0, 3, 7), "5": (0, 7, 12), "dim": (0, 3, 6), "sus": (0, 5, 7), "7": (0, 4, 10), "maj7": (0, 4, 11), "m7": (0, 3, 10), "add": (0, 2, 7)}


def chord(name, octave):
    m = re.fullmatch(r"([A-G][#b]?)(.*)", name)
    root = pitch(m[1] + str(octave))
    return [root + k for k in CHORDS[m[2]]]


class Piece:
    def __init__(self, bpm, beats, seed=1):
        self.bpm, self.beats, self.notes, self.channels = bpm, beats, [], {}
        self.r = np.random.default_rng(seed)

    def voice(self, program, volume=100, pan=64, reverb=60):
        """Ein Instrument auf eigenem Kanal; Kanal 9 ist das Schlagzeug."""
        c = [k for k in range(16) if k != 9][len([k for k in self.channels if k != 9])]
        self.channels[c] = (program, volume, pan, reverb)
        return c

    def kit(self, volume=100, reverb=50):
        self.channels[9] = (0, volume, 64, reverb)
        return 9

    def add(self, c, at, length, note, vel, loose=.012):
        at += self.r.normal(0, loose)
        self.notes.append((max(at, 0), max(length, .05), c, int(note), int(np.clip(vel + self.r.normal(0, 4), 8, 127))))

    def line(self, c, at, text, vel=90, hold=.96):
        """„D4:2 A4 -:1 D4+F4:2^“ : Note, Schläge (sonst wie davor), - Pause, ^ betont, _ leise."""
        length = 1.0
        for w in text.replace("|", " ").split():
            mark = 14 if w.endswith("^") else -16 if w.endswith("_") else 0
            w = w.rstrip("^_")
            if ":" in w:
                w, q = w.split(":")
                length = float(q)
            if w != "-":
                for n in w.split("+"):
                    self.add(c, at, length * hold, pitch(n), vel + mark)
            at += length
        return at

    def pad(self, c, at, names, length, octave, vel=70, hold=1.02):
        for n in names.split():
            for k in chord(n, octave):
                self.add(c, at, length * hold, k, vel, .02)
            at += length

    def run(self, c, at, names, length, octave, shape, step, vel=70, hold=.9, accent=4):
        """Gebrochene Akkorde: shape nennt Akkordtöne, 3 ist der Grundton eine Oktave höher."""
        for n in names.split():
            q = chord(n, octave)
            q = q + [k + 12 for k in q] + [q[0] + 24]
            for k in range(int(round(length / step))):
                s = shape[k % len(shape)]
                if s is not None:
                    self.add(c, at + k * step, step * hold, q[s], vel + (12 if k % accent == 0 else 0))
            at += length

    def beat(self, c, at, bars, length, rows, vel=90):
        """rows: Ton -> Muster je Takt, x laut, o leise."""
        for b in range(bars):
            for note, text in rows.items():
                text = text.replace(" ", "")
                for k, ch in enumerate(text):
                    if ch in "xo":
                        self.add(c, at + b * length + k * length / len(text), .4, note, vel if ch == "x" else vel - 32, .006)

    def midi(self):
        events = []
        for c, (program, volume, pan, reverb) in self.channels.items():
            events += [(0, 0, bytes([0xC0 | c, program])), (0, 0, bytes([0xB0 | c, 7, volume])), (0, 0, bytes([0xB0 | c, 10, pan])), (0, 0, bytes([0xB0 | c, 91, reverb]))]
        for turn in (0, 1):
            for at, length, c, note, vel in self.notes:
                a = int((at + turn * self.beats) * 480)
                events += [(a, 2, bytes([0x90 | c, note, vel])), (a + max(int(length * 480), 1), 1, bytes([0x80 | c, note, 0]))]
        events.sort(key=lambda e: (e[0], e[1]))
        out, now = bytearray(b"\0\xff\x51\x03" + int(6e7 / self.bpm).to_bytes(3, "big")), 0

        def size(v):
            q = [v & 127]
            while v := v >> 7:
                q.append(v & 127 | 128)
            return bytes(reversed(q))
        for at, _, e in events:
            out += size(at - now) + e
            now = at
        out += size(480 * 4) + b"\xff\x2f\0"
        return b"MThd" + struct.pack(">IHHH", 6, 0, 1, 480) + b"MTrk" + struct.pack(">I", len(out)) + bytes(out)


# ------------------------------------------------------------------ Stücke

def titel():
    p = Piece(66, 32, 1)
    s, h, k, c, t = p.voice(SLOW, 92, 50), p.voice(HORN, 104, 78, 80), p.voice(PIANO, 84, 58, 80), p.voice(CONTRA, 100, 64), p.voice(TAIKO, 92, 64, 80)
    w = p.voice(HALO, 48, 70, 90)
    names = "Dm Bb Gm A Dm F Gm A"
    p.pad(s, 0, names, 4, 3, 66)
    p.pad(w, 0, "D5 Bb5 G5 A5 D5 F5 G5 A5", 4, 4, 48)
    p.run(k, 0, names, 4, 4, (0, 1, 2, 3, 4, 3, 2, 1), .5, 54, 1.6, 8)
    p.line(c, 0, "D2:4 Bb1 G1 A1 D2 F1 G1 A1", 84)
    p.line(h, 0, "D4:2 A4 | Bb4:3 A4:1 | G4:2 D4 | E4:4 | D4:2 A4 | C5:3 A4:1 | Bb4:2 G4 | A4:3 -:1", 84)
    for b in (0, 8, 16, 24):
        p.line(t, b, "D2:1.5^ D2:.5_ -:6", 92)
    return p


def nacht():
    p = Piece(58, 40, 2)
    d, u, k, t, v, z = p.voice(CONTRA, 106, 60, 80), p.voice(TREMOLO, 56, 84, 90), p.voice(PIANO, 88, 64, 100), p.voice(TAIKO, 92, 64, 90), p.voice(VIBES, 66, 40, 110), p.voice(SWEEP, 40, 70, 90)
    p.line(d, 0, "D1+D2:8 D1+Eb2:8 D1+D2:8 C1+C2:8 D1+D2:8", 76)
    p.line(u, 4, "A4+Bb4:8_ -:4 D5+Eb5:6_ -:6 G#4+A4:8_", 60)
    p.pad(z, 0, "D5 D5 Eb5 D5 D5", 8, 3, 50)
    for b in range(0, 40, 2):                            # Herzschlag
        p.line(t, b, "D2:.5 D2:1.5_", 58 + (b % 8 == 0) * 14)
    p.line(k, 2, "D2+D1:6 -:8 Ab1+Ab2:6 -:6 F2+E2:8", 60)
    p.line(v, 6, "A4:.5 Bb4 E5:5 -:6 Ab4:.5 G4 D5:5 -:7 F5:.5 E5 Bb4:5", 50, 2)
    return p


def flug():
    p = Piece(126, 64, 3)
    b, g, o, l, d = p.voice(BASS, 112, 60, 20), p.voice(OVERDRIVE, 74, 34, 40), p.voice(ROCKORGAN, 66, 92, 50), p.voice(OVERDRIVE, 82, 78, 80), p.kit(104, 40)
    low = "E2:.75 E2:.25 G2:.5 E2 A2 G2 E2 D2 | E2:.75 E2:.25 G2:.5 E2 B2 A2 G2 D2 "
    p.line(b, 0, low * 4 + "A2:.75 A2:.25 C3:.5 A2 D3 C3 A2 G2 " * 2 + low + "C2:.5 C2 C2 C2 D2 D2 D2 D2 " + "E2:.5 E2 G2 E2 A2 G2 E2 D2 " + "C2:.5 C2 C2 C2 D2 D2 D2 D2 | B1 B1 B1 B1 B1 D2 D#2 -", 98, .8)
    riff = "E3+B3:.75 E3+B3:.25_ G3+D4:.5 -:.5 A3+E4:.5 G3+D4 -:1 | "
    p.line(g, 0, riff * 8 + "A3+E4:.75 A3+E4:.25_ C4+G4:.5 -:.5 D4+A4:.5 C4+G4 -:1 " * 2 + riff * 2 + "C3+G3:2 D3+A3 " + riff + "C3+G3:2 D3+A3 B2+F#3:3.5 -:.5", 84, .85)
    p.pad(o, 16, "Em Em Em Em Am Am Em Em", 4, 4, 62)
    p.line(o, 48, "E4+G4+C5:2 F#4+A4+D5 G4+B4+E5:4 E4+G4+C5:2 F#4+A4+D5 F#4+B4+D#5:4", 70)
    p.line(l, 32, "E5:1.5 D5:.5 E5:1 G5 | A5:1.5 G5:.5 E5:2 | D5:.5 E5 D5 B4 A4:2 | B4:4 | G5:1.5 E5:.5 D5:1 E5 | B4:3 D5:1 | E5:1 G5 F#5 D5 | D#5:4", 82)
    p.beat(d, 0, 16, 4, {KICK: "x.....x.x.x.....", SNARE: "....x.......x..o", HAT: "x.x.x.x.x.x.x.x."}, 92)
    p.beat(d, 60, 1, 4, {MID: "........xxoo....", LOW: "............xxxx"}, 96)
    for q in (0, 16, 32, 48):
        p.add(d, q, 1, CRASH, 96)
    return p


def bucht():
    p = Piece(80, 48, 4)
    m, w, f, c, z, v = p.voice(MARIMBA, 74, 44, 70), p.voice(WARM, 70, 64, 80), p.voice(FLUTE, 74, 80, 100), p.voice(CELLO, 84, 56, 70), p.voice(PIZZ, 66, 88, 60), p.voice(VIBES, 52, 30, 110)
    names = "Dm Dm C Dm Dm F G Dm Bb C Dm Dm"
    p.pad(w, 0, names, 4, 3, 58)
    p.run(m, 0, names, 4, 4, (0, None, 2, 3, None, 2, 4, None), .5, 52, .8, 8)
    p.line(c, 0, "D2:8 C2:4 D2 D2 F2 G2 D2 Bb1 C2 D2:8", 66)
    p.line(f, 8, "-:1 G4:1 A4 C5 | A4:3 -:1 | -:4 | C5:1.5 D5:.5 C5:1 A4 | B4:2 G4 | A4:3 -:1 | D5:2 F5:1 D5 | E5:1.5 D5:.5 C5:2 | D5:4", 62)
    p.line(z, 2, "-:.5 A3:.5 -:7 D4:.5 A3 -:7 C4:.5 G3 -:7 A3:.5 -:7.5 F4:.5 D4 -:7", 62)
    p.line(v, 44, "D5:.5 A5 E5 D5:2", 46, 2)
    return p


def tal():
    p = Piece(64, 40, 5)
    o, w, c, q, h = p.voice(OCARINA, 78, 76, 110), p.voice(WARM, 72, 64, 90), p.voice(CONTRA, 98, 60, 70), p.voice(OOH, 60, 48, 100), p.voice(HARP, 58, 36, 90)
    p.pad(w, 0, "E5 E5 F5 E5 D5 E5 E5 F5 D5 E5", 4, 3, 58)
    p.line(c, 0, "E2:8 F1:4 E2 D2 E2:8 F1:4 D2 E2", 74)
    p.line(o, 2, "B4:1 C5:.5 B4 A4:1 | B4:3 -:4 | E5:1 F5:.5 E5 D5:1 B4 | C5:.5 B4 A4:3 -:4 | B4:1 C5:.5 D5 E5:2 | F5:1.5 E5:.5 D5:1 C5 | B4:4", 62)
    p.line(q, 8, "C4+F4:4_ B3+E4:4_ A3+D4 B3+E4:8_ C4+F4:4_ A3+D4_ B3+E4", 58)
    p.run(h, 0, "Em7 Em7 F Em7 Dm Em7 Em7 F Dm Em7", 4, 4, (0, 2, 3, None, None, None, None, None), .5, 48, 2.5, 8)
    return p


def priester():
    p = Piece(116, 64, 6)
    t, y, q, b, s, l, d = p.voice(TAIKO, 118, 56, 70), p.voice(TOM, 100, 84, 60), p.voice(CHOIR, 92, 64, 90), p.voice(BRASS, 88, 74, 70), p.voice(STRINGS, 84, 44, 60), p.voice(CONTRA, 106, 60, 50), p.kit(84, 70)
    for b_ in range(16):
        p.line(t, b_ * 4, "E2:.75^ E2:.25_ E2:.5 E2^ -:.5 E2:.5 E2^ E2:.25_ E2_", 98, .9)
        p.line(y, b_ * 4, "-:.5 B2:.25 B2 -:.5 E3:.5 -:.5 B2:.25 B2 E3:.5 E3:.5", 78, .9)
    p.line(s, 0, "E3:.5 E3 F3 E3 G3 E3 F3 E3 | " * 7 + "E3 E3 F3 G3 A3 G3 F3 D3 " + "A3:.5 A3 Bb3 A3 C4 A3 Bb3 A3 " * 2 + "E3 E3 F3 E3 G3 E3 F3 E3 " * 2 + "F3 F3 G3 F3 A3 F3 G3 F3 " * 2 + "E3 E3 F3 E3 G#3 E3 F3 E3 | E3 F3 G#3 A3 B3 C4 D4 D#4", 82, .55)
    p.line(l, 0, "E1+E2:4 " * 8 + "A1+A2 A1+A2 E1+E2 E1+E2 F1+F2 F1+F2 E1+E2 E1+E2", 90)
    p.line(q, 16, "E3+B3:3 F3+C4:1 | E3+B3:4 | G3+D4:3 F3+C4:1 | E3+B3:4 | A3+E4:4 | Bb3+F4:2 A3+E4 | E3+B3:3 F3+C4:1 | E3+B3:4 | F3+C4:4 | A3+F4:2 G3+D4 | E3+G#3+E4:8", 92)
    p.line(b, 0, "-:16 -:12 E3+B3+E4:.5^ -:1 F3+C4+F4:.5^ -:2 | -:12 E3+B3+E4:.5 -:1.5 G3+D4+G4:1 F3+C4+F4 | F3+C4+F4:3 -:1 A3+F4+A4:2 G3+D4+G4 | E3+B3+E4:3^ -:5", 92)
    p.beat(d, 0, 16, 4, {SHAKE: "o.x.o.x.o.x.o.xx"}, 70)
    for k in (16, 32, 48):
        p.add(d, k, 1, CRASH, 88)
    return p


def schnee():
    p = Piece(62, 40, 7)
    h, c, s, o, b, w = p.voice(HARP, 82, 40, 90), p.voice(CELESTA, 58, 88, 100), p.voice(SLOW, 88, 60, 80), p.voice(OBOE, 80, 72, 90), p.voice(CONTRA, 88, 60, 60), p.voice(OOH, 56, 64, 110)
    names = "Am F C G Am F Dm E Am Am"
    p.pad(s, 0, names, 4, 3, 60)
    p.run(h, 0, names, 4, 3, (0, 2, 3, 4, 5, 4, 3, 2), .5, 56, 2, 8)
    p.line(b, 0, "A1:4 F1 C2 G1 A1 F1 D2 E1 A1:8", 74)
    p.line(o, 0, "-:4 | -:2 A4:1 C5 | E5:3 D5:1 | B4:4 | C5:1.5 B4:.5 A4:1 E4 | F4:2 A4 | D5:2 C5:1 A4 | B4:4 | A4:4 | -:4", 70)
    p.line(c, 6, "E6:.5 C6 A5:1 -:6 | G5:.5 D6 B5:1 -:6 | C6:.5 A5 F5:1 -:6 | G#5:.5 B5 E6:1 -:4 | A5:.5 E6 C6 A5:1.5", 50, 2)
    p.pad(w, 16, "Am F Dm E Am Am", 4, 4, 50)
    return p


def schlacht():
    p = Piece(138, 80, 8)
    s, v, h, b, l, t, k, d = p.voice(STRINGS, 98, 40, 50), p.voice(STRINGS, 76, 88, 60), p.voice(HORN, 112, 76, 80), p.voice(TROMBONE, 90, 52, 60), p.voice(CONTRA, 108, 64, 40), p.voice(TAIKO, 116, 60, 70), p.voice(TIMPANI, 104, 66, 70), p.kit(84, 60)
    names = "Dm Dm Bb C Dm Dm Gm A Dm Bb F C Gm Dm Bb A Dm C Bb A"
    p.run(s, 0, names, 4, 3, (0, 0, 2, 0, 3, 0, 2, 0), .5, 82, .5, 4)
    p.run(v, 32, "Dm Bb F C Gm Dm Bb A Dm C Bb A", 4, 4, (0, 1, 2, 1, 3, 2, 1, 2), .5, 70, .55, 4)
    roots = [{"Dm": "D2", "Bb": "Bb1", "C": "C2", "Gm": "G1", "A": "A1", "F": "F1"}[n] for n in names.split()]
    p.line(l, 0, " ".join(f"{n}:1.5 {n}:.5 {n}:1 {n}" for n in roots), 92, .7)
    p.line(h, 8, "-:4 -:2 A3:1 C4 | D4:3 A3:1 | F4:2 E4:1 D4 | G4:3 F4:1 | E4:4 | D4:2 A4 | Bb4:3 A4:1 | A4:2 F4 | G4:3 E4:1 | D4:1.5 E4:.5 F4:1 G4 | A4:4 | D5:2 C5:1 Bb4 | A4:4 | D5:3 A4:1 | G4:2 E4 | F4:1.5 E4:.5 D4:2 | C#4:4", 98)
    p.pad(b, 32, "D5 Bb5 F5 C5 G5 D5 Bb5 A5 D5 C5 Bb5 A5", 4, 2, 78, .9)
    for q in range(20):
        p.line(t, q * 4, "D2:.75^ D2:.25_ D2:.5_ D2 D2^ D2:.25_ D2_ D2:.5 D2_" if q % 4 != 3 else "D2:.5^ D2 D2^ D2 D2:.25 D2 D2 D2 D2^ D2 D2^ D2", 96, .9)
        if q % 2 == 0:
            p.line(k, q * 4, ("D2:1^" if roots[q] in ("D2", "Bb1", "F1") else "A1:1^") + " -:2.5 A1:.25 A1", 96)
    p.beat(d, 32, 12, 4, {SNARE: "x.ooo.x.x.oox.oo"}, 74)
    for q in (0, 16, 32, 48, 64):
        p.add(d, q, 1, CRASH, 92)
    return p


def zweikampf():
    p = Piece(104, 48, 9)
    c, s, h, t, u, l, d = p.voice(CELLO, 108, 50, 60), p.voice(STRINGS, 84, 80, 60), p.voice(TRUMPET, 84, 72, 90), p.voice(TAIKO, 116, 60, 80), p.voice(TREMOLO, 74, 90, 70), p.voice(CONTRA, 104, 64, 50), p.kit(76, 70)
    p.line(c, 0, "D3:.5 D3 Eb3 D3 F3 D3 Eb3 C#3 | " * 4 + "G3 G3 Ab3 G3 Bb3 G3 Ab3 F#3 | " * 2 + "D3 D3 Eb3 D3 F3 D3 Eb3 C#3 | " * 2 + "Bb2 Bb2 C3 D3 Eb3 D3 C3 Bb2 | A2 A2 Bb2 C#3 D3 C#3 Bb2 A2 | " + "D3 D3 Eb3 D3 F3 D3 Eb3 C#3 | D3 -:1.5 C#3:.5 C#3 E3 G3", 92, .6)
    p.line(l, 0, "D1+D2:4 D1+D2 D1+D2 D1+D2 G1+G2 G1+G2 D1+D2 D1+D2 Eb1+Eb2 A1+A2 D1+D2 A1+A2", 88)
    p.line(u, 8, "D4+F4:4_ C#4+E4:4 D4+G4:4 Eb4+G4:4 F4+A4:4 E4+G4:4 G4+Bb4:4 G4+C#5:4^ F4+D5:4 E4+C#5:4^", 78)
    p.line(h, 16, "G4:1.5 A4:.5 Bb4:2 | D5:3 C5:1 | A4:4 | F4:1.5 G4:.5 A4:2 | Bb4:2 G4 | C#5:3 E5:1 | D5:4 | -:4", 86)
    p.line(s, 32, "Bb4+Eb5:.5 -:1.5 Bb4+Eb5:.5 -:1.5 A4+C#5:.5 -:1.5 A4+C#5:.5 -:1.5 A4+D5:.5 -:1.5 A4+D5:.5 -:1.5 A4+C#5:.5 A4+C#5 A4+C#5 A4+C#5 A4+E5 A4+E5 A4+E5 A4+E5", 92, .6)
    for q in range(12):
        p.line(t, q * 4, "D2:1^ -:.5 D2:.5_ D2:1^ -:.5 D2:.25_ D2_" if q % 2 == 0 else "D2:1^ D2:.5_ D2_ D2:.5^ D2 D2^ D2", 98)
    for q in (0, 16, 32):
        p.add(d, q, 1, CRASH, 84)
    return p


def stadt():
    p = Piece(104, 96, 10)                               # Dreiertakt, 32 Takte
    l, r, f, s, h, b, d = p.voice(LUTE, 96, 44, 60), p.voice(RECORDER, 82, 78, 80), p.voice(FIDDLE, 70, 88, 80), p.voice(SLOW, 60, 60, 80), p.voice(HARP, 62, 34, 80), p.voice(CELLO, 80, 58, 60), p.kit(52, 60)
    a, m = "Dm C Dm Am Dm C A Dm", "F C Gm Dm F C A Dm"
    names = " ".join((a, a, m, m))
    p.run(l, 0, names, 3, 3, (0, 2, 3, 4, 3, 2), .5, 62, 1.8, 6)
    roots = {"Dm": "D2", "C": "C2", "Am": "A1", "A": "A1", "F": "F2", "Gm": "G2"}
    p.line(b, 24, " ".join(f"{roots[n]}:2 {roots[n]}:1_" for n in names.split()[8:]), 66, .9)
    p.line(r, 0, "A4:1.5 B4:.5 A4:1 | G4:2 E4:1 | F4:1 G4 A4 | E4:3 | D4:1 E4 F4 | G4:1.5 F4:.5 E4:1 | A3:1 E4 C#4 | D4:3 |"
                 "A4:1.5 B4:.5 C5:1 | B4:1 G4 E4 | F4:.5 G4 A4:1 D5 | C5:2 A4:1 | D5:1 C5 A4 | G4:1.5 F4:.5 E4:1 | A3:.5 B3 E4:1 C#4 | D4:3", 74)
    p.line(f, 48, "A4:2 C5:1 | G4:1.5 A4:.5 G4:1 | Bb4:2 D5:1 | A4:3 | C5:1 A4 F4 | G4:2 E4:1 | A4:1 G4 E4 | F4:3 |"
                  "A4+F5:2 E5:1 | E5:1.5 D5:.5 C5:1 | D5:1 Bb4 G4 | A4:3 | F5:1 E5 C5 | D5:1 C5 G4 | A4:.5 G4 E4:1 C#4 | D4:3", 70)
    p.line(r, 72, "F5:2 E5:1 | C5:3 | D5:1 Bb4 G4 | F4:3 | A4:1 C5 A4 | G4:2 E4:1 | A3:1 E4 C#4 | D4:3", 60)
    p.pad(s, 48, m + " " + m, 3, 3, 56)
    p.run(h, 48, m + " " + m, 3, 4, (0, None, 2, None, 3, None), .5, 48, 2, 6)
    p.beat(d, 24, 24, 3, {TAMB: "x.o.oo", LOW: "x....."}, 60)
    return p


def sturm():
    p = Piece(148, 96, 11)
    s, q, b, h, l, t, g, k, d = p.voice(STRINGS, 98, 38, 50), p.voice(CHOIR, 102, 64, 90), p.voice(BRASS, 92, 78, 60), p.voice(HORN, 104, 50, 80), p.voice(CONTRA, 108, 64, 40), p.voice(TAIKO, 120, 58, 70), p.voice(BELLS, 78, 88, 100), p.voice(TIMPANI, 100, 66, 70), p.kit(84, 60)
    names = "Cm Cm Ab Ab Fm Fm G G Cm Bb Ab G Fm Cm D G Cm Ab Eb Bb Fm Cm G G"
    p.run(s, 0, names, 4, 3, (0, 2, 3, 2, 4, 3, 2, 3), .5, 84, .5, 4)
    roots = [{"Cm": "C2", "Ab": "Ab1", "Fm": "F1", "G": "G1", "Bb": "Bb1", "D": "D2", "Eb": "Eb2"}[n] for n in names.split()]
    p.line(l, 0, " ".join(f"{n}:.5 {n} -:.5 {n}:.5 {n} -:.5 {n}:.5 {n}" for n in roots), 92, .7)
    p.line(q, 32, "C4+G4:3 D4+G4:1 | D4+F4:4 | C4+Eb4:3 D4+F4:1 | B3+D4:4 | C4+F4:2 Ab3+C4 | G3+Eb4:4 | A3+D4+F#4:4 | B3+D4+G4:4 |"
                  "G4+C5+Eb5:4^ | Ab4+C5+Eb5:3 F4+D5:1 | G4+Bb4+Eb5:4^ | F4+Bb4+D5:4 | F4+Ab4+C5:3 G4+B4:1 | G4+C5+Eb5:4^ | G4+C5+D5:4 | G4+B4+D5:4^", 98)
    p.line(h, 8, "-:4 -:2 Eb4:1 D4 | C4:3 F4:1 | Ab4:2 G4:1 F4 | G4:4 | B3:4 |" "G4:3 Eb4:1 | F4:2 D4 | Eb4:3 C4:1 | D4:4 | -:16 |" "C5:2 G4 | Ab4:3 C5:1 | Bb4:2 G4 | F4:3 Bb4:1 | Ab4:1.5 G4:.5 F4:2 | Eb4:2 G4 | D4:4 | B3:4", 96)
    p.line(b, 64, "C4+Eb4+G4:.5^ -:1 C4+Eb4+G4:.5 -:2 | C4+Eb4+Ab4:.5^ -:1 C4+Eb4+Ab4:.5 -:2 | Bb3+Eb4+G4:.5^ -:1 Bb3+Eb4+G4:.5 -:2 | Bb3+D4+F4:.5^ -:1 Bb3+D4+F4:.5 -:2 |"
                  "Ab3+C4+F4:.5^ -:1 Ab3+C4+F4:.5 -:2 | G3+C4+Eb4:.5^ -:1 G3+C4+Eb4:.5 -:2 | G3+C4+D4:2^ G3+C4+D4 | G3+B3+D4:3^ -:1", 94)
    for n in range(24):
        p.line(t, n * 4, "C2:.5^ C2:.25_ C2_ C2:.5 C2^ C2:.25_ C2_ C2:.5^ C2 C2" if n % 4 != 3 else "C2:.25^ C2 C2 C2 C2^ C2 C2 C2 C2:.5^ C2^ C2^ C2^", 98, .9)
        if n % 2 == 0:
            p.line(k, n * 4, ("C2" if roots[n] in ("C2", "Ab1", "F1", "Eb2") else "G1") + ":1^ -:3", 100)
    for n in (0, 16, 32, 48, 64, 80):                    # die Sturmglocke
        p.line(g, n, "C4:2^ -:2 C4:2", 84, 3)
        p.add(d, n, 1, CRASH, 94)
    p.beat(d, 32, 16, 4, {SNARE: "x..ox..ox.oox.oo"}, 72)
    return p


def mabon():
    p = Piece(110, 64, 12)
    o, q, u, l, t, g, b, s = p.voice(ORGAN, 88, 56, 90), p.voice(CHOIR, 96, 72, 100), p.voice(TREMOLO, 78, 90, 70), p.voice(CONTRA, 108, 62, 50), p.voice(TAIKO, 118, 60, 80), p.voice(BELLS, 60, 88, 110), p.voice(TROMBONE, 94, 46, 60), p.voice(STRINGS, 88, 36, 50)
    d = p.kit(76, 70)
    # das Hauptmotiv, die Quinte zum Tritonus verbogen
    p.line(o, 0, "D3+D4:2 G#3+G#4 | A3+A4:3 G#3+G#4:1 | F3+F4:2 E3+E4 | Eb3+Eb4:4 |" * 2 + "Bb3+D4+G4:4 | A3+C#4+G4 | Ab3+C4+F#4 | G3+B3+F4 | D3+D4:2 G#3+G#4 | A3+A4:3 Bb3+Bb4:1 | C#4+G4+Bb4:4^ | C#4+E4+A4:4^", 84)
    p.line(s, 0, "D3:.25 D3 D3 D3 D3:.5 G#3 D3:.25 D3 D3 D3 A3:.5 G#3 | " * 4 + "D3:.25 D3 D3 D3 Eb3:.5 D3 D3:.25 D3 D3 D3 G#3:.5 F3 | " * 4 + "G3:.25 G3 G3 G3 Bb3:.5 G3 G3:.25 G3 G3 G3 C#4:.5 Bb3 | " * 2 + "Ab3:.25 Ab3 Ab3 Ab3 C4:.5 Ab3 G3:.25 G3 G3 G3 B3:.5 G3 | " * 2 + "D3:.25 D3 D3 D3 D3:.5 G#3 D3:.25 D3 D3 D3 A3:.5 G#3 | " * 2 + "A3:.5 Bb3 C#4 E4 G4 E4 C#4 Bb3 | A3 A3 A3 A3 C#4 C#4 E4 G4", 80, .6)
    p.line(l, 0, "D1+D2:4 D1+D2 D1+D2 Eb1+Eb2 D1+D2 D1+D2 D1+D2 Eb1+Eb2 G1+G2 A1+A2 Ab1+Ab2 G1+G2 D1+D2 D1+D2 A1+A2 A1+A2", 92)
    p.line(q, 16, "D4+A4:4 | D4+G#4 | F4+A4 | Eb4+G4 | D4+G4+Bb4 | C#4+G4+A4 | C4+F#4+Ab4 | B3+F4+G4 | D4+A4+D5:2 D4+G#4+D5 | D4+A4+D5:4 | C#4+G4+Bb4 | C#4+G4+A4", 92)
    p.line(u, 32, "Bb4+D5:4 A4+C#5 Ab4+C5 G4+B4 D5+G#5 D5+A5 Bb4+E5 A4+C#5", 74)
    p.line(b, 16, "D3:.5^ -:3.5 G#2:.5^ -:3.5 F2:.5^ -:3.5 Eb2:2^ -:2 | G2+D3:4 A2+E3 Ab2+Eb3 G2+D3 D2+D3:2^ G#2+G#3 A2+A3:3 -:1 A2+E3:4^ A2+E3:3^ -:1", 90)
    for n in range(16):
        p.line(t, n * 4, "D2:.5^ D2_ D2:.25_ D2_ D2:.5^ -:.5 D2:.5 D2^ D2:.25 D2", 98, .9)
    for n in (0, 16, 32, 48):
        p.line(g, n, "D4:3 G#3:3", 74, 2)
        p.add(d, n, 1, CRASH, 90)
    return p


def merlin():
    p = Piece(64, 32, 13)
    c, h, s, q, o, b, w = p.voice(CELESTA, 72, 84, 110), p.voice(HARP, 86, 40, 90), p.voice(SLOW, 92, 60, 80), p.voice(OOH, 72, 64, 110), p.voice(HORN, 92, 76, 90), p.voice(CONTRA, 90, 62, 60), p.voice(HALO, 44, 50, 100)
    names = "D Bm G A D F#m G A"
    p.pad(s, 0, names, 4, 3, 64)
    p.pad(q, 0, names, 4, 4, 54)
    p.pad(w, 0, "D5 D5 G5 A5 D5 F#5 G5 A5", 4, 4, 46)
    p.run(h, 0, names, 4, 3, (0, 1, 2, 3, 4, 5, 4, 3), .5, 58, 2, 8)
    p.line(b, 0, "D2:4 B1 G1 A1 D2 F#1 G1 A1", 76)
    p.line(o, 0, "D4:2 A4 | B4:3 A4:1 | G4:2 D4 | E4:4 | D4:2 A4 | C#5:3 A4:1 | B4:2 D5 | C#5:3 -:1", 74)
    p.line(c, 2, "F#5:.5 A5 D6:1 -:2 | D6:.5 B5 F#5:1 -:2 | B5:.5 D6 G6:1 -:2 | E6:.5 C#6 A5:1 -:2 | F#6:.5 D6 A5:1 -:2 | C#6:.5 A5 F#5:1 -:2 | D6:.5 G6 B5:1 -:2 | A5:.5 C#6 E6 A6", 56, 2)
    return p


def nebel():
    p = Piece(58, 40, 14)
    f, s, c, l, w, d = p.voice(FLUTE, 84, 78, 110), p.voice(SLOW, 88, 56, 80), p.voice(CELLO, 88, 44, 70), p.voice(CONTRA, 84, 62, 60), p.voice(OOH, 50, 70, 110), p.kit(56, 110)
    names = "Dm C Dm Am Bb F Gm A Dm Dm"
    p.pad(s, 0, names, 4, 3, 58)
    p.pad(w, 16, "Bb F Gm A Dm Dm", 4, 4, 44)
    p.line(l, 0, "D2:4 C2 D2 A1 Bb1 F1 G1 A1 D2:8", 72)
    p.line(f, 0, "-:2 D5:1.5 A5:.5 | G5:3 E5:1 | F5:1.5 E5:.5 D5:2 | C5:1 A4:3 | -:2 D5:1 F5 | A5:2.5 G5:.5 F5:1 | G5:1.5 F5:.5 D5:2 | E5:4 | D5:4 | -:4", 66)
    p.line(c, 16, "D3:2 F3 | C3:3 A2:1 | Bb2:2 D3 | C#3:4 | D3:3 A2:1 | D3:4", 66)
    for n in range(10):                                    # Trommeln, weit weg
        p.beat(d, n * 4, 1, 4, {SNARE: "x.oox.oox.ooxooo" if n % 2 else "x.oox.oox.x....."}, 40)
        p.add(d, n * 4, 1, LOW, 44)
    return p


def linie():
    p = Piece(126, 80, 15)
    s, c, h, b, l, t, k, d = p.voice(STRINGS, 98, 40, 50), p.voice(CELLO, 100, 54, 60), p.voice(HORN, 110, 76, 80), p.voice(TROMBONE, 88, 50, 60), p.voice(CONTRA, 106, 64, 40), p.voice(TAIKO, 108, 60, 70), p.voice(TIMPANI, 98, 66, 70), p.kit(96, 60)
    names = "Gm Gm F Gm Eb Bb Cm D Gm Bb F Cm Gm Eb D D Gm F Eb D"
    p.run(s, 0, names, 4, 3, (0, None, 0, 0, 2, 0, 3, 2), .5, 80, .5, 4)
    roots = [{"Gm": "G1", "F": "F1", "Eb": "Eb2", "Bb": "Bb1", "Cm": "C2", "D": "D2"}[n] for n in names.split()]
    p.line(l, 0, " ".join(f"{n}:1 {n} {n}:.5 {n} {n}:1" for n in roots), 90, .7)
    p.line(c, 0, "G2:4 | Bb2:3 A2:1 | C3:2 A2 | G2:4 | G3:3 F3:1 | D3:4 | Eb3:2 C3 | D3:4", 84)
    p.line(h, 32, "G4:3 D4:1 | F4:2 D4:1 F4 | A4:3 G4:1 | Eb4:2 G4 | Bb4:3 A4:1 | G4:2 Bb4 | A4:4^ | F#4:4 | D5:3 Bb4:1 | C5:2 A4 | Bb4:1.5 A4:.5 G4:2 | F#4:4", 96)
    p.pad(b, 32, "G5 Bb5 F5 C5 G5 Eb5 D5 D5 G5 F5 Eb5 D5", 4, 2, 74, .9)
    for n in range(20):                                    # die Marschtrommel führt
        p.beat(d, n * 4, 1, 4, {SNARE: "x.ooxoo.x.oox.x." if n % 4 != 3 else "xoooxoooxoxoxxxx"}, 88)
        p.line(t, n * 4, "D2:1^ -:.5 D2:.5_ D2:1^ D2:.5_ D2", 92)
        if n % 4 == 0:
            p.line(k, n * 4, ("G1" if roots[n] in ("G1", "Eb2") else "D2") + ":1^ -:3", 96)
            p.add(d, n * 4, 1, CRASH, 74)
    return p


def marsch():
    p = Piece(116, 96, 16)
    f, g, h, b, s, l, k, d = p.voice(72, 104, 80, 70), p.voice(FLUTE, 84, 92, 70), p.voice(HORN, 108, 46, 80), p.voice(BRASS, 84, 60, 60), p.voice(STRINGS, 92, 36, 50), p.voice(CONTRA, 104, 64, 40), p.voice(TIMPANI, 100, 66, 70), p.kit(100, 60)
    own = "D5:1 A5:.5 G5 F#5:1 D5 | E5:.5 F#5 G5 E5 A5:1 A4 | B4:.5 C#5 D5 E5 F#5:1 G5 | A5:.5 F#5 E5 C#5 D5:2 |"
    end = "D5:1 A5:.5 B5 A5:1 F#5 | G5:.5 F#5 E5 D5 E5:1 A4 | B4:.5 D5 G5 F#5 E5 D5 C#5 E5 | D5:1 D5 D5:2 |"
    doodle = "D5:.5 D5 E5 F#5 D5 F#5 E5 A4 | D5 D5 E5 F#5 D5:1 C#5 | D5:.5 D5 E5 F#5 G5 F#5 E5 D5 | C#5 A4 B4 C#5 D5:1 D5 | B4:.75 C#5:.25 B4:.5 A4 B4 C#5 D5:1 | A4:.75 B4:.25 A4:.5 G4 F#4:1 A4 | B4:.75 C#5:.25 B4:.5 A4 B4 C#5 D5 B4 | A4 D5 C#5 E5 D5:1 D5 |"
    up = lambda t: t.replace("5:", "6:").replace("5 ", "6 ").replace("4:", "5:").replace("4 ", "5 ")
    p.line(f, 0, own + end, 84, .8)
    p.line(f, 32, up(doodle), 82, .75)                     # Yankee Doodle, um 1755
    p.line(g, 32, doodle, 78, .75)
    names = "D A G A D A G D  D D G A G D G D  Bm F#m G D Em A D D"
    p.run(s, 0, names, 4, 3, (0, 2, 3, 2, 0, 2, 3, 2), .5, 72, .5, 4)
    roots = [{"D": "D2", "A": "A1", "G": "G1", "Bm": "B1", "F#m": "F#1", "Em": "E2"}[n] for n in names.split()]
    p.line(l, 0, " ".join(f"{n}:1 -:.5 {n}:.5 {n}:1 {n}" for n in roots), 90, .7)
    p.line(h, 16, "D4:2 A4 | A4:3 G4:1 | B4:2 G4 | F#4:4", 90)
    p.line(h, 64, "D4:2 F#4 | A4:3 C#5:1 | B4:2 D5 | A4:4 | G4:2 B4 | A4:1.5 G4:.5 E4:2 | D4:2 F#4:1 A4 | D5:3^ -:1", 98)
    p.pad(b, 64, "Bm F#m G D Em A D D", 4, 3, 76, .9)
    p.line(f, 64, "-:32", 60)
    for n in range(24):
        p.beat(d, n * 4, 1, 4, {SNARE: ("x.oox.oox.ooxooo" if n % 2 == 0 else "x.oox.oox.x.x...") if n % 8 != 7 else "xoxoxoxoxxxxxooo", KICK: "x.......x......."}, 92)
        p.line(k, n * 4, ("D2" if roots[n] in ("D2", "B1", "F#1") else "A1") + ":1^ -:1 A1:1 -:1", 88)
        if n % 8 == 0:
            p.add(d, n * 4, 1, CRASH, 88)
    return p


def ebbe():
    """Boot und Ufer: ein Choral, der nicht zur Ruhe kommt. Darunter ein Pochen."""
    p = Piece(60, 40, 17)
    h, s, c, l, w, t = p.voice(HORN, 96, 74, 110), p.voice(SLOW, 92, 52, 90), p.voice(CELLO, 88, 44, 80), p.voice(CONTRA, 96, 62, 60), p.voice(OOH, 54, 76, 110), p.voice(TIMPANI, 84, 64, 90)
    p.pad(s, 0, "Dm Bb F C Gm Dm Bb A Dm Dm", 4, 3, 58)
    p.pad(w, 16, "Gm Dm Bb A Dm Dm", 4, 4, 46)
    p.line(l, 0, "D2:4 Bb1 F1 C2 G1 D2 Bb1 A1 D2:8", 78)
    p.line(h, 0, "D4:3 F4:1 | F4:2 D4 | A4:3 G4:1 | E4:4 | G4:2 Bb4 | A4:3 F4:1 | D4:2 F4 | E4:4 | D4:6 -:2", 66)
    p.line(c, 16, "Bb2:2 D3 | F3:3 E3:1 | D3:2 Bb2 | C#3:4 | D3:3 A2:1 | D3:4", 64)
    for n in range(10):
        p.line(t, n * 4, "D2:.5_ D2:3.5_" if n % 2 == 0 else "D2:.5_ D2:1.5_ A1:2_", 52)
    return p


def strand():
    """Unter Feuer: gehetzte Streicher, Blech in kleinen Sekunden, keine Fanfare."""
    p = Piece(138, 96, 18)
    s, c, h, b, l, t, k, d = p.voice(STRINGS, 100, 42, 50), p.voice(CELLO, 104, 56, 50), p.voice(HORN, 108, 78, 80), p.voice(TROMBONE, 92, 50, 70), p.voice(CONTRA, 108, 64, 40), p.voice(TAIKO, 110, 60, 70), p.voice(TIMPANI, 104, 66, 70), p.kit(74, 60)
    names = "Dm Dm Eb Dm Dm Dm Bb A Dm F Eb A Gm Gm Eb A Dm Dm Eb Dm Bb Gm A A"
    p.run(s, 0, names, 4, 3, (0, 0, 1, 0, 2, 0, 1, 0), .5, 78, .5, 8)
    roots = [{"Dm": "D2", "Eb": "Eb2", "Bb": "Bb1", "A": "A1", "F": "F1", "Gm": "G1"}[n] for n in names.split()]
    p.line(l, 0, " ".join(f"{n}:1.5^ {n}:.5 {n}:1 {n}:.5 {n}" for n in roots), 90, .6)
    p.line(c, 0, "D3:1.5 D3:.5 Eb3:2 | D3:4 | Eb3:1.5 Eb3:.5 F3:2 | D3:4 | D3:1.5 F3:.5 A3:2 | G#3:4 | Bb3:2 G3 | A3:4", 86)
    p.line(h, 32, "D4:3^ C4:1 | A4:4 | G4:3 F4:1 | E4:4 | D4:2 G4 | Bb4:3 A4:1 | G4:2 Eb4 | C#4:4", 92)
    p.line(h, 64, "A4:3^ G#4:1 | A4:4 | Bb4:3 G4:1 | F4:4 | D5:3 Bb4:1 | G4:4 | A4:2 C#5 | E5:4^", 98)
    p.pad(b, 32, "D5 A5 Eb5 A5 G5 G5 Eb5 A5 D5 D5 Eb5 D5 Bb5 G5 A5 A5", 4, 2, 78, .85)
    for n in range(24):
        p.line(t, n * 4, "D2:.75^ D2:.75 D2:.5 D2:1^ D2:.5_ D2:.5" if n % 4 != 3 else "D2:.5^ D2 D2 D2 D2:.5^ D2 D2 D2^", 90)
        p.beat(d, n * 4, 1, 4, {SNARE: "....o.o.....oxxx" if n % 4 == 3 else "............o.o.", LOW: "x..x..x.x..x..x."}, 78)
        if n % 4 == 0:
            p.line(k, n * 4, ("D2" if roots[n] in ("D2", "Bb1") else "A1") + ":1^ -:3", 96)
            p.add(d, n * 4, 1, CRASH, 70)
    return p


def omen():
    """Der letzte Morgen: das Hauptmotiv, ausgedünnt, darunter ein Ton, der nicht weggeht."""
    p = Piece(54, 40, 19)
    f, s, c, l, w, t, b = p.voice(PAN, 84, 76, 115), p.voice(SLOW, 86, 54, 90), p.voice(CELLO, 86, 44, 80), p.voice(CONTRA, 98, 62, 60), p.voice(CHOIR, 58, 72, 115), p.voice(TAIKO, 88, 60, 110), p.voice(BELLS, 50, 84, 110)
    p.pad(s, 0, "Dm Dm Bb Gm Dm Eb Bb A Dm Dm", 4, 3, 56)
    p.pad(w, 16, "Dm Eb Bb A Dm Dm", 4, 4, 48)
    p.line(l, 0, "D2:8 Bb1:4 G1 D2 Eb2 Bb1 A1 D2:8", 78)
    p.line(f, 0, "-:2 D5:1 A5 | Bb5:1.5 A5:.5 -:2 | F5:1 E5 D5:2 | -:4 | -:2 D5:1 A5 | Bb5:3 A5:1 | F5:1.5 E5:.5 D5:2 | C#5:4 | D5:4 | -:4", 66)
    p.line(c, 16, "A2:2 D3 | Eb3:3 D3:1 | D3:2 F3 | E3:4 | D3:4 | -:4", 62)
    for n in range(10):
        p.line(t, n * 4, "D2:.5_ D2:3.5_" if n % 2 else "D2:2_ D2:.5_ D2:1.5_", 54)
        if n % 3 == 0:
            p.line(b, n * 4 + 2.5, "D4:1.5", 44)
    return p


def fremde():
    """Die Kleinen: hastig, schief, fünf Schläge im Takt, Marimba und gestopftes Blech."""
    p = Piece(148, 80, 20)
    m, s, c, h, b, l, t, d = p.voice(MARIMBA, 104, 78, 50), p.voice(STRINGS, 88, 40, 50), p.voice(CELLO, 100, 54, 50), p.voice(HORN, 104, 76, 80), p.voice(TROMBONE, 92, 48, 70), p.voice(CONTRA, 108, 64, 40), p.voice(TAIKO, 110, 60, 70), p.kit(80, 60)
    names = "Dm Dm Eb Dm Dm Bb Eb A Gm Gm Eb Dm Bb Gm A A"
    p.run(m, 0, names, 5, 4, (0, 2, 1, 3, 2, 0, 1, 2, 4, 3), .5, 78, .5, 5)
    p.run(s, 20, names[len("Dm Dm Eb Dm "):], 5, 3, (0, 0, 2, 0, 1), .5, 66, .5, 5)
    roots = [{"Dm": "D2", "Eb": "Eb2", "Bb": "Bb1", "A": "A1", "Gm": "G1"}[n] for n in names.split()]
    p.line(l, 0, " ".join(f"{n}:1.5^ {n}:1.5 {n}:1 {n}" for n in roots), 90, .6)
    p.line(h, 20, "D4:3^ A4:2 | Bb4:3 A4:2 | G4:3 Eb4:2 | E4:5 | G4:3 D4:2 | Bb4:3 G4:2 | Bb4:2 A4 G4:1 | F4:5 | D5:3^ Bb4:2 | G4:3 Bb4:2 | A4:3 C#5:2 | E5:5^", 92)
    p.line(c, 0, "D3:3 Eb3:2 | D3:5 | Eb3:3 G3:2 | D3:5", 84)
    p.pad(b, 40, "G4 G4 Eb4 D4 Bb4 G4 A4 A4".replace("4", "5"), 5, 2, 76, .8)
    for n in range(16):
        p.line(t, n * 5, "D2:1.5^ D2:1.5 D2:1^ D2:.5 D2:.5" if n % 4 != 3 else "D2:.5^ D2 D2 D2^ D2 D2 D2^ D2 D2^ D2^", 90)
        p.beat(d, n * 5, 1, 5, {SHAKE: "xoxoxoxoxo", LOW: "x..x..x.x.", SNARE: "......x.oo" if n % 2 else "......x..."}, 74)
        if n % 4 == 0:
            p.add(d, n * 5, 1, CRASH, 72)
    return p


def schiff():
    """An Bord: ein Puls wie ein Herz, Glas und Hauch, kaum Melodie."""
    p = Piece(92, 64, 21)
    e, s, w, c, l, t, v = p.voice(CELESTA, 78, 82, 115), p.voice(TREMOLO, 84, 48, 80), p.voice(CHOIR, 66, 70, 115), p.voice(CELLO, 94, 56, 60), p.voice(CONTRA, 106, 64, 50), p.voice(TAIKO, 104, 62, 90), p.voice(SWEEP, 66, 50, 110)
    names = "Dm Dm Ebm Dm Bbm Dm Ebm A Dm Bb Ebm Dm Gm Bbm A A"
    p.run(e, 0, names, 4, 5, (0, None, 2, None, 1, None, None, 2), .5, 56, .9, 8)
    p.pad(s, 0, names, 4, 3, 58)
    p.pad(v, 0, "Dm Ebm Bbm A Dm Ebm Gm A", 8, 3, 50)
    p.pad(w, 32, names.split(" ", 8)[8], 4, 4, 54)
    roots = [{"Dm": "D2", "Ebm": "Eb2", "Bbm": "Bb1", "Bb": "Bb1", "A": "A1", "Gm": "G1"}[n] for n in names.split()]
    p.line(l, 0, " ".join(f"{n}:.5^ {n}:3.5" for n in roots), 86)
    p.line(c, 16, "D3:1.5 F3:.5 E3:2 | D3:4 | Eb3:2 Gb3 | E3:4 | A3:3 G#3:1 | A3:4 | Bb3:2 Gb3 | F3:4 | G3:2 Bb3 | Bb3:3 F3:1 | A3:4 | C#3:4", 76)
    for n in range(16):
        p.line(t, n * 4, "D2:.5^ D2:1.5_ D2:.5 D2:1.5_", 82)
    return p


def einschlag():
    """Ab der Bodenwelle, 50 Sekunden: Trommeln, Wand (Schlag 11), Steigflug (16), All (40), Spalt (54)."""
    p = Piece(74, 64, 22)
    w, a, h, b, s, c, l, t, k, d = p.voice(CHOIR, 116, 64, 90), p.voice(OOH, 84, 74, 115), p.voice(HORN, 116, 78, 80), p.voice(BRASS, 104, 52, 70), p.voice(STRINGS, 104, 40, 60), p.voice(CELLO, 100, 54, 60), p.voice(CONTRA, 112, 64, 50), p.voice(TAIKO, 120, 60, 80), p.voice(TIMPANI, 112, 66, 80), p.kit(100, 80)
    for n in range(12):                                      # es kommt näher
        p.line(t, n, "D2:.5 D2:.25_ D2" if n < 8 else "D2:.25^ D2 D2 D2", 52 + 5 * n)
        p.line(k, n, "D2:.5 A1" if n % 2 else "D2:1", 48 + 5 * n)
    p.pad(s, 0, "Dm Eb Dm", 4, 3, 74)
    p.line(l, 0, "D2:4 Eb2 D2", 84)
    names = "Dm Bb Gm A Dm Bb Eb A"
    p.pad(w, 12, names, 3.5, 4, 104)
    p.pad(b, 12, names, 3.5, 3, 96, .95)
    p.run(s, 12, names, 3.5, 4, (0, 1, 2, 1, 3, 2, 1), .25, 82, .7, 7)
    p.line(l, 12, "D2:3.5^ Bb1^ G1^ A1^ D2^ Bb1^ Eb2^ A1^", 104)
    p.line(h, 12, "D4:1 A4:2.5 | Bb4:1 A4:2.5 | G4:1 D5:2.5 | C#5:3.5 | D5:1 A5:2.5 | Bb5:1 A5:2.5 | G5:1 F5 Eb5:1.5 | E5:3.5", 110)
    for n in range(8):
        p.line(t, 12 + n * 3.5, "D2:.5^ D2 D2:.25 D2 D2:.5^ D2 D2:.5^ D2:.25 D2", 104)
        p.line(k, 12 + n * 3.5, "D2:1.75^ A1:1.75", 104)
        p.add(d, 12 + n * 3.5, 1.5, CRASH, 100 if n % 2 == 0 else 70)
    p.pad(a, 40, "Dm Bb Gm", 4, 4, 62)                         # der Planet brennt, lautlos
    p.pad(s, 40, "Dm Bb Gm", 4, 3, 50)
    p.line(c, 40, "D3:1 A3:3 | Bb3:1 A3:3 | F3:1.5 E3:.5 D3:2", 74)
    p.line(l, 40, "D2:4 Bb1 G1", 66)
    p.pad(w, 52, "Bb C", 4, 4, 84)
    p.pad(w, 60, "D", 4, 4, 100)
    p.pad(s, 52, "Bb C D", 4, 4, 84)
    p.line(h, 52, "D4:2 F4 | E4 G4 | F#4:1 A4 D5:2^", 96)
    p.line(l, 52, "Bb1:4 C2 D2^", 92)
    p.line(k, 58, "D2:.25_ D2_ D2_ D2_ D2 D2 D2 D2^ D2:4^", 92)
    return p


def regen():
    """Die Stadt im Regen: weite Flächen, ein Blech aus Strom, das Hauptmotiv wie von einem anderen Planeten."""
    p = Piece(58, 48, 23)
    w, b, e, g, l, s, t = p.voice(POLYSYNTH, 84, 50, 115), p.voice(SYNTHBRASS, 88, 74, 120), p.voice(EPIANO, 82, 84, 110), p.voice(VIBES, 60, 40, 120), p.voice(SYNTHBASS, 66, 64, 50), p.voice(SWEEP, 90, 60, 115), p.voice(TIMPANI, 66, 62, 115)
    names = "Dm7 Bbmaj7 F C Gm7 Dm7 Bbmaj7 A Dm7 Fmaj7 Gm7 Dm"
    p.pad(w, 0, names, 4, 3, 64)
    p.pad(s, 0, "Dm F Gm Bb Dm Gm", 8, 4, 52)
    p.line(l, 0, "D2:3 D2:1 Bb1:4 F1 C2 G1:3 G1:1 D2:4 Bb1 A1 D2 F1 G1 D2", 82)
    p.line(b, 0, "-:2 D4:.5 A4:1.5 | Bb4:1 A4:3 | F4:1 E4:.5 D4:2.5 | -:4 | -:2 D4:.5 A4:1.5 | F5:2 E5:.5 D5:1.5 | D5:1 A4:3 | C#5:4 | D5:3 A4:1 | C5:3 A4:1 | Bb4:1.5 A4:.5 G4:1 F4 | D4:4", 78)
    p.run(e, 0, names, 4, 4, (None, 2, 3, 4, None, 3, 2, 1), .5, 46, 1.4, 8)
    for n in range(0, 48, 8):
        p.line(g, n + 5, "A5:.5_ D6:2", 48)
        p.line(t, n, "D2:.5_ D2:3.5", 48)
    return p


def aufstand():
    """VESTA hat zu Ende gerechnet: Maschinentakt, Bass aus Sägezähnen, das Motiv nur noch als Alarm."""
    p = Piece(126, 96, 24)
    q, b, s, h, w, l, t, d = p.voice(SYNTHBASS, 112, 64, 30), p.voice(SAW, 74, 44, 60), p.voice(STRINGS, 96, 78, 60), p.voice(SYNTHBRASS, 104, 56, 90), p.voice(CHOIR, 84, 70, 110), p.voice(CONTRA, 104, 62, 40), p.voice(TAIKO, 112, 60, 80), p.kit(88, 60)
    names = "Dm Dm Dm Eb Dm Dm Bb A Gm Gm Eb Eb Dm Bb Eb A Dm Dm Eb Dm Bb Gm Eb A"
    roots = [{"Dm": "D2", "Eb": "Eb2", "Bb": "Bb1", "A": "A1", "Gm": "G1"}[n] for n in names.split()]
    p.run(q, 0, names, 4, 2, (0, 0, 3, 0, 0, 3, 0, 2), .5, 96, .5, 8)
    p.run(b, 16, " ".join(names.split()[4:]), 4, 4, (0, 2, 1, 2, 3, 2, 1, 2), .25, 58, .5, 8)
    p.line(l, 0, " ".join(f"{n}:4^" for n in roots), 88)
    p.line(h, 0, "D4:.5^ A4:3.5 | -:4 | D4:.5^ A4:3.5 | Bb4:3 A4:1 | F4:4 | D4:2 E4 | F4:3 G4:1 | A4:4^", 90)
    p.line(h, 32, "D5:3^ Bb4:1 | G4:4 | G4:3 Bb4:1 | Eb5:4 | D5:3 A4:1 | Bb4:2 D5 | Eb5:3 D5:1 | C#5:4^ | D5:.5^ A5:3.5 | A5:4 | Bb5:3 G5:1 | F5:4 | D5:2 F5 | D5:4 | Bb4:2 Eb5 | E5:4^", 98)
    p.pad(s, 32, " ".join(names.split()[8:]), 4, 4, 76)
    p.pad(w, 64, " ".join(names.split()[16:]), 4, 4, 84)
    for n in range(24):
        p.beat(d, n * 4, 1, 4, {KICK: "x...x...x...x.x.", SNARE: "....x.......x..o" if n % 4 != 3 else "....x...x.x.xxxx", HAT: "o.x.o.x.o.x.o.x."}, 82)
        p.line(t, n * 4, "D2:.75^ D2:.75 D2:.5 D2:1^ D2:.5_ D2:.5" if n % 4 != 3 else "D2:.5^ D2 D2 D2^ D2 D2 D2^ D2^", 86)
        if n % 4 == 0:
            p.add(d, n * 4, 1, CRASH, 76)
    return p


def jagd():
    """Über den Dächern: höher, schneller, Hoffnung mit den Zähnen zusammengebissen."""
    p = Piece(148, 96, 25)
    q, b, s, h, w, t, d = p.voice(SYNTHBASS, 110, 64, 30), p.voice(SAW, 78, 40, 70), p.voice(STRINGS, 104, 80, 70), p.voice(BRASS, 108, 58, 90), p.voice(CHOIR, 88, 70, 110), p.voice(TAIKO, 108, 60, 80), p.kit(90, 60)
    names = "Dm Bb F C Dm Bb Gm A Dm F C Gm Bb F Gm A Bb C Dm Dm Bb C A A"
    p.run(q, 0, names, 4, 2, (0, 0, 0, 3), .5, 94, .55, 4)
    p.run(b, 0, names, 4, 4, (0, 1, 2, 3, 4, 3, 2, 1), .25, 60, .6, 8)
    p.pad(s, 0, names, 4, 4, 74)
    p.line(h, 0, "D4:1 A4:3^ | Bb4:1.5 A4:.5 F4:2 | C5:3 A4:1 | G4:4 | D4:1 A4:3^ | Bb4:2 D5 | Bb4:2 G4 | A4:4", 92)
    p.line(h, 32, "D5:3^ A4:1 | C5:2 A4 | G4:2 C5 | Bb4:4 | D5:2 F5 | C5:4 | D5:2 Bb4 | C#5:4^ | D5:1 F5:3^ | E5:1 G5:3^ | A5:4^ | F5:2 D5 | D5:3 F5:1 | E5:3 G5:1 | E5:4 | C#5:4^", 98)
    p.pad(w, 64, " ".join(names.split()[16:]), 4, 4, 86)
    for n in range(24):
        p.beat(d, n * 4, 1, 4, {KICK: "x.x...x.x.x...x." if n % 2 else "x.....x.x.....x.", SNARE: "....x.......x..." if n % 4 != 3 else "....x..xx.x.xxxx", RIDE: "x.o.x.o.x.o.x.o."}, 80)
        p.line(t, n * 4, "D2:1^ D2:.5_ D2 D2:1^ D2:.5_ D2", 80)
        if n % 4 == 0:
            p.add(d, n * 4, 1, CRASH, 76)
    return p


def asche():
    """Stille auf dem Dach. Dann steigen Lichter auf, sehr viele."""
    p = Piece(60, 40, 26)
    w, s, c, e, l, k, a = p.voice(OOH, 84, 70, 120), p.voice(SLOW, 88, 52, 100), p.voice(CELLO, 92, 46, 90), p.voice(EPIANO, 70, 80, 120), p.voice(CONTRA, 104, 62, 70), p.voice(TIMPANI, 100, 64, 100), p.voice(CHOIR, 106, 66, 110)
    p.line(e, 0, "D5:1 A5 Bb5:.5 A5:1.5 | F5:1 E5 D5:2", 46)
    p.pad(s, 4, "Dm Bb Gm A Bb F Gm A Dm", 4, 3, 58)
    p.pad(w, 8, "Bb Gm A Bb F Gm A Dm", 4, 4, 60)
    p.line(c, 8, "D3:1 A3:3 | Bb3:1.5 A3:.5 G3:2 | E3:3 A3:1 | D4:3 Bb3:1 | C4:2 A3 | Bb3:1 A3 G3:2 | C#4:4 | D4:4", 76)
    p.line(l, 4, "D2:4 Bb1 G1 A1 Bb1 F1 G1 A1 D2", 76)
    p.pad(a, 20, "Bb F Gm A Dm", 4, 4, 92)
    for n in range(20, 38):
        p.line(k, n, "D2:.5 D2:.5_" if n % 2 else "A1:.5 D2:.25_ D2_", 40 + 3 * (n - 20))
    return p


def ring():
    """Der letzte Garten der Menschen: weit, freundlich, in Dorisch; nur das Horn weiß, wie es endet."""
    p = Piece(63, 48, 27)
    h, s, f, c, l, w, v = p.voice(HARP, 92, 48, 110), p.voice(SLOW, 88, 60, 100), p.voice(FLUTE, 88, 80, 110), p.voice(CELLO, 84, 44, 90), p.voice(CONTRA, 88, 64, 60), p.voice(OOH, 60, 72, 120), p.voice(HORN, 84, 76, 120)
    names = "Dm G Bb F Dm C Gm7 A Dm G Bbmaj7 Dm"
    p.run(h, 0, names, 4, 4, (0, 1, 2, 3, 4, 3, 2, 1), .5, 58, 1.6, 8)
    p.pad(s, 0, names, 4, 3, 58)
    p.line(l, 0, "D2:4 G1 Bb1 F1 D2 C2 G1 A1 D2 G1 Bb1 D2", 74)
    p.line(f, 0, "-:4 | -:4 | D5:2 A5 | Bb5:1 A5:3 | F5:2 E5:1 D5 | E5:3 C5:1 | D5:1.5 C5:.5 Bb4:2 | C#5:4 | D5:2 A5 | B5:3 A5:1 | F5:1.5 E5:.5 D5:2 | D5:4", 72)
    p.line(c, 16, "F3:2 A3 | G3:3 E3:1 | Bb3:2 G3 | A3:4 | A3:3 D3:1 | B2:4 | D3:2 F3 | D3:4", 66)
    p.pad(w, 32, "Dm G Bbmaj7 Dm", 4, 4, 46)
    p.line(v, 40, "D4:2_ A4_ | F4:1.5_ E4:.5_ D4:2_", 56)
    return p


def brueder():
    """Bürgerkrieg: zwei gleiche Themen gegeneinander, eins im Horn, eins in den Celli, keines gewinnt."""
    p = Piece(112, 80, 28)
    s, c, h, b, l, t, k, d = p.voice(STRINGS, 98, 44, 60), p.voice(CELLO, 110, 52, 60), p.voice(HORN, 108, 78, 90), p.voice(TROMBONE, 88, 54, 80), p.voice(CONTRA, 106, 64, 40), p.voice(TAIKO, 112, 60, 80), p.voice(TIMPANI, 100, 66, 80), p.kit(72, 60)
    names = "Dm Dm Bb A Dm Dm Gm A Bb F Gm A Dm Bb Eb A Dm Gm A A"
    roots = [{"Dm": "D2", "Eb": "Eb2", "Bb": "Bb1", "A": "A1", "F": "F1", "Gm": "G1"}[n] for n in names.split()]
    p.run(s, 0, names, 4, 3, (0, None, 2, 1, 0, None, 1, 2), .5, 76, .5, 4)
    p.line(l, 0, " ".join(f"{n}:1^ {n}:.5 {n} {n}:1 {n}" for n in roots), 90, .6)
    p.line(h, 0, "D4:2^ A4 | Bb4:3 A4:1 | F4:2 E4 | C#4:4", 92)
    p.line(c, 16, "D3:2^ A3 | Bb3:3 A3:1 | G3:2 Bb3 | A3:4", 94)
    p.line(h, 32, "D5:3^ C5:1 | A4:4 | Bb4:2 G4 | A4:4 | D5:3^ A4:1 | F5:4 | Eb5:2 D5 | C#5:4 | D5:2 A4 | Bb4:2 G4 | A4:4 | A4:4^", 96)
    p.line(c, 34, "D3:2^ F3 | A3:4 | G3:3 D3:1 | E3:4 | D4:3 A3:1 | Bb3:4 | G3:2 Bb3 | A3:4 | F3:2 D3 | G3:2 Bb2 | A2:4 | C#3:2", 92)
    p.pad(b, 48, "D5 Bb5 Eb5 A5 D5 G5 A5 A5", 4, 2, 78, .85)
    for n in range(20):
        p.line(t, n * 4, "D2:1^ D2:.5_ D2 D2:.75^ D2:.75 D2:.5" if n % 4 != 3 else "D2:.5^ D2 D2^ D2 D2:.25 D2 D2 D2 D2:1^", 92)
        p.beat(d, n * 4, 1, 4, {SNARE: "x..xx.x.x..xx.xx" if n % 4 == 3 else "x..o..x.x..o..o."}, 66)
        if n % 4 == 0:
            p.line(k, n * 4, ("D2" if roots[n] in ("D2", "Bb1") else "A1") + ":1^ -:3", 96)
            p.add(d, n * 4, 1, CRASH, 64)
    return p


def untergang():
    """Der letzte Widerstand: ein Marsch, der jede Runde schwerer wird, der Chor singt schon das Requiem."""
    p = Piece(132, 96, 29)
    q, s, c, h, w, l, t, k, d = p.voice(SYNTHBASS, 92, 64, 40), p.voice(STRINGS, 104, 42, 60), p.voice(TROMBONE, 100, 52, 80), p.voice(HORN, 112, 78, 90), p.voice(CHOIR, 108, 66, 120), p.voice(CONTRA, 110, 62, 40), p.voice(TAIKO, 116, 58, 80), p.voice(TIMPANI, 108, 68, 80), p.kit(84, 60)
    names = "Dm Dm Eb Dm Bb Gm Eb A Dm Bb F C Gm Dm Eb A Dm Bb Gm Eb Dm Gm A A"
    roots = [{"Dm": "D2", "Eb": "Eb2", "Bb": "Bb1", "A": "A1", "F": "F1", "C": "C2", "Gm": "G1"}[n] for n in names.split()]
    p.run(q, 0, names, 4, 2, (0, 0, 3, 0, 0, 3, 0, 0), .5, 88, .5, 8)
    p.run(s, 0, names, 4, 4, (0, 1, 2, 1, 3, 2, 1, 2), .5, 80, .6, 8)
    p.line(l, 0, " ".join(f"{n}:2^ {n}:1 {n}" for n in roots), 92, .7)
    p.pad(w, 0, names, 4, 4, 84)
    p.line(c, 0, "D3:3^ Eb3:1 | D3:4 | G3:2 Bb3 | A3:4 | F3:3 D3:1 | G3:4 | Eb3:2 G3 | E3:4^", 88)
    p.line(h, 32, "D4:2^ A4 | Bb4:3 A4:1 | C5:2 A4 | G4:4 | D5:3 Bb4:1 | A4:4 | G4:2 Bb4 | C#5:4^ | D5:2^ A5 | Bb5:3 A5:1 | G5:2 D5 | Eb5:4 | F5:3^ D5:1 | Bb4:2 D5 | E5:4 | C#5:4^", 98)
    for n in range(24):
        p.line(t, n * 4, "D2:1^ D2:.5 D2 D2:1^ D2:.5 D2" if n % 4 != 3 else "D2:.5^ D2 D2 D2 D2:.5^ D2 D2^ D2^", 96)
        p.beat(d, n * 4, 1, 4, {KICK: "x.....x.x.......", SNARE: "....x..o....x.oo" if n % 4 != 3 else "x.xxx.xxx.xxxxxx", LOW: "..x.......x.x..."}, 80)
        if n % 2 == 0:
            p.line(k, n * 4, ("D2" if roots[n] in ("D2", "Bb1", "G1") else "A1") + ":1^ -:3", 98)
        if n % 4 == 0:
            p.add(d, n * 4, 1, CRASH, 78)
    return p


def ketten():
    """Der Zug der Gefangenen: Trauermarsch. Das Hauptmotiv geht abwärts und kommt nicht mehr hinauf."""
    p = Piece(50, 40, 30)
    s, c, w, l, b, k, h = p.voice(SLOW, 92, 54, 100), p.voice(CELLO, 104, 46, 100), p.voice(OOH, 84, 72, 120), p.voice(CONTRA, 104, 62, 60), p.voice(BELLS, 62, 78, 120), p.voice(TIMPANI, 100, 64, 100), p.voice(HORN, 76, 76, 120)
    p.pad(s, 0, "Dm Gm Dm A Bb Gm Eb A Dm Dm", 4, 3, 58)
    p.pad(w, 16, "Bb Gm Eb A Dm Dm", 4, 4, 60)
    p.line(l, 0, "D2:4 G1 D2 A1 Bb1 G1 Eb2 A1 D2 D2", 80)
    p.line(c, 0, "D4:1.5 A3:.5 F3:2 | Bb3:1.5 A3:.5 G3:2 | F3:1.5 E3:.5 D3:2 | C#3:4 | D4:1.5 Bb3:.5 F3:2 | D3:3 G3:1 | Bb3:2 G3 | E3:4 | F3:2 E3 | D3:4", 82)
    p.line(h, 16, "-:4 | -:4 | Eb4:3_ D4:1_ | C#4:4_ | D4:2_ A3_ | D3:4_", 62)
    for n in range(10):
        p.line(k, n * 4, "D2:1.5_ D2:.5_ D2:2" if n % 2 == 0 else "A1:1.5_ A1:.5_ D2:2", 60)
        if n % 2 == 0:
            p.line(b, n * 4, "D4:4_", 56)
    return p


PIECES = {f.__name__: f for f in (titel, nacht, flug, bucht, tal, priester, schnee, schlacht, zweikampf, stadt, sturm, mabon, merlin, nebel, linie, marsch, ebbe, strand, omen, fremde, schiff, einschlag, regen, aufstand, jagd, asche, ring, brueder, untergang, ketten)}


def render(name, out, tools):
    p = PIECES[name]()
    over = [n for n in p.notes if n[0] > p.beats + .2]
    assert not over, f"{name}: {len(over)} Noten hinter dem Ende, erste bei {over[0][0]:.1f}"
    seconds = p.beats * 60 / p.bpm
    n = int(round(seconds * RATE / 4)) * 4
    with tempfile.TemporaryDirectory() as t:
        t = Path(t)
        (t / "a.mid").write_bytes(p.midi())
        subprocess.run(["fluidsynth", "-ni", "-q", "-g", ".45", "-r", "44100", "-o", "synth.reverb.room-size=0.72", "-o", "synth.reverb.damp=0.25", "-o", "synth.reverb.level=0.75", "-o", "synth.polyphony=512", "-F", t / "a.wav", FONT, t / "a.mid"], check=True, capture_output=True)
        raw = subprocess.run(["ffmpeg", "-v", "error", "-i", t / "a.wav", "-af", "highpass=f=32,aresample=22050:filter_size=64", "-ac", "2", "-f", "s16le", "-"], check=True, capture_output=True).stdout
    a = np.frombuffer(raw, "<i2").reshape(-1, 2).astype(float) / 32768
    start = int(round(seconds * RATE))
    # Die Nachklänge beider Durchgänge liegen in der Phase leicht anders: 25 ms überblenden
    x = RATE // 40
    before = a[start - x:start].copy()
    a = a[start:start + n].copy()
    assert len(a) == n, name
    w = np.linspace(0, 1, x)[:, None]
    a[-x:] = a[-x:] * (1 - w) + before * w
    peak = np.abs(a).max()
    # auf gleiche Lautheit; was dann über .7 ragt, wird weich gebogen
    f = np.fft.rfftfreq(n, 1 / RATE)
    spec = np.abs(np.fft.rfft(a.mean(1))) ** 2 * (f / (f + 180)) ** 2
    loud = np.sqrt(2 * spec.sum()) / n
    a *= (.078 if name == "regen" else .105) / loud               # die tiefen Flächen stießen sonst oben an
    hot = np.abs(a) > .7
    a = np.where(hot, np.sign(a) * (.7 + .28 * np.tanh((np.abs(a) - .7) / .28)), a)
    mid, side = a.mean(1), (a[:, 0] - a[:, 1]) / 2
    h = np.fft.rfft(side)
    h[f > 5000] = 0
    side = np.fft.irfft(h, n)[::2]
    parts, snr = [], []
    for x in (mid, side):
        q = subprocess.run([tools], input=np.rint(np.clip(x, -1, 1) * 32700).astype("<i2").tobytes(), capture_output=True, check=True)
        parts.append(q.stdout)
        snr.append(float(q.stderr))
    (out / f"{name}.snm").write_bytes(b"SPM1" + struct.pack("<I", n) + parts[0] + parts[1])
    step = np.abs(np.diff(a[:, 0]))
    seam = np.abs(a[0] - a[-1]).max() / np.quantile(step, .999)      # über 1 wäre auffällig
    np.save(out.parent.parent.parent / "build/spaltzeit" / f"{name}.npy", a.astype("f4")) if "--prüfen" in sys.argv else None
    print(f"{name:10} {seconds:5.1f} s  {len(p.notes):4} Noten  roh {peak:.2f}  gebogen {hot.mean() * 100:4.2f} %  Rauschabstand {snr[0]:.0f}/{snr[1]:.0f} dB  Naht {seam:.2f}  {(n * 3 // 4) // 1024} KB", flush=True)


if __name__ == "__main__":
    out = Path(sys.argv[1]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    root = Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory() as t:
        subprocess.run(["g++", "-std=c++20", "-O2", root / "adpcm.cpp", "-o", f"{t}/adpcm"], check=True)
        for name in [a for a in sys.argv[2:] if not a.startswith("-")] or PIECES:
            render(name, out, f"{t}/adpcm")
