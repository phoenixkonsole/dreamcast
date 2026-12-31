"""Sounds and music. (c) 2026 Pascal Papara, GPL v3.

se/taxi*.bin: chunks xbhm ROOT, WVBK (sounds, from 0x40 on), TMBR (what they are: u8 1, u8 4 bits, u8 0, u8 1, u32 rate, u32 place, u32 bytes, ...);
the sounds are ADPCM in blocks of 36 bytes for 64 samples. aiff/*.aif: engines, 16 bits.

ics/*.ics: text, how an engine is mixed; each layer is a name in aiff/, then two points (turns 0 to 127, half tones, cents), then three (turns, volume 0 to 127).

SOUNDS.CTA: CTA1, u32 sounds, bytes, layers; each sound: u32 place, u32 samples, u16 rate, u16 bits (4 or 16); each layer: u16 sound, u16 1 if with gas,
4 f32 turns and pitch (1: as recorded) of two points, 6 f32 turns and volume (0 to 1) of three; then the sounds. Their order is that of SOUNDS.
MUSICn.CTA: CTA1, u32 rate, u32 bytes, 0, then ADPCM, one channel."""
import shutil
import struct
import subprocess

import numpy as np

TAXI, GUESTS, ANGEL = "se/taxi0.bin", "se/taxi1.bin", "se/taxi2ang.bin"
# which sound is heard when was found by looking for each of them in recordings of the demo; those of KNOCKS are for things that are hit
KNOCKS = [12, 15, 16, 17, 18, 20, 22, 23, 24, 25, 26, 27, 28]
SOUNDS = [*((TAXI, n) for n in (67, 54, 39, 36, 37, 31, 21, 9, 64, 65, 66, 133, 134, 113, 52, 5, 83, 58, 57, 56, *KNOCKS)),
          (ANGEL, 16), (ANGEL, 32), (ANGEL, 42), (ANGEL, 50), (ANGEL, 56), (ANGEL, 46), (ANGEL, 7), (ANGEL, 9), (GUESTS, 2395), (GUESTS, 2186), (GUESTS, 2209),
          *((f"aiff/{n}.aif", None) for n in ("idle_car3251", "idle_construction7848", "add1757d_low", "add2054e_low", "engin_car20", "track_39"))]
ENGINE = ["ics/angelhigh.ics", "ics/angellow.ics"]      # with and without gas
MUSIC = ["music/m07.ogg", "music/m09.ogg"]              # menus, work
RATE = 22050
STEP = np.array([7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190,
                 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272,
                 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500,
                 20350, 22385, 24623, 27086, 29794, 32767])
MOVE = np.array([-1, -1, -1, -1, 2, 4, 6, 8])
STEPS = np.array([230, 230, 230, 230, 307, 409, 512, 614])


def entries(data):
    """rate, place, bytes of each"""
    size, = struct.unpack_from("<I", data, 0x2c)
    at = size + 0x40
    if data[at + 4:at + 8] != b"TMBR":
        raise ValueError("not a file of sounds")
    out = []
    for p in range(at + 32, len(data) - 24, 4):
        a, bits, zero, one, rate, place, length = struct.unpack_from("<4B3I", data, p)
        if (a, bits, zero, one) == (1, 4, 0, 1) and 4000 <= rate <= 48000 and length and place + length <= size:
            out.append((rate, 0x40 + place, length))
    return out


