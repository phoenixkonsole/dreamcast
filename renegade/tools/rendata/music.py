"""Music for the menu and the match as 4 bit ADPCM; the demo has none.

Three pieces are made here, from nothing but numbers. Recordings in a folder "Music" next to the files of
the demo (mp3, ogg, flac, wav) replace them: with "menu" or "options" in the name for the menu, the others for
the match, in the order of their names.

music.dat: "RENM", number, bytes, rate; per piece offset, bytes, rate, 1 for the menu; then the pieces.
Every piece ends in silence: the decoder of the chip goes on with what it has when the next one starts."""
import os
import struct

import numpy as np

RATE, ROOM = 32000, 6 << 20                 # the console has about 10 MB left
OWN = 22050                                 # of recordings: they are longer
KINDS = (".mp3", ".ogg", ".flac", ".wav")


def seconds(s):
    return np.arange(int(RATE * s)) / RATE


def band(x, low, high):
    """without what is below low or above high, with soft edges"""
    f = np.fft.rfftfreq(len(x), 1 / RATE)
    gain = 1 / np.sqrt(1 + (f / high) ** 6)
    if low:
        gain *= 1 / np.sqrt(1 + (low / np.maximum(f, 1e-3)) ** 6)
    return np.fft.irfft(np.fft.rfft(x) * gain, len(x))


def brighter(x):
    """less below 150 Hz, more above 1 kHz: for the loudspeakers of a television"""
    f = np.fft.rfftfreq(len(x), 1 / RATE)
    low, high = 1 / (1 + (f / 150) ** 2), (f / 1800) ** 2 / (1 + (f / 1800) ** 2)
    return np.fft.irfft(np.fft.rfft(x) * (1 - .55 * low + 2.4 * high), len(x))


def hertz(note):
    return 440 * 2 ** ((note - 69) / 12)


def saw(f, t, phase=0.0):
    """without the overtones the rate cannot hold"""
    return sum(np.sin(2 * np.pi * k * (f * t + phase)) / k for k in range(1, max(2, min(40, int(RATE * .42 / f)))))


class Kit:
    def __init__(self, seed):
        self.noise = np.random.default_rng(seed)
        self.made = {}
        t = seconds(.32)
        self.kick = np.tanh(2.2 * np.sin(2 * np.pi * (46 * t + 6.5 * (1 - np.exp(-30 * t)))) * np.exp(-9 * t)) + .5 * self.hiss(.32, 1500, 7000) * np.exp(-300 * t)
        t = seconds(.45)
        body = np.sin(2 * np.pi * (185 * t + 1.6 * (1 - np.exp(-40 * t)))) * np.exp(-19 * t)
        room = self.hiss(.45, 500, 6500) * np.where(t < .2, np.exp(-7 * t), .25 * np.exp(-40 * (t - .2)))        # a gate closes
        self.snare = np.tanh(1.7 * (body + .9 * room))
        t = seconds(.06)
        self.hat = self.hiss(.06, 7000, 14000) * np.exp(-75 * t)
        t = seconds(.3)
        self.open = self.hiss(.3, 6500, 14000) * np.exp(-13 * t)
        t = seconds(1.6)
        self.crash = self.hiss(1.6, 3000, 13000) * np.exp(-3 * t)
        t = seconds(.5)                                      # a blow on sheet metal
        self.metal = sum(np.sin(2 * np.pi * f * t + 3 * np.sin(2 * np.pi * f * .37 * t)) * np.exp(-d * t) for f, d in ((311, 9), (547, 12), (893, 15), (1471, 21))) / 2.5

    def hiss(self, s, low, high):
        x = band(self.noise.normal(0, 1, int(RATE * s)), low, high)
        return x / np.abs(x).max()

    def note(self, kind, note, s):
        key = kind, note, round(s, 4)
        if key not in self.made:
            self.made[key] = getattr(self, kind)(hertz(note), s)
        return self.made[key]

    def guitar(self, f, s, damped=False):
        """two players, a fifth and an octave, a loud amplifier and its box"""
        t = seconds(s)
        out = 0
        for k, off in enumerate((1.0, 1.004)):
            x = saw(f * off, t, .13 * k) + .9 * saw(f * 1.4983 * off, t, .3 + .2 * k) + .5 * saw(f * 2 * off, t, .6)
            x = x * (np.exp(-13 * t) if damped else np.exp(-1.1 * t))
            out = out + np.tanh(6 * band(x, 110, 5000))
        out = band(out, 95, 900 if damped else 4300) * (1.5 if damped else 1) + (.35 * band(out, 900, 3000) if damped else 0)
        return out * .5 * np.minimum(1, t * 400) * np.minimum(1, (s - t) * 90)

    def mute(self, f, s):
        return self.guitar(f, s, True)

    def bass(self, f, s):
        t = seconds(s)
        return (np.tanh(2.5 * band(saw(f, t), 0, 700)) * .7 + .5 * np.sin(2 * np.pi * f * t)) * np.exp(-1.5 * t) * np.minimum(1, t * 300) * np.minimum(1, (s - t) * 80)

    def pulse(self, f, s):
        t = seconds(s)
        x = saw(f, t) - saw(f, t, .27)
        return band(x, 200, 2600) * np.exp(-7 * t) * np.minimum(1, t * 500) * np.minimum(1, (s - t) * 100)

    def pad(self, f, s):
        t = seconds(s)
        x = sum(saw(f * d, t, p) for d, p in ((.995, 0), (1, .4), (1.006, .7)))
        return band(x, 120, 1300) * .4 * np.minimum(1, t * 1.6) * np.minimum(1, (s - t) * 2.5)

    def lead(self, f, s):
        t = seconds(s)
        shake = .004 * np.sin(2 * np.pi * 5.3 * t) * np.minimum(1, t * 3)
        return band(np.tanh(3 * saw(f, t + shake / 5)), 300, 3400) * .5 * np.exp(-.8 * t) * np.minimum(1, t * 120) * np.minimum(1, (s - t) * 40)


