"""Reads the CD image of the demo and the archives of its installer (InstallShield 6);
of Spearhead's demo the program that holds this installer.

Nothing of the installer is ever run."""
import hashlib
import struct
import zlib

SECTOR = 2048
SPLIT, OBFUSCATED, COMPRESSED, INVALID = 1, 2, 4, 8


class Iso:
    """The files in the root of an ISO 9660 image: name in capital letters -> (first byte, size)"""

    def __init__(self, file):
        self.file = file
        file.seek(16 * SECTOR)
        head = file.read(SECTOR)
        if head[:6] != b'\1CD001':
            raise ValueError('not an image of a CD')
        first, size = struct.unpack_from('<I4xI', head, 156 + 2)
        file.seek(first * SECTOR)
        folder, self.files, at = file.read(min(size, 1 << 20)), {}, 0
        while at < len(folder):
            length = folder[at]
            if length < 34:                         # an entry never crosses a sector
                at = (at // SECTOR + 1) * SECTOR
                continue
            first, size = struct.unpack_from('<I4xI', folder, at + 2)
            name = folder[at + 33:at + 33 + folder[at + 32]].decode('latin1').split(';')[0].upper()
            if not folder[at + 25] & 2:
                self.files[name] = first * SECTOR, size
            at += length

    def read(self, name):
        first, size = self.files[name]
        self.file.seek(first)
        return self.file.read(size)


class Cabinets:
    """DATA1.HDR and the DATAn.CAB of such an image"""

    def __init__(self, iso):
        self.iso, self.files = iso, {}              # "group-less" name, small letters -> entry
        head = iso.read('DATA1.HDR')
        magic, version, _, at = struct.unpack_from('<4sIII', head)
        if magic != b'ISc(' or version >> 24 != 1 or version >> 12 & 15 != 6:
            raise ValueError(f'unknown archive {magic} {version:x}')
        table, = struct.unpack_from('<I', head, at + 12)
        count, second = struct.unpack_from('<II', head, at + 40)
        for i in range(count):
            flags, size, _, packed, _, offset, _, md5 = struct.unpack_from('<HIIIIII16s', head, at + table + second + 87 * i)
            name, folder = struct.unpack_from('<IH', head, at + table + second + 87 * i + 58)
            volume, = struct.unpack_from('<H', head, at + table + second + 87 * i + 85)
            if flags & INVALID or not offset:
                continue
            start = at + table + name
            text = head[start:head.index(b'\0', start)].decode('latin1').lower()
            self.files.setdefault(text, (flags, size, packed, offset, md5, volume))

    def extract(self, name, target, step=lambda size: None):
        """writes a file and checks it; step: gets the number of bytes read"""
        flags, size, packed, offset, md5, volume = self.files[name.lower()]
        if flags & (SPLIT | OBFUSCATED):
            raise ValueError(f'{name} is stored in an unknown way')
        first, length = self.iso.files[f'DATA{volume}.CAB']
        left = packed if flags & COMPRESSED else size
        if offset + left > length:
            raise ValueError(f'{name} is cut off')
        source, check, written = self.iso.file, hashlib.md5(), 0
        source.seek(first + offset)
        while left > 0:
            if flags & COMPRESSED:
                part, = struct.unpack('<H', source.read(2))
                data = zlib.decompressobj(-15).decompress(source.read(part), 1 << 20)
                part += 2
            else:
                part = min(left, 1 << 16)
                data = source.read(part)
            left -= part
            written += len(data)
            check.update(data)
            target.write(data)
            step(part)
        if written != size or check.digest() != md5:
            raise ValueError(f'{name} is damaged')


class Parts:
    """Pieces of a file by name, like Iso"""

    def __init__(self, file, files):
        self.file, self.files = file, files

    read = Iso.read


# in the program of Spearhead's demo: a packed stream with a second program, and in there a cabinet
STREAM, CABINET = 0x1e5fe, 283964


def setup(path, target, step=lambda size: None):
    """Writes the files of the installer in Spearhead's demo one after the other to target -> Parts"""
    with open(path, 'rb') as f:
        f.seek(STREAM)
        unpack, skip, rest, head = zlib.decompressobj(-15), CABINET, b'', None
        files, left, last, written = {}, [], b'', 0
        while not unpack.eof and (left or head is None):
            block = f.read(1 << 18)
            if not block:
                raise ValueError('the demo is cut off')
            step(len(block))
            try:
                rest += unpack.decompress(block)
            except zlib.error as e:
                raise ValueError(f'the demo is damaged: {e}')
            if skip:
                cut = min(skip, len(rest))
                rest, skip = rest[cut:], skip - cut
            if head is None and not skip and (len(rest) > 65536 or unpack.eof):
                head = 1
                if rest[:4] != b'MSCF':
                    raise ValueError('no cabinet in the demo')
                at, folders, count, flags = *struct.unpack_from('<I', rest, 16), *struct.unpack_from('<HHH', rest, 26)
                start, blocks, kind = struct.unpack_from('<IHH', rest, 36)
                if folders != 1 or flags or kind & 15 != 1:
                    raise ValueError('unknown cabinet')
                for _ in range(count):
                    size, first = struct.unpack_from('<II', rest, at)
                    end = rest.index(b'\0', at + 16)
                    files[rest[at + 16:end].decode('latin1').split('\\')[-1].upper()] = first, size
                    at = end + 1
                rest, left = rest[start:], range(blocks)
            at = 0
            while left and at + 8 <= len(rest):     # every block: check sum, packed and full size, "CK"
                packed, full = struct.unpack_from('<4xHH', rest, at)
                if at + 8 + packed > len(rest):
                    break
                if rest[at + 8:at + 10] != b'CK':
                    raise ValueError('the cabinet is damaged')
                last = zlib.decompressobj(-15, zdict=last).decompress(rest[at + 10:at + 8 + packed])
                if len(last) != full:
                    raise ValueError('the cabinet is damaged')
                target.write(last)
                written += full
                at += 8 + packed
                left = left[1:]
            rest = rest[at:]
    if left or head is None or any(first + size > written for first, size in files.values()):
        raise ValueError('the demo is cut off')
    return Parts(target, files)
