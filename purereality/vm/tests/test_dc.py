"""The runtime in C against the interpreter in Python: the same programs, the same answers. Needs a C compiler."""
import inspect
import math
import os
import random
import re
import shutil
import struct
import subprocess
import sys

import numpy as np
import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE), os.path.join(os.path.dirname(HERE), "..", "demo")]
import alltag  # noqa: E402
import morgenau  # noqa: E402
import test_vm as T  # noqa: E402
from assembler import Maker  # noqa: E402
from bundle import Bundle  # noqa: E402
from values import Struct, copy  # noqa: E402

pytestmark = pytest.mark.skipif(not shutil.which("cc"), reason="no C compiler")
DC = os.path.join(HERE, "..", "..", "dc")


@pytest.fixture(scope="session")
def host(tmp_path_factory):
    exe = tmp_path_factory.mktemp("host") / "host"
    subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", f"{DC}/pr.c", f"{DC}/host.c", "-lm", "-o", exe], check=True)

    def go(data, mode, script, ok=True, land=None):
        (exe.parent / "f").write_bytes(data)
        (exe.parent / "s").write_text(script)
        if land:
            (exe.parent / "g").write_bytes(land)
        r = subprocess.run([exe, exe.parent / "f", mode, exe.parent / "s"] + [exe.parent / "g"] * bool(land), capture_output=True, encoding="latin-1", timeout=50, env={"ASAN_OPTIONS": "detect_leaks=0"})
        assert "Sanitizer" not in r.stderr and "runtime error" not in r.stderr, r.stderr[-1500:]
        if ok:
            assert r.returncode == 0, r.stdout[-800:] + r.stderr[-800:]
        return r.stdout.splitlines()
    return go


def show(v):
    if isinstance(v, Struct) and v.kind in ("Vector", "Rotator"):
        return "(" + " ".join(f"{x:g}" for x in v.f.values()) + ")"
    if isinstance(v, list):
        return "[" + " ".join(map(show, v)) + "]"
    return f"{v:.6g}" if isinstance(v, float) else str(int(v)) if isinstance(v, (bool, int)) else str(v)


NUMBER = re.compile(r"-?\d+\.?\d*(?:e[-+]?\d+)?")


def alike(a, b):
    x, y = [float(v) for v in NUMBER.findall(a)], [float(v) for v in NUMBER.findall(b)]
    return NUMBER.sub("#", a) == NUMBER.sub("#", b) and all(math.isclose(p, q, rel_tol=1e-5, abs_tol=1e-4) for p, q in zip(x, y))


def check(host, vm, o, log, results):
    out = host(Bundle([o.cls]).write(), "run", "\n".join(log))
    got = [l[7:] for l in out if l.startswith("result ")]
    for g, r in zip(got, results, strict=True):
        assert r is None or alike(g, show(r)), (g, show(r))
    seen = {l.split(" ")[1].lower(): l.split(" ", 2)[2] for l in out if l.startswith("var ")}
    for k, v in getattr(vm, "after", o.vars).items():
        if isinstance(v, (int, float, str, Struct)) or isinstance(v, list) and all(isinstance(x, (int, float, str)) for x in v):
            assert alike(seen[k.lower()], show(v)), (k, seen[k.lower()], show(v))


SAME = [n for n, f in inspect.getmembers(T, inspect.isfunction) if n.startswith("test_") and "new" in inspect.signature(f).parameters]


@pytest.mark.parametrize("new", [True, False])
@pytest.mark.parametrize("name", SAME)
def test_the_same_programs(name, new, host, monkeypatch):
    """Every program of test_vm.py once more, in C."""
    kept, log, results, original = [], [], [], T.start

    def start(m, **options):
        vm, o = original(m, **options)
        call, advance = vm.call, vm.advance

        def record(me, function, *args):
            if vm.inside:
                return call(me, function, *args)
            assert me is o
            log.append(" ".join(map(str, [function, len(args), *map(int, args)])))
            vm.inside = True
            results.append(call(me, function, *args))
            vm.inside = False
            vm.after = copy(me.vars)            # the test may change them itself later
            return results[-1]

        def wait(s):
            log.append(f"wait {s}")
            vm.inside = True
            advance(s)
            vm.after = copy(o.vars)
            vm.inside = False
        vm.after, vm.inside, vm.call, vm.advance = o.vars, False, record, wait
        kept.append((vm, o))
        return vm, o
    monkeypatch.setattr(T, "start", start)
    getattr(T, name)(new)
    assert kept
    check(host, *kept[-1], log, results)


