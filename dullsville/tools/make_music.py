#!/usr/bin/env python3
"""The soundtrack: fourteen songs, streamed from the CD.
usage: make_music.py MUSICDIR OUTDIR    writes MUS00.BIN .. MUS13.BIN and music.stamp

A recording in MUSICDIR (wav, mp3, flac, ogg, m4a; needs ffmpeg) replaces the built-in piece if its
name contains the title or starts with the number: "Beige Alert.mp3", "03 final.wav".
File: "DDM1", rate, bytes, entries; then 32 bytes for the way from the end back to the start and 32 bytes
for every 32 KB of the song; from HEAD on 4 bit ADPCM as the sound chip plays it. The chip only knows
differences: whoever starts in the middle must first bring a fresh decoder to the right value and step
size, and that is what the 32 bytes do."""
import hashlib, multiprocessing, os, re, struct, subprocess, sys
import numpy as np

TITLES = [("dullsvilledrift",), ("fortycupsofcoffee", "fortycups"), ("beigealert",), ("lunchbreakextended", "lunchbreak"), ("overtime",),
          ("uphillpaperwork",), ("ordnungsamt", "publicorderoffice"), ("mamieairlines", "grannyairlines"), ("greypaintdries", "greypaint"), ("backbymonday",),
          ("sidewayspromotion",), ("quartermilereport", "quartermile"), ("loophole",), ("anyotherbusiness",)]
CHUNK = 32768
R = 22050
HEAD = 32768
FACTOR = np.array((230, 230, 230, 230, 307, 409, 512, 614))

# ------------------------------------------------------------ the built-in pieces
def T(s): return np.arange(int(R * s)) / R
def low(x, k): c = np.cumsum(np.concatenate([np.zeros(k), x])); return (c[k:] - c[:-k]) / k
def hz(m): return 440 * 2 ** ((m - 69) / 12)
def saw(f, t, n=6): return sum(np.sin(2 * np.pi * f * k * t) / k for k in range(1, n))
def pulse(f, t, d): return np.where((t * f) % 1 < d, 1., -1.)

