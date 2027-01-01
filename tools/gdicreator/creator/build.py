"""From the user's game data to disc images.

(c) 2026 Pascal Papara. Licensed under the GPL v3.
"""

from __future__ import annotations

import argparse
import contextlib
import functools
import io
import os
import platform
import re
import shutil
import sys
import tempfile
import time
import traceback
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
FROZEN = getattr(sys, "_MEIPASS", None)
RESOURCES = os.path.join(FROZEN or os.path.dirname(HERE), "resources")
if not FROZEN:
    sys.path.insert(0, os.path.join(HERE, "..", "..", "d3dc"))

from . import image  # noqa: E402
from .lang import converter_line, tr  # noqa: E402

FORMATS = ("gdi", "cdi", "tracks")
# order of the story; other maps follow by name
STORY = """mars_city1 mc_underground mars_city2 admin alphalabs1 alphalabs2 alphalabs3 alphalabs4 enpro commoutside
commoutside_lq comm1 recycling1 recycling2 monorail delta1 delta2a delta2b delta3 delta4 hell1 delta5 cpu cpuboss
site3 caverns1 caverns2 hellhole""".split()
# replaced by converted files, or (video) not played by the port yet
UNUSED = (".tga", ".dds", ".jpg", ".png", ".roq", ".ogg", ".wav", ".proc")
WEAPONS = "script/weapon_base.script"
# in an archive they tell the engine to ignore all of it: program files (game00.pk4 of the full version has one), or a mod to switch on
MARKERS = ("binary.conf", "addon.conf")
MENU_IMAGES = {"guis/assets/mainmenu/stars.tga": (256, 256), "guis/assets/mainmenu/marshighlight.tga": (256, 256),
               "guis/assets/mainmenu/doom3.tga": (256, 128), "models/wipes/hst_mars.tga": (1024, 512)}


class Cancelled(Exception):
    pass


class DataError(Exception):
    """something is wrong with the game data; the text is for the user"""


def find_game(path: str) -> str:
    """the folder with the .pk4 files, at or a little below the given one"""
    if os.path.isfile(path):
        path = os.path.dirname(os.path.abspath(path))
    hits = []
    for root, dirs, files in os.walk(path):
        if os.path.relpath(root, path).count(os.sep) >= 3:
            dirs[:] = []
        low = [f.lower() for f in files]
        if "tdm_base01.pk4" in low:
            return root
        if "pak000.pk4" in low or "demo00.pk4" in low:
            hits.append((os.path.basename(root).lower() == "d3xp", root))
        elif any(f.endswith(".resources") for f in low):
            raise DataError(tr("This is the BFG Edition. The original Doom 3 (pak000.pk4 …) or the demo (demo00.pk4) "
                               "is needed."))
    if not hits or min(hits)[0]:
        raise DataError(tr("There is no game data in this folder (pak000.pk4, demo00.pk4, tdm_base01.pk4 or .gro files)."))
    return min(hits)[1]


def is_tdm(game: str) -> bool:
    return any(f.lower() == "tdm_base01.pk4" for f in os.listdir(game))


def mission_name(path: str) -> str:
    """The name of a mission in the file the player added. The servers of The
    Dark Mod append a part of the checksum to it."""
    name = re.sub(r"_[0-9a-f]{16}$", "", os.path.splitext(os.path.basename(path))[0].lower())
    return re.sub(r"[^a-z0-9_-]+", "_", name).strip("_") or "mission"


def _mission_maps(packs: list[str]) -> list[str]:
    """its maps, the first one to play in front"""
    maps, first = {}, ""
    for p in packs:
        with zipfile.ZipFile(p) as z:
            names = {n.replace("\\", "/").lower(): n for n in z.namelist()}
            for low, n in names.items():
                if low.startswith("maps/") and low.endswith(".proc") and {low[:-5] + ".map", low[:-5] + ".cm"} <= names.keys():
                    maps[low[:-5]] = os.path.splitext(n.replace("\\", "/"))[0]
            if "startingmap.txt" in names:
                first = "maps/" + z.read(names["startingmap.txt"]).decode("latin-1").strip().lower()
            elif "tdm_mapsequence.txt" in names:
                hit = re.search(r"^\s*Mission\s+1\s*:\s*(\S+)", z.read(names["tdm_mapsequence.txt"]).decode("latin-1"),
                                re.I | re.M)
                first = "maps/" + hit[1].lower() if hit else ""
    return sorted(maps.values(), key=lambda m: m.lower() != first)


