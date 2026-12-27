"""Reads car.shd and track.shd. From version 0.5.1 on, Racer took the pictures of a surface from there, by the name of its material.

(c) 2026 Pascal Papara. MIT licence, see ../../LICENSE.
"""
from __future__ import annotations

from dataclasses import dataclass

from . import ini, texture


@dataclass
class Surface:
    picture: str = ""                   # "" = only a colour
    look: int | None = None             # SOLID, HOLES or CLEAR
    shiny: bool = False
    twosided: bool = False
    hidden: bool = False


def _threshold(text: str) -> float:
    """"greater 128": how much of the picture has to be there"""
    words = text.lower().split()
    if not words or words[0] not in ("greater", "gequal", "greaterequal", "notequal"):
        return -1
    try:
        v = float(words[1])
    except (IndexError, ValueError):
        return 128
    return v * 255 if v <= 1 and "." in words[1] else v


def _surface(group: ini.Ini) -> Surface:
    out = Surface(twosided=group.text("cull").lower() == "none")
    layers = [v for k, v in group.items() if isinstance(v, ini.Ini) and k.lower().startswith("layer")]
    chosen, rank = None, -1
    for n, layer in enumerate(layers):
        name = layer.text("map").strip('"')
        turned = any(layer.text(f"texgen_{k}") for k in "str")
        if turned or name.startswith("$"):
            out.shiny = out.shiny or "sun" not in name.lower()
        if not name or name.startswith("$"):
            continue
        # what lies flat on the model says more than a reflection; of several, the lowest is the paint
        value = 0 if turned else 2 if not n or _covers(layer) else 1
        if value > rank:
            chosen, rank = layer, value
    if chosen is None or rank == 0:
        # nothing but reflections: metal or glass
        first = layers[0].text("blendfunc").lower() if layers else ""
        if first.startswith(("blend", "src_alpha")):
            out.look = texture.CLEAR
        return out
    out.picture = chosen.text("map").strip('"')
    first = layers[0]
    cut = max(_threshold(first.text("alphafunc")), _threshold(chosen.text("alphafunc")))
    mix = first.text("blendfunc").lower()
    if cut >= 20:
        out.look = texture.HOLES
    elif mix.startswith(("blend", "src_alpha")) or cut >= 0:
        out.look = texture.CLEAR
    else:
        out.look = texture.SOLID
    return out


def _covers(layer) -> bool:
    return layer.text("blendfunc").lower().split() == ["one", "src_alpha"]


def read(data: bytes | None) -> dict[str, Surface]:
    """by the name of the material in small letters"""
    out = {}
    for name, group in ini.parse(data or b"").items():
        if name.lower().startswith("shader_") and isinstance(group, ini.Ini):
            out[name[7:].lower()] = _surface(group)
    return out
