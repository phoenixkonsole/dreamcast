"""The sounds: what is written must be what the sound chip makes of it."""
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).parents[1] / "tools"))
from atoll import adpcm, small  # noqa: E402


def test_loud_beginnings_do_not_drift():
    rng = np.random.default_rng(1)
    many = [np.clip(rng.normal(0, .8, n) * np.exp(-np.arange(n) / (n / 9)), -1, 1) for n in (9001, 64, 4000)]
    for a, b in zip(many, adpcm.encode(many)):
        assert len(b) % 32 == 0
        heard = adpcm.decode(b)
        assert (heard == adpcm.decode(b, clip=False)).all()        # no step larger than the chip takes
        if len(a) > 1000:
            assert abs(heard[-1]) < 600


def test_padding_is_silence():
    assert abs(adpcm.decode(bytes([adpcm.REST]) * 500)).max() < 40


def test_walls_of_many_pieces_stay_walls():
    cube = np.array([[x, y, z] for x in (0, 1) for y in (0, 1) for z in (0, 1)], float)
    side = np.array([[0, 1, 3], [0, 3, 2], [4, 7, 5], [4, 6, 7], [0, 5, 1], [0, 4, 5], [2, 3, 7], [2, 7, 6], [0, 2, 6], [0, 6, 4], [1, 7, 3], [1, 5, 7]])
    at = [(i * 1.01, j * 1.01, 0) for i in range(8) for j in range(5)]
    p = np.concatenate([cube + a for a in at])
    tri = np.concatenate([side + 8 * k for k in range(len(at))])
    q, n, uv, t, m = small.simple(p, np.ones_like(p), p[:, :2] * .1, tri, np.zeros(len(tri), int), 60)
    assert 12 <= len(t) <= 90 and len(t) == len(m) and len(q) == len(n) == len(uv) and t.max() < len(q)
    assert np.allclose(q[t].reshape(-1, 3).min(0), p.min(0), atol=.05) and np.allclose(q[t].reshape(-1, 3).max(0), p.max(0), atol=.05)
