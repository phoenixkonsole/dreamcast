"""Weapons: reads what a tool does from the XML of an item. TOOLS.BIN. (c) 2026 Pascal Papara. GPL v3.

TOL1, u32 n, n * (char name[20], f32 shots a second, damage, metres a second, spread in radians, seconds to load, f32 pull down, u32 clip, shots at once, automatic, i32 model)
"""
from __future__ import annotations

import math
import struct
import xml.etree.ElementTree as ET

TOOL = struct.Struct("<20s6f3Ii")
MOST = 6


class FormatError(Exception):
    pass


def _tree(raw):
    try:
        return ET.fromstring(raw)
    except (ET.ParseError, ValueError, LookupError):
        raise FormatError("not readable XML") from None


def _params(node):
    return {} if node is None else {p.get("name", "").lower(): p.get("value", "") for p in node.iter("param")}


def _number(p, key, other):
    try:
        v = float(p[key].split(",")[-1])
        return v if math.isfinite(v) else other
    except (KeyError, ValueError):
        return other


def ammo(raw) -> dict:
    p = _params(_tree(raw))
    # the first "speed" belongs to the noise it makes; the one of the flight is among the physics
    q = _params(_tree(raw).find("physics"))
    return {"speed": _number(q, "speed", 100.), "gravity": -_number(q, "gravity", -9.8), "damage": _number(p, "damage", 0.)}


def weapon(raw, find_ammo=lambda name: None) -> dict | None:
    """None: a thing that does not shoot"""
    root = _tree(raw)
    modes = list(root.iter("firemode"))
    default = next((m for m in modes if m.get("type", "") == "default" or m.get("name", "") == "default"), None)
    for m in modes:
        kind = (m.get("type") or "").lower()
        if m is default or not kind.startswith(("single", "automatic", "rapid", "burst", "shotgun", "charge")):
            continue
        if m.find("fire") is None and (default is None or default.find("fire") is None):
            continue                               # what a mode does not say itself stands in the one called default
        fire = _params(default.find("fire") if default is not None else None) | _params(m.find("fire"))
        spread = _params(default.find("spread") if default is not None else None) | _params(m.find("spread"))
        shot = _params(default.find("shotgun") if default is not None else None) | _params(m.find("shotgun"))
        a = find_ammo(fire.get("ammo_type", "")) or {"speed": 100., "gravity": 0., "damage": 0.}
        rate = _number(fire, "rate", 300.)
        clip = int(_number(fire, "clip_size", 30))
        third = next((g for g in root.iter("thirdperson") if g.get("name")), None)
        return {"name": root.get("name", "?"), "rate": min(max(rate, 6), 3000) / 60, "damage": _number(shot, "pelletdamage", 0) or _number(fire, "damage", 0) or a["damage"] or 20,
                "speed": min(max(a["speed"], 5), 2000), "spread": math.radians(min(max(_number(spread, "min", .2), 0), 20)),
                "reload": min(max(_number(fire, "reload_time", 2), .1), 10), "gravity": min(max(a["gravity"], 0), 30),
                "clip": min(max(clip, 1), 999) if clip > 0 else 200, "shots": int(min(max(_number(shot, "pellets", 1), 1), 12)),
                "auto": int(kind in ("automatic", "rapid")), "model": third.get("name") if third is not None else ""}
    return None


def pack(tools, models) -> bytes:
    """models: name of the file -> number of the model"""
    return struct.pack("<4sI", b"TOL1", len(tools)) + b"".join(
        TOOL.pack(t["name"].encode("ascii", "replace")[:19], t["rate"], t["damage"], t["speed"], t["spread"], t["reload"], t["gravity"],
                  t["clip"], t["shots"], t["auto"], models.get(t["model"], -1)) for t in tools)
