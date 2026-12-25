"""Conversion steps that turn the user's game data into Dreamcast data."""

from __future__ import annotations

import json
import os
from collections import Counter, defaultdict
from concurrent.futures import ProcessPoolExecutor
from dataclasses import replace

import numpy as np
from PIL import Image

from . import images, pvr, viewmodels
from .materials import ImageExpr, Material, parse_materials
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


# images the engine generates itself (renderer/Image_init.cpp), never files
BUILTIN_IMAGES = {
    "_default", "_white", "_black", "_borderclamp", "_flat", "_ambient",
    "_speculartable", "_specular2dtable", "_ramp", "_alpharamp", "_alphanotch",
    "_fog", "_fogenter", "_normalcubemap", "_nofalloff", "_quadratic",
    "_cinematic", "_scratch", "_scratch2", "_accum", "_scratchcubemap",
    "_currentrender", "_currentdepth",
}


def is_builtin(expr) -> bool:
    return all(n.lower() in BUILTIN_IMAGES for n in expr.leaf_images())


_worker_vfs: GameVFS | None = None


def _worker_init(gamedir: str):
    global _worker_vfs
    _worker_vfs = GameVFS(gamedir)


# A strip of many pictures side by side (muzzle flashes, flames) would keep only
# a few columns of each on a square texture. Such an image becomes GRID x GRID of
# its pictures; the engine finds them by the mark in the file (dc_world.cpp).
GRID = 4
FEWEST_FRAMES = 12


def strips(mats: dict) -> dict[str, int]:
    """number of pictures of the images that are only used as such a strip"""
    found: dict[str, set[int]] = defaultdict(set)
    for m in mats.values():
        for st in m.stages:
            if st.image is not None:
                found[_out_name(st.image)].add(st.frames)
    return {name: max(n) for name, n in found.items() if len(n) == 1 and max(n) >= FEWEST_FRAMES}


