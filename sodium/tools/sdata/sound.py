"""Sounds of Sodium Nights: banks (abk: a BNK inside) and streams (ast) of the user's files, and our own.
Uses the readers of Redline Atlas, which lie beside this folder.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import os
import struct
import sys

import numpy as np

try:
    from rdata import audio
    from rdata import sound as own
except ImportError:
    sys.path.insert(1, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../redline/tools"))
    from rdata import audio
    from rdata import sound as own
from .bundle import FormatError

RATE = 22050
SKID, WIND, CRASH, MENU, THUD, NITRO, SHIFT, SCRAPE, BLOW, NITROHIT, TURBO = 1, 2, 3, 6, 11, 12, 13, 14, 15, 16, 17
DRIFT, SLIDE, ROAD, HUM, PASS, KNOCK, BIN = 18, 19, 20, 21, 22, 23, 24
PACKED = 1 << 31                                # with the rate: 4 bits a sample
MOST = 65000                                    # samples the sound chip can repeat


def bank(data) -> dict:
    """number -> audio.Sound"""
    at = data.find(b"BNKl") if data else -1
    try:
        return audio.read_bank(data[at:]) if at >= 0 else {}
    except audio.FormatError as e:
        raise FormatError(str(e)) from None


def at_rate(x, rate, to=RATE):
    if rate <= to:
        return x, rate
    n = int(len(x) * to / rate)
    k = max(1, round(rate / to))
    if k > 1:
        x = np.convolve(x, np.ones(k) / k, "same")
    return np.interp(np.arange(n) * rate / to, np.arange(len(x)), x), to


def record(sounds) -> bytes:
    """(id, rate, samples, base)s -> SNS1"""
    head, body, at = b"", b"", (8 + 20 * len(sounds) + 31) & ~31
    for i, rate, x, base in sounds:
        x = x[:MOST & ~15]
        x = np.concatenate([x, np.zeros(-len(x) % 64)]) if len(x) % 64 and base < 0 else x[:len(x) // 16 * 16]
        if base < 0:                            # what is heard once takes a quarter of the room
            b, rate = own.adpcm(x), rate | PACKED
        else:
            b = (np.clip(x, -1, 1) * 32000).astype("<i2").tobytes()
        b += bytes(-len(b) % 32)
        head += struct.pack("<5I", i, rate, at + len(body), len(b), max(base, 0))
        body += b
    return (b"SNS1" + struct.pack("<I", len(sounds)) + head).ljust(at, b"\0") + body


def loud(x, to):
    return x * (to / max(float(np.sqrt((x ** 2).mean())), 1e-4))


def effects(source) -> bytes | None:
    plan = ((SKID, r"skid_pav_mb\.abk", 1, .3), (WIND, r"wind_00_mb\.abk", 1, .3), (CRASH, r"impact_mb\.abk", 2, .4), (THUD, r"impact_mb\.abk", 5, .35), (MENU, r"fe_common_mb\.abk", 1, .2), (NITRO, r"nitrous_00_mb\.abk", 1, .3),
            (NITROHIT, r"nitrous_00_mb\.abk", 3, .25), (SHIFT, r"shifting_sml_mb\.abk", 1, .25), (SCRAPE, r"scrape_mb\.abk", 1, .3), (BLOW, r"sparkchatter_00\.abk", 4, .3), (TURBO, r"turbo_00_mb\.abk", 3, .16),
            (DRIFT, r"skids_drift_mb\.abk", 1, .3), (SLIDE, r"skids_drift2_mb\.abk", 5, .3), (ROAD, r"roadnoise_00_mb\.abk", 6, .3), (HUM, r"roadnoise_00_mb\.abk", 7, .3), (PASS, r"env_common_mb\.abk", 9, .3), (KNOCK, r"impact_mb\.abk", 26, .32), (BIN, r"impact_mb\.abk", 30, .32))
    out, banks = [], {}
    for i, name, number, level in plan:
        if name not in banks:
            banks[name] = bank(source.one(name))
        s = banks[name].get(number)
        if s:
            x, rate = at_rate(s.samples, s.rate)
            out.append((i, rate, loud(x, level), 0 if s.loop else -1))
    return record(out) if out else None


def turbos(source) -> dict:
    """TURBsv.BIN: stage 1 to 3, each in five kinds: how it spins, and three ways to let the air out"""
    out = {}
    for stage in range(3):
        for kind, letter in enumerate(("", "a", "b", "c", "d")):
            b, sounds = bank(source.one(rf"turbo_0{stage}{letter}_mb\.abk")), []
            for i in range(4):
                if s := b.get(i + 1):
                    x, rate = at_rate(s.samples, s.rate)
                    sounds.append((i, rate, loud(x, .3 if s.loop else .2), 0 if s.loop else -1))
            if len(sounds) == 4:
                out[f"TURB{stage + 1}{kind}.BIN"] = record(sounds)
    return out


def _far(job):
    data, s = job
    x, rate = at_rate(*piece(data, s))
    return np.asarray(x, np.float32), rate


BEDS = (0, 1, 2, 3, 4, 5), (30, 33, 31, 34, 32, 35)      # what is heard all over the city, for the first and for each other one


def around(source, cities) -> dict:
    """AMBnn.BIN: the air of a city as one round without an end. POINTS.BIN: single places beside the road"""
    from .town import spread
    out, beds = {}, source.names(r".*strm_amb_stereo.*\.ast")
    points = source.names(r".*strm_amb_monopoint.*\.ast")
    if beds:
        data = source.read(beds[0])
        all_ = streams(data)
        for city in range(min(cities, 2)):
            jobs = [(data, all_[k]) for k in BEDS[city] if k < len(all_)]
            parts = [_far(j) for j in jobs]
            parts = [(loud(x, .16), rate) for x, rate in parts if len(x) > 4 * rate]
            if not parts:
                continue
            rate, fade = parts[0][1], int(parts[0][1] * 1.5)
            ramp, x = np.sqrt(np.linspace(0, 1, fade)), np.zeros(0)
            for p, _ in parts:                  # each into the next, the last into the first
                x = np.concatenate((x[:-fade], x[-fade:] * ramp[::-1] + p[:fade] * ramp, p[fade:])) if len(x) else p.copy()
            x[:fade] = x[:fade] * ramp + x[-fade:] * ramp[::-1]
            x = x[:-fade]
            out[f"AMB{city:02d}.BIN"] = own.song(x[:len(x) // 64 * 64], rate)
    if points:
        data = source.read(points[0])
        good = [s for s in streams(data) if 3 * s[0] < sum(n for n, _ in s[2]) < 11 * s[0]]
        body, table, rate = b"", b"", RATE
        for s in [good[int(k)] for k in np.linspace(0, len(good) - 1, 12)] if len(good) >= 12 else []:
            x, r = _far((data, s))
            x = np.interp(np.arange(int(len(x) * rate / r)) * r / rate, np.arange(len(x)), x) if r != rate else x
            x = loud(x, .2)
            x[:1000] *= np.linspace(0, 1, 1000)
            x[-3000:] *= np.linspace(1, 0, 3000)
            b = own.adpcm(x[:len(x) // 64 * 64])
            table += struct.pack("<II", len(body), len(b))
            body += b
        if body:
            out["POINTS.BIN"] = (b"SNP1" + struct.pack("<II", len(table) // 8, rate) + table).ljust(128, b"\0") + body
    return out


def _centre(x):
    p = np.abs(np.fft.rfft(x[:32768]))
    return float((p * np.arange(len(p))).sum() / max(p.sum(), 1e-9))


def _tone(x, rate):
    """how often the engine fires in a second"""
    n = len(x)
    p, f = np.abs(np.fft.rfft(x * np.hanning(n))), np.arange(n // 2 + 1) * rate / n
    tries = np.arange(80, 160, .25)
    return float(tries[np.argmax([sum(np.interp(t * k, f, p) for k in range(1, 9)) - sum(np.interp(t * (k + .5), f, p) for k in range(1, 9)) for t in tries])])


def engine(source, car, level) -> bytes | None:
    """two loops of one engine: the exhaust, always, and the intake under load"""
    e, x = (bank(source.one(rf"sound/car_{car}/eng_ug_{level}/c{car}u{level}_m0_{w}_mb\.abk")) for w in ("eng", "exh"))
    a, b = [s for s in x.values() if s.loop], [s for s in e.values() if s.loop]
    if not a or not b:
        return None
    low, high = min(a, key=lambda s: _centre(s.samples)), max(b, key=lambda s: _centre(s.samples))
    out = []
    for i, s in enumerate((low, high)):
        y, rate = at_rate(s.samples, s.rate)
        out.append((i, rate, loud(y, .3), int(_tone(y, rate) * 25)))       # between four cylinders (30) and six (20)
    return record(out)


# --------------------------------------------------------------- streams
def _xa(data, at, n, last=(0, 0)):
    """one channel of n samples and its last two: groups of 28, each with a byte that says how it is packed, 0xEE: not at all.
    Each is told from the two before it, also from one part of a stream to the next"""
    out, k = np.empty(n + 28), 0
    now, before = last
    pair = tuple((int(audio.COEF[i]), int(audio.COEF[i + 4])) for i in range(4))
    while k < n:
        c = data[at]
        if c == 0xEE:
            w = struct.unpack_from(">30h", data, at + 1)
            now, before = w[0], w[1]
            out[k:k + 28] = w[2:]
            at += 61
        else:
            (a, b), up = pair[c >> 4 & 3], 20 - (c & 15)
            for j in range(14):
                v = data[at + 1 + j]
                for q in (v >> 4, v & 15):
                    s = ((q - 16 if q > 7 else q) << up) + now * a + before * b + 128 >> 8
                    s = -32768 if s < -32768 else 32767 if s > 32767 else s
                    before, now = now, s
                    out[k] = s
                    k += 1
            at += 15
            continue
        k += 28
    return out[:n] / 32768, (now, before)


def streams(data) -> list:
    """(rate, channels, [(samples, start)]) of each piece in an ast file"""
    out, at = [], 0
    while at + 8 <= len(data):
        tag, size = data[at:at + 4], struct.unpack_from("<I", data, at + 4)[0]
        if tag[:2] != b"SC" or size < 8 or at + size > len(data):
            at = data.find(b"SCHl", at + 1)
            if at < 0:
                break
            continue
        if tag == b"SCHl":
            try:
                h = audio._headers(data, at + 8)[0]
            except audio.FormatError as e:
                raise FormatError(str(e)) from None
            out.append((h.get(0x84, RATE), h.get(0x82, 1), []))
        elif tag == b"SCDl" and out:
            out[-1][2].append((struct.unpack_from("<I", data, at + 8)[0], at + 12))
        at += size
    return out


def _channel(job):
    raw, parts, c, channels = job
    out, last = [], (0, 0)
    for at, n in parts:
        x, last = _xa(raw, at + 4 * channels + struct.unpack_from("<I", raw, at + 4 * c)[0], n, last)
        out.append(x)
    return np.concatenate(out)


def _nothing(_):
    pass


def piece(data, s, most=240):
    """one stream as mono samples"""
    from .town import spread
    rate, channels, parts = s
    use, total = [], 0
    for n, a in parts:
        if n > 48000 or total > most * rate:
            break
        use.append((a, n))
        total += n
    try:
        first = use[0][0]
        raw = data[first:use[-1][0] + (61 * 3 + 15 * (use[-1][1] // 28 + 3)) * channels + 16]
        jobs = [(raw, [(a - first, n) for a, n in use], c, channels) for c in range(channels)]
        return sum(spread(_channel, jobs, _nothing, None)) / channels, rate
    except (IndexError, struct.error, ValueError):
        raise FormatError("damaged music") from None


def songs(source) -> list:
    """(title, file) of the music the user has"""
    out = []
    for name in source.names(r"sndstreams/strm_music.*\.ast"):
        data = source.read(name)
        for s in streams(data):
            if sum(n for n, _ in s[2]) < 30 * s[0]:
                continue
            x, rate = at_rate(*piece(data, s))
            out.append((f"Song {len(out) + 1}", own.song(np.clip(x, -1, 1)[:len(x) // 64 * 64], rate)))
    return out


def own_song() -> tuple:
    return "Night Shift", own.song(own.music(2026, 118, [33, 33, 36, 31, 33, 33, 29, 31], {33}, [57, 60, 62, 64, 67, 69]))
