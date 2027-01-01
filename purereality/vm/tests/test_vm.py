"""python -m pytest purereality/vm/tests   -- the packages are made here, no game needed"""
import os
import struct
import sys

import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.dirname(HERE), os.path.join(os.path.dirname(HERE), "..", "scan")]
from blueprint import Loader  # noqa: E402
from machine import Machine, MachineError, MissingNative  # noqa: E402
from assembler import Maker, Memory  # noqa: E402
from kismet import decode  # noqa: E402
from pak import PakError  # noqa: E402
from values import Struct, f32, i32  # noqa: E402

P = struct.pack


def start(m, **options):
    head, rest = m.make()
    loader = Loader(Memory({"G/Content/T.uasset": head, "G/Content/T.uexp": rest} if m.new else {"G/Content/T.uasset": head + rest}))
    c = loader.load("G/Content/T.uasset").classes["Test_C"]
    assert loader.notes == []
    vm = Machine(loader, **options)
    return vm, vm.new(c)


L = lambda name, f: ("LocalVariable", (name, f))            # noqa: E731
I = lambda name: ("InstanceVariable", (name, 1))            # noqa: E731,E741
PARM, OUT, RETURN = 0x80, 0x180, 0x580
both = pytest.mark.parametrize("new", [True, False])


@both
def test_loop_and_result(new):
    """Sum of 1 to n, with a backward jump, as the loop macros of the editor make it."""
    m, f = Maker(new), 2
    add, more = m.native("KismetMathLibrary", "Add_IntInt"), m.native("KismetMathLibrary", "LessEqual_IntInt")
    m.function("Sum", [("n", "IntProperty", PARM), ("ReturnValue", "IntProperty", RETURN)], [
        ("Let", ("i", f), L("i", f), ("IntOne",)),
        "again", ("LetBool", L("go", f), ("CallMath", more, [L("i", f), L("n", f)])),
        ("JumpIfNot", "end", L("go", f)),
        ("Let", ("ReturnValue", f), L("ReturnValue", f), ("CallMath", add, [L("ReturnValue", f), L("i", f)])),
        ("Let", ("i", f), L("i", f), ("CallMath", add, [L("i", f), ("IntOne",)])),
        ("Jump", "again"), "end", ("Return", L("ReturnValue", f))], [("i", "IntProperty"), ("go", "BoolProperty")])
    vm, o = start(m)
    assert [vm.call(o, "Sum", n) for n in (0, 1, 10, 1000)] == [0, 1, 55, 500500]


@both
def test_flow_stack(new):
    """Sequence nodes push where to go on; at the end of the stack the function is over."""
    m = Maker(new)
    m.variables = [("log", "StrProperty")]
    join = m.native("KismetStringLibrary", "Concat_StrStr")

    def add(s):
        return "Let", ("log", 1), I("log"), ("CallMath", join, [I("log"), ("StringConst", s)])
    m.function("Go", [("skip", "BoolProperty", PARM)], [
        ("PushExecutionFlow", "two"), ("PopExecutionFlowIfNot", L("skip", 2)), add("a"), ("PopExecutionFlow",), "two", add("b"), ("PopExecutionFlow",), add("never")])
    vm, o = start(m)
    vm.call(o, "Go", True)
    vm.call(o, "Go", False)
    assert o.vars["log"] == "abb"


@both
def test_out_parameters_and_structures(new):
    m = Maker(new)
    f = m.function("Split", [("v", "StructProperty:Vector", PARM), ("x", "FloatProperty", OUT)], [
        ("Let", ("x", 2), ("LocalOutVariable", ("x", 2)), ("StructMemberContext", ("X", 0), L("v", 2)) if new else L("v", 2)), ("Return", ("Nothing",))])
    m.function("Go", [("ReturnValue", "FloatProperty", RETURN)], [
        ("LocalFinalFunction", f, [("VectorConst", 1.5, 2.5, 3.5), L("ReturnValue", 3)]), ("Return", L("ReturnValue", 3))])
    vm, o = start(m)
    assert vm.call(o, "Go") == (1.5 if new else Struct("Vector", {"X": 1.5, "Y": 2.5, "Z": 3.5}))


