"""World geometry for the PowerVR renderer (dc/sys/dc_world.cpp).

For every map one .dcw file with the surfaces of all portal areas and brush
models of the .proc, split into chunks of at most MAX_VERTS vertices, as
triangle strips with the static light of the map baked into the vertex
colours. The engine copies the blob of an area or model into video memory
and reads it from there, so it takes no main memory.

    char  "DCW1"
    int32 number of blobs
    blob table, sorted by hash:
        uint32 hash of the model name (path_hash), uint32 offset, uint32 size

    blob: int32 number of chunks, 28 bytes 0, then per chunk 32 bytes
        float  origin[3]
        int16  extent[3]     in 1/8 units, the minimum is the origin
        uint16 material      index in materials.dct
        uint8  numVerts, uint8 numCoarse, uint16 stripBytes
        uint32 data          offset in the blob: vertices, then strips
        uint32 numTris       bits 0-10, bit 11: more layers follow the strips,
                             bits 12-21 and 22-31: layers in the vertices,
                             number of the lamp in "_lights" + 1, 0: none
    vertex: int16 xyz in 1/8 units, uint8 strength[2], int16 st in 1/1024,
        uint32 0x00RRGGBB
    strips: uint8 number of vertices, then their indices, filled up to 4 bytes
    numCoarse, if not 0: small decoration has a coarser version for far away, of
        the first numCoarse vertices. The 8 bytes before the vertices are float
        how far it is off, in units, uint16 bytes of its strips and uint16 how
        far before the vertices these start.
    more layers: per pair uint16 lamp[2] as above, then uint8 strength[2] per
        vertex, filled up to 4 bytes; bit 15 of lamp[0]: another pair follows

    The colour of a vertex holds the lights that never change. Lamps that
    flicker or are switched have a layer of their own: the engine adds
    (strength / 255)^2 * tint * colour of the lamp before the gamma curve.
    "_lights": per lamp 32 bytes
        uint32 hash of the name of its entity
        float  tint[3], float start[3]      colour at the start of the map
        4 bytes 0

materials.dct and textures.dcp hold the materials of all maps, see
write_materials().
"""

from __future__ import annotations

import os
import re
import struct
from collections import Counter, defaultdict

import numpy as np

from . import entitydefs, images, pieces, pipeline, skinlod
from .lexer import TokenStream, tokenize
from .materials import parse_image_expr

MAX_VERTS = 120
MAX_EXTENT = 3800.0     # units, int16 / 8 minus a margin
COARSE_FEWEST = 20      # triangles of decoration that gets a coarser version
COARSE_EXTENT = 200.0   # units, larger ones need their vertices for the light
PART = 96 * 1024                # bytes of merged decoration in one piece
MAX_EDGE = 128.0        # longer edges are split for the light
AMBIENT = 0.05
LIGHT_SCALE = 2.0       # r_lightScale
MAX_LAMPS = 1023        # flickering and switched ones per map
MAX_LAYERS = 6          # lamps per chunk, two take no space
GAMMA = 1.25            # brighter midtones, TV sets show dark scenes darker than monitors

OPAQUE, PUNCH, BLEND, ADD, FILTER, DARKEN, GLASS, SKY = range(8)
FULLBRIGHT, TWOSIDED, BLACK, MOVING = 1, 2, 4, 8
BLENDS = {"add": ADD, "gl_one,gl_one": ADD, "gl_src_alpha,gl_one": ADD,
          "blend": BLEND, "gl_src_alpha,gl_one_minus_src_alpha": BLEND,
          "gl_zero,gl_one_minus_src_color": DARKEN,
          "gl_zero,gl_one_minus_src_alpha": BLEND,      # of black, see BLACK
          "filter": FILTER, "modulate": FILTER, "gl_dst_color,gl_zero": FILTER, "gl_zero,gl_src_color": FILTER,
          "gl_one,gl_zero": OPAQUE, "opaque": OPAQUE}


def path_hash(name: str) -> int:
    h = 0x811C9DC5
    for c in name.lower().encode("latin-1", "replace"):
        h = ((h ^ c) * 0x01000193) & 0xFFFFFFFF
    return h


# ----------------------------------------------------------------- materials

def draw_passes(mat, textures: dict):
    """(texture, mode, flags) of the base pass and of a glow pass, or None"""
    two = TWOSIDED if "twosided" in mat.flags else 0
    faces = MOVING if mat.deform in ("sprite", "tube", "flare") else 0
    base = glow = None
    for st in mat.stages:
        if st.image is None or st.blend in ("bumpmap", "specularmap"):
            continue
        name = pipeline._out_name(st.image)
        info = textures.get(name)
        if info is None:
            continue
        moving = MOVING if st.moving else faces
        if st.mask_color:
            # Glass: the alpha mask of a reflection the PowerVR cannot compute,
            # drawn as a faint shine instead.
            if base is None and "translucent" in mat.flags:
                base = (name, GLASS, two | FULLBRIGHT | moving)
            continue
        if st.blend == "diffusemap":
            if base is None or base[2] & FULLBRIGHT:
                if base is not None and base[1] == ADD:
                    glow = glow or base
                mode = OPAQUE
                if st.alpha_test:
                    mode = PUNCH
                elif info["format"] != "RGB565" and "translucent" in mat.flags | {
                        "translucent" if "decal_macro" in mat.flags else ""}:
                    mode = ADD if pipeline.shows_stars(mat, st) else BLEND
                base = (name, mode, two | moving)
            continue
        mode = BLENDS.get(st.blend)
        if mode is None:
            continue
        if mode == OPAQUE and st.alpha_test:
            mode = PUNCH
        entry = (name, mode, two | moving | FULLBRIGHT | (BLACK if st.blend == "gl_zero,gl_one_minus_src_alpha" else 0))
        if base is None:
            base = entry
        elif glow is None and mode == ADD:
            glow = entry
    return base, glow


def bump_image(mat, textures: dict):
    """file of the normal map, or None"""
    for st in mat.stages:
        if st.blend == "bumpmap" and st.image is not None:
            name = pipeline._out_name(st.image)
            return name if textures.get(name, {}).get("format") == "NORMAL" else None
    return None


def image_hash(name: str) -> int:
    """Independent of the spelling of image programs: no blanks, no .tga"""
    return path_hash(name.lower().replace(".tga", "").replace(" ", "").replace("\t", ""))


