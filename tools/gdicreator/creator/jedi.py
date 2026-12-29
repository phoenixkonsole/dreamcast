"""Jedi Outcast and Jedi Academy, each from the free demo for a single player.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

The unchanged installer comes from the Internet Archive straight to the
computer of the player, who has to accept the licence in it. It is only read,
never run. The licences do not allow to pass the demos on in another form: the
discs are only for the player.
"""

from __future__ import annotations

import io
import os
import shutil
import sys
import tempfile
import zipfile
import zlib

from . import demo, image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "jediknight", "tools"))

PAK = "assets0.pk3"


class Game:
    """what jk2.py and ja.py offer as a module"""

    def __init__(self, key, name, short, label, folder, url, size, sha256, licence, pak, own, full):
        self.NAME, self.key, self.short, self.label, self.folder = name, key, short, label, folder
        self.url, self.size, self.sha256, self.licence, self.pak = url, size, sha256, licence, pak
        self.own, self.full = own, full             # a level of the demo, one that only the full game has
        self.FOLDER = os.path.join(RESOURCES, key)

    def unpack(self, path, data, accept, progress, cancelled):
        from jkdata.installer import Cabinet, Shield
        work = tempfile.mkdtemp(prefix="unpack-", dir=data)
        done = 0

        def step(size):
            nonlocal done
            if cancelled():
                raise Cancelled()
            done += size
            progress(min(.9 + .1 * done / (2 * self.size), 1), tr("Unpacking the demo"))
        try:
            with open(path, "rb") as f:
                box, text, target = Cabinet(f), io.BytesIO(), os.path.join(data, PAK)
                if self.licence in box.files:
                    box.extract({self.licence: text}, step)
                    parts = None
                else:
                    names = [n for n in box.files if os.path.basename(n) in ("data1.hdr", "data1.cab", "data2.cab")]
                    files = {n: open(os.path.join(work, os.path.basename(n)), "wb") for n in names}
                    try:
                        box.extract(files, step)
                    finally:
                        for out in files.values():
                            out.close()

                    def opened(name):
                        return open(os.path.join(work, name), "rb")
                    with opened("data1.hdr") as h:
                        parts = Shield(h.read(), opened)
                    parts.extract(self.licence, text)
                text = text.getvalue()
                if not accept(text.decode("cp1252", "replace").replace("\r\n", "\n")):
                    raise Cancelled()
                with open(os.path.join(data, "License.txt"), "wb") as out:
                    out.write(text)
                with open(target + ".part", "wb") as out:
                    if parts:
                        parts.extract(self.pak, out, step)
                    else:
                        box.extract({self.pak: out}, step)
                os.replace(target + ".part", target)
        except (ValueError, KeyError, OSError, zlib.error) as e:
            if isinstance(e, OSError):
                raise
            raise DataError(tr("The demo could not be downloaded: {}", e)) from None
        finally:
            shutil.rmtree(work, ignore_errors=True)

    def fetch(self, folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
        """The folder with the archive of the demo, downloaded when it is not there yet. accept( licence text ) asks."""
        data = os.path.join(folder, self.folder)
        if os.path.isfile(os.path.join(data, PAK)):
            return data
        os.makedirs(data, exist_ok=True)
        path = os.path.join(data, "demo.exe")
        if not (os.path.isfile(path) and os.path.getsize(path) == self.size and demo._checksum(path, cancelled) == self.sha256):
            demo._download(path, progress, line, cancelled, (self.url,), self.size, self.sha256)
        self.unpack(path, data, accept, progress, cancelled)
        os.remove(path)
        progress(1, tr("Done"))
        return data

    def find(self, path: str) -> str | None:
        if os.path.isfile(path):
            path = os.path.dirname(os.path.abspath(path))
        for root, dirs, files in os.walk(path):
            if os.path.relpath(root, path).count(os.sep) >= 2:
                dirs[:] = []
            name = next((f for f in files if f.lower() == PAK), None)
            if not name:
                continue
            try:
                with zipfile.ZipFile(os.path.join(root, name)) as z:
                    names = {n.lower() for n in z.namelist()}
            except zipfile.BadZipFile:
                raise DataError(tr("The game data in {} is damaged.", root)) from None
            if self.full in names:
                raise DataError(tr("Only the free demo of {} works, not the full game.", self.NAME))
            if self.own in names:
                return root
        return None

    def list_maps(self, folder: str) -> list[str]:
        return []           # the menu of the game has them

    def _read(self, name: str) -> bytes:
        with open(os.path.join(self.FOLDER, name), "rb") as f:
            return f.read()

    def build(self, source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
              cancelled=lambda: False, accept=None) -> list[str]:
        """Makes the images and returns them. source: folder with the demo, "" downloads it and asks accept( licence )"""
        from jkdata import sounds
        from jkdata.convert import convert_pack
        start = 0.0
        if not source:
            start = .3
            source = self.fetch(target, accept, lambda part, text: progress(start * part, text), line, cancelled)
        os.makedirs(target, exist_ok=True)
        pack = os.path.join(source, next(f for f in os.listdir(source) if f.lower() == PAK))
        boot, ip_bin = self._read("1ST_READ.BIN"), self._read("IP.BIN")
        os.environ.setdefault("ADPCM_WASM", os.path.join(RESOURCES, "adpcm.wasm"))

        def step(a, b, text):
            def report(done, total):
                if cancelled():
                    raise Cancelled()
                progress(min(a + (b - a) * done / max(total, 1), b), text)
            report(0, 1)
            return report
        work = tempfile.mkdtemp(prefix=self.key + "-", dir=target)
        try:
            middle = start + (.9 - start) * .6
            convert_pack(pack, os.path.join(work, PAK), None, step(start, middle, tr("Converting textures and models")),
                         lambda text: line(tr("Warning: {}", text)))
            sounds.build(pack, work, None, step(middle, .9, tr("Converting sounds and music")))
            files = {}
            for root, _, names in os.walk(work):
                for name in names:
                    path = os.path.join(root, name)
                    files["demo/" + os.path.relpath(path, work).replace(os.sep, "/")] = path
            base = os.path.join(target, self.short)
            note = f"{self.NAME} DEMO for Dreamcast. Do not distribute: contains game data of LucasArts and Raven Software.\r\n"
            formats = [f for f in FORMATS if f in formats]
            made = []
            for n, fmt in enumerate(formats):
                part = .1 / len(formats)
                report = step(.9 + n * part, .9 + (n + 1) * part, tr("Writing {}", fmt.upper()))
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, self.label, note.encode()))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, self.label))
                else:
                    made += image.write_cd_tracks(base, files, boot, ip_bin, report, self.label)
        finally:
            shutil.rmtree(work, ignore_errors=True)
        progress(1, tr("Done"))
        return made
