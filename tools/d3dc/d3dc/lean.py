"""One small archive with what the engine still reads from the original data.

Textures, sounds, models, animations and maps are converted; the disc needs
the rest: declarations, menus, fonts, strings, map scripts. The Dark Mod has
1.8 GB in 60 archives, more than a GD-ROM, and each of their 30,000 file
names would take memory on the Dreamcast.
"""
from __future__ import annotations

import os
import zipfile

from .vfs import GameVFS

# converted, or for the PC and the editors only
DROP = {".tga", ".dds", ".jpg", ".png", ".bmp", ".ogg", ".wav", ".roq", ".avi",
        ".lwo", ".ase", ".ma", ".md5mesh", ".md5anim", ".md5camera_txt",
        ".map", ".proc", ".bak", ".darkradiant", ".lin", ".pfb",
        ".psd", ".ttf", ".zip", ".vfp", ".vp", ".vfp_prev", "", ".exe", ".dll", ".so", ".pdf", ".html", ".doc", ".vmap", ".pk4"}


# read by the PC build that compiles the scripts and finishes the static models
MODELS = (".lwo", ".ase", ".ma", ".md5mesh", ".md5anim")


def wanted(name: str, models: bool = False) -> bool:
    low = name.lower()
    ext = os.path.splitext(low)[1]
    if models and ext in MODELS:
        return True
    if low in ("binary.conf", "addon.conf"):         # mark special archives
        return False
    if ext == ".cm" and low.startswith("maps/"):     # those of models are small and stay
        return False
    return ext not in DROP and not ext.startswith(".aas") and not low.startswith(("dds/", "env/", "savegames/"))


def write(vfs: GameVFS, path: str, models: bool = False) -> dict:
    """Same content every time: names sorted, no time stamps."""
    n = size = 0
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=1 if models else 9) as z:
        for e in vfs.files():
            if e.source == "<disk>" or not wanted(e.name, models):
                continue
            data = vfs.read(e.name)
            info = zipfile.ZipInfo(e.name.replace("\\", "/"), (1999, 9, 9, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, data)
            n += 1
            size += len(data)
    return {"files": n, "bytes": size, "packed": os.path.getsize(path)}


# read again one by one while the game runs (idDeclLocal::GetText)
TEXTS = (".mtr", ".def", ".prt", ".af", ".sndshd", ".skin", ".fx", ".pda")


def texts(pack: str, overlay: str) -> int:
    """The declarations of the archive once more, not packed: the engine reads
    all of them from the archive at the start, but one of them in the middle
    of a fight directly from where it is in the file."""
    size = 0
    with zipfile.ZipFile(pack) as z:
        for n in z.namelist():
            if n.lower().endswith(TEXTS) and ".." not in n.split("/"):
                path = os.path.join(overlay, "dctext", *n.lower().strip("/").split("/"))
                os.makedirs(os.path.dirname(path), exist_ok=True)
                data = z.read(n)
                with open(path, "wb") as f:
                    f.write(data)
                size += len(data)
    return size