def song(seed, bpm, bars, key, roots, kick, snare, hat, bass, chord, chords, voice, tune, busy=1., swing=0.):
    rng = np.random.default_rng(seed); step = R * 60 / bpm / 4; n = int(step * 16 * bars); mix = np.zeros(n + R * 3)
    def put(at, x, v):
        if at % 2 >= 1: at += swing
        i = int(at * step); mix[i:i + len(x)] += x * v
    noise = lambda s: rng.uniform(-1, 1, int(R * s))
    t = T(.3); K = np.sin(2 * np.pi * (45 * t + 8.2 * (1 - np.exp(-22 * t)))) * np.exp(-10 * t)
    t = T(.2); S = (noise(.2) * .8 + np.sin(2 * np.pi * 190 * t)) * np.exp(-20 * t)
    h = noise(.05); H = (h - low(h, 3)) * np.exp(-70 * T(.05))
    def low_note(m, s): t = T(s); return np.tanh(2.2 * saw(hz(m), t) * np.exp(-3 * t)) * np.minimum(1, (s - t) * 60)
    def chord_note(ms, s):
        t = T(s)
        if chord == "clav": return sum(pulse(hz(m), t, .2) for m in ms) / 3 * np.exp(-16 * t)
        if chord == "organ": return sum(np.sin(2 * np.pi * hz(m) * k * t) * a for m in ms for k, a in ((1, .5), (2, .3), (3, .15))) / 2 * np.minimum(1, (s - t) * 30) * np.minimum(1, t * 200)
        if chord == "piano": return sum(np.sin(2 * np.pi * hz(m) * t + 1.2 * np.exp(-5 * t) * np.sin(2 * np.pi * hz(m) * 2 * t)) for m in ms) / 3 * np.exp(-2.6 * t) * np.minimum(1, (s - t) * 40)
        if chord == "guitar": return np.tanh(3 * sum(saw(hz(m), t, 8) for m in (ms[0] - 12, ms[0] - 5, ms[0]))) * .55 * np.exp(-3.5 * t) * np.minimum(1, (s - t) * 60)
        return low(np.tanh(1.5 * sum(saw(hz(m) * (1 + .002 * np.sin(33 * t)), t) for m in ms) / 2), 2) * np.exp(-5 * t) * np.minimum(1, t * 90)      # brass
    def lead_note(m, s):
        t = T(s); v = .01 * np.sin(2 * np.pi * 5.5 * t); e = np.minimum(1, (s - t) * 40)
        if voice == "flute": return (np.sin(2 * np.pi * hz(m) * t + 3 * v * 20) + .06 * noise(s)) * np.minimum(1, t * 25) * np.exp(-1.2 * t) * e
        if voice == "cow": return low(pulse(hz(m), t, .5) + pulse(hz(m) * 1.483, t, .5), 2) * .5 * np.exp(-9 * t) * e              # a cowbell with a tune
        if voice == "saucer": return np.sin(2 * np.pi * hz(m) * t - 9 * np.exp(-7 * t) + 5 * np.sin(2 * np.pi * 6.2 * t) * np.minimum(1, t * 3)) * np.minimum(1, t * 14) * np.minimum(1, (s - t) * 9) * 1.2
        if voice == "bell": return np.sin(2 * np.pi * hz(m) * t + 2 * np.exp(-6 * t) * np.sin(2 * np.pi * hz(m) * 3.01 * t)) * np.exp(-3.5 * t) * e
        if voice == "saw": return low(saw(hz(m), t + v / hz(m), 9) * .7, 2) * np.exp(-1.6 * t) * e
        return low(pulse(1, t * hz(m) + v, .35), 3) * np.exp(-2.4 * t) * e
    for bar in range(bars):
        b, r, part, fill = bar * 16, key + roots[bar % len(roots)], bar * 4 // bars, bar % 8 == 7
        for s in range(16):
            if kick[bar % len(kick)][s] == "x": put(b + s, K, .9)
            if snare[s] == "x" or (fill and s > 12): put(b + s, S, .42)
            if snare[s] == "o": put(b + s, S, .13)
            if hat[s] != ".": put(b + s, H, .32 if hat[s] == "x" else .17)
            if chords[s] == "x" and part > 0: put(b + s, chord_note([r + 24, r + (27 if roots[bar % len(roots)] in (0, 5, 7) else 28), r + 31], .5 if chord in ("organ", "piano") else .22), .2)
        for s, o, l in bass: put(b + s, low_note(r + o, l * step / R), .34)
        if part in (1, 3) or (part == 2 and bar % 2 and busy > .7):
            for s, m, l in tune[bar % len(tune)]: put(b + s, lead_note(key + 36 + m, l * step / R), .16); put(b + s + 3, lead_note(key + 36 + m, l * step / R), .05)
    mix[:R * 3] += mix[n:n + R * 3]                    # the last notes ring into the beginning: a loop
    return np.tanh(mix[:n] * .85) * 29000