def decode(b):
    """all blocks at once"""
    n = len(b) // 36
    a = np.frombuffer(b, "u1", n * 36).reshape(n, 36)
    x, i, out = a[:, :2].copy().view("<i2")[:, 0].astype(int), a[:, 2].clip(0, 88).astype(int), np.empty((n, 64), int)
    for k in range(64):
        c = (a[:, 4 + k // 2] >> (4 * (k & 1)) & 15).astype(int)
        s = STEP[i]
        q = (s >> 3) + np.where(c & 4, s, 0) + np.where(c & 2, s >> 1, 0) + np.where(c & 1, s >> 2, 0)
        x = np.clip(np.where(c & 8, x - q, x + q), -32768, 32767)
        i = np.clip(i + MOVE[c & 7], 0, 88)
        out[:, k] = x
    return out.reshape(-1)


def aiff(data):
    at, rate, sound = 12, RATE, None
    while at + 8 <= len(data):
        tag, size = data[at:at + 4], struct.unpack_from(">I", data, at + 4)[0]
        if tag == b"COMM":
            channels, _, bits, power, high = struct.unpack_from(">HIHHI", data, at + 8)
            if bits != 16 or channels != 1:
                raise ValueError("unknown kind of engine sound")
            rate = high * 2.0 ** (power - 16383 - 31)
        elif tag == b"SSND":
            sound = np.frombuffer(data[at + 16:at + 8 + size][:(size - 8) // 2 * 2], ">i2").astype(int)
        at += 8 + size + (size & 1)
    if sound is None:
        raise ValueError("an engine without sound")
    return sound, int(rate)


def seamless(sound, over=1200):
    """a loop without a jump: its end fades into what comes before its start"""
    over = min(over, len(sound) // 4)
    a = np.linspace(0, 1, over, endpoint=False) + .5 / over
    out = sound[over:].astype(float)
    out[-over:] = out[-over:] * np.sqrt(1 - a) + sound[:over] * np.sqrt(a)
    return np.clip(np.rint(out), -32768, 32767).astype(int)


def layers(files):
    names = [n for n, _ in SOUNDS]
    out = []
    for high, name in ((1, ENGINE[0]), (0, ENGINE[1])):
        lines = [q.split() for q in files[name].decode("ascii", "replace").splitlines() if q.strip()]
        for what, pitch, loud in zip(lines[::3], lines[1::3], lines[2::3]):
            t0, a0, c0, t1, a1, c1 = map(float, pitch)
            v = [float(x) for x in loud]
            out.append(struct.pack("<2H10f", names.index(f"aiff/{what[0]}.aif"), high, t0, 2 ** ((a0 + c0 / 100) / 12), t1, 2 ** ((a1 + c1 / 100) / 12),
                                   *(x / 127 if i & 1 else x for i, x in enumerate(v))))
    return out


def adpcm(sound):
    """for the sound chip: Yamaha's kind, low half first"""
    sound = np.clip(np.rint(sound), -32768, 32767).astype(int).tolist()
    out, value, step = bytearray(), 0, 127
    steps = STEPS.tolist()
    low = 0
    for k in range(len(sound) & ~1):
        d = sound[k] - value
        size = min(abs(d) * 4 // step, 7, (32767 * 8 // step - 1) // 2)
        change = step * (2 * size + 1) >> 3
        value = max(value - change, -32768) if d < 0 else min(value + change, 32767)
        step = min(max(step * steps[size] >> 8, 127), 24576)
        code = size | (8 if d < 0 else 0)
        if k & 1:
            out.append(low | code << 4)
        else:
            low = code
    return bytes(out)


def sounds(files):
    head, body = [], b""
    for name, n in SOUNDS:
        if n is None:
            sound, rate = aiff(files[name])
            sound = seamless(sound)
            bits, data = 16, sound.astype("<i2").tobytes()
        else:
            rate, at, length = entries(files[name])[n]
            sound = decode(files[name][at:at + length])
            sound = sound[:65000]
            sound[-200:] = sound[-200:] * np.linspace(1, 0, len(sound[-200:]))     # ends in silence, not with a click
            bits, data = 4, adpcm(sound)
        head.append(struct.pack("<2I2H", len(body), len(data) * 8 // bits, rate, bits))
        body += data + bytes(-len(data) % 32)
    mix = layers(files)
    return b"CTA1" + struct.pack("<3I", len(head), len(body), len(mix)) + b"".join(head + mix) + body


def music(data):
    """None: there is no program to unpack it"""
    try:
        import miniaudio
        raw = miniaudio.decode(data, miniaudio.SampleFormat.SIGNED16, 1, RATE).samples.tobytes()
        return _music(raw)
    except ImportError:
        pass
    tool = shutil.which("ffmpeg")
    if not tool:
        return None
    raw = subprocess.run([tool, "-loglevel", "error", "-i", "pipe:0", "-ac", "1", "-ar", str(RATE), "-f", "s16le", "pipe:1"], input=data, capture_output=True, check=True).stdout
    return _music(raw)


def _music(raw):
    code = adpcm(np.frombuffer(raw, "<i2") * .8)
    return b"CTA1" + struct.pack("<3I", RATE, len(code), 0) + code + bytes(-len(code) % 32)
