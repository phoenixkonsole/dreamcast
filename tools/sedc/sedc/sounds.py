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


MUSIC = 32000
SIDE = 2048


def music(data: bytes) -> list[bytes]:
    """MP3 or Ogg Vorbis to a wave for each side, for `pack_music`"""
    import miniaudio
    s = miniaudio.decode(data, miniaudio.SampleFormat.SIGNED16, 2)
    pcm = np.frombuffer(s.samples, "<i2").reshape(-1, 2).astype(np.float32)
    rate = min(MUSIC, s.sample_rate)
    out = []
    for side in range(2):
        one = np.clip(resample(pcm[:, side], s.sample_rate, rate), -32768, 32767).astype("<i2")
        # quiet at the end: the decoder of the chip goes on with what it has when a piece starts again
        one = np.concatenate([one, np.zeros(64 + -(len(one) + 64) % (SIDE * 2), "<i2")]).tobytes()
        out.append(struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(one), b"WAVE", b"fmt ", 16, 1, 1, rate,
                               rate * 2, 2, 16, b"data", len(one)) + one)
    return out


def pack_music(sides: list[list[bytes]], jobs: int | None = None) -> list[bytes]:
    """as sam/sys/sam_music.h describes it"""
    packed = _encode([s for pair in sides for s in pair], jobs)
    out = []
    for left, right in zip(packed[::2], packed[1::2]):
        blocks = len(left[3]) // SIDE
        data = [struct.pack("<4sII", b"SADS", left[0], blocks).ljust(SIDE, b"\0")]
        for i in range(0, blocks * SIDE, SIDE):
            data += left[3][i:i + SIDE], right[3][i:i + SIDE]
        out.append(b"".join(data))
    return out


def _encode(waves: list[bytes], jobs: int | None):
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "d3dc"))
    from d3dc.sounds import encode
    return encode(waves, jobs)


def pack(waves: list[bytes], jobs: int | None = None) -> list[bytes]:
    """4 bit ADPCM as the sound chip plays it; what cannot be read stays"""
    out = []
    for wave, (rate, samples, _, data) in zip(waves, _encode(waves, jobs)):
        if rate:
            # the smallest steps up and down: silence
            data = struct.pack("<4sII", b"SADP", rate, samples) + data + b"\x08" * (-len(data) % 32)
        out.append(data if rate else wave)
    return out
