"""Turn the data of Wolfenstein: Enemy Territory into data for the Dreamcast.

    convert.py /path/to/etmain OUT/etmain/pak0.pk3 [--levels fueldump,oasis] [-j N]

The first argument is a folder with pak0.pk3 and, if there are, pak1.pk3 and pak2.pk3, or one archive.
Textures become twiddled PowerVR2 textures with a VQ code book, levels what level.py describes, sounds
11 kHz mono. The movements of figures and models go to files the engine reads piece by piece. What only
the menus of the PC show is left out. The result contains data of id Software and Splash Damage: keep it
to yourself. (c) 2026 Pascal Papara. GPL-3.0-or-later. Needs numpy and Pillow, and rtcwdata from the port
of Return to Castle Wolfenstein.
"""
import argparse
import collections
import hashlib
import io
import os
import re
import struct
import sys
import zipfile
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image

from rtcwdata import convert as rtcw

from . import level
from .order import ORDER
from .simpler import in_strips, simpler

LEVELS = "battery fueldump goldrush oasis radar railgun".split()
DROP_FOLDERS = ("ui/", "menu/", "botfiles/", "fonts/", "gfx/limbo/", "gfx/loading/", "sound/menu/", "sound/scenaric/", "sound/music/menu",
                "models/players/hud/", "omnibot/", "video/", "mapscripts/", "textures/detail_sd/", "text/", "characters/")
KEEP = ("sound/scripts/filelist.txt", "default.cfg", "ui/assets/white.tga", "gfx/limbo/cc_", "sound/menu/filter.wav", "sound/menu/select.wav", "characters/temperate/")
DROP_TYPES = ("bak", "map", "srf", "menu", "so", "dll", "c", "h", "aas", "campaign", "dat", "roq", "exe", "txt")
TEXTURE = ("tga", "jpg")


# ------------------------------------------------------------------ textures
def texture_limit(name):
    if name.startswith("levelshots/") or name.startswith("gfx/2d/"):
        return 256
    if name.startswith("maps/"):
        return 512
    if name.startswith("models/players/") and "head" not in name:
        return 128
    return 64 if name.startswith(("icons/", "models/ammo", "gfx/misc", "gfx/hud", "gfx/damage", "sprites/")) else 128


