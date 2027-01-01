"""A made-up street corner goes through what makes New York out of the city's maps"""
import os
import struct
import sys

import pytest

np, shapely = pytest.importorskip("numpy"), pytest.importorskip("shapely")
for name in ("PIL", "scipy", "mapbox_earcut"):
    pytest.importorskip(name)
sys.path[:0] = [os.path.join(os.path.dirname(os.path.abspath(__file__)), p) for p in ("..", "../../convert")]
import town  # noqa: E402
from sources import flat  # noqa: E402


def test_places():
    """The library on 42nd Street lies where the city's own maps have it, the centre of the map at Times Square"""
    x, y = flat(np.array([-73.9855, -73.9654]), np.array([40.7580, 40.7829])).T
    assert abs(np.hypot(x[1] - x[0], y[1] - y[0]) - 3244) < 15 and y[1] < y[0] < 200 and x[1] > x[0]


def test_ground_has_no_holes():
    low = np.array([512.0, -256.0])
    box = shapely.box(*low, *(low + town.TILE))
    road = shapely.LineString([low + (-9, 40), low + (300, 190)]).buffer(6).intersection(box)
    road = shapely.union_all([road, shapely.LineString([low + (90, -9), low + (60, 300)]).buffer(4).intersection(box)])
    parts = [(town.ROAD, road), (town.PAVEMENT, box.difference(road))]
    town.G["land"] = np.linspace(0, 30, 200 * 200).reshape(200, 200)
    keep, town.LOW = town.LOW, np.array([0.0, -1024.0])
    try:
        v, bands = read(*town.floor(parts, low))
    finally:
        town.LOW = keep
    area = [0.0] * 6
    for kind, tris in enumerate(bands):
        for t in tris:
            a, b, c = v[t][:, :2] * .02
            area[kind] += abs((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])) / 2
    assert abs(area[town.ROAD] - road.area) < road.area * .01 and abs(sum(area) - town.TILE ** 2) < 60


def read(v, count, data):
    """The points, and for each kind its triangles"""
    w, at, bands = np.frombuffer(data, "<u2"), 0, []
    for n in count:
        tris, run = [], []
        for i in w[at:at + n]:
            run = [] if i == 0xffff else run + [int(i)]
            if len(run) > 2:
                tris.append(run[-3:])
        bands.append(tris)
        at += n
    return v, bands


def test_neighbours_are_neighbours_on_the_disc():
    near = [abs(town.curve(x, 9) - town.curve(x + 1, 9)) for x in range(0, 60, 2)]
    assert max(near) == 1 and len({town.curve(x, y) for x in range(32) for y in range(32)}) == 1024


def test_the_chip_s_order():
    o = town.twiddled_order(4)
    assert sorted(np.asarray(o).ravel()) == list(range(16)) and list(np.asarray(o).ravel()[:4]) in ([0, 4, 1, 5], [0, 1, 4, 5])


def test_styles():
    for c in (b"A1", b"B2", b"C0", b"D4", b"H3", b"K1", b"O4", b"E1", b"", b"RM"):
        for tall in (3, 9, 30, 90, 250):
            for r in (0, .3, .99):
                n = town.style_of(np.bytes_(c), 1925, tall, 300, r)
                assert 0 <= n < len(town.STYLES) and 0 <= town.street_floor(np.bytes_(c), n, tall) <= 4
    assert struct.calcsize("<hhhhHHBBBBHH") == 20


def test_kerbs_are_measured():
    bed = shapely.LineString([(0, 50), (200, 50)]).buffer(7)
    p = np.array([(0, 51.0, 0), (80, 51, 0), (160, 51, 0)])
    assert abs(town.kerbs(p, bed, np.zeros(2), 30) - 12) < .1 and town.kerbs(p, shapely.Polygon(), np.zeros(2), 9) == 9
