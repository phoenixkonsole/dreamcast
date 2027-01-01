"""The world, and the demo village as a whole. python -m pytest purereality/vm/tests"""
import os
import sys

import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.dirname(HERE), os.path.join(os.path.dirname(HERE), "..", "demo")]
import morgenau  # noqa: E402


def spot(o):
    return round(o.place.f["X"]), round(o.place.f["Y"])


@pytest.fixture(params=[True, False], ids=["new", "old"])
def w(request):
    return morgenau.build(request.param)


def test_daily_round(w):
    """Everybody is at the right place after an hour's time to walk there, also on the second day."""
    c = w.clock
    for day in (1, 2):
        for hour in (8, 10, 14, 17, 19, 21, 23.9):
            if day == 1 or hour < 15:
                while c.vars["Day"] < day or c.vars["Hour"] < hour:
                    w.step(0.1)
                for name, o in w.people.items():
                    p = morgenau.PEOPLE[name]
                    now = max(i for i, h in enumerate(p["Hours"]) if h <= hour)
                    if hour - p["Hours"][now] >= .2:
                        assert (day, hour, name, spot(o)) == (day, hour, name, p["Stops"][now])
    assert w.vm.warnings == [] and w.vm.missing == {}


def test_job_is_paid_once(w):
    for _ in morgenau.morning(w):
        pass
    assert w.player.vars["Coins"] == 3 and w.player.vars["Carries"].lower() == "none"
    assert [s.split()[0] for s in w.vm.output] == ["You", "Still", "Ssh.", "Rye,", "Horseshoes,"]


def test_walls_hold(w):
    w.player.place.f.update(X=800.0, Y=300.0)
    w.axes = {"MoveRight": -1.0}
    for _ in range(100):
        w.step(0.1)
    assert w.player.place.f["X"] >= 620 + w.player.radius       # the bakery
    w.axes = {"MoveRight": -1.0, "MoveForward": -1.0}
    before = w.player.place.f["Y"]
    w.step(0.1)
    assert w.player.place.f["Y"] > before                       # slides along it


def test_nobody_near(w):
    w.press("Use")
    assert w.vm.output == [] and w.vm.warnings == []


def test_speed_does_not_depend_on_steps():
    ends = []
    for dt in (1 / 60, 1 / 20):
        w = morgenau.build()
        w.axes = {"MoveForward": 1.0, "MoveRight": 1.0}
        for _ in range(round(1 / dt)):
            w.step(dt)
        ends.append((w.player.place.f["X"], w.player.place.f["Y"]))
    assert ends[0] == pytest.approx(ends[1], abs=.5) and ends[0][0] == pytest.approx(1000 + 420 * .7071, abs=.5)


def test_destroyed_actors_are_gone(w):
    w.destroy(w.people["Mirl"])
    w.step(0.1)
    assert w.people["Mirl"] not in w.actors
