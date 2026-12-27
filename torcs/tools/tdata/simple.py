"""Forms with fewer triangles: calls ../simplify.cpp, built here when needed. (c) 2026 Pascal Papara, GPL v3."""
import os
import struct
import subprocess

import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
_SRC, _BIN = os.path.join(_HERE, "../simplify.cpp"), os.path.join(_HERE, "../../../build/torcs/host/simplify")
CORNER = np.dtype([("p", "<f4", 3), ("n", "<f4", 3), ("uv", "<f4", 2), ("c", "<f4", 3)])


def build():
    if not os.path.exists(_BIN) or os.path.getmtime(_BIN) < os.path.getmtime(_SRC):
        os.makedirs(os.path.dirname(_BIN), exist_ok=True)
        tmp = f"{_BIN}.{os.getpid()}"               # several may build at the same time
        subprocess.run(["g++", "-O2", "-o", tmp, _SRC], check=True)
        os.replace(tmp, _BIN)


def simplify(corners, tex, goal, picture=None, lock=False, worst=0., wcol=1., wuv=0., step=.1):
    """corners: n, 3 of CORNER. picture: square RGB, whose colours count. Returns corners, tex, mean error"""
    build()
    side = picture.shape[0] if picture is not None else 0
    data = struct.pack("<5i4f", len(corners), goal, side, int(lock), 0, worst, wcol, wuv, step) + corners.tobytes() + np.asarray(tex, "<i4").tobytes()
    if side:
        data += np.ascontiguousarray(picture[..., :3], np.uint8).tobytes()
    out = subprocess.run([_BIN], input=data, stdout=subprocess.PIPE, check=True).stdout
    n, err = struct.unpack("<if", out[:8])
    c = np.frombuffer(out, CORNER, n * 3, 8).reshape(n, 3)
    return c, np.frombuffer(out, "<i4", n, 8 + n * 3 * CORNER.itemsize), err
