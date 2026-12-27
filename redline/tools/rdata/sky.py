"""The horizon: the row of pictures round the track, the clouds and the colours of the sky.

(c) 2026 Pascal Papara. GPL v3. Formats as in LibOpenNFS (MIT licence).
"""
from __future__ import annotations

import math
import os
import re

import numpy as np

from .archive import FormatError, read_fsh
from .scene import Sky


def _file(folder, *names):
    """the first of these there is, whatever its letters look like"""
    try:
        here = {n.lower(): n for n in os.listdir(folder)}
    except OSError:
        return None
    return next((os.path.join(folder, here[n.lower()]) for n in names if n.lower() in here), None)


def _text(path):
    with open(path, "rb") as f:
        return f.read(200_000).decode("latin-1")


def _numbers(text):
    """all numbers without the remarks"""
    out = []
    for word in re.sub(r"/\*.*?\*/", " ", text, flags=re.S).replace(",", " ").split():
        try:
            v = float(word)
        except ValueError:
            continue
        if math.isfinite(v):
            out.append(v)
    return out


def _after(text, what, n=1):
    """the numbers in the lines after the remark that begins like this"""
    at = text.lower().find("/* " + what.lower())
    got = _numbers(text[at:at + 600])[:n] if at >= 0 else []
    if len(got) < n:
        raise FormatError(f"the description of the horizon is not complete: {what}")
    return got


def _sky(panels, clouds, radius, base, top, bottom, angle, mirror, zenith, low, sides=8):
    if radius <= 0 or top <= bottom:
        raise FormatError("the horizon has no size")
    panels = [p for p in panels[:8]]
    if mirror and sides == 16:
        panels += [p[:, ::-1] for p in reversed(panels)]
    colour = lambda c: tuple(int(min(max(x, 0), 255)) for x in c)
    return Sky(panels, clouds, float(np.clip((base + bottom) / radius, -.6, .2)), float(np.clip((base + top) / radius, .05, 1.2)), math.radians(angle),
               (colour(zenith), colour(low)))


def _named(pics, name):
    return next((p.rgba for p in pics if p.name.upper() == name), None)


def sky2(track_file: str, pics) -> Sky:
    """second game: the first eight pictures of the track and a list of numbers"""
    folder, stem = os.path.dirname(track_file), os.path.splitext(os.path.basename(track_file))[0]
    path = _file(folder, stem + ".hrz")
    if not path or len(pics) < 8:
        raise FormatError("no horizon")
    v = _numbers(_text(path))
    if len(v) < 14:
        raise FormatError("the description of the horizon is not complete")
    height = v[6]
    return _sky([p.rgba for p in pics], None, v[2], v[5], height, height * v[7] / 100, v[3], v[1] != 0, v[8:11], v[8:11], 16 if v[1] else 8)


def sky3(track_file: str, pics) -> Sky:
    """third game: the first eight pictures of the track, 3TR..HRZ and SKY.FSH beside it"""
    folder, stem = os.path.dirname(track_file), os.path.splitext(os.path.basename(track_file))[0]
    path = _file(folder, "3" + stem + ".hrz", stem + ".hrz")
    if not path or len(pics) < 8:
        raise FormatError("no horizon")
    t = _text(path)
    extra = _file(folder, "sky.fsh", "sky.qfs")
    with open(extra, "rb") if extra else open(os.devnull, "rb") as f:
        data = f.read()
    clouds = _named(read_fsh(data), "CLDD") if data else None
    one = lambda what: _after(t, what)[0]
    low = np.array(_after(t, "r,g,b values for base of Gourad shaded SKY", 6)).reshape(2, 3).mean(0)
    return _sky([p.rgba for p in pics], clouds, one("The radius of the horizon"), one("How high in the air the base"), one("Top of horizon pixmap"),
                one("Bottom of horizon pixmap"), one("The angle of rotation"), False, _after(t, "r,g,b value at top of Gourad shaded SKY", 3), low)


def balls(track_file: str) -> str | None:
    """the file with what a car reflects there"""
    return _file(os.path.dirname(track_file) or ".", "sky.fsh", "sky.qfs")


def sky4(track_file: str) -> Sky:
    """fourth game: SKY.QFS with everything, the numbers in TR0.INI"""
    folder = os.path.dirname(track_file)
    path, ini = _file(folder, "sky.qfs", "sky.fsh"), _file(folder, "tr0.ini", "tr.ini", "tr00.ini")
    if not path or not ini:
        raise FormatError("no horizon")
    with open(path, "rb") as f:
        pics = read_fsh(f.read())
    panels, strip, now = [_named(pics, f"HDC{i}") for i in range(8)], {}, ""
    if any(p is None for p in panels):
        raise FormatError("parts of the horizon are missing")
    for line in _text(ini).splitlines():
        line = line.strip()
        if line[:1] == "[":
            now = line.lower()
        elif now == "[strip]" and "=" in line:
            k, v = line.split("=", 1)
            strip[k.strip()] = _numbers(re.sub(r"[\[\]]", " ", v))
    try:
        one = lambda k: strip[k][0]
        low = (np.array(strip["hrzSunColor"][:3]) + strip["hrzOppositeSunColor"][:3]) / 2
        # sixteen parts round; without the mirror the row comes twice
        s = _sky(panels, _named(pics, "CLDD"), one("hrzfRadius"), one("hrzBottomYOff"), one("hrzPmxTop"), one("hrzPmxBottom"), one("hrzAngle") * 360,
                 one("hrzMirror") != 0, strip["hrzSkyTopColor"][:3], low, 16)
    except (KeyError, IndexError, ValueError):
        raise FormatError("the description of the horizon is not complete") from None
    if len(s.panels) == 8:
        s.panels = s.panels * 2
    return s


def lines(track_file: str) -> list:
    """the pictures of the lines on the road, lin0 to lin9; they lie with the effects of the game"""
    folder = os.path.dirname(os.path.abspath(track_file))
    for _ in range(4):
        for way in (("render", "pc"), ("Render", "PC"), ("render",), ()):
            path = _file(os.path.join(folder, *way), "sfx.fsh", "sfx.qfs")
            if path:
                try:
                    with open(path, "rb") as f:
                        pics = read_fsh(f.read())
                except (FormatError, OSError):
                    continue
                found = {p.name.lower(): p.rgba for p in pics if re.fullmatch(r"lin\d", p.name.lower())}
                if found:
                    return [found.get(f"lin{i}") for i in range(10)]
        folder = os.path.dirname(folder)
    return []
