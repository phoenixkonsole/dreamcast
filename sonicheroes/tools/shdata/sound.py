"""Music (.adx) and sounds (.pac). (c) 2026 Pascal Papara, GPL v3.

.adx, high end first: u16 0x8000, u16 place of the sound - 4, u8 kind 3, u8 bytes of a frame 18, u8 bits 4, u8 channels, u32 rate, u32 samples,
u16 lowest frequency, u8 version, u8 locked; version 3: u32 how often it goes back (0: never), u32 kind, u32 first sample again, u32, u32 the one after
the last; frames of 32 samples, one channel after the other: u16 scale, 32 differences.
.pac: u32 sounds, place of the list, bytes, place of the sounds; list of 16 bytes: u8 bank, number, 2 flags, u32 place;
a sound: WAVEFORMATEX in 28 bytes, u32 bytes, then as many bytes.

MUSICn.SHA: SHA2, u32 rate, u32 bytes, u32 channels, u32 byte from which it goes on after the end (0xffffffff: it ends), 3 x 0; then Yamaha's ADPCM;
of two channels each byte holds the left one in the high half and the right one in the low half.
name.SHA: SHA1, u32 sounds, u32 bytes, 0; each: u32 place, u32 samples, u16 rate, u16 channels, u16 number, u8 x 2 the
flags of the original (the first one: it goes on for ever); then the sounds, the right half of one starts at the next multiple of 32."""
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


def codes(sound, back=None):
    """Yamaha's ADPCM, a byte for each sample. back: the end is led to the value that was there, since from there it goes on"""
    sound = np.clip(np.rint(sound), -32768, 32767).astype(int).tolist()
    out, value, step = bytearray(), 0, 127
    lead = len(sound) - 256 if back is not None else len(sound)
    for k in range(len(sound)):
        if k == back:
            there = value
        if k == lead:
            far = there - sound[-1]
            sound[k:] = [min(max(round(x + far * (i + 1) / 256), -32768), 32767) for i, x in enumerate(sound[k:])]
        d = sound[k] - value
        size = min(abs(d) * 4 // step, 7, (32767 * 8 // step - 1) // 2)
        change = step * (2 * size + 1) >> 3
        value = max(value - change, -32768) if d < 0 else min(value + change, 32767)
        step = min(max(step * STEPS[size] >> 8, 127), 24576)
        out.append(size | (8 if d < 0 else 0))
    return bytes(out)


def adpcm(sound):
    """for the sound chip, low half first"""
    c = np.frombuffer(codes(sound[:len(sound) // 2 * 2]), "u1").reshape(-1, 2)
    return (c[:, 0] | c[:, 1] << 4).astype("u1").tobytes()


def music_channel(data, channel):
    """rate, first sample again or None, codes of the left (0) or right one; None: there is no right one"""
    rate, sound = adx(data)
    if channel >= sound.shape[1]:
        return None
    loop = adx_loop(data)
    if loop:                                            # in steps of 64, so that the player can read whole blocks
        start = (loop[0] + 63) // 64 * 64
        end = start + round((loop[1] - loop[0]) / 64) * 64
        while end > len(sound):
            end -= 64
        return rate, start, codes(sound[:end, channel], start)
    sound = sound[:, channel]
    return rate, None, codes(np.concatenate((sound, np.zeros(-len(sound) % 64))))


def music_file(left, right):
    rate, start, c = left
    c = np.frombuffer(c, "u1")
    if right:
        body, each = c << 4 | np.frombuffer(right[2], "u1"), 1
    else:
        body, each = c[::2] | c[1::2] << 4, 2
    return b"SHA2" + struct.pack("<7I", rate, len(body), 2 if right else 1, 0xffffffff if start is None else start // each, 0, 0, 0) + body.astype("u1").tobytes()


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
        while len(s) > 65000:                           # the sound chip cannot play longer ones at once
            s, rate = s[:len(s) // 2 * 2].reshape(-1, 2, s.shape[1]).mean(1), rate // 2
        head.append(struct.pack("<2I3H2B", len(body), len(s) // 2 * 2, rate, s.shape[1], number, *flags))
        for c in s.T:
            code = adpcm(c)
            body += code + bytes(-len(code) % 32)
    return b"SHA1" + struct.pack("<3I", len(head), len(body), 0) + b"".join(head) + body
