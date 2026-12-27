"""All texts of TORCS that the simulation reads, in one file: DCX1, see sys/data.h. (c) 2026 Pascal Papara, GPL v3."""
import os
import re
import struct
import zlib


def small(x):
    """without comments and blanks between the tags"""
    x = re.sub(r"<!--.*?-->", "", x, flags=re.S)
    x = re.sub(r">\s+<", "><", x)
    x = re.sub(r"\s+", " ", x)
    return x.strip()


def collect(root, tracks, cars, robots, folder_of):
    out = {}

    def add(name, path):
        with open(path, encoding="latin-1") as f:
            out[name] = small(f.read()).encode("latin-1")
    d = f"{root}/data/data/tracks"
    for n in os.listdir(d):
        if n.endswith(".xml"):
            add(f"data/tracks/{n}", f"{d}/{n}")
    for cat, names in tracks.items():
        for n in names:
            add(f"tracks/{cat}/{n}/{n}.xml", f"{folder_of(root, n)}/{n}.xml")
    cats = set()
    for c in cars:
        add(f"cars/{c}/{c}.xml", f"{root}/data/cars/models/{c}/{c}.xml")
        cats.add(re.search(rb'name="category"[^>]*val="([^"]*)"', out[f"cars/{c}/{c}.xml"])[1].decode())
    for c in cats:
        add(f"categories/{c}.xml", f"{root}/data/cars/categories/{c}/{c}.xml")
    for r in robots:
        base = f"{root}/src/drivers/{r}"
        add(f"drivers/{r}/{r}.xml", f"{base}/{r}.xml")
        listed = out[f"drivers/{r}/{r}.xml"].decode("latin-1")
        for m in re.finditer(r'<section name="(\d+)">(.*?)</section>', listed):
            car = re.search(r'name="car name"[^>]*val="([^"]*)"', m[2])[1]
            if car not in cars:
                continue
            for folder, _, names in os.walk(f"{base}/{m[1]}"):
                for n in names:
                    track = n[:-4]
                    if n.endswith(".xml") and (track == "default" or any(track == t for v in tracks.values() for t in v)):
                        add(f"drivers/{r}/{os.path.relpath(os.path.join(folder, n), base)}".replace(os.sep, "/"), os.path.join(folder, n))
    return out


def pack(files):
    names, table, blob, at = b"", b"", b"", 0
    order = sorted(files)
    base = 12 + 16 * len(order) + sum(len(n) + 1 for n in order)
    base += -base % 4
    for n in order:
        c = zlib.compressobj(9, zlib.DEFLATED, -15)
        z = c.compress(files[n]) + c.flush()
        table += struct.pack("<4I", 12 + 16 * len(order) + len(names), base + at, len(z), len(files[n]))
        names += n.encode() + b"\0"
        blob += z
        at += len(z)
    head = b"DCX1" + struct.pack("<2I", len(order), 0) + table + names
    return head.ljust(base, b"\0") + blob
