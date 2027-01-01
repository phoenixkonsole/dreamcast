"""The driving model on the computer that builds it; the numbers were measured in the running demo."""
import os
import shutil
import subprocess

import numpy as np
import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
CC = shutil.which("gcc") or shutil.which("cc")
pytestmark = pytest.mark.skipif(not CC, reason="no C compiler")


@pytest.fixture(scope="module")
def drive(tmp_path_factory):
    out = str(tmp_path_factory.mktemp("drive") / "drive")
    subprocess.run([CC, "-O1", "-Wall", "-Werror", "-I", f"{HERE}/../game", "-o", out, f"{HERE}/drive_host.c", f"{HERE}/../game/car.c", "-lm"], check=True)

    def run(*parts):
        """parts: steps of 1/60 s, steer, gas, brake, gear R, what (1 dash, 2 drift, 4 the gear goes to D in the first step)"""
        text = "".join(f"{s} {g} {b} {r} {w if i == 0 else 0}\n" for n, s, g, b, r, w in parts for i in range(n))
        return np.array([line.split()[:3] for line in subprocess.run([out], input=text, capture_output=True, text=True, check=True).stdout.splitlines()], float)
    return run


def test_top_speed(drive):
    v = drive((1500, 0, 1, 0, 0, 0))[:, 0]
    assert v[-1] * 60 * .36 == pytest.approx(183, abs=3)
    assert (np.diff(v) > -1e-4).all()


def test_dash_is_faster_and_ends(drive):
    plain, dash = drive((200, 0, 1, 0, 0, 0))[:, 0], drive((200, 0, 1, 0, 0, 1))[:, 0]
    assert dash[60] > plain[60] * 1.3
    assert dash[84:].max() < 8.6


def test_brake_stops(drive):
    v = drive((600, 0, 1, 0, 0, 0), (200, 0, 0, 1, 0, 0))[:, 0]
    assert v[600] > 6 and abs(v[-1]) < .05


def test_turns_both_ways_alike(drive):
    left, right = (drive((300, 0, 1, 0, 0, 0), (60, s, 1, 0, 0, 0)) for s in (-1, 1))
    assert abs(left[-1, 1]) > .3
    assert left[-1, 1] == pytest.approx(-right[-1, 1], abs=1e-3)


def test_backwards(drive):
    assert drive((200, 0, 1, 0, 1, 0))[-1, 0] < -1
