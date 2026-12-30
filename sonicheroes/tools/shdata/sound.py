"""Music (.adx) and sounds (.pac). (c) 2026 Pascal Papara, GPL v3.

.adx, high end first: u16 0x8000, u16 place of the sound - 4, u8 kind 3, u8 bytes of a frame 18, u8 bits 4, u8 channels, u32 rate, u32 samples,
u16 lowest frequency, u8 version; frames of 32 samples, one channel after the other: u16 scale, 32 differences.
.pac: u32 sounds, place of the list, bytes, place of the sounds; list of 16 bytes: u8 bank, number, 2 flags, u32 place;
a sound: WAVEFORMATEX in 28 bytes, u32 bytes, then as many bytes.

MUSICn.SHA: SHA1, u32 rate, u32 bytes, 0, then Yamaha's ADPCM, one channel.
name.SHA: SHA1, u32 sounds, u32 bytes, 0; each: u32 place, u32 samples, u16 rate, u16 bits (4), u16 number, u16 0; then the sounds."""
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


def adpcm(sound):
    """for the sound chip, low half first"""
    sound = np.clip(np.rint(sound), -32768, 32767).astype(int).tolist()
    out, value, step, low = bytearray(), 0, 127, 0
    for k in range(len(sound) & ~1):
        d = sound[k] - value
        size = min(abs(d) * 4 // step, 7, (32767 * 8 // step - 1) // 2)
        change = step * (2 * size + 1) >> 3
        value = max(value - change, -32768) if d < 0 else min(value + change, 32767)
        step = min(max(step * STEPS[size] >> 8, 127), 24576)
        code = size | (8 if d < 0 else 0)
        if k & 1:
            out.append(low | code << 4)
        else:
            low = code
    return bytes(out)


def music(data):
    rate, sound = adx(data)
    code = adpcm(sound.mean(1))
    return b"SHA1" + struct.pack("<3I", rate, len(code), 0) + code + bytes(-len(code) % 32)


def sounds(data):
    """[(number, rate, samples)]"""
    count, at, size, start = struct.unpack_from("<4I", data)
    if at + 16 * count > start or start > len(data):
        raise ValueError("not a file of sounds")
    out = []
    for i in range(count):
        _, number, _, _, place = struct.unpack_from("<4BI", data, at + 16 * i)
        p = start + place
        kind, channels, rate, _, _, bits = struct.unpack_from("<2H2I2H", data, p)
        length, = struct.unpack_from("<I", data, p + 28)
        if (kind, bits) != (1, 16) or channels not in (1, 2) or p + 32 + length > len(data):
            raise ValueError("unknown kind of sound")
        s = np.frombuffer(data, "<i2", length // 2 // channels * channels, p + 32).reshape(-1, channels).astype(float).mean(1)
        out.append((number, rate, s))
    return out


def pack(data):
    head, body = [], b""
    for number, rate, s in sounds(data):
        while len(s) > 65000:                           # the sound chip cannot play longer ones at once
            s, rate = (s[:len(s) // 2 * 2].reshape(-1, 2).mean(1)), rate // 2
        code = adpcm(s)
        head.append(struct.pack("<2I4H", len(body), len(code) * 2, rate, 4, number, 0))
        body += code + bytes(-len(code) % 32)
    return b"SHA1" + struct.pack("<3I", len(head), len(body), 0) + b"".join(head) + body
