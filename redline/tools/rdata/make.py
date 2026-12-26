"""Puts together what goes on the disc.

usage: make.py OUTDIR [FOLDER ...]     FOLDER: a game or demo of your own whose tracks and cars come along

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import os
import struct
import sys

import numpy as np

if __package__ in (None, ""):
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    __package__ = "rdata"
    import rdata  # noqa: F401

from . import cars, own, pack, sound, tracks
from .archive import FormatError

MAX_TRACKS, MAX_CARS = 40, 60


def find_tracks(folder: str) -> list[tuple[str, str]]:
    """[(name, file)] of all tracks below"""
    out = []
    for root, dirs, files in os.walk(folder):
        dirs.sort()
        for n in sorted(files):
            path = os.path.join(root, n)
            if n.lower().endswith((".trk", ".frd")) and tracks.generation(path):
                base, stem = os.path.basename(root), os.path.splitext(n)[0]
                out.append(((base if n.lower().endswith(".frd") else stem).upper(), path))
    return out


def has_data(folder: str) -> bool:
    return bool(find_tracks(folder) or cars.find(folder))


def _track_entry(name, file, t):
    n = len(t.pos)
    length = float(np.linalg.norm(np.roll(t.pos, -1, 0) - t.pos, axis=1).sum())
    p = t.pos[(np.arange(64) * n // 64)][:, [0, 2]]
    p = p - (p.max(0) + p.min(0)) / 2
    p = np.rint(p / max(np.abs(p).max(), 1) * 120).astype("i1").tobytes()
    text = lambda s, k: s.encode("ascii", "replace")[:k - 1].ljust(k, b"\0")
    return text(name, 32) + text(file, 16) + text(t.origin, 16) + struct.pack("<f", length) + p


def _car_entry(file, c):
    text = lambda s, k: s.encode("ascii", "replace")[:k - 1].ljust(k, b"\0")
    return text(c.name, 32) + text(file, 16) + text(c.origin, 16) + struct.pack("<4f", c.mass, c.top, c.accel, c.grip)


def build(out: str, folders=(), line=print, step=lambda part: None) -> list[str]:
    """writes everything to OUT and returns the names of the files. What cannot be read is left out and reported."""
    os.makedirs(out, exist_ok=True)
    names, tlist, clist = [], [], []

    def write(name, data):
        with open(os.path.join(out, name), "wb") as f:
            f.write(data)
        names.append(name)
    jobs = [("t", th["name"], lambda th=th: own.track(th)) for th in own.THEMES] + [("c", c["name"], lambda c=c: own.car(c)) for c in own.CARS]
    for folder in folders:
        jobs += [("t", n, lambda p=p, n=n: tracks.load(p, n)) for n, p in find_tracks(folder)]
        jobs += [("c", n, load) for n, load in cars.find(folder)]
    for i, (kind, name, load) in enumerate(jobs):
        step(i / (len(jobs) + 1))
        entries, limit = (tlist, MAX_TRACKS) if kind == "t" else (clist, MAX_CARS)
        if len(entries) >= limit:
            line(f"{name}: left out, there is no more room in the list")
            continue
        try:
            thing = load()
            file = f"{'TRACK' if kind == 't' else 'CAR'}{len(entries):02d}.BIN"
            write(file, pack.pack_track(thing) if kind == "t" else pack.pack_car(thing))
            entries.append(_track_entry(thing.name, file, thing) if kind == "t" else _car_entry(file, thing))
            line(f"{name}: {file}, {os.path.getsize(os.path.join(out, file)) // 1024} KB")
        except (FormatError, ValueError, OSError) as e:
            line(f"{name}: left out, {e}")
    write("CATALOG.BIN", b"RLK1" + struct.pack("<II", len(tlist), len(clist)) + bytes(20) + b"".join(tlist) + b"".join(clist))
    step(1)
    return names


def build_common(out: str):
    """font, sounds and music: the same on every disc"""
    os.makedirs(out, exist_ok=True)
    for name, data in (("UI.BIN", sound.ui()), ("MUSIC.BIN", sound.song())):
        with open(os.path.join(out, name), "wb") as f:
            f.write(data)


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    build_common(sys.argv[1])
    build(sys.argv[1], sys.argv[2:])
