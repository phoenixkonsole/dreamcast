"""Models, tools, scripts and logic for the disc: our own, and what the player picks from files of their own. (c) 2026 Pascal Papara. GPL v3."""
from __future__ import annotations

import fnmatch
import os
import struct
import xml.etree.ElementTree as ET

from . import cgf, flow, scripts, tools_

OWN = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "content")
PROPS, SCRIPT_BYTES, TRIANGLES = 12, 1 << 20, 260

ORANGE, SAND, STEEL, DARK, RED, TEAL = (.85, .54, .17), (.82, .76, .6), (.6, .64, .66), (.24, .27, .3), (.76, .29, .18), (.2, .5, .52)


def _own(name):
    with open(os.path.join(OWN, name), "rb") as f:
        return f.read()


def own_models():
    s = cgf.solid
    props = {
        "own/hut": s([((0, .15, 0), (2.4, .15, 1.9), 1, DARK), ((0, 1.4, 0), (2.1, 1.1, 1.6), 1, SAND), ((0, 2.75, 0), (2.6, .28, 2.1), .55, TEAL),
                      ((0, 1.1, 1.62), (.5, .85, .05), 1, DARK), ((1.3, 1.5, 1.62), (.4, .35, .05), 1, STEEL), ((-1.3, 1.5, 1.62), (.4, .35, .05), 1, STEEL)]),
        "own/tank": s([((0, .9, 0), (1.5, .75, .8), .8, STEEL), ((-1, .12, 0), (.16, .22, .8), 1, DARK), ((1, .12, 0), (.16, .22, .8), 1, DARK), ((0, 1.75, 0), (.25, .14, .25), 1, RED)]),
        "own/crates": s([((0, .4, 0), (.55, .4, .45), 1, SAND), ((1.05, .3, .15), (.4, .3, .4), 1, ORANGE), ((.1, 1.1, 0), (.4, .3, .35), 1, TEAL)]),
        "own/dish": s([((0, .2, 0), (.8, .2, .8), .9, STEEL), ((0, 1.2, 0), (.14, .9, .14), .7, DARK), ((0, 2.3, .15), (1.0, .5, .1), 1.3, SAND), ((0, 2.3, .5), (.05, .05, .35), 1, RED)]),
        "own/boat": s([((0, .35, 0), (.75, .35, 2.1), 1.25, RED), ((0, .75, -.3), (.6, .06, 1.5), 1, SAND), ((0, .95, 1.75), (.2, .3, .2), .9, DARK)]),
    }
    tools = {
        "own/riveter": s([((0, 0, .75), (.055, .06, .2), .9, TEAL), ((-.028, .02, 1.07), (.024, .024, .16), 1, STEEL), ((.028, .02, 1.07), (.024, .024, .16), 1, STEEL),
                          ((0, -.12, .7), (.03, .09, .05), 1.1, DARK), ((0, -.05, .95), (.05, .035, .09), 1, SAND)]),
        "own/thrower": s([((0, 0, .8), (.04, .05, .32), .8, RED), ((0, .02, 1.25), (.014, .014, .22), 1, STEEL), ((0, -.09, .95), (.075, .075, .075), .9, SAND),
                          ((0, -.12, .66), (.03, .09, .05), 1.1, DARK), ((0, .09, .8), (.016, .02, .12), 1, DARK)]),
    }
    return props, tools


def choose(files, end, wanted, say=print):
    """names that fit one of the patterns; without * the pattern may stand anywhere in the name"""
    out = []
    for w in wanted:
        w, before = w.lower().replace("\\", "/"), len(out)
        out += [n for n in files.names(end) if n not in out and (fnmatch.fnmatch(n, w) if "*" in w else w in n)]
        if len(out) == before:
            say(f"{w}: no {end if isinstance(end, str) else end[0]} with such a name")
    return out


