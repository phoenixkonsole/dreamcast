#!/usr/bin/env python3
"""crash.py doom3.elf CODE ADDRESS...: names the places in a photo of the
screen of dc/sys/dc_crash.cpp. CODE is the number behind "code", "-" for any."""
import struct
import subprocess
import sys


def code_sum(elf: bytes, symbols: dict) -> int:
    shoff, = struct.unpack_from("<I", elf, 32)
    size, count = struct.unpack_from("<2H", elf, 46)
    total = 0
    for i in range(count):
        _, kind, _, address, offset, length = struct.unpack_from("<6I", elf, shoff + i * size)
        if kind == 1 and address <= symbols["_main"] < address + length:
            start = offset - address
            for value, in struct.iter_unpack("<H", elf[start + symbols["_main"]:start + symbols["_mat_load"]]):
                total = (((total << 1) | (total >> 31)) + value) & 0xffffffff
    return total


def main():
    path, code, *addresses = sys.argv[1:]
    nm = subprocess.run(["sh-elf-nm", path], capture_output=True, text=True, check=True).stdout
    symbols = {f[2]: int(f[0], 16) for f in map(str.split, nm.splitlines()) if len(f) == 3}
    with open(path, "rb") as f:
        found = code_sum(f.read(), symbols)
    if code != "-" and found != int(code, 16):
        sys.exit(f"the photo is of another build: {code}, this one is {found:08x}")
    subprocess.run(["sh-elf-addr2line", "-apfCi", "-e", path, *addresses], check=True)


if __name__ == "__main__":
    main()
