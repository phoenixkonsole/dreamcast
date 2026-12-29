"""Who says what: the lines of the speakers, the police and the co-driver in the sound banks of a game.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import os
import struct

import numpy as np

from . import audio
from .archive import FormatError
from .sound import adpcm

# in the order of src/radio.h: name, then (bank, numbers) that all say the same
LINES = [(f"LAP {n}", ("lapeng", (n + 5,))) for n in range(2, 8)] + [
    ("FINAL LAP", ("lapeng", (5, 6))), ("BEST LAP", ("lapeng", (1, 2))), ("RECORD", ("lapeng", (3, 4))),
    ("FIRST", ("lapeng", (16, 17, 18))), ("SECOND", ("lapeng", (19, 20))), ("THIRD", ("lapeng", (21, 22))), ("FOURTH", ("lapeng", (23,))),
    ("FIFTH", ("lapeng", (24,))), ("LAST", ("lapeng", (28,))),
    ("WINNER", ("pgcop", (10,))), ("MOST WANTED", ("pgcop", (9,))), ("TOP COP", ("pgcop", (8,)))] + [
    (f"PLACE {n}", ("vocasst", (n,))) for n in range(1, 6)] + [("LAST PLACE", ("vocasst", (8,))), ("LEAD", ("vocasst", (10, 11)))] + [
    (f"{n} BACK", ("vocasst", (16 + n, 32 + n))) for n in range(1, 11)] + [("FAR BACK", ("vocasst", (29, 30))), ("FAST", ("vocasst", (74,)))] + [
    (name, ("tutoreng", (k,))) for k, name in ((0, "EASY LEFT"), (1, "EASY RIGHT"), (2, "MEDIUM LEFT"), (3, "MEDIUM RIGHT"), (4, "HARD LEFT"),
                                              (5, "HARD RIGHT"), (15, "HAIRPIN"), (11, "S CURVE"), (12, "SLOW DOWN"))] + [
    ("STOP", ("copspch", (3, 4, 5, 6, 7, 8))), ("WARNING", ("copspch", (16, 17, 18))), ("LAST WARNING", ("copspch", (19,))), ("ARREST", ("copspch", (32, 33, 34))),
    ("UNIT", ("off", (16, 17, 18, 19, 20, 21, 22, 23))), ("CRASHED", ("off", (26, 27))), ("LOST", ("off", (32, 33, 35))), ("SEEN", ("off", (38, 39))),
    ("HELP", ("off", (40, 41, 42, 43))), ("CUSTODY", ("off", (47,))), ("ASK BLOCK", ("off", (51, 52))), ("BLOCK READY", ("off", (54,))),
    ("BLOCK FAILED", ("off", (50,))), ("DISABLED", ("off", (30, 31)))] + [
    (f"OVER {v}", ("off", (k,))) for v, k in ((100, 60), (120, 61), (140, 62), (160, 63))] + [
    ("GO AHEAD", ("disp", (34, 38))), ("UNDERSTOOD", ("disp", (33,))), ("BLOCK ALLOWED", ("disp", (59,)))]
OFFICERS = 2                            # of the voices of the officers, so many come along
LANGUAGES = ("english", "german")       # of several the first; the numbers of others are not known to be the same


def find(folder: str) -> dict[str, list[str]]:
    """what LINES call a bank -> files"""
    out, best = {}, 9
    for root, dirs, files in os.walk(folder):
        dirs.sort()
        low = {n.lower(): os.path.join(root, n) for n in files}
        if "vocasst.bnk" not in low and "copspch.bnk" not in low:
            continue
        rank = next((i for i, s in enumerate(LANGUAGES) if s in root.lower()), 5)
        if rank >= best:
            continue
        best, out = rank, {k: [low[k + ".bnk"]] for k in ("lapeng", "vocasst", "tutoreng", "copspch", "pgcop") if k + ".bnk" in low}
        for k in ("off", "disp"):
            some = [low[n] for n in sorted(low) if n.startswith(k) and n.endswith(".bnk")]
            if some:
                out[k] = some[:OFFICERS if k == "off" else 1]
    return out


def _quick(x, rate):
    """without the silence at both ends"""
    loud = np.flatnonzero(np.abs(x) > .012)
    return x[max(0, loud[0] - rate // 50):loud[-1] + rate // 12] if len(loud) else x[:0]


def _short(x, rate, most=64000):
    """the sound chip takes 65535 samples at most: long lines get fewer a second"""
    if len(x) <= most:
        return x, rate
    k = len(x) / most
    soft = np.convolve(x, np.ones(2) / 2, "same") if k > 1.4 else x
    return np.interp(np.arange(most) * k, np.arange(len(x)), soft), int(rate / k)


def speech(files: dict[str, list[str]]) -> bytes | None:
    """RLV1: how many; for each: which line, rate, place, bytes"""
    want, found = {}, []
    for line, (_, (bank, numbers)) in enumerate(LINES):
        for n in numbers:
            want.setdefault(bank, {})[n] = line
    for bank, some in want.items():
        for path in files.get(bank, []):
            try:
                with open(path, "rb") as f:
                    b = audio.read_bank(f.read(), set(some))
            except (FormatError, OSError):
                continue
            for n, s in b.items():
                x = _quick(s.samples, s.rate)
                if .15 < len(x) / s.rate < 8:
                    x, rate = _short(x, s.rate)
                    data = adpcm(x[:len(x) // 64 * 64])
                    found.append((some[n], rate, data + bytes(-len(data) % 32)))
    if not found:
        return None
    found.sort(key=lambda f: f[0])
    head, body, base = b"", b"", 8 + 12 * len(found)
    base += -base % 32
    for line, rate, data in found:
        head += struct.pack("<HHII", line, rate, base + len(body), len(data))
        body += data
    return (b"RLV1" + struct.pack("<I", len(found)) + head).ljust(base, b"\0") + body
