"""The chain of blocks in the track files (.PSW, .p1w) of the player's disc.

A head of 16 bytes ends right before each block: address in memory, size, kind, 0. Sizes are whole sectors
of 2 KB and the head of the next block is in the last 16 bytes of the one before.
"""
import struct
from dataclasses import dataclass

TEXTURE, OBJECTS, SEGMENT = 2, 3, 4


@dataclass
class Block:
    at: int             # in the file
    base: int           # address the pointers in it count from
    size: int
    kind: int
    data: bytes

    def u(self, o):
        return struct.unpack_from(">I", self.data, o)[0]

    def off(self, address):
        o = address - self.base
        return o if 0 <= o < self.size else None


def blocks(data):
    o = 0x7F0
    while o + 16 <= len(data):
        base, size, kind, zero = struct.unpack_from(">4I", data, o)
        if zero or not 0x80000000 <= base < 0x81800000 or not size or size % 0x800 or o + 16 + size > len(data):
            break
        yield Block(o + 16, base, size, kind, data[o + 16:o + 16 + size])
        o += size