@both
def test_copies_not_references(new):
    m = Maker(new)
    m.variables = [("a", "StructProperty:Vector"), ("b", "StructProperty:Vector")]
    m.function("Go", [], [("Let", ("a", 1), I("a"), ("VectorConst", 1.0, 2.0, 3.0)), ("Let", ("b", 1), I("b"), I("a")), ("Return", ("Nothing",))])
    vm, o = start(m)
    vm.call(o, "Go")
    o.vars["a"].f["X"] = 9.0
    assert o.vars["b"].f == {"X": 1.0, "Y": 2.0, "Z": 3.0}


@both
def test_delay_goes_on_in_the_event_graph(new):
    """An event starts the graph, Delay waits, the graph goes on at the place given in the structure."""
    m = Maker(new)
    m.variables = [("n", "IntProperty")]
    delay, info, add = m.native("KismetSystemLibrary", "Delay"), m.struct("LatentActionInfo"), m.native("KismetMathLibrary", "Add_IntInt")
    say = m.native("KismetSystemLibrary", "PrintString")
    wait = ("CallMath", delay, [("Self",), ("FloatConst", 2.0), ("StructConst", info, 32, [("SkipOffsetConst", "after"), ("IntConst", 77), ("NameConst", "ExecuteUbergraph_Test"), ("Self",)])])
    m.function("ExecuteUbergraph_Test", [("EntryPoint", "IntProperty", PARM)], [
        ("ComputedJump", L("EntryPoint", 2)), "begin", ("Let", ("kept", 2), L("kept", 2), ("IntConst", 40)), wait, wait, ("Return", ("Nothing",)),
        "after", ("Let", ("n", 1), I("n"), ("CallMath", add, [L("kept", 2), ("IntConst", 2)])), ("CallMath", say, [("Self",), ("StringConst", "done")]), ("Return", ("Nothing",))],
        [("kept", "IntProperty")])
    m.function("ReceiveBeginPlay", [], [("LocalFinalFunction", 2, [("IntConst", 10 if new else 10)]), ("Return", ("Nothing",))])
    vm, o = start(m)
    assert 10 in o.cls.find("ExecuteUbergraph_Test").ops
    vm.call(o, "ReceiveBeginPlay")
    vm.advance(1.9)
    assert (o.vars["n"], vm.output) == (0, [])
    vm.advance(0.2)
    assert (o.vars["n"], vm.output) == (42, ["done"])


@both
def test_timer_and_listeners(new):
    m = Maker(new)
    m.variables = [("n", "IntProperty"), ("event", "MulticastInlineDelegateProperty")]
    add, timer = m.native("KismetMathLibrary", "Add_IntInt"), m.native("KismetSystemLibrary", "K2_SetTimer")
    m.function("Tick", [("by", "IntProperty", PARM)], [("Let", ("n", 1), I("n"), ("CallMath", add, [I("n"), L("by", 2)])), ("Return", ("Nothing",))])
    m.function("Fire", [], [("CallMulticastDelegate", 0, [I("event"), ("IntConst", 5)]), ("Return", ("Nothing",))])
    m.function("Go", [], [("AddMulticastDelegate", I("event"), ("InstanceDelegate", "Tick")), ("AddMulticastDelegate", I("event"), ("InstanceDelegate", "Tick")),
                          ("CallMath", timer, [("Self",), ("NameConst", "Fire"), ("FloatConst", 0.5), ("True",)]), ("Return", ("Nothing",))])
    vm, o = start(m)
    vm.call(o, "Go")
    vm.advance(1.6)
    assert o.vars["n"] == 15                    # added twice, still listens once


@both
def test_start_values_and_arrays(new):
    m = Maker(new)
    m.variables = [("life", "IntProperty"), ("list", "ArrayProperty"), ("on", "BoolProperty")]
    m.default("life", "IntProperty", P("<i", 70))
    m.default("on", "BoolProperty", b"", b"\1")
    m.default("list", "ArrayProperty", P("<iii", 2, 4, 5), m.n("IntProperty"))
    put = m.native("KismetArrayLibrary", "Array_Add")
    m.function("Go", [("ReturnValue", "IntProperty", RETURN)], [("Let", ("ReturnValue", 2), L("ReturnValue", 2), ("FinalFunction", put, [I("list"), I("life")])), ("Return", L("ReturnValue", 2))])
    vm, o = start(m)
    other = vm.new(o.cls)
    assert (vm.call(o, "Go"), o.vars["list"], o.vars["on"], other.vars["list"]) == (2, [4, 5, 70], True, [4, 5])


