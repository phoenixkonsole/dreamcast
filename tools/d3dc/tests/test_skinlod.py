import numpy as np

from d3dc import skinlod


def tube(rings=24, sides=16, seam=True):
    """an open tube of unit radius; the first and the last column share places"""
    pos, tris = [], []
    cols = sides + 1 if seam else sides
    for r in range(rings):
        for s in range(cols):
            a = 2 * np.pi * (s % sides) / sides
            pos.append((np.cos(a), np.sin(a), r * 0.5))
    for r in range(rings - 1):
        for s in range(sides):
            a, b = r * cols + s, r * cols + (s + 1) % cols
            tris += [(a, b, a + cols), (b, b + cols, a + cols)]
    return np.array(pos), np.array(tris)


def test_fewer_triangles_same_shape():
    pos, tris = tube()
    left = skinlod.collapse(pos, tris, 0.05)
    assert 0 < len(left) < len(tris) * 0.3
    used = pos[sorted({v for t in left for v in t})]
    assert used[:, 2].min() == 0 and used[:, 2].max() == pos[:, 2].max()    # as long as before


def test_sides_of_a_seam_stay_apart():
    sides = 16
    pos, tris = tube(sides=sides)
    left = skinlod.collapse(pos, tris, 0.05)
    # no triangle may reach from the first column of the texture to the last
    for t in left:
        cols = [v % (sides + 1) for v in t]
        assert not (0 in cols and sides in cols)
    # both sides have the same rows, else there is a gap
    rows = [{v // (sides + 1) for t in left for v in t if v % (sides + 1) == c} for c in (0, sides)]
    assert rows[0] == rows[1]


def test_small_models_stay_as_they_are():
    assert skinlod.coarser([(*tube(rings=4), False)]) == []
    found = skinlod.coarser([(*tube(), False)])
    assert found and found[0][0] in skinlod.DEVIATIONS and found[0][1][0]
    assert skinlod.coarser([(*tube(), False), (*tube(), True)])[0][1][1] == []       # teeth
