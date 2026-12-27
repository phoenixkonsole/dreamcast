"""BASE.BIN: catalogue, letters and sounds; TITLE.BIN and MUSIC.BIN. See sys/data.h. (c) 2026 Pascal Papara, GPL v3."""
import os
import re
import struct
import subprocess
import wave

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from .tex import adpcm, encode, menus, pack_sound, FONT

RATE = 22050
FX = (("skid_tyres", 1), ("road-ride", 1), ("out_of_road", 1), ("crash1", 0), ("crash3", 0), ("crash5", 0), ("bottom_crash", 0), ("gear_change1", 0), ("backfire", 0))


MOST = 58000                            # samples; the sound chip loops over 65535 at most


class Sound:
    def __init__(self, x, rate, loop=False):
        self.samples, self.rate, self.loop = x, rate, (0, len(x)) if loop else None


def read_wav(path):
    with wave.open(path) as w:
        raw = w.readframes(w.getnframes())
        x = np.frombuffer(raw, "<i2").astype(np.float32) / 32768 if w.getsampwidth() == 2 else np.frombuffer(raw, "u1").astype(np.float32) / 128 - 1
        return x.reshape(-1, w.getnchannels()).mean(1), w.getframerate()


def engine(x, rate):
    """a piece that loops without a crack"""
    while rate > 24000:
        x, rate = (x[:len(x) // 2 * 2].reshape(-1, 2)).mean(1), rate // 2
    n, soft = min(MOST, len(x) - 2048), 2048
    a = (len(x) - n - soft) // 2
    y, k = x[a:a + n].copy(), np.linspace(0, 1, soft)
    y[:soft] = y[:soft] * np.sqrt(k) + x[a + n:a + n + soft] * np.sqrt(1 - k)
    return Sound(y / np.abs(y).max() * .9, rate, True)


def blip(freq, seconds, fall):
    t = np.arange(int(RATE * seconds)) / RATE
    return Sound((np.sin(2 * np.pi * freq * t) + .3 * np.sin(4 * np.pi * freq * t)) * np.exp(-t * fall) * .6, RATE)


def letters():
    font, glyphs = ImageFont.truetype(FONT, 28), {}
    for code in menus.letters():
        im = Image.new("L", (32, 40), 0)
        ImageDraw.Draw(im).text((2, 2), chr(code), font=font, fill=255)
        glyphs[code] = np.asarray(im)[:, 1:], min(32, int(font.getlength(chr(code))) + 1), 0, 0
    return menus.sheet(glyphs)


def num(x, key, default=0.0):
    m = re.search(r'<attnum name="%s"[^>]*?val="([^"]*)"' % key, x)
    return float(m[1]) if m else default


def word(x, key, default=""):
    m = re.search(r'<attstr name="%s"[^>]*?val="([^"]*)"' % key, x)
    return m[1] if m else default


def cstr(s, n):
    s = s.encode("latin-1", "replace").decode("latin-1").encode("utf-8")[:n - 1]
    return s.decode("utf-8", "ignore").encode().ljust(n, b"\0")


def track_rec(tool, texts, number, cat, name):
    """length and line of the track come from the simulation itself"""
    x = texts[f"tracks/{cat}/{name}/{name}.xml"].decode("latin-1")
    r = subprocess.run([tool, "-map", cat, name], input=b"", capture_output=True, check=True).stdout.decode().split("\n")
    r = next(l for l in r if l.startswith("MAP")).split()[1:]
    length, width, pits = float(r[0]), float(r[1]), int(r[2])
    p = np.array(r[3:], float).reshape(64, 2)
    mid, half = (p.max(0) + p.min(0)) / 2, (p.max(0) - p.min(0)).max() / 2
    p = np.rint((p - mid) / half * 120).astype("i1")
    title = word(x, "name", name)
    return struct.pack("<20s8s40s40s2f2H", cstr(name, 20), cstr(cat, 8), cstr(title, 40), cstr(word(x, "author"), 40), length, width, number, pits) + p.tobytes()


def power(x):
    pts = re.findall(r'name="rpm"[^>]*?val="([^"]*)"\s*/><attnum name="Tq"[^>]*?val="([^"]*)"', x)
    return max((float(a) * float(b) * 2 * np.pi / 60 / 735.5 for a, b in pts), default=0)


def base(root, tool, texts, tracks, cars, paints, robots):
    """paints: car -> the robots whose own paint it has, after the standard one"""
    trk, k = b"", 0
    for cat, names in tracks.items():
        for n in names:
            trk += track_rec(tool, texts, k, cat, n)
            k += 1
    ntrack = k
    samples, car = [], b""
    for k, n in enumerate(cars):
        x = texts[f"cars/{n}/{n}.xml"].decode("latin-1")
        s = word(x, "engine sample", "engine-1.wav")
        if s not in samples:
            samples.append(s)
        drive = {"RWD": 0, "FWD": 1, "4WD": 2}.get((re.search(r'"Drivetrain"((?!</section>).)*?name="type"[^>]*?val="([^"]*)"', x) or "   ")[2], 0)
        car += struct.pack("<20s32s20s4H2fI", cstr(n, 20), cstr(re.search(r'<params name="([^"]*)"', x)[1], 32), cstr(word(x, "category"), 20),
                           k, samples.index(s), drive, len(paints[n]) + 1, num(x, "rpm scale", 1), num(x, "mass"), int(power(x)))
    rob, nrob = b"", 0
    for r in robots:
        for m in re.finditer(r'<section name="(\d+)">(.*?)</section>', texts[f"drivers/{r}/{r}.xml"].decode("latin-1")):
            c = word(m[2], "car name")
            if c in cars and f"drivers/{r}/{m[1]}/default.xml" in texts:
                own = f"{r}/{m[1]}"
                rob += struct.pack("<12s24s4H", cstr(r, 12), cstr(word(m[2], "name"), 24), int(m[1]), cars.index(c), paints[c].index(own) + 1 if own in paints[c] else 0, 0)
                nrob += 1
    folder = f"{root}/data/data/sound"
    lows = {f.lower(): f for f in os.listdir(folder)}
    snd = [Sound(*read_wav(f"{folder}/{lows[n + '.wav']}"), loop) for n, loop in FX]
    snd += [blip(660, .16, 14), blip(1320, .5, 6), blip(990, .06, 40)]
    snd += [engine(*read_wav(f"{folder}/{lows[s.lower()]}")) for s in samples]
    print("engines", samples)
    table, body = b"", b""
    for s in snd:
        rate, data = pack_sound(s, 60000)
        table += struct.pack("<3I", rate, len(body), len(data))
        body += data + bytes(-len(data) % 32)
        print(f"sound {len(data)} bytes at {rate} Hz")
    parts, at, off = [trk, car, rob, letters(), table, body], 64, []
    parts = [p + bytes(-len(p) % 32) for p in parts]
    for p in parts:
        off.append(at)
        at += len(p)
    head = b"DCB1" + struct.pack("<11I", ntrack, len(cars), nrob, len(snd), len(snd) - len(samples), *off)
    return head.ljust(64, b"\0") + b"".join(parts)


def picture(path):
    """DCP: side, whether there are holes, data"""
    data, side, alpha = encode(np.asarray(Image.open(path).convert("RGBA")), 512)
    return struct.pack("<2I", side, alpha).ljust(32, b"\0") + data


def music(path, seconds=150):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-t", str(seconds), "-af", f"afade=t=out:st={seconds - 6}:d=6,loudnorm=I=-15",
                          "-ac", "1", "-ar", str(RATE), "-f", "s16le", "-"], capture_output=True, check=True).stdout
    data = adpcm(np.frombuffer(raw, "<i2").astype(np.float32) / 32768)
    data = data[:len(data) // 2048 * 2048]
    return (b"DCM1" + struct.pack("<2I", RATE, len(data))).ljust(2048, b"\0") + data
