"""From the passes of a mesh to triangles with one look."""
import re
from dataclasses import dataclass

import numpy as np

from . import w3d
from .out import ADD, BLEND, CLAMP, ENVIRONMENT, FILTER, NONE, OPAQUE, TEST, TWO_SIDED


@dataclass
class Part:
    material: int
    light: int              # texture of the light map or NONE
    triangles: np.ndarray   # corners x 3, numbers into the arrays below
    vertex: np.ndarray      # number of the vertex of the mesh
    uv: np.ndarray
    luv: np.ndarray
    colour: np.ndarray      # RGBA 0..255
    layer: int


def _each(values, count):
    if values is None or len(values) == 0:
        return np.zeros(count, int)
    return np.broadcast_to(values, count).astype(int) if len(values) == 1 else values[:count].astype(int)


def _number(args, name):
    m = re.search(name + r"\s*=\s*(-?[\d.]+)", args, re.I)
    return float(m.group(1)) if m else 0.0


def kind_of(shader):
    _, mask, _, dst, _, pri, _, src, textured, detail, _, _, test, *_ = shader
    if test and dst == 0:
        return TEST
    if dst == 0:
        return OPAQUE
    if (dst, src) == (2, 0):
        return FILTER
    if dst in (1, 3):
        return ADD
    if dst == 5:
        return BLEND
    return OPAQUE


def _used(source, p, count):
    return [source.shaders[i] for i in np.unique(_each(p.shaders, count))]


def parts(mesh, look, normals=None, light=None, textures=None):
    """normals: in the world; light(normals) gives RGB 0..1 for meshes without prepared light"""
    source = mesh.best()
    if source is None:
        return []
    n = len(mesh.triangles)
    out = []
    prelit = source is not mesh.look
    # a first pass without a picture under an opaque one with a picture is never seen
    passes = source.passes
    while len(passes) > 1 and all(kind_of(s) == OPAQUE and not s[8] for s in _used(source, passes[0], n)) and \
            all(kind_of(s) == OPAQUE and s[8] for s in _used(source, passes[1], n)):
        passes = passes[1:]
    for layer, p in enumerate(passes):
        shaders = _each(p.shaders, n)
        stage = [(_each(t, n) if t is not None else np.full(n, 0xFFFFFFFF, np.int64), uv, faces) for t, uv, faces in p.stages[:2]]
        while len(stage) < 2:
            stage.append((np.full(n, 0xFFFFFFFF, np.int64), None, None))
        corner_material = _each(p.materials, len(mesh.vertices))
        key = np.stack([shaders, stage[0][0], stage[1][0], corner_material[mesh.triangles[:, 0]]], 1)
        for shader, t0, t1, m in np.unique(key, axis=0):
            chosen = (key == (shader, t0, t1, m)).all(1)
            s = source.shaders[shader]
            _, attributes, ambient, diffuse, specular, emissive, shine, opacity, _, args = source.materials[m]
            mapper = attributes & 0xFF0000
            environment = mapper in (0x10000, 0x20000, 0xC0000, 0xD0000, 0xE0000, 0xF0000)
            kind = kind_of(s)
            if (layer and environment) or s[5] == 3 or (layer and kind == OPAQUE):
                continue            # reflections: not in this program
            scroll = (0, 0)
            if mapper in (0x40000, 0x90000, 0xA0000, 0xB0000):
                scroll = (_number(args[0], "UPerSec"), _number(args[0], "VPerSec"))
            name = source.textures[t0][0] if t0 != 0xFFFFFFFF and s[8] else ""
            if textures:
                name = textures.get(name, name)
            second = source.textures[t1][0] if t1 != 0xFFFFFFFF else ""
            lit = second if "+" in second else ""
            picture, lights = stage[0], stage[1]
            if "+" in name and second:          # the light lies below, the picture is multiplied
                name, lit, picture, lights = second, name, stage[1], stage[0]
            shade = 1.0
            if lit and (layer or kind not in (OPAQUE, TEST)):
                lit, shade = "", 1.0 if layer else .6       # the light of the first layer is enough
            flags = (TWO_SIDED if mesh.flags & w3d.TWO_SIDED else 0) | (ENVIRONMENT if environment else 0)
            shown = t1 if picture is stage[1] else t0
            if shown != 0xFFFFFFFF and source.textures[shown][1] & 0x18:
                flags |= CLAMP
            texture = look.texture(name, light="+" in name)
            material = look.material(texture, kind, flags, scroll)
            light_texture = look.texture(lit, light=True) if lit else NONE
            corners = mesh.triangles[chosen].reshape(-1).astype(int)
            uv = _uv(picture, chosen, corners)
            luv = _uv(lights, chosen, corners) if lit else np.zeros((len(corners), 2))
            colour = np.full((len(corners), 4), 255.0)
            base = np.array(diffuse, float)
            if p.dcg is not None:
                colour = p.dcg[corners].astype(float)
                base = colour[:, :3]
            colour[:, 3] *= opacity
            if s[5] == 0:                       # the texture as it is
                rgb = np.full((len(corners), 3), 255.0)
            elif lit or prelit:
                rgb = np.maximum(np.array(emissive, float), 0) * (colour[:, :3] / 255 if p.dcg is not None else 1)
                if p.dig is not None:
                    rgb = p.dig[corners][:, :3].astype(float)
                rgb = np.broadcast_to(rgb, (len(corners), 3))
            elif light is not None and normals is not None:
                rgb = np.array(emissive, float) + light(normals[corners]) * base
            else:
                rgb = np.array(emissive, float) + base
            colour[:, :3] = np.minimum(rgb, 255) * shade
            # corners that are the same in every respect become one
            row = np.concatenate([corners[:, None], np.rint(uv * 1024), np.rint(luv * 8192), np.rint(colour)], 1)
            _, first, inverse = np.unique(row, axis=0, return_index=True, return_inverse=True)
            out.append(Part(material, light_texture, inverse.reshape(-1, 3), corners[first], uv[first], luv[first], colour[first], layer))
    return out


def _uv(stage, chosen, corners):
    _, uv, faces = stage
    if uv is None:
        return np.zeros((len(corners), 2))
    index = faces[chosen].reshape(-1).astype(int) if faces is not None else corners
    out = np.nan_to_num(uv[np.minimum(index, len(uv) - 1)].astype(float))
    out[:, 1] = 1 - out[:, 1]
    return out
