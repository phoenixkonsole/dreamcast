"""Logic: turns <FlowGraph> of an XML into what src/flow.c runs. (c) 2026 Pascal Papara. GPL v3.

FLW1, u32 nodes, inputs, edges, size of the texts; nodes * (u16 kind, u16 inputs, u32 first input); inputs * (u16 port, u16 text, f32 number);
edges * (u16 from, u16 out, u16 to, u16 in), sorted by from; texts, each with a 0 at its end. A port is the place of its name in the list below.
A node of a kind that is not known stays silent. What it would have done is left out; what hangs behind it does not happen.
"""
from __future__ import annotations

import math
import struct
import xml.etree.ElementTree as ET

# in this order in src/flow.c, too
KINDS = ["?", "start", "logic:any", "logic:all", "logic:once", "logic:gate", "logic:randomselect", "logic:not", "time:delay", "time:randomdelay",
         "time:timer", "mission:setgametoken", "mission:checkgametoken", "mission:gametoken", "math:equal", "math:less", "math:setnumber",
         "math:toboolean", "math:counter", "math:add", "interpol:float", "hud:overlaymsg", "atoll:mast", "atoll:kill", "atoll:wake",
         "atoll:pulses", "atoll:puff"]
PORTS = ["?", "in", "out", "in1", "in2", "in3", "in4", "in5", "in6", "output", "input1", "input2", "input3", "input4", "input5", "input6", "reset",
         "open", "close", "closed", "out1", "out2", "out3", "out4", "out5", "out6", "outmin", "outmax", "delay", "mindelay", "maxdelay", "period",
         "min", "max", "paused", "trigger", "outvalue", "gametoken_token", "value", "true", "false", "checkvalue", "a", "b", "set", "count",
         "start", "stop", "startvalue", "endvalue", "time", "done", "show", "hide", "message", "timeout", "freed", "total", "mast", "ingame"]


class FormatError(Exception):
    pass


def compile_xml(raw: bytes):
    """-> file for the console, {kind that is not known: how often}"""
    try:
        root = ET.fromstring(raw)
    except (ET.ParseError, ValueError, LookupError):
        raise FormatError("not readable XML") from None
    nodes, inputs, edges, texts, unknown = [], [], [], [b""], {}
    for graph in ([root] if root.tag == "FlowGraph" else root.iter("FlowGraph")):
        if graph.get("enabled") == "0":
            continue
        number = {}
        for n in graph.iter("Node"):
            kind = n.get("Class", "").lower()
            if kind == "_comment":
                continue
            if kind not in KINDS:
                unknown[n.get("Class", "")] = unknown.get(n.get("Class", ""), 0) + 1
            number[n.get("Id")] = len(nodes)
            first, at = len(inputs), n.find("Inputs")
            for k, v in (at.attrib if at is not None else {}).items():
                if k.lower() in PORTS and kind in KINDS:
                    try:
                        value = float(v)
                        value = value if math.isfinite(value) and abs(value) < 1e30 else 0.
                    except ValueError:
                        value = 1. if v.lower() == "true" else 0.
                    b = v.encode("utf-8")[:120].decode("utf-8", "ignore").encode()
                    if b not in texts:
                        texts.append(b)
                    inputs.append((PORTS.index(k.lower()), texts.index(b), value))
            nodes.append((KINDS.index(kind) if kind in KINDS else 0, len(inputs) - first, first))
        for e in graph.iter("Edge"):
            a, b = number.get(e.get("nodeOut")), number.get(e.get("nodeIn"))
            out, to = e.get("portOut", "").lower(), e.get("portIn", "").lower()
            if e.get("enabled") != "0" and a is not None and b is not None and out in PORTS and to in PORTS and nodes[a][0] and nodes[b][0]:
                edges.append((a, PORTS.index(out), b, PORTS.index(to)))
    if max(len(nodes), len(inputs), len(edges), len(texts)) > 60000:
        raise FormatError("too much for the console")
    place, at = [], 0
    for t in texts:
        place.append(at)
        at += len(t) + 1
    if at > 65535:
        raise FormatError("too many texts")
    return (struct.pack("<4s4I", b"FLW1", len(nodes), len(inputs), len(edges), at) + b"".join(struct.pack("<2HI", *n) for n in nodes)
            + b"".join(struct.pack("<2Hf", p, place[t], v) for p, t, v in inputs) + b"".join(struct.pack("<4H", *e) for e in sorted(edges))
            + b"".join(t + b"\0" for t in texts)), unknown


def header() -> str:
    """for src/flow.c, so that both sides count alike"""
    def name(s):
        return s.replace("?", "NONE").replace(":", "_").upper()
    return ("/* made by tools/atoll/flow.py, do not change here */\nenum { " + ", ".join("K_" + name(k) for k in KINDS) + ", NKIND };\nenum { "
            + ", ".join("P_" + name(p) + "_" for p in PORTS) + ", NPORT };\n")
