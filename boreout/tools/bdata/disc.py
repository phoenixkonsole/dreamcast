"""The player's own GameCube disc image: plain ISO/GCM or RVZ/WIA, and the file system on it.

RVZ is described in Dolphin's docs/WiaAndRvz.md. Only what GameCube discs use is read here:
no Wii partitions. Compression: none, bzip2, LZMA, LZMA2, Zstandard.
"""
import bz2
import lzma
import struct


class DiscError(ValueError):
    pass


def _zstd():
    try:
        from compression import zstd            # Python 3.14 and later
        return zstd.decompress
    except ImportError:
        pass
    try:
        import zstandard
        return lambda data: zstandard.ZstdDecompressor().decompressobj().decompress(data)
    except ImportError:
        raise DiscError("This RVZ needs the Python package zstandard") from None


class Junk:
    """The padding of GameCube discs is a lagged Fibonacci sequence; RVZ stores only its seed."""
    K, J = 521, 32

    def __init__(self, seed):
        words = list(struct.unpack(">17I", seed))
        for i in range(17, self.K):
            words.append(((words[i - 17] << 23) ^ (words[i - 16] >> 9) ^ words[i - 1]) & 0xFFFFFFFF)
        self.words = words
        for _ in range(4):
            self._forward()
        self._bytes()

    def _forward(self):
        w, k, j = self.words, self.K, self.J
        for i in range(j):
            w[i] ^= w[i + k - j]
        for i in range(j, k):
            w[i] ^= w[i - j]

    def _bytes(self):
        out = bytearray()
        for x in self.words:
            out += bytes(((x >> 24) & 255, (x >> 18) & 255, (x >> 8) & 255, x & 255))
        self.block = bytes(out)

    def read(self, skip, size):
        out, pos = bytearray(), skip
        while pos >= len(self.block):
            pos -= len(self.block)
            self._forward()
            self._bytes()
        while len(out) < size:
            out += self.block[pos:pos + size - len(out)]
            pos = 0
            if len(out) < size:
                self._forward()
                self._bytes()
        return bytes(out)


class Rvz:
    def __init__(self, handle):
        self.f = handle
        handle.seek(0)
        head = handle.read(0x48)
        self.rvz = head[:4] == b"RVZ\x01"
        size2, = struct.unpack_from(">I", head, 0x0C)
        self.size, = struct.unpack_from(">Q", head, 0x24)
        d = handle.read(size2)
        kind, self.method, _, self.chunk = struct.unpack_from(">IIiI", d, 0)
        if kind != 1:
            raise DiscError("Not a GameCube disc")
        self.head = d[0x10:0x90]
        raw_n, raw_off, raw_size, grp_n, grp_off, grp_size = struct.unpack_from(">IQIIQI", d, 0xB4)
        self.props = d[0xD5:0xD5 + d[0xD4]]
        entry = 12 if self.rvz else 8
        raw = self._unpack(self._at(raw_off, raw_size), raw_n * 24)
        grp = self._unpack(self._at(grp_off, grp_size), grp_n * entry)
        self.areas = [struct.unpack_from(">QQII", raw, i * 24) for i in range(raw_n)]
        self.groups = [struct.unpack_from(">III" if self.rvz else ">II", grp, i * entry) for i in range(grp_n)]
        self.cache = {}

    def _at(self, off, size):
        self.f.seek(off)
        return self.f.read(size)

    def _unpack(self, data, size=None):
        m = self.method
        if m == 0:
            return data
        if m == 2:
            return bz2.decompress(data)
        if m in (3, 4):
            p = self.props
            if m == 3:
                d = p[0]
                f = {"id": lzma.FILTER_LZMA1, "lc": d % 9, "lp": d // 9 % 5, "pb": d // 45, "dict_size": struct.unpack_from("<I", p, 1)[0]}
            else:
                f = {"id": lzma.FILTER_LZMA2, "dict_size": 0xFFFFFFFF if p[0] == 40 else (2 | p[0] & 1) << (p[0] // 2 + 11)}
            return lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[f]).decompress(data)
        if m == 5:
            return _zstd()(data)
        raise DiscError(f"RVZ compression {m} is not supported")

    def _group(self, index, start, size):
        if index in self.cache:
            return self.cache[index]
        g = self.groups[index]
        length = g[1] & 0x7FFFFFFF if self.rvz else g[1]
        if not length:
            out = bytes(size)
        else:
            data = self._at(g[0] * 4, length)
            if not self.rvz or g[1] >> 31:
                data = self._unpack(data)
            if self.rvz and g[2]:
                data = self._junk(data[:g[2]], start)
            out = data[:size].ljust(size, b"\0")
        if len(self.cache) > 32:
            self.cache.pop(next(iter(self.cache)))
        self.cache[index] = out
        return out

    @staticmethod
    def _junk(data, start):
        out, pos = bytearray(), 0
        while pos + 4 <= len(data):
            n, = struct.unpack_from(">I", data, pos)
            pos += 4
            if n >> 31:
                n &= 0x7FFFFFFF
                out += Junk(data[pos:pos + 68]).read((start + len(out)) % 0x8000, n)
                pos += 68
            else:
                out += data[pos:pos + n]
                pos += n
        return bytes(out)

    def read(self, off, size):
        out = bytearray()
        while size > 0:
            if off < 0x80:
                part = self.head[off:off + size]
            else:
                for start, length, first, _ in self.areas:
                    base = start & ~0x7FFF
                    end = start + length
                    if base <= off < end:
                        i = (off - base) // self.chunk
                        at = base + i * self.chunk
                        block = self._group(first + i, at, min(self.chunk, end - at))
                        part = block[off - at:off - at + size]
                        break
                else:
                    raise DiscError(f"Position {off:#x} is not in the image")
            if not part:
                raise DiscError(f"The image ends at {off:#x}")
            out += part
            off += len(part)
            size -= len(part)
        return bytes(out)


class Plain:
    def __init__(self, handle):
        self.f = handle

    def read(self, off, size):
        self.f.seek(off)
        return self.f.read(size)


class Disc:
    """files: path -> (offset, size). Paths keep the spelling of the disc."""

    def __init__(self, path):
        self.f = open(path, "rb")
        magic = self.f.read(4)
        self.image = Rvz(self.f) if magic in (b"RVZ\x01", b"WIA\x01") else Plain(self.f)
        head = self.image.read(0, 0x440)
        if head[0x1C:0x20] != b"\xC2\x33\x9F\x3D":
            self.f.close()
            raise DiscError("Not a GameCube disc")
        self.id = head[:6].decode("latin-1")
        self.title = head[0x20:0x400].split(b"\0")[0].decode("latin-1")
        fst_off, fst_size = struct.unpack_from(">II", head, 0x424)
        fst = self.image.read(fst_off, fst_size)
        count, = struct.unpack_from(">I", fst, 8)
        names = fst[count * 12:]
        self.files, stack = {}, [(count, "")]
        for i in range(1, count):
            while i >= stack[-1][0]:
                stack.pop()
            word, a, b = struct.unpack_from(">III", fst, i * 12)
            at = word & 0xFFFFFF
            name = stack[-1][1] + names[at:names.index(b"\0", at)].decode("latin-1")
            if word >> 24:
                stack.append((b, name + "/"))
            else:
                self.files[name] = (a, b)

    def read(self, name, start=0, size=None):
        off, length = self.files[name]
        length = max(0, length - start)
        return self.image.read(off + start, length if size is None else min(size, length))

    def close(self):
        self.f.close()
