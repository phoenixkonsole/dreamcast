import os
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, dullsville, image, spaltzeit, stuntrally, torcs  # noqa: E402


@pytest.mark.parametrize("game, name, file", [(dullsville, "DullsvilleDrift", "TEX.BIN"), (spaltzeit, "Spaltzeit", "CREDITS.TXT"),
                                              (stuntrally, "StuntRally", "T00.TRK"), (torcs, "TORCS", "TEXTS.BIN")])
def test_disc(tmp_path, game, name, file):
    seen = []
    made = game.build("", str(tmp_path), ["cdi", "gdi"], progress=lambda p, t: seen.append(p))
    assert made == [str(tmp_path / (name + "_GDI") / "disc.gdi"), str(tmp_path / (name + ".cdi"))]
    assert seen == sorted(seen) and seen[-1] == 1
    files = read_iso((tmp_path / (name + "_GDI") / "track03.iso").read_bytes(), image.GD_START)
    folder = os.path.join(build.RESOURCES, game.__name__.rsplit(".", 1)[-1])
    with open(os.path.join(folder, file), "rb") as f:
        assert files[file][1] == f.read()
    assert set(files) == set(os.listdir(folder)) - {"IP.BIN"} | {"DCFILES.IDX"}
    with pytest.raises(build.Cancelled):
        game.build("", str(tmp_path), cancelled=lambda: True)
