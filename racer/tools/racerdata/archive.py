"""Unpacks the data.ar files of Racer.

A directory at the end names the files. Each file is a row of pieces of at most 16 KB:
runs of one byte, references to what came before and plain bytes, 16 of them per command word.

(c) 2026 Pascal Papara. MIT licence, see ../../LICENSE.
"""
from __future__ import annotations

import struct

LARGEST = 64 << 20


def _piece(src: bytes) -> bytes:
    if src[0] == 0x80:
        return src[1:]
    out = bytearray()
    command, bit, x = src[1] << 8 | src[2], 16, 3
    while x < len(src):
        if not bit:
            command, bit = src[x] << 8 | src[x + 1], 16
            x += 2
        if command & 0x8000:
            back = src[x] << 4 | src[x + 1] >> 4
            if back:
                size = (src[x + 1] & 15) + 3
                x += 2
                at = len(out) - back
                if at < 0:
                    raise ValueError("this archive is damaged")
                for k in range(size):
                    out.append(out[at + k])
            else:
                size = (src[x + 1] << 8) + src[x + 2] + 16
                out += bytes([src[x + 3]]) * size
                x += 4
        else:
            out.append(src[x])
            x += 1
        command = command << 1 & 0xFFFF
        bit -= 1
    return bytes(out)


def read(data: bytes) -> dict[str, bytes]:
    if len(data) < 8 or data[:2] != b"AR":
        raise ValueError("not an archive of Racer")
    at, files = struct.unpack_from("<i", data, len(data) - 4)[0], {}
    if not 0 < at < len(data):
        raise ValueError("this archive is damaged")
    while at < len(data) - 4:
        end = data.index(b"\0", at)
        name = data[at:end].decode("latin-1")
        where, _ = struct.unpack_from("<2i", data, end + 1)
        at = end + 9
        if name:
            files[name.lower()] = _file(data, where)
    return files


def _file(data, at):
    while data[at:at + 1] != b"D":                      # other notes about the file
        at += 5 + struct.unpack_from("<i", data, at + 1)[0]
    at, out = at + 1, bytearray()
    while True:
        n = struct.unpack_from("<H", data, at)[0]
        if not n:
            return bytes(out)
        out += _piece(data[at + 2:at + 2 + n])
        at += 2 + n
        if len(out) > LARGEST:
            raise ValueError("this archive is damaged")
