"""Writes the image of an SD card with a FAT16 file system and long names, for the emulators of consoles that have such a card.

(c) 2027 Pascal Papara. Licensed under the GPL v3 like the program.
"""

from __future__ import annotations

import os
import re
import struct

DATE = (2027 - 1980) << 9 | 1 << 5 | 1


def _short(name: str, used: set[bytes]) -> tuple[bytes, bool]:
    """the name of eight and three letters, and whether the long one is needed, too"""
    stem, dot, end = name.rpartition(".") if "." in name.strip(".") else (name, "", "")
    clean = [re.sub(r"[^A-Z0-9!#$%&'()@^_`{}~-]", "", p.upper().replace(" ", "")) for p in (stem, end)]
    if f"{clean[0]}{dot}{clean[1]}" == name and len(clean[0]) <= 8 and len(clean[1]) <= 3 and clean[0]:
        short = clean[0].ljust(8).encode() + clean[1].ljust(3).encode()
        if short not in used:
            used.add(short)
            return short, False
    for n in range(1, 1000000):
        tail = "~%d" % n
        short = ((clean[0][:8 - len(tail)] or "_") + tail).ljust(8).encode() + clean[1][:3].ljust(3).encode()
        if short not in used:
            used.add(short)
            return short, True
    raise ValueError("too many files")


def _entries(name: str, used: set[bytes], attribute: int, cluster: int, size: int) -> bytes:
    short, long = _short(name, used)
    out = b""
    if long:
        check = 0
        for b in short:
            check = ((check & 1) << 7 | check >> 1) + b & 255
        text = name.encode("utf-16-le")
        if len(text) % 26:
            text = (text + b"\0\0").ljust(-(-(len(text) + 2) // 26) * 26, b"\xff") if len(text) % 26 != 24 else text + b"\0\0"
        parts = [text[i:i + 26] for i in range(0, len(text), 26)]
        for i in range(len(parts), 0, -1):
            p = parts[i - 1]
            out += bytes([i | (64 if i == len(parts) else 0)]) + p[:10] + bytes([15, 0, check]) + p[10:22] + b"\0\0" + p[22:]
    return out + short + struct.pack("<BBBHHHHHHHI", attribute, 0, 0, 0, DATE, DATE, 0, 0, DATE, cluster, size)


def write(target: str, files: dict[str, str], room: int = 1 << 20, check=lambda: None):
    """files: path on the card -> file. room: bytes that stay free for what programs write"""
    tree: dict = {}
    for path in sorted(files, key=str.lower):
        at = tree
        *folders, own = path.split("/")
        for f in folders:
            at = at.setdefault(next((k for k in at if k.lower() == f.lower()), f), {})
        at[own] = files[path]
    sizes = {p: os.path.getsize(p) for p in files.values()}

    def names(folder):                          # bytes of a folder, more rather than less
        return 64 + sum(32 * (2 + (len(n.encode("utf-16-le")) + 25) // 26) for n in folder)

    def clusters(folder, c):
        return sum((-(-max(names(v), 1) // c) + clusters(v, c)) if isinstance(v, dict) else -(-sizes[v] // c) for v in folder.values())
    for shift in range(9, 16):
        c = 1 << shift
        count = max(clusters(tree, c) + -(-room // c), 4200)
        if count < 65000:
            break
    else:
        raise ValueError("too much data")
    root = -(-max(names(tree) // 32 + 64, 512) // 16) * 16
    fat = -(-(count + 2) * 2 // 512)
    data = 1 + 2 * fat + root // 16
    total = data + count * (c // 512)
    table, nxt = [0xFFF8, 0xFFFF], 2

    def chain(size):
        nonlocal nxt
        n = -(-size // c)
        if not n:
            return 0
        table.extend(range(nxt + 1, nxt + n))
        table.append(0xFFFF)
        nxt += n
        return nxt - n
    with open(target, "wb") as o:
        o.truncate(total * 512)

        def put(cluster, blob):
            o.seek((data + (cluster - 2) * (c // 512)) * 512)
            o.write(blob)

        def folder(items, own, above):
            out, used = b"", set()
            if own:
                out = b"".join(n.ljust(11) + struct.pack("<BBBHHHHHHHI", 16, 0, 0, 0, DATE, DATE, 0, 0, DATE, k, 0) for n, k in ((b".", own), (b"..", above)))
            for name, v in items.items():
                if isinstance(v, dict):
                    at = chain(names(v))
                    put(at, folder(v, at, own))
                    out += _entries(name, used, 16, at, 0)
                    continue
                check()
                at = chain(sizes[v])
                out += _entries(name, used, 32, at, sizes[v])
                if at:
                    with open(v, "rb") as f:
                        o.seek((data + (at - 2) * (c // 512)) * 512)
                        left = sizes[v]
                        while left:
                            b = f.read(min(left, 1 << 20))
                            if not b:
                                break
                            o.write(b)
                            left -= len(b)
            return out
        top = folder(tree, 0, 0)
        o.seek((1 + 2 * fat) * 512)
        o.write(top)
        o.seek(0)
        o.write(b"\xeb\x3c\x90MSDOS5.0" + struct.pack("<HBHBHHBHHHII", 512, c // 512, 1, 2, root, total if total < 65536 else 0, 0xF8, fat, 63, 255, 0, total if total >= 65536 else 0)
                + struct.pack("<BBBI", 0x80, 0, 0x29, 0x20270101) + b"SD CARD    FAT16   " + bytes(448) + b"\x55\xaa")
        fats = struct.pack("<%dH" % len(table), *table).ljust(fat * 512, b"\0")
        o.write(fats + fats)