INTS = "Add_IntInt Subtract_IntInt Multiply_IntInt Divide_IntInt Percent_IntInt Min Max".split()
INT_TESTS = "Less_IntInt Greater_IntInt LessEqual_IntInt GreaterEqual_IntInt EqualEqual_IntInt NotEqual_IntInt".split()
FLOATS = "Add_FloatFloat Subtract_FloatFloat Multiply_FloatFloat Divide_FloatFloat FMin FMax".split()
FLOAT_TESTS = "Less_FloatFloat Greater_FloatFloat LessEqual_FloatFloat GreaterEqual_FloatFloat EqualEqual_FloatFloat NotEqual_FloatFloat".split()
ONE, WHOLE = "Abs Sin Cos Sqrt".split(), "FFloor FCeil FTrunc Round".split()


def test_numbers(host):
    m, f = Maker(), 2

    def lib(n, *a):
        return "CallMath", m.native("KismetMathLibrary", n), list(a)
    x, y = [("LocalVariable", (n, f)) for n in "xy"]
    fx, fy = [lib("Multiply_FloatFloat", lib("Conv_IntToFloat", v), ("FloatConst", 0.125)) for v in (x, y)]
    kinds = [(INTS, "IntProperty", (x, y)), (INT_TESTS, "BoolProperty", (x, y)), (FLOATS, "FloatProperty", (fx, fy)), (FLOAT_TESTS, "BoolProperty", (fx, fy)), (ONE, "FloatProperty", (fx,)), (WHOLE, "IntProperty", (fx,)),
             (["FClamp", "Lerp"], "FloatProperty", (fx, fy, ("FloatConst", 40.0))), (["Clamp"], "IntProperty", (x, ("IntConst", -9), y))]
    body = []
    for names, kind, args in kinds:
        for n in names:
            m.variables.append((n + "_", kind))
            body.append(("LetBool" if kind[0] == "B" else "Let", *([] if kind[0] == "B" else [(n + "_", 1)]), ("InstanceVariable", (n + "_", 1)), lib(n, *args)))
    m.function("Go", [("x", "IntProperty", T.PARM), ("y", "IntProperty", T.PARM)], [*body, ("Return", ("Nothing",))])
    rnd = random.Random(1)
    pairs = [(rnd.randint(-900, 900), rnd.randint(-60, 60)) for _ in range(40)] + [(0, 0), (7, 0), (-7, 2), (7, -2), (-2**31, -1), (2**31 - 1, 2), (-4, 8), (4, 4), (12, 4), (-12, 4)]
    for a, b in pairs:
        vm, o = T.start(m) if (a, b) == pairs[0] else (vm, vm.new(o.cls))        # noqa: F821
        vm.call(o, "Go", a, b)
        vm.after = o.vars
        check(host, vm, o, [f"Go 2 {a} {b}"], [None])


def together(host, w, data, play, land=None):
    """Plays here and there: the same words at the same moment and everybody at the same place."""
    script, places, words = [], [], []
    w.vm.output.clear()
    step, press, pressed, count = w.step, w.press, [], [0]

    def one(dt):
        script.append(f"{dt} {w.axes.get('MoveForward', 0.0)} {w.axes.get('MoveRight', 0.0)} {w.axes.get('Hold', -1.0)} {','.join(pressed) or '-'}")
        pressed.clear()
        step(dt)
        heard()
        count[0] += 1
        if count[0] % 30 == 0:
            places.append([v for o in w.actors for v in (o.place.f["X"], o.place.f["Y"], o.turn.f["Yaw"])])

    def use(action):
        press(action)
        pressed.append(action)
        heard()

    def heard():
        words.extend((count[0], s) for s in w.vm.output[len(words):])
    w.step, w.press = one, use
    play()
    one(1 / 30)                                 # what was pressed last is told with the next step
    out = host(data, "play", "\n".join(script), land=land)
    assert [(int(a), b) for a, b in (re.match(r"say (\d+) [^:]*: (.*)", l).groups() for l in out if l.startswith("say"))] == words
    got = [[float(v) for v in l.split()[2:]] for l in out if l.startswith("at ")]
    assert len(got) == len(places)
    far = max(abs((p - q + 180) % 360 - 180 if i % 3 == 2 else p - q) for a, b in zip(got, places) for i, (p, q) in enumerate(zip(a, b)) if abs(q) < 1e5)
    assert far < 0.5
    assert out[-1] == "warnings 0 missing 0"
    return words, places