# a bar has 16 steps. Riffs: step, half tones above the key, length in steps, "m" for a damped string
MARCH = [(0, 0, 2, "m"), (2, 0, 1, "m"), (3, 0, 3, ""), (6, 0, 1, "m"), (7, 0, 1, "m"), (8, 3, 2, ""), (10, 0, 2, "m"), (12, 1, 4, "")]
MARCH_END = [(0, 0, 2, "m"), (2, 0, 1, "m"), (3, 0, 3, ""), (6, 0, 1, "m"), (7, 0, 1, "m"), (8, 6, 3, ""), (11, 5, 2, ""), (13, 3, 3, "")]
PUSH = [(s, 0, 1, "m") for s in (0, 1, 3, 4, 6, 7, 9, 10)] + [(12, 3, 2, ""), (14, 5, 2, "")]
PUSH_END = [(s, 0, 1, "m") for s in (0, 1, 3, 4, 6, 7)] + [(8, 7, 3, ""), (11, 6, 3, ""), (14, 3, 2, "")]
WIDE = [(0, 0, 14, "")]
SLOW = [(0, 0, 6, ""), (8, 0, 1, "m"), (10, 0, 1, "m"), (12, 1, 4, "")]
SLOW_END = [(0, 0, 6, ""), (8, 5, 4, ""), (12, 3, 4, "")]

