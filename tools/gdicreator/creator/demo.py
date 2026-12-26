"""Fetches the free Doom 3 demo of id Software. (c) 2026 Pascal Papara. GPL v3.

The unchanged installer for Linux comes from public mirrors straight to the
computer of the player; this program does not contain or pass on any of it.
The player has to accept the licence in it, as in the installer. The file is
a shell script with a .tar.gz behind it: it is only read, never run.
"""

from __future__ import annotations

import hashlib
import os
import ssl
import tarfile
import urllib.error
import urllib.request

from .build import Cancelled, DataError
from .lang import tr

FILE = "doom3-linux-1.1.1286-demo.x86.run"
SIZE = 485257318
SHA256 = "b42260fd08feb13c2f035a3746f8c1e3472151f0f781b8a2d1da231dae818083"
ARCHIVE = SIZE - 485248552              # where the .tar.gz starts
SOURCES = (
    "https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/doom3/linux/" + FILE,
    "https://archive.org/download/doom3-linux-1.1.1286-demo.x86/" + FILE,
)
BLOCK = 1 << 20


def _context():
    try:
        import certifi              # Python finds no certificates of the system on macOS
        context = ssl.create_default_context()
        context.load_verify_locations(certifi.where())
        return context
    except ImportError:
        return ssl.create_default_context()


def _checksum(path, cancelled) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while block := f.read(BLOCK):
            if cancelled():
                raise Cancelled()
            h.update(block)
    return h.hexdigest()


def _download(path, progress, line, cancelled, sources=None, size=None, sha256=None, first=0):
    """Doom 3's demo, or another file with these addresses, size and checksum. first: where it starts inside of a larger file"""
    sources, size, sha256 = sources or SOURCES, size or SIZE, sha256 or SHA256
    part = path + ".part"
    if os.path.isfile(part) and os.path.getsize(part) > size:
        os.remove(part)
    problem = ""
    for url in sources:
        have = os.path.getsize(part) if os.path.isfile(part) else 0
        try:
            if have < size:
                line(tr("Downloading the demo from {}", url))
                request = urllib.request.Request(url, headers={"User-Agent": "Doom3DC-Creator"})
                if first:
                    request.add_header("Range", f"bytes={first + have}-{first + size - 1}")
                elif have:
                    request.add_header("Range", f"bytes={have}-")
                with urllib.request.urlopen(request, timeout=30, context=_context()) as answer:
                    if answer.status != 206:
                        if first:
                            raise ValueError(tr("the server sends whole files only"))
                        have = 0                    # the server starts at the beginning
                    with open(part, "ab" if have else "wb") as f:
                        while have < size and (block := answer.read(BLOCK)):
                            if cancelled():
                                raise Cancelled()   # the next attempt goes on from here
                            f.write(block)
                            have += len(block)
                            progress(.95 * have / size, tr("Downloading the demo"))
            if have == size and _checksum(part, cancelled) == sha256:
                os.replace(part, path)
                return
            if have >= size:
                os.remove(part)
                problem = tr("the checksum is wrong")
            else:
                problem = tr("the connection broke off")
        except (urllib.error.URLError, OSError, ValueError) as e:
            if isinstance(e, OSError) and not isinstance(e, (urllib.error.URLError, TimeoutError, ConnectionError)):
                raise                               # disk full, for example
            problem = str(getattr(e, "reason", "") or e)
        line(f"{url}: {problem}")
    raise DataError(tr("The demo could not be downloaded: {}", problem))


def fetch(folder, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with demo00.pk4, downloaded when it isn't there yet. accept( licence text ) asks the player."""
    data = os.path.join(folder, "demo")
    pak = os.path.join(data, "demo00.pk4")
    if os.path.isfile(pak):
        return data
    os.makedirs(data, exist_ok=True)
    installer = os.path.join(folder, FILE)
    if not (os.path.isfile(installer) and _checksum(installer, cancelled) == SHA256):
        _download(installer, progress, line, cancelled)
    progress(.95, tr("Unpacking the demo"))
    with open(installer, "rb") as f:
        f.seek(ARCHIVE)
        with tarfile.open(fileobj=f, mode="r|gz") as tar:
            for member in tar:
                name = member.name.removeprefix("./")
                if cancelled():
                    raise Cancelled()
                if name == "License.txt":
                    text = tar.extractfile(member).read()
                    if not accept(text.decode("cp1252", "replace").replace("\r\n", "\n")):
                        raise Cancelled()
                    with open(os.path.join(data, "License.txt"), "wb") as out:
                        out.write(text)
                elif name == "demo/demo00.pk4":
                    if not os.path.isfile(os.path.join(data, "License.txt")):
                        raise DataError(tr("The demo could not be downloaded: {}", "License.txt"))
                    source = tar.extractfile(member)
                    with open(pak + ".part", "wb") as out:
                        done = 0
                        while block := source.read(BLOCK):
                            if cancelled():
                                raise Cancelled()
                            out.write(block)
                            done += len(block)
                            progress(.95 + .05 * done / member.size, tr("Unpacking the demo"))
                    os.replace(pak + ".part", pak)
                    break
    if not os.path.isfile(pak):
        raise DataError(tr("The demo could not be downloaded: {}", "demo00.pk4"))
    os.remove(installer)
    progress(1, tr("Done"))
    return data