def check_mission(path: str) -> str:
    """Is this file a mission? Returns the version of The Dark Mod it asks for, if that is newer than 2.0."""
    try:
        if not _mission_maps([path]):
            raise DataError(tr("There is no map in the mission {}.", os.path.basename(path)))
        with zipfile.ZipFile(path) as z:
            info = next((z.read(n).decode("latin-1") for n in z.namelist() if n.lower() == "darkmod.txt"), "")
    except zipfile.BadZipFile:
        raise DataError(tr("{} is not a mission of The Dark Mod.", os.path.basename(path))) from None
    wanted = re.search(r"Required TDM Version:\s*v?(\d+)\.(\d+)", info, re.I)
    # 2.0 and 2.00 are the same, 2.1 is 2.10
    return wanted[0].split(":")[1].strip() if wanted and (int(wanted[1]), int(wanted[2].ljust(2, "0"))) > (2, 0) else ""


def _missions(game: str, added=()) -> dict[str, list[str]]:
    """The Dark Mod: name of the mission -> its archives. An added file replaces the installed mission."""
    root = os.path.join(game, "fms")
    found = {}
    for name in sorted(os.listdir(root) if os.path.isdir(root) else [], key=str.lower):
        folder = os.path.join(root, name)
        packs = sorted((f for f in os.listdir(folder) if f.lower().endswith(".pk4")), key=str.lower) \
            if os.path.isdir(folder) else []
        if packs:
            found[name.lower()] = [os.path.join(folder, f) for f in packs]
    for path in added:
        found[mission_name(path)] = [os.path.abspath(path)]
    return found


def list_maps(game: str, added=()) -> list[str]:
    """the maps, or the missions of The Dark Mod"""
    from d3dc.vfs import GameVFS
    if is_tdm(game):
        names = [f"fms/{n}" for n in _missions(game, added)]
        return sorted(names, key=lambda n: n != "fms/training_mission")
    vfs = GameVFS(game)
    names = [os.path.splitext(e.name)[0] for e in vfs.files("maps/", ".proc")]
    names = [n for n in names if vfs.exists(n + ".map") and "/mp/" not in n.lower()]

    def key(n):
        short = n.rsplit("/", 1)[-1].lower().removeprefix("demo_")
        return (STORY.index(short) if short in STORY else len(STORY), n.lower())
    return sorted(names, key=key)


class _Log(io.TextIOBase):
    """what the converter prints; also the place where a cancelled build stops"""

    def __init__(self, line, cancelled):
        self.line, self.cancelled, self.rest = line, cancelled, ""

    def write(self, s):
        if self.cancelled():
            raise Cancelled()
        self.rest += s
        *lines, self.rest = self.rest.split("\n")
        for text in lines:
            if text.strip():
                self.line(converter_line(text))
        return len(s)