# parts: bars, roots of the bars, riffs, drums (kick, snare, hats), and which of pad, pulse, lead play
PIECES = (
    dict(name="menu", menu=1, seed=11, tempo=92, key=40, parts=(
        (4, (0, 0, -4, -2), None, ("x.........x.....", "................", "................"), "pad pulse"),
        (8, (0, 0, -4, -2), (SLOW, SLOW_END), ("x.....x...x.....", "....x.......x...", "x.x.x.x.x.x.x.o."), "pad pulse"),
        (4, (3, -2, -4, -2), None, ("x...............", "............x...", "x...x...x...x..."), "pad lead"),
        (8, (0, 0, -4, 1), (SLOW, SLOW_END), ("x..x..x...x..x..", "....x.......x...", "x.x.x.x.x.x.x.o."), "pad pulse lead"))),
    dict(name="siege", menu=0, seed=12, tempo=108, key=40, parts=(
        (4, (0, 0, 0, 0), None, ("x.......x.......", "....m.......m...", "x.x.x.x.x.x.x.x."), "pulse"),
        (8, (0, 0, 0, 0), (MARCH, MARCH, MARCH, MARCH_END), ("x..x..x...x.....", "....x.......x...", "x.x.x.x.x.x.x.o."), "pulse"),
        (8, (3, 5, 0, 0), (WIDE, WIDE, MARCH, MARCH_END), ("x..x......x..x..", "....x.......x...", "o...o...o...o..."), "pad lead"),
        (4, (0, 0, 0, 0), None, ("x.......x..x....", "....m..m....m.m.", "xxxxxxxxxxxxxxxx"), "pad pulse"),
        (8, (0, 0, 0, 0), (MARCH, MARCH, MARCH, MARCH_END), ("x.xx..x...x..x..", "....x..m....x..m", "x.x.x.x.x.x.x.o."), "pulse"),
        (8, (-4, -2, 0, 3), (WIDE, WIDE, MARCH, MARCH_END), ("x..x..x...x..x..", "....x.......x...", "o...o...o...o..."), "pad lead pulse"))),
    dict(name="assault", menu=0, seed=13, tempo=134, key=38, parts=(
        (4, (0, 0, 0, 0), (PUSH, PUSH, PUSH, PUSH_END), ("x...............", "................", "x...x...x...x..."), ""),
        (8, (0, 0, 0, 0), (PUSH, PUSH, PUSH, PUSH_END), ("x..x..x...x.....", "....x.......x...", "x.x.x.x.x.x.x.x."), "pulse"),
        (8, (-4, -2, 0, 0), (WIDE, WIDE, PUSH, PUSH_END), ("x.x...x.x.x...x.", "....x.......x...", "o...o...o...o..."), "pad lead"),
        (8, (0, 0, 0, 0), (PUSH, PUSH, PUSH, PUSH_END), ("x..x..x...x..x..", "....x..m....x.m.", "x.x.x.x.x.x.x.o."), "pulse"),
        (4, (0, 0, -4, -2), None, ("x...x...x...x...", "............m...", "................"), "pad pulse"),
        (8, (-4, -2, 0, 3), (WIDE, WIDE, PUSH, PUSH_END), ("x.x...x.x.x...x.", "....x.......x..x", "o...o...o...o..."), "pad lead pulse"),
        (4, (0, 0, 0, 0), (PUSH, PUSH, PUSH, WIDE), ("x..x..x...x..x..", "....x..x....x.xx", "x.x.x.x.x.x.x.x."), "pulse"))),
)
TUNES = {"menu": [[(0, 12, 6), (6, 15, 2), (8, 14, 8)], [(0, 12, 4), (4, 10, 4), (8, 7, 8)]],
         "siege": [[(0, 12, 3), (3, 15, 3), (6, 17, 6), (12, 15, 4)], [(0, 14, 6), (6, 12, 2), (8, 10, 8)], [(0, 12, 3), (3, 10, 3), (6, 7, 10)], [(4, 7, 2), (6, 10, 2), (8, 12, 8)]],
         "assault": [[(0, 12, 6), (6, 14, 2), (8, 15, 6), (14, 14, 2)], [(0, 17, 6), (6, 15, 2), (8, 14, 8)], [(0, 12, 8), (8, 10, 4), (12, 7, 4)], [(0, 7, 4), (4, 10, 4), (8, 12, 8)]]}
STEPS = (0, 12, 7, 12, 3, 12, 7, 10)                         # of the pulse, in half tones


def piece(name, menu, seed, tempo, key, parts):
    kit, step = Kit(seed), RATE * 60 / tempo / 4
    bars = sum(p[0] for p in parts)
    mix, drums = np.zeros(int(step * 16 * bars) + 2 * RATE), np.zeros(int(step * 16 * bars) + 2 * RATE)

    def put(to, at, sound, loud):
        i = int(at * step)
        to[i:i + len(sound)] += sound[:len(to) - i] * loud
    bar = 0
    for count, roots, riffs, (kick, snare, hats), others in parts:
        put(drums, bar * 16, kit.crash, .22)
        for b in range(count):
            at, root = (bar + b) * 16, key + roots[b % len(roots)]
            last = b == count - 1
            for s in range(16):
                if kick[s] == "x":
                    put(drums, at + s, kit.kick, .8)
                if snare[s] == "x" or (last and s in (13, 14, 15) and riffs):
                    put(drums, at + s, kit.snare, .5 if snare[s] == "x" else .26)
                elif snare[s] == "m":
                    put(drums, at + s, kit.metal, .24)
                if hats[s] != ".":
                    put(drums, at + s, kit.open if hats[s] == "o" else kit.hat, .13 if s % 4 else .18)
                if "pulse" in others:
                    put(mix, at + s, kit.note("pulse", root + 24 + STEPS[(s + b * 16) % len(STEPS)], step * .95 / RATE), .13)
            for s, up, long, how in (riffs[b % len(riffs)] if riffs else ()):
                put(mix, at + s, kit.note("mute" if how else "guitar", root + up, long * step * .97 / RATE), .34)
                put(mix, at + s, kit.note("bass", root + up - 12, long * step * .95 / RATE), .4)
            if not riffs:
                put(mix, at, kit.note("bass", root - 12, 14 * step / RATE), .3)
            if "pad" in others:
                for up in (12, 19, 24):
                    put(mix, at, kit.note("pad", root + up, 16.5 * step / RATE), .12)
            if "lead" in others:
                for s, up, long in TUNES[name][b % len(TUNES[name])]:
                    for late, loud in ((0, .17), (3, .06), (6, .03)):
                        put(mix, at + s + late, kit.note("lead", key + 12 + up, long * step / RATE), loud)
        bar += count
    return np.tanh(1.6 * brighter(mix + drums))


