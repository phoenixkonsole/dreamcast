"""What sources.py fetched as arrays that fit together: houses as roofs over the ground, the lie of the land, streets, water and parks.

(c) 2026 Pascal Papara. Licensed under the GPL v3."""
from __future__ import annotations

import os
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
import shapely

from sources import FOOT, NUMBERS, flat, roofs, table

TILE = 256.0
CELL = TILE / 4                                 # the land is known every 64 m
LOW, HIGH = np.array((-22784.0, -18432.0)), np.array((26112.0, 30208.0))        # all of the city, whole tiles


def polygons(rows, tol):
    """WKT to shapes in metres"""
    w = shapely.from_wkt(np.array(rows, object))     # a plain list would get as much room for each as the longest needs
    w = w[~shapely.is_missing(w)]
    w = shapely.transform(w, lambda p: flat(p[:, 0], p[:, 1]))
    return shapely.make_valid(shapely.simplify(w, tol))


def part(job):
    return shapely.to_wkb(polygons(*job))


def shapes(where, name, tol=.4):
    """A set of areas, kept once it is made"""
    out = os.path.join(where, name + ".npy")
    if not os.path.exists(out):
        rows = [r["the_geom"] for r in table(os.path.join(where, name + ".csv.gz"))]
        kinds = [r["feat_code"] + "/" + r["sub_code"] for r in table(os.path.join(where, name + ".csv.gz"))]
        with ProcessPoolExecutor() as pool:
            got = list(pool.map(part, [(x.tolist(), tol) for x in np.array_split(np.array(rows, object), 64)]))
        np.save(out, np.array([(k, g) for k, g in zip(kinds, np.concatenate(got))], object), allow_pickle=True)
    q = np.load(out, allow_pickle=True)
    return q[:, 0].astype(str), shapely.from_wkb(q[:, 1])


def number(x, other=0.0):
    try:
        return float(x)
    except ValueError:
        return other


def centre_of(rows):
    """First rings only: what a house stands on"""
    out, n = [], []
    for w in rows:
        a = w.find("(((")
        v = np.array(NUMBERS.findall(w[a:w.find(")", a)]), float).reshape(-1, 2)
        p = flat(v[:-1, 0], v[:-1, 1])
        out.append(p.astype(np.float32))
        n.append(len(p))
    return np.concatenate(out), np.array(n)


def houses(where):
    """Every roof there is: corners, height above the sea, number of the house; and about each house where its ground is, how old it is and what it is for"""
    out = os.path.join(where, "houses.npz")
    if os.path.exists(out):
        return np.load(out)
    lots = {int(number(r["bbl"])): (r["bldgclass"][:2].ljust(2), number(r["numfloors"]), number(r["yearbuilt"])) for r in table(os.path.join(where, "lots.csv.gz"))}
    rows = [(r["the_geom"], number(r["height_roof"]) * FOOT, number(r["ground_elevation"]) * FOOT, number(r["construction_year"]), int(number(r["bin"])), int(number(r["mappluto_bbl"])), r["feature_code"]) for r in table(os.path.join(where, "buildings.csv.gz")) if r["the_geom"]]
    with ProcessPoolExecutor() as pool:
        got = list(pool.map(centre_of, [x.tolist() for x in np.array_split(np.array([r[0] for r in rows], object), 64)]))
    fp, fn = np.concatenate([g[0] for g in got]), np.concatenate([g[1] for g in got])
    tall, ground, year, bins, bbl = (np.array([r[i] for r in rows]) for i in range(1, 6))
    cls = np.array([lots.get(b, ("  ", 0, 0))[0] for b in bbl.tolist()], "S2")
    g = roofs(where)
    rb, rz, rn, rp, low = g["bin"], g["z"], g["n"], g["points"], g["ground"]
    at = {b: i for i, b in enumerate(bins.tolist()) if b % 1000000}
    of = np.array([at.get(b, -1) for b in rb.tolist()])
    roof = ~low & (rz[:, 1] > 0)
    top = np.zeros(len(rows), np.float32)
    np.maximum.at(top, of[roof & (of >= 0)], rz[roof & (of >= 0), 1])
    base = np.full(len(rows), 1e9, np.float32)
    np.minimum.at(base, of[low & (of >= 0)], rz[low & (of >= 0), 0])
    known = top > 0
    # built anew since the model was made: the height is another one
    other = known & (tall > 3) & (np.abs(top - ground - tall) > np.maximum(6, .25 * tall)) & (year >= 2013)
    use = roof & (of >= 0) & ~other[np.maximum(of, 0)]
    plain = (~known | other) & (tall > 1.5)
    starts, fstarts = np.r_[0, np.cumsum(rn)], np.r_[0, np.cumsum(fn)]
    i, j = np.nonzero(use)[0], np.nonzero(plain)[0]

    def gather(p, starts, n, i):
        k = np.repeat(starts[i] - np.r_[0, np.cumsum(n[i])[:-1]], n[i]) + np.arange(n[i].sum())
        return p[k]
    res = dict(points=np.concatenate([gather(rp, starts, rn, i), gather(fp, fstarts, fn, j)]), n=np.concatenate([rn[i], fn[j]]),
               z=np.concatenate([rz[i].mean(1), ground[j] + tall[j]]).astype(np.float32), of=np.concatenate([of[i], j]),
               ground=np.where(base < 1e8, np.minimum(base, ground + 3), ground).astype(np.float32), year=year.astype(np.int16), cls=cls, tall=tall.astype(np.float32), at=fp[fstarts[:-1]])
    print(f"{len(rows)} houses: {(known & ~other).sum()} with their own roofs, {len(j)} from the plan; {len(res['n'])} roofs")
    np.savez(out, **res)
    return res


