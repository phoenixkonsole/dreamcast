"""The language of logic.py: what it says, what it refuses, and that a Blueprint finds the C++ of its game in it. In Python and in C."""
import os
import sys

import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
from assembler import Maker, Memory  # noqa: E402
from blueprint import Loader  # noqa: E402
from bundle import Bundle  # noqa: E402
from logic import LogicError, Program, template  # noqa: E402
from machine import Machine, MachineError  # noqa: E402
from test_dc import host  # noqa: E402,F401
from world import World  # noqa: E402

PARM, OUT, RETURN = 0x80, 0x100, 0x400
TEXT = '''
Limit = 3
class Thing:
    Count = 0
    Names: list[name] = ["Brot", "Paket"]
    Lines: list[str] = ["Grün", "b"]
    To: Thing = None
    V = vector(1, 2, 3)
    def Add(self, a: int, b: float) -> float:
        s = 0.0
        for i in range(1, a):
            if i == 3 or (i > 5 and not i == 7):
                continue
            s += i * b
        return s
    def Late(self, n: int):
        for i in range(n):
            wait(1)
            self.Count += 1
            say("n " + i + " " + self.Names[i % 2])
        self.Names.append(name("Neu"))
class Better(Thing):
    Gone = 2
    def Add(self, a: int, b: float) -> float:
        x = super().Add(a, b) + (1 if self.Gone > 1 else 0.5)
        self.Gone = a
        return x + len(self.Names) + self.V.y
    def Go(self, o: Thing) -> bool:
        o.Count = 7
        t = o.Names
        o.Names.append("X")
        o.say(o.Lines[0] + str(o.Add(3, 1)))
        self.Late(2)
        for q in all_of(Thing):
            q.Count += 1
        return "X" in o.Names and "X" not in t and Better(o) is None and Limit == 3
    def Wait(self):
        wait(.5)
        say("half")
    def ReceiveTick(self, DeltaSeconds: float):
        if self.To:
            o = self.To
            self.To = None
            self.Wait()
            say("" + self.Add(9, 2) + " " + self.Go(o) + " " + self.Count + o.Count)
'''


def test_words_do_what_they_say(host):  # noqa: F811
    p = Program(TEXT)
    c = p.load()
    w = World(Machine(p.loader))
    a = w.spawn(c["Thing"], name="a")
    b = w.spawn(c["Better"], name="b", To=a)
    w.player = b
    data = Bundle(list(c.values())).write(w)
    assert w.vm.call(a, "Add", 9, 2.0) == 38        # 1 2 4 5 7
    for _ in range(40):
        w.step(.1)
    assert w.vm.output == ["Grün3.0", "43.0 true 18", "half", "n 0 Brot", "n 1 Paket"]
    assert b.vars["Count"] == 3 and b.vars["Names"] == ["Brot", "Paket", "Neu"] and a.vars["Names"] == ["Brot", "Paket", "X"]
    assert (w.vm.warnings, w.vm.missing) == ([], {})
    out = host(data, "play", "0.1 0 0 -1 -\n" * 40)
    assert [l.split(": ", 1)[1] for l in out if l.startswith("say")] == w.vm.output and out[-1] == "warnings 0 missing 0"


@pytest.mark.parametrize("line, why", [("x = {}", "Dict"), ("x = y", "not known"), ("self.No = 1", "no variable"), ("self.A = 'b'", "needed"), ("return 1", "no result"), ("break", "loop"), ("x = 1 < 2 < 3", "two things"), ("self.go(1)", "no function"),
                                       ("import os", "Import"), ("x = []", "kind"), ("say('a', 2)", "many"), ("self.F()", "missing"), ("x = len", "not known"), ("x = 'a' * 2", "added"), ("try:\n   pass\n  finally:\n   pass", "Try")])
def test_what_is_not_possible_is_said(line, why):
    with pytest.raises(LogicError, match="logic:5.*" + why):
        Program(f"class T:\n A = 1\n def F(self, a: int):\n  pass\n  {line}\n".replace("  pass\n  ", "  ", 1).replace(" def F", "\n def F", 1)).load()


@pytest.mark.parametrize("text", ["class", "class T:\n def f(self, a): pass", "x()", "class T:\n A: wrong = 1", "class T:\n def f(self) -> int:\n  wait(1)\n  return 1"])
def test_broken_files(text):
    with pytest.raises(LogicError):
        Program(text).load()


def game():
    """A Blueprint whose parent is a class of the program: calls two of its functions, reads a variable"""
    m = Maker(True)
    module = m.imp("Package", 0, "/Script/HeroGame")
    m.parent = own = m.imp("Class", module, "HeroCharacter")
    helper = m.imp("Class", module, "HeroTools")
    m.function("Go", [("x", "IntProperty", PARM), ("ReturnValue", "IntProperty", PARM | OUT | RETURN)], [
        ("Return", ("FinalFunction", m.imp("Function", own, "Strike"), [("CallMath", m.imp("Function", helper, "Twice"), [("LocalVariable", ("x", 2))])]))])
    head, rest = m.make()
    return Memory({"G/Content/T.uasset": head, "G/Content/T.uexp": rest})


HERO = '''
@native
class HeroTools:
    def Twice(self, a: int) -> int:
        return a * 2
@native
class HeroCharacter(Character):
    Power = 5
    def Strike(self, a: int) -> int:
        self.Power += 1
        return a + self.Power
'''


def test_the_program_of_a_game_written_again(host):  # noqa: F811
    loader = Loader(game())
    c = loader.load("G/Content/T.uasset").classes["Test_C"]
    vm = Machine(loader)
    with pytest.raises(MachineError):
        vm.call(vm.new(c), "Go", 4)
    text = template(loader)
    assert "class HeroCharacter:" in text and "def Strike(self, a0: object)" in text and "class HeroTools:" in text and "def Twice(self, a0: int)" in text
    Program(text).load()                        # the file to fill in is already right
    loader, own = Loader(game()), Program(HERO).load()
    loader.supply(own)
    c = loader.load("G/Content/T.uasset").classes["Test_C"]
    vm = Machine(loader)
    o = vm.new(c)
    assert vm.call(o, "Go", 4) == 14 and vm.call(o, "Go", 4) == 15 and o.vars["Power"] == 7
    out = host(Bundle([*own.values(), c]).write(), "run", "Go 1 4\nGo 1 4")
    assert [l for l in out if l.startswith("result")] == ["result 14", "result 15"] and out[-1] == "warnings 0 missing 0"


def test_template_of_a_game_without_own_code():
    m = Maker(True)
    m.function("Go", [], [("Return", ("Nothing",))])
    head, rest = m.make()
    assert "@native" not in template(Loader(Memory({"G/Content/T.uasset": head, "G/Content/T.uexp": rest})))
