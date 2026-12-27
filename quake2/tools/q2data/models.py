"""Models: corners with their places in the skin, strips, and the pictures of the movement. GPL-3.0-or-later."""
import re
import struct

import numpy as np


def strips(commands, more=0):
    """drawing commands of the original: yields [(u, v, vertex)] in the order of a strip; more: bytes behind the count"""
    i = 0
    while i < len(commands):
        n = struct.unpack_from("<i", commands, i)[0]
        i += 4
        if n == 0:
            return
        i += more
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


def pack(skins, groups, frames, places_of=()):
    """skins: names; groups: strips; frames: (scale, move, [n, 4] bytes); places_of: which of them
    stands for each picture of the original, + 0x8000 if it lies in the middle between this one and the next"""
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
             b"".join(struct.pack("<6f", *s, *m) + v.tobytes() for s, m, v in frames),
             struct.pack(f"<{len(places_of)}H", *places_of)]
    at, places, body = 56, [], b""
    for p in parts:
        places.append(at + len(body))
        body += p + bytes(-len(p) % 4)
    return struct.pack("<4s13i", b"QMD1", len(skins), verts, len(order), len(index), len(frames), 24 + 4 * verts, places[0], places[1], places[2], places[3],
                       56 + len(body), len(places_of), places[4]) + body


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


# movements that the figures of Kingpin use here; there is no memory for all of them
WANTED = re.compile(r"(amb_?stand|stand$|boreda|leanlook|talk[1-6]$|handwave|nod_|nonono|whatsup|comeon|getdown|whomw|up_yours|whoa|head_wipe|pull_gun"
                    r"|shoot$|stand_shoot|tg_shoot|shg_shoot|tg_reload|reload$|melee[1-3]$|low_melee1|run_melee|melee_amb|pain_|p_pain_\w+[a-z]$"
                    r"|death[1-5]$|walk_|run_|evade$|[lr]side_(step|run)|cards[1-7]|ambsit[1-9]|jumpup|crch_grab|flirt)")
UNWANTED = re.compile(r"nw_pain|c_pain|crouch|crch_(?!grab)|sg_|tg_run|shg_run|walk_nw|run_nw")


def picture(skin, name, near):
    """the skin itself, or one of the same name next to the model or elsewhere"""
    folder, last = name.rsplit("/", 1)[0], skin.rsplit("/", 1)[-1].rsplit(".", 1)[0]
    have = near.get(last, [])
    if not have or any(h[:-4] == skin.rsplit(".", 1)[0] for h in have):
        return skin
    return next((h for h in have if h.rsplit("/", 1)[0] == folder), have[0])


def mdx(data, name, near={}):
    """the kind of model of Kingpin: like MD2, with groups of surfaces"""
    h = struct.unpack_from("<4s22i", data)
    if h[0] != b"IDPX" or h[1] != 4:
        raise ValueError("unknown kind of model")
    framesize, nskins, nverts, ntris, _, nframes = h[4:10]
    at_skins, at_tris, at_frames, at_commands, end = h[13:18]
    skins = [picture(data[at_skins + 64 * i:at_skins + 64 * i + 64].split(b"\0")[0].decode("latin-1").lower(), name, near) for i in range(nskins)]
    frames, names = [], []
    for i in range(nframes):
        at = at_frames + framesize * i
        f = struct.unpack_from("<6f16s", data, at)
        names.append(re.sub(rb"[ _]?\d+$", b"", f[6].split(b"\0")[0]).decode("latin-1").lower())
        frames.append((f[:3], f[3:6], np.frombuffer(data, "u1", nverts * 4, at + 40).reshape(-1, 4)))
    places_of = ()
    if nframes > 300:
        kept, places_of, i = [], [], 0
        while i < nframes:
            n = i
            while n < nframes and names[n] == names[i]:
                n += 1
            wanted = WANTED.match(names[i]) and not UNWANTED.search(names[i])
            for k in range(i, n):
                if not wanted:
                    places_of.append(0)
                elif n - i > 6 and (k - i) & 1 and k + 1 < n:
                    places_of.append(len(kept) - 1 | 0x8000)
                else:
                    places_of.append(len(kept))
                    kept.append(frames[k])
            i = n
        frames = kept
    return pack(skins, strips(data[at_commands:end], 4), frames, places_of)


def movements(data):
    """text: name, first and last frame of every movement"""
    h = struct.unpack_from("<4s22i", data)
    runs = []
    for i in range(h[9]):
        n = data[h[15] + h[4] * i + 24:h[15] + h[4] * i + 40].split(b"\0")[0]
        n = re.sub(rb"[ _]?\d+$", b"", n).decode("latin-1").lower().replace(" ", "_") or "all"
        if runs and runs[-1][0] == n:
            runs[-1][2] = i
        else:
            runs.append([n, i, i])
    return "".join(f"{n} {a} {b}\n" for n, a, b in runs).encode("latin-1")


def nav(data):
    """The places between which the figures of Kingpin walk: number, then for each x, y, z and up to
    16 neighbours (-1: none). The original also keeps how far each is from all others."""
    version, n = struct.unpack_from("<iH", data)
    size = 68 + (n + 1) // 2
    if version != 4 or 6 + size * n > len(data):
        raise ValueError("unknown kind of map for walking")
    out = [struct.pack("<4sI", b"KNAV", n)]
    for i in range(n):
        at = 6 + size * i
        links = [k if 0 <= k < n and k != i else -1 for k in struct.unpack_from("<16h", data, at + 34)]
        out.append(struct.pack("<3h16h", *(int(max(-32768, min(32767, c))) for c in struct.unpack_from("<3f", data, at + 4)), *links))
    return b"".join(out)