def _slim_pack(vfs, overlay: str, target: str):
    """everything the engine still reads from the packs, in one file"""
    have = {os.path.relpath(os.path.join(r, f), overlay).replace(os.sep, "/").lower()
            for r, _, fs in os.walk(overlay) for f in fs}
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as out:
        for e in sorted(vfs.files("", ""), key=lambda e: e.name.lower()):
            low = e.name.replace("\\", "/").lower()
            if low.endswith(UNUSED) or low in MARKERS or low in have or low.startswith("maps/") \
                    or low + ".dca" in have or low + ".dmb" in have \
                    or low + ".dsm" in have or low.endswith((".pk4", ".exe", ".dll")):
                continue
            # the precompiled scripts are checked against these times
            info = zipfile.ZipInfo(e.name.replace("\\", "/"), (2004, 8, 3, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            out.writestr(info, vfs.read(e.name))


def _menu_images(vfs, overlay: str):
    """as the menu reads them: uncompressed, fixed size"""
    from PIL import Image
    for name, size in MENU_IMAGES.items():
        if vfs.exists(name):
            with Image.open(io.BytesIO(vfs.read(name))) as im:
                im = im.convert("RGBA")
                if im.size != size:
                    im = im.resize(size, Image.LANCZOS)
                path = os.path.join(overlay, *name.split("/"))
                os.makedirs(os.path.dirname(path), exist_ok=True)
                im.save(path, format="TGA", compression=None)


def _compile_scripts(work: str, folder: str, overlay: str, line, tdm: bool = False):
    from d3dc import wasmtool
    leave_out: list[str] = []
    with tempfile.TemporaryDirectory() as out:
        while True:
            code, log = wasmtool.run(
                os.path.join(RESOURCES, "tdm" if tdm else "", "doomscript.wasm"),
                ["doom3", "+set", "fs_basepath", "/game", *(["+set", "fs_game", folder] if folder != "base" else []),
                 "+set", "fs_savepath", "/out", "+quit"],
                {"/game": work, "/out": out},
                {"DC_WRITE_SCRIPT": "/out/scripts.dcbin", "DC_WRITE_MODELS": "/out", "HOME": "/out",
                 "DC_LEAVE_OUT": ",".join(leave_out), **({"DC_SIMPLIFY_MODELS": "1"} if tdm else {})})
            # a function of a mission that needs a newer version of the game: go on without it
            found = re.search(r"DC_LEAVE_OUT (\S+): (.*)", log)
            if not found or found[1] in leave_out or len(leave_out) == 50:
                break
            leave_out.append(found[1])
            line(tr("Warning:") + " " + tr("The script function {} is left out: {}", *found.groups()))
        result = os.path.join(out, "scripts.dcbin")
        if not os.path.exists(result):
            raise DataError(tr("The game scripts could not be compiled (code {}):", code) + "\n" + log[-1500:])
        target = os.path.join(overlay, "script", ("tdm" if tdm else "doom") + "_main.script.dcbin")
        os.makedirs(os.path.dirname(target), exist_ok=True)
        shutil.copyfile(result, target)
        # the finished static models of the same run
        if os.path.isdir(os.path.join(out, "models")):
            shutil.copytree(os.path.join(out, "models"), os.path.join(overlay, "models"), dirs_exist_ok=True)


def _disc_files(work: str, folder: str, maps: list[str], all_maps: list[str]) -> dict:
    """disc path -> file, without the maps that are not on this disc"""
    root = os.path.join(work, folder)
    skip = [m.lower() for m in all_maps if m not in maps]
    files = {}
    for r, _, names in os.walk(root):
        for n in names:
            full = os.path.join(r, n)
            rel = os.path.relpath(full, root).replace(os.sep, "/")
            stem = rel.lower().split(".")[0]
            stem = stem.rpartition("_seg")[0] if stem.rpartition("_seg")[2].isdigit() and "_seg" in stem else stem
            if stem not in skip:
                files[f"{folder}/{rel}"] = full
    files[f"{folder}/dcworld/start.txt"] = maps[0].split("/", 1)[1].encode()
    return files


def _split(work, folder, maps, base, end, boot, ip_bin) -> list[dict]:
    """as many discs as needed, the maps in the order of the story"""
    discs, current = [], []
    for m in maps:
        files = _disc_files(work, folder, current + [m], maps)
        if base + image.Iso({"1ST_READ.BIN": boot, **files}, base, ip_bin=ip_bin).sectors > end:
            if not current:
                raise DataError(tr("The map {} does not fit on a disc.", m))
            discs.append(current)
            current = []
        current.append(m)
    discs.append(current)
    return [_disc_files(work, folder, d, maps) for d in discs]


def _boot(tdm: bool) -> tuple[bytes, bytes]:
    files = []
    for name in ("1ST_READ.BIN", "IP.BIN"):
        with open(os.path.join(RESOURCES, "tdm" if tdm else "", name), "rb") as f:
            files.append(f.read())
    return files[0], files[1]


def _write_images(disc, folder, maps, formats, base, boot, ip_bin, step) -> list[str]:
    """from 90 % on"""
    results = []
    formats = [f for f in FORMATS if f in formats]
    for n, fmt in enumerate(formats):
        a = .9 + .1 * n / len(formats)
        report = step(a, a + .1 / len(formats), tr("Writing {}", fmt.upper()))
        gd = fmt == "gdi"
        parts = _split(disc, folder, maps, *((image.GD_START, image.GD_END) if gd else
                                             (image.CD_START, image.CD_END)), boot, ip_bin)
        for i, files in enumerate(parts, 1):
            name = base + (f"_Disc{i}" if len(parts) > 1 else "")
            if gd:
                results.append(image.write_gdi(name + "_GDI", files, boot, ip_bin, report))
            elif fmt == "cdi":
                results.append(image.write_cdi(name + ".cdi", files, boot, ip_bin, report))
            else:
                results += image.write_cd_tracks(name, files, boot, ip_bin, report)
    return results


def _convert_textures(vfs, textures, report, line):
    from d3dc import pipeline, pvr
    man = pipeline.convert_textures(vfs, textures, pvr.TexturePolicy(), log=lambda *_: None, progress=report)
    if man["failed"]:
        line(tr("{} textures failed, for example {}", len(man["failed"]), next(iter(man["failed"].items()))))


PART_LIMIT = 2_800_000      # bytes in files of one part of a map, about half of what it takes in memory


def _largest_part(overlay: str) -> int:
    parts: dict[str, int] = {}
    for f in os.scandir(os.path.join(overlay, "maps")):
        name, _, kind = f.name.partition(".")
        if re.search(r"_seg\d+$", name) and kind != "proc":
            parts[name] = parts.get(name, 0) + f.stat().st_size
    return max(parts.values(), default=0)


def _build_tdm(game, mission, packs, target, formats, keep, step, line, cancelled) -> list[str]:
    """One mission of The Dark Mod. Other order than for Doom 3: decoration is
    lit and merged with the map, which needs the finished models."""
    from d3dc import convert, lean
    from d3dc.vfs import PAKS, GameVFS
    work = os.path.join(target, "doom3dc-work-tdm")
    source, disc = os.path.join(work, mission, "source", "base"), os.path.join(work, mission, "disc")
    textures = os.path.join(work, mission, "textures")
    for folder in (source, disc):
        shutil.rmtree(folder, ignore_errors=True)
    overlay = os.path.join(disc, "base")
    os.makedirs(source)
    os.makedirs(overlay)
    everything = [os.path.join(game, f) for f in sorted(os.listdir(game), key=str.lower) if f.lower().endswith(".pk4")]
    with open(os.path.join(source, PAKS), "w", encoding="utf-8") as f:
        f.write("\n".join(map(os.path.abspath, everything + packs)) + "\n")
    vfs = GameVFS(source)
    maps = _mission_maps(packs)
    if not maps:
        raise DataError(tr("There is no map in the mission {}.", mission))
    boot, ip_bin = _boot(True)
    with contextlib.redirect_stdout(_Log(line, cancelled)):
        _convert_textures(vfs, textures, step(0, .5, tr("Converting textures")), line)
        step(.5, .56, tr("Compiling game scripts"))
        with tempfile.TemporaryDirectory(dir=work) as tmp:
            os.mkdir(os.path.join(tmp, "base"))
            lean.write(vfs, os.path.join(tmp, "base", "tdm_dc.pk4"), models=True)
            _compile_scripts(tmp, "base", overlay, line, True)
        step(.56, .66, tr("Converting maps, models and animations"))
        args = argparse.Namespace(gamedir=source, overlay=overlay, textures=textures, map=None, maps=maps,
                                  segment_mb=1.6, statics=True)
        convert.cmd_engine(args)
        if _largest_part(overlay) > PART_LIMIT:
            line(tr("Warning: the mission {} has an open area that is too large for the memory of the Dreamcast. "
                    "It will probably not start.", mission))
        step(.66, .84, tr("Computing the lighting of the maps"))
        convert.cmd_render(args)
        convert.cmd_sounds(args, step(.84, .88, tr("Converting sounds")))
        step(.88, .9, tr("Packing game data"))
        lean.write(vfs, os.path.join(overlay, "tdm_dc.pk4"))
        lean.texts(os.path.join(overlay, "tdm_dc.pk4"), overlay)
        with open(os.path.join(overlay, "currentfm.txt"), "w") as f:
            f.write(mission + "\n")
        with open(os.path.join(overlay, "startingmap.txt"), "w") as f:      # newer missions have none
            f.write(maps[0].split("/", 1)[1] + "\n")
        results = _write_images(disc, "base", maps, formats, os.path.join(target, "TheDarkMod_" + mission), boot,
                                ip_bin, step)
    vfs.close()
    if not keep:
        shutil.rmtree(work, ignore_errors=True)
    return results


LOG = "doom3dc-log.txt"


def build(source: str, target: str, *args, line=print, **more) -> list[str]:
    """As _build. What happened is also in a file in the target folder, for
    questions about a build that went wrong."""
    text = [f"{sys.platform} {platform.machine()}, Python {sys.version.split()[0]}, {time.strftime('%Y-%m-%d %H:%M')}"]
    try:
        with contextlib.suppress(OSError):
            for r, _, files in os.walk(source):
                if os.path.relpath(r, source).count(os.sep) < 3:
                    text += [f"  {os.path.relpath(os.path.join(r, f), source)}  {os.path.getsize(os.path.join(r, f))}"
                             for f in sorted(files) if f.lower().endswith((".pk4", ".resources"))]

        def both(s):
            text.append(s)
            line(s)
        return _build(source, target, *args, line=both, **more)
    except Exception as e:
        text.append(traceback.format_exc() if not isinstance(e, (DataError, Cancelled)) else str(e) or "cancelled")
        raise
    finally:
        with contextlib.suppress(OSError):
            if os.path.isdir(target):
                with open(os.path.join(target, LOG), "w", encoding="utf-8") as f:
                    f.write("\n".join(text) + "\n")


def _build(source: str, target: str, formats=("gdi", "cdi"), maps: list[str] | None = None, keep: bool = False,
          progress=lambda part, text: None, line=print, cancelled=lambda: False, missions=()) -> list[str]:
    """progress( 0..1, step ). missions: files with more missions of The Dark Mod. Returns the images."""
    from d3dc import convert, lean
    from d3dc.vfs import GameVFS
    game = find_game(source)
    tdm = is_tdm(game)
    vfs = None if tdm else GameVFS(game)
    folder = "demo" if vfs and vfs.flavour == "demo" else "base"
    # the engine stops without this variable of the last patch; the demo is excepted there
    if vfs and folder == "base" and vfs.exists(WEAPONS) and b"WEAPON_NETFIRING" not in vfs.read(WEAPONS):
        raise DataError(tr("This Doom 3 is without the patch 1.3.1. Please install the patch first."))
    if missions and not tdm:
        raise DataError(tr("Missions need the data of The Dark Mod (tdm_base01.pk4)."))
    for path in missions:
        newer = check_mission(path)
        if newer:
            line(tr("Warning: {} asks for The Dark Mod {}. The port is based on 2.0, the mission may not work.",
                    mission_name(path), newer))
    every = list_maps(game, missions)
    if tdm and not every:
        raise DataError(tr("There is no mission in the folder fms of The Dark Mod. Please add one."))
    if tdm and not maps:
        maps = ["fms/" + mission_name(p) for p in missions] or every[:1]
    maps = [m for m in every if not maps or m in maps or m.rsplit("/", 1)[-1] in maps]
    if not maps:
        raise DataError(tr("None of the chosen maps is in the data."))
    if os.path.abspath(target).startswith(os.path.abspath(game) + os.sep) or \
            os.path.abspath(target) == os.path.abspath(game):
        raise DataError(tr("Please choose an output folder outside the game data."))
    os.makedirs(target, exist_ok=True)
    os.environ["PVRTEX_WASM"] = os.path.join(RESOURCES, "pvrtex.wasm")
    os.environ["ADPCM_WASM"] = os.path.join(RESOURCES, "adpcm.wasm")

    def step(a, b, text, first=0, share=1):
        def report(done, total):
            if cancelled():
                raise Cancelled()
            progress(first + share * (a + (b - a) * done / max(total, 1)), text)
        report(0, 1)
        return report

    if tdm:
        results = []
        for n, m in enumerate(maps):
            part = functools.partial(step, first=n / len(maps), share=1 / len(maps))
            name = m.split("/", 1)[1]
            results += _build_tdm(game, name, _missions(game, missions)[name], target, formats, keep, part, line, cancelled)
        progress(1, tr("Done"))
        return results

    work = os.path.join(target, f"doom3dc-work-{folder}")
    textures, disc = os.path.join(work, "textures"), os.path.join(work, "disc")
    shutil.rmtree(disc, ignore_errors=True)
    overlay = os.path.join(disc, folder)
    os.makedirs(overlay)
    boot, ip_bin = _boot(False)

    with contextlib.redirect_stdout(_Log(line, cancelled)):
        _convert_textures(vfs, textures, step(0, .42, tr("Converting textures")), line)
        convert.cmd_sounds(argparse.Namespace(gamedir=game, overlay=overlay), step(.42, .45, tr("Converting sounds")))
        step(.45, .55, tr("Converting maps, models and animations"))
        args = argparse.Namespace(gamedir=game, overlay=overlay, textures=textures, map=None, maps=maps, segment_mb=2.0,
                                  statics=False)
        convert.cmd_engine(args)
        step(.55, .58, tr("Packing game data"))
        _menu_images(vfs, overlay)
        pack = "demo00.pk4" if folder == "demo" else "pak000.pk4"
        step(.58, .6, tr("Compiling game scripts"))
        with tempfile.TemporaryDirectory(dir=work) as tmp:
            os.mkdir(os.path.join(tmp, folder))
            _slim_pack(vfs, overlay, os.path.join(tmp, folder, pack))
            _compile_scripts(tmp, folder, overlay, line)
        # needs the static models of that step: large ones get their light here
        step(.6, .9, tr("Computing the lighting of the maps"))
        convert.cmd_render(args)
        # without the models that this step finished
        pack = os.path.join(overlay, pack)
        _slim_pack(vfs, overlay, pack)
        lean.texts(pack, overlay)
        name = "Doom3Demo" if folder == "demo" else "Doom3"
        results = _write_images(disc, folder, maps, formats, os.path.join(target, name), boot, ip_bin, step)
    if not keep:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return results
