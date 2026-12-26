"""Reads the two installers: a program with a cabinet (.cab) of Microsoft at its end; the one of Jedi
Academy holds the archives of InstallShield. Nothing of the installers is ever run. GPL-3.0-or-later."""
import hashlib
import struct
import zlib

SPLIT, OBFUSCATED, COMPRESSED, INVALID = 1, 2, 4, 8


class Cabinet:
    """files: path in small letters with / -> (folder, offset, size)"""

    def __init__(self, file):
        self.file = file
        file.seek(0)
        start, before, at = -1, b"", 0
        while start < 0:                    # the first one that has a possible head
            part = file.read(1 << 20)
            if not part or at > 1 << 24:
                raise ValueError("no cabinet in the installer")
            text, find = before + part, -1
            while (find := text.find(b"MSCF\0\0\0\0", find + 1)) >= 0 and start < 0:
                file.seek(at - len(before) + find)
                head = file.read(36)
                if len(head) == 36 and head[24:26] == b"\3\1" and struct.unpack_from("<I", head, 16)[0] < 1 << 24:
                    start = at - len(before) + find
            before, at = text[-64:], at + len(part)
            file.seek(at)
        self.start = start
        first, folders, count, flags = struct.unpack("<16xI6xHHH4x", head)
        if flags & 3:
            raise ValueError("the cabinet goes on in another one")
        file.seek(start + 36)
        extra = 0
        if flags & 4:
            size, extra, self.reserve = struct.unpack("<HBB", file.read(4))
            file.read(size)
        else:
            self.reserve = 0
        self.folders = [struct.unpack("<IHH", file.read(8 + extra)[:8]) for _ in range(folders)]
        file.seek(start + first)
        data, p, self.files = file.read(count * 300), 0, {}
        for _ in range(count):
            size, offset, folder = struct.unpack_from("<IIH", data, p)
            end = data.index(b"\0", p + 16)
            self.files[data[p + 16:end].decode("latin-1").replace("\\", "/").lower().lstrip("/")] = folder, offset, size
            p = end + 1

    def extract(self, targets, step=lambda size: None):
        """targets: name -> open file. Reads each folder once from the start; step gets the bytes read."""
        for n, (at, blocks, kind) in enumerate(self.folders):
            want = sorted((self.files[name][1], self.files[name][2], out) for name, out in targets.items() if self.files[name][0] == n)
            if not want:
                continue
            if kind & 15 > 1:
                raise ValueError("unknown compression of the cabinet")
            self.file.seek(self.start + at)
            place, last, end = 0, b"", max(a + b for a, b, _ in want)
            for _ in range(blocks):
                if place >= end:
                    break
                packed, size = struct.unpack("<4xHH", self.file.read(8))
                self.file.read(self.reserve)
                data = self.file.read(packed)
                if kind & 15:
                    if data[:2] != b"CK":
                        raise ValueError("the cabinet is damaged")
                    d = zlib.decompressobj(-15, zdict=last) if last else zlib.decompressobj(-15)
                    data = last = d.decompress(data[2:], 32768)
                if len(data) != size:
                    raise ValueError("the cabinet is damaged")
                for offset, length, out in want:
                    a, b = max(offset - place, 0), min(offset + length - place, size)
                    if a < b:
                        out.write(data[a:b])
                place += size
                step(packed + 8)
            if place < end:
                raise ValueError("the cabinet is cut off")


class Shield:
    """data1.hdr and dataN.cab of InstallShield 6. opened(name) -> open file"""

    def __init__(self, head, opened):
        self.opened, self.files = opened, {}            # "folder/name" in small letters -> entries, one per language
        magic, version, _, at = struct.unpack_from("<4sIII", head)
        if magic != b"ISc(" or version >> 24 != 1 or version >> 12 & 15 != 6:
            raise ValueError(f"unknown archive {magic} {version:x}")
        table, = struct.unpack_from("<I", head, at + 12)
        folders, count, second = struct.unpack_from("<I8xII", head, at + 28)

        def text(offset):
            start = at + table + offset
            return head[start:head.index(b"\0", start)].decode("latin-1")
        for i in range(count):
            p = at + table + second + 87 * i
            flags, size, _, packed, _, offset, _, md5 = struct.unpack_from("<HIIIIII16s", head, p)
            name, folder = struct.unpack_from("<IH", head, p + 58)
            volume, = struct.unpack_from("<H", head, p + 85)
            if not flags & INVALID and offset and name:
                path = text(struct.unpack_from("<I", head, at + table + 4 * folder)[0]) if folder < folders else ""
                self.files.setdefault((path + "/" + text(name)).replace("\\", "/").lower().lstrip("/"), []).append(
                    (flags, size, packed, offset, md5, volume))

    def extract(self, name, target, step=lambda size: None):
        """writes the first file of this name and checks it"""
        flags, size, packed, offset, md5, volume = self.files[name][0]
        if flags & (SPLIT | OBFUSCATED):
            raise ValueError(f"{name} is stored in an unknown way")
        left, check, written = packed if flags & COMPRESSED else size, hashlib.md5(), 0
        with self.opened(f"data{volume}.cab") as source:
            source.seek(offset)
            while left > 0:
                if flags & COMPRESSED:
                    head = source.read(2)
                    if len(head) < 2:
                        raise ValueError(f"{name} is cut off")
                    part, = struct.unpack("<H", head)
                    data = zlib.decompressobj(-15).decompress(source.read(part), 1 << 20)
                    part += 2
                else:
                    part = min(left, 1 << 16)
                    data = source.read(part)
                    if len(data) < part:
                        raise ValueError(f"{name} is cut off")
                left -= part
                written += len(data)
                check.update(data)
                target.write(data)
                step(part)
        if written != size or check.digest() != md5:
            raise ValueError(f"{name} is damaged")
