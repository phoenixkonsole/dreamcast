"""Where the PC version keeps its files. (c) 2026 Pascal Papara, GPL v3.

Installer of the demo: a program, u32, then file after file; behind each its name with a zero, u32 length of that, u32 bytes, u32 number.
dvdroot.dat, bgm.dat: "SONICHEROESDAT", at 16 u32 count, places of the names, of the folders (32 bytes each) and of the data; at 32 where each
file begins in the data; the last goes to the end.
.one: u32 0, u32 bytes - 12, u32 version of RenderWare; chunk 1: 256 names of 64 bytes; then u32 number of the name, u32 bytes, u32 version, PRS.
Any file may be packed as a whole: "PRS ", then PRS."""
import os
import struct


def text(b):
    return b.split(b"\0", 1)[0].decode("ascii", "replace")


def safe(name):
    """a name as a path that stays in its folder"""
    parts = [p for p in name.replace("\\", "/").split("/") if p not in ("", ".")]
    if not parts or ".." in parts or ":" in name:
        raise ValueError(f"a file has a strange name: {name!r}")
    return "/".join(parts)


def installer(f):
    """name: place, bytes. f: the opened program; nothing in it is run"""
    end, out = f.seek(0, 2), {}
    f.seek(0)
    head = f.read(4096)
    if head[:2] != b"MZ":
        raise ValueError("this is not the installer of the demo")
    pe, = struct.unpack_from("<I", head, 60)
    if head[pe:pe + 4] != b"PE\0\0":
        raise ValueError("this is not the installer of the demo")
    count, extra = struct.unpack_from("<H", head, pe + 6)[0], struct.unpack_from("<H", head, pe + 20)[0]
    start = max(sum(struct.unpack_from("<2I", head, pe + 24 + extra + 40 * i + 16)) for i in range(count)) + 4
    while end > start:
        f.seek(max(end - 272, 0))
        tail = f.read(end - f.tell())
        if len(tail) < 12:
            raise ValueError("this is not the installer of the demo")
        length, size, _ = struct.unpack("<3I", tail[-12:])
        end -= 12 + length + size
        if not 1 < length <= 260 or end < start:
            raise ValueError("this is not the installer of the demo")
        out[safe(text(tail[-12 - length:-12]))] = end, size
    return out


def licence(path):
    """what the installer of the demo asks to agree to, in English; it lies in its program as text of 16 bits"""
    with open(path, "rb") as f:
        head = f.read(1 << 20)
    begin = head.find("PLEASE READ THE FOLLOWING END USER LICENSE AGREEMENT".encode("utf-16-le"))
    last = "Legal Department.".encode("utf-16-le")
    end = head.find(last, begin)
    if begin < 0 or end < 0:
        raise ValueError("this is not the installer of the demo")
    return head[begin:end + len(last)].decode("utf-16-le", "replace").replace("\0", "\n").replace("\r\n", "\n")


def container(data):
    """name with folder: content"""
    if data[:16] != b"SONICHEROESDAT\0\0":
        raise ValueError("not a container of the PC version")
    count, names, folders, body = struct.unpack_from("<4I", data, 16)
    place = [*struct.unpack_from(f"<{count}I", data, 32), len(data) - body]
    if place != sorted(place):
        raise ValueError("the container is cut off")
    out = {}
    for i in range(count):
        folder = text(data[folders + 32 * i:folders + 32 * i + 32])
        out[safe(folder + "/" + text(data[names + 32 * i:names + 32 * i + 32]))] = data[body + place[i]:body + place[i + 1]]
    return out


def prs(data, most=1 << 27):
    """unpacks what Sega's PRS has packed"""
    out, at, bits, left = bytearray(), 0, 0, 0
    try:
        while True:
            def bit():
                nonlocal at, bits, left
                if not left:
                    bits, left = data[at], 8
                    at += 1
                b = bits & 1
                bits >>= 1
                left -= 1
                return b
            if bit():
                out.append(data[at])
                at += 1
                continue
            if bit():
                low, high = data[at], data[at + 1]
                at += 2
                if not low | high:
                    return bytes(out)
                back, size = (high << 5 | low >> 3) - 0x2000, (low & 7) + 2
                if size == 2:
                    size = data[at] + 1
                    at += 1
            else:
                size = bit() << 1
                size += bit() + 2
                back = data[at] - 0x100
                at += 1
            if -back > len(out) or len(out) + size > most:
                raise ValueError("packed data is damaged")
            if -back >= size:
                out += out[back:len(out) + back + size]
            else:
                out += (bytes(out[back:]) * (size // -back + 1))[:size]
    except IndexError:
        raise ValueError("packed data is cut off") from None


def one(data):
    """[(name, content)] of a .one file, unpacked; a name may be there twice"""
    zero, size, version, kind, length, _ = struct.unpack_from("<6I", data)
    if zero or kind != 1 or length % 64 or 24 + length > len(data) or size + 12 > len(data):
        raise ValueError("not a .one file")
    names = [text(data[24 + 64 * i:88 + 64 * i]) for i in range(length // 64)]
    at, end, out = 24 + length, size + 12, []
    while at + 12 <= end:
        name, packed, _ = struct.unpack_from("<3I", data, at)
        at += 12
        if at + packed > end or name >= len(names):
            raise ValueError("the .one file is cut off")
        out.append((names[name], prs(data[at:at + packed])))
        at += packed
    return out


class Files:
    """all files of a game: an installer, or a folder of the game with dvdroot (full version) or dvdroot.dat (demo). Names are in small letters"""
    def __init__(self, path):
        self.packed, self.loose, self._programs = {}, {}, []
        if os.path.isfile(path):
            with open(path, "rb") as f:
                have = installer(f)
                for n in ("dvdroot.dat", "bgm.dat"):
                    if n not in have:
                        raise ValueError(f"{n} is not in this installer")
                    f.seek(have[n][0])
                    self._add(f.read(have[n][1]))
                self._programs = [(path, *have[n]) for n in have if n.lower().endswith(".exe")]
        else:
            for n in os.listdir(path):
                full = os.path.join(path, n)
                if n.lower() in ("dvdroot.dat", "bgm.dat"):
                    with open(full, "rb") as f:
                        self._add(f.read())
                elif n.lower().endswith(".exe") and os.path.isfile(full):
                    self._programs.append((full, 0, os.path.getsize(full)))
                elif n.lower() == "dvdroot" and os.path.isdir(full):
                    for folder, _, files in os.walk(full):
                        for m in files:
                            whole = os.path.join(folder, m)
                            self.loose[os.path.relpath(whole, full).replace(os.sep, "/").lower()] = whole
        if not self.packed and not self.loose:
            raise ValueError("no dvdroot or dvdroot.dat is there")

    def _add(self, data):
        self.packed.update((n.lower().removeprefix("dvdroot/"), b) for n, b in container(data).items())

    def programs(self):
        """the content of the programs that come with the game; they are only read"""
        for path, at, size in self._programs:
            with open(path, "rb") as f:
                f.seek(at)
                yield f.read(min(size, 1 << 25))

    def names(self):
        return sorted({*self.packed, *self.loose})

    def path(self, name):
        """where it is on this computer, or None: it is within another file"""
        return self.loose.get(name) if name not in self.packed else None

    def read(self, name):
        """the content, unpacked"""
        if name in self.packed:
            data = self.packed[name]
        else:
            with open(self.loose[name], "rb") as f:
                data = f.read()
        return prs(data[4:]) if data[:4] == b"PRS " else data
