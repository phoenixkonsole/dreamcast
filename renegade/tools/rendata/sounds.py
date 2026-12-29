"""Sounds of the game as 4 bit ADPCM for the sound chip of the Dreamcast.

sounds.dat: "RENS", number, bytes, 0; per sound offset, samples, rate, 0; then the sounds."""
import struct

import numpy as np

ROOM, MOST = 1800 * 1024, 65500
STEPS = np.array([230, 230, 230, 230, 307, 409, 512, 614])
IMA_INDEX = [-1, -1, -1, -1, 2, 4, 6, 8]
IMA_STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209,
            230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
            3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]


def ima(data, channels, block):
    out = []
    for at in range(0, len(data) - 4 * channels + 1, block):
        piece = data[at:at + block]
        sides = []
        for c in range(channels):
            value, index = struct.unpack_from("<hB", piece, 4 * c)
            index = min(index, 88)
            side = [value]
            body = piece[4 * channels:]
            for word in range(c * 4, len(body) - 3, 4 * channels):
                for byte in body[word:word + 4]:
                    for code in (byte & 15, byte >> 4):
                        step = IMA_STEP[index]
                        d = (step >> 3) + (step >> 2 if code & 1 else 0) + (step >> 1 if code & 2 else 0) + (step if code & 4 else 0)
                        value = max(-32768, min(32767, value - d if code & 8 else value + d))
                        index = max(0, min(88, index + IMA_INDEX[code & 7]))
                        side.append(value)
            sides.append(side)
        n = min(map(len, sides))
        out.append(np.array([s[:n] for s in sides], float).mean(0))
    return np.concatenate(out) if out else np.zeros(2)


def samples(data):
    at, form, body = 12, None, b""
    while at + 8 <= len(data):
        tag, size = data[at:at + 4], struct.unpack_from("<I", data, at + 4)[0]
        if tag == b"fmt ":
            form = struct.unpack_from("<HHIIHH", data, at + 8)
        elif tag == b"data":
            body = data[at + 8:at + 8 + size]
        at += 8 + size + (size & 1)
    kind, channels, rate, _, block, bits = form
    if kind == 17:
        return ima(body, channels, block), rate
    if bits == 16:
        s = np.frombuffer(body[:len(body) // 2 * 2], "<i2").astype(float)
    else:
        s = (np.frombuffer(body, "u1").astype(float) - 128) * 256
    return s[:len(s) // channels * channels].reshape(-1, channels).mean(1), rate


def resampled(sound, rate, to):
    count = max(2, int(len(sound) * to / rate)) & ~1
    spectrum = np.fft.rfft(sound)
    keep = count // 2 + 1
    spectrum = spectrum[:keep] if len(spectrum) >= keep else np.pad(spectrum, (0, keep - len(spectrum)))
    return np.fft.irfft(spectrum, count) * (count / len(sound))


def adpcm(sounds):
    """Yamaha ADPCM of all sounds at once, one sample per step"""
    order = sorted(range(len(sounds)), key=lambda i: -len(sounds[i]))
    length = np.array([len(sounds[i]) for i in order])
    table = np.zeros((length[0], len(sounds)), np.int64)
    for column, i in enumerate(order):
        table[:length[column], column] = np.clip(np.rint(sounds[i]), -32768, 32767)
    code = np.zeros(table.shape, np.uint8)
    value, step = np.zeros(len(sounds), np.int64), np.full(len(sounds), 127)
    for t in range(length[0]):
        n = int(np.searchsorted(-length, -t, "left"))
        v, s = value[:n], step[:n]
        difference = table[t, :n] - v
        size = np.minimum(np.abs(difference) * 4 // s, 7)
        size = np.minimum(size, (32767 * 8 // s - 1) // 2)
        change = s * (2 * size + 1) >> 3
        v[:] = np.clip(np.where(difference < 0, v - change, v + change), -32768, 32767)
        s[:] = np.clip(s * STEPS[size] >> 8, 127, 24576)
        code[t, :n] = size | (difference < 0) << 3
    out = [None] * len(sounds)
    for column, i in enumerate(order):
        c = code[:length[column] & ~1, column]
        out[i] = (c[0::2] | c[1::2] << 4).tobytes()
    return out


def write(files, names, path):
    """the sounds in the order of the names; what is missing is silent"""
    sounds, rates = [], []
    for name in names:
        s, rate = samples(files.read(name + ".wav")) if name + ".wav" in files else (np.zeros(64), 11025)
        if name + ".wav" not in files:
            print("missing sound:", name)
        speech = name.endswith("_snd")
        sounds.append((s, rate))
        rates.append(min(rate, 11025 if speech else 16000, int(MOST * rate / len(s))))
    size = sum(len(s) / r * to / 2 for (s, r), to in zip(sounds, rates))
    if size > ROOM:
        rates = [int(r * ROOM / size) for r in rates]
    packed = adpcm([resampled(s, r, to) for (s, r), to in zip(sounds, rates)])
    table, body = b"", bytearray()
    for rate, data in zip(rates, packed):
        table += struct.pack("<4I", len(body), len(data) * 2, rate, 0)
        body += data + bytes(-len(data) % 32)
    with open(path, "wb") as f:
        f.write(struct.pack("<4s3I", b"RENS", len(names), len(body), 0) + table + body)
    print(f"sounds: {len(names)}, {len(body)} bytes")
