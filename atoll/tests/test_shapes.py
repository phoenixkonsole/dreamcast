"""Pictures and shapes for the demo mode. (c) 2026 Pascal Papara. GPL v3."""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).parents[1] / "tools"))
from atoll import shapes, small


def test_picture_keeps_colour_under_gloss():
    im = Image.new("RGBA", (128, 128), (200, 100, 50, 2))       # the fourth is how much it shines
    b, side, alpha, mean = shapes._picture([im, False, 64, -1, None, None, 1.])
    assert (side, alpha) == (64, 0) and np.allclose(mean, (200, 100, 50), atol=2)
    assert len(b) == 2048 + 1 + sum((64 >> k) ** 2 // 4 for k in range(6)) or len(b) % 32 == 0


def test_loose_parts_go():
    box = np.array([[x, y, z] for x in (0, 1) for y in (0, 1) for z in (0, 1)], float)
    tri = np.array([[0, 1, 3], [0, 3, 2], [4, 5, 7], [4, 7, 6], [0, 1, 5], [0, 5, 4]])
    p = np.r_[box, box * .1 + (.5, .5, 1.01), box * .1 + (.5, .5, 3)]          # one touches, one lies beside
    keep = shapes.body_only(p, np.r_[tri, tri + 8, tri + 16])
    assert keep.tolist() == [True] * 12 + [False] * 6


def test_bumps_as_the_chip_reads_them():
    flat = np.zeros((2, 2, 3), np.float32) + (0, 0, 1)
    assert (np.asarray(shapes.small.words(flat, 2)) >> 8 == 255).all()       # straight up
    side = np.zeros((2, 2, 3), np.float32) + (0, 1, 0)
    assert (np.asarray(shapes.small.words(side, 2)) == 64).all()             # a quarter around, not up at all


def test_trees_do_not_vanish_far_away():
    y, x = np.mgrid[:64, :64]
    a = np.dstack([np.full((64, 64, 3), .4), ((np.kron(np.random.default_rng(3).random((16, 16)), np.ones((4, 4))) > .62) & (np.hypot(x - 32, y - 32) < 30)).astype(float)])
    b = small.vq(a, True)
    words = np.frombuffer(b[:2048], "<u2").reshape(256, 4) >> 12
    want, at = (a[..., 3] > .5).mean(), 2049
    for side in (2, 4, 8, 16, 32, 64):
        k = np.frombuffer(b, "u1", (side // 2) ** 2, at)
        at += len(k)
        if side >= 8:
            assert want * .6 < (words[k] >= 8).mean() < want * 1.7
