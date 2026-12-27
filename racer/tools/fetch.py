#!/usr/bin/env python3
"""usage: fetch.py FOLDER [data]
Downloads the source code of Racer 0.5 (or, with "data", its cars and tracks) from racer.nl, checks and unpacks it.

Racer is (c) Ruud van Gaal / Dolphinity. Its source may be used in non-commercial software, and its files may be
passed on without a charge, see ../LICENSE. The port asks for them here instead of keeping copies.

(c) 2026 Pascal Papara. MIT licence, see ../LICENSE."""
import hashlib
import io
import os
import sys
import tarfile
import urllib.request

FILES = {
    "source": ("http://www.racer.nl/download/source/rr_src.tar.gz", 1142397,
               "ae69100ac3cebca4af9da160da4a9764b3d3e9870430c757b1382ed8fdd0e036"),
    "data": ("http://www.racer.nl/download/v050/rr_data0.5.0.tgz", 8197224,
             "f3e4cc84a324ee027d5d0c1cdd07771093a6290b965549012875c902b0b19483"),
}
# what a compiler of today does not take
CHANGES = [("src/libs/d3/itriobbf.cpp", b"sign0##side", b"sign0 side"), ("src/libs/d3/itriobbf.cpp", b"sign1##side", b"sign1 side")]


def fetch(what: str, folder: str, progress=lambda done, total: None):
    url, size, want = FILES[what]
    # the server turns away the name Python gives itself
    with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "racer-dc"}), timeout=60) as r:
        data = bytearray()
        while part := r.read(1 << 16):
            data += part
            progress(len(data), size)
            if len(data) > size:
                break
    if hashlib.sha256(data).hexdigest() != want:
        raise ValueError(f"{url} is not the file this program knows")
    with tarfile.open(fileobj=io.BytesIO(data)) as t:
        t.extractall(folder, filter="data")
    if what == "source":
        for name, old, new in CHANGES:
            path = os.path.join(folder, name)
            with open(path, "rb") as f:
                text = f.read()
            with open(path, "wb") as f:
                f.write(text.replace(old, new))


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    os.makedirs(sys.argv[1], exist_ok=True)
    fetch("data" if sys.argv[2:] == ["data"] else "source", sys.argv[1])
