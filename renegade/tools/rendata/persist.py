"""Reads what the save system of Renegade writes: levels (.lsd, .ldd) and definitions (.ddb).

A chunk has parts or data. Data is often a row of small records: id, length, bytes.
"""
import struct

from .w3d import chunks


class Chunk:
    def __init__(self, data, kind, start, end, parts):
        self.kind, self.raw = kind, data[start:end]
        self.parts = [Chunk(data, *c) for c in chunks(data, start, end)] if parts else []
        self._records = None

    def __iter__(self):
        return iter(self.parts)

    def find(self, kind):
        """the first part with this id, at any depth"""
        return next(self.all(kind), None)

    def all(self, kind):
        for p in self.parts:
            if p.kind == kind:
                yield p
            yield from p.all(kind)

    @property
    def records(self):
        """[(id, bytes)] or None if this is something else"""
        if self._records is None and not self.parts:
            out, i, d = [], 0, self.raw
            while i + 2 <= len(d) and i + 2 + d[i + 1] <= len(d):
                out.append((d[i], d[i + 2:i + 2 + d[i + 1]]))
                i += 2 + d[i + 1]
            self._records = out if i == len(d) else None
        return self._records

    def get(self, number, kind="raw", default=None):
        for n, v in self.records or ():
            if n == number:
                if kind == "raw":
                    return v
                if kind == "s":
                    return v.split(b"\0")[0].decode("latin-1")
                x = struct.unpack("<" + kind, v[:struct.calcsize("<" + kind)])
                return x[0] if len(x) == 1 else x
        return default

    def leaves(self):
        if not self.parts:
            yield self
        for p in self.parts:
            yield from p.leaves()


def read(data):
    return [Chunk(data, *c) for c in chunks(data)]
