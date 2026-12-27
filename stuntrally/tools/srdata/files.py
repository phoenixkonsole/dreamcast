"""The data of Stunt Rally 2.7: where things are, materials, colours, models.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import colorsys
import os
import re
from functools import lru_cache

import numpy as np
from PIL import Image

from rk import mesh, ogre, raster

Image.MAX_IMAGE_PIXELS = None


def colour(text, hsv=False):
    """five numbers: hue, saturation, value, alpha, what to take away; less: red, green, blue"""
    v = [float(x) for x in text.split()] + [0] * 5
    if len(text.split()) < 5 and not hsv:
        return np.array(v[:3])
    return np.array(colorsys.hsv_to_rgb(v[0] % 1, v[1], 1)) * v[2] - v[4]


def nums(text, n=3):
    v = [float(x) for x in (text or "").split()]
    return (v + [0.0] * n)[:n]


class Data:
    def __init__(self, root, tracks):
        self.root, self.tracks, self.where, self.mats = root, tracks, {}, {}
        for d in ("terrain", "road", "skies", "trees", "trees2", "trees-old", "rocks", "objects", "objects2", "objects0", "objectsC", "grass", "materials2"):
            for base, _, names in os.walk(os.path.join(root, "data", d)):
                for n in names:
                    self.where.setdefault(n.lower(), os.path.join(base, n))
        folder = os.path.join(root, "data/materials")
        for base, _, names in os.walk(folder):
            for n in sorted(names):
                if n.endswith(".mat"):
                    self._materials(open(os.path.join(base, n), encoding="latin-1").read())

    def _materials(self, text):
        text = re.sub(r"//.*", "", text)
        for m in re.finditer(r"^\s*material\s+(\S+)\s*\{", text, re.M):
            d, end, deep = {}, m.end(), 1
            while deep and end < len(text):
                deep += {"{": 1, "}": -1}.get(text[end], 0)
                end += 1
            for line in re.split(r"[\n{}]", text[m.end():end - 1]):
                w = line.split(None, 1)
                if w:
                    d.setdefault(w[0], w[1].strip() if len(w) > 1 else "")
            self.mats[m[1]] = d

    def material(self, name):
        out, at, seen = {}, name, set()
        while at in self.mats and at not in seen:
            seen.add(at)
            out = {**self.mats[at], **out}
            at = self.mats[at].get("parent")
        return out

    @lru_cache(maxsize=80)
    def image(self, name):
        path = self.where.get(name.lower())
        if not path:
            raise FileNotFoundError(name)
        im = Image.open(path)
        im.draft("RGB", (1024, 1024))
        im = im.convert("RGBA" if im.mode in ("RGBA", "LA", "P") else "RGB")
        if max(im.size) > 1024:
            im.thumbnail((1024, 1024), Image.BOX)
        return np.asarray(im.convert("RGBA"))

    def look(self, material):
        """picture name or None, whether it has holes, ambient and diffuse factor"""
        m = self.material(material)
        pic = m.get("diffuseMap")
        if pic and pic.lower() not in self.where:
            pic = None
        holes = m.get("transparent") == "true" or "alpha_rejection" in m and "default" not in m["alpha_rejection"]
        return pic, holes, np.array(nums(m.get("ambient", "1 1 1"))), np.array(nums(m.get("diffuse", "1 1 1")))

    @lru_cache(maxsize=60)
    def model(self, name):
        path = self.where.get(name.lower())
        return ogre.read(open(path, "rb").read()) if path else None

    @lru_cache(maxsize=60)
    def low(self, name, want):
        """[(material, pos, uv, tris, normals)] with about so many triangles in all"""
        parts, out = self.model(name), []
        if not parts:
            return None
        total = sum(len(p.tris) for p in parts)
        for p in parts:
            pos, uv, tris = mesh.fewer(p.pos, p.uv, p.tris, max(8, round(want * len(p.tris) / total)))
            out.append((p.material, pos, uv, tris, mesh.normals(pos, tris)))
        return out

    @lru_cache(maxsize=60)
    def flat(self, name):
        """a tree as a picture: rgba, width, low, high"""
        parts = []
        for p in self.model(name):
            pic, *_ = self.look(p.material)
            rgba = self.image(pic) if pic else np.full((4, 4, 4), 200, np.uint8)
            if max(rgba.shape) > 512:
                rgba = np.asarray(Image.fromarray(rgba).resize((512, 512), Image.BOX))
            parts.append((p.pos[p.tris], p.uv[p.tris], rgba))
        return raster.side_view(parts)
