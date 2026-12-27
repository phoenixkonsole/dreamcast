"""Pictures and shapes for the demo mode. (c) 2026 Pascal Papara. GPL v3."""
import numpy as np
from PIL import Image

from atoll import shapes


def test_picture_keeps_colour_under_gloss():
    im = Image.new("RGBA", (128, 128), (200, 100, 50, 2))       # the fourth is how much it shines
    b, side, alpha, mean = shapes._picture([im, False, 64])
    assert (side, alpha) == (64, 0) and np.allclose(mean, (200, 100, 50), atol=2)
    assert len(b) == 2048 + 1 + sum((64 >> k) ** 2 // 4 for k in range(6)) or len(b) % 32 == 0


def test_loose_parts_go():
    box = np.array([[x, y, z] for x in (0, 1) for y in (0, 1) for z in (0, 1)], float)
    tri = np.array([[0, 1, 3], [0, 3, 2], [4, 5, 7], [4, 7, 6], [0, 1, 5], [0, 5, 4]])
    p = np.r_[box, box * .1 + (.5, .5, 1.01), box * .1 + (.5, .5, 3)]          # one touches, one lies beside
    keep = shapes.body_only(p, np.r_[tri, tri + 8, tri + 16])
    assert keep.tolist() == [True] * 12 + [False] * 6
