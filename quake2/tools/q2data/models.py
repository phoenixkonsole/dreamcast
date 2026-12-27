"""Models: corners with their places in the skin, strips, and the pictures of the movement. GPL-3.0-or-later."""
import struct

import numpy as np


def strips(commands):
    """drawing commands of the original: yields [(u, v, vertex)] in the order of a strip"""
    i = 0
    while i < len(commands):
        n = struct.unpack_from("<i", commands, i)[0]
        i += 4
        if n == 0:
            return
        c = [struct.unpack_from("<2fi", commands, i + 12 * k) for k in range(abs(n))]
        i += 12 * abs(n)
        if n < 0:           # a fan
            a, b, order = 1, len(c) - 1, [0]
            while a <= b:
                order.append(a)
                a += 1
                if a <= b:
                    order.append(b)
                    b -= 1
            c = [c[k] for k in order]
        yield c


def pack(skins, groups, frames):
    """skins: names; groups: strips; frames: (scale, move, [n, 4] bytes)"""
    corners, order, index = {}, [], []
    for strip in groups:
        for k, (u, v, vert) in enumerate(strip):
            key = (round(u, 5), round(v, 5), vert)
            if key not in corners:
                corners[key] = len(order)
                order.append(struct.pack("<2f2H", u, v, vert, 0))
            index.append(corners[key] | (0x8000 if k == len(strip) - 1 else 0))
    verts = len(frames[0][2])
    if verts > 1024 or len(order) > 2600:
        raise ValueError(f"{verts} points, {len(order)} corners are too many")
    parts = [b"".join(s.encode("latin-1")[:63].ljust(64, b"\0") for s in skins), b"".join(order), struct.pack(f"<{len(index)}H", *index),
             b"".join(struct.pack("<6f", *s, *m) + v.tobytes() for s, m, v in frames)]
    at, places, body = 48, [], b""
    for p in parts:
        places.append(at + len(body))
        body += p + bytes(-len(p) % 4)
    return struct.pack("<4s11i", b"QMD1", len(skins), verts, len(order), len(index), len(frames), 24 + 4 * verts, *places, 48 + len(body)) + body


def md2(data):
    h = struct.unpack_from("<17i", data)
    if h[0] != 0x32504449 or h[1] != 8:
        raise ValueError("unknown kind of model")
    framesize, nskins, nverts, _, _, _, nframes, at_skins, _, _, at_frames, at_commands, end = h[4:17]
    skins = [data[at_skins + 64 * i:at_skins + 64 * i + 64].split(b"\0")[0].decode("latin-1").lower() for i in range(nskins)]
    frames = []
    for i in range(nframes):
        at = at_frames + framesize * i
        f = struct.unpack_from("<6f", data, at)
        frames.append((f[:3], f[3:], np.frombuffer(data, "u1", nverts * 4, at + 40).reshape(-1, 4)))
    return pack(skins, strips(data[at_commands:end]), frames)
