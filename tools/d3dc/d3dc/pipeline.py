"""Conversion steps that turn the user's game data into Dreamcast data."""

from __future__ import annotations

import json
import os
from collections import Counter, defaultdict

from . import images, pvr
from .materials import Material, parse_materials
from .vfs import GameVFS

CATEGORIES = {
    "textures": ("textures/", "dds/textures/"),
    "models": ("models/", "dds/models/"),
    "maps": ("maps/",),
    "sound": ("sound/",),
    "guis": ("guis/", "dds/guis/"),
    "scripts": ("script/",),
    "decls": ("materials/", "def/", "skins/", "particles/", "fx/", "af/",
              "sound/", "newpdas/", "pdas/", "emails/", "video/", "lights/"),
    "video": ("video/",),
}


def scan(vfs: GameVFS) -> dict:
    """Inventory of the user's data: sizes per category and file type."""
    by_ext: Counter = Counter()
    size_ext: Counter = Counter()
    by_top: Counter = Counter()
    maps = []
    for e in vfs.files():
        low = e.name.lower()
        ext = os.path.splitext(low)[1] or "<none>"
        by_ext[ext] += 1
        size_ext[ext] += e.size
        by_top[low.split("/")[0]] += e.size
        if low.startswith("maps/") and low.endswith(".map"):
            maps.append(e.name)
    return {
        "flavour": vfs.flavour,
        "paks": vfs.paks,
        "files": sum(by_ext.values()),
        "bytes": sum(size_ext.values()),
        "by_ext": {k: [by_ext[k], size_ext[k]] for k in sorted(size_ext, key=size_ext.get, reverse=True)},
        "by_top": dict(by_top.most_common()),
        "maps": sorted(maps),
    }


def load_materials(vfs: GameVFS) -> dict[str, Material]:
    mats: dict[str, Material] = {}
    for e in vfs.files("materials/", ".mtr"):
        text = vfs.read(e.name).decode("latin-1")
        for m in parse_materials(text, e.name):
            # like idDeclManager: first definition wins, later dupes ignored
            mats.setdefault(m.name.lower(), m)
    return mats


def _out_name(image_expr) -> str:
    """Stable file name for a converted image program."""
    s = str(image_expr)
    if image_expr.func is None:
        return s.lower() + ".dt"
    return "prog/" + images.compressed_name(s)[4:-4].lower().replace(" ", "_") + ".dt"


def convert_textures(vfs: GameVFS, outdir: str, policy: pvr.TexturePolicy,
                     only: str | None = None, limit: int | None = None,
                     log=print) -> dict:
    """Convert every image referenced by a material."""
    mats = load_materials(vfs)
    jobs: dict[str, tuple] = {}
    for m in mats.values():
        if only and not m.name.lower().startswith(only.lower()):
            continue
        for st in m.stages:
            if st.image is None:
                continue
            kind = {"diffusemap": "diffuse", "bumpmap": "bump",
                    "specularmap": "specular"}.get(st.blend, "diffuse")
            if m.name.lower().startswith("guis/"):
                kind = "gui"
            if m.is_light or m.name.lower().startswith("lights/"):
                kind = "light"
            jobs.setdefault(_out_name(st.image), (st.image, kind))
    manifest: dict = {"textures": {}, "missing": [], "failed": {}}
    totals = defaultdict(int)
    for n, (out, (expr, kind)) in enumerate(sorted(jobs.items())):
        if limit is not None and n >= limit:
            break
        try:
            img = images.evaluate_with_precompressed(vfs, expr)
        except images.MissingImage as ex:
            manifest["missing"].append(str(ex))
            continue
        try:
            info = pvr.encode(img, os.path.join(outdir, "textures", out), kind, policy)
        except Exception as ex:  # keep going, report at the end
            manifest["failed"][out] = str(ex)
            continue
        info["kind"] = kind
        info["source"] = str(expr)
        manifest["textures"][out] = info
        totals[kind] += info["bytes"]
        log(f"  {out}  {info['w']}x{info['h']} {info['format']} {info['bytes']} B")
    manifest["totals"] = dict(totals)
    manifest["materials"] = len(mats)
    os.makedirs(outdir, exist_ok=True)
    with open(os.path.join(outdir, "textures_manifest.json"), "w") as f:
        json.dump(manifest, f, indent=1)
    return manifest