def make(files=None, models=(), tools=(), script=(), graph=None, say=print):
    """-> {file on the disc: bytes}"""
    props, hands = own_models()
    packed, place = [], {}

    def add(name, m, ground=True):
        place[name] = len(packed)
        packed.append(cgf.pack(name.rsplit("/", 1)[-1].rsplit(".", 1)[0], m, ground))
    picked = []
    for n in choose(files, (".cgf", ".cga"), models, say) if files else []:
        if len(picked) == PROPS:
            say(f"more than {PROPS} models fit, the rest is left out")
            break
        m = load_model(files, n, say)
        if m is not None:
            picked.append((n, m))
    for n, m in picked or props.items():
        add(n, m)
    nprop = len(packed)
    for n, m in hands.items():
        add(n, m, False)
    root = ET.fromstring(_own("tools.xml"))
    ammo = {a.get("name"): tools_.ammo(ET.tostring(a)) for a in root.iter("ammo")}
    kit = [tools_.weapon(ET.tostring(i), ammo.get) for i in root.iter("item")]
    for n in choose(files, ".xml", tools, say) if files else []:
        if len(kit) == tools_.MOST:
            say(f"more than {tools_.MOST} tools fit, the rest is left out")
            break
        try:
            t = tools_.weapon(files.read(n) or b"", finder(files))
        except tools_.FormatError as e:
            say(f"{n}: left out, {e}")
            continue
        if t is None:
            say(f"{n}: does not shoot, left out")
            continue
        path = t["model"].lower().replace("\\", "/")
        m = load_model(files, path, say) if path and files.read(path) else None
        if m is not None:                          # in the hand: 60 cm ahead, the long side forward
            size = float((m.p.max(0) - m.p.min(0)).max())
            p = m.p - (m.p.max(0) + m.p.min(0)) / 2
            if (m.p.max(0) - m.p.min(0)).argmax() == 0:
                p, m.n = p[:, [2, 1, 0]] * (-1, 1, 1), m.n[:, [2, 1, 0]] * (-1, 1, 1)
            m.p = p * min(.75 / max(size, .01), 1)
            add(path, m, False)
        t["model"] = path
        say(f"{n}: {t['name']}, {t['rate'] * 60:g} shots a minute, damage {t['damage']:g}, {t['clip']} in the clip")
        kit.append(t)
    texts, total = {"atoll/compat.lua": _own("compat.lua"), "atoll/main.lua": _own("main.lua")}, 0
    for n in choose(files, ".lua", script, say) if files else []:
        b = files.read(n) or b""
        if total + len(b) > SCRIPT_BYTES or len(n) > 95:
            say(f"{n}: left out, too much for the console")
            continue
        total += len(b)
        texts[n] = b
    raw = _own("mission.xml") if graph is None else graph
    logic, unknown = flow.compile_xml(raw)
    if unknown:
        say("kinds of nodes that stay silent: " + ", ".join(f"{k} ({n})" for k, n in sorted(unknown.items(), key=lambda e: -e[1])[:12]))
    head = 12 + 4 * len(packed)
    at = [head + sum(map(len, packed[:i])) for i in range(len(packed))]
    return {"MODELS.BIN": struct.pack("<4s2I", b"MDL1", len(packed), nprop) + struct.pack(f"<{len(at)}I", *at) + b"".join(packed),
            "TOOLS.BIN": tools_.pack(kit, place), "SCRIPTS.BIN": scripts.pack(texts), "LOGIC.BIN": logic}


def load_model(files, name, say=print, most=TRIANGLES):
    raw = files.read(name)
    if raw is None:
        return None
    try:
        m = cgf.read(raw)
        cgf.paint(m, name, files)
        if not len(m.tri):
            raise cgf.FormatError("nothing to see in it")
        return cgf.simpler(m, most)
    except cgf.FormatError as e:
        say(f"{name}: left out, {e}")
        return None


def finder(files):
    def find(name):
        for n in files.names("/" + name.lower() + ".xml", "/ammo/"):
            try:
                return tools_.ammo(files.read(n) or b"")
            except tools_.FormatError:
                pass
        return None
    return find
