"""The file system of Xbox discs (XDVDFS): reading and writing.

(c) 2026 Pascal Papara. GPL v3 or later."""
import io
import os
import struct

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
# where the part for games begins: a rip with only that part, and complete discs of several kinds
STARTS = (0, 0x18300000, 0xFD90000, 0x2080000)


class XdvdfsError(ValueError):
    pass


class Entry:
    """A file: its path on the disc, where its data is, and how long it is."""

    def __init__(self, path, offset, size):
        self.path, self.offset, self.size = path, offset, size


class Part:
    """A part of a file, for write(): of another image, for example."""

    def __init__(self, path, offset, size):
        self.path, self.offset, self.size = path, offset, size


def find_start(f):
    """Where the file system begins in the open file f, or None."""
    for start in STARTS:
        f.seek(start + 32 * SECTOR)
        if f.read(20) == MAGIC:
            return start
    return None


def read_tree(f):
    """All files of an image."""
    start = find_start(f)
    if start is None:
        raise XdvdfsError("no Xbox disc")
    f.seek(start + 32 * SECTOR + 20)
    root, size = struct.unpack("<II", f.read(8))
    out, todo, seen = [], [("", root, size)], set()
    while todo:
        path, sector, size = todo.pop()
        if sector in seen or size > 16 << 20:
            continue
        seen.add(sector)
        f.seek(start + sector * SECTOR)
        data = f.read(size)
        offsets, done = [0], set()
        while offsets:
            o = offsets.pop()
            if o in done or o + 14 > len(data):
                continue
            done.add(o)
            left, right, where, length, attr, n = struct.unpack_from("<HHIIBB", data, o)
            if left == 0xFFFF:
                continue
            name = data[o + 14:o + 14 + n].decode("latin-1")
            if left:
                offsets.append(left * 4)
            if right:
                offsets.append(right * 4)
            if not name or "/" in name or "\\" in name or name in (".", ".."):
                continue
            if attr & 16:
                if length:
                    todo.append((path + name + "/", where, length))
            else:
                out.append(Entry(path + name, start + where * SECTOR, length))
    return sorted(out, key=lambda e: e.path.lower())


def _table(names):
    """Places of the entries of a folder, as a balanced tree that begins with its root."""
    names = sorted(names, key=lambda n: n.upper().encode("latin-1", "replace"))
    order, children = [], {}

    def build(lo, hi):
        if lo >= hi:
            return None
        mid = (lo + hi) // 2
        order.append(names[mid])
        children[names[mid]] = (build(lo, mid), build(mid + 1, hi))
        return names[mid]
    build(0, len(names))
    at, places = 0, {}
    for name in order:
        n = (14 + len(name.encode("latin-1", "replace")) + 3) & ~3
        if at // SECTOR != (at + n - 1) // SECTOR:          # none lies across the end of a sector
            at = (at + SECTOR - 1) // SECTOR * SECTOR
        places[name] = at
        at += n
    return places, children, at


def write(f, files, step=lambda n: None):
    """Writes an image to the open file f. files: path on the disc -> bytes, the path of a file,
    or a Part of a file."""
    tree = {}
    for path, source in files.items():
        parts, folder = [p for p in path.replace("\\", "/").split("/") if p], tree
        for p in parts[:-1]:
            folder = folder.setdefault(p, {})
            if not isinstance(folder, dict):
                raise XdvdfsError("%s is a file and a folder" % path)
        folder[parts[-1]] = source if not isinstance(source, dict) else b""
    folders, sector = [], 33

    def place(folder):                                      # all folders first, close together
        nonlocal sector
        places, children, size = _table(folder)
        size = max(size, 1)
        me = [folder, places, children, sector, (size + SECTOR - 1) // SECTOR * SECTOR, {}]
        sector += me[4] // SECTOR
        folders.append(me)
        for name, v in folder.items():
            if isinstance(v, dict):
                me[5][name] = place(v)
        return me
    place(tree)
    data = []
    for folder, places, children, where, size, subs in folders:
        table = bytearray(b"\xFF" * size)
        for name, at in places.items():
            v = folder[name]
            left, right = (places[c] // 4 if c else 0 for c in children[name])
            if isinstance(v, dict):
                start, length, attr = subs[name][3], subs[name][4], 16
            else:
                length = len(v) if isinstance(v, (bytes, bytearray)) else v.size if isinstance(v, Part) else os.path.getsize(v)
                start, attr = sector, 32
                sector += (length + SECTOR - 1) // SECTOR
                data.append((start, v))
            raw = name.encode("latin-1", "replace")
            struct.pack_into("<HHIIBB", table, at, left, right, start, length, attr, len(raw))
            table[at + 14:at + 14 + len(raw)] = raw
        f.seek(where * SECTOR)
        f.write(table)
    head = bytearray(SECTOR)
    head[:20] = MAGIC
    struct.pack_into("<II", head, 20, folders[0][3], folders[0][4])
    head[0x7EC:0x800] = MAGIC
    f.seek(32 * SECTOR)
    f.write(head)
    for start, v in data:
        f.seek(start * SECTOR)
        with (io.BytesIO(v) if isinstance(v, (bytes, bytearray)) else open(v.path if isinstance(v, Part) else v, "rb")) as s:
            left = None
            if isinstance(v, Part):
                s.seek(v.offset)
                left = v.size
            while left != 0:
                block = s.read(1 << 20 if left is None else min(left, 1 << 20))
                if not block:
                    break
                f.write(block)
                left = None if left is None else left - len(block)
                step(len(block))
    f.seek(0, 2)
    end = max(sector * SECTOR, f.tell())
    f.truncate((end + SECTOR - 1) // SECTOR * SECTOR)
