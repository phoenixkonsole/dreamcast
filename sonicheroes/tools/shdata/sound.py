"""Music (.adx) and sounds (.pac). (c) 2026 Pascal Papara, GPL v3.

.adx, high end first: u16 0x8000, u16 place of the sound - 4, u8 kind 3, u8 bytes of a frame 18, u8 bits 4, u8 channels, u32 rate, u32 samples,
u16 lowest frequency, u8 version, u8 locked; version 3: u32 how often it goes back (0: never), u32 kind, u32 first sample again, u32, u32 the one after
the last; frames of 32 samples, one channel after the other: u16 scale, 32 differences.
.pac: u32 sounds, place of the list, bytes, place of the sounds; list of 16 bytes: u8 bank, number, 2 flags, u32 place;
a sound: WAVEFORMATEX in 28 bytes, u32 bytes, then as many bytes.

MUSICn.SHA: SHA2, u32 rate, u32 bytes, u32 channels, u32 byte from which it goes on after the end (0xffffffff: it ends), 3 x 0; then Yamaha's ADPCM;
of two channels each byte holds the left one in the high half and the right one in the low half.
name.SHA: SHA1, u32 sounds, u32 bytes, 0; each: u32 place, u32 samples, u16 rate, u16 channels, u16 number, u8 x 2 the
flags of the original (what they mean is not known); then the sounds, the right half of one starts at the next multiple of 32.
TEAM.SHS, TEAM1.SHS to TEAM3.SHS, the few that are heard while one plays: SHS1, u32 sounds, u32 bytes, 0; each as PICKED, then 10 voices of the fast one, the one who flies and the strong one: u32 place, u16 samples (0: there is none), u16 rate, u8 how loud (255: as it is), 7 x 0; then the sounds.
Which sound of which bank a number stands for is in se_*_tbl.bin, 12 bytes each: u16 number, u8 bank, u8 sound (255: none), i8 louder, ...
The sound chip plays at most 65534 samples at once: longer ones have to be streamed, like music."""
import math
import struct

import numpy as np

STEPS = [230, 230, 230, 230, 307, 409, 512, 614]


