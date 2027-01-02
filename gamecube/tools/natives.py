#!/usr/bin/env python3
"""Finds the library functions that native.c knows in programs and makes sys/native_table.h:

    python3 -I tools/natives.py TESTER PROGRAM.dol... > sys/native_table.h

What begins like one of them and is complete in itself goes to TESTER (tests/natives.c), which runs it in the interpreter beside each
function of ours and names it only if memory and result are the same every time. The table holds lengths and sums, no code.
(c) 2027 Pascal Papara. GPL v3 or later.
"""
import collections
import struct
import subprocess
import sys

FIRST = (0x28050003, 0x28050000, 0x2c050000, 0x70690003, 0x7c032040, 0x7c041840, 0x7c692378, 0x7c6a1b78, 0x2c040000)
MATRIX = 0x9421FFC0                                      # two matrices
CACHE = {0x7c0018ac: 1, 0x7c00186c: 1, 0x7c001bac: 1, 0x7c001fac: 2}            # dcbf, dcbst, dcbi, icbi r0,r3
ENDS = (b"\x4e\x80\0\x20", b"\0\0\0\0", b"\x60\0\0\0")


def texts(d):
    w = struct.unpack(">64I", d[:256])
    for i in range(7):
        if w[36 + i]:
            yield d[w[i]:w[i] + w[36 + i]]


def body(t, at):
    """the code that is reached from an entry; None if it calls, or leaves in another way than by returning"""
    seen, todo = set(), [at]
    while todo:
        p = todo.pop()
        while p not in seen:
            if p < at or p + 4 > len(t) or p > at + 1200:
                return None
            seen.add(p)
            op, = struct.unpack_from(">I", t, p)
            c = op >> 26
            if not op:
                return None
            if c in (16, 18):
                if op & 3:
                    return None
                n, top = (op & 0x3fffffc, 0x2000000) if c == 18 else (op & 0xfffc, 0x8000)
                to = p + n - (n & top) * 2
                if c == 18 or op >> 21 & 20 == 20:
                    p = to
                    continue
                todo.append(to)
            if c == 19 and op >> 1 & 1023 in (16, 528):
                if op & 1 or op >> 1 & 1023 == 528:
                    return None
                if op >> 21 & 20 == 20:
                    break
            p += 4
    return t[at:max(seen) + 4]


def places(t, word):
    b, p = struct.pack(">I", word), t.find(struct.pack(">I", word))
    while p >= 0:
        if not p & 3:
            yield p
        p = t.find(b, p + 1)


def main():
    found = collections.Counter()
    for name in sys.argv[2:]:
        with open(name, "rb") as f:
            d = f.read()
        here = set()
        for t in texts(d):
            starts = {(p, 0) for w in FIRST for p in places(t, w) if not p or t[p - 4:p] in ENDS or t[p - 4] >> 2 == 18}
            starts |= {(p, 3) for p in places(t, MATRIX) if t[p + 4:p + 8] == b"\xe0\x03\0\0"}
            for w, kind in CACHE.items():
                for p in places(t, w):
                    q = p
                    while q and q > p - 80 and t[q - 4:q] not in (ENDS[0], ENDS[1]):
                        q -= 4
                    starts.add((q, kind))
            here |= {(b, k) for b, k in ((body(t, p), k) for p, k in starts) if b and len(b) >= 24}
        found.update(here)
    data = b"".join(struct.pack("<II", len(b) // 4, k) + struct.pack("<%dI" % (len(b) // 4), *struct.unpack(">%dI" % (len(b) // 4), b)) for (b, k), _ in found.most_common())
    out = subprocess.run([sys.argv[1]], input=data, capture_output=True, check=True).stdout.decode().splitlines()
    sums = collections.Counter()
    for line, (_, n) in zip(out, found.most_common()):
        if line[0] != "-":
            sums[line] += n
    for line, n in sums.most_common():
        print("%s, in %d programs */" % (line, n))


main()
