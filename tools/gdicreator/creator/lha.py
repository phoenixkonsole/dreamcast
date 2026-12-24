"""Unpacks LHA archives (.lha, .lzh), the archives of the Amiga: methods lh0, lh4 to lh7 and lz4, headers of
level 0, 1 and 2. Written from the description of the format.

(c) 2026 Pascal Papara. Licensed under the GPL v3.
"""

from __future__ import annotations

import struct

WINDOW = {b"-lh4-": 12, b"-lh5-": 13, b"-lh6-": 15, b"-lh7-": 16}


class LhaError(Exception):
    pass


def _crc_table():
    table = []
    for c in range(256):
        for _ in range(8):
            c = (c >> 1) ^ (0xA001 if c & 1 else 0)
        table.append(c)
    return table


CRC = _crc_table()


def crc16(data: bytes) -> int:
    crc, table = 0, CRC
    for b in data:
        crc = (crc >> 8) ^ table[(crc ^ b) & 0xFF]
    return crc


class _Bits:
    def __init__(self, data: bytes):
        self.data, self.pos, self.word, self.have = data, 0, 0, 0

    def fill(self, n: int):
        """at least n bits; zeros follow the end"""
        while self.have < n:
            block = self.data[self.pos:self.pos + 32]
            if not block:
                if self.pos > len(self.data) + 64:
                    raise LhaError("the packed data ends too early")
                block = bytes(32)
            self.pos += len(block) if len(block) == 32 else 32
            self.word = (self.word << 8 * len(block)) | int.from_bytes(block, "big")
            self.have += 8 * len(block)

    def peek(self, n: int) -> int:
        self.fill(n)
        return (self.word >> (self.have - n)) & ((1 << n) - 1)

    def get(self, n: int) -> int:
        if not n:
            return 0
        v = self.peek(n)
        self.have -= n
        self.word &= (1 << self.have) - 1
        return v


def _table(lengths: list[int]) -> tuple[int, list[int]]:
    """longest code, and for every value of so many bits: symbol << 5 | length"""
    longest = max(lengths, default=0)
    if longest > 16:
        raise LhaError("wrong code length")
    table: list[int] = []
    for n in range(1, longest + 1):
        for symbol, length in enumerate(lengths):
            if length == n:
                table += [symbol << 5 | n] * (1 << (longest - n))
    if len(table) != 1 << longest or not longest:
        raise LhaError("wrong code table")
    return longest, table


def _symbol(bits: _Bits, table) -> int:
    longest, codes = table
    v = codes[bits.peek(longest)] if longest else codes[0]
    bits.get(v & 31)
    return v >> 5


def _read_lengths(bits: _Bits, width: int, special: int):
    n = bits.get(width)
    if not n:
        return 0, [bits.get(width) << 5]
    lengths: list[int] = []
    while len(lengths) < n:
        c = bits.get(3)
        if c == 7:
            while bits.get(1):
                c += 1
        lengths.append(c)
        if len(lengths) == special:
            lengths += [0] * bits.get(2)
    return _table(lengths)


def _read_symbols(bits: _Bits, small):
    n = bits.get(9)
    if not n:
        return 0, [bits.get(9) << 5]
    lengths: list[int] = []
    while len(lengths) < n:
        c = _symbol(bits, small)
        if c > 2:
            lengths.append(c - 2)
        else:
            lengths += [0] * (1 if c == 0 else bits.get(4) + 3 if c == 1 else bits.get(9) + 20)
    return _table(lengths)


def _lh(data: bytes, size: int, window: int) -> bytes:
    bits = _Bits(data)
    start = 1 << window
    out = bytearray(b" " * start)           # what is before the file counts as spaces
    end = start + size
    width = 4 if window <= 13 else 5
    while len(out) < end:
        count = bits.get(16) or 65536
        symbols = _read_symbols(bits, _read_lengths(bits, 5, 3))
        places = _read_lengths(bits, width, -1)
        longest, codes = symbols
        plong, pcodes = places
        # the bits by hand here: this loop runs for every byte
        word, have = bits.word, bits.have
        for _ in range(count):
            if have < 48:
                bits.word, bits.have = word, have
                bits.fill(48)
                word, have = bits.word, bits.have
            v = codes[(word >> (have - longest)) & ((1 << longest) - 1)]
            have -= v & 31
            v >>= 5
            if v < 256:
                out.append(v)
            else:
                p = pcodes[(word >> (have - plong)) & ((1 << plong) - 1)]
                have -= p & 31
                p >>= 5
                if p > 1:
                    p -= 1
                    have -= p
                    p = (1 << p) + ((word >> have) & ((1 << p) - 1))
                n, p = v - 253, p + 1
                if p > len(out):
                    raise LhaError("wrong distance")
                if p >= n:
                    out += out[-p:len(out) - p + n]
                else:
                    piece = bytes(out[-p:])
                    out += (piece * (n // p + 1))[:n]
            if len(out) >= end:
                break
            if have < 512:
                word &= (1 << have) - 1
        bits.word, bits.have = word & ((1 << have) - 1), have
    return bytes(out[start:end])


def _text(raw: bytes) -> str:
    return raw.split(b"\0")[0].decode("latin-1")    # an Amiga comment follows the 0


def entries(data: bytes):
    """(path, method, packed data, size, CRC) for every file"""
    pos = 0
    while pos + 21 < len(data) and data[pos]:
        method, packed, size, _, _, level = struct.unpack_from("<5sIIIBB", data, pos + 2)
        if method[:2] not in (b"-l", b"-p") or level > 2:
            raise LhaError("not an LHA archive")
        name = folder = ""
        if level < 2:
            header = data[pos] + 2
            n = data[pos + 21]
            name = _text(data[pos + 22:pos + 22 + n])
            crc, = struct.unpack_from("<H", data, pos + 22 + n)
            body = pos + header
            step = body - 2 if level else 0
        else:
            header, = struct.unpack_from("<H", data, pos)
            crc, = struct.unpack_from("<H", data, pos + 21)
            body, step = pos + header, pos + 24
        if level:                               # more headers, each ends with the size of the next one
            more, = struct.unpack_from("<H", data, step)
            step += 2
            while more:
                if more < 3 or step + more > len(data):
                    raise LhaError("wrong header")
                kind, field = data[step], data[step + 1:step + more - 2]
                if kind == 1:
                    name = _text(field)
                elif kind == 2:
                    folder = field.replace(b"\xff", b"/").decode("latin-1")
                step += more
                if level == 1:
                    body += more
                    packed -= more
                more, = struct.unpack_from("<H", data, step - 2)
        path = (folder.rstrip("/") + "/" if folder else "") + name.replace("\\", "/")
        if body + packed > len(data):
            raise LhaError("the archive is not complete")
        if method != b"-lhd-":
            yield path, method, data[body:body + packed], size, crc
        pos = body + packed


def unpack(data: bytes) -> dict[str, bytes]:
    files = {}
    for path, method, packed, size, crc in entries(data):
        if method in (b"-lh0-", b"-lz4-"):
            plain = packed
        elif method in WINDOW:
            plain = _lh(packed, size, WINDOW[method])
        else:
            raise LhaError(f"{path}: method {method.decode('latin-1')} is not supported")
        if len(plain) != size or crc16(plain) != crc:
            raise LhaError(f"{path}: wrong checksum")
        files[path] = plain
    return files
