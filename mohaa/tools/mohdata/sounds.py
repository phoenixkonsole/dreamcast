#!/usr/bin/env python3
"""All sounds of a map in one file for the 2 MB of the sound chip.

    sounds.py DATA MAP OUTDIR

Writes sounds.dat: "MOHS", number, bytes of sound, 0; per sound hash of the
name, offset, samples, rate; then the sounds as 4 bit ADPCM, each padded to 32."""
import io
import re
import struct
import wave

import numpy as np

from . import pk3
from .figures import name_hash

ROOM = (1836 - 148) * 1024        # what KallistiOS and the streams (sys/moh_stream.h) leave free
MOST = 65500                      # samples of one voice
STEPS = np.array([230, 230, 230, 230, 307, 409, 512, 614])


def for_map(line, level):
    maps = re.search(r'maps\s+"([^"]*)"', line)
    return not maps or any(level.startswith(w.lower()) for w in maps[1].split())


def wanted(files, level):
    """names of the files behind the aliases of this map, as Alias_Add of the engine chooses them"""
    names = set()
    for script in ('ubersound/ubersound.scr', 'ubersound/uberdialog.scr'):
        for line in files.text(script).splitlines():
            m = re.match(r'\s*alias(?:cache)?\s+\S+\s+(\S+)(.*)', re.sub(r'//.*', '', line), re.I)
            if not m:
                continue
            if for_map(m[2], level) and pk3.clean(m[1]) in files:
                names.add(pk3.clean(m[1]))
    return sorted(names)


def samples(data):
    with wave.open(io.BytesIO(data)) as w:
        raw, width, channels = w.readframes(w.getnframes()), w.getsampwidth(), w.getnchannels()
        if width == 2:
            out = np.frombuffer(raw[:len(raw) // 2 * 2], '<i2').astype(np.float64)
        else:
            out = (np.frombuffer(raw, 'u1').astype(np.float64) - 128) * 256
        return out[:len(out) // channels * channels].reshape(-1, channels).mean(1), w.getframerate()


def resampled(sound, rate, to):
    """low pass and new rate in one: cut the spectrum"""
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
        n = int(np.searchsorted(-length, -t, 'left'))       # sounds that are not over yet
        v, s = value[:n], step[:n]
        difference = table[t, :n] - v
        size = np.minimum(np.abs(difference) * 4 // s, 7)
        size = np.minimum(size, (32767 * 8 // s - 1) // 2)  # the chip limits a larger change, the error would stay
        change = s * (2 * size + 1) >> 3
        v[:] = np.clip(np.where(difference < 0, v - change, v + change), -32768, 32767)
        s[:] = np.clip(s * STEPS[size] >> 8, 127, 24576)
        code[t, :n] = size | (difference < 0) << 3
    out = [None] * len(sounds)
    for column, i in enumerate(order):
        c = code[:length[column] & ~1, column]
        out[i] = (c[0::2] | c[1::2] << 4).tobytes()
    return out


def rate_of(name):
    if '/fire/' in name:
        return 16000
    if 'npc' in name or 'water' in name:
        return 8000
    return 14000 if '/explo/' in name or '/impact/' in name else 11025


def build(files, level, unused=lambda path: False):
    """the content of sounds.dat; unused( path ): sounds nobody would hear"""
    names = [n for n in wanted(files, level.lower()) if not files.beside(n) and not unused(n)]
    sounds = [samples(files.read(n)) for n in names]
    seconds = [len(s) / r for s, r in sounds]
    rates = [min(r, rate_of(n)) for n, (_, r) in zip(names, sounds)]
    scale = min(1, (ROOM - 48 * len(names)) * 2 / sum(s * r for s, r in zip(seconds, rates)))
    rates = [int(min(r * scale, MOST / s)) for s, r in zip(seconds, rates)]
    packed = adpcm([resampled(s, r, to) for (s, r), to in zip(sounds, rates)])
    table, body = [], bytearray()
    for name, rate, data in zip(names, rates, packed):
        table.append((name_hash(name), len(body), len(data) * 2, rate))
        body += data + bytes(-len(data) % 32)
    result = struct.pack('<4s3I', b'MOHS', len(names), len(body), 0) + b''.join(struct.pack('<4I', *t) for t in sorted(table)) + body
    print(f'sounds.dat: {len(names)} sounds, {sum(seconds):.0f} seconds, {len(body)} bytes, rates {min(rates)} to {max(rates)}')
    return result