@both
def test_casts_and_nothing(new):
    m = Maker(new)
    actor, pawn = m.imp("Class", m.engine, "Actor"), m.imp("Class", m.engine, "Pawn")
    m.variables = [("a", "ObjectProperty"), ("b", "ObjectProperty"), ("n", "IntProperty")]
    m.function("Go", [], [("LetObj", I("a"), ("DynamicCast", actor, ("Self",))), ("LetObj", I("b"), ("DynamicCast", pawn, ("Self",))),
                          ("Let", ("n", 1), I("n"), ("IntConst", 3)), ("Let", ("n", 1), I("n"), ("Context", I("b"), 0, None, I("n"))), ("Return", ("Nothing",))])
    vm, o = start(m)
    vm.call(o, "Go")
    assert o.vars["a"] is o and o.vars["b"] is None and o.vars["n"] == 0 and len(vm.warnings) == 1


@both
def test_call_of_the_parent(new):
    """The engine's own version of an event, not again the one that replaces it."""
    m = Maker(new)
    m.function("ReceiveBeginPlay", [], [("FinalFunction", m.native("Actor", "ReceiveBeginPlay"), []), ("Return", ("Nothing",))])
    vm, o = start(m)
    vm.call(o, "ReceiveBeginPlay")
    assert vm.steps == 2


def test_missing_and_endless():
    m = Maker()
    m.function("Far", [], [("CallMath", m.native("GameLibrary", "Secret"), []), ("Return", ("Nothing",))])
    m.function("Round", [], ["a", ("Jump", "a")])
    m.function("Deep", [], [("VirtualFunction", "Deep", []), ("Return", ("Nothing",))])
    vm, o = start(m, limit=1000)
    with pytest.raises(MissingNative, match="Secret"):
        vm.call(o, "Far")
    with pytest.raises(MachineError, match="endless"):
        vm.call(o, "Round")
    with pytest.raises(MachineError, match="deep"):
        vm.call(o, "Deep")
    vm.strict = False
    vm.call(o, "Far")
    assert list(vm.missing.values()) == [2]


def test_wrong_code_is_noticed():
    class Names:
        names, imports, exports = ["None"], [], []
    good = b"\x04\x1d\x05\0\0\0\x53"
    assert len(decode(Names, good, 7, "object")) == 2
    for code, memory in ((good, 8), (b"\x04\x1d\x05\0", 4), (b"\xfe\x53", 2), (b"\x04" * 500, 500)):
        with pytest.raises(PakError):
            decode(Names, code, memory, "object")


def test_numbers():
    from natives import NATIVES
    from values import Cell

    def do(name, *a):
        return NATIVES[name](None, None, *[Cell([x], 0) for x in a])
    assert do("Add_IntInt", 2 ** 31 - 1, 1) == -2 ** 31 == i32(2 ** 31)
    assert [do("Divide_IntInt", a, b) for a, b in ((7, 2), (-7, 2), (7, -2), (0, 5), (1, 0))] == [3, -3, -3, 0, 0]
    assert [do("Percent_IntInt", a, b) for a, b in ((7, 3), (-7, 3), (7, 0))] == [1, -1, 0]
    assert do("Add_FloatFloat", 0.1, 0.2) == f32(0.1 + 0.2) and do("Divide_FloatFloat", 1.0, 0.0) == 0
    assert do("Conv_FloatToString", 1.0) == "1.0" and do("Conv_BoolToString", True) == "true"
    assert do("MapRangeUnclamped", 5.0, 0.0, 10.0, 0.0, 100.0) == 50 and do("MapRangeClamped", 50.0, 0.0, 10.0, 1.0, 0.0) == 0


def test_a_class_with_values_of_its_own_before_its_variables():
    """Since 4.26 a class can begin with values such as the one that builds its parts. The variables come after them"""
    m = Maker(True)
    m.variables.append(("Power", "IntProperty"))
    m.before = lambda: m.n("bTall") + m.n("BoolProperty") + P("<iiBB", 0, 0, 1, 0)
    for n in ("bTall", "BoolProperty"):
        m.n(n)
    head, rest = m.make()
    c = Loader(Memory({"G/Content/T.uasset": head, "G/Content/T.uexp": rest})).load("G/Content/T.uasset").classes["Test_C"]
    assert list(c.variables) == ["Power"] and c.variables["Power"].kind == "IntProperty"
