"""Decoration that never changes becomes part of the map.

A mission of The Dark Mod has 1500 func_static: chairs, beams, plates. Each
is an entity with its own model in memory. Those nothing refers to, that do
not move, change or react are drawn with the geometry of the area instead
(baked light, video memory) and only their collision stays: a list
<map>_seg<n>.dcl per segment, read by the engine in Segments_dc.cpp.
"""
from __future__ import annotations

import os
import re
import struct
from collections import Counter
from dataclasses import dataclass, field

import numpy as np

from . import engine_maps
from .proc import Surface
from .world import _axis, _vec

# any other key: it may do something
KEYS = {"classname", "name", "model", "origin", "rotation", "angle", "skin", "solid", "noclipmodel",
        "noshadows", "noshadow", "notshadows"}


@dataclass
class Static:
    index: int                      # of the entity in the map file
    name: str
    model: str
    inline: bool                    # a brush model of the map
    solid: bool
    origin: np.ndarray
    axis: np.ndarray
    surfaces: list = field(default_factory=list)      # Surface in world space
    areas: frozenset = frozenset()
    home: int = -1                  # the area with most of it
    bounds: np.ndarray | None = None

    def split(self, proc):
        """area -> [(material, verts, triangles)]; triangles in solid space go home"""
        out: dict[int, list] = {}
        for s in self.surfaces:
            tris = s.indexes.reshape(-1, 3)
            area = proc.point_in_area(s.verts[tris, :3].mean(1))
            area = np.where(area < 0, self.home, area)
            for a in np.unique(area):
                t = tris[area == a]
                used, idx = np.unique(t, return_inverse=True)
                out.setdefault(int(a), []).append((s.material, s.verts[used], idx.reshape(-1, 3)))
        return out


def read_dsm(data: bytes) -> list[Surface]:
    """a finished static model, see Model_static_dc.cpp"""
    if data[:4] != b"DSM1":
        raise ValueError("not a .dsm file")
    pos = 28
    num, = struct.unpack_from("<i", data, pos)
    pos += 4
    out = []
    for _ in range(num):
        _, length = struct.unpack_from("<2i", data, pos)
        pos += 8
        name = data[pos:pos + length].decode("latin-1")
        pos += length + 24
        nv, ni = struct.unpack_from("<2i", data, pos)
        pos += 8
        raw = np.frombuffer(data, np.float32, nv * 9, pos).reshape(nv, 9)
        pos += nv * 36
        idx = np.frombuffer(data, np.uint16, ni, pos).astype(np.int32)
        pos += ni * 2
        out.append(Surface(name, raw[:, :8].copy(), idx))
    return out


def read_skins(vfs) -> dict[str, dict[str, str]]:
    out: dict[str, dict[str, str]] = {}
    for e in vfs.files("skins/", ".skin"):
        text = re.sub(r"//[^\n]*|/\*.*?\*/", " ", vfs.read(e.name).decode("latin-1"), flags=re.S).lower()
        for name, body in re.findall(r'(?:\bskin\s+)?("[^"]*"|[^\s{}"]+)\s*\{([^}]*)\}', text):
            words = [w.strip('"') for w in re.findall(r'"[^"]*"|\S+', body)]
            out.setdefault(name.strip('"'), {a: b for a, b in zip(words[::2], words[1::2]) if a != "model"})
    return out


def find(vfs, map_name: str, map_raw: bytes, proc, overlay: str, mats: dict) -> list[Static]:
    """map_name without extension; the finished models have to be in the overlay"""
    _, ents, _ = engine_maps.parse_entities(map_raw)
    kv = [{k.decode("latin-1").lower(): v.decode("latin-1") for k, v in e} for e in ents]
    script = map_name + ".script"
    text = vfs.read(script).decode("latin-1").lower() if vfs.exists(script) else ""
    words = {*re.findall(r"[\w.\-]+", text), *re.findall(r"\w+", text)}      # $name.hide()
    # every value anywhere, whole and in words
    said = Counter()
    for d in kv:
        for k, v in d.items():
            if k != "name" and not (k == "model" and v == d.get("name")):
                said.update({v.lower(), *re.split(r"[\s,;]+", v.lower())})
    skins = read_skins(vfs)
    inline = {m.name.lower(): m for m in proc.models}
    files: dict[str, list | None] = {}

    def fits(material: str) -> bool:
        m = mats.get(material)
        return m is None or not (m.gui or "deform" in m.unsupported)

    out = []
    for i, d in enumerate(kv):
        name, model = d.get("name", ""), d.get("model", "")
        if d.get("classname") != "func_static" or not name or not model or set(d) - KEYS:
            continue
        if said[name.lower()] or name.lower() in words:
            continue
        own = model.lower() == name.lower()
        if own:
            surfaces = inline[model.lower()].surfaces if model.lower() in inline else None
        else:
            key = model.lower().replace("\\", "/")
            if key not in files:
                path = os.path.join(overlay, key + ".dsm")
                files[key] = None
                if os.path.exists(path):
                    with open(path, "rb") as f:
                        files[key] = read_dsm(f.read())
            surfaces = files[key]
        if surfaces is None:
            continue
        skin = {}
        if d.get("skin"):
            skin = skins.get(d["skin"].lower())
            if skin is None:
                continue
        put = [Surface(skin.get(s.material.lower(), skin.get("*", s.material.lower())), s.verts, s.indexes)
               for s in surfaces]
        if not all(fits(s.material) for s in put):
            continue
        st = Static(i, name, model, own, d.get("solid", "1") != "0", _vec(d.get("origin")), _axis(d))
        for s in put:
            if not len(s.indexes):
                continue
            v = s.verts.copy()
            v[:, :3] = v[:, :3] @ st.axis + st.origin
            v[:, 5:8] = v[:, 5:8] @ st.axis
            st.surfaces.append(Surface(s.material, v, s.indexes))
        if d.get("noclipmodel", "0") != "0":
            st.solid = False
        if st.surfaces:
            p = np.concatenate([s.verts[:, :3] for s in st.surfaces])
            st.bounds = np.concatenate([p.min(0), p.max(0)])
            c = np.concatenate([s.verts[s.indexes.reshape(-1, 3), :3].mean(1) for s in st.surfaces])
            found = Counter(int(a) for a in proc.point_in_area(c) if a >= 0)
            if found:
                st.areas, st.home = frozenset(found), min(found, key=lambda a: (-found[a], a))
        if not st.areas:
            continue                # nowhere to draw it
        out.append(st)
    return out


def write_dcl(statics: list[Static]) -> bytes:
    """"DCL1", number of models, number of places; models: length, name;
    places: model, origin, axis"""
    models = sorted({s.model for s in statics})
    number = {m: i for i, m in enumerate(models)}
    out = b"DCL1" + struct.pack("<2i", len(models), len(statics))
    for m in models:
        out += struct.pack("<i", len(m)) + m.encode("latin-1")
    for s in statics:
        out += struct.pack("<i12f", number[s.model], *s.origin, *s.axis.reshape(-1))
    return out