def test_village(host):
    """A whole morning"""
    w = morgenau.build()
    _, places = together(host, w, morgenau.pack(w), lambda: list(morgenau.morning(w)))
    assert len(places) > 100


def land():
    """Hills, kerbs, a wall with a gap and a bench"""
    y, x = np.mgrid[:120, :120]
    h = (np.sin(x / 17) * 60 + y).astype(np.int16)
    h[40:43] += 20
    h[:, 80] = -32768
    h[55:62, 80] = h[55:62, 79]
    h[60:62, 50:54] = -32767
    return h, (-3000.0, -3000.0), 50.0


@pytest.mark.parametrize("scene", [False, True])
def test_everyday_life_on_a_converted_ground(host, scene):
    """Everything there is to do in demo/alltag.prl, here and in C"""
    h, low, cell = land()
    w = alltag.build(h, low, cell, (0.0, 0.0, 0.0), 2, scene)
    data, me = alltag.pack(w), w.player.vars
    if scene:                                   # the world begins with its own film
        w.begin(w.player)

    def day():
        if scene:
            alltag.rest(w, 9.5)
            assert not me["Scene"] and len(w.vm.output) == 2
        seen = [what for what in alltag.day(w)]
        assert len(seen) == 9
        assert dict(zip(me["Bag"], me["Counts"])) == {"Foto": 1, "Tee": 1, "Knopf": 1, "Apfel": 1} and me["Coins"] == 3
        assert me["Skill"] == 2 and not me["Foe"] and me["Strength"] > 60 and w.vm.sounds.count("Treffer") > 5
    words, places = together(host, w, data, day, struct.pack("<iifff", h.shape[1], h.shape[0], *low, cell) + h.tobytes())
    assert len(words) >= 14 and len(places) > 30
    for o in [w.player, *w.people.values()]:
        assert o.place.f["Z"] == w.ground(o.place.f["X"], o.place.f["Y"]) > -32767
    w.clock.vars["Hour"] = 23.99               # and tomorrow the same again
    while w.clock.vars["Day"] < 2:
        w.step(1 / 30)
    w.step(1 / 30)
    assert w.people["Juri"].vars["Gives"] == "Paket" and w.people["Frau Okafor"].vars["Wants"] == "Paket"


def test_losing_and_being_too_slow():
    """Without doing anything the fight is lost and the crates fall. Nobody is stuck afterwards."""
    h, low, cell = land()
    w = alltag.build(h, low, cell, (0.0, 0.0, 0.0), 2)
    me = w.player.vars
    assert alltag.visit(w, "Tomas")
    alltag.rest(w, 3)
    assert me["Foe"]
    alltag.rest(w, 90)
    assert not me["Foe"] and me["Health"] == 100 and me["Act"] == "None" and "Nicht schlimm" in w.vm.output[-1]
    w.clock.vars["Hour"] = 7.5
    assert alltag.visit(w, "Lena")
    alltag.rest(w, 9)
    assert not me["Quick"] and not me["Partner"] and "Apfel" not in me["Bag"]
    assert not w.vm.warnings and not w.vm.missing


def test_damaged_files(host):
    """Cut off: an error, no crash."""
    data = morgenau.pack(morgenau.build())
    rnd = random.Random(2)
    for n in [0, 3, 6, len(data) - 1] + [rnd.randrange(len(data)) for _ in range(25)]:
        assert host(data[:n], "play", "0.1 0 0 0", ok=False)[-1].startswith("error")
