"""Sounds as ADPCM for the sound chip of the Dreamcast. GPL-3.0-or-later."""
import struct

import numpy as np

from .textures import rtcw

SIMPLE = 65504      # samples that the chip plays on its own


def wav(data):
    """(samples as floats, rate); also files whose length is wrong"""
    at, rate, channels, width = 12, 11025, 1, 1
    if data[:4] != b"RIFF":
        raise ValueError("not a WAV")
    while at + 8 <= len(data):
        kind, size = data[at:at + 4], struct.unpack_from("<I", data, at + 4)[0]
        if kind == b"fmt ":
            _, channels, rate, _, _, width = struct.unpack_from("<2H2I2H", data, at + 8)
            width //= 8
        elif kind == b"data":
            raw = data[at + 8:at + 8 + size]
            s = np.frombuffer(raw[:len(raw) // 2 * 2], "<i2").astype(np.float64) if width == 2 else (np.frombuffer(raw, "u1") - 128.) * 256
            return s[:len(s) // channels * channels].reshape(-1, channels).mean(1), rate
        at += 8 + size + (size & 1)
    raise ValueError("a WAV without sound")


def sound(name, data):
    """(file, samples, rate)"""
    s, r = wav(data)
    rate = 11025
    if r > 20000 and len(s) / r < SIMPLE / 22050 and rtcw.treble(s, r) > .03:
        rate = 22050
    elif rtcw.treble(s, r, 3800.) < .01:
        rate = 8000
    s = rtcw.resampled(s, r, min(rate, r))
    rate = min(rate, r)
    again = len(s) > SIMPLE
    if again:
        fade = min(64, len(s))
        s[len(s) - fade:] *= np.linspace(1, 0, fade)
        s = np.append(s, np.zeros(32))
    code = rtcw.adpcm(np.clip(np.rint(s), -32768, 32767).astype(int).tolist(), again)
    n = len(code) * 2 if again else len(s)
    return struct.pack("<4sHBBII16x", b"RTSD", rate, 1, 0, n, 0) + code + b"\x80" * (-len(code) % 32), n, rate
