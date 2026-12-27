"""Finds the files of the game: in a folder, in a ZIP, in the self-extracting demo, also when that is cut into parts.

Nothing is run and nothing is written. (c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import io
import os
import re
import zipfile

LARGEST = 400 << 20                     # bytes of one file we are ready to read


class Parts(io.RawIOBase):
    """several files one behind the other, as one"""

    def __init__(self, paths):
        self.files = [open(p, "rb") for p in paths]
        self.ends, at = [], 0
        for p in paths:
            at += os.path.getsize(p)
            self.ends.append(at)
        self.at, self.size = 0, at

    def readable(self):
        return True

    def seekable(self):
        return True

    def tell(self):
        return self.at

    def seek(self, to, whence=0):
        self.at = max(0, to + (0, self.at, self.size)[whence])
        return self.at

    def readinto(self, b):
        k = next((i for i, e in enumerate(self.ends) if self.at < e), None)
        if k is None:
            return 0
        self.files[k].seek(self.at - (self.ends[k - 1] if k else 0))
        n = self.files[k].readinto(memoryview(b)[:self.ends[k] - self.at])
        self.at += n
        return n

    def close(self):
        for f in self.files:
            f.close()
        super().close()


class Source:
    """names in lower case with / -> their bytes; of two with the same name the first one counts"""

    def __init__(self, places):
        self.found, self.open_ = {}, []
        for p in places:
            if os.path.isdir(p):
                self._folder(p)
            elif os.path.isfile(p):
                self._file(p, sorted(os.listdir(os.path.dirname(os.path.abspath(p)))))

    def _folder(self, top):
        for root, dirs, files in os.walk(top):
            dirs.sort()
            files.sort()
            for n in files:
                path = os.path.join(root, n)
                self.found.setdefault(os.path.relpath(path, top).replace(os.sep, "/").lower(), (None, path))
            for n in files:
                self._file(os.path.join(root, n), files)

    def _file(self, path, beside):
        low = path.lower()
        try:
            if m := re.search(r"([^/\\]*)\.001$", low):
                stem = re.sub(r"^[0-9a-f]{8}-", "", m[1])            # uploads get a number of their own in front
                parts = sorted((n for n in beside if re.fullmatch(r"(?:[0-9a-f]{8}-)?" + re.escape(stem) + r"\.\d{3}", n.lower())), key=lambda n: n[-3:])
                if [int(n[-3:]) for n in parts] != list(range(1, len(parts) + 1)):
                    raise ValueError(f"parts of {stem} are missing")
                self._zip(io.BufferedReader(Parts([os.path.join(os.path.dirname(path), n) for n in parts]), 1 << 20))
            elif low.endswith((".zip", ".exe")) and zipfile.is_zipfile(path):
                self._zip(path)
        except zipfile.BadZipFile:
            pass

    def _zip(self, f, depth=0):
        z = zipfile.ZipFile(f)
        self.open_.append(z)
        inner = []
        for i in z.infolist():
            if not i.is_dir() and i.file_size <= LARGEST:
                self.found.setdefault(i.filename.replace("\\", "/").lower(), (z, i))
                if i.filename.lower().endswith(".zip"):
                    inner.append(i)
        for i in inner if depth < 2 else ():
            with z.open(i) as g:
                self._zip(io.BytesIO(g.read()), depth + 1)

    def names(self, pattern):
        """the names that end like this"""
        r = re.compile(r"(?:.*/)?" + pattern + "$")
        return sorted(n for n in self.found if r.match(n))

    def read(self, name):
        z, at = self.found[name]
        if z:
            return z.read(at)
        with open(at, "rb") as f:
            return f.read(LARGEST)

    def one(self, pattern):
        n = self.names(pattern)
        return self.read(n[0]) if n else None