def ending(sound, rate):
    """silence at the end, and no step at the start"""
    fade = int(rate * .02)
    sound = np.array(sound, float)
    sound[:fade] *= np.linspace(0, 1, fade)
    sound[-fade * 5:] *= np.linspace(1, 0, fade * 5)
    sound = np.concatenate([sound, np.zeros(rate // 4)])
    return np.concatenate([sound, np.zeros(-len(sound) % 64)])


def level(sound, to=4200):
    """all pieces equally loud, measured where they are not silent"""
    parts = sound[:len(sound) // 4000 * 4000].reshape(-1, 4000)
    power = (parts ** 2).mean(1)
    loud = np.sqrt(power[power > power.max() / 100].mean()) if power.max() > 0 else 1
    out = sound * (to / loud)
    return np.where(abs(out) > 20000, np.sign(out) * (20000 + 12000 * np.tanh((abs(out) - 20000) / 12000)), out)


def adpcm(sound):
    value, step, factor, out, hold = 0, 127, (230, 230, 230, 230, 307, 409, 512, 614), bytearray(), -1
    for s in np.clip(np.rint(sound), -32768, 32767).astype(int).tolist():
        d = s - value
        size = (d if d > 0 else -d) * 4 // step
        if size > 7:
            size = 7
        change = step * (2 * size + 1) >> 3
        if d < 0:
            value = value - change if value - change > -32768 else -32768
            code = size | 8
        else:
            value = value + change if value + change < 32767 else 32767
            code = size
        step = step * factor[size] >> 8
        step = 127 if step < 127 else 24576 if step > 24576 else step
        if hold < 0:
            hold = code
        else:
            out.append(hold | code << 4)
            hold = -1
    return bytes(out)


def own(folder):
    """recordings of the player: sound and rate, whether it is for the menu"""
    place = next((os.path.join(folder, n) for n in sorted(os.listdir(folder)) if n.lower() == "music" and os.path.isdir(os.path.join(folder, n))), None)
    names = sorted(n for n in os.listdir(place) if n.lower().endswith(KINDS)) if place else []
    out = []
    for n in names:
        try:
            import miniaudio
            with open(os.path.join(place, n), "rb") as f:
                s = miniaudio.decode(f.read(), miniaudio.SampleFormat.SIGNED16, 1, OWN)
            sound = np.frombuffer(s.samples, "<i2").astype(float)
        except Exception as e:              # one bad file does not spoil the disc
            print("music: %s cannot be read (%s)" % (n, e))
            continue
        if len(sound) > OWN:
            out.append((sound, int(any(w in n.lower() for w in ("menu", "options")))))
    return out


def write(folder, path, step=lambda part: None):
    pieces, left = [], ROOM
    for sound, menu in own(folder):
        most = left * 2 - OWN
        if most < OWN * 20:
            print("music: no room for more")
            break
        pieces.append((adpcm(ending(level(sound[:most]), OWN)), OWN, menu))
        left -= len(pieces[-1][0])
        step(.9 * (1 - left / ROOM))
    kinds = {p[2] for p in pieces}
    for i, p in enumerate(PIECES):
        if p["menu"] not in kinds:
            data = adpcm(ending(level(piece(**p)), RATE))
            if len(data) <= left:
                pieces.append((data, RATE, p["menu"]))
                left -= len(data)
        step((i + 1) / len(PIECES))
    table, body = b"", b""
    for data, rate, menu in pieces:
        table += struct.pack("<4I", len(body), len(data), rate, menu)
        body += data + bytes(-len(data) % 32)
    with open(path, "wb") as f:
        f.write(struct.pack("<4s3I", b"RENM", len(pieces), len(body), RATE) + table + body)
    print(f"music: {len(pieces)} pieces, {len(body)} bytes")
