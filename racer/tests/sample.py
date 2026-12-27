"""Writes a tiny folder of Racer 0.5 with a round track and a box as a car, so that tests need no download.

(c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
"""
import io
import math
import os
import struct
import wave

from PIL import Image


def _text(s):
    return struct.pack("<H", len(s)) + s.encode()


def _part(tag, data):
    return tag + struct.pack("<i", len(data)) + data


def dof(name, picture, corners):
    """corners: (x, y, z, u, v), three for each triangle"""
    mat = b"MAT0" + struct.pack("<i", 0) + _part(b"MHDR", _text(name) + _text("")) + \
        _part(b"MCOL", struct.pack("<17f", *[.5] * 17)) + _part(b"MTEX", struct.pack("<i", 1) + _text(picture)) + b"MEND"
    n = len(corners)
    geob = b"GOB1" + struct.pack("<i", 0) + _part(b"GHDR", struct.pack("<3i", 0, 0, 0)) + \
        _part(b"INDI", struct.pack(f"<i{n}H", n, *range(n))) + \
        _part(b"VERT", struct.pack(f"<i{3 * n}f", n, *(v for c in corners for v in c[:3]))) + \
        _part(b"NORM", struct.pack(f"<i{3 * n}f", n, *(v for c in corners for v in (0, 1, 0)))) + \
        _part(b"TVER", struct.pack(f"<i{2 * n}f", n, *(v for c in corners for v in c[3:]))) + b"GEND"
    return b"DOF1" + struct.pack("<i", 0) + _part(b"MATS", struct.pack("<i", 1) + mat) + \
        _part(b"GEOB", struct.pack("<i", 1) + geob) + b"EDOF"


def _picture(path, size, color, mode="RGB"):
    Image.new(mode, size, color).save(path)


def _sound(path):
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(1)
        w.setframerate(22050)
        w.writeframes(bytes(128 + int(60 * math.sin(i / 9)) for i in range(4000)))


def quad(a, b, c, d):
    p = [(*a, 0, 0), (*b, 1, 0), (*c, 1, 1), (*d, 0, 1)]
    return [p[0], p[1], p[2], p[0], p[2], p[3]]


def write(folder):
    track, car, images, fonts, audio = (os.path.join(folder, "data", *p) for p in (
        ("tracks", "ring"), ("cars", "box"), ("images",), ("fonts",), ("audio",)))
    for d in (track, car, images, fonts, audio, os.path.join(folder, "data", "cars", "default")):
        os.makedirs(d)

    def put(where, name, data):
        with open(os.path.join(where, name), "wb") as f:
            f.write(data if isinstance(data, bytes) else data.encode())
    put(folder, "racer.ini", "car\n{\n  low_speed=2\n}\n")
    put(folder, "debug.ini", "timing\n{\n  integration_time=5\n}\n")
    ring = [(math.cos(a) * r, 0, math.sin(a) * r) for i in range(33) for a in [-i / 32 * 2 * math.pi] for r in (95, 105)]
    road = [c for i in range(32) for c in quad(ring[2 * i], ring[2 * i + 1], ring[2 * i + 3], ring[2 * i + 2])]
    put(track, "road.dof", dof("road", "road.bmp", road))
    put(track, "land.dof", dof("grass", "green.tga", quad((-300, -.2, -300), (-300, -.2, 300), (300, -.2, 300), (300, -.2, -300))))
    put(track, "tree.dof", dof("tree", "tree.bmp", quad((0, 0, 0), (5, 0, 0), (5, 8, 0), (0, 8, 0))))
    _picture(os.path.join(track, "road.bmp"), (64, 64), (80, 80, 80))
    _picture(os.path.join(track, "green.tga"), (64, 64), (40, 120, 40))
    tree = Image.new("RGB", (64, 64), (255, 0, 255))
    tree.paste((20, 90, 20), (16, 16, 48, 64))
    tree.save(os.path.join(track, "tree.bmp"))
    put(track, "geometry.ini", "objects\n{\n" + "".join(f" {n}\n {{\n  file={n}.dof\n  flags={f}\n }}\n" for n, f in (
        ("road", 6), ("land", 0), ("tree", 0))) + "}\n")
    put(track, "track.ini", "track\n{\n name=Test Ring\n creator=me\n}\n")
    vec = "{{\n x={}\n y={}\n z={}\n }}\n"
    line = lambda n, a: f" line{n}\n {{\n from\n " + vec.format(math.cos(a) * 95, 0, math.sin(a) * 95) + " to\n " + \
        vec.format(math.cos(a) * 105, 0, math.sin(a) * 105) + " }\n"
    put(track, "special.ini", "gfx\n{\n sky=.5 .6 .9 1\n sun=100 200 100\n}\nsurfaces\n{\n surf_a\n {\n  type=road\n  pattern=*\n }\n"
        " surf_b\n {\n  type=grass\n  grip_factor=.5\n  rolling_resistance_factor=8\n  pattern=gras*\n }\n}\n"
        "timeline\n{\n count=3\n" + "".join(line(n, -2 * math.pi * n / 3 - 1) for n in range(3)) + "}\n")
    put(track, "spline.ini", "lines\n{\n count=33\n}\n" + "".join(
        f"line{i}\n{{\n cp0={ring[2 * i][0]} 0 {ring[2 * i][2]}\n cp1={ring[2 * i + 1][0]} 0 {ring[2 * i + 1][2]}\n}}\n" for i in range(33)))
    a, b = (-.8, -.3, -2), (.8, .6, 2)
    box = []
    for k in range(3):
        for side in (a, b):
            p = [[side[i] if i == k else (a, b)[n >> (i > k if k else i - 1) & 1][i] for i in range(3)] for n in (0, 1, 3, 2)]
            box += quad(*p)
    put(car, "body.dof", dof("paint", "paint.tga", box))
    put(car, "wheel.dof", dof("tyre", "paint.tga", quad((0, -.3, -.3), (0, -.3, .3), (0, .3, .3), (0, .3, -.3))))
    _picture(os.path.join(car, "paint.tga"), (128, 128), (250, 220, 0))
    put(car, "car.ini", "car\n{\n name=Box\n}\nbody\n{\n model\n {\n  file=body.dof\n }\n}\n" + "".join(
        f"wheel{i}\n{{\n model\n {{\n  file=wheel.dof\n }}\n}}\n" for i in range(4)))
    put(os.path.join(folder, "data", "cars", "default"), "car.ini", "car\n{\n wheels=4\n}\n")
    for n in ("loading.tga", "menu_bgr.tga"):
        _picture(os.path.join(images, n), (64, 64), (10, 20, 60))
    _picture(os.path.join(images, "smoke1.tga"), (32, 32), (255, 255, 255, 90), "RGBA")
    _picture(os.path.join(images, "env0.bmp"), (64, 64), (90, 90, 90))
    _picture(os.path.join(fonts, "euro40b.tga"), (512, 256), (0, 0, 0, 255), "RGBA")
    put(fonts, "euro40b.dtf", "chars\n{\n" + "".join(f" char{i}\n {{\n x={i % 16 * 32}\n y={i // 16 * 32}\n wid=20\n hgt=30\n }}\n"
                                                     for i in range(32, 127)) + "}\n")
    for n in ("starter.wav", "shift.wav", "shift_miss.wav"):
        _sound(os.path.join(audio, n))
    _sound(os.path.join(car, "engine.wav"))
    _sound(os.path.join(car, "skid.wav"))
    return folder