def wet(kind):
    """Not marshes and beaches"""
    k = np.array([x[:4] for x in kind])
    return (k != "2640") & (k != "2650")


def land(where):
    """Height of the ground at the corners of all cells"""
    out = os.path.join(where, "land.npy")
    if os.path.exists(out):
        return np.load(out)
    from scipy.interpolate import LinearNDInterpolator
    from scipy.ndimage import gaussian_filter
    pts, z = [], []
    for r in table(os.path.join(where, "heights.csv.gz")):
        if r["feat_code"] == "3000":
            pts.append(NUMBERS.findall(r["the_geom"])[:2])
            z.append(number(r["elevation"]) * FOOT)
    v = np.array(pts, float)
    p = flat(v[:, 0], v[:, 1])
    h = houses(where)
    p, z = np.concatenate([p, h["at"]]), np.concatenate([z, h["ground"]])
    good = (z > -3) & (z < 130)
    kind, water = shapes(where, "water")        # what is deep: no heights were taken there
    sea = shapely.union_all(water[wet(kind)], grid_size=.5)
    gy, gx = np.mgrid[LOW[1]:HIGH[1]:48, LOW[0]:HIGH[0]:48]
    shapely.prepare(sea)
    on = shapely.contains_xy(sea, gx.ravel(), gy.ravel())
    p, z, good = np.concatenate([p, np.c_[gx.ravel()[on], gy.ravel()[on]]]), np.concatenate([z, np.full(on.sum(), .8)]), np.r_[good, np.ones(on.sum(), bool)]
    c = np.round((p[good] - LOW) / 24).astype(np.int64)        # one for every 24 m: the middle one, errors stand out
    k = c[:, 1] * 10000 + c[:, 0]
    o = np.lexsort((z[good], k))
    u, a, n = np.unique(k[o], return_index=True, return_counts=True)
    zs = z[good][o][a + n // 2]
    at = np.stack([u % 10000, u // 10000], -1) * 24.0
    s = ((HIGH - LOW) / CELL).astype(int) + 1
    y, x = np.mgrid[:s[1], :s[0]] * CELL
    q = LinearNDInterpolator(at, zs)(x, y)
    q = np.where(np.isfinite(q), q, 0)
    q = gaussian_filter(q, .6).astype(np.float32)
    np.save(out, q)
    return q


if __name__ == "__main__":
    import time
    w, t = sys.argv[1], time.time()
    for name in sys.argv[2:]:
        r = {"houses": houses, "land": land}[name](w) if name in ("houses", "land") else shapes(w, name)
        print(name, len(r) if name != "land" else (r.shape, float(r.min()), float(r.max())), round(time.time() - t, 1), "s", flush=True)