def adx(data):
    """rate, samples (n, channels)"""
    mark, start, kind, size, bits, channels, rate, count, lowest = struct.unpack_from(">HH4BIIH", data)
    if mark != 0x8000 or (kind, size, bits) != (3, 18, 4) or not channels or not rate:
        raise ValueError("unknown kind of music")
    if data[19]:
        raise ValueError("this music is locked")
    z = math.cos(2 * math.pi * lowest / rate)
    a, b = math.sqrt(2) - z, math.sqrt(2) - 1
    c = (a - math.sqrt((a + b) * (a - b))) / b
    c1, c2 = int(c * 8192) / 4096, -int(c * c * 4096) / 4096
    n = min((count + 31) // 32, (len(data) - start - 4) // (18 * channels))
    f = np.frombuffer(data, "u1", n * channels * 18, start + 4).reshape(n, channels, 18)
    scale = (f[..., 0].astype(int) << 8 | f[..., 1]) + 1
    d = np.stack((f[..., 2:] >> 4, f[..., 2:] & 15), -1).reshape(n, channels, 32).astype(int)
    d = np.where(d > 7, d - 16, d) * scale[..., None]
    # each sample is its difference + c1 * the one before + c2 * the one before that: a frame at a time
    one = np.zeros(34)
    one[2] = 1
    for i in range(3, 34):
        one[i] = c1 * one[i - 1] + c2 * one[i - 2]
    answer = one[2:]
    own = np.zeros((32, 32))
    for i in range(32):
        own[i, :i + 1] = answer[:i + 1][::-1]
    before = np.stack((c1 * answer + c2 * np.concatenate(([0], answer[:-1])), c2 * answer), 1)
    out = d @ own.T
    for ch in range(channels):
        new, last = out[:, ch, [31, 30]].tolist(), (0., 0.)
        (p, q), (r, s) = before[31].tolist(), before[30].tolist()
        past = np.empty((n, 2))
        for i, (x, y) in enumerate(new):
            past[i] = last
            last = max(-32768, min(32767, x + p * last[0] + q * last[1])), max(-32768, min(32767, y + r * last[0] + s * last[1]))
        out[:, ch] += past @ before.T
    return rate, np.clip(out.transpose(0, 2, 1).reshape(-1, channels)[:count], -32768, 32767)


def adx_loop(data):
    """the first sample again, and the one after the last; None: it ends"""
    if data[18] != 3 or struct.unpack_from(">H", data, 2)[0] < 0x28 or not struct.unpack_from(">H", data, 22)[0]:
        return None
    first, _, last = struct.unpack_from(">3I", data, 28)
    count, = struct.unpack_from(">I", data, 12)
    return (first, last) if first + 64 < last <= count else None


def codes(sound, watch=()):
    """Yamaha's ADPCM, a byte for each sample. watch: what the chip knows before these samples, its value and its step, is put into this dictionary"""
    out, value, step = bytearray(), 0, 127
    for k, x in enumerate(np.clip(np.rint(sound), -32768, 32767).astype(int).tolist()):
        if k in watch:
            watch[k] = value, step
        d = x - value
        size = min(abs(d) * 4 // step, 7, (32767 * 8 // step - 1) // 2)
        change = step * (2 * size + 1) >> 3
        value = max(value - change, -32768) if d < 0 else min(value + change, 32767)
        step = min(max(step * STEPS[size] >> 8, 127), 24576)
        out.append(size | (8 if d < 0 else 0))
    return bytes(out)


TAIL = 256


def _calm(sound, start, span, step, count=12):
    """how many samples after the start it is calm: there the chip takes small steps, and it is easy to come back to"""
    loud = np.abs(np.diff(sound[start - 1:start + span], axis=0)).max(1)
    loud = np.max(np.lib.stride_tricks.sliding_window_view(loud, 65), 1)[::step]       # up to 64 samples later
    out = []
    for k in np.argsort(loud, kind="stable"):
        if all(abs(k - o) * step >= TAIL for o in out):
            out.append(int(k))
            if len(out) == count:
                break
    return [k * step + 64 // step * step for k in out]


def _landing(tail, start, goal, wide=6000):
    """how bad, codes for the tail that end with just the value and the step of the goal; of all ways the ones nearest to the sound are followed"""
    value, step, cost = np.array([start[0]]), np.array([start[1]]), np.zeros(1)
    code, steps, trace = np.arange(16), np.array(STEPS), []
    for i, x in enumerate(tail):
        size, left = code & 7, len(tail) - 1 - i
        change = step[:, None] * (2 * size + 1) >> 3
        v = np.clip(value[:, None] + np.where(code & 8, -change, change), -32768, 32767).ravel()
        s = np.clip(step[:, None] * steps[size] >> 8, 127, 24576).ravel()
        c = (cost[:, None] + (v.reshape(-1, 16) - x) ** 2).ravel()
        order = c + np.log2(s / goal[1]) ** 2 * 1e7 / (1 + left) if left < 24 else c
        order = np.argsort(order, kind="stable")[:4 * wide]
        order = order[np.sort(np.unique(s[order].astype(np.int64) << 20 | v[order] + 32768 >> 3, return_index=True)[1])]
        near = order[np.sort(np.unique(s[order], return_index=True)[1])][:wide // 2]       # of each step the best one, so that there is a choice at the end
        order = np.unique(np.concatenate((near, order[:wide // 2])))
        trace.append(order)
        value, step, cost = v[order], s[order], c[order]
    at = int(np.argmin(cost + 1e5 * (value - goal[0]) ** 2 + 1e7 * (step - goal[1]) ** 2))
    bad = abs(int(value[at]) - goal[0]) + 4 * abs(int(step[at]) - goal[1])
    out = bytearray()
    for order in trace[::-1]:
        out.append(int(order[at]) & 15)
        at = int(order[at]) >> 4
    return bad, bytes(out[::-1])


def adpcm(sound):
    """for the sound chip, low half first"""
    c = np.frombuffer(codes(sound[:len(sound) // 2 * 2]), "u1").reshape(-1, 2)
    return (c[:, 0] | c[:, 1] << 4).astype("u1").tobytes()


def music_channel(data, channel):
    """rate, codes of the left (0) or right one, ways to go back: {(sample again, samples): (how bad, codes of the end)}; None: there is no right one"""
    rate, sound = adx(data)
    if channel >= sound.shape[1]:
        return None
    loop = adx_loop(data)
    one = sound[:, channel]
    if not loop:
        return rate, codes(np.concatenate((one, np.zeros(-len(one) % 64)))), {}
    step = 3 - sound.shape[1]                           # of one channel two samples share a byte
    start = loop[0] // step * step
    end = start + (loop[1] - loop[0]) // step * step
    span = min(2 * rate, end - start - TAIL)
    whole = np.concatenate((one[:end], one[start:start + span]))      # what is heard anyway: so it can go back a little later
    calm = _calm(sound, start, span - 64, step)
    watch = dict.fromkeys([start + k for k in calm] + [end + k - TAIL for k in calm])
    code, ways = codes(whole, watch), {}
    for k in calm:
        there, at = watch[start + k], end + k - TAIL
        tail = whole[at:at + TAIL].copy()
        tail[-32:] += (there[0] - tail[-1]) * np.arange(1, 33) / 32
        ways[start + k, end + k] = _landing(np.clip(tail, -32768, 32767), watch[at], there)
    return rate, code, ways


def music_file(left, right):
    rate, c, ways = left
    again, bodies = None, [c] + ([right[1]] if right else [])
    if ways:
        again, end = min(ways, key=lambda k: max(w[2][k][0] for w in (left, right) if w))
        bodies = [w[1][:end - TAIL] + w[2][again, end][1] for w in (left, right) if w]
    c = [np.frombuffer(b, "u1") for b in bodies]
    if right:
        body, each = c[0] << 4 | c[1], 1
    else:
        body, each = c[0][::2] | c[0][1::2] << 4, 2
    return b"SHA2" + struct.pack("<7I", rate, len(body), len(c), 0xffffffff if again is None else again // each, 0, 0, 0) + body.astype("u1").tobytes()


def music(data):
    return music_file(music_channel(data, 0), music_channel(data, 1))


def sounds(data):
    """[(number, rate, samples (n, channels), flags)]"""
    count, at, size, start = struct.unpack_from("<4I", data)
    if at + 16 * count > start or start > len(data):
        raise ValueError("not a file of sounds")
    out = []
    for i in range(count):
        _, number, flag, other, place = struct.unpack_from("<4BI", data, at + 16 * i)
        p = start + place
        kind, channels, rate, _, _, bits = struct.unpack_from("<2H2I2H", data, p)
        length, = struct.unpack_from("<I", data, p + 28)
        if (kind, bits) != (1, 16) or channels not in (1, 2) or p + 32 + length > len(data):
            raise ValueError("unknown kind of sound")
        s = np.frombuffer(data, "<i2", length // 2 // channels * channels, p + 32).reshape(-1, channels).astype(float)
        out.append((number, rate, s, (flag, other)))
    return out


def pack(data):
    head, body = [], b""
    for number, rate, s, flags in sounds(data):
        head.append(struct.pack("<2I3H2B", len(body), len(s) // 2 * 2, rate, s.shape[1], number, *flags))
        for c in s.T:
            code = adpcm(c)
            body += code + bytes(-len(code) % 32)
    return b"SHA1" + struct.pack("<3I", len(head), len(body), 0) + b"".join(head) + body


# ... on a rail (3); the board of the result: a part opens, a step, it counts, the mark
# jump, home in, whirl, throw lightning, fire fist, down in flames, it lands, fly; a team, ring, scattered rings, spring, three springs, dash panel, dash ring, checkpoint, box, balloon, one more life,
# barrier, goal, into a loop, cage, ruin; an enemy goes, shot, gathers, is hurt; other one ahead; into a cannon, out of it; ... a spring under the one who flies, under the strong one (the first is for the fast one)
PICKED = (0x2000, 0x2002, 0x202a, 0x2031, 0x200c, 0x2030, 0x2032, 0x2005, 0x2078, 0x1004, 0x1056, 0x1000, 0x1003, 0x101d, 0x101e, 0x1024, 0x1033, 0x102f, 0x1034,
          0x1036, 0x1020, 0x1038, 0x104d, 0x5004, 0x4000, 0x4006, 0x4005, 0x2034, 0xe005, 0x1027, 0x1028,
          0x101f, 0x1020, 0x1021, 0x1022, 0xe004, 0x1037, 0x1038, 0x1039, 0xe014, 0xe006, 0xe013, 0xe015, 0x1001, 0x1002)
VOICES = 10                                             # of each figure


def voices(program):
    """which numbers the voices have, for each of the four teams 10 of the fast one, 10 of the one who flies, 10 of the strong one: a table of 10 x 12 in the program, twelve figures side by side, the strong one of a team before the one who flies"""
    at = program.find(struct.pack("<I", 0x3000))
    while at >= 0:
        if at + 480 <= len(program):
            t = struct.unpack_from("<120i", program, at)
            if t[::12] == tuple(range(0x3000, 0x300a)) and all(0x3000 <= x < 0x3100 for x in t) and len(set(t)) == 120:
                return [[t[12 * k + 3 * team + i] for i in (0, 2, 1) for k in range(VOICES)] for team in range(4)]
        at = program.find(struct.pack("<I", 0x3000), at + 1)
    return None


# what else they say, from the big file of voices: hurt, lost, a hundred rings, the gauge is full, the attack of the team, an item, a barrier or shoes, one level up, idle,
# the marks A to E, the end of each boss
SAID = (0x1a, 0x1b, 0x22, 0x23, 0x26, 0x2c, 0x2d, 0x2e, 0x3d, *range(0x30, 0x35), *range(0x35, 0x3c))


def said(program):
    """which entry of the file of voices is for what, for each of the four teams {(kind, fast 0, flying 1, strong 2): number}: twelve figures side by side, kinds 10 to 98, right after the table above"""
    at = program.find(struct.pack("<I", 0x3000))
    while at >= 0:
        if voices(program[at:at + 480]) and at + 480 + 89 * 48 <= len(program):
            t = struct.unpack_from("<1068i", program, at + 480)
            if all(-1 <= x < 10000 for x in t):
                return [{(k, i): t[12 * (k - 10) + 3 * team + j] for k in SAID for i, j in enumerate((0, 2, 1))} for team in range(4)]
        at = program.find(struct.pack("<I", 0x3000), at + 1)
    return None


def afs(data):
    """a file of many: [(place, size)]"""
    if data[:4] != b"AFS\0":
        raise ValueError("not a file of many sounds")
    count, = struct.unpack_from("<I", data, 4)
    out = [struct.unpack_from("<2I", data, 8 + 8 * i) for i in range(count)] if 8 + 8 * count <= len(data) else [(1, len(data))]
    if any(a + n > len(data) for a, n in out):
        raise ValueError("a file of many sounds that ends too early")
    return out


def _slower(s, rate, most=16000):
    """not more than so many values a second: each the mean of what it stands for"""
    if rate <= most:
        return s, rate
    at = np.arange(int(len(s) * most / rate) + 1) * (rate / most)
    c = np.interp(at, np.arange(len(s) + 1), np.r_[0, np.cumsum(s)])
    return np.diff(c) / (rate / most), most


class Heard:
    """every sound of the game by its number, every voice by its place in the big file"""
    def __init__(self, read, names, language="e"):
        self.read, self.names, self.language, self.table, self.banks = read, names, language, {}, {}
        for n in sorted(names):
            if n.startswith("se_") and n.endswith("_tbl.bin"):
                data = read(n)
                for at in range(0, len(data) // 12 * 12, 12):
                    number, bank, one, louder = struct.unpack_from(">H2Bb", data, at)
                    self.table.setdefault(number, (n, bank, one, louder))
        big = next((f for f in (f"bgm/sh_voice_{language}.afs", "bgm/sh_voice_e.afs") if f in names), None)
        self.big = read(big) if big else b""
        self.there = afs(self.big) if big else []

    def sound(self, number):
        """rate, values, loud; or None"""
        n, bank, one, louder = self.table.get(number, ("", 0, 255, 0))
        stage = n[3:n.rfind("_")].lstrip("s") if bank == 5 else ""
        file = f"sound/bank{bank}{'_' + stage if stage else ''}.pac"
        if bank == 3 and file not in self.names:        # voices, one file for each language
            file = next((f for f in (f"sound/bank3{self.language}.pac", "sound/bank3e.pac") if f in self.names), file)
        if one == 255 or file not in self.names:
            return None
        if file not in self.banks:
            self.banks[file] = {k: (rate, s) for k, rate, s, _ in sounds(self.read(file))}
        if one not in self.banks[file]:
            return None
        rate, s = self.banks[file][one]
        return rate, s.mean(1), max(0, min(255, round(200 * (1 + louder / 100))))

    def voice(self, n):
        if not 0 <= n < len(self.there) or self.there[n][1] < 32:
            return None
        at, size = self.there[n]
        rate, s = adx(self.big[at:at + size])
        s, rate = _slower(s.mean(1), rate)
        return rate, s, 220


def pick(read, names, longest=65534, spoken=None, language="e", more=None):
    """TEAM.SHS. read: content of a file, names: those there are, spoken: numbers of the voices, more: see said()"""
    heard, head, body = Heard(read, names, language), [], b""
    rows = [heard.sound(n) for n in (*PICKED, *(spoken or [-1] * 3 * VOICES))]
    rows += [heard.voice((more or {}).get((kind, who), -1)) for kind in SAID for who in range(3)]
    for r in rows:
        if r is None:
            head.append(bytes(16))
            continue
        rate, s, loud = r
        s = s[:longest // 2 * 2]
        code = adpcm(s)
        head.append(struct.pack("<I2HB7x", len(body), len(s) // 2 * 2, rate, loud))
        body += code + bytes(-len(code) % 32)
    return b"SHS1" + struct.pack("<3I", len(head), len(body), 0) + b"".join(head) + body