def picture(name, data):
    """As texture() of rtcwdata, but small pictures have fewer codes: 700 of them must fit into 3 MB."""
    packed = rtcw.texture(data, texture_limit(name))
    _, w, h, ow, oh, fmt, vq, alpha, _ = struct.unpack_from("<4sHHHHBBBB", packed)
    if w * h < 1024:
        return packed
    effect = name.startswith("sprites/") or w * h < 4096
    kind = 3 if effect else 1 if w * h > 4096 and not name.startswith("models/mapobjects/") else 2      # 64, 256 or 128 codes
    if vq and kind == 1:
        return packed
    p = Image.open(io.BytesIO(data)).convert("RGBA")
    if p.size != (w, h):
        p = p.resize((w, h), Image.Resampling.LANCZOS)
    p = np.asarray(p, np.float32).copy()
    if not alpha:
        p[..., 3] = 255
    codes = 512 >> kind
    book, index = rtcw.codebook(p.reshape(h // 2, 2, w // 2, 2, 4).transpose(0, 2, 3, 1, 4).reshape(-1, 16), codes)
    order = np.empty(len(index), np.uint8)
    order[rtcw.twiddle(w // 2, h // 2).reshape(-1)] = index + 256 - codes
    return rtcw.texture_head(w, h, ow, oh, fmt, kind, alpha) + rtcw.pack(book.reshape(codes, 4, 4), fmt).tobytes() + order.tobytes()


def lightmap(data):
    p = np.asarray(Image.open(io.BytesIO(data)).convert("RGB"))
    h, w = p.shape[:2]
    p = np.concatenate([level.brighter(p), np.full((h, w, 1), 255)], 2).astype(np.float32)
    return rtcw.vq_texture(p, w, h, w, h, rtcw.RGB565, 0)


def shader_text(texts, pictures, wanted):
    """One text with all entries the console needs. Returns it and the pictures it shows."""
    entries, shown = {}, set()
    plain = lambda n: re.sub(r"\.\w+$", "", n.replace("\\", "/"))
    for text in texts:
        text = re.sub(r"//[^\n]*|/\*.*?\*/", "", text.decode("latin-1").replace("\r", ""), flags=re.S)
        depth, entry = 0, []
        for line in re.sub(r"([{}])", r"\n\1\n", text).split("\n"):
            line = " ".join(line.split())
            low = line.lower()
            if not line or depth and low.startswith(("qer_", "q3map_", "implicitmapgl2")):
                continue
            if line == "}" and not depth:
                continue
            depth += (line == "{") - (line == "}")
            entry.append(line)
            if line == "}" and not depth:
                name = plain(entry[0].lower().split()[0]) if entry[0] != "{" else ""
                if name and name not in entries:
                    entries[name] = entry
                entry = []
    out = []
    for name, entry in entries.items():
        if name.startswith("textures/") and name not in wanted:
            continue
        head, stages, depth = [entry[0], "{"], [], 0
        stage = None
        for line in entry[1:]:
            if line == "{":
                depth += 1
                if depth == 2:
                    stage = []
            elif line == "}":
                depth -= 1
                if depth == 1 and stage is not None:
                    if not any(x.lower().split()[0] == "detail" for x in stage):
                        stages.append(stage)
                    stage = None
            elif depth >= 2:
                stage.append(line)
            elif depth == 1:
                head.append(line)
        used = set()
        for line in head[2:] + [x for s in stages for x in s]:
            word = line.lower().split()
            if word[0] in ("map", "clampmap", "clamptoedge", "lightmap") and len(word) > 1 and word[1][0] not in "$*":
                used.add(plain(word[-1] if len(word) == 2 else word[1]))
            elif word[0] == "animmap":
                used |= {plain(x) for x in word[2:]}
            elif word[0] in ("implicitmap", "implicitmask", "implicitblend"):
                used.add(name if len(word) < 2 or word[1] == "-" else plain(word[1]))
            elif word[0] == "skyparms" and len(word) > 1 and word[1] != "-":
                used |= {f"{plain(word[1])}_{s}" for s in ("rt", "lf", "bk", "ft", "up", "dn")}
        if used and not used & pictures:
            continue
        shown |= used
        out += head + [x for s in stages for x in ["{"] + s + ["}"]] + ["}"]
    return ("\n".join(out) + "\n").encode("latin-1"), shown


# -------------------------------------------------------------------- models
def mdx(name, data):
    """The movements of figures: as mds() of rtcwdata packs them, the frames of both formats are the same."""
    magic, version, own, frames, bones, at, bone_at, torso, end = struct.unpack_from("<4si64s6i", data)
    if magic != b"MDXW" or version != 2:
        raise ValueError("unknown movements")
    # the head of a .mds in front of the same tables, then back
    size = 52 + 12 * bones
    head = struct.pack("<4si64s2f", b"MDSW", 4, own, 1, 0) + struct.pack("<9i", frames, bones, 120, 120 + frames * size, 0, 0, 0, 0, 0)
    head += b"\0" * (120 - len(head))
    fake = bytearray(head + data[at:at + frames * size] + data[bone_at:bone_at + 80 * bones])
    struct.pack_into("<4i", fake, 104, len(fake), 0, len(fake), len(fake))
    (_, packed), (_, blocks) = rtcw.mds(name, bytes(fake))
    table_at = struct.unpack_from("<i", packed, 88)[0]
    table = packed[table_at:table_at + 4 * ((frames + 15) // 16 + 1)]
    out = struct.pack("<4si64s6i", b"MDXW", 0x202, own, frames, bones, 96 + 80 * bones, 96, torso, 96 + 80 * bones + len(table))
    return [(name, out + data[bone_at:bone_at + 80 * bones] + table), (name.lower()[:-4] + ".mdp", blocks)]


def angles(axis):
    """AnglesToAxis() backwards: pitch, yaw, roll in degrees for [n, 3, 3]"""
    f, l, u = axis[:, 0], axis[:, 1], axis[:, 2]
    pitch = np.arcsin(np.clip(-f[:, 2], -1, 1))
    steep = np.abs(f[:, 2]) > .99999
    yaw = np.where(steep, np.arctan2(-l[:, 0], l[:, 1]), np.arctan2(f[:, 1], f[:, 0]))
    roll = np.where(steep, 0, np.arctan2(l[:, 2], u[:, 2]))
    return np.degrees(np.stack([pitch, yaw, roll], 1))


def axes(a):
    sp, sy, sr = np.sin(np.radians(a)).T
    cp, cy, cr = np.cos(np.radians(a)).T
    return np.stack([np.stack([cp * cy, cp * sy, -sp], 1),
                     np.stack([sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, sr * cp], 1),
                     np.stack([cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp], 1)], 1)


def md3(name, data):
    """A .md3 with several frames as .mdc: tags take 12 instead of 112 bytes, frames that are the same are
    there once, and the points of large surfaces go to the file .mdp."""
    magic, version, own, flags, frames, tags, surfaces, skins, at_frames, at_tags, at_surfaces, end = struct.unpack_from("<4si64s9i", data)
    if magic != b"IDP3" or version != 15:
        raise ValueError("unknown model")
    tag = np.frombuffer(data, np.dtype([("name", "S64"), ("at", "<f4", 3), ("axis", "<f4", (3, 3))]), frames * tags, at_tags)
    angle = angles(tag["axis"].astype(np.float64)) if tags else np.zeros((0, 3))
    # axes that are not at right angles or mirrored need all their numbers
    long = bool(tags and np.abs(axes(angle) - tag["axis"]).max() > .08 and np.abs(tag["axis"]).max() < 2)
    body = data[at_frames:at_frames + 56 * frames] + b"".join(tag["name"][k].ljust(64, b"\0") for k in range(tags))
    turn = np.rint(tag["axis"].reshape(-1, 9) * 16000) if long else np.rint(((angle + 180) % 360 - 180) * 32700 / 360)
    packed = np.concatenate([np.rint(np.clip(tag["at"] * 64, -32767, 32767)), turn], 1).astype("<i2")
    head = 112
    at = at_surfaces
    out = bytearray()
    for _ in range(surfaces):
        ident, sname, sflags, sframes, shaders, verts, tris, o_tris, o_shaders, o_st, o_xyz, size = struct.unpack_from("<4s64s10i", data, at)
        s = data[at:at + size]
        points = np.frombuffer(s, "u1", frames * verts * 8, o_xyz).reshape(frames, -1)
        first, base = {}, []
        for k in range(frames):
            base.append(first.setdefault(points[k].tobytes(), len(first)))
        xyz = b"".join(first)
        a = s[o_shaders:o_shaders + 68 * shaders]
        b = s[o_tris:o_tris + 12 * tris]
        c = s[o_st:o_st + 8 * verts]
        o = np.cumsum([124, len(a), len(b), len(c), len(xyz), 2 * frames, 2 * frames]).tolist()
        o[-1] += -o[-1] % 4
        out += struct.pack("<4s64s14i", b"IDPC", sname, sflags, 0, len(first), shaders, verts, tris, o[1], o[0], o[2], o[3], o[4], o[4], o[5], o[6])
        begin = len(out) - 124
        out += a + b + c + xyz + np.array(base, "<i2").tobytes() + np.full(frames, -1, "<i2").tobytes()
        out += b"\0" * (begin + o[6] - len(out))
        at += size
    o = head + 56 * frames, head + 56 * frames + 64 * tags, head + 56 * frames + 64 * tags + len(packed.tobytes())
    whole = struct.pack("<4si64s10i", b"IDPC", 2, own, flags & 0xffff | long << 16, frames, tags, surfaces, skins, head, o[0], o[1], o[2], o[2] + len(out))
    return mdc(name.lower()[:-4] + ".mdc", whole + body + packed.tobytes() + bytes(out))


def mdc(name, data):
    """A .mdc in version 4, see qfiles.h of the engine: less than half of what a .md3 with one frame takes."""
    (name, data), *pieces = rtcw.mdc(name, data)
    apart_file = bytearray(pieces[0][1]) if pieces else bytearray()
    magic, version, own, flags, frames, tags, surfaces, skins, at_frames, at_names, at_tags, at, _ = struct.unpack_from("<4si64s11i", data)[:13]
    if magic != b"IDPC" or version != 2:
        raise ValueError("unknown model")
    boxes = np.frombuffer(data, "<f4", 14 * frames, at_frames).reshape(-1, 14)[:, :10]
    low, high = boxes[:, :3].min(0), boxes[:, 3:6].max(0)
    middle, radius = boxes[0, 6:9], boxes[:, 9].max()
    if (boxes[:, 9] == 1).any():        # of an exporter that did not know
        low, high, radius = np.full(3, 128), np.full(3, -128), 256
    elif frames > 1:
        middle = (low + high) / 2
        radius = np.linalg.norm(high - middle)
    size = (24 if flags >> 16 & 1 else 12) * frames * tags
    out = bytearray(data[at_names:at_names + 64 * tags])
    tags_at = 168 + 64 * tags
    if size > 1024:         # of hands: only the picture that is seen
        tags_at = -len(apart_file) - 1
        apart_file += data[at_tags:at_tags + size]
    else:
        out += data[at_tags:at_tags + size]
    first = 112 + 56 + len(out)
    for _ in range(surfaces):
        v = list(struct.unpack_from("<14i", data, at + 68))
        sflags, comp, base, shaders, verts, tris, o_tris, o_shaders, o_st, o_xyz, o_comp, o_bases, o_comps, end = v
        s = data[at:at + end]
        index = np.frombuffer(s, "<i4", 3 * tris, o_tris).reshape(-1, 3)
        st = np.nan_to_num(np.frombuffer(s, "<f4", 2 * verts, o_st).reshape(-1, 2).astype(np.float64))
        # the points and, where frames differ little from others, what is added to them
        points = np.frombuffer(*((apart_file, "<i2", 4 * verts * base, -o_xyz - 1) if o_xyz < 0 else (s, "<i2", 4 * verts * base, o_xyz)))
        points = points.reshape(base, verts, 4)
        added = np.frombuffer(*((apart_file, "<u4", verts * comp, -o_comp - 1) if o_xyz < 0 else (s, "<u4", verts * comp, o_comp))) if comp else np.zeros(0, "<u4")
        added = added.reshape(comp, verts)
        simple = [index, index]
        if tris > 24:
            some = points[sorted({0, base // 2, base - 1}), :, :3] / 64.0
            simple = simpler(some, st, index, (max(tris * 45 // 100, 16), max(tris // 5, 12)))
        # those of the simplest version come first, then those of the next one
        rank = np.full(verts, 3)
        for k, t in enumerate([index] + simple):
            rank[t.reshape(-1)] = 2 - k
        order = np.argsort(rank, kind="stable")
        back = np.empty(verts, np.int64)
        back[order] = np.arange(verts)
        st, points, added = st[order], points[:, order], added[:, order]
        index = back[np.concatenate([in_strips(t) for t in [index] + simple]).reshape(-1)]
        if o_xyz < 0:
            apart_file[-o_xyz - 1:-o_xyz - 1 + points.size * 2] = points.tobytes()
            apart_file[-o_comp - 1:-o_comp - 1 + added.size * 4] = added.tobytes()
        levels = struct.pack("<4H", *(x for k, t in enumerate(simple) for x in (int((rank <= 1 - k).sum()), len(t))))
        start = st.min(0) if verts else np.zeros(2)
        step = np.maximum((st.max(0) - start) / 65535, 1e-9) if verts else np.ones(2)
        parts = [s[o_shaders:o_shaders + 68 * shaders] + levels]
        apart = o_xyz < 0
        coordinates = np.concatenate([start, step]).astype("<f4").tobytes() + np.rint((st - start) / step).astype("<u2").tobytes()
        triangles = index.astype("u1" if verts <= 256 else "<u2").tobytes()
        if base == 1 and not comp and len(coordinates) + len(triangles) + 8 * verts > 400:
            # all of it in one piece, see RB_SurfaceCMesh()
            piece = coordinates + points.tobytes() + triangles
            o = 124 + 68 * shaders + 8
            tables = s[o_bases:o_bases + 2 * frames] + s[o_comps:o_comps + 2 * frames]
            v[6:] = [0, 124, -len(apart_file) - 1, 0, 0, o, o + 2 * frames, o + 4 * frames]
            out += s[:68] + struct.pack("<14i", *v) + parts[0] + tables
            apart_file += piece.ljust(len(piece) + -len(piece) % 4, b"\0")
            at += end
            continue
        parts.append(b"" if apart else points.tobytes())
        parts.append(b"" if apart else added.tobytes())
        parts += [coordinates, s[o_bases:o_bases + 2 * frames], s[o_comps:o_comps + 2 * frames], triangles]
        o = np.cumsum([124] + [len(p) for p in parts]).tolist()
        o[-1] += -o[-1] % 4
        v[6:] = [o[6], o[0], o[3], v[9] if apart else o[1], v[10] if apart else o[2], o[4], o[5], o[7]]
        out += (s[:68] + struct.pack("<14i", *v) + b"".join(parts)).ljust(o[7], b"\0")
        at += end
    head = struct.pack("<4si64s10i", b"IDPC", 4, own, flags, frames, tags, surfaces, skins, 112, 168, tags_at, first, first + len(out) - (first - 168))
    box = np.concatenate([low, high, middle, [radius]]).astype("<f4").tobytes() + bytes(16)
    return [(name, head + box + bytes(out))] + ([(name[:-4] + ".mdp", bytes(apart_file))] if apart_file else [])


# --------------------------------------------------------------------- files
SCRIPT = re.compile(r'"[^"\n]*"|//[^\n]*|/\*.*?\*/|\s+', re.S)


def script(data):
    """Without comments and indentation; the lines stay. The parsers of the game keep whole files in the memory."""
    def short(m):
        t = m.group()
        return t if t[0] == '"' else "\n" if "\n" in t else "" if t.startswith("//") else " "
    # twice: a comment leaves blanks before and after it
    return SCRIPT.sub(short, SCRIPT.sub(short, data.decode("latin-1").replace("\r", ""))).encode("latin-1")


def convert(job):
    """Returns the new files [(name, data)] and an error or None."""
    name, data = job
    low = name.lower()
    ext = low.rsplit(".", 1)[-1]
    try:
        if low.endswith("_tracemap.tga"):       # heights, the game reads them
            return [(low, data)], None
        if ext in TEXTURE:
            return [(low.rsplit(".", 1)[0] + ".rtx", lightmap(data) if re.match(r"maps/\w+/lm_", low) else
                     picture(low, data))], None
        if ext in ("script", "weap", "char", "sounds") or low.startswith("animations/scripts/"):
            return [(name, script(data))], None
        if ext == "bsp":
            return level.convert(name, data[0], data[1], [np.asarray(Image.open(io.BytesIO(p)).convert("RGB")) for p in data[2]]), None
        if ext == "wav":
            return [(name, rtcw.sound(data))], None
        if ext in ("md3", "mdc") and data.startswith(b"SAME"):
            return [(low[:-4] + ".mdc", data)], None
        if ext in ("md3", "mdc", "mdx"):
            return {"md3": md3, "mdc": mdc, "mdx": mdx}[ext](name, data), None
    except Exception as e:      # keep the original and say so
        return [(name, data[0] if isinstance(data, tuple) else data)], f"{name}: {type(e).__name__}: {e}"
    return [(name, data)], None


class Source:
    """The archives of the game as one: a later one replaces files of those before."""

    def __init__(self, path):
        paths = [os.path.join(path, f"pak{k}.pk3") for k in range(3)] if os.path.isdir(path) else [path]
        self.zips = [zipfile.ZipFile(p) for p in paths if os.path.exists(p)]
        if not self.zips:
            raise FileNotFoundError(os.path.join(path, "pak0.pk3"))
        self.files = {}
        for z in self.zips:
            for i in z.infolist():
                if not i.is_dir():
                    self.files[i.filename.lower()] = z, i

    def __contains__(self, name):
        return name in self.files

    def read(self, name):
        z, i = self.files[name]
        return z.read(i)

    def close(self):
        for z in self.zips:
            z.close()


def wanted_file(n, levels):
    ext = n.rsplit(".", 1)[-1]
    if n.startswith(KEEP):
        return True
    if ext == "cfg" and "/" not in n:      # what somebody at Splash Damage played with
        return False
    if ext in DROP_TYPES or n.startswith(DROP_FOLDERS):
        return False
    m = re.match(r"(?:maps|levelshots|scripts|sound/maps|sound/vo)/([a-z]+)[/._]", n)
    if m and m.group(1) in LEVELS and m.group(1) not in levels:
        return False
    if n.startswith("levelshots/") and "_" in n:        # the maps for the commander: the split screen has none
        return False
    return not (n.startswith("maps/") and n.endswith("_lms.script"))


def convert_pack(source, target, jobs=None, progress=lambda done, total: None, line=print, levels=None):
    """progress may raise to stop. Returns sizes before and after, files, warnings."""
    with ProcessPoolExecutor(jobs) as pool:
        try:
            return _convert_pack(source, target, pool, progress, line, levels)
        except BaseException:
            pool.shutdown(wait=False, cancel_futures=True)
            raise


def _convert_pack(source, target, pool, progress, line, levels):
    before, after, seen, bad = collections.Counter(), collections.Counter(), set(), 0
    src = Source(source)
    here = [m for m in LEVELS if f"maps/{m}.bsp" in src]
    levels = [m for m in here if not levels or m in levels]
    if not levels:
        raise ValueError("no level of Enemy Territory in there")
    names = [n for n in src.files if wanted_file(n, levels)]
    pictures = {n.rsplit(".", 1)[0] for n in src.files if n.endswith(TEXTURE)}
    # the names of textures that a level, a model or a script mentions
    said = set()
    for n in names:
        if n.endswith((".bsp", ".md3", ".mdc", ".mdm", ".skin", ".script", ".weap", ".shadow", ".char", ".sps")):
            said |= {re.sub(rb"\.(tga|jpg)$", b"", x.lower().replace(b"\\", b"/")).decode("latin-1")
                     for x in re.findall(rb'(?:textures|models|gfx|sprites)[/\\][^\0"\s,]+', src.read(n), re.I)}
    texts = [src.read(n) for n in names if n.endswith(".shader")]
    # the engine asks for these by name
    said |= {x for t in texts for x in re.findall(r"^(textures/(?:sfx|effects|common|hud|decals|wood|metal)\S*)", t.decode("latin-1").lower(), re.M)
             if x.startswith(("textures/sfx/construction", "textures/sfx/capt"))}
    text, shown = shader_text(texts, pictures, said)
    shown |= said
    entries = {}
    for t in texts:
        for k, v in level.shader_entries(t.decode("latin-1")).items():
            entries.setdefault(k, v)
    names = [n for n in names if not n.endswith(".shader") and
             not (n.startswith("textures/") and n.endswith(TEXTURE) and n.rsplit(".", 1)[0] not in shown)]
    names.sort(key=lambda n: (n.endswith((".jpg", ".md3")), n))     # a TGA wins over a JPEG, a MDC over a MD3 of the same name
    models = {}

    def read(n):
        data = src.read(n)
        if n.endswith(".bsp"):
            light = sorted(k for k in src.files if re.fullmatch(re.escape(n[:-4]) + r"/lm_\d+\.tga", k))
            return data, entries, [src.read(k) for k in light]
        # the five classes of a side have the same figure, many weapons the same hand
        if n.endswith((".mdm", ".md3", ".mdc")) and n[-6:-4] not in ("_1", "_2"):
            first = models.setdefault(hashlib.sha256(data).digest(), n)
            if first != n:
                return b"SAME" + first.encode() + b"\0"
        return data
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as dst:
        dst.writestr("scripts/all.shader", text)
        before["shader"], after["shader"] = sum(map(len, texts)), len(text)
        for done, (n, (files, error)) in enumerate(zip(names, pool.map(convert, ((n, read(n)) for n in names), chunksize=4))):
            progress(done, len(names))
            ext = n.rsplit(".", 1)[-1]
            before[ext] += src.files[n][1].file_size
            if error:
                line(error)
                bad += 1
            for name, data in files:
                if name in seen:
                    continue
                seen.add(name)
                after[ext] += len(data)
                # textures and sounds do not get smaller and would only cost time to unpack
                dst.writestr(name, data, zipfile.ZIP_STORED if name.endswith((".rtx", ".wav", ".mdp")) else None)
    src.close()
    rtcw.in_order(target, ORDER)
    with zipfile.ZipFile(target, "a") as dst:         # whole sectors: see the archive reader in et_dc.c
        dst.comment = b" " * (-os.path.getsize(target) % 2048)
    return before, after, len(seen), bad


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("source")
    p.add_argument("target")
    p.add_argument("--levels", default="", help="only these, with commas")
    p.add_argument("-j", type=int, default=None)
    a = p.parse_args()
    before, after, files, bad = convert_pack(a.source, a.target, a.j, line=lambda text: print("warning:", text, file=sys.stderr),
                                             levels=[x for x in a.levels.split(",") if x])
    for e, s in before.most_common(14):
        print(f"{e:8} {s / 1024:10.0f} KB -> {after[e] / 1024:8.0f} KB")
    print(f"{files} files, {bad} warnings")


if __name__ == "__main__":
    main()