def write_materials(mats: dict, texdir: str, textures: dict, out: str) -> tuple[dict, int]:
    """textures.dcp: all .dt files used, each on a 32 byte boundary.
    images.dct: "DCI1", count, then sorted by hash the uint32 hash of each
    image name (see image_hash) and its uint32 offset, for the GUIs, whose
    materials the engine evaluates itself.
    materials.dct: "DCM3", count, then sorted by hash 16 bytes each:
    uint32 hash, uint32 offset and uint32 glow offset (0: none) in
    textures.dcp, uint8 mode | glow mode << 4, uint8 flags | glow flags << 4,
    uint16 number of the normal map + 1 (0: none). After them the number of
    normal maps and their uint32 offsets in textures.dcp. A sky (mode SKY) has
    its six sides there, from the number of the normal map on; one without shows
    the sky of the map, see sky_of(). Then the number of materials that look
    different with parm7 = 1 and for each its number and that of the other one.
    Returns the index of each material name."""
    os.makedirs(out, exist_ok=True)
    offsets: dict[str, int] = {}
    entries = []
    bumps: list[int] = []
    numbers: dict = {}          # of the first one in bumps + 1
    broken: list[tuple[str, str]] = []
    with open(os.path.join(out, "textures.dcp"), "wb") as f:
        f.write(b"DCT1" + bytes(28))

        def place(p):
            if p is None:
                return 0
            if p[0] not in offsets:
                with open(os.path.join(texdir, p[0]), "rb") as t:
                    data = t.read()
                offsets[p[0]] = f.tell()
                f.write(data + bytes(-len(data) % 32))
            return offsets[p[0]]

        def number_of(files):
            if files not in numbers:
                numbers[files] = len(bumps) + 1
                bumps.extend(place((f,)) for f in files)
            return numbers[files]

        for name, mat in mats.items():
            sky = pipeline.sky_stage(mat)
            if sky or mat.sort == "portalsky":
                files = tuple(f for f, _ in pipeline.sky_faces(sky)) if sky else ()
                if all(f in textures for f in files):
                    entries.append((path_hash(name), name, 0, 0, SKY, FULLBRIGHT, number_of(files) if files else 0))
                    continue
            base, glow = draw_passes(mat, textures)
            if mat.broken:
                other = draw_passes(mat.broken, textures)
                if base is None:
                    base, glow = other      # shown once it is broken, the engine checks the condition
                elif other[0] is not None and other != (base, glow):
                    b, g = other
                    changed = name + "\tparm7"
                    broken.append((name, changed))
                    entries.append((path_hash(changed), changed, place(b), place(g), b[1] | (g[1] if g else 0) << 4,
                                    b[2] | (g[2] if g else 0) << 4, 0))
            if base is None:
                continue
            where, over = place(base), place(glow)
            bump = bump_image(mat, textures) if base[1] == OPAQUE and not base[2] & FULLBRIGHT else None
            number = number_of((bump,)) if bump else 0
            entries.append((path_hash(name), name, where, over, base[1] | (glow[1] if glow else 0) << 4,
                            base[2] | (glow[2] if glow else 0) << 4, number))
        images: dict[int, int] = {}
        sources: dict[int, str] = {}
        for n, i in textures.items():
            if i["kind"] in ("gui", "font", "diffuse"):
                h = image_hash(i["source"])
                if h in images:
                    print(f"warning: the image {i['source']} has the hash of {sources[h]}, which stands for both")
                else:
                    images[h], sources[h] = place((n,)), i["source"]
        size = f.tell()
    with open(os.path.join(out, "images.dct"), "wb") as f:
        f.write(b"DCI1" + struct.pack("<I", len(images)))
        for i in sorted(images.items()):
            f.write(struct.pack("<II", *i))
    every, entries = sorted(entries), []
    index = {}
    for e in every:
        if entries and entries[-1][0] == e[0]:
            print(f"warning: the material {e[1]} has the hash of {entries[-1][1]}, which stands for both")
        else:
            entries.append(e)
        index[e[1]] = len(entries) - 1
    with open(os.path.join(out, "materials.dct"), "wb") as f:
        f.write(b"DCM3" + struct.pack("<I", len(entries)))
        for e in entries:
            f.write(struct.pack("<III2BH", e[0], *e[2:]))
        f.write(struct.pack(f"<I{len(bumps)}I", len(bumps), *bumps))
        f.write(struct.pack("<I", len(broken)))
        for a, b in broken:
            f.write(struct.pack("<2H", index[a], index[b]))
    return index, size


def sky_of(proc, mats: dict, index: dict[str, int]) -> int | None:
    """the cube map most surfaces of the map show"""
    found = Counter(s.material.lower() for m in proc.models for s in m.surfaces)
    skies = [k for k in found if k in index and pipeline.sky_stage(mats[k])]
    return index[max(skies, key=lambda k: (found[k], k))] if skies else None


# -------------------------------------------------------------------- lights

def parse_entities(map_raw: bytes) -> list[dict]:
    text = map_raw.decode("latin-1")
    return [dict(re.findall(r'^\s*"([^"]+)"\s+"([^"]*)"', part, re.M))
            for part in re.split(r"^// entity", text, flags=re.M)[1:]]


_NUMBER = re.compile(r"\s*([-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?)")


def number(s: str) -> float:
    """as atof: the number at the start, else 0"""
    m = _NUMBER.match(s)
    return float(m.group(1)) if m else 0.0


def _vec(s, default=(0.0, 0.0, 0.0)):
    try:
        v = [number(x) for x in s.split()]
    except (AttributeError, ValueError):
        v = []
    return np.array(v[:3] if len(v) >= 3 else default, np.float32)


def _axis(ent) -> np.ndarray:
    if ent.get("rotation"):
        m = np.array([number(x) for x in ent["rotation"].split()], np.float32)
        if m.size == 9:
            return m.reshape(3, 3)
    a = np.radians(number(str(ent.get("angle", 0))))
    return np.array([[np.cos(a), np.sin(a), 0], [-np.sin(a), np.cos(a), 0], [0, 0, 1]], np.float32)


