"""The ways of the enemies (maps/*.pth) as the game keeps them: "CSVG", the size, then LZO1X.
The console has no room for the packed and the unpacked ones at once, so they are stored as they are:
the pk3 packs them, too, and can be read piece by piece."""
import struct


def unpacked(data):
    if data[:4] != b'CSVG':
        return data
    size, = struct.unpack_from('<I', data, 4)
    out = lzo(data[8:])
    if len(out) != size:
        raise ValueError(f'ways of the enemies: {len(out)} instead of {size} bytes')
    return out


def lzo(data):
    out, at = bytearray(), 0

    def length(first):
        nonlocal at
        n = first
        while not data[at]:
            n += 255
            at += 1
        at += 1
        return n + data[at - 1]

    def literal(n):
        nonlocal at
        out.extend(data[at:at + n])
        at += n

    def copy(back, n):
        start = len(out) - back
        if start < 0:
            raise ValueError('ways of the enemies: damaged')
        if back >= n:
            out.extend(out[start:start + n])
        else:
            out.extend((out[start:] * (n // back + 1))[:n])

    after = 0                                       # so many letters came right before: 4 stands for a long run
    if data[0] > 17:
        after = data[0] - 17
        at = 1
        literal(after)
        after = min(after, 4)
    while True:
        t = data[at]
        at += 1
        if t < 16:
            if not after:
                literal((t or length(15)) + 3)
                after = 4
                continue
            copy(1 + (2048 if after == 4 else 0) + (t >> 2) + (data[at] << 2), 3 if after == 4 else 2)
            at += 1
        elif t >= 64:
            copy(1 + (t >> 2 & 7) + (data[at] << 3), (t >> 5) + 1)
            at += 1
        else:
            n = (t & 31 or length(31)) if t >= 32 else (t & 7 or length(7))
            back = (data[at] | data[at + 1] << 8) >> 2
            at += 2
            if t < 32:
                back += (t & 8) << 11
                if not back:
                    return bytes(out)
                back += 0x4000
            else:
                back += 1
            copy(back, n + 2)
        after = data[at - 2] & 3
        literal(after)
