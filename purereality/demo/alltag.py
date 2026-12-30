#!/usr/bin/env python3
"""Alltag: a small everyday life for any converted level. A clock, people with a daily round, a job, a shop, a bag, a chest of drawers,
keys to press in time, a trial of skill, food and strength.

    alltag.py SCENE.PRS WORLD.PRB       finds places in the level and writes the world for dc/play.c
    alltag.py SCENE.PRS --play          plays the first morning here and tells what happens

SCENE.PRS comes from convert/convert.py with --at and --radius. What the people do stands in alltag.prl and becomes bytecode;
this file only puts them somewhere. People and texts are made for this demo. (c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import argparse
import math
import os
import random
import struct
import sys
from collections import deque

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "..", "vm"), os.path.join(HERE, "..", "convert"), HERE]
from bundle import Bundle  # noqa: E402
from machine import Machine  # noqa: E402
from logic import read  # noqa: E402
from natives import V  # noqa: E402
from world import NOWHERE, World  # noqa: E402

PEOPLE = {
    "Juri": dict(Figure=0, Hours=[0.0, 7.0, 17.0], Lines=["Um sieben mache ich das Lager auf.", "Morgen kommt die nächste Lieferung. Schau ruhig in die Kommode, da liegt Kram für alle.", "Feierabend. Die Kisten laufen nicht weg."],
                 GivesDaily="Paket", Offer="Gut, dass du kommst! Bring dieses Paket zu Frau Okafor. Sie zahlt bei Lieferung.", OnTheWay="Ich muss ins Lager, bis gleich."),
    "Frau Okafor": dict(Figure=1, Hours=[0.0, 8.0, 14.0], Lines=["Hat Juri schon ein Paket für mich?", "Von hier sieht man, wer zu spät kommt.", "Nachmittags gehört die Straße mir."],
                        WantsDaily="Paket", Pay=5, Thanks="Meine Saatkartoffeln! Hier sind fünf Münzen, und grüß Juri.", OnTheWay="Geh ruhig ein Stück mit."),
    "Ines": dict(Figure=1, Hours=[0.0, 6.5, 18.0], Lines=["Der Teig ruht noch, und ich auch.", "Iss erst einmal auf, was du trägst.", "Ausverkauft. Morgen wieder."],
                 Sells=["Brot", "Tee", "Apfel"], Prices=[2, 3, 1], Greeting="Was darf es sein?", Sale="Bitte sehr. Lass es dir schmecken!", Short="Dafür reichen deine Münzen nicht. Juri sucht immer jemanden zum Tragen.", OnTheWay="Der Ofen wartet!"),
    "Mira": dict(Figure=1, Hours=[0.0, 7.2, 19.0], Lines=["Morgen üben wir weiter.", "Bereit?", "Feierabend. Morgen üben wir weiter."], Trains=True,
                  Ready="Eine Runde Übungskampf? Deck dich, wenn ich aushole. Ein Wurf geht durch jede Deckung.", Won="Sauber! Zweimal schlagen, dann treten, das merke ich mir.", Lost="Nicht schlimm. Beobachte meine Schultern, dann kommst du drauf.",
                  OnTheWay="Lauf mit, das ist die beste Übung."),
    "Lena": dict(Figure=1, Hours=[0.0, 7.2, 12.0, 16.0, 20.0], Lines=["Ines backt das beste Brot. Sag ihr nicht, dass ich das gesagt habe.", "Danke noch mal fürs Auffangen!", "Wer hungrig ist, läuft nicht weit."],
                 Quick=["A", "B", "X", "A", "Y"], Start="Vorsicht, die Kisten rutschen! Fang sie auf, schnell!", Missed="Na ja, es waren nur Äpfel. Sprich mich an, dann stapeln wir noch einmal.", Caught="Alle gefangen! Hier, einer davon ist für dich.", Prize="Apfel",
                 OnTheWay="Später, ich bin verabredet!")}
# name: what it says, strength, health
THINGS = {"Brot": ("Noch warm, mit dunkler Kruste.", 40.0, 0.0), "Tee": ("Riecht nach Minze.", 25.0, 50.0), "Apfel": ("Ein kleiner roter Apfel.", 15.0, 0.0), "Paket": ("Für Frau Okafor. Es raschelt.", 0.0, 0.0),
          "Foto": ("Diese Straße vor vielen Jahren. Die Bäume waren noch klein.", 0.0, 0.0), "Knopf": ("Ein blauer Knopf. Irgendwem fehlt er.", 0.0, 0.0)}

ENGLISH = {
    "Um sieben mache ich das Lager auf.": "I open the store at seven.",
    "Morgen kommt die nächste Lieferung. Schau ruhig in die Kommode, da liegt Kram für alle.": "The next delivery comes tomorrow. Have a look in the drawers, there are odds and ends for everybody.",
    "Feierabend. Die Kisten laufen nicht weg.": "Done for today. The crates won't run away.",
    "Gut, dass du kommst! Bring dieses Paket zu Frau Okafor. Sie zahlt bei Lieferung.": "Good that you are here! Take this parcel to Mrs Okafor. She pays on delivery.",
    "Ich muss ins Lager, bis gleich.": "I have to get to the store, see you there.",
    "Paket": "Parcel",
    "Frau Okafor": "Mrs Okafor",
    "Hat Juri schon ein Paket für mich?": "Does Juri have a parcel for me yet?",
    "Von hier sieht man, wer zu spät kommt.": "From here you can see who is late.",
    "Nachmittags gehört die Straße mir.": "In the afternoon the street is mine.",
    "Meine Saatkartoffeln! Hier sind fünf Münzen, und grüß Juri.": "My seed potatoes! Here are five coins, and say hello to Juri.",
    "Geh ruhig ein Stück mit.": "Walk with me for a bit.",
    "Der Teig ruht noch, und ich auch.": "The dough is still resting, and so am I.",
    "Iss erst einmal auf, was du trägst.": "Eat what you are carrying first.",
    "Ausverkauft. Morgen wieder.": "Sold out. Come back tomorrow.",
    "Brot": "Bread",
    "Tee": "Tea",
    "Apfel": "Apple",
    "Was darf es sein?": "What would you like?",
    "Bitte sehr. Lass es dir schmecken!": "Here you are. Enjoy!",
    "Dafür reichen deine Münzen nicht. Juri sucht immer jemanden zum Tragen.": "You don't have enough coins. Juri always needs somebody to carry things.",
    "Der Ofen wartet!": "The oven is waiting!",
    "Morgen üben wir weiter.": "We go on training tomorrow.",
    "Bereit?": "Ready?",
    "Feierabend. Morgen üben wir weiter.": "That's it for today. We go on tomorrow.",
    "Eine Runde Übungskampf? Deck dich, wenn ich aushole. Ein Wurf geht durch jede Deckung.": "A round of sparring? Guard when I swing. A throw goes through any guard.",
    "Sauber! Zweimal schlagen, dann treten, das merke ich mir.": "Nice! Two punches, then a kick, I'll remember that.",
    "Nicht schlimm. Beobachte meine Schultern, dann kommst du drauf.": "Never mind. Watch my shoulders and you'll get it.",
    "Lauf mit, das ist die beste Übung.": "Run with me, that's the best training.",
    "Ines backt das beste Brot. Sag ihr nicht, dass ich das gesagt habe.": "Ines bakes the best bread. Don't tell her I said so.",
    "Danke noch mal fürs Auffangen!": "Thanks again for catching them!",
    "Wer hungrig ist, läuft nicht weit.": "Nobody walks far on an empty stomach.",
    "Vorsicht, die Kisten rutschen! Fang sie auf, schnell!": "Look out, the crates are slipping! Catch them, quick!",
    "Na ja, es waren nur Äpfel. Sprich mich an, dann stapeln wir noch einmal.": "Oh well, it was only apples. Talk to me and we stack them again.",
    "Alle gefangen! Hier, einer davon ist für dich.": "Got them all! Here, one of these is for you.",
    "Später, ich bin verabredet!": "Later, I'm meeting somebody!",
    "Noch warm, mit dunkler Kruste.": "Still warm, with a dark crust.",
    "Riecht nach Minze.": "Smells of mint.",
    "Ein kleiner roter Apfel.": "A small red apple.",
    "Für Frau Okafor. Es raschelt.": "For Mrs Okafor. It rustles.",
    "Diese Straße vor vielen Jahren. Die Bäume waren noch klein.": "This street many years ago. The trees were still small.",
    "Ein blauer Knopf. Irgendwem fehlt er.": "A blue button. Somebody is missing it.",
    "Foto": "Photo",
    "Knopf": "Button",
    "Kommode": "Drawers",
    "Du": "You",
    "Das tat gut.": "That was good.",
    "Mehr geht gerade nicht hinein.": "I can't eat any more right now.",
    "Ich habe nichts zu essen dabei.": "I have nothing to eat with me.",
    "Ein neuer Morgen in einer fremden Straße. Die Taschen sind leer, aber es gibt Arbeit.": "A new morning in a strange street. Empty pockets, but there is work.",
    "He, du da! Suchst du etwas zu tun?": "Hey, you there! Looking for something to do?",
}
WORDS = ["Day", "Coins", "Strength", "Talk", "Bag", "Back", "Skill", "Look", "Punch", "Kick", "Throw", "Guard", "Take", "Next", "Empty"]


def in_english(v):
    """The same with every text and every name of a thing in English"""
    if isinstance(v, dict):
        return {in_english(k): in_english(x) for k, x in v.items()}
    if isinstance(v, (list, tuple)):
        return type(v)(in_english(x) for x in v)
    return ENGLISH.get(v, v) if isinstance(v, str) else v


class NoGround(SystemExit):
    pass


class Places:
    """Finds places with a clear straight way between them."""

    def __init__(self, heights, low, cell, start, seed=5):
        self.h, self.low, self.cell, self.random = heights, low, cell, random.Random(seed)
        self.taken, self.shut = [], None
        n = [(x, y) for y in range(heights.shape[0]) for x in range(heights.shape[1]) if heights[y, x] > NOWHERE]
        self.free = [p for p in ((low[0] + (x + .5) * cell, low[1] + (y + .5) * cell) for x, y in n) if self.stands(*p)]
        if not self.free:
            raise NoGround("nobody can stand anywhere in this level: convert it with --at and --radius")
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

    def block(self, p):
        self.taken.append(p)
        self.shut = p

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


def build(heights, low, cell, start, figures=1, scene=False, english=False):
    tr = in_english if english else lambda v: v
    program = read(os.path.join(HERE, "alltag.prl"))
    cls = program.load()
    where = Places(heights, low, cell, start)
    w = World(Machine(program.loader))
    w.ground, w.places = where.ground, where
    w.clock = w.spawn(cls["Clock"], (-1e6, -1e6, 0), name="Clock", Hour=7.25, **({"Words": WORDS} if english else {}))
    w.clock.radius = 0.0
    where.taken.append(where.start)
    w.people = {}
    for i, (name, p) in enumerate(tr(PEOPLE).items()):
        # the second stop, where they are in the morning, lies in sight of the start for the first three
        work = where.point(where.start, 350 + 250 * min(i, 3), 900 + 450 * min(i, 3), [where.start] if i < 3 else ())
        stops = [work]
        while len(stops) < len(p["Hours"]):
            stops.append(where.point(stops[-1], 400, 1600, [stops[-1]] + ([work] if len(stops) == len(p["Hours"]) - 1 else [])))
        stops = stops[-1:] + stops[:-1]
        values = p | {"Lines": [p["Lines"][k % len(p["Lines"])] for k in range(len(p["Hours"]))], "Figure": p["Figure"] % figures}
        w.people[name] = w.spawn(cls["Resident"], where.at(stops[1 if p["Hours"][1] <= 7.25 else 0]), name=name, Stops=[V(*where.at(s)) for s in stops], Clock=w.clock, **values)
    box, turn = beside(where, (lambda p: (p.f["X"], p.f["Y"]))(w.people["Juri"].place))
    where.block(box)
    w.chest = w.spawn(cls["Chest"], where.at(box), turn, name=tr("Kommode"), Inside=tr(["Foto", "Tee", "Knopf"]))
    w.walls.append((box[0] - 25, box[1] - 25, box[0] + 25, box[1] + 25))
    w.player = w.spawn(cls["Player"], where.at(where.start), name=tr("Du"), begin=not scene, Clock=w.clock, Things=list(tr(THINGS)), About=[t[0] for t in tr(THINGS).values()], Gives=[t[1] for t in tr(THINGS).values()], Heals=[t[2] for t in tr(THINGS).values()],
                       **tr(dict(Good="Das tat gut.", Full="Mehr geht gerade nicht hinein.", Nothing="Ich habe nichts zu essen dabei.")), Hello=w.people["Juri"] if scene else None,
                       Arrival=tr(["Ein neuer Morgen in einer fremden Straße. Die Taschen sind leer, aber es gibt Arbeit.", "He, du da! Suchst du etwas zu tun?"]) if scene else [])
    w.player.speed, w.player.radius, w.chest.radius = 330.0, 30.0, 30.0
    for o in w.people.values():
        o.radius = 30.0
    return w


def pack(w):
    return Bundle(list({o.cls.name: o.cls for o in w.actors}.values())).write(w)


def beside(where, near):
    """A place for a chest: near, at an edge, and nobody has to go round it"""
    edge = [p for p in where.free if 170 < math.dist(p, near) < 900 and all(math.dist(p, q) > 160 for q in where.taken) and not all(where.ground(p[0] + a, p[1] + b) > NOWHERE for a in (-110, 0, 110) for b in (-110, 0, 110))]
    for p in sorted(edge, key=lambda p: math.dist(p, near)):
        for turn in (0, 90, 180, 270):          # somebody has to stand in front of it, and behind it is nothing to be seen
            c, d = math.cos(math.radians(turn)), math.sin(math.radians(turn))
            if where.stands(p[0] + c * 85, p[1] + d * 85) and where.stands(p[0] + c * 140, p[1] + d * 140) and where.ground(p[0] - c * 85, p[1] - d * 85) <= NOWHERE and all(way(where, near, q, p) for q in where.taken):
                return p, turn
    return where.point(near, 170, 330), 0


def way(where, a, b, shut=None):
    """The way for the trial here: over the ground, around everything. shut: and not near there"""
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
                if shut and max(abs(mid(n)[0] - shut[0]), abs(mid(n)[1] - shut[1])) < 65 and n != a:
                    continue
                came[n] = k
                todo.append(n)
    out = []
    while a in came and a is not None:
        out.append(mid(a))
        a = came[a]
    return out


def visit(w, name, dt=1 / 30):
    """Walks to somebody or something and presses the key"""
    o, me = w.people.get(name) or w.chest, w.player
    here = lambda x: (x.place.f["X"], x.place.f["Y"])
    for _ in range(40):
        if not (path := way(w.places, here(me), here(o), None if o is w.chest else w.places.shut)[1:25]) and math.dist(here(me), here(o)) > 160:
            return False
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


def rest(w, seconds, dt=1 / 30):
    w.axes = {}
    for _ in range(round(seconds / dt)):
        w.step(dt)


def keys(w, *names):
    """One after the other, each with a step between"""
    for n in names:
        w.press(n)
        w.step(1 / 30)


def fight(w, most=90.0, dt=1 / 30):
    """Fights as somebody would who has read the hints: guard when the other one moves, then punch, punch, kick"""
    me, t, n = w.player, 0.0, 0
    while me.vars["Foe"] and t < most:
        foe, here = me.vars["Foe"], lambda x: (x.place.f["X"], x.place.f["Y"])
        (x, y), (a, b), far = here(me), here(foe), max(math.dist(here(me), here(foe)), .01)
        danger = foe.vars["Act"] in ("Punch", "Kick") and foe.vars["ActTime"] < .5 and me.vars["Act"] in ("None", "Block")
        w.axes = {"Hold": float(danger), "MoveForward": 0.0 if far < 100 or danger else -(b - y) / far, "MoveRight": 0.0 if far < 100 or danger else (a - x) / far}
        if not danger and far < 130 and me.vars["Act"] == "None" and foe.vars["Act"] != "Down":
            if foe.vars["Act"] == "Block":
                w.press("Other")
                n = 0
            else:
                w.press("Eat" if n % 3 == 2 else "Use")
                n += 1
        w.step(dt)
        t += dt
    w.axes = {}


def day(w):
    """Everything there is to do, one after the other. A generator: the name of what comes, then it is done"""
    me = w.player.vars
    yield "Laden ohne Geld"
    visit(w, "Ines"), rest(w, .5), keys(w, "Use"), rest(w, .5)
    yield "Arbeit"
    visit(w, "Juri"), rest(w, 1.5)
    yield "Kommode"
    visit(w, "Kommode")
    for i in range(3):
        keys(w, "Use"), rest(w, .6), keys(w, "Use"), rest(w, .4), keys(w, "Use", "Down")
    keys(w, "Back"), rest(w, .5)
    yield "Lohn"
    visit(w, "Frau Okafor"), rest(w, 1.5)
    yield "Laden"
    visit(w, "Ines"), rest(w, .5), keys(w, "Down", "Up", "Use"), rest(w, 1)
    yield "Essen"
    keys(w, "Eat"), rest(w, 1.5)
    yield "Tasche"
    keys(w, "Bag", "Use"), rest(w, .5)
    yield "Tasten"
    visit(w, "Lena"), rest(w, 3), keys(w, "Use", "Use")
    while me["Quick"]:
        keys(w, {"A": "Use", "B": "Back", "X": "Eat", "Y": "Other"}[me["Quick"][me["QuickAt"]]]), rest(w, .2)
    rest(w, 1.5)
    yield "Kampf"
    visit(w, "Mira"), rest(w, 3), fight(w), rest(w, 1)


def main():
    from scene import ground_of
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("scene")
    a.add_argument("out", nargs="?")
    a.add_argument("--english", action="store_true")
    a.add_argument("--play", action="store_true", help="plays a day here and tells what happens")
    o = a.parse_args()
    with open(o.scene, "rb") as f:
        data = f.read()
    w = build(*ground_of(data), max(1, struct.unpack_from("<I", data, 20)[0]), scene=not o.play, english=o.english)
    if o.out:
        with open(o.out, "wb") as f:
            f.write(pack(w))
        print(f"{o.out}: {len(w.actors)} actors")
    if o.play:
        told, me = 0, w.player.vars
        for what in day(w):
            for s in w.vm.output[told:]:
                print("    " + s)
            told, hour = len(w.vm.output), w.clock.vars["Hour"]
            print(f"{int(hour):02}:{int(hour % 1 * 60):02} {what}  (Münzen {me['Coins']}, Kraft {me['Strength']:.0f}, Übung {me['Skill']}, Tasche {', '.join(f'{n} x{k}' for n, k in zip(me['Bag'], me['Counts'])) or 'leer'})")
        print("\n".join("    " + s for s in w.vm.output[told:]))
        print(w.vm.warnings or "keine Warnungen", w.vm.missing or "nichts fehlt")


if __name__ == "__main__":
    main()
