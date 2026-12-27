"""Writes a small mission of our own, in the form of the files for the demo mode, for tests/demo.c. (c) 2026 Pascal Papara. GPL v3."""
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../tools"))
from atoll import demo, story, tools_, world  # noqa: E402

C, S, P = demo.C, story.KINDS, story.PORTS


def make():
    y, x = np.mgrid[0:641, 0:641] * 4.
    h = np.where(np.hypot(x - 1280, y - 1280) < 900, 6., -20.)
    things, values, nodes, inputs, edges = [], [], [], [], []

    def thing(kind, x, z, on=1, model=-1, val=()):
        things.append(struct.pack("<2Bh12fiI2H", C[kind], on, model, 1, 0, 0, x, 0, 1, 0, 6, 0, 0, 1, z, -1, len(values), len(val), 0))
        values.extend(val)
        return len(things) - 1

    def node(kind, thing=-1, **given):
        nodes.append(struct.pack("<2HIi", S.index(kind), len(given), len(inputs), thing))
        for k, v in given.items():
            inputs.append(struct.pack("<2H", P.index(k), 2 if k == "text" else 0) + (struct.pack("<I8x", v) if k == "text" else struct.pack("<3f", v, 0, 0)))
        return len(nodes) - 1

    def wire(a, out, b, port):
        edges.append((a, P.index(out), b, P.index(port)))

    thing("spawn", 1280, 1400)
    goal = thing("goal", 1280, 1200, 0, val=(2, 0))
    area = thing("area", 1280, 1200, 1, val=(1, 10, 10, 10))
    thing("man", 1280, 1290, 1, 0, (180, 1, 1, 0, 70, 70, 1, 0, 0, 0, 0))
    thing("man", 1290, 1400, 1, 0, (180, 0, 2, 1, 70, 70, 1, 0, 0, 0, 0))
    start, wait, aim, there = node("start"), node("time:delay", delay=1.), node("entity:missionobjective", goal), node("entity:areatrigger", area)
    note, end, late = node("hud:overlaymsg", text=1, timeout=3.), node("mission:endlevelnew"), node("time:delay", delay=2.)
    wire(start, "output", wait, "in"), wire(wait, "out", aim, "activate"), wire(wait, "out", note, "show")
    wire(there, "enter", aim, "completed"), wire(there, "enter", late, "in"), wire(late, "out", end, "trigger")
    names = [b"", b"Go there", b"Our goal"]
    chars, texts = b"", []
    for n in names:
        texts += [len(chars)] * 2
        chars += n + b"\0"
    arm = {"rate": 8., "damage": 40., "speed": 600., "spread": .004, "reload": 2., "gravity": 0., "clip": 30, "shots": 1, "auto": 1}
    tools = tools_.pack([arm | {"name": n, "model": n} for n, _ in demo.ARMS], {n: 0x7fffffff for n, _ in demo.ARMS})[8:]
    n = demo.SIDE // 2
    parts = {"things": things, "areas": [struct.pack("<i2f2H", area, 0, 20, 0, 4)],
             "points": [struct.pack("<2f", 1280 + a, 1200 + b) for a, b in ((-8, -8), (8, -8), (8, 8), (-8, 8))], "values": [struct.pack("<f", v) for v in values], "cells": [bytes(4)] * 1601, "nodes": nodes, "inputs": inputs, "edges": [struct.pack("<4H", *e) for e in sorted(edges)],
             "texts": [struct.pack("<I", v) for v in texts], "chars": (len(chars), chars), "walk": (n, b"\xff" * (n * n // 8)), "tools": (4, tools)}
    pose = struct.pack("<8h", 0, 0, 0, 32767, 0, 2048, 0, 0) * 17
    moves = b"".join(struct.pack("<16s4H2f", b"m", 0, 1, 1, 0, 10, 1) for _ in range(21))
    body = struct.pack("<4Hf", 3, 1, 1, 6, 1.8) + struct.pack("<5h3bB2B", 0, 0, 0, 0, 0, 0, 0, 127, 255, 0, 0) * 3 + struct.pack("<2HI2H", 65535, 0, 0xffffff, 0, 3) * 2 + struct.pack("<6H", 0, 1, 0x8002, 0, 1, 0x8002)
    figure = struct.pack("<4s4I", b"DFG1", 17, 21, 1, 1) + moves + np.eye(4, dtype="<f4").tobytes() + pose
    figure += struct.pack("<I", len(figure) + 4) + body
    return {"DLAND.BIN": world.pack("test", h, 4), "DMODELS.BIN": struct.pack("<4sI", b"DMD1", 0), "DFIGURE.BIN": figure, "DEMO.BIN": demo.assemble(parts)}


if __name__ == "__main__":
    os.makedirs(sys.argv[1], exist_ok=True)
    for name, b in make().items():
        with open(os.path.join(sys.argv[1], name), "wb") as f:
            f.write(b)
