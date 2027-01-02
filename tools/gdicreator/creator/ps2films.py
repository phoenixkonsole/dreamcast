"""Films and empty space out of an image of a PS2 disc.

(c) 2027 Pascal Papara. Licensed under the GPL v3 like the program.

Many games know by heart in which sector their files lie. So nothing moves: the image keeps the numbers of its sectors, only
what nobody needs is not stored. DISC.MAP says where the rest is, all in words of 32 bits: "P2M1", how many parts there are,
sectors of the whole image, how many films, for each part its first sector, its length and its place in DISC.ISO, and for
each film the same with its length in bytes. What is in no part is full of zeros. The emulator reads it in ps2/sys/origin.c.

A film is not taken away but cut: its first pictures stay, but black, with a proper end. A game that plays it goes on at once. Known
are films of Sony (PSS: MPEG-2 with sound) and of Electronic Arts (MPC). Others stay as they are. Either that is all, or the
whole film lies behind the image: then the emulator plays it, at full speed, when the game begins to read it (ps2/sys/film.c).
"""

from __future__ import annotations

import mmap
import re
import struct

SECTOR = 2048
SMALL = 256 << 10                               # shorter films stay
HEAD = 6 << 20                                  # the first pictures are in here
STAY = 16                                       # pictures of a film that the game gets: with 10 some wait forever for more
GAP = 16                                        # so many empty sectors are worth a part of their own
MOST = 4000                                     # parts, ps2/sys/origin.c has room for them


def _packets(data: bytes):
    """of an MPEG-2 program stream: place, kind, length"""
    i = 0
    while i + 14 <= len(data) and data[i:i + 3] == b"\0\0\1":
        kind = data[i + 3]
        if kind == 0xB9:
            yield i, kind, 4
            return
        n = 14 + (data[i + 13] & 7) if kind == 0xBA else 6 + (data[i + 4] << 8 | data[i + 5])
        if i + n > len(data):
            return
        yield i, kind, n
        i += n
        while data[i:i + 4] == b"\0\0\0\0":
            i += 4


