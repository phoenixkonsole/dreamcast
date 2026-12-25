#!/usr/bin/env python3
"""The unwind tables of the program as a file for the disc: unwind.py sam.elf SAM.EH

The linker puts .eh_frame at an address without memory, so 440 KB of it do not
take up a level's space; sys/sam_unwind.cpp reads the few entries an exception
needs. The variables as they are at the start lie there too, see sys/sam_restart.cpp.
File: header sector (magic, number of functions, first address of each page),
pages of 256 pairs (address, offset of the entry), entries (length, code size,
CIE, FDE), variables. Their place in the file, size and address are at the end of the
header."""
import struct
import sys

LARGEST = 384  # the buffer in sam_unwind.cpp


def section(elf: bytes, name: bytes) -> tuple[int, bytes]:
    at, = struct.unpack_from("<I", elf, 32)
    size, n, names = struct.unpack_from("<3H", elf, 46)
    heads = [struct.unpack_from("<10I", elf, at + i * size) for i in range(n)]
    for h in heads:
        s = heads[names][4] + h[0]
        if elf[s:elf.index(b"\0", s)] == name:
            return h[3], elf[h[4]:h[4] + h[5]]
    raise SystemExit("no " + name.decode())


def variables(elf: bytes) -> tuple[int, bytes]:
    """from the first section that can be written to on, as far as the file has them"""
    at, = struct.unpack_from("<I", elf, 32)
    size, n, _ = struct.unpack_from("<3H", elf, 46)
    heads = [struct.unpack_from("<10I", elf, at + i * size) for i in range(n)]
    parts = [h for h in heads if h[1] != 8 and h[2] & 3 == 3 and h[5] and h[3] >> 24 == 0x8C]
    base = min(h[3] for h in parts)
    out = bytearray(max(h[3] + h[5] for h in parts) - base)
    for h in parts:
        out[h[3] - base:h[3] - base + h[5]] = elf[h[4]:h[4] + h[5]]
    assert base % 4 == 0
    return base, bytes(out) + bytes(-len(out) % 4)


def augmentation(cie: bytes) -> bytes:
    return cie[9:cie.index(b"\0", 9)]


def pointer_encoding(cie: bytes) -> int:
    """How the FDEs of this CIE give the address of their function."""
    a = augmentation(cie)
    i = 9 + len(a) + 1
    for _ in range(3):  # code factor, data factor, return register
        while cie[i] & 0x80:
            i += 1
        i += 1
    if a[:1] != b"z":
        return 0
    i += 1
    for c in a[1:]:
        if c == ord("R"):
            return cie[i]
        i += 1 if c == ord("L") else 5 if c == ord("P") and cie[i] & 7 in (0, 3) else 1000
    return 0


def main() -> None:
    elf = open(sys.argv[1], "rb").read()
    base, data = section(elf, b".eh_frame")
    entries, cies, at = [], {}, 0
    while at + 4 <= len(data):
        n, = struct.unpack_from("<I", data, at)
        if not n:
            at += 4
            continue
        piece = data[at:at + 4 + n]
        back, = struct.unpack_from("<I", piece, 4)
        if not back:
            cies[at] = piece
        else:
            cie = cies[at + 4 - back]
            start, size = struct.unpack_from("<iI", piece, 8)
            encoding = pointer_encoding(cie)
            assert encoding in (0x00, 0x1B), hex(encoding)
            start = (start + (base + at + 8 if encoding == 0x1B else 0)) & 0xFFFFFFFF
            # behind its CIE now; the address of the function is only read here
            fde = piece[:4] + struct.pack("<I", len(cie) + 4) + piece[8:]
            entry = struct.pack("<II", len(cie), size) + cie + fde
            assert len(entry) <= LARGEST, len(entry)
            if start:
                entries.append((start, entry))
        at += 4 + n
    entries.sort()
    pages = (len(entries) + 255) // 256
    assert pages <= 500
    index, body = b"", b""
    where = 2048 * (1 + pages)
    for start, entry in entries:
        index += struct.pack("<II", start, where + len(body))
        body += entry
        body += bytes(-len(body) % 4)
    index += b"\xFF" * (2048 * pages - len(index))
    head = struct.pack("<4sI", b"SAEH", len(entries)) + b"".join(index[2048 * i:2048 * i + 4] for i in range(pages))
    body += bytes(LARGEST)
    body += bytes(-(where + len(body)) % 2048)
    first, values = variables(elf)
    head = head.ljust(2048 - 12, b"\0") + struct.pack("<III", where + len(body), len(values), first)
    open(sys.argv[2], "wb").write(head + index + body + values)
    print(f"{len(entries)} functions, longest entry {max(len(e) for _, e in entries)}, {len(body) // 1024} KB")


main()
