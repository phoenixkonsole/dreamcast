"""Reads Unreal Engine 4 .pak files, versions 1 to 11. Encrypted parts are reported, never opened.

(c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import os
import struct
import zlib

MAGIC = 0x5A6F12E1
MAX_INDEX = 1 << 30


class PakError(Exception):
    pass


class Encrypted(PakError):
    pass


class Reader:
    """Little-endian numbers and strings from bytes; never reads past the end."""

    def __init__(self, data: bytes, at: int = 0):
        self.data, self.at = data, at

    def take(self, n: int) -> bytes:
        if n < 0 or self.at + n > len(self.data):
            raise PakError("data ends too early")
        self.at += n
        return self.data[self.at - n:self.at]

    def get(self, fmt: str):
        values = struct.unpack("<" + fmt, self.take(struct.calcsize("<" + fmt)))
        return values[0] if len(values) == 1 else values

    def string(self) -> str:
        n = self.get("i")
        if n < 0:
            return self.take(-2 * n).decode("utf-16-le", "replace").rstrip("\0")
        return self.take(n).decode("utf-8", "replace").rstrip("\0")

    def count(self, least: int = 1) -> int:
        """A number of things of at least this many bytes each."""
        n = self.get("i")
        if n < 0 or n * least > len(self.data) - self.at:
            raise PakError(f"impossible count {n}")
        return n


class Entry:
    __slots__ = ("offset", "size", "full", "method", "blocks", "encrypted", "block_size", "head")


class Pak:
    def __init__(self, path: str):
        self.path, self.file = path, open(path, "rb")
        try:
            self._open()
        except BaseException:
            self.file.close()
            raise

    def close(self):
        self.file.close()

    def _at(self, offset: int, size: int) -> bytes:
        if offset < 0 or size < 0 or offset + size > self.length:
            raise PakError("points outside the file")
        self.file.seek(offset)
        return self.file.read(size)

    def _open(self):
        self.length = os.path.getsize(self.path)
        tail = self._at(self.length - min(self.length, 256), min(self.length, 256))
        for names, frozen in ((0, 0), (4, 0), (5, 0), (5, 1)):
            at = len(tail) - 44 - 32 * names - frozen
            if at >= 0 and struct.unpack_from("<I", tail, at)[0] == MAGIC:
                break
        else:
            raise PakError("not a .pak file, or its end is encrypted")
        self.version, offset, size = struct.unpack_from("<iqq", tail, at + 4)
        if not 1 <= self.version <= 11:
            raise PakError(f"unknown version {self.version}")
        table = tail[at + 44 + frozen:]
        self.methods = [table[32 * i:32 * i + 32].split(b"\0")[0].decode("latin-1") for i in range(names)]
        self.byte_method = self.version == 8 and names == 4         # 4.22 only
        if self.version >= 4 and at >= 1 and tail[at - 1]:
            raise Encrypted("the list of files is encrypted")
        if frozen and tail[at + 44]:
            raise PakError("frozen list of files (4.25 only) is not supported")
        if size > MAX_INDEX:
            raise PakError("list of files too large")
        r = Reader(self._at(offset, size))
        self.mount, n = r.string(), r.count()
        self.entries: dict[str, Entry] = {}
        if self.version < 10:
            for _ in range(n):
                name = r.string()
                self.entries[self._name(name)] = self._entry(r)
        else:
            self._directory(r)

    def _name(self, name: str) -> str:
        mount = self.mount
        while mount.startswith("../"):
            mount = mount[3:]
        return (mount.rstrip("/") + "/" + name.lstrip("/")).lstrip("/")

    def _entry(self, r: Reader) -> Entry:
        e, start = Entry(), r.at
        e.offset, e.size, e.full = r.get("qqq")
        e.method = r.get("B") if self.byte_method else r.get("I")
        if self.version == 1:
            r.take(8)
        r.take(20)
        e.blocks, e.encrypted, e.block_size = [], False, 0
        if self.version >= 3:
            if e.method:
                e.blocks = [r.get("qq") for _ in range(r.count(16))]
            e.encrypted, e.block_size = bool(r.get("B") & 1), r.get("I")
        if self.version < 5:            # places in the whole file, later: counted from the entry
            e.blocks = [(a - e.offset, b - e.offset) for a, b in e.blocks]
        e.head = r.at - start
        return e

    def _directory(self, r: Reader):
        r.take(8)
        if r.get("I"):
            r.take(36)
        if not r.get("I"):
            raise PakError("the file has no names, only their hashes")
        offset, size = r.get("qq")
        r.take(20)
        packed = r.take(r.count())
        plain = [self._entry(r) for _ in range(r.count(53))]
        if size > MAX_INDEX:
            raise PakError("list of files too large")
        d = Reader(self._at(offset, size))
        for _ in range(d.count(8)):
            folder = d.string()
            for _ in range(d.count(8)):
                name, at = d.string(), d.get("i")
                if at == -0x80000000:
                    continue            # deleted
                if at < 0 and -at > len(plain):
                    raise PakError("points outside the list of files")
                self.entries[self._name(folder.lstrip("/") + name)] = plain[-at - 1] if at < 0 else self._unpack(packed, at)

    def _unpack(self, packed: bytes, at: int) -> Entry:
        r, e = Reader(packed, at), Entry()
        bits = r.get("I")
        e.block_size = (bits & 63) << 11
        if bits & 63 == 63:
            e.block_size = r.get("I")
        e.method, e.encrypted, n = bits >> 23 & 63, bool(bits >> 22 & 1), bits >> 6 & 0xffff
        e.offset = r.get("I" if bits >> 31 & 1 else "q")
        e.full = r.get("I" if bits >> 30 & 1 else "q")
        e.size = r.get("I" if bits >> 29 & 1 else "q") if e.method else e.full
        e.head = 53 + (4 + 16 * n if e.method else 0)
        e.blocks = []
        if n == 1 and not e.encrypted:
            e.blocks = [(e.head, e.head + e.size)]
        elif n:
            place = e.head
            for _ in range(n):
                size = r.get("I")
                e.blocks.append((place, place + size))
                place += size + 15 & ~15 if e.encrypted else size
        return e

    def method_name(self, e: Entry) -> str:
        if not e.method:
            return ""
        if self.methods:
            return self.methods[e.method - 1] if e.method <= len(self.methods) else "?"
        return {1: "Zlib", 2: "Gzip"}.get(e.method, "?")

    def part(self, name: str, start: int, size: int) -> bytes:
        """Some bytes out of the middle, without reading everything where that is possible"""
        e = self.entries[name]
        if e.encrypted or e.method or not 0 <= start <= start + size <= e.size:
            return self.read(name)[start:start + size]
        return self._at(e.offset + e.head + start, size)

    def read(self, name: str) -> bytes:
        e = self.entries[name]
        if e.encrypted:
            raise Encrypted(f"{name} is encrypted")
        if not e.method:
            return self._at(e.offset + e.head, e.size)
        method = self.method_name(e)
        if method.lower() not in ("zlib", "gzip"):
            raise PakError(f"{name}: compression {method} is not supported")
        out, left = [], e.full
        for a, b in e.blocks:
            z = zlib.decompressobj(47)          # zlib or gzip
            try:
                part = z.decompress(self._at(e.offset + a, b - a), max(left, 1))
            except zlib.error as error:
                raise PakError(f"{name}: {error}") from error
            out.append(part)
            left -= len(part)
        if left:
            raise PakError(f"{name}: wrong size after unpacking")
        return b"".join(out)