FUNK = [(0, 0, 2.2), (3, 12, .8), (4, 0, .8), (6, 10, 1.4), (8, 0, 1), (10, 7, 1.2), (13, 10, .8), (14, 12, 1.2)]
DRIVE = [(s, 12 if s % 8 == 6 else 0, 1.6) for s in range(0, 16, 2)]
RUN = [(s, (0, 0, 12, 0, 0, 12, 0, 10)[s // 2], 1) for s in range(0, 16, 2)] + [(15, 12, .8)]
WALK = [(0, 0, 3.5), (4, 3, 3.5), (8, 7, 3.5), (12, 10, 3.5)]
BOSSA = [(0, 0, 3), (3, 7, 1), (4, 7, 3.5), (8, 0, 3), (11, 7, 1), (12, 7, 3.5)]
SLOW = [(0, 0, 5), (6, 0, 1.5), (8, 7, 3), (13, 10, 2)]
PIECES = [
    dict(seed=1, bpm=126, bars=24, key=40, roots=[0, 0, 3, 5, 0, 0, 7, 5], kick=["x..x..x...x.....", "x..x..x..x..x..."], snare="....x..o....x..o", hat="x.o.x.o.x.o.x.oo", bass=FUNK, chord="brass", chords="..x..x....x..x..", voice="square",
         tune=[[(0, 7, 2), (2, 10, 2), (4, 12, 5), (10, 10, 2), (12, 7, 3)], [(0, 5, 2), (3, 7, 4), (8, 3, 2), (10, 0, 5)], [(0, 7, 2), (2, 10, 2), (4, 12, 3), (8, 15, 5), (13, 12, 3)], [(2, 10, 2), (4, 7, 3), (8, 5, 2), (10, 3, 2), (12, 0, 4)]]),
    dict(seed=2, bpm=112, bars=24, key=38, roots=[0, 0, 3, 5, 0, 0, 8, 7], kick=["x..x......x.....", "x......x..x....."], snare="....x..o....x...", hat="x.o.x.o.x.o.x.o.", bass=FUNK, chord="clav", chords="..x..x...x..x..x", voice="square",
         tune=[[(0, 0, 3), (4, 3, 2), (6, 5, 5), (12, 3, 2), (14, 0, 2)], [(2, -2, 2), (4, 0, 6), (11, -5, 2), (13, -2, 3)], [(0, 3, 3), (3, 5, 3), (6, 7, 6), (13, 5, 3)], [(0, 5, 2), (2, 3, 2), (4, 0, 4), (9, -2, 2), (11, 0, 5)]]),
    dict(seed=3, bpm=138, bars=28, key=40, roots=[0, 0, 0, 3, 0, 0, 5, 7], kick=["x...x...x...x...", "x...x...x.x.x..."], snare="....x..o.o..x..o", hat="oox.oox.oox.oox.", bass=RUN, chord="guitar", chords="x..x..x.x..x..x.", voice="saw",
         tune=[[(0, 12, 1.5), (2, 12, 1.5), (4, 15, 1.5), (6, 12, 1.5), (8, 10, 3), (12, 7, 3)], [(0, 12, 1.5), (2, 12, 1.5), (4, 10, 1.5), (6, 7, 1.5), (8, 5, 6)]]),
    dict(seed=4, bpm=172, bars=36, key=41, roots=[0, 0, 3, 3, 5, 5, 7, 3], kick=["x.........x.....", "x..x......x....."], snare="....x..o.o..x...", hat="x.x.x.x.x.x.x.x.", bass=[(0, 0, 5), (6, 0, 3), (10, 12, 2), (12, 10, 3)], chord="guitar", chords="x.....x...x.....", voice="square",
         tune=[[(0, 12, 3), (4, 10, 3), (8, 7, 7)], [(0, 5, 3), (4, 7, 3), (8, 3, 7)], [(0, 12, 3), (4, 15, 3), (8, 17, 7)], [(0, 15, 3), (4, 12, 3), (8, 10, 7)]]),
    dict(seed=5, bpm=132, bars=28, key=36, roots=[0, 0, 0, 0, 1, 1, 0, 0], kick=["x...x...x...x..."], snare="....o..o....x...", hat="xoxoxoxoxoxoxoxo", bass=DRIVE, chord="clav", chords="...x..x....x..x.", voice="bell", busy=.5,
         tune=[[(0, 12, 2), (4, 13, 2), (8, 12, 2), (12, 7, 2)], [(0, 12, 2), (4, 13, 2), (8, 15, 2), (12, 13, 2)]]),
    dict(seed=6, bpm=155, bars=32, key=38, roots=[0, 8, 3, 10, 0, 8, 5, 7], kick=["x...x...x...x..."], snare="....x.......x..o", hat="..x...x...x...x.", bass=[(s, 12 if s % 4 == 2 else 0, 1.7) for s in range(0, 16, 2)], chord="brass", chords="x..x..x...x..x..", voice="saw",
         tune=[[(0, 12, 3), (3, 14, 3), (6, 15, 2), (8, 19, 6)], [(0, 17, 3), (3, 15, 3), (6, 14, 2), (8, 12, 6)], [(0, 15, 3), (3, 14, 3), (6, 12, 2), (8, 10, 6)], [(0, 12, 3), (3, 10, 3), (6, 7, 2), (8, 12, 7)]]),
    dict(seed=7, bpm=140, bars=28, key=43, roots=[0, 0, 0, 0, 5, 5, 3, 7], kick=["x..x..x...x..x..", "x.x...x..xx....."], snare="....x..o.o..x.oo", hat="xooxooxoxooxooxo", bass=RUN, chord="brass", chords="x.x......x.x....", voice="square",
         tune=[[(0, 0, 1), (1, 3, 1), (2, 6, 1), (3, 7, 4), (9, 10, 2), (11, 7, 4)], [(0, 0, 1), (1, 3, 1), (2, 6, 1), (3, 7, 2), (6, 12, 6)]]),
    dict(seed=8, bpm=118, bars=24, key=41, roots=[0, 9, 2, 7, 0, 9, 5, 7], kick=["x..x....x..x...."], snare="..o..o....o..o..", hat="x.xox.xox.xox.xo", bass=BOSSA, chord="piano", chords="x..x..x...x..x..", voice="flute",
         tune=[[(0, 4, 3), (4, 7, 3), (8, 11, 7)], [(0, 9, 3), (4, 7, 3), (8, 4, 7)], [(0, 5, 3), (4, 9, 3), (8, 12, 5), (14, 11, 2)], [(0, 9, 5), (6, 7, 9)]]),
    dict(seed=9, bpm=84, bars=16, key=36, roots=[0, 9, 2, 7], kick=["x......x..x....."], snare="....x.......x...", hat="x.o.x.o.x.o.x.o.", bass=SLOW, chord="piano", chords="x.....x...x.....", voice="bell", busy=.5, swing=.3,
         tune=[[(2, 16, 3), (6, 19, 3), (10, 17, 5)], [(2, 16, 3), (6, 12, 8)], [(2, 14, 3), (6, 17, 3), (10, 16, 5)], [(2, 14, 3), (6, 11, 8)]]),
    dict(seed=10, bpm=92, bars=20, key=38, roots=[0, 8, 3, 10], kick=["x......x..x.....", "x..x......x....."], snare="....x..o....x...", hat="x.oox.o.x.oox.o.", bass=SLOW, chord="organ", chords="x.....x.........", voice="flute", busy=.5, swing=.2,
         tune=[[(0, 7, 6), (7, 10, 3), (10, 12, 6)], [(2, 8, 4), (7, 7, 3), (10, 3, 6)], [(0, 7, 6), (7, 5, 3), (10, 3, 6)], [(2, 2, 4), (7, 5, 3), (10, 2, 6)]]),
    dict(seed=11, bpm=120, bars=28, key=37, roots=[0, 0, 8, 8, 3, 3, 10, 7], kick=["x...x...x...x.x.", "x...x..xx...x..."], snare="....x.......x..o", hat="x.xxx.xxx.xxxoxo", bass=[(0, 0, 2.5), (3, 0, 2.5), (6, 12, 1.5), (8, 0, 2.5), (11, 0, 1.5), (14, 10, 1.5)], chord="organ", chords="x.......x.......", voice="cow",
         tune=[[(0, 12, 2), (3, 12, 2), (6, 15, 2), (8, 19, 2), (11, 17, 2), (14, 15, 2)], [(0, 12, 2), (3, 12, 2), (6, 10, 2), (8, 7, 2), (11, 10, 3)], [(0, 20, 2), (3, 19, 2), (6, 15, 2), (8, 12, 2), (11, 15, 2), (14, 12, 2)], [(0, 14, 2), (3, 15, 2), (6, 14, 2), (8, 10, 4)]]),
    dict(seed=12, bpm=164, bars=36, key=40, roots=[0, 0, 0, 0, 3, 3, 5, 6], kick=["x.x...x.x.x...x.", "x.x...x.x.xx..x."], snare="....x.......x.xo", hat="x.x.x.x.x.x.x.x.", bass=[(s, 0, 1) for s in range(0, 14)] + [(14, 10, 1), (15, 11, 1)], chord="guitar", chords="x..x..x...x.x...", voice="saw",
         tune=[[(0, 12, 2), (2, 15, 2), (4, 17, 2), (6, 18, 2), (8, 17, 2), (10, 15, 2), (12, 12, 4)], [(0, 12, 2), (2, 15, 2), (4, 17, 4), (8, 22, 7)]]),
    dict(seed=13, bpm=150, bars=32, key=42, roots=[0, 0, 5, 5, 8, 8, 7, 7], kick=["x...x...x...x...", "x..x..x.x...x.x."], snare="..o.x..o..o.x.oo", hat="..x...x...x...xx", bass=[(0, 0, 1.8), (2, 7, 1.8), (4, 12, 1.8), (6, 7, 1.8), (8, 0, 1.8), (10, 7, 1.8), (12, 12, 1.8), (14, 16, 1.5)], chord="brass", chords="..x...x...x...x.", voice="square",
         tune=[[(0, 0, 1.5), (2, 4, 1.5), (4, 7, 1.5), (6, 12, 1.5), (8, 16, 3), (12, 19, 3)], [(0, 24, 1.5), (2, 19, 1.5), (4, 16, 1.5), (6, 12, 1.5), (8, 7, 6)], [(0, 5, 1.5), (2, 9, 1.5), (4, 12, 1.5), (6, 17, 1.5), (8, 21, 6)], [(0, 24, 3), (4, 21, 3), (8, 17, 3), (12, 12, 3)]]),
    dict(seed=14, bpm=108, bars=20, key=38, roots=[0, 1, 0, 6, 0, 1, 8, 7], kick=["x.....x...x.....", "x..x......x..x.."], snare="....x.......x..o", hat="x..ox..ox..ox.oo", bass=[(0, 0, 5), (6, 1, 1.5), (8, 0, 3), (12, 6, 3)], chord="organ", chords="x...........x...", voice="saucer",
         tune=[[(0, 12, 7), (8, 15, 7)], [(0, 13, 5), (6, 18, 9)], [(0, 19, 7), (8, 18, 3), (12, 15, 3)], [(0, 13, 14)]])]

# ------------------------------------------------------------ files
NEXT = np.clip(np.arange(24577)[:, None] * FACTOR[:8] >> 8, 127, 24576)          # step size and code -> next step size
def lead(v0, s0, value, step, n=64, width=500):
    """codes that take a decoder from one state to another: the step size exactly, the value as near as possible"""
    can = [np.zeros(24577, bool)]; can[0][step] = True                              # can[k]: gets there in k codes
    for k in range(n): can.append(can[-1][NEXT].any(1))
    v, s = np.array([v0]), np.array([s0]); back = []; c = np.arange(16)[:, None]; sign = np.where(c & 8, -1, 1)
    for i in range(n):
        q = (2 * (c & 7) + 1) * s >> 3; nv = np.clip(v + sign * q, -32768, 32767).ravel(); ns = NEXT[s, c & 7].ravel()
        cost = np.abs(nv - value) / step + .3 * np.abs(np.log(ns / step)) * (i < n - 1) + np.where(can[n - 1 - i][ns], 0, 1e9)
        _, one = np.unique(nv.astype(np.int64) * 65536 + ns, return_index=True); best = one[np.argsort(cost[one], kind="stable")[:width]]
        best = best[cost[best] < 1e8]; assert len(best), "no way to this step size"
        back.append((best // len(v), best % len(v))); v, s = nv[best], ns[best]
    k, codes = 0, []
    for code, prev in reversed(back): codes.append(int(code[k])); k = prev[k]
    codes.reverse(); return bytes(codes[i] | codes[i + 1] << 4 for i in range(0, n, 2))
def write(path, x, rate):
    x = np.clip(x, -32767, 32767).astype(int); x = x[:max(len(x) // 4096 * 4096, 4096)]
    factor = (230, 230, 230, 230, 307, 409, 512, 614); o = bytearray(); sig, st, hold, table = 0, 127, None, []
    for v in x.tolist():
        if hold is None and len(o) % CHUNK == 0: table.append((sig, st))
        d = v - sig; c = min(7, abs(d) * 4 // st); q = (2 * c + 1) * st >> 3
        sig = max(-32768, sig - q) if d < 0 else min(32767, sig + q); st = max(127, min(24576, st * factor[c] >> 8)); c |= 8 * (d < 0)
        if hold is None: hold = c
        else: o.append(hold | c << 4); hold = None
    table.append((sig, st))                             # and the end
    h = b"DDM1" + struct.pack("<III", rate, len(o), len(table) - 1) + bytes(16) + lead(*table[-1], *table[0]) + b"".join(lead(0, 127, *s) for s in table[:-1]); assert len(h) <= HEAD
    open(path + ".new", "wb").write(h.ljust(HEAD, b"\0") + o); os.replace(path + ".new", path)
def job(a):
    k, src, path = a
    if src:
        # ten minutes at most; the same loudness for all; a short rest before it starts again
        p = subprocess.run(["ffmpeg", "-v", "error", "-i", src, "-t", "600", "-af", "loudnorm=I=-14:TP=-1.5,apad=pad_dur=0.4", "-ac", "1", "-ar", "44100", "-f", "s16le", "-"], stdout=subprocess.PIPE)
        if p.returncode or len(p.stdout) < 44100: return "%s cannot be read" % src
        write(path, np.frombuffer(p.stdout, "<i2").astype(float), 44100)
    else: write(path, song(**PIECES[k]), R)
def pick(files):
    found = [None] * len(TITLES); plain = lambda s: re.sub(r"[^a-z0-9]", "", s.lower())
    for f in files:
        k = next((k for k, t in enumerate(TITLES) if any(s in plain(f) for s in t)), None); m = re.match(r"0*(\d+)(?!\d)", f)
        if k is None and m and 1 <= int(m[1]) <= len(TITLES): k = int(m[1]) - 1
        if k is None: print("music: no song of the game is called like", f)
        elif found[k]: print("music: %s is not used, %s comes first" % (f, found[k]))
        else: found[k] = f
    return found

if __name__ == "__main__":
    src, out = sys.argv[1:3]; os.makedirs(out, exist_ok=True); stamp = os.path.join(out, "music.stamp")
    files = sorted(f for f in (os.listdir(src) if os.path.isdir(src) else []) if f.lower().endswith((".wav", ".mp3", ".flac", ".ogg", ".m4a")))
    old = open(stamp).read().splitlines() if os.path.exists(stamp) else []; now, todo = [], []; me = hashlib.md5(open(__file__, "rb").read()).hexdigest()
    for k, f in enumerate(pick(files)):
        path = os.path.join(out, "MUS%02d.BIN" % k); p = os.path.join(src, f) if f else None
        now.append("%s %s %s" % (me, f or "built in", "%d %d" % (os.path.getsize(p), os.path.getmtime(p)) if f else ""))
        if len(old) <= k or old[k] != now[k] or not os.path.exists(path): todo.append((k, p, path))
    if todo:
        with multiprocessing.Pool(min(4, os.cpu_count() or 1)) as pool: bad = [b for b in pool.map(job, todo, 1) if b]
        if bad: sys.exit("\n".join(bad))
        open(stamp, "w").write("\n".join(now))
        print("music: %d songs written, %d of them recordings" % (len(todo), sum(1 for t in todo if t[1])))
