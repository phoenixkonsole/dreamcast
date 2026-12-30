"""python -m pytest purereality/vm/tests   -- the packages are made here, no game needed"""
import os
import struct
import sys

import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.dirname(HERE), os.path.join(os.path.dirname(HERE), "..", "scan")]
from blueprint import Loader  # noqa: E402
from machine import Machine, MachineError, MissingNative  # noqa: E402
from kismet import OPS, decode  # noqa: E402
from pak import PakError  # noqa: E402
from values import Struct, f32, i32  # noqa: E402

P, CODES = struct.pack, {name: code for code, (name, _) in OPS.items()}
ENGINE = "/Script/Engine"


class Maker:
    """Writes a package with one Blueprint class, new (4.25 and later) or old form. Code: see asm()."""

    def __init__(self, new=True, parent="Actor"):
        self.new, self.names, self.imports, self.functions, self.variables = new, ["None"], [], [], []
        self.defaults = b""
        self.core = self.imp("Package", 0, "/Script/CoreUObject")
        self.engine = self.imp("Package", 0, ENGINE)
        self.parent = self.imp("Class", self.engine, parent)
        self.kinds = {}

    def n(self, s):
        if s not in self.names:
            self.names.append(s)
        return P("<ii", self.names.index(s), 0)

    def imp(self, kind, outer, name):
        row = (kind, outer, name)
        if row not in self.imports:
            self.imports.append(row)
            self.n(kind), self.n(name), self.n("/Script/CoreUObject")
        return -self.imports.index(row) - 1

    def kind(self, name):
        return self.imp("Class", self.core, name)

    def native(self, cls, name):
        return self.imp("Function", self.imp("Class", self.engine, cls), name)

    def struct(self, name):
        return self.imp("ScriptStruct", self.core, name)

    def function(self, name, params=(), code=(), local=()):
        """params: (name, kind, flags), code: list of statements, or labels (strings)"""
        self.functions.append((name, list(params) + [(n, k, 0) for n, k in local], code))
        return len(self.functions) + 1          # its number in the package: the class is 1

    def default(self, name, kind, data, detail=b""):
        self.defaults += self.n(name) + self.n(kind) + P("<ii", len(data), 0) + detail + b"\0" + data

    # -- code: ("Name", argument, ...); variables as ("name", owner); jumps as label
    def var(self, name, owner):
        self.n(name)
        if self.new:
            return P("<i", 1) + self.n(name) + P("<i", owner), 8
        return P("<i", self.places[(owner, name)]), 8

    def asm(self, op, labels):
        code = CODES[op[0]]
        out, mem = P("<B", code), 1
        args = list(op[1:])
        for form in OPS[code][1]:
            if form == "*":
                for o in args.pop(0):
                    b, m = self.asm(o, labels)
                    out, mem = out + b, mem + m
                from kismet import ENDS
                out, mem = out + P("<B", CODES[ENDS.get(op[0], "EndFunctionParms")]), mem + 1
                continue
            a = args.pop(0)
            if form == "e":
                b, m = self.asm(a, labels)
            elif form == "p":
                b, m = self.var(*a) if a else ((bytes(8), 8) if self.new else (bytes(4), 8))
            elif form == "o":
                b, m = P("<i", a), 8
            elif form == "n":
                b, m = self.n(a), 12
            elif form == "s":
                b = a.encode("latin-1") + b"\0"
                m = len(b)
            elif form == "w":
                b = (a + "\0").encode("utf-16-le")
                m = len(b)
            elif form == "c":                   # index, [(value, result)], default
                raise AssertionError("SwitchValue: written by hand")
            else:
                b = P("<" + {"i": "i", "h": "H", "b": "B", "f": "f", "q": "q", "Q": "Q", "j": "I"}[form], labels.get(a, 0) if form == "j" else a)
                m = len(b)
            out, mem = out + b, mem + m
        return out, mem

    def assemble(self, code):
        labels = {}
        for _ in range(2):
            out, mem = b"", 0
            for op in code:
                if isinstance(op, str):
                    labels[op] = mem
                else:
                    b, m = self.asm(op, labels)
                    out, mem = out + b, mem + m
        return out + b"\x53", mem + 1

    def field(self, name, kind, flags):
        out = self.n(kind) + self.n(name) + P("<IiiQ", 0, 1, 4, flags) + bytes(2) + self.n("None") + b"\0"
        k = kind.split(":")[0]
        return out + (bytes(6) if k == "BoolProperty" else bytes(4) if k in ("ObjectProperty", "DelegateProperty", "MulticastInlineDelegateProperty") else self.field(name, "IntProperty", 0) if k == "ArrayProperty" else b"")

    def field_(self, name, kind, flags):
        if ":" in kind:
            k, detail = kind.split(":")
            return self.n(k) + self.n(name) + P("<IiiQ", 0, 1, 4, flags) + bytes(2) + self.n("None") + b"\0" + P("<i", self.struct(detail))
        return self.field(name, kind, flags)

    def make(self):
        for k in ("BlueprintGeneratedClass", "Function"):
            self.kind(k)
        rows = [("Test_C", self.kind("BlueprintGeneratedClass"), 0, self.parent)] + [(f[0], self.kind("Function"), 1, 0) for f in self.functions]
        rows.append(("Default__Test_C", 1, 0, 0))
        self.places = {}
        owners = [(1, [(n, k, 0) for n, k in self.variables])] + [(i + 2, f[1]) for i, f in enumerate(self.functions)]
        if not self.new:
            for owner, variables in owners:
                for name, kind, _ in variables:
                    rows.append((name, self.kind(kind.split(":")[0]), owner, 0))
                    self.places[(owner, name)] = len(rows)
        for r in rows:
            self.n(r[0])
        none, bodies = self.n("None"), []
        for owner, variables in owners:
            body = none + bytes(4)
            if self.new:
                body += P("<ii", self.parent if owner == 1 else 0, 0) + P("<i", len(variables)) + b"".join(self.field_(*v) for v in variables)
            else:                               # a chain, as up to 4.1x
                body += P("<iii", 0, self.parent if owner == 1 else 0, self.places[(owner, variables[0][0])] if variables else 0)
            if owner > 1:
                code, mem = self.assemble(self.functions[owner - 2][2])
                body += P("<ii", mem, len(code)) + code + bytes(12)
            bodies.append(body)
        bodies.append(self.defaults + none + bytes(4))
        if not self.new:
            for owner, variables in owners:
                for i, (name, kind, flags) in enumerate(variables):
                    after = self.places[(owner, variables[i + 1][0])] if i + 1 < len(variables) else 0
                    bodies.append(none + bytes(4) + P("<iiQ", after, 1, flags) + none + (P("<i", self.struct(kind.split(":")[1])) if ":" in kind else b""))
        name_part = b"".join(P("<i", len(s) + 1) + s.encode() + bytes(5) for s in self.names)
        import_part = b"".join(self.n("/Script/CoreUObject") + self.n(k) + P("<i", o) + self.n(s) for k, o, s in self.imports)
        total = 73 + len(name_part) + len(import_part) + 104 * len(rows)
        head = P("<IiiiiiI", 0x9E2A83C1, -7, 0, 0, 0, 0, total) + P("<i", 5) + b"None\0" + P("<Iii", 0x80000000, len(self.names), 73) + bytes(8)
        head += P("<iiii", len(rows), total - 104 * len(rows), len(self.imports), 73 + len(name_part))
        table, at = b"", total
        for (name, kind, outer, parent), b in zip(rows, bodies):
            table += P("<iiii", kind, parent, 0, outer) + self.n(name) + P("<Iqq", 0, len(b), at) + bytes(60)
            at += len(b)
        head += name_part + import_part + table
        assert len(head) == total
        return head, b"".join(bodies)


class Memory:
    def __init__(self, files):
        self.entries = files

    def read(self, name):
        return self.entries[name]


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
