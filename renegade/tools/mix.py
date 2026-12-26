#!/usr/bin/env python3
"""Reads the archives of Renegade (.mix, .dat, .dbs: "MIX1").

    mix.py ARCHIVE                    lists the files
    mix.py ARCHIVE FOLDER [PATTERN]   unpacks them
"""
import fnmatch
import os
import struct
import sys
import zlib


class Mix:
    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            magic, info, names = struct.unpack("<4sii", f.read(12))
            if magic != b"MIX1":
                raise ValueError(f"{path} is not an archive of Renegade")
            f.seek(info)
            count, = struct.unpack("<i", f.read(4))
            entries = [struct.unpack("<III", f.read(12)) for _ in range(count)]
            f.seek(names)
            f.read(4)
            self.files = {}
            # the order of the names is not always that of the entries: only the checksum counts
            entry = {crc: (offset, size) for crc, offset, size in entries}
            for _ in range(count):
                name = f.read(f.read(1)[0]).split(b"\0")[0]
                found = entry.get(zlib.crc32(name.upper()))
                if not found:
                    raise ValueError(f"{path}: no file for the name {name!r}")
                self.files[name.decode("latin-1").lower()] = (*found, name.decode("latin-1"))

    def read(self, name):
        offset, size, _ = self.files[name.lower()]
        with open(self.path, "rb") as f:
            f.seek(offset)
            return f.read(size)


class Files:
    """Several archives, the first one with a file wins."""

    def __init__(self, *paths):
        self.mixes = [Mix(p) for p in paths]

    def __contains__(self, name):
        return any(name.lower() in m.files for m in self.mixes)

    def names(self):
        return sorted({n for m in self.mixes for n in m.files})

    def read(self, name):
        for m in self.mixes:
            if name.lower() in m.files:
                return m.read(name)
        raise KeyError(name)


if __name__ == "__main__":
    mix = Mix(sys.argv[1])
    pattern = sys.argv[3].lower() if len(sys.argv) > 3 else "*"
    for name, (offset, size, _) in sorted(mix.files.items()):
        if not fnmatch.fnmatch(name, pattern):
            continue
        if len(sys.argv) > 2:
            os.makedirs(sys.argv[2], exist_ok=True)
            with open(os.path.join(sys.argv[2], os.path.basename(name.replace("\\", "/"))), "wb") as out:
                out.write(mix.read(name))
        else:
            print(f"{size:9} {name}")
