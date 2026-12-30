"""Sounds and music: banks (.gcb), engine descriptions (.esm) and songs (.ulw) of the player's disc, and our own.

A bank: name, number of entries at 16, entries of 64 bytes, then for each sound a head of 48 bytes (size at 12, rate at 16,
name at 32) and 16 bit samples, big endian. A song: 8 bit mu-law without a head, 32000 a second.
An engine description is text: loops that sound together, each with its speed and loudness over revolutions, pedal and gear.
"""
import struct

import numpy as np

from rdata import sound as base
from sdata.sound import at_rate, loud, record

RATE, SONG = 22050, 32000
SKID, ROAD, WIND, SCRAPE, CRASH, NUDGE, HORN, PASS, BEEP, GO, MOVE, PICK, NEAR, SHIFT, BLAZE = 0, 1, 2, 3, 4, 7, 9, 11, 13, 14, 15, 16, 17, 18, 19
# number, bank, sound, loudness, does it go round
PLAN = ((SKID, "compactn", "cpsr20", .2, 1), (ROAD, "compactn", "cpsr26", .16, 1), (SHIFT, "compactn", "cpsr25a", .16, 0), (WIND, "damage1", "wind1", .16, 1), (SCRAPE, "damage1", "swalls1", .2, 1), (CRASH, "damage1", "carim1", .3, 0), (CRASH + 1, "damage1", "carim4", .3, 0),
        (CRASH + 2, "damage1", "carim7", .3, 0), (NUDGE, "damage1", "nudge1", .25, 0), (NUDGE + 1, "damage1", "nudge4", .25, 0), (HORN, "npc", "carh1", .2, 0),
        (HORN + 1, "npc", "carh4", .2, 0), (PASS, "npc", "cars1", .2, 0), (PASS + 1, "npc", "cars2", .2, 0), (BEEP, "interhud", "hudig01a", .2, 0),
        (GO, "interhud", "hudig01b", .2, 0), (MOVE, "interhud", "intfr01", .2, 0), (PICK, "interhud", "intfr02", .2, 0), (NEAR, "interhud", "hudig02", .2, 0))
PARTS, VOL, PEDAL, GEARS = 9, 16, 8, 7
RECORD = 32 + 4 * (VOL + PEDAL + GEARS)