def strip_to_grid(img: np.ndarray, frames: int) -> np.ndarray:
    side = 64
    wide = Image.fromarray(np.clip(img + 0.5, 0, 255).astype(np.uint8))
    out = Image.new(wide.mode, (GRID * side, GRID * side))
    for i in range(GRID * GRID):
        n = i * frames // (GRID * GRID)
        box = (n * wide.width / frames, 0, (n + 1) * wide.width / frames, wide.height)
        out.paste(wide.resize((side, side), Image.LANCZOS, box=box), (i % GRID * side, i // GRID * side))
    return np.asarray(out).astype(img.dtype)


def _convert_one(args):
    out, expr, kind, outdir, policy, view, frames = args
    try:
        if view:
            img, limit = viewmodels.convert(_worker_vfs, expr, view)
            policy = replace(policy, max_diffuse=limit)
        else:
            img = images.evaluate_with_precompressed(_worker_vfs, expr)
            if frames:
                img = strip_to_grid(img, frames)
    except images.MissingImage as ex:
        return out, "missing", str(ex)
    try:
        path = os.path.join(outdir, "textures", out)
        info = pvr.encode_font(img, path) if kind == "font" else pvr.encode(img, path, kind, policy)
    except Exception as ex:  # keep going, report at the end
        return out, "failed", str(ex)
    if frames:
        with open(path, "r+b") as f:
            f.seek(20)
            f.write(bytes([GRID]))
        info["frames"] = frames
    info["kind"] = kind
    info["source"] = str(expr)
    if view:
        info["view"] = viewmodels.VERSION
    return out, "ok", info


def cancellable(executor, results):
    """The results, but drop the waiting jobs if the consumer stops early."""
    try:
        yield from results
    finally:
        executor.shutdown(wait=False, cancel_futures=True)


def convert_textures(vfs: GameVFS, outdir: str, policy: pvr.TexturePolicy,
                     only: str | None = None, limit: int | None = None,
                     log=print, jobs_n: int | None = None, progress=None) -> dict:
    """Convert every image referenced by a material, and the fonts and all
    images of the GUIs, which the engine uses by file name. Images converted
    before with the same settings are kept."""
    if not os.environ.get("PVRTEX_WASM"):
        pvr.find_pvrtex()          # missing: say so now, not once per texture
    mats = load_materials(vfs)
    jobs: dict[str, tuple] = {}
    builtin: set[str] = set()
    for m in mats.values():
        if only and not m.name.lower().startswith(only.lower()):
            continue
        for st in m.stages:
            if st.image is None:
                continue
            if is_builtin(st.image):
                builtin.add(str(st.image))
                continue
            kind = {"diffusemap": "diffuse", "bumpmap": "bump",
                    "specularmap": "specular"}.get(st.blend, "diffuse")
            if m.name.lower().startswith("guis/"):
                kind = "gui"
            if m.is_light or m.name.lower().startswith("lights/"):
                kind = "light"
            jobs.setdefault(_out_name(st.image), (st.image, kind))
    # The Dark Mod has them only compressed, in dds/
    for e in [*vfs.files("guis/", ".tga"), *vfs.files("ui/", ".tga"), *vfs.files("fonts/", ".tga"),
              *vfs.files("dds/guis/", ".dds"), *vfs.files("dds/fonts/", ".dds")]:
        expr = ImageExpr(None, os.path.splitext(e.name)[0].removeprefix("dds/"))
        if not only or expr.name.lower().startswith(only.lower()):
            jobs.setdefault(_out_name(expr), (expr, "font" if expr.name.lower().startswith("fonts/") else "gui"))
    manifest: dict = {"textures": {}, "missing": [], "failed": {},
                      "builtin": sorted(builtin)}
    manifest["policy"] = repr(policy)
    totals = defaultdict(int)
    try:
        with open(os.path.join(outdir, "textures_manifest.json")) as f:
            old = json.load(f)
        old = old["textures"] if old.get("policy", manifest["policy"]) == manifest["policy"] else {}
    except (OSError, ValueError):
        old = {}
    grids = strips(mats)
    view = viewmodels.detail_jobs(vfs, mats, policy.max_diffuse)
    for out, (expr, kind) in list(jobs.items()):
        info = old.get(out)
        if info and info["kind"] == kind and info["source"] == str(expr) and \
                info.get("frames") == (grids.get(out) if kind == "diffuse" else None) and \
                info.get("view", 0) == (viewmodels.VERSION if str(expr).lower() in view else 0) and \
                os.path.exists(os.path.join(outdir, "textures", out)):
            manifest["textures"][out] = info
            totals[kind] += info["bytes"]
            del jobs[out]
    work = [(out, expr, kind, outdir, policy, view.get(str(expr).lower()) if kind == "diffuse" else None,
             grids.get(out) if kind == "diffuse" else None)
            for out, (expr, kind) in sorted(jobs.items())][:limit]
    with ProcessPoolExecutor(max_workers=jobs_n or min(61, os.cpu_count() or 1),
                             initializer=_worker_init, initargs=(vfs.gamedir,)) as ex:
        for done, (out, status, payload) in enumerate(cancellable(ex, ex.map(_convert_one, work, chunksize=8)), 1):
            if progress:
                progress(done, len(work))
            if status == "missing":
                manifest["missing"].append(payload)
            elif status == "failed":
                manifest["failed"][out] = payload
            else:
                manifest["textures"][out] = payload
                totals[payload["kind"]] += payload["bytes"]
                log(f"  {out}  {payload['w']}x{payload['h']} {payload['format']} {payload['bytes']} B")
    manifest["totals"] = dict(totals)
    manifest["materials"] = len(mats)
    os.makedirs(outdir, exist_ok=True)
    with open(os.path.join(outdir, "textures_manifest.json"), "w") as f:
        json.dump(manifest, f, indent=1)
    return manifest
