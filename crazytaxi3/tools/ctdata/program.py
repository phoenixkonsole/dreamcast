"""Tables that lie only in the data of ct3demo.exe of your own demo: the grounds of the goals, the lamps, things as bodies. Its code is not
looked at, and none of the numbers is kept here. (c) 2026 Pascal Papara, GPL v3.

All little end first, places in the file are those in memory less 0x400000.
goals: 40 of u32 corners, u32 place of them; corners: f32 x y z. lamps: f32 x y z reach, how much of it has all the light, 2 angles, then colours of 4 f32: from
everywhere, from the side, a third that is not used here; the last is followed by one without reach; the light outside of them has the same colours.
bodies: 36 bytes: u32 place of the corners, u32, u32 corners, 6 of 4 bytes not used here."""
import struct

import numpy as np

SIZE, BASE = 3022848, 0x400000
GOALS, NIGHT, LAMPS, BODIES = 0x1ae060, 0x27baf4, 0x27bb48, 0x291928
COUNT, ROWS = 40, 44


def corners(data, place, count):
    at = place - BASE
    if not 0x137000 <= at <= len(data) - 12 * count or not 0 < count <= 32:
        raise ValueError("this is not the program of the demo")
    p = np.frombuffer(data, "<f4", 3 * count, at).reshape(-1, 3).astype(float)
    if not np.isfinite(p).all() or np.abs(p).max() > 3e4:
        raise ValueError("this is not the program of the demo")
    return p


def check(data):
    if len(data) != SIZE or data[:2] != b"MZ":
        raise ValueError("this is not the program of the demo")


def goals(data):
    """the ground of each goal"""
    check(data)
    rows = [struct.unpack_from("<2I", data, GOALS + 8 * i) for i in range(COUNT)]
    return [corners(data, place, count) for count, place in rows]


def lamps(data):
    """light outside (6); x, z, reach, how much of it has all the light and light (6) of each lamp"""
    check(data)
    night = np.frombuffer(data, "<f4", 8, NIGHT)[[0, 1, 2, 4, 5, 6]]
    out = []
    while (row := np.frombuffer(data, "<f4", 27, LAMPS + 108 * len(out)))[3] > 0:
        out.append(row[[0, 2, 3, 4, 7, 8, 9, 11, 12, 13]])
        if len(out) > 32 or not np.isfinite(out[-1]).all():
            raise ValueError("this is not the program of the demo")
    return night, np.array(out)


def bodies(data):
    """corners of each body; the demo takes it for a ball as far as the farthest of them"""
    check(data)
    return [corners(data, *struct.unpack_from("<I4xI", data, BODIES + 36 * i)) for i in range(ROWS)]