def bank(data):
    """-> name -> (samples from -1 to 1, rate)"""
    out = {}
    if len(data) < 20:
        return out
    n, = struct.unpack_from("<I", data, 16)
    at = 20 + 64 * n
    for _ in range(n if n < 1024 else 0):
        if at + 48 > len(data):
            break
        size, rate = struct.unpack_from(">II", data, at + 12)
        name = data[at + 32:at + 48].split(b"\0")[0].decode("latin-1").lower()
        at += 48
        if size > len(data) - at or not 4000 <= rate <= 48000:
            break
        out[name] = np.frombuffer(data, ">i2", size // 2, at) / 32768, rate
        at += size
    return out


def mulaw(data):
    u = np.arange(256) ^ 255
    t = (((u & 15) << 3) + 132 << (u >> 4 & 7)) - 132
    return (np.where(u & 128, -t, t) / 32768)[np.frombuffer(data, np.uint8)]


def song(data):
    """a song of the disc as the program streams it from memory"""
    x, _ = at_rate(mulaw(data), SONG, RATE)
    return base.song(np.clip(x[:len(x) // 64 * 64] * .9, -1, 1), RATE)


def engine_text(text):
    """-> [(sound, (rev, Hz) pairs, level, revs -> loudness, gear -> loudness, pedal -> loudness)]"""
    rows = [r.split(";")[0].split() for r in text.splitlines()]
    rows = [r for r in rows if r]
    out, i = [], 0
    while i < len(rows):
        try:
            float(rows[i][0])
        except ValueError:
            if i + 8 < len(rows):
                try:
                    f = [[float(v) for v in r] for r in rows[i + 1:i + 9]]
                    pairs = [list(zip(r[::2], r[1::2])) for r in f[1::2]]
                    out.append((rows[i][0].lower(), pairs[0][:2], f[2][0] * f[4][0] * f[6][0], pairs[1], pairs[2], pairs[3]))
                    i += 9
                    continue
                except (ValueError, IndexError):
                    pass
        i += 1
    return [p for p in out if len(p[1]) == 2 and p[3] and p[4] and p[5]]


def engine(parts):
    """[(samples, rate, description)] -> BDE1"""
    parts = parts[:PARTS]
    at = 32 + RECORD * len(parts)
    at += -at % 32
    head, body = b"BDE1" + struct.pack("<I", len(parts)) + bytes(24), b""
    for x, rate, (_, hz, level, revs, gears, pedal) in parts:
        x, new = at_rate(x, rate, RATE)
        b = (np.clip(x[:min(len(x), 65000) // 16 * 16], -1, 1) * 32000).astype("<i2").tobytes()
        curve = lambda n, a, z, pairs: np.interp(np.linspace(a, z, n), *zip(*pairs)).astype("<f4").tobytes()      # even steps: nothing to search
        head += struct.pack("<3I5f", at + len(body), len(b), new, hz[0][0], hz[0][1] * new / rate, hz[1][0], hz[1][1] * new / rate, level)
        head += curve(VOL, 1000, 9000, revs) + curve(PEDAL, 0, 1, pedal) + curve(GEARS, -1, 5, gears)
        body += b + bytes(-len(b) % 32)
    return head.ljust(at, b"\0") + body


def own_engine():
    x = base.effects()["ENGINE"]
    d = lambda f, level, revs: ("", ((1000, 5000 * f), (8000, 40000 * f)), level, revs, ((0, 1), (5, 1)), ((0, .35), (1, .9)))
    return engine([(x, base.RATE, d(1, .7, ((1000, .8), (8000, .9)))), (np.tanh(x * 3) * .5, base.RATE, d(.5, .6, ((1000, .9), (4000, .5), (8000, .2)))),
                   (np.tanh(np.roll(x, 777) * 5) * .4, base.RATE, d(2, .4, ((3000, 0), (6000, .6), (8000, 1))))])


def own_effects():
    fx, rng = base.effects(), np.random.default_rng(23)
    t = lambda s: np.arange(int(RATE * s)) / RATE
    tone = lambda f, s, fall: np.sin(2 * np.pi * f * t(s)) * np.exp(-t(s) * fall)
    hit = lambda s, fall, n: np.convolve(rng.normal(0, 1, len(t(s))), np.ones(n) / n, "same") * np.exp(-t(s) * fall)
    horn = np.sign(np.sin(2 * np.pi * 392 * t(.5))) * .3 + np.sign(np.sin(2 * np.pi * 494 * t(.5))) * .3
    passing = hit(1.1, 0, 7) * np.exp(-((t(1.1) - .5) * 5) ** 2)
    noise = base._loop(rng, .9, 24)
    out = {SKID: (fx["SKID"], .2, 0), ROAD: (noise, .16, 0), WIND: (fx["WIND"], .16, 0), SCRAPE: (base._loop(rng, .6, 2) * .5, .2, 0), HORN: (horn, .2, -1), HORN + 1: (horn[::2], .2, -1),
           PASS: (passing, .2, -1), PASS + 1: (passing[::-1], .2, -1), BEEP: (tone(660, .22, 9), .2, -1), GO: (tone(1320, .5, 5), .2, -1), MOVE: (tone(520, .07, 30), .2, -1),
           PICK: (np.concatenate([tone(660, .07, 20), tone(990, .16, 14)]), .2, -1), NEAR: (np.concatenate([tone(880, .06, 14), tone(1175, .2, 10)]), .2, -1),
           SHIFT: (hit(.09, 45, 5), .16, -1), BLAZE: (base._loop(rng, .8, 5), .16, 0)}
    for i, (s, fall, n) in enumerate(((1.1, 4, 6), (.9, 5, 9), (1.3, 3.5, 4))):
        out[CRASH + i] = hit(s, fall, n) + .4 * tone(70 + 20 * i, s, 7), .3, -1
    for i in range(2):
        out[NUDGE + i] = hit(.25, 18, 12 + 6 * i) + .5 * tone(110 - 20 * i, .25, 16), .25, -1
    return out


def effects(read=None):
    """read: name of a bank -> its bytes or None. What the disc lacks is ours"""
    out = {k: (k, base.RATE, loud(x, level), way) for k, (x, level, way) in own_effects().items()}
    banks = {}
    for number, name, sound, level, way in PLAN if read else ():
        if name not in banks:
            banks[name] = bank(read(name) or b"")
        if sound in banks[name]:
            x, rate = at_rate(*banks[name][sound])
            out[number] = number, rate, loud(x, level), 0 if way else -1
    return record([out[k] for k in sorted(out)])


def own_songs():
    """name -> (file, music). All of it made up by numbers in here"""
    return {"SLOW LANE": base.song(base.music(311, 124, [40, 40, 45, 45, 43, 43, 38, 47], {40, 45, 38, 47}, [64, 67, 69, 71, 74, 76])),
            "GREEN WAVE": base.song(base.music(58, 150, [45, 48, 50, 43, 45, 48, 41, 43], {45, 50}, [69, 72, 74, 76, 79, 81]))}
