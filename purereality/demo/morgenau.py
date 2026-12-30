#!/usr/bin/env python3
"""Morgenau: a small village as a trial for PureReality. A clock, people with a daily round, talks and a job.

    morgenau.py                 plays a morning by itself and tells what happens
    morgenau.py --gif FILE      the same as a picture from above (needs Pillow)

What the people do is bytecode, written here with the assembler and run by the interpreter; this file only places them
and presses the buttons. Village, people and texts are made for this demo. (c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import argparse
import math
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "vm"))
from assembler import Maker, Memory  # noqa: E402
from blueprint import Loader  # noqa: E402
from bundle import Bundle  # noqa: E402
from machine import Machine  # noqa: E402
from natives import V  # noqa: E402
from world import World  # noqa: E402

PARM = 0x80
DONE = ("Return", ("Nothing",))


class Writer(Maker):
    """Short forms for the assembler."""

    def lib(self, name, *args, cls="KismetMathLibrary"):
        return "CallMath", self.native(cls, name), list(args)

    def let(self, name, value, owner=1):
        return "Let", (name, owner), ("InstanceVariable" if owner == 1 else "LocalVariable", (name, owner)), value

    def own(self, name, *args, cls="Actor"):
        return "FinalFunction", self.native(cls, name), list(args)

    def at(self, items, i, to, owner):
        return "FinalFunction", self.native("KismetArrayLibrary", "Array_Get"), [items, i, ("LocalVariable", (to, owner))]

    def count(self, items):
        return "FinalFunction", self.native("KismetArrayLibrary", "Array_Length"), [items]

    def say(self, text):
        return self.lib("PrintString", ("Self",), text, cls="KismetSystemLibrary")


def I(name):                                            # noqa: E743
    return "InstanceVariable", (name, 1)


def of(o, what):
    return "Context", o, 0, None, what


def clock():
    m = Writer(name="Clock")
    m.variables = [("Hour", "FloatProperty"), ("Rate", "FloatProperty"), ("Day", "IntProperty")]
    m.default("Hour", "FloatProperty", struct.pack("<f", 6))
    m.default("Rate", "FloatProperty", struct.pack("<f", 1 / 60))           # a second is a minute
    m.default("Day", "IntProperty", struct.pack("<i", 1))
    d = ("LocalVariable", ("DeltaSeconds", 2))
    m.function("ReceiveTick", [("DeltaSeconds", "FloatProperty", PARM)], [
        m.let("Hour", m.lib("Add_FloatFloat", I("Hour"), m.lib("Multiply_FloatFloat", d, I("Rate")))),
        ("JumpIfNot", "end", m.lib("GreaterEqual_FloatFloat", I("Hour"), ("FloatConst", 24.0))),
        m.let("Hour", m.lib("Subtract_FloatFloat", I("Hour"), ("FloatConst", 24.0))), m.let("Day", m.lib("Add_IntInt", I("Day"), ("IntOne",))), "end", DONE])
    return m


def villager():
    m = Writer(name="Villager")
    m.variables = [("Clock", "ObjectProperty"), ("Stops", "ArrayProperty"), ("Hours", "ArrayProperty"), ("Lines", "ArrayProperty"), ("Stop", "IntProperty"), ("Speed", "FloatProperty"),
                   ("Moving", "BoolProperty"), ("Gives", "NameProperty"), ("Wants", "NameProperty"), ("Offer", "StrProperty"), ("Thanks", "StrProperty"), ("OnTheWay", "StrProperty"), ("Pay", "IntProperty")]
    m.default("Speed", "FloatProperty", struct.pack("<f", 160))

    def l(name, f):
        return "LocalVariable", (name, f)
    f = 2                                               # where am I supposed to be now?
    m.function("PickStop", [], [
        m.let("i", ("IntZero",), f), "again", ("JumpIfNot", "end", m.lib("Less_IntInt", l("i", f), m.count(I("Hours")))), m.at(I("Hours"), l("i", f), "from", f),
        ("JumpIfNot", "next", m.lib("LessEqual_FloatFloat", l("from", f), of(I("Clock"), I("Hour")))), m.let("Stop", l("i", f)),
        "next", m.let("i", m.lib("Add_IntInt", l("i", f), ("IntOne",)), f), ("Jump", "again"), "end", DONE], [("i", "IntProperty"), ("from", "FloatProperty")])
    f = 3
    here = m.own("K2_GetActorLocation")
    m.function("ReceiveTick", [("DeltaSeconds", "FloatProperty", PARM)], [
        ("LocalVirtualFunction", "PickStop", []), m.at(I("Stops"), I("Stop"), "to", f), m.let("way", m.lib("Subtract_VectorVector", l("to", f), here), f),
        m.let("far", m.lib("VSize", l("way", f)), f), ("LetBool", I("Moving"), m.lib("Greater_FloatFloat", l("far", f), ("FloatConst", 1.0))), ("JumpIfNot", "end", I("Moving")),
        m.let("step", m.lib("FMin", l("far", f), m.lib("Multiply_FloatFloat", I("Speed"), l("DeltaSeconds", f))), f),
        m.own("K2_SetActorRotation", m.lib("FindLookAtRotation", here, l("to", f)), ("False",)),
        m.own("K2_SetActorLocation", m.lib("Add_VectorVector", here, m.lib("Multiply_VectorFloat", m.lib("Normal", l("way", f), ("FloatConst", 1e-4)), l("step", f))), ("False",), l("hit", f), ("False",)),
        "end", DONE],
        [("to", "StructProperty:Vector"), ("way", "StructProperty:Vector"), ("far", "FloatProperty"), ("step", "FloatProperty"), ("hit", "StructProperty:HitResult")])
    f = 4
    who, none = l("Who", f), ("NameConst", "None")
    carries = of(who, I("Carries"))
    m.function("Talk", [("Who", "ObjectProperty", PARM)], [
        m.own("K2_SetActorRotation", m.lib("FindLookAtRotation", here, of(who, here)), ("False",)),
        ("JumpIfNot", "offer", m.lib("NotEqual_NameName", I("Wants"), none)), ("JumpIfNot", "offer", m.lib("EqualEqual_NameName", carries, I("Wants"))),
        ("Let", ("Carries", 1), carries, none), ("Let", ("Coins", 1), of(who, I("Coins")), m.lib("Add_IntInt", of(who, I("Coins")), I("Pay"))), m.let("Wants", none), m.say(I("Thanks")), DONE,
        "offer", ("JumpIfNot", "chat", m.lib("NotEqual_NameName", I("Gives"), none)), ("JumpIfNot", "chat", m.lib("EqualEqual_NameName", carries, none)), ("JumpIfNot", "chat", m.lib("Not_PreBool", I("Moving"))),
        ("Let", ("Carries", 1), carries, I("Gives")), m.let("Gives", none), m.say(I("Offer")), DONE,
        "chat", ("JumpIfNot", "still", I("Moving")), m.say(I("OnTheWay")), DONE, "still", m.at(I("Lines"), I("Stop"), "line", f), m.say(l("line", f)), DONE], [("line", "StrProperty")])
    return m


def walker():
    m = Writer(name="Walker", parent="Character")
    m.variables = [("Carries", "NameProperty"), ("Coins", "IntProperty")]
    m.default("Carries", "NameProperty", m.n("None"))
    people = m.imp("BlueprintGeneratedClass", m.imp("Package", 0, "/Game/Villager"), "Villager_C")
    for i, (axis, v) in enumerate((("MoveForward", (0.0, -1.0, 0.0)), ("MoveRight", (1.0, 0.0, 0.0))), 2):
        m.function(f"InpAxisEvt_{axis}_K2Node_InputAxisEvent_{i}", [("AxisValue", "FloatProperty", PARM)], [m.own("AddMovementInput", ("VectorConst", *v), ("LocalVariable", ("AxisValue", i)), ("False",), cls="Pawn"), DONE])
    f = 4

    def l(name):
        return "LocalVariable", (name, f)
    m.function("InpActEvt_Use_K2Node_InputActionEvent_0", [("Key", "StructProperty:Key", PARM)], [     # speaks to the nearest one
        m.lib("GetAllActorsOfClass", ("Self",), ("ObjectConst", people), l("all"), cls="GameplayStatics"), m.let("best", ("FloatConst", 170.0), f), m.let("i", ("IntZero",), f),
        "again", ("JumpIfNot", "end", m.lib("Less_IntInt", l("i"), m.count(l("all")))), m.at(l("all"), l("i"), "one", f), m.let("far", m.own("GetDistanceTo", l("one")), f),
        ("JumpIfNot", "next", m.lib("Less_FloatFloat", l("far"), l("best"))), m.let("best", l("far"), f), ("LetObj", l("near"), l("one")),
        "next", m.let("i", m.lib("Add_IntInt", l("i"), ("IntOne",)), f), ("Jump", "again"),
        "end", ("JumpIfNot", "nobody", m.lib("IsValid", l("near"), cls="KismetSystemLibrary")), of(l("near"), ("VirtualFunction", "Talk", [("Self",)])), "nobody", DONE],
        [("all", "ArrayProperty"), ("best", "FloatProperty"), ("far", "FloatProperty"), ("i", "IntProperty"), ("one", "ObjectProperty"), ("near", "ObjectProperty")])
    return m


HOUSES = {"Bakery": (200, 200, 620, 480), "Station": (1300, 160, 1900, 380), "Inn": (200, 900, 640, 1180), "Smithy": (1450, 860, 1850, 1160)}
PEOPLE = {
    "Hedda": dict(at=(420, 560), Hours=[0.0, 7.0, 12.0, 18.0], Stops=[(420, 560), (560, 560), (1000, 700), (700, 1040)],
                  Lines=["The oven is not even warm yet.", "Rye, wheat, and one that turned out like a hat.", "I sit by the well at noon. Best place to hear everything.", "Tonight someone else cooks."],
                  Gives="Bread", Offer="You are up early! Take this bread to Oskar at the station. The first train does not wait.", OnTheWay="Walk with me, my dough is waiting."),
    "Oskar": dict(at=(1600, 460), Hours=[0.0, 9.0, 13.0, 20.0], Stops=[(1600, 460), (1240, 460), (1000, 780), (740, 1100)],
                  Lines=["The 6:40 is late. It has been late since spring.", "I count the wagons. Someone has to.", "Hedda says I should sit down more.", "No train until morning."],
                  Wants="Bread", Pay=3, Thanks="Still warm! Here are three coins. Do not tell the timetable I smiled.", OnTheWay="Later, later, the signal!"),
    "Mirl": dict(at=(1600, 1240), Hours=[0.0, 8.0, 16.0], Stops=[(1600, 1240), (1380, 1000), (900, 640)],
                 Lines=["Ssh. The forge is asleep.", "Horseshoes, hinges, and a gate for nobody.", "I washed my hands. Twice."], OnTheWay="Mind the cart!")}


def build(new=True):
    """Clock, people and the player, ready to run."""
    files = {}
    for m in (clock(), villager(), walker()):
        m.new = new
        head, rest = m.make()
        name = f"Morgenau/Content/{m.name[:-2]}"
        files.update({name + ".uasset": head, name + ".uexp": rest} if new else {name + ".uasset": head + rest})
    loader = Loader(Memory(files))
    cls = {n: loader.load(f"Morgenau/Content/{n}.uasset").classes[n + "_C"] for n in ("Clock", "Villager", "Walker")}
    if loader.notes:
        raise RuntimeError(loader.notes)
    w = World(Machine(loader))
    w.walls = list(HOUSES.values()) + [(-50, -50, 2150, 0), (-50, 1400, 2150, 1450), (-50, 0, 0, 1400), (2100, 0, 2150, 1400), (960, 560, 1040, 640)]
    w.clock = w.spawn(cls["Clock"], (-1000, -1000, 0), name="Clock")
    w.people = {}
    for name, p in PEOPLE.items():
        values = {k: v for k, v in p.items() if k != "at"} | {"Stops": [V(x, y, 0) for x, y in p["Stops"]], "Clock": w.clock}
        w.people[name] = w.spawn(cls["Villager"], (*p["at"], 0), name=name, **values)
    w.player = w.spawn(cls["Walker"], (1000, 1200, 0), name="Runa")
    w.player.speed = 420.0
    return w


def pack(w):
    """The village as one file for the runtime in dc/."""
    colours = {"Bakery": (0xE8D8B8, 0xB2543E), "Station": (0xC8CCD8, 0x56607A), "Inn": (0xDCC49C, 0x98683A), "Smithy": (0xA8A09C, 0x5E5454)}
    return Bundle(list({o.cls.name: o.cls for o in w.actors}.values())).write(w, [(n, box, *colours[n]) for n, box in HOUSES.items()])


def go(w, target, near=110, dt=1 / 30, limit=60.0):
    """Holds the stick towards a place or a person until close. A generator: one step each."""
    t = 0.0
    while t < limit:
        x, y = (target if isinstance(target, tuple) else list(target.place.f.values())[:2])
        dx, dy = x - w.player.place.f["X"], y - w.player.place.f["Y"]
        far = math.hypot(dx, dy)
        w.axes = {"MoveForward": -dy / far, "MoveRight": dx / far} if far > near else {}
        if far <= near:
            return
        w.step(dt)
        t += dt
        yield
    raise RuntimeError(f"did not reach {target}")


def morning(w, dt=1 / 30):
    """What a player might do. Yields after each step."""
    def wait(until):
        w.axes = {}
        while w.clock.vars["Hour"] < until:
            w.step(dt)
            yield

    def talk(name, *way):
        for p in way:
            yield from go(w, p, 30)
        yield from go(w, w.people[name])
        w.axes = {}
        w.press("Use")
        for _ in range(60):
            w.step(dt)
            yield
    yield from talk("Hedda", (800, 1000), (800, 600))
    yield from talk("Oskar", (800, 520), (1200, 460))
    yield from talk("Mirl", (1950, 460), (1950, 1240))
    yield from wait(7.05)
    yield from talk("Hedda", (1200, 1240), (1200, 780), (800, 780), (800, 600))
    yield from wait(8.02)
    yield from talk("Mirl", (800, 780), (1200, 780))


def picture(w, said):
    from PIL import Image, ImageDraw, ImageFont
    k, hour = .3, w.clock.vars["Hour"]
    im = Image.new("RGB", (630, 470), (104, 138, 92))
    d = ImageDraw.Draw(im)
    try:
        font = ImageFont.truetype("DejaVuSans.ttf", 13)
    except OSError:
        font = ImageFont.load_default()
    for road in ((0, 500, 2100, 620), (900, 500, 1100, 1400), (640, 980, 1450, 1080)):
        d.rectangle([c * k for c in road], fill=(176, 158, 124))
    for y in (40, 70):
        d.line((0, y * k, 630, y * k), fill=(70, 66, 70), width=2)
    for (name, (x0, y0, x1, y1)), roof in zip(HOUSES.items(), ((178, 84, 62), (86, 96, 122), (152, 104, 58), (94, 84, 84))):
        d.rectangle((x0 * k, y0 * k, x1 * k, y1 * k), fill=roof, outline=(50, 40, 40), width=2)
        d.line((x0 * k, (y0 + y1) / 2 * k, x1 * k, (y0 + y1) / 2 * k), fill=(50, 40, 40))
        d.text((x0 * k + 6, y0 * k + 5), name, fill=(255, 244, 220), font=font)
    d.ellipse((960 * k, 560 * k, 1040 * k, 640 * k), fill=(90, 130, 170), outline=(60, 60, 60), width=2)
    dark = max(0.0, min(.5, (7.2 - hour) * .32))
    im = Image.blend(im, Image.new("RGB", im.size, (28, 34, 74)), dark)
    d = ImageDraw.Draw(im)
    for o, c in zip([*w.people.values(), w.player], ((240, 200, 90), (120, 170, 230), (220, 120, 90), (250, 250, 250))):
        x, y, a = o.place.f["X"] * k, o.place.f["Y"] * k, math.radians(o.turn.f["Yaw"])
        d.ellipse((x - 9, y - 9, x + 9, y + 9), fill=c, outline=(20, 20, 20), width=2)
        d.line((x, y, x + 12 * math.cos(a), y + 12 * math.sin(a)), fill=(20, 20, 20), width=2)
        d.text((x + 11, y - 16), o.name, fill=(255, 255, 255), font=font, stroke_width=2, stroke_fill=(20, 20, 20))
    d.rectangle((0, 420, 630, 470), fill=(24, 22, 30))
    d.text((10, 426), f"{int(hour):02}:{int(hour % 1 * 60):02}   Coins {w.player.vars['Coins']}   Carries {w.player.vars['Carries'].replace('None', '-')}", fill=(240, 210, 130), font=font)
    d.text((10, 446), said, fill=(255, 255, 255), font=font)
    return im


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--gif")
    a.add_argument("--png", help="one picture of the moment when the bread is handed over")
    a.add_argument("--bundle", metavar="FILE", help="only write the village for the runtime in dc/")
    o = a.parse_args()
    if o.bundle:
        with open(o.bundle, "wb") as f:
            f.write(pack(build()))
        return
    w, frames, seen, said, since = build(), [], 0, "", 0
    for i, _ in enumerate(morning(w)):
        since += 1
        while len(w.vm.output) > seen:
            said, since = w.vm.output[seen], 0
            hour = w.clock.vars["Hour"]
            print(f"{int(hour):02}:{int(hour % 1 * 60):02}  {said}")
            seen += 1
            if o.png and seen == 2:
                picture(w, said).save(o.png)
        if o.gif and i % 10 == 0:
            frames.append(picture(w, said if since < 150 else ""))
    print(f"Coins: {w.player.vars['Coins']}, {w.vm.warnings or 'no warnings'}, missing: {w.vm.missing or 'nothing'}")
    if o.gif:
        frames = [f.quantize(64, dither=0) for f in frames]
        frames[0].save(o.gif, save_all=True, append_images=frames[1:], duration=80, loop=0)


if __name__ == "__main__":
    main()
