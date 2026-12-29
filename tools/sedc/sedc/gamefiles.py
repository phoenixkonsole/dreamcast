"""The files of the player's own copy: the .gro archives (zip) of the game
folder and loose files, which win like in the game. Names ignore case."""
from __future__ import annotations

import os
import zipfile


class GameFiles:
    def __init__(self, folder: str):
        self.folder = folder
        self.entries: dict[str, tuple] = {}
        archives = sorted((f for f in os.listdir(folder) if f.lower().endswith(".gro")), key=str.lower)
        for name in archives:
            z = zipfile.ZipFile(os.path.join(folder, name))
            for i in z.infolist():
                if not i.is_dir():
                    self._add(i.filename, (z, i))
        for sub in ("Classes", "Data", "Fonts", "Levels", "Models", "Animations", "Music", "Shaders", "Sounds",
                    "Textures", "Scripts", "Controls", "Demos"):
            for real in os.listdir(folder):
                if real.lower() != sub.lower():
                    continue
                for root, _, files in os.walk(os.path.join(folder, real), followlinks=True):
                    for f in files:
                        full = os.path.join(root, f)
                        self._add(sub + "/" + os.path.relpath(full, os.path.join(folder, real)), full)

    def _add(self, name: str, where) -> None:
        name = name.replace("\\", "/")
        self.entries[name.lower()] = (name, where)

    def names(self) -> list[str]:
        return sorted((n for n, _ in self.entries.values()), key=str.lower)

    def __contains__(self, name: str) -> bool:
        return name.replace("\\", "/").lower() in self.entries

    def read(self, name: str) -> bytes:
        where = self.entries[name.replace("\\", "/").lower()][1]
        if isinstance(where, str):
            with open(where, "rb") as f:
                return f.read()
        return where[0].read(where[1])
