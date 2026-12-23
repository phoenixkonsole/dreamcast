"""Virtual file system over the user's own Doom 3 game data.

Mirrors the lookup rules of idFileSystem (engine/neo/framework/FileSystem.cpp):
  * every *.pk4 in the game directory is a zip archive
  * archives are searched in descending name order, so pak008 overrides pak000
  * loose files on disk override everything inside archives
  * lookups are case-insensitive and use forward slashes

A folder can also name archives that lie elsewhere, in PAKS, one per line and
the later ones win: the archives of The Dark Mod and those of one mission.

No game data ships with this project. The user points the converter at their
own retail ("base") or demo ("demo") directory.
"""

from __future__ import annotations

import os
import zipfile
from dataclasses import dataclass


PAKS = "dcpaks.txt"


@dataclass
class Entry:
    name: str          # canonical path as stored (original case)
    size: int
    source: str        # pk4 path or "<disk>"


class GameVFS:
    def __init__(self, gamedir: str):
        self.gamedir = os.path.abspath(gamedir)
        if not os.path.isdir(self.gamedir):
            raise FileNotFoundError(f"game directory not found: {gamedir}")
        self._zips: dict[str, zipfile.ZipFile] = {}
        self._index: dict[str, Entry] = {}
        self.paks: list[str] = sorted(
            (f for f in os.listdir(self.gamedir) if f.lower().endswith(".pk4")),
            key=str.lower,
        )
        listed = os.path.join(self.gamedir, PAKS)
        if os.path.exists(listed):
            with open(listed, encoding="utf-8") as f:
                self.paks += [line.rstrip("\n") for line in f if line.strip()]
        # ascending order, later entries override earlier ones
        for pak in self.paks:
            path = os.path.join(self.gamedir, pak)
            zf = zipfile.ZipFile(path)
            self._zips[path] = zf
            for info in zf.infolist():
                if info.is_dir():
                    continue
                key = info.filename.replace("\\", "/").lower()
                self._index[key] = Entry(info.filename, info.file_size, path)
        for root, _dirs, files in os.walk(self.gamedir):
            for f in files:
                if f.lower().endswith(".pk4") or f == PAKS:
                    continue
                full = os.path.join(root, f)
                rel = os.path.relpath(full, self.gamedir).replace(os.sep, "/")
                self._index[rel.lower()] = Entry(rel, os.path.getsize(full), "<disk>")

    # ------------------------------------------------------------------
    @property
    def flavour(self) -> str:
        """'demo', 'retail' or 'tdm' (The Dark Mod), judged from the directory and pak names."""
        base = os.path.basename(self.gamedir).lower()
        if any(os.path.basename(p).lower().startswith("tdm_base") for p in self.paks):
            return "tdm"
        if base == "demo" or any(p.lower().startswith("demo") for p in self.paks):
            return "demo"
        return "retail"

    def exists(self, name: str) -> bool:
        return name.replace("\\", "/").lower() in self._index

    def entry(self, name: str) -> Entry | None:
        return self._index.get(name.replace("\\", "/").lower())

    def read(self, name: str) -> bytes:
        e = self.entry(name)
        if e is None:
            raise FileNotFoundError(name)
        if e.source == "<disk>":
            with open(os.path.join(self.gamedir, e.name), "rb") as f:
                return f.read()
        return self._zips[e.source].read(e.name)

    def files(self, prefix: str = "", ext: str | tuple[str, ...] | None = None):
        prefix = prefix.lower()
        if isinstance(ext, str):
            ext = (ext,)
        for key in sorted(self._index):
            if not key.startswith(prefix):
                continue
            if ext and not key.endswith(tuple(e.lower() for e in ext)):
                continue
            yield self._index[key]

    def close(self):
        for zf in self._zips.values():
            zf.close()
