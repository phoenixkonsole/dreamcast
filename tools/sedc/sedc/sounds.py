"""Sounds for the sound chip."""
from __future__ import annotations

import os
import struct
import sys

import numpy as np


def read(data: bytes) -> tuple[int, np.ndarray]:
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError("not a wave file")
    pos, rate, channels, bits, pcm = 12, 0, 1, 16, b""
    while pos + 8 <= len(data):
        name, size = data[pos:pos + 4], struct.unpack_from("<I", data, pos + 4)[0]
        if name == b"fmt ":
            kind, channels, rate, _, _, bits = struct.unpack_from("<HHIIHH", data, pos + 8)
            if kind not in (1, 0xFFFE):
                raise ValueError(f"wave format {kind}")
        elif name == b"data":
            pcm = data[pos + 8:pos + 8 + size]
        pos += 8 + size + (size & 1)
    if bits == 8:
        s = (np.frombuffer(pcm, np.uint8).astype(np.float32) - 128) * 256
    else:
        s = np.frombuffer(pcm[:len(pcm) & ~1], "<i2").astype(np.float32)
    n = len(s) // channels
    return rate, s[:n * channels].reshape(n, channels).mean(1)


def resample(s: np.ndarray, rate: int, wanted: int) -> np.ndarray:
    if rate <= wanted or not len(s):
        return s
    n = max(1, int(len(s) * wanted / rate))
    size = 1 << int(np.ceil(np.log2(len(s) + 2048)))
    spectrum = np.fft.rfft(s, size)
    f = np.fft.rfftfreq(size, 1 / rate)
    spectrum *= np.clip((wanted * 0.5 - f) / (wanted * 0.04), 0, 1)
    s = np.fft.irfft(spectrum, size)[:len(s)]
    return np.interp(np.arange(n) * (rate / wanted), np.arange(len(s)), s)


# more a channel of the sound chip cannot hold
LONGEST = 65472


def convert(data: bytes, wanted: int) -> bytes:
    """a small mono wave, for `pack`"""
    rate, s = read(data)
    if len(s) * wanted > LONGEST * rate:
        wanted = LONGEST * rate // len(s)
    out = np.clip(resample(s, rate, wanted), -32768, 32767).astype("<i2")[:LONGEST].tobytes()
    rate = min(rate, wanted)
    return struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(out), b"WAVE", b"fmt ", 16, 1, 1, rate, rate * 2, 2, 16,
                       b"data", len(out)) + out


def pack(waves: list[bytes], jobs: int | None = None) -> list[bytes]:
    """4 bit ADPCM as the sound chip plays it; what cannot be read stays"""
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "d3dc"))
    from d3dc.sounds import encode
    out = []
    for wave, (rate, samples, _, data) in zip(waves, encode(waves, jobs)):
        if rate:
            # the smallest steps up and down: silence
            data = struct.pack("<4sII", b"SADP", rate, samples) + data + b"\x08" * (-len(data) % 32)
        out.append(data if rate else wave)
    return out
