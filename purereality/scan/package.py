"""Reads the lists of an Unreal Engine 4 package (.uasset or .umap with .uexp) and finds the bytecode of its functions.

Only packages as games ship them ("cooked"). (c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import struct
from collections import namedtuple

from pak import PakError, Reader

MAGIC, NATIVE, NET, END_OF_SCRIPT = 0x9E2A83C1, 0x400, 0x40, 0x53
Import = namedtuple("Import", "package kind outer name")
Export = namedtuple("Export", "kind outer name size offset parent template", defaults=(0,))
Script = namedtuple("Script", "name memory code flags start")   # memory: bytes once loaded; start: where the code is in the object


class Package:
    def __init__(self, head: bytes):
        r = Reader(head)
        if r.get("I") != MAGIC:
            raise PakError("not a package")
        legacy = r.get("i")
        if legacy < -7:
            raise PakError("package of Unreal Engine 5")
        if legacy > -2:
            raise PakError("package of an older engine")
        if legacy != -4:
            r.take(4)
        self.version = r.get("i")
        r.take(4)
        if legacy <= -2:
            n = r.count(8)
            for _ in range(n):
                if legacy == -2:
                    r.take(8)
                else:
                    r.take(20)
                    if legacy > -6:
                        r.string()
        v = self.version or 10 ** 6             # shipped games leave the version out
        self.header = r.get("i")
        r.string()
        self.flags = r.get("I")
        names, names_at = r.get("ii")
        if v >= 516 and not self.flags & 0x80000000:
            r.string()
        if v >= 459:
            r.take(8)
        exports, exports_at, imports, imports_at = r.get("iiii")
        self._after, self._legacy = Reader(head, r.at), legacy
        self.names = self._names(head, names, names_at, v)
        self.imports = self._imports(head, imports, imports_at, exports_at)
        self.exports = self._exports(head, exports, exports_at)

    @property
    def bulk(self) -> int:
        """Where the large data of the file begins, which other offsets count from."""
        for more in (0, 4, 8):                  # one list more since about 4.13
            r = Reader(self._after.data, self._after.at)
            try:
                r.take(4 + 8 + more + 4 + 16)
                r.take(8 * r.count(8))
                for _ in range(2):              # versions of the engine
                    r.take(10)
                    r.string()
                r.take(4)
                if r.get("i"):
                    continue
                r.take(4)
                for _ in range(r.count(4)):
                    r.string()
                if self._legacy > -7:
                    r.take(4)
                r.take(4)
                at = r.get("q")
                if self.header <= at < 1 << 40 and at >= max((e.offset + e.size for e in self.exports), default=0):
                    return at
            except PakError:
                pass
        raise PakError("start of the large data not found")

    @staticmethod
    def _start(head, n, at, least):
        if n < 0 or not 0 <= at <= len(head) or n * least > len(head) - at:
            raise PakError("lists of the package are damaged")
        return Reader(head, at)

    def _names(self, head, n, at, v):
        r, names = self._start(head, n, at, 4), []
        for _ in range(n):
            names.append(r.string())
            if v >= 504:
                r.take(4)
        return names

    def _name(self, r: Reader) -> str:
        i, number = r.get("ii")
        if not 0 <= i < len(self.names):
            raise PakError("name outside the list")
        return self.names[i] + (f"_{number - 1}" if number else "")

    def _imports(self, head, n, at, end):
        stride = 36 if n and (end - at) // n == 36 else 28
        out = []
        for i in range(n):
            r = self._start(head, 1, at + i * stride, stride)
            out.append(Import(self._name(r), self._name(r), r.get("i"), self._name(r)))
        return out

    def _exports(self, head, n, at):
        """Records grew from 64 to 104 bytes over the versions. The right size is the one with which the data of
        all objects lies one after the other."""
        self._start(head, n, at, 64)
        if not n:
            return []
        for stride in (104, 96, 92, 72, 68, 64):
            try:
                out = [self._export(Reader(head, at + i * stride), stride) for i in range(n)]
            except PakError:
                continue
            places = sorted((e.offset, e.size) for e in out)
            if places[0][0] >= self.header and all(s >= 0 and p + s <= q for (p, s), (q, _) in zip(places, places[1:])):
                return out
        raise PakError("list of objects in an unknown form")

    def _export(self, r: Reader, stride: int) -> Export:
        kind = r.get("i")
        parent = r.get("i")
        template = r.get("i") if stride >= 96 else 0        # where its values come from if it has none of its own
        outer, name = r.get("i"), self._name(r)
        r.take(4)
        size, offset = r.get("qq" if stride >= 104 else "ii")
        return Export(kind, outer, name, size, offset, parent, template)

    def name_of(self, i: int) -> str:
        """Name of an object: above 0 its own, below 0 an import."""
        if i > 0 and i <= len(self.exports):
            return self.exports[i - 1].name
        if i < 0 and -i <= len(self.imports):
            return self.imports[-i - 1].name
        return "Class" if i == 0 else "?"

    def module(self, imp: Import) -> str:
        """The package an import comes from, such as /Script/Engine."""
        for _ in range(16):
            if imp.outer == 0:
                return imp.name
            if imp.outer > 0 or -imp.outer > len(self.imports):
                return "?"
            imp = self.imports[-imp.outer - 1]
        return "?"

    def body(self, e: Export, head: bytes, rest: bytes) -> bytes:
        # older versions keep everything in one file, later ones the objects in the .uexp
        data, at = (head, e.offset) if len(head) > self.header else (rest, e.offset - self.header)
        if at < 0 or e.size < 0 or at + e.size > len(data):
            raise PakError("data of the objects missing (.uexp)")
        return data[at:at + e.size]

    def scripts(self, head: bytes, rest: bytes) -> tuple[list[Script], list[str]]:
        """The functions with their bytecode, and the names of those which could not be read."""
        found, failed = [], []
        for e in self.exports:
            if self.name_of(e.kind) in ("Function", "DelegateFunction", "SparseDelegateFunction"):
                s = self.script(e.name, self.body(e, head, rest))
                (found if s else failed).append(s or e.name)
        return found, failed


    def script(self, name: str, body: bytes) -> Script | None:
        found = find_scripts(name, body)
        if len(found) > 1:                      # numbers that fit by chance; only the true code can be taken apart
            from kismet import decode_any
            for s in found:
                try:
                    decode_any(self, s.code, s.memory)
                    return s
                except PakError:
                    pass
        return found[0] if found else None


def find_scripts(name: str, b: bytes) -> list[Script]:
    """What stands before the code differs from version to version, what follows does not: flags (4 bytes), for
    network functions 2 more, then the function of the event graph and the place in it (8). So look from the end."""
    out = []
    for tail in (12, 14):
        end = len(b) - tail
        if end < 8:
            continue
        flags = struct.unpack_from("<I", b, end)[0]
        if bool(flags & NET) != (tail == 14):
            continue
        if b[end - 1] == END_OF_SCRIPT:
            for at in range(end - 9, -1, -1):
                memory, size = struct.unpack_from("<ii", b, at)
                if size == end - at - 8 and size <= 8 * memory and memory <= 8 * size + 64:
                    out.append(Script(name, memory, b[at + 8:end], flags, at + 8))
        elif b[end - 8:end] == bytes(8):        # no code: native, or only a signature
            out.append(Script(name, 0, b"", flags, end))
    return out