def _bits(text: str) -> bytes:
    return int(text.ljust(-(-len(text) // 8) * 8, "0"), 2).to_bytes(-(-len(text) // 8), "big")


def _black(wide: int, high: int, kind: int, ext: bytes) -> list[bytes] | None:
    """the slices of a black picture. kind 1 stands for itself, 2 and 3 are the same as the picture before. ext: what its header says"""
    flags = int.from_bytes(ext[2:5], "big")
    precision, structure, whole, hidden, table = flags >> 18 & 3, flags >> 16 & 3, flags >> 14 & 1, flags >> 13 & 1, flags >> 11 & 1
    if kind not in (1, 2, 3) or structure != 3 or hidden or precision == 3:
        return None
    if kind == 1:
        end, size = "0110" if table else "10", 7 + precision
        rest = ("11" if whole else "110"), ("100" + end) * 3 + ("00" + end) * 2      # no other brightness than the block before, no colour
        first = "1" * (size - 2) + "0" + format((1 << size) - 1 - (112 << precision), "0%db" % size) + end
        line = rest[0] + first + rest[1] + (rest[0] + "100" + end + rest[1]) * (wide - 1)
    else:
        line = ("1" + ("001" if kind == 2 else "0010") + ("" if whole else "10") + "11") * wide      # it has not moved
    line = _bits("000100" + line)
    return [b"\0\0\1" + bytes([row + 1]) + line for row in range(high)]


def _blacken(out: bytearray, places: list[tuple[int, int]]) -> None:
    """Makes the pictures black that are there, in MPEG-2 at the places (begin, end) in out: a game shows the last one until it has
    something else, and when the emulator has played the film nobody wants to see its beginning again. Or leaves all as it was"""
    film = b"".join(out[a:b] for a, b in places)
    new, wide, high, done = bytearray(), 0, 0, 0
    marks = [(m.start(), film[m.start() + 3]) for m in re.finditer(b"\0\0\1[\0-\xff]", film, re.S)]
    kind, ext, slices = 0, None, None
    for at, code in marks + [(len(film), 0xB7)]:
        if 1 <= code <= 0xAF:
            if slices is None:
                slices = at
            continue
        if slices is not None:                  # the end of a picture
            black = _black(wide, high, kind, ext) if ext and wide else None
            if black is None:
                return
            new += film[done:slices] + b"".join(black[:-1])
            new += bytes(max(at - len(new) - len(black[-1]), 0)) + black[-1]       # behind the last line some games wait for more
            done, slices, ext = at, None, None
        if code == 0xB3 and at + 7 <= len(film):
            size = int.from_bytes(film[at + 4:at + 7], "big")
            wide, high = (size >> 12) + 15 >> 4, (size & 4095) + 15 >> 4
        elif code == 0xB5 and at + 9 <= len(film):
            if film[at + 4] >> 4 == 1 and not film[at + 5] & 8:                     # with lines in between: always an even number
                high += high & 1
            elif film[at + 4] >> 4 == 8:
                ext = film[at + 4:at + 9]
        elif code == 0 and at + 6 <= len(film):
            kind = film[at + 5] >> 3 & 7
    new += film[done:]
    if len(new.rstrip(b"\0")) > len(film):
        return                                  # no room
    new = new[:len(film)]
    for a, b in places:
        out[a:b], new = new[:b - a], new[b - a:]


def cut_pss(data: bytes) -> bytes | None:
    """the first pictures of a film of Sony. data: its beginning"""
    if data[:5] != b"\0\0\1\xba\x44":
        return None
    out, pictures, sound, place, films = bytearray(), 0, 0, None, []
    for i, kind, n in _packets(data):
        if kind == 0xB9:
            return None                         # it is that short already
        part = bytearray(data[i:i + n])
        start = 9 + part[8] if kind not in (0xBA, 0xBB) and n > 9 else n
        if kind == 0xE0:
            for m in re.finditer(b"\0\0\1\0", part[start:]):
                pictures += 1
                if pictures > STAY:
                    at = start + m.start()
                    before = max(part.rfind(b"\0\0\1" + c, start, at) for c in (b"\xb3", b"\xb8"))      # it may have a header
                    at = before if before >= 0 and b"\0\0\1\1" not in part[before:at] else at
                    if at + 4 > n:
                        return None
                    part[at:] = b"\0\0\1\xb7".ljust(n - at, b"\0")
                    films.append((len(out) + start, len(out) + n))
                    out += part + b"\0\0\1\xb9"
                    _blacken(out, films)
                    if place is not None:       # the sound says how long it is
                        struct.pack_into("<I", out, place, sound)
                    return bytes(out)
            films.append((len(out) + start, len(out) + n))
        elif kind == 0xBD:
            start += 4                          # the number of the track
            if place is None and part[start:start + 4] == b"SShd":
                body = part.find(b"SSbd", start)
                if 0 <= body and body + 8 <= n:
                    place = len(out) + body + 4
                    start = body + 8
            sound += max(n - start, 0)
        out += part
    return None


def cut_ea(data: bytes) -> bytes | None:
    """the same of Electronic Arts: pieces with a name and a length"""
    if data[:4] != b"SCHl":
        return None
    out, pictures, pieces, samples, count, films = bytearray(), 0, 0, 0, None, []
    i = 0
    while i + 12 <= len(data):
        name, n = data[i:i + 4], struct.unpack_from("<I", data, i + 4)[0]
        if n < 12 or i + n > len(data) or name not in (b"SCHl", b"SCCl", b"SCDl", b"MPCh"):
            return None
        part = data[i:i + n]
        if name == b"MPCh":
            pictures += part.count(b"\0\0\1\0")
            if pictures > STAY:
                break
            films.append((len(out) + 8, len(out) + n))
        elif name == b"SCCl":
            count = len(out) + 8
        elif name == b"SCDl":
            pieces += 1
            samples += struct.unpack_from("<I", part, 8)[0]
        out += part
        i += n
    else:
        return None
    if not films:
        return None
    _blacken(out, films)
    if count is not None:
        struct.pack_into("<I", out, count, pieces)
    at = out.find(b"\x85\x03", 8, 128)          # how many samples there are, in three bytes
    if at >= 0:
        out[at + 2:at + 5] = samples.to_bytes(3, "big")
    return bytes(out) + (b"SCEl" + struct.pack("<I", 128)).ljust(128, b"\0")


def _files(data):
    """of the image: place of its entry, sector, size"""
    def walk(lba, size, deep):
        end = min(lba * SECTOR + min(size, 1 << 20), len(data))
        for base in range(lba * SECTOR, end, SECTOR):
            i = base
            while i + 33 < min(end, base + SECTOR) and data[i]:
                if data[i + 32] and data[i + 33:i + 33 + data[i + 32]] not in (b"\0", b"\1"):
                    to, n = struct.unpack_from("<I", data, i + 2)[0], struct.unpack_from("<I", data, i + 10)[0]
                    if not data[i + 25] & 2:
                        yield i, to, n
                    elif deep < 12:
                        yield from walk(to, n, deep + 1)
                i += data[i]
    for at in range(16 * SECTOR, 20 * SECTOR, SECTOR):              # Joliet has a second list of the same files
        if data[at + 1:at + 6] != b"CD001" or data[at] not in (1, 2):
            break
        yield from walk(*struct.unpack_from("<I4xI", data, at + 158), 0)


def shrink(source: str, image: str, table: str, step=lambda part: None, keep: bool = False) -> tuple[int, int, int]:
    """Writes the image without films and its DISC.MAP. keep: they are behind it. Returns the number of films and the bytes before and after"""
    with open(source, "rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
        total = len(data) // SECTOR
        new: dict[int, bytes] = {}              # sectors with something else in them
        gone: list[tuple[int, int]] = []
        whole: list[tuple[int, int]] = []       # films: sector, bytes
        seen = set()
        films = 0
        for entry, lba, size in _files(data):
            if size < SMALL or (lba + -(-size // SECTOR)) > total:
                continue
            head = data[lba * SECTOR:lba * SECTOR + min(size, HEAD)]
            short = cut_pss(head) or cut_ea(head)
            if not short or len(short) >= size:
                continue
            sector = entry // SECTOR
            page = bytearray(new.get(sector) or data[sector * SECTOR:(sector + 1) * SECTOR])
            struct.pack_into("<I", page, entry % SECTOR + 10, len(short))
            struct.pack_into(">I", page, entry % SECTOR + 14, len(short))
            new[sector] = bytes(page)
            if lba in seen:
                continue                        # two names for one film
            seen.add(lba)
            films += 1
            whole.append((lba, size))
            short = short.ljust(-(-len(short) // SECTOR) * SECTOR, b"\0")
            for k in range(0, len(short), SECTOR):
                new[lba + k // SECTOR] = short[k:k + SECTOR]
            gone.append((lba + len(short) // SECTOR, lba + -(-size // SECTOR)))
        gone.sort()

        parts: list[list[int]] = []
        empty, at, i, g = bytes(SECTOR), 0, 0, 0
        with open(image, "wb") as o:
            quiet = 0                           # empty sectors since the last one that was stored
            while i < total:
                if g < len(gone) and i >= gone[g][0]:
                    i, g, quiet = max(i, gone[g][1]), g + 1, GAP
                    continue
                piece = new.get(i) or data[i * SECTOR:(i + 1) * SECTOR]
                if piece == empty:
                    quiet += 1
                else:
                    if parts and quiet and (quiet < GAP or len(parts) >= MOST) and parts[-1][0] + parts[-1][1] + quiet == i:
                        o.write(bytes(quiet * SECTOR))
                        parts[-1][1] += quiet
                        at += quiet
                        quiet = 0
                    if not parts or parts[-1][0] + parts[-1][1] != i:
                        parts.append([i, 0, at])
                    o.write(piece)
                    parts[-1][1] += 1
                    at += 1
                    quiet = 0
                i += 1
                if not i & 8191:
                    step(i / total)
            places = []
            for lba, size in whole if keep else ():
                places.append((lba, size, at))
                for k in range(lba, lba + -(-size // SECTOR), 512):
                    o.write(data[k * SECTOR:min(k + 512, lba + -(-size // SECTOR)) * SECTOR])
                at += -(-size // SECTOR)
    with open(table, "wb") as o:
        o.write(b"P2M1" + struct.pack("<III", len(parts), total, len(places)) + b"".join(struct.pack("<III", *p) for p in parts + places))
    return films, total * SECTOR, at * SECTOR
