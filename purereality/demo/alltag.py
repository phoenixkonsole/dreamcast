#!/usr/bin/env python3
"""Alltag: a small everyday life for any converted level. A clock, people with a daily round, a job, a shop, food and strength.

    alltag.py SCENE.PRS WORLD.PRB       finds places in the level and writes the world for dc/play.c
    alltag.py SCENE.PRS --play          plays the first morning here and tells what happens

SCENE.PRS comes from convert/convert.py with --at and --radius. As in Morgenau, everything the people do is bytecode; this file
only puts them somewhere. People and texts are made for this demo. (c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import argparse
import math
import os
import random
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "..", "vm"), os.path.join(HERE, "..", "convert"), HERE]
from assembler import Memory  # noqa: E402
from blueprint import Loader  # noqa: E402
from bundle import Bundle  # noqa: E402
from machine import Machine  # noqa: E402
from morgenau import DONE, PARM, I, Writer, clock, of, villager, walker  # noqa: E402
from natives import V  # noqa: E402
from world import NOWHERE, World  # noqa: E402

NONE = "NameConst", "None"
WORDS = ["Tag", "Münzen", "Kraft", "Sprechen", "Essen", "Laufen"]       # what dc/play.c writes


def time():
    m = clock()
    m.variables.append(("Words", "ArrayProperty"))
    return m


def resident():
    """A villager of Morgenau who has the same job for somebody every day, or sells something at the second stop."""
    m = villager()
    m.name = "Resident_C" if m.name.endswith("_C") else "Resident"
    m.variables += [("Figure", "IntProperty"), ("Day", "IntProperty"), ("GivesDaily", "NameProperty"), ("WantsDaily", "NameProperty"),
                    ("Sells", "NameProperty"), ("Price", "IntProperty"), ("Sale", "StrProperty"), ("Short", "StrProperty")]
    tick = next(f for f in m.functions if f[0] == "ReceiveTick")
    today = of(I("Clock"), I("Day"))
    tick[2][:0] = [("JumpIfNot", "same", m.lib("NotEqual_IntInt", I("Day"), today)), m.let("Day", today), m.let("Gives", I("GivesDaily")), m.let("Wants", I("WantsDaily")), "same"]
    talk = next(f for f in m.functions if f[0] == "Talk")
    who = ("LocalVariable", ("Who", 4))
    carries, coins = of(who, I("Carries")), of(who, I("Coins"))
    at = talk[2].index("chat")
    talk[2][at + 1:at + 1] = [
        ("JumpIfNot", "talk", m.lib("NotEqual_NameName", I("Sells"), NONE)), ("JumpIfNot", "talk", m.lib("EqualEqual_NameName", carries, NONE)),
        ("JumpIfNot", "talk", m.lib("EqualEqual_IntInt", I("Stop"), ("IntOne",))), ("JumpIfNot", "talk", m.lib("Not_PreBool", I("Moving"))),
        ("JumpIfNot", "short", m.lib("GreaterEqual_IntInt", coins, I("Price"))), ("Let", ("Coins", 1), coins, m.lib("Subtract_IntInt", coins, I("Price"))),
        ("Let", ("Carries", 1), carries, I("Sells")), m.say(I("Sale")), DONE, "short", m.say(I("Short")), DONE, "talk"]
    return m


def player():
    m = walker()
    m.name = "Player_C" if m.name.endswith("_C") else "Player"
    m.variables += [("Figure", "IntProperty"), ("Strength", "FloatProperty"), ("Food", "NameProperty"), ("Good", "StrProperty")]
    people = m.imp("BlueprintGeneratedClass", m.imp("Package", 0, "/Game/Resident"), "Resident_C")
    use = next(f for f in m.functions if f[0].startswith("InpActEvt_Use"))
    use[2][0] = m.lib("GetAllActorsOfClass", ("Self",), ("ObjectConst", people), ("LocalVariable", ("all", 4)), cls="GameplayStatics")
    m.function("InpActEvt_Eat_K2Node_InputActionEvent_1", [("Key", "StructProperty:Key", PARM)], [
        ("JumpIfNot", "end", m.lib("EqualEqual_NameName", I("Carries"), I("Food"))), m.let("Carries", NONE), m.let("Strength", ("FloatConst", 100.0)), m.say(I("Good")), "end", DONE])
    m.function("ReceiveTick", [("DeltaSeconds", "FloatProperty", PARM)], [      # ten minutes until nobody can run any more
        m.let("Strength", m.lib("FMax", ("FloatConst", 0.0), m.lib("Subtract_FloatFloat", I("Strength"), m.lib("Multiply_FloatFloat", ("LocalVariable", ("DeltaSeconds", 6)), ("FloatConst", 1 / 6))))), DONE])
    return m


PEOPLE = {
    "Juri": dict(Figure=0, Hours=[0.0, 7.0, 17.0], Lines=["Um sieben mache ich das Lager auf.", "Morgen kommt die nächste Lieferung.", "Feierabend. Die Kisten laufen nicht weg."],
                 GivesDaily="Paket", Offer="Gut, dass du kommst! Bring dieses Paket zu Frau Okafor. Sie zahlt bei Lieferung.", OnTheWay="Ich muss ins Lager, bis gleich."),
    "Frau Okafor": dict(Figure=1, Hours=[0.0, 8.0, 14.0], Lines=["Hat Juri schon ein Paket für mich?", "Von hier sieht man, wer zu spät kommt.", "Nachmittags gehört die Straße mir."],
                        WantsDaily="Paket", Pay=5, Thanks="Meine Saatkartoffeln! Hier sind fünf Münzen, und grüß Juri.", OnTheWay="Geh ruhig ein Stück mit."),
    "Ines": dict(Figure=1, Hours=[0.0, 6.5, 18.0], Lines=["Der Teig ruht noch, und ich auch.", "Iss erst einmal auf, was du trägst.", "Ausverkauft. Morgen wieder."],
                 Sells="Brot", Price=2, Sale="Zwei Münzen, bitte. Es ist noch warm.", Short="Ein Brot kostet zwei Münzen. Juri sucht immer jemanden zum Tragen.", OnTheWay="Der Ofen wartet!"),
    "Tomas": dict(Figure=0, Hours=[0.0, 7.5, 9.0, 11.0, 13.0, 15.0, 17.0, 19.0], Lines=["Ich gehe hier jeden Tag. Es ist jeden Tag anders.", "Frau Okafor zählt meine Runden."], OnTheWay="Nicht stehen bleiben, sonst wird man eingeplant."),
    "Lena": dict(Figure=1, Hours=[0.0, 7.2, 10.0, 12.0, 16.0, 20.0], Lines=["Ines backt das beste Brot. Sag ihr nicht, dass ich das gesagt habe.", "Wer hungrig ist, läuft nicht weit."], OnTheWay="Später, ich bin verabredet!")}


class Places:
    """Finds places with a clear straight way between them."""

    def __init__(self, heights, low, cell, start, seed=5):
        self.h, self.low, self.cell, self.random = heights, low, cell, random.Random(seed)
        self.taken = []
        n = [(x, y) for y in range(heights.shape[0]) for x in range(heights.shape[1]) if heights[y, x] > NOWHERE]
        self.free = [p for p in ((low[0] + (x + .5) * cell, low[1] + (y + .5) * cell) for x, y in n) if self.stands(*p)]
        if not self.free:
            raise SystemExit("nobody can stand anywhere in this level: convert it with --at and --radius")
        self.start = min(self.free, key=lambda p: math.dist(p, start[:2]))

    def ground(self, x, y):
        i, j = math.floor((x - self.low[0]) / self.cell), math.floor((y - self.low[1]) / self.cell)
        return int(self.h[j, i]) if 0 <= i < self.h.shape[1] and 0 <= j < self.h.shape[0] else NOWHERE

    def stands(self, x, y, z=None, wide=45):
        z = self.ground(x, y) if z is None else z
        return z > NOWHERE and all((g := self.ground(x + a, y + b)) > NOWHERE and abs(g - z) <= 45 for a in (-wide, 0, wide) for b in (-wide, 0, wide))

    def clear(self, a, b):
        n = max(1, int(math.dist(a, b) / 20))
        return all(self.stands(a[0] + (b[0] - a[0]) * i / n, a[1] + (b[1] - a[1]) * i / n) for i in range(n + 1))

    def point(self, near, least, most, seen=()):
        """somewhere around, in sight of all the others"""
        for i in range(4000):
            p = self.random.choice(self.free)
            if least * (1 - i / 5000) < math.dist(p, near) < most * (1 + i / 1000) and all(math.dist(p, q) > 180 for q in self.taken) and all(self.clear(q, p) for q in seen):
                self.taken.append(p)
                return p
        return near

    def at(self, p):
        return (*p, float(self.ground(*p)))


def build(heights, low, cell, start, figures=1, new=True):
    files = {}
    for m in (time(), resident(), player()):
        m.new = new
        head, rest = m.make()
        name = f"Alltag/Content/{m.name.removesuffix('_C')}"
        files.update({name + ".uasset": head, name + ".uexp": rest} if new else {name + ".uasset": head + rest})
    loader = Loader(Memory(files))
    cls = {n: loader.load(f"Alltag/Content/{n}.uasset").classes[n + "_C"] for n in ("Clock", "Resident", "Player")}
    if loader.notes:
        raise RuntimeError(loader.notes)
    where = Places(heights, low, cell, start)
    w = World(Machine(loader))
    w.ground, w.places = where.ground, where
    w.clock = w.spawn(cls["Clock"], (-1e6, -1e6, 0), name="Clock", Hour=7.25, Words=WORDS)
    w.clock.radius = 0.0
    where.taken.append(where.start)
    w.people = {}
    for i, (name, p) in enumerate(PEOPLE.items()):
        # the second stop, where they are in the morning, lies in sight of the start for the first three
        work = where.point(where.start, 350 + 250 * i, 900 + 450 * i, [where.start] if i < 3 else ())
        stops = [work]
        while len(stops) < len(p["Hours"]):
            stops.append(where.point(stops[-1], 400, 1600, [stops[-1]] + ([work] if len(stops) == len(p["Hours"]) - 1 else [])))
        stops = stops[-1:] + stops[:-1]
        lines = [p["Lines"][k % len(p["Lines"])] for k in range(len(p["Hours"]))]
        texts = {k: v for k, v in p.items() if k not in ("Lines", "Figure")}
        w.people[name] = w.spawn(cls["Resident"], where.at(stops[1 if p["Hours"][1] <= 7.25 else 0]), name=name, Stops=[V(*where.at(s)) for s in stops], Lines=lines, Clock=w.clock,
                                 Figure=p["Figure"] % figures, Speed=130.0, **{k: "None" for k in ("Gives", "Wants", "GivesDaily", "WantsDaily", "Sells") if k not in p}, **texts)
    w.player = w.spawn(cls["Player"], where.at(where.start), name="Du", Carries="None", Food="Brot", Strength=60.0, Good="Das tat gut. Jetzt kannst du wieder laufen.")
    w.player.speed, w.player.radius = 330.0, 30.0
    for o in w.people.values():
        o.radius = 30.0
    return w


def pack(w):
    return Bundle(list({o.cls.name: o.cls for o in w.actors}.values())).write(w)


def way(where, a, b):
    """The way for the trial here: over the ground, around everything"""
    from collections import deque
    c = where.cell
    key = lambda p: (math.floor((p[0] - where.low[0]) / c), math.floor((p[1] - where.low[1]) / c))
    mid = lambda k: (where.low[0] + (k[0] + .5) * c, where.low[1] + (k[1] + .5) * c)
    a, b = key(a), key(b)
    came, todo = {b: None}, deque([b])
    while todo and a not in came:
        k = todo.popleft()
        for d in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            n = k[0] + d[0], k[1] + d[1]
            if n not in came and where.stands(*mid(n), wide=35) and abs(where.ground(*mid(n)) - where.ground(*mid(k))) <= 45:
                came[n] = k
                todo.append(n)
    out = []
    while a in came and a is not None:
        out.append(mid(a))
        a = came[a]
    return out


def visit(w, name, dt=1 / 30):
    """Walks to somebody and talks"""
    o, me = w.people[name], w.player
    here = lambda x: (x.place.f["X"], x.place.f["Y"])
    for _ in range(40):
        path = way(w.places, here(me), here(o))[1:25]
        for p in path:
            t = 0.0
            while math.dist(here(me), p) > 12 and t < 2 and math.dist(here(me), here(o)) > 110:
                (x, y), far = here(me), math.dist(here(me), p)
                w.axes = {"MoveForward": -(p[1] - y) / far, "MoveRight": (p[0] - x) / far}
                w.step(dt)
                t += dt
        if math.dist(here(me), here(o)) <= 160:
            w.axes = {}
            w.step(dt)
            w.press("Use")
            return True
    return False


def main():
    from scene import ground_of
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("scene")
    a.add_argument("out", nargs="?")
    a.add_argument("--play", action="store_true")
    o = a.parse_args()
    with open(o.scene, "rb") as f:
        data = f.read()
    w = build(*ground_of(data), max(1, struct.unpack_from("<I", data, 20)[0]))
    if o.out:
        with open(o.out, "wb") as f:
            f.write(pack(w))
        print(f"{o.out}: {len(w.actors)} actors")
    if o.play:
        told = 0
        for name in ("Ines", "Juri", "Frau Okafor", "Ines"):
            if not visit(w, name):
                print(f"no way to {name}")
            for s in w.vm.output[told:]:
                print(f"{int(w.clock.vars['Hour']):02}:{int(w.clock.vars['Hour'] % 1 * 60):02}  {s}   (Münzen {w.player.vars['Coins']}, trägt {w.player.vars['Carries']})")
            told = len(w.vm.output)
        w.press("Eat")
        print(w.vm.output[-1], w.vm.warnings or "keine Warnungen", w.vm.missing or "nichts fehlt")


if __name__ == "__main__":
    main()
