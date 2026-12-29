"""The files for the Dreamcast: numbered textures and materials, tables with a name of four letters."""
import struct

import numpy as np

from . import images
from . import pvrtex

OPAQUE, TEST, BLEND, ADD, FILTER = range(5)
TWO_SIDED, MIPMAPS, CLAMP, ENVIRONMENT = 1, 2, 4, 8
NONE = 0xFFFF


class Tables:
    def __init__(self):
        self.parts = {}

    def add(self, tag, data):
        self.parts[tag] = data if isinstance(data, bytes) else data.tobytes()

    def write(self, path, magic=b"REN1"):
        at, table, body = 16 + 12 * len(self.parts), b"", b""
        at = (at + 31) & ~31
        start = at
        for tag, data in self.parts.items():
            table += struct.pack("<4sII", tag.encode(), at, len(data))
            padded = data + bytes(-len(data) % 32)
            body += padded
            at += len(padded)
        head = magic + struct.pack("<III", len(self.parts), at, 0) + table
        with open(path, "wb") as f:
            f.write(head.ljust(start, b"\0") + body)
        return at


class Look:
    """textures and materials of one file"""

    def __init__(self, files, largest=128):
        self.files, self.largest = files, largest
        self.textures, self.materials, self.missing, self.made = {}, {}, set(), {}

    def texture(self, name, light=False, largest=None, alpha=True):
        if not name:
            return NONE
        key = name.lower()
        if key not in self.textures:
            if images_exist(self.files, key):
                self.textures[key] = (len(self.textures), light, largest or self.largest)
            else:
                self.missing.add(key)
                return NONE
        return self.textures[key][0]

    def picture(self, name, image):
        """a texture that is not a file"""
        self.made[name] = image
        self.textures[name] = (len(self.textures), False, max(image.shape[:2]))
        return self.textures[name][0]

    def material(self, texture, kind, flags=0, scroll=(0, 0)):
        key = (texture, kind, flags, round(scroll[0], 3), round(scroll[1], 3))
        return self.materials.setdefault(key, len(self.materials))

    def write(self, tables, path, step=lambda part: None):
        """TEXI and MATL to the tables, the textures to their own file"""
        info, at = b"", 0
        kinds = {}
        for texture, kind, *_ in self.materials:
            kinds.setdefault(texture, set()).add(kind)
        with open(path, "wb") as f:
            for name, (number, light, largest) in self.textures.items():
                step(number / len(self.textures))
                image = self.made[name] if name in self.made else images.load(self.files, name)
                size = min(max(image.shape[0], image.shape[1], 8), 256 if light else largest)
                size = 1 << (size - 1).bit_length()
                image = images.resize(image, size, size)
                if light:               # the bases are very dark on a television
                    image = image.astype(float)
                    image[..., :3] = 255 * (image[..., :3] / 255) ** .72
                a = image[..., 3]
                kind = kinds.get(number, {OPAQUE})
                if light or not kind & {TEST, BLEND} or a.min() > 250:
                    form = pvrtex.RGB565
                elif kind == {TEST} or ((a < 24) | (a > 232)).mean() > .97:
                    form = pvrtex.ARGB1555
                else:
                    form = pvrtex.ARGB4444
                data = pvrtex.encode(image, form, mipmaps=not light, holes=form == pvrtex.ARGB1555)
                data += bytes(-len(data) % 32)
                f.write(data)
                info += struct.pack("<IIHBB", at, len(data), size, form, 0 if light else 1)
                at += len(data)
        tables.add("TEXI", info)
        tables.add("MATL", b"".join(struct.pack("<HBBff", t, k, f, *s) for t, k, f, *s in self.materials))
        return at


def images_exist(files, name):
    stem = name.rsplit(".", 1)[0]
    return stem + ".dds" in files or stem + ".tga" in files


def fixed(values, scale):
    v = np.rint(np.asarray(values) * scale)
    if v.size and (v.min() < -32768 or v.max() > 32767):
        raise ValueError(f"{v.min() / scale} to {v.max() / scale} does not fit")
    return v.astype("<i2")
