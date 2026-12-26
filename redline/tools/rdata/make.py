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

from . import audio, cars, film, fx, menus, own, pack, sound, tracks, voices
from .archive import FormatError

MAX = {"t": 40, "c": 60, "v": 8, "p": 6, "m": 10, "f": 12}       # tracks, cars, other traffic, police, songs, films
FILMS = 400 << 20                       # bytes of all films
# where our sounds are in the banks of the games: bank -> {number there: (ours, is it a loop)}
SOUNDS = {"gen.bnk": {40: (1, True), 18: (3, False), 29: (11, False)}, "siren.bnk": {0: (8, True)},
          "cnteng.bnk": {0: (12, False), 1: (13, False), 2: (14, False), 3: (5, False)}}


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


def find_songs(folder: str) -> list[tuple[str, object]]:
    """[(name, function that gives the samples)] of all music below"""
    def read(path):
        with open(path, "rb") as f:
            return f.read()
    out = []
    for root, dirs, files in os.walk(folder):
        dirs.sort()
        low = {n.lower(): os.path.join(root, n) for n in files}
        for n in sorted(low):
            stem, ext = os.path.splitext(n)
            if ext == ".mus":
                table = low.get(stem + ".map") or low.get(stem + ".lin")
                if table:
                    out.append((stem.upper(), lambda p=low[n], t=table: audio.read_music(read(p), read(t))))
            elif ext == ".asf":
                out.append((stem.upper(), lambda p=low[n]: audio.read_music(read(p))))
    return out


def find_sounds(folder: str) -> dict:
    """our number -> sound"""
    out = {}
    for root, dirs, files in os.walk(folder):
        dirs.sort()
        for n in sorted(files):
            want = SOUNDS.get(n.lower())
            if want:
                try:
                    with open(os.path.join(root, n), "rb") as f:
                        bank = audio.read_bank(f.read())
                except (FormatError, OSError):
                    continue
                for k, (ours, loop) in want.items():
                    if k in bank and bool(bank[k].loop) == loop:
                        out.setdefault(ours, bank[k])
    if not {5, 12, 13, 14} <= set(out):         # only the whole count
        for k in (5, 12, 13, 14):
            out.pop(k, None)
    return out


def _bytes(path):
    with open(path, "rb") as f:
        return f.read()


def has_data(folder: str) -> bool:
    return bool(find_tracks(folder) or cars.find(folder) or find_songs(folder) or film.find(folder))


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


def _song_entry(name, file):
    text = lambda s, k: s.encode("ascii", "replace")[:k - 1].ljust(k, b"\0")
    return text(name, 32) + text(file, 16)


FILES = {"t": "TRACK", "c": "CAR", "v": "CIVIL", "p": "POLICE", "m": "SONG", "f": "FILM"}


