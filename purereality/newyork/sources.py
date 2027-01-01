"""New York as the city itself publishes it (NYC Open Data, free for everybody): roofs, footprints, streets, water, parks, heights.

sources.py DIRECTORY: fetches what is missing and turns it into arrays. Needs about 2 GB there.

Places are metres from Times Square, x to the east and y to the south, as the engine has it. (c) 2026 Pascal Papara. Licensed under the GPL v3."""
from __future__ import annotations

import csv
import gzip
import io
import os
import re
import subprocess
import sys
import zipfile
from concurrent.futures import ProcessPoolExecutor

import numpy as np

FOOT = 1200 / 3937                              # the survey foot
CENTRE = np.array((987700.0, 215250.0))         # Times Square in feet of EPSG:2263
API = "https://data.cityofnewyork.us/resource/"
MODEL = "https://maps.nyc.gov/download/3dmodel/DA_WISE_GML.zip"
SETS = {
    "buildings": ("5zhs-2jue", "the_geom,height_roof,ground_elevation,construction_year,feature_code,mappluto_bbl,bin"),
    "roads": ("inkn-q76z", "the_geom,physicalid,trafdir,rw_type,streetwidth,number_travel_lanes,number_park_lanes,from_level_code,to_level_code,full_street_name,posted_speed,status"),
    "roadbed": ("i36f-5ih7", "sub_code,feat_code,the_geom"),
    "water": ("pjs3-c3z5", "sub_code,feat_code,the_geom"),
    "parks": ("y6ja-fw4f", "sub_code,feat_code,landuse,the_geom"),
    "bridges": ("r9cu-9r7b", "sub_code,feat_code,name,the_geom"),
    "heights": ("9uxf-ng6q", "sub_code,feat_code,elevation,the_geom"),
    "lots": ("64uk-42ks", "bbl,bldgclass,landuse,numfloors,yearbuilt"),
    "boroughs": ("gthc-hcne", "boroname,the_geom"),
    "trees": ("uvpi-gqnh", "latitude,longitude,tree_dbh,spc_common,curb_loc"),
}


def flat(lon, lat):
    """Degrees to metres from the centre: Lambert's cone for Long Island (EPSG:2263)"""
    a, f = 6378137.0, 1 / 298.257222101
    e = np.sqrt(2 * f - f * f)
    lat1, lat2, lat0, lon0 = np.radians((40 + 40 / 60, 41 + 2 / 60, 40 + 10 / 60, -74.0))

    def t(p):
        return np.tan(np.pi / 4 - p / 2) / ((1 - e * np.sin(p)) / (1 + e * np.sin(p))) ** (e / 2)

    def m(p):
        return np.cos(p) / np.sqrt(1 - (e * np.sin(p)) ** 2)
    n = np.log(m(lat1) / m(lat2)) / np.log(t(lat1) / t(lat2))
    k = a * m(lat1) / (n * t(lat1) ** n)
    r, r0, w = k * t(np.radians(lat)) ** n, k * t(lat0) ** n, n * (np.radians(lon) - lon0)
    east, north = 300000.0 + r * np.sin(w), r0 - r * np.cos(w)
    c = CENTRE * FOOT
    return np.stack([east - c[0], -(north - c[1])], -1)


NUMBERS = re.compile(r"-?\d+\.?\d*(?:[eE]-?\d+)?")


def rings(wkt, size=2):
    """All closed lines of a shape, one after the other"""
    for part in wkt.split("("):
        part = part.partition(")")[0]
        if "," in part or size == 3 and part:
            v = np.array(NUMBERS.findall(part), float).reshape(-1, size)
            yield flat(v[:, 0], v[:, 1]), v


def table(path):
    csv.field_size_limit(1 << 30)
    with gzip.open(path, "rt", newline="") as f:
        yield from csv.DictReader(f)


def fetch(where, name):
    out = os.path.join(where, name + ".csv.gz")
    if not os.path.exists(out):
        set_, columns = SETS[name]
        with open(out + ".part", "wb") as f:
            a = subprocess.Popen(["curl", "-sS", "--fail", "--compressed", "--retry", "3", "-G", API + set_ + ".csv", "--data-urlencode", "$select=" + columns, "--data-urlencode", "$limit=5000000"], stdout=subprocess.PIPE)
            with gzip.GzipFile(fileobj=f, mode="wb", compresslevel=1) as g:
                while part := a.stdout.read(1 << 20):
                    g.write(part)
        if a.wait():
            raise SystemExit(f"{name}: could not be fetched")
        os.replace(out + ".part", out)
    return out


def roofs_of(job):
    """One part of the model: [(building, height, corners)] of all roofs"""
    path, name = job
    bins, zs, ns, pts = [], [], [], []
    lines = re.compile(rb'<bldg:(Roof|Ground)Surface.*?</bldg:\1Surface>', re.S)
    number, ring = re.compile(rb'name="BIN">\s*<gen:value>(\d+)'), re.compile(rb'<gml:exterior>\s*<gml:LinearRing>\s*<gml:posList>([^<]*)')
    low, rest = [], b""
    with zipfile.ZipFile(path) as z, z.open(name) as f:
        while part := f.read(1 << 24):
            rest += part
            end = rest.rfind(b"</bldg:boundedBy>") + 17
            if end < 17:
                continue
            for m in lines.finditer(rest, 0, end):
                b = number.search(m[0])
                for r in ring.findall(m[0]):
                    v = np.array(r.split(), float).reshape(-1, 3)
                    xy = (v[:, :2] - CENTRE) * FOOT
                    z_ = v[:, 2] * FOOT
                    xy[:, 1] *= -1
                    if len(xy) > 3 and (xy[0] == xy[-1]).all():
                        xy, z_ = xy[:-1], z_[:-1]
                    bins.append(int(b[1]) if b else 0)
                    low.append(m[1] == b"Ground")
                    zs.append((z_.min(), z_.max()))
                    ns.append(len(xy))
                    pts.append(xy.astype(np.float32))
            rest = rest[end:]
    return np.array(bins), np.array(low), np.array(zs, np.float32), np.array(ns), np.concatenate(pts)


def roofs(where):
    out = os.path.join(where, "roofs.npz")
    if not os.path.exists(out):
        path = os.path.join(where, "gml.zip")
        if not os.path.exists(path):
            subprocess.run(["curl", "-sS", "--fail", "-o", path, MODEL], check=True)
        with zipfile.ZipFile(path) as z:
            jobs = [(path, i.filename) for i in sorted(z.infolist(), key=lambda i: -i.file_size) if i.filename.endswith(".gml")]
        with ProcessPoolExecutor(os.cpu_count()) as pool:
            got = list(pool.map(roofs_of, jobs))
        b, g, z, n, p = (np.concatenate(x) for x in zip(*got))
        np.savez(out, bin=b, ground=g, z=z, n=n, points=p)
    return np.load(out)


if __name__ == "__main__":
    os.makedirs(sys.argv[1], exist_ok=True)
    for n_ in SETS:
        fetch(sys.argv[1], n_)
    r = roofs(sys.argv[1])
    print(f"{len(r['bin'])} surfaces of {len(np.unique(r['bin']))} buildings")
