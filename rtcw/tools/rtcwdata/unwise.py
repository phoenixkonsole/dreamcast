#!/usr/bin/env python3
"""Unpack a Wise installer (the demo of Return to Castle Wolfenstein is one).

    unwise.py Wolf_SPDemo.exe OUTDIR [--all]

The installer holds raw deflate streams one after the other, each followed by
the CRC-32 of its contents. Names are in a script in one of the first streams;
the pk3 archives are recognised by what they contain, so it is not needed.
Without --all only pk3 archives are written.
"""
import os
import struct
import sys
import zipfile
import zlib


def overlay(data):
    """Offset of the first byte behind the sections of the PE file."""
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\0\0":
        raise SystemExit("not a Windows program")
    count, opt = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
    table = pe + 24 + opt
    return max(sum(struct.unpack_from("<II", data, table + 40 * i + 16)) for i in range(count))


def inflate(data, pos, sink=None):
    """Return (end, size) of the stream at pos if its CRC is right, else None."""
    d, crc, size, at = zlib.decompressobj(-15), 0, 0, pos
    try:
        while not d.eof:
            chunk = data[at:at + 65536]
            if not chunk:
                return None
            out = d.decompress(chunk)
            at += len(chunk)
            crc, size = zlib.crc32(out, crc), size + len(out)
            if sink:
                sink.write(out)
    except zlib.error:
        return None
    end = at - len(d.unused_data)
    for pad in range(4):        # some versions align the checksum
        if size and data[end + pad:end + pad + 4] == struct.pack("<I", crc):
            return end + pad + 4, size
    return None


def streams(data):
    pos, limit = overlay(data), 0
    while pos < len(data) - 4:
        found = inflate(data, pos)
        if found:
            yield pos, found[1]
            pos, limit = found[0], 0
        else:
            pos, limit = pos + 1, limit + 1
            if limit > 65536:
                return


def main():
    args = [a for a in sys.argv[1:] if a != "--all"]
    if len(args) != 2:
        raise SystemExit(__doc__)
    with open(args[0], "rb") as f:
        data = f.read()
    os.makedirs(args[1], exist_ok=True)
    for n, (pos, size) in enumerate(streams(data)):
        path = os.path.join(args[1], f"{n:03}.part")
        with open(path, "wb") as f:
            inflate(data, pos, f)
        with open(path, "rb") as f:
            magic = f.read(4)
        kind = "bin"
        if magic == b"PK\3\4" and zipfile.is_zipfile(path):
            with zipfile.ZipFile(path) as z:
                names = [i.lower() for i in z.namelist()]
            kind = "pk3"
        elif magic[:2] == b"MZ":
            kind = "exe"
        print(f"{n:3} at {pos:9} {size:10} bytes  {kind}" + (f"  {len(names)} files" if kind == "pk3" else ""))
        if kind == "pk3" or "--all" in sys.argv:
            os.replace(path, path[:-4] + kind)
        else:
            os.remove(path)


if __name__ == "__main__":
    main()