class LightImages:
    """projection and falloff image of the light materials"""
    def __init__(self, vfs):
        self.vfs = vfs
        self.defs = {}
        self.no_light = set()       # fog and blend lights, the game draws them
        for e in vfs.files("materials/", ".mtr"):
            text = re.sub(r"//[^\n]*|/\*.*?\*/", "", vfs.read(e.name).decode("latin-1"), flags=re.S)
            for m in re.finditer(r"(?m)^\s*(?:material\s+)?(lights/[^\s{]+)\s*\{((?:[^{}]|\{[^{}]*\})*)\}", text):
                self.defs.setdefault(m[1].lower(), m[2])
            for m in re.finditer(r"(?m)^[ \t]*(?:material\s+)?([\w./\-]+)\s*\{((?:[^{}]|\{[^{}]*\})*)\}", text):
                if re.search(r"(?i)\b(?:fog|blend)light\b", re.sub(r'"[^"]*"', "", m[2])):
                    self.no_light.add(m[1].lower())
        self.cache = {}
        self.entities = entitydefs.load(vfs)
        self.scripted = set()       # $names in scripts
        for e in vfs.files("", ".script"):
            self.scripted.update(re.findall(r"\$(\w+)", vfs.read(e.name).decode("latin-1").lower()))

    def flickers(self, name: str | None) -> bool:
        """changes the material its colour on its own?"""
        for m in re.finditer(r"(?im)^\s*(?:rgba?|red|green|blue|color|if)\b([^\n]*)",
                             self.defs.get((name or "").lower(), "")):
            # a hum of 10 % is not worth a layer: ((.1 * sintable[...]) + .9)
            if re.search(r"(?i)\btime\b|\bsound\b|parm[4-9]", m[1]) and not re.search(r"\+\s*0?\.9\d*\s*\)", m[1]):
                return True
        return False

    def ambient(self, name: str | None) -> bool:
        return "ambientlight" in self.defs.get((name or "").lower(), "").lower().split()

    def spectrum(self, name: str | None) -> str:
        m = re.search(r"(?i)\bspectrum\s+(\S+)", self.defs.get((name or "").lower(), ""))
        return m[1] if m else "0"

    def _image(self, text: str):
        try:
            img = images.evaluate_with_precompressed(self.vfs, parse_image_expr(TokenStream(tokenize(text))))
        except Exception:       # an image the data does not have: plain light
            return None
        step = max(1, max(img.shape[:2]) // 64)
        return np.asarray(img[::step, ::step, :3], np.float32) / 255.0

    def get(self, name: str | None):
        name = (name or "lights/defaultpointlight").lower()
        if name not in self.cache:
            body = self.defs.get(name, "")
            fall = re.search(r"(?i)lightfalloffimage\s+([^\n]+)", body)
            proj = re.search(r"(?i)(?<![a-z])map\s+([^\n]+)", body)
            self.cache[name] = (self._image(proj[1]) if proj else None, self._image(fall[1]) if fall else None)
        return self.cache[name]


def _sample(img, s, t):
    """bilinear, black outside"""
    if img is None:     # round spot
        r = 1.0 - np.minimum(1.0, ((s * 2 - 1) ** 2 + (t * 2 - 1) ** 2))
        return np.repeat(r[:, None], 3, 1)
    h, w = img.shape[:2]
    x, y = s * w - 0.5, t * h - 0.5
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = (x - x0)[:, None], (y - y0)[:, None]

    def at(yy, xx):
        return img[np.clip(yy, 0, h - 1), np.clip(xx, 0, w - 1)]
    c = (at(y0, x0) * (1 - fx) + at(y0, x0 + 1) * fx) * (1 - fy) + (at(y0 + 1, x0) * (1 - fx) + at(y0 + 1, x0 + 1) * fx) * fy
    return c * ((s >= 0) & (s <= 1) & (t >= 0) & (t <= 1))[:, None]


class Light:
    lamp = False            # flickers or is switched
    start = None            # colour at the start of the map, if not self.color
    spectrum = "0"

    def __init__(self, ent, lib: LightImages):
        self.name = ent.get("name", "")
        self.origin = _vec(ent.get("light_origin") or ent.get("origin"))
        self.color = _vec(ent.get("_color"), (1.0, 1.0, 1.0))
        rot = dict(ent)
        if ent.get("light_rotation"):
            rot["rotation"] = ent["light_rotation"]
        self.axis = _axis(rot)
        self.shadows = ent.get("noshadows", "0") != "1"
        self.proj, self.fall = lib.get(ent.get("texture"))
        self.ambient = lib.ambient(ent.get("texture"))      # from everywhere, without shadows
        self.spectrum = lib.spectrum(ent.get("texture"))
        self.target = None
        if ent.get("light_target"):
            self.target = _vec(ent["light_target"])
            self.right, self.up = _vec(ent.get("light_right")), _vec(ent.get("light_up"))
            self.start = _vec(ent.get("light_start"), self.target * 0)
            self.end = _vec(ent.get("light_end"), self.target)
            self.source = self.origin
            reach = float(np.linalg.norm(self.end) + np.linalg.norm(self.right) + np.linalg.norm(self.up))
            self.reach = np.full(3, reach, np.float32)
        else:
            r = float(ent.get("light", 300) or 300)
            self.radius = np.maximum(_vec(ent.get("light_radius"), (r, r, r)), 1.0)
            self.source = self.origin + _vec(ent.get("light_center")) @ self.axis
            self.reach = np.abs(self.axis).T @ self.radius

    def intensity(self, pts: np.ndarray) -> np.ndarray:
        p = (pts - self.origin) @ self.axis.T
        if self.target is None:
            q = p / self.radius * 0.5 + 0.5
            s, t, f = q[:, 0], q[:, 1], q[:, 2]
        else:
            dist = max(float(np.linalg.norm(self.target)), 1.0)
            z = p @ (self.target / dist)
            scale = dist / np.maximum(z, 0.1) * 0.5
            s = p @ self.right / max(float(self.right @ self.right), 1.0) * scale + 0.5
            t = p @ -self.up / max(float(self.up @ self.up), 1.0) * scale + 0.5
            a, b = float(np.linalg.norm(self.start)), float(np.linalg.norm(self.end))
            f = np.where(z > 0, (z - a) / max(b - a, 1.0), -1.0)
        if self.fall is None:
            edge = np.clip(1.0 - np.abs(f * 2 - 1), 0, 1) if self.target is None else np.clip(1.0 - f, 0, 1) * (f >= 0)
            fall = np.repeat(edge[:, None], 3, 1)
        else:
            fall = _sample(self.fall, f, np.full(len(f), 0.5, np.float32))
        return _sample(self.proj, s, t) * fall * self.color


MOVERS = re.compile(r"idMover|idElevator|idRotater|idPlat|idDoor|idBobber|idPendulum|idSplinePath|idAI|idActor|idMoveable|idAnimated", re.I)


def moves(entity: dict, lib: LightImages) -> bool:
    """can it carry a light away from its place?"""
    return bool(MOVERS.match(lib.entities.resolve(entity.get("classname", "")).get("spawnclass", "")))


def map_lights(entities: list[dict], lib: LightImages) -> list[Light]:
    out = []
    # whoever is named by another entity can be switched by it
    movers = {e.get("name", "").lower() for e in entities if moves(e, lib)}
    binds = {e["name"].lower(): e["bind"].lower() for e in entities if e.get("name") and e.get("bind")}
    named = {v.lower() for e in entities for k, v in e.items() if k not in ("name", "bind", "model", "classname")}
    lamps = 0
    for e in entities:
        if (name := e.get("classname", "")) != "light":
            base = lib.entities.resolve(name)       # torches, lamps
            if base.get("spawnclass") != "idLight":
                continue
            e = base | e
        if e.get("nodiffuse", "0") == "1" or e.get("texture", "").lower() in lib.no_light:
            continue
        # its light goes with it: the game takes it off the map then (dcMoved)
        carried, seen = binds.get(e.get("name", "").lower()), set()
        while carried and carried not in movers and carried not in seen:
            seen.add(carried)
            carried = binds.get(carried)
        off = any(e.get(k, "0") == "1" for k in ("start_off", "extinguished"))
        own = e.get("name", "").lower()
        switched = own and (own in named or own in lib.scripted or "extinguished" in e or e.get("break", "0") == "1"
                            or e.get("health", "0") not in ("", "0"))
        if off and not switched:
            continue
        light = Light(e, lib)
        if light.color.max() <= 0:
            continue
        light.lamp = bool(own and (switched or carried in movers or lib.flickers(e.get("texture")))) and lamps < MAX_LAMPS
        if off:
            if not light.lamp:
                continue
            light.start = np.zeros(3, np.float32)
        lamps += light.lamp
        out.append(light)
    return out


def _hits(o, v, tris):
    """which segments o + v hit a triangle"""
    a, e1, e2 = tris
    o, v = o[:, None], v[:, None]
    p = np.cross(v, e2[None])
    det = (e1[None] * p).sum(2)
    inv = np.where(np.abs(det) > 1e-6, 1.0 / np.where(det == 0, 1, det), 0)
    s = o - a[None]
    u = (s * p).sum(2) * inv
    q = np.cross(s, np.broadcast_to(e1[None], s.shape))
    w = (v * q).sum(2) * inv
    t = (e2[None] * q).sum(2) * inv
    return ((inv != 0) & (u >= 0) & (w >= 0) & (u + w <= 1) & (t > 0) & (t < 0.995)).any(1)


def _blocked(start, source, tris):
    """which of the points can't see the light at source

    Seen from the light, on the six faces of a cube: neighbouring points are
    only tested against the triangles that overlap them there."""
    a, e1, e2 = tris
    hit = np.zeros(len(start), bool)
    rel = start - source
    corners = np.stack([a, a + e1, a + e2], 1) - source
    face = np.abs(rel).argmax(1) * 2 + (np.take_along_axis(rel, np.abs(rel).argmax(1)[:, None], 1)[:, 0] < 0)
    for f in np.unique(face):
        axis, sign = f // 2, -1 if f % 2 else 1
        others = [i for i in range(3) if i != axis]
        depth = corners[:, :, axis] * sign
        front = np.nonzero((depth > 0).any(1))[0]
        if not len(front):
            continue
        depth = depth[front]
        flat = corners[front][:, :, others] / np.maximum(depth, 1e-3)[:, :, None]
        lo, hi, near = flat.min(1) - 1e-3, flat.max(1) + 1e-3, depth.min(1) - 1.0
        across = (depth <= 1e-3).any(1)           # goes past the light
        lo[across], hi[across] = -np.inf, np.inf
        idx = np.nonzero(face == f)[0]
        far = rel[idx, axis] * sign
        spot = rel[idx][:, others] / np.maximum(far, 1e-3)[:, None]
        cell = np.clip((spot + 1) * 16, 0, 31).astype(int)
        order = np.lexsort((far, cell[:, 0], cell[:, 1]))
        idx, far, spot = idx[order], far[order], spot[order]
        for i in range(0, len(idx), 64):
            part = spot[i:i + 64]
            t = front[((lo <= part.max(0)) & (hi >= part.min(0))).all(1) & (near < far[i:i + 64].max())]
            if len(t):
                k = idx[i:i + 64]
                hit[k] = _hits(start[k], source - start[k], (a[t], e1[t], e2[t]))
    return hit


def _shine(light: Light, pts, normals, casters):
    """indices of the points the light reaches, and its light there"""
    idx = np.nonzero((np.abs(pts - light.origin) <= light.reach).all(1))[0]
    if len(idx):
        d = light.source - pts[idx]
        ndl = (d * normals[idx]).sum(1) / np.maximum(np.linalg.norm(d, axis=1), 1e-3)
        if light.ambient:
            ndl[:] = 1.0
        idx, ndl = idx[ndl > 0], ndl[ndl > 0]
    if not len(idx):
        return idx, np.zeros((0, 3), np.float32)
    c = light.intensity(pts[idx]) * ndl[:, None] * LIGHT_SCALE
    on = c.max(1) > 0.004
    idx, c = idx[on], c[on]
    if light.shadows and not light.ambient and len(idx) and casters is not None:
        a, e1, e2, lo, hi = casters
        near = ((lo <= light.origin + light.reach) & (hi >= light.origin - light.reach)).all(1)
        if near.any():
            s = pts[idx] + normals[idx] * 1.0
            c[_blocked(s, light.source, (a[near], e1[near], e2[near]))] = 0
    return idx, c


def to_colour(total: np.ndarray) -> np.ndarray:
    return np.clip(total, 0, 1) ** (1 / GAMMA)


def bake_linear(pts, normals, lights: list[Light], casters, spectrum: str = "0") -> tuple[np.ndarray, dict[int, np.ndarray]]:
    """sum of the lights that never change, and the light of every lamp by its number"""
    total = np.full((len(pts), 3), AMBIENT if spectrum == "0" else 0.0, np.float32)
    lamps = {}
    number = -1
    for light in lights:
        number += light.lamp
        if light.spectrum != spectrum:
            continue
        idx, c = _shine(light, pts, normals, casters)
        if light.lamp:
            if len(idx) and c.max() > 0.01:
                lamps[number] = full = np.zeros((len(pts), 3), np.float32)
                full[idx] = c
        else:
            total[idx] += c
    return total, lamps


def bake(pts, normals, lights: list[Light], casters) -> np.ndarray:
    """light on the points, 0..1"""
    total, lamps = bake_linear(pts, normals, lights, casters)
    return to_colour(total + sum(lamps.values()))


class Lamps:
    """the table "_lights" and the layers of the chunks"""
    def __init__(self, lights: list[Light]):
        self.lights = [x for x in lights if x.lamp]
        self.tint = [self._tint(x) for x in self.lights]

    @staticmethod
    def _tint(light: Light) -> np.ndarray:
        """what the brightest point gets with a white lamp, in the mean colour of its image"""
        img = [x for x in (light.proj, light.fall) if x is not None]
        colour = np.ones(3, np.float32)
        for x in img:
            mean = x.reshape(-1, 3).mean(0)
            colour = colour * mean / max(float(mean.max()), 1e-6)
        return colour / max(float(colour.max()), 1e-6) * LIGHT_SCALE

    def table(self) -> bytes:
        return b"".join(struct.pack("<I6f4x", path_hash(x.name), *t, *(x.color if x.start is None else x.start))
                        for x, t in zip(self.lights, self.tint))

    def layers(self, total: np.ndarray, lamps: dict[int, np.ndarray], used) -> tuple[np.ndarray, list]:
        """(light that stays, [(number, strengths)]) for a chunk"""
        total = total[used]
        found = []
        for n, c in lamps.items():
            c = c[used]
            peak = float(c.max())
            if peak > 0.01:
                found.append((float(c.sum()) + peak * len(used) * 0.2, n, c, peak))
        found.sort(key=lambda f: -f[0])
        out = []
        for k, (_, n, c, peak) in enumerate(found):
            light = self.lights[n]
            # the third and further ones take space: only what can be seen
            if k < 2 or (k < MAX_LAYERS and peak > 0.06):
                full = self.tint[n] * light.color
                ch = int(np.argmax(full))
                out.append((n, np.rint(np.sqrt(np.clip(c[:, ch] / full[ch], 0, 1)) * 255).astype(np.int64)))
            elif light.start is None:
                total = total + c
        return total, out


# ------------------------------------------------------------------ geometry

def fog_boxes(entities: list[dict], lib: LightImages) -> list[tuple]:
    """origin, axis and radius of the fog lights"""
    out = []
    for e in entities:
        if e.get("texture", "").lower() in lib.no_light and not e.get("light_target"):
            r = float(e.get("light", 300) or 300)
            out.append((_vec(e.get("light_origin") or e.get("origin")),
                        _axis(e | {"rotation": e["light_rotation"]} if e.get("light_rotation") else e),
                        np.maximum(_vec(e.get("light_radius"), (r, r, r)), 1.0)))
    return out


def cut_at_fog(v: np.ndarray, idx: np.ndarray, boxes: list[tuple]):
    """The renderer computes fog per corner. It begins at the upper side of its
    light and is full 125 units below: corners there keep it from the wall above."""
    for origin, axis, radius in boxes:
        for depth in (0.0, 60.0, 125.0):
            p = (v[:, :3] - origin) @ axis.T
            t = p[idx]
            near = ((t.min(1) <= radius) & (t.max(1) >= -radius)).all(1)
            h = p[:, 2] - (radius[2] - depth)
            h = np.where(np.abs(h) < 1.0, 0.0, h)
            side = np.sign(h)[idx]
            cut = near & (side.min(1) < 0) & (side.max(1) > 0)
            if depth >= radius[2] * 2 or not cut.any():
                continue
            verts, tris, made = [v], [idx[~cut]], {}

            def corner(a, b):
                key = (min(a, b), max(a, b))
                if key not in made:
                    a, b = key
                    made[key] = len(v) + len(made)
                    verts.append((v[a] + (v[b] - v[a]) * (h[a] / (h[a] - h[b])))[None])
                return made[key]
            new = []
            for tri in idx[cut].tolist():
                for sign in (1, -1):
                    poly = []
                    for k in range(3):
                        a, b = tri[k], tri[(k + 1) % 3]
                        if h[a] * sign >= 0:
                            poly.append(a)
                        if h[a] * h[b] < 0:
                            poly.append(corner(a, b))
                    new += [(poly[0], poly[k], poly[k + 1]) for k in range(1, len(poly) - 1)]
            v = np.concatenate(verts).astype(v.dtype)
            idx = np.concatenate(tris + [np.array(new, idx.dtype)])
    return v, idx


def split_edges(v: np.ndarray, idx: np.ndarray, limit: float = MAX_EDGE):
    """Halve edges longer than the limit. The decision depends on the edge
    alone, so triangles that share it stay without cracks."""
    verts = [tuple(x) for x in v]
    lookup = {x: i for i, x in enumerate(verts)}
    tris = [tuple(t) for t in idx.reshape(-1, 3)]
    out = []
    while tris:
        t = tris.pop()
        p = [np.array(verts[i][:3]) for i in t]
        lengths = [float(((p[k] - p[(k + 1) % 3]) ** 2).sum()) for k in range(3)]
        k = max(range(3), key=lengths.__getitem__)
        if lengths[k] <= limit * limit:
            out.append(t)
            continue
        a, b, c = t[k], t[(k + 1) % 3], t[(k + 2) % 3]
        # the same rounding from both sides of the edge
        lo, hi = sorted((verts[a], verts[b]))
        mid = tuple(np.float32((np.float64(x) + np.float64(y)) / 2) for x, y in zip(lo, hi))
        m = lookup.setdefault(mid, len(verts))
        if m == len(verts):
            verts.append(mid)
        tris += [(a, m, c), (m, b, c)]
    return np.array(verts, np.float32).reshape(-1, 8), np.array(out, np.int32).reshape(-1, 3)


def fit_deformed(v: np.ndarray, tris: np.ndarray, deform: str):
    """Surfaces with a deform are not split for the light, but a triangle has to
    fit into a piece. Only what is too large changes: beams become several quads
    one behind the other, other quads that turn to the viewer get smaller, and
    the rest is split like a wall."""
    tris = tris.reshape(-1, 3)
    p = v[tris, :3]
    large = (p.max(1) - p.min(1)).max(1) >= MAX_EXTENT
    if not large.any():
        return v, tris
    if deform not in ("sprite", "tube", "flare"):
        return split_edges(v, tris, MAX_EXTENT / 2)
    verts, out = list(v), []
    for part in skinlod.parts(v[:, :3], tris):
        part = np.array(part).reshape(-1, 3)
        used = np.unique(part)
        q = v[used, :3].astype(np.float64)
        size = float((q.max(0) - q.min(0)).max())
        if size < MAX_EXTENT:
            out += part.tolist()
            continue
        if deform == "tube" and len(used) == 4 and len(part) == 2:
            # around the quad: the diagonal is the edge both triangles have
            a, c = sorted(set(part[0].tolist()) & set(part[1].tolist()))
            t = part[0].tolist()
            k = next(i for i in range(3) if t[i] not in (a, c))
            b, c, a = t[k], t[(k + 1) % 3], t[(k + 2) % 3]
            d = next(i for i in part[1].tolist() if i not in (a, c))
            if np.linalg.norm(v[a, :3] - v[b, :3]) < np.linalg.norm(v[b, :3] - v[c, :3]):
                a, b, c, d = b, c, d, a
            # long: a b and d c
            n = int(size / (MAX_EXTENT / 2)) + 1
            gap = 0.5 / size        # weld() would join them, and the engine turns single quads
            for i in range(n):
                k = len(verts)
                near, far = i / n, (i + 1) / n - (gap if i + 1 < n else 0)
                for x, y, f in ((a, b, near), (a, b, far), (d, c, far), (d, c, near)):
                    verts.append((v[x] + (v[y] - v[x]) * f).astype(np.float32))
                out += [[k, k + 1, k + 2], [k, k + 2, k + 3]]
            continue
        mid = q.mean(0)
        for i, x in zip(used, q):
            verts[i] = verts[i].copy()
            verts[i][:3] = mid + (x - mid) * (MAX_EXTENT * 0.99 / size)
        out += part.tolist()
    return np.array(verts, np.float32).reshape(-1, 8), np.array(out, np.int32).reshape(-1, 3)


def strips(tris) -> list[list[int]]:
    """greedy triangle strips that keep the winding"""
    edges = defaultdict(list)
    for n, (a, b, c) in enumerate(tris):
        for x, y, z in ((a, b, c), (b, c, a), (c, a, b)):
            edges[x, y].append((n, z))
    left = set(range(len(tris)))
    out = []

    def grow(path, used):
        while len(path) < 250:
            a, b = path[-2:]
            if len(path) % 2:   # the next triangle is seen from the other side
                a, b = b, a
            for n, c in edges.get((a, b), ()):
                if n in left and n not in used:
                    used.add(n)
                    path.append(c)
                    break
            else:
                return path, used
        return path, used

    for first in range(len(tris)):
        if first not in left:
            continue
        a, b, c = tris[first]
        best = max((grow([x, y, z], {first}) for x, y, z in ((a, b, c), (b, c, a), (c, a, b))), key=lambda r: len(r[1]))
        left -= best[1]
        out.append(best[0])
    return out


def settle(v, tris) -> np.ndarray:
    """The texture repeats, so every part that hangs together moves by whole
    repeats to where the coordinates are small. Brushes far from the origin
    have thousands, and a piece can only hold a span of 64."""
    v = np.array(v)
    for part in skinlod.parts(v[:, :5], tris):
        used = np.unique(np.array(part))
        st = v[used, 3:5].astype(np.float64)
        v[used, 3:5] = st - np.floor((st.min(0) + st.max(0)) / 2)
    return v


def weld(v, tris, rgb, tolerance: float = 0.02):
    """One vertex where several share a place and the texture coordinates and
    have about the same light. The normals only mattered for the light."""
    total, lamps = rgb if isinstance(rgb, tuple) else (rgb, {})
    light = np.concatenate([total, *lamps.values()], axis=1)
    to = np.arange(len(v))
    first: dict[tuple, list[int]] = {}
    for i, key in enumerate(map(tuple, np.concatenate([np.rint(v[:, :3] * 8), np.rint(v[:, 3:5] * 1024)], axis=1))):
        same = first.setdefault(key, [])
        for k in same:
            if np.abs(light[k] - light[i]).max() <= tolerance * max(0.1, float(light[k].max())):
                to[i] = k
                break
        else:
            same.append(i)
    out = to[tris]
    return out[(out[:, 0] != out[:, 1]) & (out[:, 1] != out[:, 2]) & (out[:, 2] != out[:, 0])]


def coarse_piece(pos, used, tris):
    """(vertices, those of the coarse version first; its triangles, how far it
    is off in units), no triangles if it is not worth it"""
    p = pos[used, :3].astype(np.float64)
    size = p.max(0) - p.min(0)
    if len(tris) < COARSE_FEWEST or size.max() > COARSE_EXTENT:
        return used, [], 0.0
    remap = {int(g): i for i, g in enumerate(used)}
    off = float(np.clip(np.linalg.norm(size) * 0.02, 0.15, 1.0))
    left = skinlod.collapse_parts(p, [[remap[int(v)] for v in t] for t in tris], off)
    if len(left) > len(tris) * skinlod.WORTH:
        return used, [], 0.0
    first = sorted({v for t in left for v in t})
    rest = sorted(set(range(len(used))) - set(first))
    return used[first + rest], [tuple(int(used[v]) for v in t) for t in left], off


def blob(surfaces, lamps: Lamps | None = None, coarse: bool = False) -> tuple[bytes, dict]:
    """surfaces: (material index, verts (n, 8), triangles (m, 3), light), light:
    rgb (n, 3) 0..1, or (sum, lamps) of bake_linear() with the Lamps in lamps"""
    heads, data = [], bytearray()
    stats = {"coarse_tris": 0, "chunks": 0, "verts": 0, "tris": 0, "strip_verts": 0, "layers": 0, "layer_bytes": 0}
    for mat, v, tris, rgb in surfaces:
        v = settle(v, tris)
        for used, t in pieces.pieces(v, weld(v, tris, rgb), MAX_VERTS, MAX_EXTENT):
            far, off = [], 0.0
            if coarse:
                used, far, off = coarse_piece(v, used, t)
            remap = {int(g): i for i, g in enumerate(used)}
            if far:
                before = b"".join(bytes([len(s)]) + bytes(s) for s in strips([tuple(remap[i] for i in tri) for tri in far]))
                room = (len(before) + 8 + 15) & ~15
                data += before + bytes(room - 8 - len(before)) + struct.pack("<fHH", off, len(before), room)
                stats["coarse_tris"] += len(far)
            pos, st = v[used, :3], v[used, 3:5]
            org = np.floor(pos.min(0) / 8) * 8
            q = np.rint((pos - org) * 8).astype(np.int64)
            shift = np.floor((st.min(0) + st.max(0)) / 2)
            uv = np.clip(np.rint((st - shift) * 1024), -32768, 32767).astype(np.int64)
            layers = []
            if lamps is None:
                light = rgb[used]
            else:
                light, layers = lamps.layers(*rgb, used)
                light = to_colour(light)
            col = np.rint(light * 255).astype(np.int64)
            local = [tuple(remap[int(i)] for i in tri) for tri in t]
            st_bytes = bytearray()
            for s in strips(local):
                st_bytes.append(len(s))
                st_bytes += bytes(s)
                stats["strip_verts"] += len(s)
            pairs = []
            for k in range(0, len(layers), 2):
                (n0, s0), (n1, s1) = (layers[k:k + 2] + [(-1, np.zeros(len(used), np.int64))])[:2]
                pairs.append((n0 + 1, n1 + 1, s0, s1))
            n0, n1, s0, s1 = pairs[0] if pairs else (0, 0, [0] * len(used), [0] * len(used))
            tail = b""
            for k, (a, b, x, y) in enumerate(pairs[1:], 2):
                tail += struct.pack("<HH", a | (k < len(pairs)) << 15, b) + np.stack([x, y], 1).astype(np.uint8).tobytes()
                tail += bytes(-len(tail) % 4)
            if tail:
                st_bytes += bytes(-len(st_bytes) % 4)       # the engine stops at a strip of length 0
            heads.append((org, q.max(0), mat, len(used) | len({i for tri in far for i in tri}) << 8, len(st_bytes), len(data),
                          min(len(t), 0x7FF) | bool(tail) << 11 | n0 << 12 | n1 << 22))
            st_bytes += tail
            stats["layers"] += len(layers)
            stats["layer_bytes"] += len(tail)
            for i in range(len(used)):
                data += struct.pack("<3h2B2hI", *q[i], int(s0[i]), int(s1[i]), *uv[i], int(col[i, 0]) << 16 | int(col[i, 1]) << 8 | int(col[i, 2]))
            data += st_bytes + bytes(-len(st_bytes) % 16)
            stats["chunks"] += 1
            stats["verts"] += len(used)
            stats["tris"] += len(t)
    base = 32 + 32 * len(heads)
    out = struct.pack("<I28x", len(heads))
    for org, ext, mat, nv, sb, ofs, nt in heads:
        out += struct.pack("<3f3h3HII", *org, *ext, mat, nv, sb, base + ofs, nt)
    out += bytes(data)
    return out + bytes(-len(out) % 32), stats


LARGE = 400.0           # units: one light for all of a model shows from here on


def large_models(entities: list[dict], lights: list[Light], casters, models, done=()) -> list[tuple[int, bytes]]:
    """Light on every vertex of large models that stay where they are, such as
    the rock around the hangar: the engine takes the lamps at the centre of a
    model, and that one's is far below the lit hall. "_lit <model> <origin>":
    uint32 surfaces, per surface uint32 vertices, then the colours, 0xAARRGGBB.
    models(name): the surfaces of the finished model (.dsm) or None"""
    out = {}
    for e in entities:
        name = e.get("model", "").lower().replace("\\", "/")
        if e.get("classname") != "func_static" or "." not in name or e.get("name") in done or e.get("bind"):
            continue
        surfaces = models(name)
        if not surfaces:
            continue
        origin, axis = _vec(e.get("origin")), _axis(e)
        v = np.concatenate([s.verts for s in surfaces])
        if np.ptp(v[:, :3], axis=0).max() < LARGE:
            continue
        total, lamps = bake_linear(v[:, :3] @ axis + origin, v[:, 5:8] @ axis, lights, casters)
        own = [x for x in lights if x.lamp]
        for n, c in lamps.items():
            if own[n].start is None:            # as at the start of the map
                total = total + c
        rgb = np.rint(to_colour(total) * 255).astype(np.uint32)
        colour = 0xFF000000 | rgb[:, 0] << 16 | rgb[:, 1] << 8 | rgb[:, 2]
        data = struct.pack(f"<{len(surfaces) + 1}I", len(surfaces), *(len(s.verts) for s in surfaces))
        data += colour.astype("<u4").tobytes()
        out[path_hash("_lit %s %d %d %d" % (name, *(int(x) for x in origin)))] = data + bytes(-len(data) % 32)
    return list(out.items())


def write_dcw(proc, map_raw: bytes, mats: dict, index: dict[str, int], lib: LightImages,
              merged=(), models=None) -> tuple[bytes, dict]:
    """merged: decoration drawn with its area, see statics.py: "_area<n>.<k>",
    k = 0, 1, ... without a gap; models: see large_models()"""
    entities = parse_entities(map_raw)
    lights = map_lights(entities, lib)
    boxes = fog_boxes(entities, lib)
    lamps = Lamps(lights)
    by_name = {e["name"]: e for e in entities if "name" in e}

    corners = []
    for m in proc.areas():
        for s in m.surfaces:
            mat = mats.get(s.material.lower())
            if mat is None or not {"translucent", "noshadows", "decal_macro"} & mat.flags:
                corners.append(s.verts[s.indexes.reshape(-1, 3)][:, :, :3])
    casters = None
    if corners:
        t = np.concatenate(corners).astype(np.float32)
        casters = t[:, 0], t[:, 1] - t[:, 0], t[:, 2] - t[:, 0], t.min(1), t.max(1)

    blobs = []
    total = defaultdict(int)
    extra = defaultdict(list)
    for s in merged:
        for area, parts in s.split(proc).items():
            extra[area].append((tuple(np.floor((s.bounds[:3] + s.bounds[3:]) / 1024)), parts))
    for area, found in sorted(extra.items()):
        # neighbours in one blob, up to a size that loads without a stop
        found.sort(key=lambda f: f[0])
        groups, size = [defaultdict(list)], 0
        for _, parts in found:
            n = sum(len(v) * 16 + len(t) * 2 for _, v, t in parts)
            if size and size + n > PART:
                groups.append(defaultdict(list))
                size = 0
            size += n
            for mat, v, t in parts:
                if mat in index:
                    groups[-1][mat].append((v, t))
        k = 0
        for g in groups:
            surfaces = []
            for mat, parts in sorted(g.items()):
                ofs = np.cumsum([0] + [len(v) for v, _ in parts])
                v, tris = split_edges(np.concatenate([v for v, _ in parts]),
                                      np.concatenate([t + o for (_, t), o in zip(parts, ofs)]))
                surfaces.append((index[mat], v, tris, bake_linear(v[:, :3], v[:, 5:8], lights, casters, mats[mat].spectrum)))
            if surfaces:
                data, st = blob(surfaces, lamps, True)
                blobs.append((path_hash(f"_area{area}.{k}"), data))
                k += 1
                total["merged_tris"] += st["tris"]
                total["coarse_tris"] += st["coarse_tris"]
                total["merged_bytes"] += len(data)
    gone = {s.name for s in merged if s.inline}
    total["merged"] = len(merged)
    for m in proc.models:
        if m.name in gone:
            continue
        ent = by_name.get(m.name, {})
        area = m.name.startswith("_area")
        origin, axis = (np.zeros(3, np.float32), np.eye(3, dtype=np.float32)) if area else (_vec(ent.get("origin")), _axis(ent))
        surfaces, parts = [], []
        solid: dict[int, list] = {}
        for s in m.surfaces:
            n = index.get(s.material.lower())
            if n is None or not len(s.indexes):
                total["surfaces_without_texture"] += 1
                continue
            # what is opaque needs no order: all of one material together
            if {"translucent", "decal_macro"} & mats[s.material.lower()].flags:
                parts.append((n, [s]))
            elif n in solid:
                solid[n].append(s)
            else:
                parts.append((n, solid.setdefault(n, [s])))
        for n, same in parts:
            ofs = np.cumsum([0] + [len(s.verts) for s in same])
            v = np.concatenate([s.verts for s in same])
            tris = np.concatenate([s.indexes.reshape(-1, 3) + o for s, o in zip(same, ofs)])
            mat = mats[same[0].material.lower()]
            if mat.deform:           # the engine needs the quads
                v, tris = fit_deformed(v, tris, mat.deform)
            else:
                if area and boxes:
                    v, tris = cut_at_fog(v, tris, boxes)
                # what has lamps of its own is a small sky with a fine gradient
                v, tris = split_edges(v, tris, MAX_EDGE if mat.spectrum == "0" else 32.0)
            rgb = bake_linear(v[:, :3] @ axis + origin, v[:, 5:8] @ axis, lights, casters, mat.spectrum)
            surfaces.append((n, v, tris, rgb))
        if surfaces:
            data, st = blob(surfaces, lamps)
            blobs.append((path_hash(m.name), data))
            for k, x in st.items():
                total[k] += x
            total["largest"] = max(total["largest"], len(data))
    sky = sky_of(proc, mats, index)
    room = next((e for e in entities if e.get("classname", "").lower() == "info_portalsky"), None)
    if sky is not None or room:
        # for the portal_sky surfaces: a cube map or -1, and the place of the
        # viewer in the room where The Dark Mod builds its sky
        blobs.append((path_hash("_sky"), struct.pack("<iI3f12x", -1 if sky is None else sky, bool(room),
                                                     *_vec(room.get("origin") if room else None))))
    if lamps.lights:
        blobs.append((path_hash("_lights"), lamps.table()))
    if models:
        lit = large_models(entities, lights, casters, models, {s.name for s in merged})
        blobs += lit
        total["large_models"] = len(lit)
    total["lights"] = len(lights)
    total["lamps"] = len(lamps.lights)
    return pack(blobs), dict(total)


# ------------------------------------------------------------ animated models

def _joint_mats(m) -> np.ndarray:
    """bind pose, as md5mesh.bind_bounds"""
    mats = np.zeros((len(m.joints), 3, 4))
    for i, (_, _, t, (x, y, z)) in enumerate(m.joints):
        w = -(abs(1.0 - (x * x + y * y + z * z)) ** 0.5)
        mats[i, :, :3] = [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
                          [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
                          [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]
        mats[i, :, 3] = t
    return mats


def smooth_normals(pos: np.ndarray, tris: np.ndarray) -> np.ndarray:
    """front faces of the engine are clockwise"""
    a, b, c = (pos[tris[:, k]] for k in range(3))
    face = np.cross(a - b, c - b)
    _, same = np.unique(np.round(pos, 3), axis=0, return_inverse=True)
    same = same.reshape(-1)
    total = np.zeros((same.max() + 1, 3))
    for k in range(3):
        np.add.at(total, same[tris[:, k]], face)
    n = total[same]
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)


def along(pos: np.ndarray, st: np.ndarray, tris: np.ndarray, normals: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """per vertex the direction in which s grows, at a right angle to the normal,
    and whether t grows against (normal x that direction)"""
    p, q = pos[tris[:, 1]] - pos[tris[:, 0]], pos[tris[:, 2]] - pos[tris[:, 0]]
    a, b = st[tris[:, 1]] - st[tris[:, 0]], st[tris[:, 2]] - st[tris[:, 0]]
    sign = np.sign(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0])[:, None]
    total = np.zeros((2, len(pos), 3))
    for to, face in zip(total, ((p * b[:, 1:] - q * a[:, 1:]) * sign, (q * a[:, :1] - p * b[:, :1]) * sign)):
        size = np.linalg.norm(np.cross(p, q), axis=1, keepdims=True)
        face = face / np.maximum(np.linalg.norm(face, axis=1, keepdims=True), 1e-12) * size
        for k in range(3):
            np.add.at(to, tris[:, k], face)
    s = total[0] - normals * (total[0] * normals).sum(1, keepdims=True)
    lost = np.linalg.norm(s, axis=1) < 1e-9
    s[lost] = np.cross(normals[lost], [0.6, 0.64, 0.48])
    s /= np.maximum(np.linalg.norm(s, axis=1, keepdims=True), 1e-12)
    return s, (np.cross(normals, s) * total[1]).sum(1) < 0


def along_code(s: np.ndarray, against: bool) -> int:
    """7 bits x + 64, 7 bits y + 64, the sign of z, against"""
    x, y = (int(c) + 64 for c in np.clip(np.rint(s[:2] * 63), -63, 63))
    return x | y << 7 | (s[2] < 0) << 14 | int(against) << 15


def skin_blob(m, index: dict[str, int], far: bool = True) -> bytes:
    """MD5 meshes for the renderer: int32 chunks, int32 chunks of the coarse version
    for far away (0: none, see skinlod.py), float how far that is off, in radii
    of the model, the same two for a still coarser one, 12 bytes 0, then per chunk
        uint16 material (0xffff: no texture), numVerts, stripBytes, numTris
        uint32 vertices, weights, strips, name of the material (offsets in the blob)
        float  weightScale, 4 bytes 0
    vertex: int16 st in 1/1024, int8 normal[3] in the space of its joint,
        uint8 number of weights, uint16 joint of the normal, uint16 along_code()
    weight: int16 offset * bias / weightScale, uint16 bias * 65535, uint16 joint, uint16 0"""
    mats = _joint_mats(m)
    heads, data = [], bytearray()
    parts = []
    for me in m.meshes:
        if not len(me.tris):
            continue
        count = me.per_vertex.astype(np.int64)
        start = np.concatenate([[0], np.cumsum(count)[:-1]])
        pos = np.add.reduceat(np.einsum("nij,nj->ni", mats[me.joint], me.scaled.astype(np.float64)), start, axis=0)
        joints = [tuple(sorted((int(me.joint[w]), round(float(me.scaled[w, 3]), 2)) for w in range(a, a + n)))
                  for a, n in zip(start, count)]
        tris = skinlod.weld(pos, me.st, joints, me.tris.astype(np.int64))
        parts.append((me, count, start, pos, tris, smooth_normals(pos, tris)))
    levels = [(0.0, [p[4] for p in parts])]
    if far:
        levels += skinlod.coarser([(p[3], p[4], p[0].shader.lower().endswith(skinlod.INSIDE)) for p in parts])
    rows = [(n, *p[:4], np.array(t, dtype=np.int64), p[5]) for n, (_, level) in enumerate(levels)
            for p, t in zip(parts, level) if len(t)]
    chunks = [0, 0, 0]
    for level, me, count, start, pos, tris, normals in rows:
        # Corners on the seam of a mirrored texture need a direction for each side.
        a, b = me.st[tris[:, 1]] - me.st[tris[:, 0]], me.st[tris[:, 2]] - me.st[tris[:, 0]]
        tris = tris + len(pos) * (a[:, 0] * b[:, 1] < a[:, 1] * b[:, 0])[:, None]
        count, start, pos, texture, normals = (np.concatenate([x, x]) for x in (count, start, pos, me.st, normals))
        sides, against = along(pos, texture, tris, normals)
        for used, t in pieces.pieces(pos, tris, MAX_VERTS, apart=1e9):
            chunks[level] += 1
            remap = {int(g): i for i, g in enumerate(used)}
            weights = np.concatenate([np.arange(start[g], start[g] + count[g]) for g in used])
            scale = max(float(np.abs(me.scaled[weights, :3]).max()) / 32767, 1e-9)
            vofs = len(data)
            st = texture[used]
            shift = np.floor((st.min(0) + st.max(0)) / 2)
            uv = np.clip(np.rint((st - shift) * 1024), -32768, 32767).astype(int)
            for i, g in enumerate(used):
                w = np.arange(start[g], start[g] + count[g])
                j = int(me.joint[w[int(me.scaled[w, 3].argmax())]])
                n = mats[j, :, :3].T @ normals[g]
                # joints whose rotation is not quite one make it longer than 1
                n = np.rint(n / max(1.0, float(np.linalg.norm(n))) * 127).astype(int)
                data += struct.pack("<2h3bBHH", *uv[i], *n, len(w), j, along_code(mats[j, :, :3].T @ sides[g], against[g]))
            data += bytes(-len(data) % 16)
            wofs = len(data)
            for w in weights:
                q = np.rint(me.scaled[w, :3] / scale).astype(int)
                data += struct.pack("<3hHHH", *q, int(np.clip(np.rint(me.scaled[w, 3] * 65535), 0, 65535)), int(me.joint[w]), 0)
            sofs = len(data)
            for s in strips([tuple(remap[int(i)] for i in tri) for tri in t]):
                data += bytes([len(s)]) + bytes(s)
            sb = len(data) - sofs
            data += bytes(-len(data) % 16)
            heads.append((index.get(me.shader.lower(), 0xFFFF), len(used), sb, len(t), vofs, wofs, sofs, me.shader, scale))
    base = 32 + 32 * len(heads)
    off = [d for d, _ in levels] + [0.0, 0.0]
    out = struct.pack("<IIfIf12x", chunks[0], chunks[1], off[1], chunks[2], off[2])
    names: dict[str, int] = {}
    for h in heads:
        if h[7] not in names:
            names[h[7]] = len(data)
            data += h[7].lower().encode("latin-1") + b"\0"
    for mat, nv, sb, nt, v, w, s, name, scale in heads:
        out += struct.pack("<4H4If4x", mat, nv, sb, nt, base + v, base + w, base + s, base + names[name], scale)
    out += bytes(data)
    return out + bytes(-len(out) % 32)


def pack(blobs: list[tuple[int, bytes]]) -> bytes:
    """the DCW1 container"""
    every = sorted(blobs)
    blobs = [b for i, b in enumerate(every) if not i or b[0] != every[i - 1][0]]
    if len(blobs) != len(every):
        print(f"warning: {len(every) - len(blobs)} models are left out, their hash is that of another one")
    head = b"DCW1" + struct.pack("<I", len(blobs))
    pos = (len(head) + 12 * len(blobs) + 2047) & ~2047
    table, body = b"", bytearray()
    for h, data in blobs:
        table += struct.pack("<III", h, pos + len(body), len(data))
        body += data + bytes(-len(data) % 2048)
    out = head + table
    return out + bytes(pos - len(out)) + bytes(body)
