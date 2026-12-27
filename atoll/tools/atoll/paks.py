"""The files of an installed game: folders and .pak archives (ZIP) as one tree, names in lower case with /. (c) 2026 Pascal Papara. GPL v3."""
from __future__ import annotations

import os
import zipfile
import zlib

BIGGEST = 96 << 20


class Files:
    def __init__(self, *places):
        self.where, self.zips, self.skipped = {}, [], []
        for place in places:
            if os.path.isfile(place):
                self._open(place, "")
                continue
            for folder, _, names in os.walk(place):
                for n in sorted(names):
                    path = os.path.join(folder, n)
                    if n.lower().endswith(".pak"):
                        self._open(path, "")
                    else:
                        self.where[_clean(os.path.relpath(path, place))] = path

    def _open(self, path, root):
        try:
            z = zipfile.ZipFile(path)
        except (zipfile.BadZipFile, OSError):
            self.skipped.append(path)
            return
        self.zips.append(z)
        for i in z.infolist():
            if not i.is_dir():
                self.where[root + _clean(i.filename)] = (z, i)

    def names(self, end="", part=""):
        return sorted(n for n in self.where if n.endswith(end) and part in n)

    def read(self, name):
        """None where there is no such file or it cannot be read"""
        w = self.where.get(_clean(name))
        try:
            if w is None:
                return None
            if isinstance(w, str):
                with open(w, "rb") as f:
                    return f.read(BIGGEST)
            z, i = w
            return None if i.flag_bits & 1 or i.file_size > BIGGEST else z.read(i)
        except (zipfile.BadZipFile, zlib.error, NotImplementedError, EOFError, OSError):
            return None


def _clean(n):
    n = n.replace("\\", "/").lower().lstrip("/")
    while n.startswith("./"):
        n = n[2:]
    n = n[5:] if n.startswith("game/") else n
    parts = n.split("/", 2)
    return parts[2] if len(parts) == 3 and parts[0] == "levels" else n              # a level.pak holds its files without the way to it
