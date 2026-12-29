"""The order of the files on the disc.

The head of the drive needs a tenth of a second for a jump, and a level needs
hundreds of files. The game sorts what it is going to read by the place on the
disc; here the files that are read together come together: first what every
start needs, then what several levels share, then level by level."""
from __future__ import annotations

import json
import os
import re

NAMES = re.compile(rb"[A-Za-z][A-Za-z0-9_ !'&()+,\\/.\-]{3,120}?\.(?:tex|mdl|wav|ecl|mp3|ogg|ani|smc|txt|fnt)", re.I)


def classes() -> dict[str, list[str]]:
    """the files each class of the game may load, from classes.json"""
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "classes.json")) as f:
        return json.load(f)


def start_order() -> dict[str, int]:
    """what the game itself asks for before and with every level, in this order"""
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "start.txt")) as f:
        return {line.strip(): i for i, line in enumerate(f) if line.strip()}


def mentioned(data: bytes, known: set[str]) -> list[str]:
    """the files a level names"""
    found = {}
    for m in NAMES.finditer(data):
        name = m.group(0).decode("latin-1").replace("\\", "/").lower()
        # the pattern may start with letters that belong to a number before the name
        for i in range(8):
            if name[i:] in known:
                found[name[i:]] = True
                break
    return list(found)


def order(names: list[str], read) -> list[str]:
    by_lower = {n.lower(): n for n in names}
    known = set(by_lower)
    components = classes()

    def expand(files):
        todo, out = list(files), {}
        while todo:
            n = todo.pop()
            if n in known and n not in out:
                out[n] = True
                todo += components.get(n, ())
        return out

    first = start_order()
    start = expand(["classes/player.ecl"])
    levels = [n for n in names if n.lower().endswith(".wld")]
    used: dict[str, int] = {}
    for i, level in enumerate(levels):
        for n in expand(mentioned(read(level), known)):
            used[n] = used.get(n, 0) | 1 << i
    music = (".mp3", ".ogg")

    def key(n: str):
        low = n.lower()
        if low.endswith(music):
            return (3, 0, 0, low)
        if low.startswith("demos/"):
            return (4, 0, 0, low)
        if low.endswith(".wld"):
            return (2, 1 << levels.index(n), 0, low)
        if low in first:
            return (0, 1, first[low], low)
        if low.endswith(".ecl"):
            return (0, 2, 0, low)
        if low in start:
            return (0, 3, 0, low)
        if low not in used:
            return (0, 0, 0, low)
        mask = used[low]
        if mask & mask - 1:
            return (1, -bin(mask).count("1"), mask, low)
        return (2, mask, 1, low)
    return sorted(names, key=key)