def build(out: str, folders=(), line=print, step=lambda part: None) -> list[str]:
    """writes everything to OUT and returns the names of the files. What cannot be read is left out and reported."""
    os.makedirs(out, exist_ok=True)
    names, lists, sounds, extra, said, shown, shine, wet = [], {k: [] for k in FILES}, {}, {}, {}, {}, {}, None

    def write(name, data):
        with open(os.path.join(out, name), "wb") as f:
            f.write(data)
        names.append(name)

    def rate_of(s, most=24000):
        x, rate = s.samples, s.rate
        while rate > most:
            x, rate = (x[:len(x) // 2 * 2:2] + x[1::2]) / 2, rate // 2
        return sound.song(x, rate)
    jobs = [("t", th["name"], lambda th=th: own.track(th)) for th in own.THEMES]
    jobs += [(k, c["name"], lambda c=c: own.car(c)) for k, some in (("c", own.CARS), ("v", own.TRAFFIC), ("p", own.POLICE)) for c in some]
    lists["m"] += [_song_entry(x[0], file) for file, x in sound.SONGS.items()]
    for folder in folders:
        jobs += [("t", n, lambda p=p, n=n: tracks.load(p, n)) for n, p in find_tracks(folder)]
        jobs += [(k, n, load) for n, load, k in cars.find(folder)]
        jobs += [("m", n, load) for n, load in find_songs(folder)]
        sounds = find_sounds(folder) | sounds
        shine, wet = fx.find(folder) | shine, wet or fx.rain_of(folder)
        extra, said = menus.find(folder) | extra, said or voices.find(folder)
        films = film.find(folder)
        if films and not film.tool():
            line(f"{len(films)} films left out: they need the program FFmpeg on this computer")
        elif films:
            jobs += [("f", n, lambda p=p: film.convert(p)) for n, p in films]
    write("FX.BIN", fx.light(shine))
    write("RAIN.BIN", pack.pack_sounds({16: wet or fx.rain(), 17: fx.burst(), 18: fx.rotor(), 19: fx.boom()}))
    write("HELI.BIN", pack.pack_car(own.helicopter()))
    if "hud98.fsh" in extra:
        try:
            shown = menus.dials(extra["hud98.fsh"])
            if dials := menus.dial_file(shown):
                write("DIALS.BIN", dials)
        except (FormatError, OSError) as e:
            line(f"hud98.fsh: left out, {e}")
    filmed = 0
    for i, (kind, name, load) in enumerate(jobs):
        step(i / (len(jobs) + 1))
        entries = lists[kind]
        if len(entries) >= MAX[kind]:
            line(f"{name}: left out, there is no more room in the list")
            continue
        try:
            thing, k = load(), len(entries)
            file = f"{FILES[kind]}{k:02d}.BIN"
            if kind == "f":
                filmed += len(thing)
                if filmed > FILMS:
                    raise FormatError("the films would not fit on the disc")
            write(file, pack.pack_track(thing) if kind == "t" else thing if kind == "f" else rate_of(thing) if kind == "m" else pack.pack_car(thing))
            entries.append(_track_entry(thing.name, file, thing) if kind == "t" else _song_entry(name, file) if kind in "mf" else _car_entry(file, thing))
            line(f"{name}: {file}, {os.path.getsize(os.path.join(out, file)) // 1024} KB")
            if kind == "t" and thing.sound:
                write(f"AMB{k:02d}.BIN", pack.pack_sounds({15: thing.sound}))
            if kind == "t":
                write(f"SKY{k:02d}.BIN", fx.sky(thing))
                write(f"CAM{k:02d}.BIN", menus.flights(thing.flights or menus.own_flights()))
            if kind == "c" and thing.viv:
                photo = extra.get(f"{thing.serial:02d}_00.qfs")
                card = menus.show(thing.viv, _bytes(photo) if photo else None, shown)
                if card:
                    write(f"SHOW{k:02d}.BIN", card)
            if kind == "c" and thing.engine:
                write(f"ENG{k:02d}.BIN", pack.pack_sounds(dict(enumerate(thing.engine))))
        except (FormatError, ValueError, OSError) as e:
            line(f"{name}: left out, {e}")
    if sounds:
        write("SOUNDS.BIN", pack.pack_sounds(sounds))
        line(f"SOUNDS.BIN: {len(sounds)} sounds of the game instead of ours")
    for name, file, what in (("TITLE.BIN", "title_e.qfs", lambda d: menus.pictures([(menus._first(d), 512, 0)])),
                             ("FONT.BIN", "sci20.ffn", menus.font), ("WORDS.BIN", "text.eng", lambda d: menus.words(d, _bytes(extra["text.ger"])))):
        try:
            if file in extra:
                write(name, what(_bytes(extra[file])))
                line(f"{name}: {file}")
        except (FormatError, OSError, KeyError, struct.error) as e:
            line(f"{file}: left out, {e}")
    if said:
        speech = voices.speech(said)
        if speech:
            write("SPEECH.BIN", speech)
            line(f"SPEECH.BIN: {struct.unpack_from('<I', speech, 4)[0]} spoken lines, {len(speech) // 1024} KB")
    write("CATALOG.BIN", b"RLK3" + struct.pack("<7I", *(len(lists[k]) for k in "tcvpmf"), 0) + b"".join(b"".join(lists[k]) for k in "tcvpmf"))
    step(1)
    return names


COMMON = ("UI.BIN",) + tuple(sound.SONGS)


def build_common(out: str):
    """font, sounds and music: the same on every disc"""
    os.makedirs(out, exist_ok=True)
    for name in COMMON:
        with open(os.path.join(out, name), "wb") as f:
            f.write(sound.ui() if name == "UI.BIN" else sound.song(sound.music(*sound.SONGS[name][1:])))


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    build_common(sys.argv[1])
    build(sys.argv[1], sys.argv[2:])
