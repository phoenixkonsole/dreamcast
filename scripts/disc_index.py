#!/usr/bin/env python3
"""File index for the engine's disc reads (dc/sys/dc_discio.cpp).

    scripts/disc_index.py reserve FOLDER    before genisoimage
    scripts/disc_index.py fill IMAGE LBA    after it, LBA = first sector (-C)

KOS searches a directory on the disc for every open(), and an engine with
its data in loose files asks for many names that do not exist. The index
holds the start sector and size of every file, so an open costs nothing.

DCFILES.IDX in the root: "DCX1", number of files, then for each file the
FNV-1a hash of its lower-case path, first sector and size, sorted by hash;
all little-endian 32-bit numbers.
"""
import os
import struct
import sys

NAME = "DCFILES.IDX"
SECTOR = 2048


def path_hash(path):
    h = 0x811C9DC5
    for c in path.lower().encode("latin-1", "replace"):
        h = ((h ^ c) * 0x01000193) & 0xFFFFFFFF
    return h


def rock_ridge_name(record, plain):
    n = record[32]
    pos, name = 33 + n + (n % 2 == 0), b""
    while pos + 4 <= len(record):
        size = record[pos + 2]
        if size < 4:
            break
        if record[pos:pos + 2] == b"NM":
            name += record[pos + 5:pos + size]
        pos += size
    return name.decode("latin-1") if name else plain.split(";")[0].rstrip(".")


def iso_files(image, base):
    """yield (path, first sector, size) of all files in an ISO 9660 image"""
    def sectors(lba, size):
        image.seek((lba - base) * SECTOR)
        return image.read(size)

    def walk(lba, size, prefix):
        data = sectors(lba, size)
        for start in range(0, len(data), SECTOR):
            pos = start
            while pos < start + SECTOR and data[pos]:
                rec = data[pos:pos + data[pos]]
                pos += data[pos]
                plain = rec[33:33 + rec[32]]
                if plain in (b"\0", b"\1"):
                    continue
                extent, length = struct.unpack_from("<I", rec, 2)[0], struct.unpack_from("<I", rec, 10)[0]
                path = prefix + rock_ridge_name(rec, plain.decode("latin-1"))
                if rec[25] & 2:
                    yield from walk(extent, length, path + "/")
                else:
                    yield path, extent, length

    # the volume descriptor holds the record of the root directory
    image.seek(16 * SECTOR)
    volume = image.read(SECTOR)
    if volume[:6] != b"\x01CD001":
        raise SystemExit("not an ISO 9660 image")
    root = volume[156:190]
    yield from walk(struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0], "")


def reserve(folder):
    target = os.path.join(folder, NAME)
    if os.path.exists(target):
        os.remove(target)
    count = sum(len(files) for _, _, files in os.walk(folder)) + 1
    with open(target, "wb") as f:
        f.write(bytes(8 + 12 * count))


def fill(path, base):
    with open(path, "r+b") as image:
        files = list(iso_files(image, base))
        index = [f for f in files if f[0].upper() == NAME]
        if len(index) != 1:
            raise SystemExit(f"no {NAME} in the image")
        entries = sorted((path_hash(p), lba, size) for p, lba, size in files)
        if len({e[0] for e in entries}) != len(entries):
            raise SystemExit("two file names with the same hash")
        data = b"DCX1" + struct.pack("<I", len(entries)) + b"".join(struct.pack("<III", *e) for e in entries)
        if len(data) != index[0][2]:
            raise SystemExit(f"{len(entries)} files do not fit the reserved index")
        image.seek((index[0][1] - base) * SECTOR)
        image.write(data)
    print(f"index of {len(entries)} files, {len(data)} bytes")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "reserve":
        reserve(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == "fill":
        fill(sys.argv[2], int(sys.argv[3]))
    else:
        raise SystemExit(__doc__)
